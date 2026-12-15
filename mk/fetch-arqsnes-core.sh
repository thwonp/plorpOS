#!/bin/sh
# Fetch arqSNES, the SNES shelf's optional second core on every device but the Flip (plorpos-lxzb.2, .2.1): the upstream release build,
# Arqulation/arqSNES v1.2 (2286005f, 2026-12-11). Snes9x 2010 stays the default; arqSNES is the accurate choice in the
# Core row, per game. It runs its picture and sound on threads of their own (Fast mode), so it costs about twice
# Snes9x's CPU; on the RG34XXSP and the Brick it held full speed in every game measured, Super FX and SA-1 included.
# Its aarch64 core needs glibc 2.17 and libstdc++, so no local build.
# Both hashes are pinned: the zip as the release's SHA256SUMS lists it, and the core inside it.
# Installed to vendor/cores-brick; every payload but the Flip's ships it. GPL-2.0.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
URL=https://github.com/Arqulation/arqSNES/releases/download/v1.2/arq_snes_libretro-1.2-aarch64.zip
ZIP_SHA=c3e6d2dc8b1883d94ab65bdc6429dca94b006a95d0852b805e598eaf04b7a135
SO_SHA=8577839342f1eba03d687a5068e0ff636c833e2354fb0b0259f2d420ad597ca5
OUT=$ROOT/vendor/cores-brick/arq_snes_libretro.so

if [ -f "$OUT" ] && [ "$(sha256sum "$OUT" | cut -d' ' -f1)" = "$SO_SHA" ]; then echo "  ok      arq_snes"; exit 0; fi
DL=$(mktemp -d); trap 'rm -rf "$DL"' EXIT
curl -sSfL -o "$DL/a.zip" "$URL"
[ "$(sha256sum "$DL/a.zip" | cut -d' ' -f1)" = "$ZIP_SHA" ] || { echo "!! arqSNES zip sha256 mismatch" >&2; exit 1; }
unzip -q -o "$DL/a.zip" arq_snes_libretro.so -d "$DL"
[ "$(sha256sum "$DL/arq_snes_libretro.so" | cut -d' ' -f1)" = "$SO_SHA" ] || { echo "!! arq_snes_libretro.so sha256 mismatch" >&2; exit 1; }
mkdir -p "$ROOT/vendor/cores-brick"
cp "$DL/arq_snes_libretro.so" "$OUT"
echo "  fetched arqSNES v1.2"
