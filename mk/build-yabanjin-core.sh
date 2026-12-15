#!/bin/sh
# Build Yabanjin, a Sega Saturn libretro core (Yabause-derived, SH-2 and DSP recompilers for ARM64), for the H700 and the
# Brick family (plorpos-0spp.15). Upstream's own aarch64 build needs glibc 2.38 (BaseOS has 2.35, the Brick 2.33), so it is
# built here from the release tag in the tortos-toolchain image (Debian, GCC 10, glibc 2.31): upstream's `platform=arcs`
# build (the RG ARC-S's) with the A55 tuning swapped for the A53. On the RG28XX it held 60 fps in every scene measured, at
# 1.2-2.7x less CPU a frame than arqSAT (plorpos-0spp.14). GPL-2.0-or-later (its README; THIRD-PARTY-LICENSES.md).
# Installed to vendor/cores-brick; the Saturn shelf on every card but the Flip and Nano (plorpos-0spp.16).
#
# PGO: upstream ships its ARC-S cores with a GCC profile (+LTO), but the profile is not published and fits one compiler +
# source exactly. Ours, mk/pgo/yabanjin.tgz, was trained on the RG28XX with our GCC (plorpos-0spp.15, docs/building.md):
# 2-14 % less CPU a frame than the plain build in every scene measured, held-out games included, same pictures.
#
#   mk/build-yabanjin-core.sh                       with mk/pgo/yabanjin.tgz + LTO, install to vendor/cores-brick
#   mk/build-yabanjin-core.sh --plain               no PGO, no LTO (the 0spp.14 build), install to vendor/cores-brick
#   mk/build-yabanjin-core.sh --instrument          training core -> $SRC/out/yabanjin_libretro.gen.so (not installed);
#                                                   on the device it writes its profile under /tmp/yabanjin-pgo when the
#                                                   process exits (lrbench, not the resident diatom: see docs/building.md)
#   mk/build-yabanjin-core.sh --pgo bundle.tgz      another profile (a tar of the device's /tmp/yabanjin-pgo)
#                                                   -> $SRC/out/yabanjin_libretro.pgo.so (not installed: the A/B candidate)
#
# The profile names each .gcda after its object's full path, so every mode builds the tree at /w in the container.
#
# Needs: docker (podman), the tortos-toolchain image (make toolchain), network for the first clone. ~2 minutes.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${SRC:-$HOME/.cache/tortos-yabanjin}
REPO=${YABANJIN_REPO:-https://github.com/PitiBatou/yabanjin.git}
PIN=6fde7e932199e813399218fe0170fd1828ae8389 # tag v0.6.0 (2026-12-08)
SHA_PGO=1fbd626aaf1c6fffc361b24324ae58bd2d60d22cfb5c4b792e1620e0266a2aa5   # with mk/pgo/yabanjin.tgz (round 2, sha256 7d9daab9...)
SHA_PLAIN=b625e13aeea5915fb078f562ac3d198e907cb2f799f404d397f6e8d9af7885cf # the 0spp.14 device-tested build + its version string
IMAGE=${TOOLCHAIN_IMAGE:-tortos-toolchain}
GLIBC_MAX=29 # the Brick has 2.33, BaseOS 2.35; hold the cores-brick line (arqGBA, DSperate 4.x) at 2.29
PGO_DEV=/tmp/yabanjin-pgo # where the training core writes on the device
MODE=${1:-default}
BUNDLE=$ROOT/mk/pgo/yabanjin.tgz

case $MODE in
default) MK="PGO=use PGO_DIR=/pgo LTO=1"; SHA=$SHA_PGO; KIND="PGO (mk/pgo/yabanjin.tgz) + LTO" ;;
--plain) MK=""; SHA=$SHA_PLAIN; KIND="no PGO" ;;
--instrument) MK="PGO=gen PGO_DIR=$PGO_DEV" ;;
--pgo)
	BUNDLE=$2
	[ -f "$BUNDLE" ] || { echo "!! --pgo needs a profile bundle (docs/building.md, Yabanjin PGO)" >&2; exit 1; }
	MK="PGO=use PGO_DIR=/pgo LTO=1" ;;
*) echo "usage: $0 [--plain | --instrument | --pgo bundle.tgz]" >&2; exit 1 ;;
esac
SHA=${YAB_SHA:-$SHA}   # YAB_SHA=- builds unpinned
command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
[ -d "$SRC/.git" ] || git clone -q "$REPO" "$SRC"
git -C "$SRC" fetch -q origin 2>/dev/null || true
git -C "$SRC" checkout -q -f "$PIN"
git -C "$SRC" clean -qfdx
# The ARC-S build, tuned for our A53s (the H700's and the Brick's) instead of its A55s.
sed -i 's/-mcpu=cortex-a55/-mcpu=cortex-a53/' "$SRC/yabause/src/libretro/Makefile"
grep -q -- '-mcpu=cortex-a53' "$SRC/yabause/src/libretro/Makefile" || { echo "!! no A55 tuning to swap" >&2; exit 1; }
rm -rf "$SRC/pgo" "$SRC/out" && mkdir -p "$SRC/out" "$SRC/pgo"
case $MODE in default|--pgo) tar xzf "$BUNDLE" -C "$SRC/pgo" ;; esac

# The toolchain image has no git: the version string comes from here.
docker run --rm -e MK="$MK" -e GV=" $(git -C "$SRC" rev-parse --short=8 HEAD)" -e GLIBC_MAX=$GLIBC_MAX \
	-v "$SRC:/w:z" -v "$SRC/pgo:/pgo:z" -w /w/yabause/src/libretro $IMAGE sh -c '
set -e
P=aarch64-linux-gnu
make -j"$(nproc)" platform=arcs CC=$P-gcc CXX=$P-g++ CC_AS=$P-gcc AR=$P-ar GIT_VERSION="\"$GV\"" $MK >/w/out/build.log 2>&1 \
  || { grep -m5 -B2 -A8 "error" /w/out/build.log; exit 1; }
# A profile that does not fit (another source, another GCC, another tree path) is an error, not a silent plain build.
! grep -m3 "missing-profile\|coverage-mismatch" /w/out/build.log || { echo "!! the profile does not fit this build" >&2; exit 1; }
$P-strip --strip-unneeded -o /w/out/yabanjin_libretro.so yabanjin_libretro.so
so=/w/out/yabanjin_libretro.so
# Never ship one that cannot load: an unversioned undefined symbol will not dlopen, and nothing newer than GLIBC_MAX.
[ "$($P-nm -D -u $so | grep -v " w " | grep -vc @)" = 0 ] || { echo "!! undefined symbols" >&2; exit 1; }
g=$($P-objdump -T $so | grep -oE "GLIBC_2\.[0-9]+" | sort -uV | tail -1)
echo "glibc: $g; needs: $($P-objdump -p $so | awk "/NEEDED/{printf \"%s \", \$2}")"
[ "$(echo "$g" | cut -d. -f2)" -le "$GLIBC_MAX" ] || { echo "!! needs $g, over 2.$GLIBC_MAX" >&2; exit 1; }
'

SO=$SRC/out/yabanjin_libretro.so
[ -f "$SO" ] || { echo "!! build failed (see $SRC/out/build.log)" >&2; exit 1; }
GOT=$(sha256sum "$SO" | cut -d' ' -f1)
case $MODE in
--instrument) mv "$SO" "$SRC/out/yabanjin_libretro.gen.so"
	echo "  training core: $SRC/out/yabanjin_libretro.gen.so (writes $PGO_DEV on the device)"; exit 0 ;;
--pgo) mv "$SO" "$SRC/out/yabanjin_libretro.pgo.so"
	echo "  PGO core: $SRC/out/yabanjin_libretro.pgo.so, sha256 $GOT"; exit 0 ;;
esac
if [ "$SHA" != "-" ] && [ "$GOT" != "$SHA" ]; then
	echo "!! yabanjin sha256 $GOT, expected $SHA" >&2
	echo "  The toolchain image or the source changed. Verify the core, then update SHA here." >&2
	exit 1
fi
mkdir -p "$ROOT/vendor/cores-brick"
cp "$SO" "$ROOT/vendor/cores-brick/"
echo "  built  yabanjin v0.6.0 (${PIN%${PIN#???????}}) for H700/Brick, A53, $KIND"
echo "  sha256 $GOT"
