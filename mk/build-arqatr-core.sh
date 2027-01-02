#!/bin/sh
# Build arqATR, the Atari 2600 and Atari 7800 shelves' core on every aarch64 port (plorpos-lxzb.3.2; the Flip's is
# mk/flip-cores/build-arq_atr.sh, the same source): Arqulation/arqATR v1.6 (bc4bdd4) with its arqulators at 35f32b2, plus
#   mk/patches/arqatr-zip-name.patch   ours: a zipped 2600 game starts. The core tells the console by the file's extension and
#                                      Diatom, which unpacks the zip, gives the zip's name. And a folder named for the
#                                      2600 is believed over its guess, which takes Solaris for a 7800 game, also with
#                                      folders in it; "SEVENTYEIGHTHUNDRED" is the 7800's
#   mk/patches/arqatr-7800-ram.patch   ours: Summer Games and Winter Games in the common old dumps, whose headers leave out
#                                      the cartridge's RAM, are drawn right: it comes from the core's own list of games
#   mk/patches/arqatr-tv-type.patch    ours: a PAL 2600 game whose name doesn't say so runs at 50 Hz. The core told the TV by the
#                                      first 40 frames, after Diatom took the frame rate; now it runs them before the game starts
#   mk/patches/arqatr-damaged-files.patch  ours: cut-short or damaged games and states no longer read past their end, divide by
#                                      zero or upset the sound buffer
# None is offered upstream yet; drop each when a release has it.
# It is one core for the 2600, 5200, 7800, Lynx and the 8-bit computers; we have shelves for the 2600 and the 7800.
# Release build as upstream's, zlib built in, stripped, in the toolchain image with a host compiler that arqN64 uses
# (mk/toolchain-arqn64.Dockerfile). GPL-2.0-or-later (THIRD-PARTY-LICENSES.md). Installed to vendor/cores-brick.
#
# Needs: docker (podman), the tortos-toolchain image (make toolchain), network for the first clone. ~1 minute.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${SRC:-$HOME/.cache/tortos-arqatr}
REPO=${ARQATR_REPO:-https://github.com/Arqulation/arqATR.git}
PIN=bc4bdd44b6f04f1e4641f825d354ad6c6fd67211 # v1.6 (2027-01-01); its arqulators submodule is 35f32b2
SHA=${ARQATR_SHA:-031a6054526e9c1b5a5aa0f490b8119cf06a16c5c643cc7ee0bd869aef1a67c4} # ARQATR_SHA=- builds unpinned
IMAGE=tortos-toolchain-arqn64
GLIBC_MAX=31 # bullseye's; the Brick has 2.33
command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
docker image inspect $IMAGE >/dev/null 2>&1 ||
	docker build -q -t $IMAGE -f "$ROOT/mk/toolchain-arqn64.Dockerfile" "$ROOT/mk" >/dev/null
[ -d "$SRC/.git" ] || git clone -q "$REPO" "$SRC"
git -C "$SRC" fetch -q origin 2>/dev/null || true
git -C "$SRC" checkout -q -f "$PIN"
git -C "$SRC" submodule -q update --init --force
git -C "$SRC" clean -qfdx
git -C "$SRC/arqulators" clean -qfdx
for p in zip-name 7800-ram tv-type damaged-files; do git -C "$SRC" apply "$ROOT/mk/patches/arqatr-$p.patch"; done

docker run --rm -e GLIBC_MAX=$GLIBC_MAX -v "$SRC:/w:z" -w /w $IMAGE sh -c '
set -e
P=aarch64-linux-gnu
cmake -S . -B out/build -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_C_COMPILER=$P-gcc -DCMAKE_BUILD_TYPE=Release -DARQULATORS_STATIC_ZLIB=ON >out-cmake.log 2>&1 \
  || { tail -20 out-cmake.log; exit 1; }
cmake --build out/build --target arq_atr_libretro -j"$(nproc)" >out-build.log 2>&1 \
  || { grep -m5 -B2 -A8 "error" out-build.log; exit 1; }
$P-strip -s -o out/arq_atr_libretro.so out/build/arq_atr_libretro.so
so=out/arq_atr_libretro.so
[ "$($P-nm -D -u $so | grep -v " w " | grep -vc @)" = 0 ] || { echo "!! undefined symbols" >&2; exit 1; }
g=$($P-objdump -T $so | grep -oE "GLIBC_2\.[0-9]+" | sort -uV | tail -1)
echo "glibc: $g; needs: $($P-objdump -p $so | awk "/NEEDED/{printf \"%s \", \$2}")"
[ "$(echo "$g" | cut -d. -f2)" -le "$GLIBC_MAX" ] || { echo "!! needs $g, over 2.$GLIBC_MAX" >&2; exit 1; }
'

SO=$SRC/out/arq_atr_libretro.so
[ -f "$SO" ] || { echo "!! build failed (see $SRC/out-build.log)" >&2; exit 1; }
GOT=$(sha256sum "$SO" | cut -d' ' -f1)
if [ "$SHA" != "-" ] && [ "$GOT" != "$SHA" ]; then
	echo "!! arq_atr sha256 $GOT, expected $SHA" >&2
	echo "  The toolchain image, the source or the patch changed. Verify the core, then update SHA here." >&2
	exit 1
fi
mkdir -p "$ROOT/vendor/cores-brick"
cp "$SO" "$ROOT/vendor/cores-brick/"
echo "  built  arqATR 1.6 for the aarch64 ports ($(stat -c %s "$SO") bytes)"
echo "  sha256 $GOT"
