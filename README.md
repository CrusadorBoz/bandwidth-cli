# bandwidth — colorful CLI speed test

A small ANSI C program that measures your internet connection's **average**
download/upload throughput and latency to the **nearest** server, and prints it
with colored output and a live gauge bar.

It uses Cloudflare's anycast speed backend (`speed.cloudflare.com`), which
automatically routes to the closest edge location and reports which one — the
same "nearest location" idea as the bozcode web Bandwidth Meter (which uses the
M-Lab locate API). Download/upload are time-bounded (~10s) and the figure shown
is the transfer average, not a peak.

![bandwidth CLI sample output](assets/demo.svg)

> Colored output as it appears in the terminal (sample run to the Boston edge).
> The live gauge bar fills as each transfer runs; the bracketed `[####> ]`
> shown here is the final frame.

## Install from GitHub

```sh
git clone https://github.com/CrusadorBoz/bandwidth-cli.git
cd bandwidth-cli
./install.sh                 # builds + installs to /usr/local/bin (sudo only if needed)
```

For per-OS prerequisites, no-sudo installs, updating via `git pull`, the
prebuilt `.deb`, and setting up an apt repository, see **[INSTALL.md](INSTALL.md)**.

No-sudo install (e.g. `~/.local/bin`):

```sh
PREFIX=$HOME/.local ./install.sh
```

Build prerequisites: a C compiler and libcurl dev headers —
macOS ships both (`xcode-select --install`); on Debian/Ubuntu run
`sudo apt install build-essential libcurl4-openssl-dev`.

## Build

```sh
sudo apt install libcurl4-openssl-dev   # one-time: libcurl dev headers
make                                     # produces ./bandwidth
```

## Install

macOS (ships clang + libcurl; run `xcode-select --install` once) or Linux:

```sh
./install.sh            # builds, then installs to /usr/local/bin (sudo only if needed)
make install-mac        # same idea via make; honors PREFIX=...
```

Install somewhere without sudo:

```sh
PREFIX=$HOME/.local ./install.sh
```

## Run

```sh
bandwidth        # if installed
./bandwidth      # from the build dir
```

## Notes

- Pure C11 + libcurl (libcurl handles TLS; plain C can't do HTTPS on its own).
- The number is libcurl's whole-transfer average. Connection setup is a small
  fraction of the ~10s window, so it slightly under-reads vs a warmup-excluded
  average — fine for a quick read.
- Colors use ANSI escapes; pipe through `cat` or set `NO_COLOR` handling if you
  need plain output (not currently implemented).
