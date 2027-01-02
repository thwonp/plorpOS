#!/bin/sh
# Build Flycastrophe, the Dreamcast shelf's core (plorpos-0spp.11): Helaas/Flycastrophe, Flycast's libretro core with
# Deadcast's speed changes, GLES only. Upstream has no binary releases, so it is built here from its main branch in the
# tortos-toolchain image (GCC 10, glibc 2.31) plus cmake 3.27 (mk/toolchain-gles.Dockerfile), tuned for the A53.
# One build for every device with Diatom's GLES hardware render: the H700s, the Brick family (Brick, Zero 40/28) and the
# Rotate. On the RG34XXSP it held full speed in Sonic Adventure 2's City Escape (99.4 %). GPL-2.0 (THIRD-PARTY-LICENSES.md).
# Installed to vendor/cores-brick. Five patches (below).
#
# Needs: docker (podman), the tortos-toolchain image (make toolchain), network for the first clone (~900 MB with its
# submodules). ~4 minutes.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${SRC:-$HOME/.cache/tortos-flycastrophe}
REPO=${FLYCASTROPHE_REPO:-https://github.com/Helaas/Flycastrophe.git}
PIN=9ad3d78639d608779a94e90aae7d337e375525c1 # main of 2026-12-20: 0.4.0 plus 51 commits, no tag
SHA=${FC_SHA:-b9ab65d58218d360ee208e22ad554ebef47261280db433ccc44084756fb9ae22} # FC_SHA=- builds unpinned
IMAGE=tortos-toolchain-gles
GLIBC_MAX=30 # pthread_cond_clockwait; the Brick has 2.33, BaseOS 2.35, the Rotate 2.41
command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
docker image inspect $IMAGE >/dev/null 2>&1 ||
	docker build -q -t $IMAGE -f "$ROOT/mk/toolchain-gles.Dockerfile" "$ROOT/mk" >/dev/null
[ -d "$SRC/.git" ] || git clone -q "$REPO" "$SRC"
git -C "$SRC" fetch -q origin 2>/dev/null || true
git -C "$SRC" checkout -q -f "$PIN"
git -C "$SRC" submodule -q update --init --recursive
git -C "$SRC" clean -qfdx
# One patch, mk/patches/flycastrophe-one-port.patch: the core attached the VMU (slot A1) only once the frontend had
# set all four controller ports, as RetroArch does. Diatom sets port 1 alone, so A1 stayed empty and every game said
# "not enough free blocks" (Sonic Adventure 2, Crazy Taxi 2). With it, port 1 set is enough (plorpos-0spp.11).
git -C "$SRC" apply "$ROOT/mk/patches/flycastrophe-one-port.patch"
# And mk/patches/flycastrophe-cache-userdata.patch: the code cache (<game>.blocks, ~0.3-1 MB a game) goes to the
# device's own $USERDATA_PATH/flycastrophe/ when the resident has one (every plorpOS launch script exports it), not into
# Saves/, which Syncthing shares between devices.
git -C "$SRC" apply "$ROOT/mk/patches/flycastrophe-cache-userdata.patch"
# Two against late frames on PowerVR (the A133s; pdroid-40n.30): flycastrophe-powervr-uploads.patch sends a new texture's
# full size at once and its smaller ones over the next frames; flycastrophe-flat-as-smooth.patch draws flat polygons with
# the smooth ones' program, on PowerVR only, so there are fewer changes of program. It also fixes which side of a merged
# strip is culled after an infinite vertex, on every GPU. Both are https://github.com/Helaas/Flycastrophe/pull/49.
git -C "$SRC" apply "$ROOT/mk/patches/flycastrophe-powervr-uploads.patch"
git -C "$SRC" apply "$ROOT/mk/patches/flycastrophe-flat-as-smooth.patch"
# flycastrophe-vmu-flush.patch: every write to a memory card reaches its file at once. Without it, a save made in the game
# could be damaged on the card when the app was killed or crashed soon after (plorpos-b94k.70).
git -C "$SRC" apply "$ROOT/mk/patches/flycastrophe-vmu-flush.patch"
# The image has no git: the version string the core reports comes from here.
GV=$(git -C "$SRC" rev-parse --short=7 HEAD)
sed -i "s/v0.0.0-0-g000000000/v0.4.0-g$GV/; s/\"000000000\"/\"$GV\"/" "$SRC/CMakeLists.txt"
mkdir -p "$SRC/out"

docker run --rm -e GLIBC_MAX=$GLIBC_MAX -v "$SRC:/w:z" -w /w $IMAGE sh -c '
set -e
P=aarch64-linux-gnu
F="-O2 -mcpu=cortex-a53 -I/opt/gles/include"
cmake -S . -B out/build -G Ninja -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_C_COMPILER=$P-gcc -DCMAKE_CXX_COMPILER=$P-g++ -DCMAKE_BUILD_TYPE=Release \
  -DLIBRETRO=ON -DFLYCASTROPHE=ON -DUSE_GLES=ON -DUSE_VULKAN=OFF -DUSE_OPENMP=OFF -DUSE_HOST_LIBZIP=ON \
  -DCMAKE_C_FLAGS="$F" -DCMAKE_CXX_FLAGS="$F" -DCMAKE_CXX_STANDARD_LIBRARIES=-lrt >out/cmake.log 2>&1 \
  || { tail -20 out/cmake.log; exit 1; }
cmake --build out/build --target flycast_libretro -j"$(nproc)" >out/build.log 2>&1 \
  || { grep -m5 -B2 -A8 "error" out/build.log; exit 1; }
$P-strip --strip-unneeded -o out/flycastrophe_libretro.so out/build/flycastrophe_libretro.so
so=out/flycastrophe_libretro.so
[ "$($P-nm -D -u $so | grep -v " w " | grep -vc @)" = 0 ] || { echo "!! undefined symbols" >&2; exit 1; }
g=$($P-objdump -T $so | grep -oE "GLIBC_2\.[0-9]+" | sort -uV | tail -1)
echo "glibc: $g; needs: $($P-objdump -p $so | awk "/NEEDED/{printf \"%s \", \$2}")"
[ "$(echo "$g" | cut -d. -f2)" -le "$GLIBC_MAX" ] || { echo "!! needs $g, over 2.$GLIBC_MAX" >&2; exit 1; }
'

SO=$SRC/out/flycastrophe_libretro.so
[ -f "$SO" ] || { echo "!! build failed (see $SRC/out/build.log)" >&2; exit 1; }
GOT=$(sha256sum "$SO" | cut -d' ' -f1)
if [ "$SHA" != "-" ] && [ "$GOT" != "$SHA" ]; then
	echo "!! flycastrophe sha256 $GOT, expected $SHA" >&2
	echo "  The toolchain image or the source changed. Verify the core, then update SHA here." >&2
	exit 1
fi
mkdir -p "$ROOT/vendor/cores-brick"
cp "$SO" "$ROOT/vendor/cores-brick/"
echo "  built  flycastrophe 0.4.0+ ($GV) for H700/Brick/Rotate, A53"
echo "  sha256 $GOT"
