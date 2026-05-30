/* bandwidth.c — a small, colorful command-line internet speed test.
 *
 * Mirrors the idea of the bozcode web Bandwidth Meter: measure the AVERAGE
 * throughput to the nearest server and report it. It uses Cloudflare's
 * anycast speed backend (speed.cloudflare.com), which automatically routes to
 * the nearest edge location and tells us which one — so the test is always
 * "to the nearest location," just like the M-Lab locate step in the web app.
 *
 * Download/upload are time-bounded (~10s) like a real speed test, and the
 * number reported is the transfer average (bytes/time), not a peak.
 *
 * Build:  gcc -O2 -Wall -o bandwidth bandwidth.c -lcurl -lm
 * Needs:  sudo apt install libcurl4-openssl-dev
 * Run:    ./bandwidth
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <curl/curl.h>

/* ── ANSI colors ─────────────────────────────────────────────────────────── */
#define C_RESET   "\033[0m"
#define C_BOLD    "\033[1m"
#define C_DIM     "\033[2m"
#define C_RED     "\033[31m"
#define C_GREEN   "\033[32m"
#define C_YELLOW  "\033[33m"
#define C_BLUE    "\033[34m"
#define C_MAGENTA "\033[35m"
#define C_CYAN    "\033[36m"

#define TRACE_URL "https://speed.cloudflare.com/cdn-cgi/trace"
#define DOWN_URL  "https://speed.cloudflare.com/__down?bytes=%lld"
#define UP_URL    "https://speed.cloudflare.com/__up"

#define DOWN_SECONDS  10.0
#define UP_SECONDS    10.0
#define DOWN_CHUNK   (8LL * 1024 * 1024)    /* Cloudflare 403/429s above ~9 MB per request */
#define UP_BYTES     (200LL * 1024 * 1024)  /* ceiling; the timer usually wins    */
#define LAT_PROBES    6

/* ── small helpers ───────────────────────────────────────────────────────── */
static size_t sink(char *p, size_t sz, size_t n, void *u) { (void)p; (void)u; return sz * n; }

struct buf { char *data; size_t len; };
static size_t collect(char *p, size_t sz, size_t n, void *u) {
    struct buf *b = u;
    size_t add = sz * n;
    char *q = realloc(b->data, b->len + add + 1);
    if (!q) return 0;
    b->data = q;
    memcpy(b->data + b->len, p, add);
    b->len += add;
    b->data[b->len] = '\0';
    return add;
}

struct up { long long remaining; };
static size_t feed(char *p, size_t sz, size_t n, void *u) {
    struct up *s = u;
    size_t cap = sz * n;
    size_t give = (s->remaining < (long long)cap) ? (size_t)s->remaining : cap;
    memset(p, 0, give);
    s->remaining -= give;
    return give;
}

/* Pull a value out of Cloudflare's /cdn-cgi/trace "key=value\n" line format. */
static int trace_val(const char *s, const char *key, char *out, size_t outsz) {
    char pat[32];
    snprintf(pat, sizeof pat, "%s=", key);
    size_t plen = strlen(pat);
    for (const char *p = s; p; ) {
        if (strncmp(p, pat, plen) == 0) {
            p += plen;
            size_t i = 0;
            while (*p && *p != '\n' && i + 1 < outsz) out[i++] = *p++;
            out[i] = '\0';
            return 1;
        }
        p = strchr(p, '\n');
        if (p) p++;
    }
    return 0;
}

/* A friendly city name for a few common Cloudflare colo (IATA) codes. */
static const char *colo_city(const char *colo) {
    static const struct { const char *code, *city; } t[] = {
        {"BOS","Boston"},{"EWR","Newark"},{"IAD","Ashburn"},{"JFK","New York"},
        {"LGA","New York"},{"ATL","Atlanta"},{"ORD","Chicago"},{"DFW","Dallas"},
        {"DEN","Denver"},{"LAX","Los Angeles"},{"SJC","San Jose"},{"SFO","San Francisco"},
        {"SEA","Seattle"},{"MIA","Miami"},{"IAH","Houston"},{"PHX","Phoenix"},
        {"MCI","Kansas City"},{"MSP","Minneapolis"},{"DTW","Detroit"},{"PHL","Philadelphia"},
        {"BWI","Baltimore"},{"CLT","Charlotte"},{"PDX","Portland"},{"SLC","Salt Lake City"},
        {"TPA","Tampa"},{"STL","St. Louis"},{"LAS","Las Vegas"},{"SAN","San Diego"},
        {"YYZ","Toronto"},{"YUL","Montreal"},{"YVR","Vancouver"},
        {"LHR","London"},{"CDG","Paris"},{"FRA","Frankfurt"},{"AMS","Amsterdam"},
        {"MAD","Madrid"},{"NRT","Tokyo"},{"SIN","Singapore"},{"SYD","Sydney"},
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
        if (strcmp(t[i].code, colo) == 0) return t[i].city;
    return NULL;
}

static const char *speed_color(double mbps) {
    if (mbps < 25)  return C_RED;
    if (mbps < 100) return C_YELLOW;
    return C_GREEN;
}

/* a compact colored gauge bar; full scale at ~1 Gbps */
static void bar(double mbps) {
    const int width = 22;
    const double cap = 1000.0;
    double frac = mbps <= 0 ? 0 : (mbps >= cap ? 1.0 : mbps / cap);
    int filled = (int)(width * frac + 0.5);
    printf("%s[", C_DIM);
    printf("%s", speed_color(mbps));
    for (int i = 0; i < width; i++) putchar(i < filled ? '#' : (i == filled ? '>' : ' '));
    printf("%s]%s", C_DIM, C_RESET);
}

static void show_line(const char *label, double mbps) {
    printf("\r  %s%-9s%s %s%8.2f%s Mbps  ", C_CYAN, label, C_RESET, C_BOLD, mbps, C_RESET);
    bar(mbps);
    fflush(stdout);
}

/* live readout; aborts the transfer once the overall time budget is spent.
 * base_* carry totals accumulated across previous download chunks so the
 * on-screen number is the cumulative average, not just this chunk. */
struct xfer { CURL *h; double dur; const char *label; int up; double base_bytes, base_time; };
static int on_progress(void *p, curl_off_t dt, curl_off_t dn, curl_off_t ut, curl_off_t un) {
    (void)dt; (void)ut;
    struct xfer *x = p;
    double t = 0;
    curl_easy_getinfo(x->h, CURLINFO_TOTAL_TIME, &t);
    double bytes_now = x->base_bytes + (double)(x->up ? un : dn);
    double time_now  = x->base_time + t;
    double mbps = time_now > 0 ? bytes_now * 8.0 / time_now / 1e6 : 0;
    show_line(x->label, mbps);
    return (time_now >= x->dur) ? 1 : 0;   /* 1 = stop; we average from totals */
}

static void apply_common(CURL *h) {
    curl_easy_setopt(h, CURLOPT_USERAGENT, "bozcode-bandwidth/1.0");
    curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(h, CURLOPT_TIMEOUT, 40L);
}

/* ── stages ──────────────────────────────────────────────────────────────── */
static int stage_trace(CURL *h, char *ip, char *colo, char *loc) {
    struct buf b = {0};
    curl_easy_reset(h);
    apply_common(h);
    curl_easy_setopt(h, CURLOPT_URL, TRACE_URL);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(h, CURLOPT_WRITEDATA, &b);
    CURLcode rc = curl_easy_perform(h);
    if (rc != CURLE_OK || !b.data) { free(b.data); return 0; }
    trace_val(b.data, "ip",   ip,   64);
    trace_val(b.data, "colo", colo, 16);
    trace_val(b.data, "loc",  loc,  16);
    free(b.data);
    return 1;
}

static double stage_latency(CURL *h, double *jitter_out) {
    double samples[LAT_PROBES];
    int got = 0;
    char url[128];
    snprintf(url, sizeof url, DOWN_URL, 10LL);   /* tiny body */
    for (int i = 0; i < LAT_PROBES; i++) {
        curl_easy_reset(h);
        apply_common(h);
        curl_easy_setopt(h, CURLOPT_URL, url);
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, sink);
        if (curl_easy_perform(h) != CURLE_OK) continue;
        double ttfb = 0;
        curl_easy_getinfo(h, CURLINFO_STARTTRANSFER_TIME, &ttfb);
        if (i == 0) continue;            /* drop first (TLS handshake) */
        samples[got++] = ttfb * 1000.0;  /* ms */
    }
    if (got == 0) { *jitter_out = 0; return 0; }
    double sum = 0;
    for (int i = 0; i < got; i++) sum += samples[i];
    double mean = sum / got;
    double dev = 0;
    for (int i = 0; i < got; i++) dev += fabs(samples[i] - mean);
    *jitter_out = dev / got;
    return mean;
}

/* Download: loop ~25 MB chunks (Cloudflare 403s on big single requests) until
 * the time budget is spent, then average over the accumulated bytes and time. */
static double stage_download(CURL *h) {
    char url[128];
    snprintf(url, sizeof url, DOWN_URL, (long long)DOWN_CHUNK);
    double total_bytes = 0, total_time = 0;
    while (total_time < DOWN_SECONDS) {
        curl_easy_reset(h);
        apply_common(h);
        curl_easy_setopt(h, CURLOPT_URL, url);
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, sink);
        curl_easy_setopt(h, CURLOPT_FAILONERROR, 1L);   /* HTTP >=400 -> curl error, not silent */
        struct xfer x = { h, DOWN_SECONDS, "download", 0, total_bytes, total_time };
        curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, on_progress);
        curl_easy_setopt(h, CURLOPT_XFERINFODATA, &x);
        CURLcode rc = curl_easy_perform(h);
        if (rc != CURLE_OK && rc != CURLE_ABORTED_BY_CALLBACK) {
            if (total_bytes == 0) {
                long http = 0;
                curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &http);
                printf("\r  %s%-9s%s %sfailed: %s",
                       C_CYAN, "download", C_RESET, C_RED, curl_easy_strerror(rc));
                if (http == 429 || http == 403)
                    printf(" (Cloudflare throttled us, HTTP %ld — wait a bit and retry)", http);
                printf("%s\n", C_RESET);
                return -1;
            }
            break;
        }
        curl_off_t got = 0;
        double t = 0;
        curl_easy_getinfo(h, CURLINFO_SIZE_DOWNLOAD_T, &got);
        curl_easy_getinfo(h, CURLINFO_TOTAL_TIME, &t);
        total_bytes += (double)got;
        total_time  += t;
    }
    return total_time > 0 ? total_bytes * 8.0 / total_time / 1e6 : 0;
}

static double stage_upload(CURL *h) {
    curl_easy_reset(h);
    apply_common(h);
    struct up src = { UP_BYTES };
    struct xfer x = { h, UP_SECONDS, "upload", 1, 0, 0 };
    curl_easy_setopt(h, CURLOPT_URL, UP_URL);
    curl_easy_setopt(h, CURLOPT_POST, 1L);
    curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)UP_BYTES);
    curl_easy_setopt(h, CURLOPT_READFUNCTION, feed);
    curl_easy_setopt(h, CURLOPT_READDATA, &src);
    curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, sink);
    curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, on_progress);
    curl_easy_setopt(h, CURLOPT_XFERINFODATA, &x);

    CURLcode rc = curl_easy_perform(h);
    if (rc != CURLE_OK && rc != CURLE_ABORTED_BY_CALLBACK) {
        printf("\r  %s%-9s%s %sfailed: %s%s\n",
               C_CYAN, "upload", C_RESET, C_RED, curl_easy_strerror(rc), C_RESET);
        return -1;
    }
    curl_off_t sent = 0;
    double t = 0;
    curl_easy_getinfo(h, CURLINFO_SIZE_UPLOAD_T, &sent);
    curl_easy_getinfo(h, CURLINFO_TOTAL_TIME, &t);
    return t > 0 ? (double)sent * 8.0 / t / 1e6 : 0;
}

int main(void) {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    CURL *h = curl_easy_init();
    if (!h) { fprintf(stderr, "curl init failed\n"); return 1; }

    printf("\n%s%s  Bandwidth Meter %s %s(cli)%s\n", C_BOLD, C_MAGENTA, C_RESET, C_DIM, C_RESET);
    printf("%s  ──────────────────────────────────────────%s\n", C_DIM, C_RESET);

    char ip[64] = "?", colo[16] = "?", loc[16] = "";
    if (stage_trace(h, ip, colo, loc)) {
        const char *city = colo_city(colo);
        printf("  %sNearest %s %s%s%s%s%s  %s(%s)%s\n",
               C_BLUE, C_RESET, C_BOLD, city ? city : "edge",
               loc[0] ? ", " : "", loc, C_RESET, C_DIM, colo, C_RESET);
        printf("  %sYour IP %s %s%s%s\n", C_BLUE, C_RESET, C_DIM, ip, C_RESET);
    } else {
        printf("  %scould not reach %s%s\n", C_YELLOW, TRACE_URL, C_RESET);
    }
    printf("\n");

    double jitter = 0;
    double lat = stage_latency(h, &jitter);
    if (lat > 0)
        printf("  %s%-9s%s %s%8.2f%s ms   %sjitter %.2f ms%s\n",
               C_CYAN, "latency", C_RESET, C_BOLD, lat, C_RESET, C_DIM, jitter, C_RESET);

    double dl = stage_download(h);
    show_line("download", dl); printf("\n");

    double ul = stage_upload(h);
    show_line("upload", ul); printf("\n");

    printf("\n%s  ──────────────────────────────────────────%s\n", C_DIM, C_RESET);
    printf("  %s%sDOWN %s%s%.2f%s Mbps   %s%sUP %s%s%.2f%s Mbps   %savg over ~%.0fs each%s\n\n",
           C_BOLD, C_GREEN, C_RESET, C_BOLD, dl, C_RESET,
           C_BOLD, C_GREEN, C_RESET, C_BOLD, ul, C_RESET,
           C_DIM, DOWN_SECONDS, C_RESET);

    curl_easy_cleanup(h);
    curl_global_cleanup();
    return 0;
}
