# Installing `bandwidth` on a new device

`bandwidth` is a small C program (libcurl) that you build once per machine. The
GitHub repo *is* the installer — you clone it, run `./install.sh`, and later
`git pull` to get updates. This works the same on macOS and Linux, which is why
it's the recommended path for a mixed fleet of Macs and Linux boxes.

Repo: <https://github.com/CrusadorBoz/bandwidth-cli> (branch `master`)

---

## Quick start (any device)

```sh
git clone https://github.com/CrusadorBoz/bandwidth-cli.git
cd bandwidth-cli
./install.sh          # builds, then installs to /usr/local/bin (sudo only if needed)
bandwidth             # run it
```

`install.sh` auto-detects the compiler (clang on macOS, gcc on Linux) and only
escalates to `sudo` if the install dir isn't writable.

### Prerequisites (one-time, per machine)

| OS | Install build tools |
|----|---------------------|
| macOS | `xcode-select --install` (ships clang + libcurl) |
| Debian / Ubuntu | `sudo apt install build-essential libcurl4-openssl-dev` |

### Install without sudo

Pick a prefix you own (e.g. `~/.local`) — no root needed:

```sh
PREFIX=$HOME/.local ./install.sh
```

Then make sure it's on your `PATH` (add to `~/.zshrc` / `~/.bashrc` if missing):

```sh
export PATH="$HOME/.local/bin:$PATH"
```

---

## Updating later ("pull from the repo")

On any machine where you cloned the repo, pull the latest and re-install:

```sh
cd bandwidth-cli
git pull
./install.sh          # rebuilds + reinstalls the new version
```

That's the whole update story for the git model — the same two commands on
every device, Mac or Linux.

---

## Debian / Ubuntu only: install the prebuilt `.deb`

If you'd rather not compile on an amd64 Debian/Ubuntu box, install the packaged
binary that ships in the repo:

```sh
git clone https://github.com/CrusadorBoz/bandwidth-cli.git
sudo dpkg -i bandwidth-cli/pkg/bandwidth_1.0.0_amd64.deb
bandwidth
```

Uninstall with `sudo apt remove bandwidth`. (macOS can't use `.deb` files — use
the git/`install.sh` path above.)

---

## Optional: a real APT repository (Debian/Ubuntu fleet)

If you want `apt`-native installs and upgrades — i.e. *add a source once, then
`apt install` / `apt upgrade` pulls updates automatically — you host the `.deb`
in a signed apt repository. This only serves Debian/Ubuntu machines (not Macs),
and is more setup than it's worth unless you have several Linux devices.

High-level shape:

1. **Host** an apt repo over HTTPS — e.g. on bozcode.com via nginx, or GitHub
   Pages. Tools like [`aptly`](https://www.aptly.info/) or `reprepro` build the
   `Packages`/`Release` index from your `.deb`.
2. **Sign** the `Release` file with a GPG key (apt refuses unsigned repos by
   default). Publish the public key.
3. **On each device**, add the key and source once:
   ```sh
   curl -fsSL https://bozcode.com/apt/bozcode.gpg | sudo tee /usr/share/keyrings/bozcode.gpg >/dev/null
   echo "deb [signed-by=/usr/share/keyrings/bozcode.gpg] https://bozcode.com/apt stable main" \
     | sudo tee /etc/apt/sources.list.d/bozcode.list
   sudo apt update && sudo apt install bandwidth
   ```
4. **Updates** then flow with `sudo apt update && sudo apt upgrade` once you
   publish a new `.deb` version to the repo.

Ask Claude to set this up if you decide you want it — it's a one-time server
job (nginx location + GPG key + publish script).

---

## Verify it works

```sh
bandwidth
```

You should see colored output with the nearest Cloudflare edge, a live gauge
bar, and average download/upload throughput + latency.
