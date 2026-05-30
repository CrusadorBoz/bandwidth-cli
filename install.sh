#!/bin/sh
# install.sh — build and install the `bandwidth` CLI on macOS (or Linux).
#
# Usage:
#   ./install.sh                 # build, then install to /usr/local/bin (sudo if needed)
#   PREFIX=$HOME/.local ./install.sh   # install somewhere that needs no sudo
#
# Needs a C compiler + libcurl dev headers:
#   macOS: xcode-select --install   (ships clang + libcurl)
#   Debian/Ubuntu: sudo apt install build-essential libcurl4-openssl-dev
set -eu

PREFIX="${PREFIX:-/usr/local}"
BINDIR="$PREFIX/bin"
SRC_DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$SRC_DIR"

# Pick a compiler: clang on macOS, gcc elsewhere; fall back to whatever exists.
if command -v clang >/dev/null 2>&1; then
    CC=clang
elif command -v gcc >/dev/null 2>&1; then
    CC=gcc
else
    echo "error: no C compiler found." >&2
    echo "  macOS:  xcode-select --install" >&2
    echo "  Linux:  sudo apt install build-essential libcurl4-openssl-dev" >&2
    exit 1
fi

echo "==> compiling bandwidth with $CC"
"$CC" -O2 -Wall -Wextra -std=c11 -o bandwidth bandwidth.c -lcurl -lm

# Install, escalating to sudo only when the target isn't writable. Walk up to
# the nearest directory that already exists and test whether we can write there.
echo "==> installing to $BINDIR"
probe="$BINDIR"
while [ ! -e "$probe" ]; do probe="$(dirname "$probe")"; done
if [ -w "$probe" ]; then
    install -d "$BINDIR"
    install -m 755 bandwidth "$BINDIR/bandwidth"
else
    sudo install -d "$BINDIR"
    sudo install -m 755 bandwidth "$BINDIR/bandwidth"
fi

echo "==> installed -> $BINDIR/bandwidth"
case ":$PATH:" in
    *":$BINDIR:"*) echo "    run it with:  bandwidth" ;;
    *) echo "    note: $BINDIR is not on your PATH; run it with $BINDIR/bandwidth" ;;
esac
