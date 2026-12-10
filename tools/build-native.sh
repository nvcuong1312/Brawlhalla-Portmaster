#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
if [ "$(uname -m)" != aarch64 ]; then
    echo 'Build inside the Linux ARM64 image, or on an ARM64 Linux machine.' >&2
    exit 1
fi
make -f tools/Makefile -j"${BUILD_JOBS:-2}"
file build/out/brawlhalla_host.aarch64
game=brawlhalla/brawlhalla
install -m 755 build/out/brawlhalla_host.aarch64 "$game/brawlhalla_host64"
strip --strip-unneeded "$game/brawlhalla_host64"
echo 'Built brawlhalla/brawlhalla/brawlhalla_host64. No APK/OBB required; no ZIP created.'
