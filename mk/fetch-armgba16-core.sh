#!/bin/sh
# Fetch armGBA v1.6, the Game Boy Advance core plorpOS shipped before arqGBA (plorpos-mjqs.1): DEPRECATED, kept a
# while so save states made with it still load (Diatom refuses another core's state). Picked per game in the Core
# row as "armGBA 1.6 (old)"; its states stay where v1.6 wrote them, .tortos/<GBA>/armgba/ (main.c persist_folder).
# The upstream release build, MagnominusGit/armGBA v1.6 (de50d047, 2026-11-13), as mk/fetch-armgba-core.sh pinned
# it before plorpos-lxzb.1. Installed as armgba16_libretro.so: armgba_libretro.so is arqGBA now.
# Both hashes are pinned: the zip as the release's SHA256SUMS lists it, and the core inside it. GPL-2.0.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
URL=https://github.com/MagnominusGit/armGBA/releases/download/v1.6/armGBA-1.6-aarch64.zip
ZIP_SHA=8cf2067309d16f195222057129454ae29ffe90d3fe3c1f376d1deac7fd188909
SO_SHA=ffcc94ddd6c6a4c4a0637696fcfc412009309ccd0584d69fea0c6f0685ad1421
OUT=$ROOT/vendor/cores-brick/armgba16_libretro.so

if [ -f "$OUT" ] && [ "$(sha256sum "$OUT" | cut -d' ' -f1)" = "$SO_SHA" ]; then echo "  ok      armgba16 (armGBA v1.6)"; exit 0; fi
DL=$(mktemp -d); trap 'rm -rf "$DL"' EXIT
curl -sSfL -o "$DL/a.zip" "$URL"
[ "$(sha256sum "$DL/a.zip" | cut -d' ' -f1)" = "$ZIP_SHA" ] || { echo "!! armGBA zip sha256 mismatch" >&2; exit 1; }
unzip -q -o "$DL/a.zip" armgba_libretro.so -d "$DL"
[ "$(sha256sum "$DL/armgba_libretro.so" | cut -d' ' -f1)" = "$SO_SHA" ] || { echo "!! armgba_libretro.so sha256 mismatch" >&2; exit 1; }
mkdir -p "$ROOT/vendor/cores-brick"
cp "$DL/armgba_libretro.so" "$OUT"
echo "  fetched armGBA v1.6 (as armgba16)"
