#!/bin/sh
# Fetch arqGBA, the Game Boy Advance shelf's core on the Brick, H700, GKD and Rotate (plorpos-9i7, plorpos-lxzb.1):
# the upstream release build, Arqulation/arqGBA v2.4 (57068b11, 2026-12-11). It is armGBA renamed (MagnominusGit/armGBA
# now redirects there); plorpOS shipped armGBA v1.6 before. Installed under the old file name, armgba_libretro.so, so
# the shelf's Core row and per-game choices keep their keys. A v1.6 state does not load in v2.4 (Diatom refuses another
# core's state), so arqGBA's states have their own folder, arqgba, and the launcher copies v1.6's there once
# (arqgba_states_copy; Diatom's state-compat loads them); in-game saves (.srm) carry over. v1.6 itself is gone (plorpos-lxzb.1).
# Its aarch64 core needs glibc 2.29, under the Brick's 2.33, so no local build. mGBA stays a selectable Core.
# Both hashes are pinned: the zip as the release's SHA256SUMS lists it, and the core inside it.
# Installed to vendor/cores-brick, which every aarch64 payload ships from. GPL-2.0.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
URL=https://github.com/Arqulation/arqGBA/releases/download/v2.4/arq_gba_libretro-2.4-aarch64.zip
ZIP_SHA=10daf55ebb1e41a694471cf58f3232ecda4f134ba72e311e6ccd056be9168b64
SO_SHA=73818d009733d98c6e184a85950da865ca2719280ea854da1961b0c2dbe7d495
OUT=$ROOT/vendor/cores-brick/armgba_libretro.so

if [ -f "$OUT" ] && [ "$(sha256sum "$OUT" | cut -d' ' -f1)" = "$SO_SHA" ]; then echo "  ok      armgba (arqGBA)"; exit 0; fi
DL=$(mktemp -d); trap 'rm -rf "$DL"' EXIT
curl -sSfL -o "$DL/a.zip" "$URL"
[ "$(sha256sum "$DL/a.zip" | cut -d' ' -f1)" = "$ZIP_SHA" ] || { echo "!! arqGBA zip sha256 mismatch" >&2; exit 1; }
unzip -q -o "$DL/a.zip" arq_gba_libretro.so -d "$DL"
[ "$(sha256sum "$DL/arq_gba_libretro.so" | cut -d' ' -f1)" = "$SO_SHA" ] || { echo "!! arq_gba_libretro.so sha256 mismatch" >&2; exit 1; }
mkdir -p "$ROOT/vendor/cores-brick"
cp "$DL/arq_gba_libretro.so" "$OUT"
echo "  fetched arqGBA v2.4 (as armgba)"
