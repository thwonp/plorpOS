#!/bin/sh
# Build arqN64, the Nintendo 64 shelf's core (plorpos-0spp.12.1.3.1), for the A133P devices (Brick, Brick Pro,
# Zero 40, Zero 28): Arqulation/arqN64 v1.9.3 (88239f4) with its Arqulators at 759487a, plus our two PowerVR fixes,
# as patches from our fork's commits, and a cache-path patch:
#   mk/patches/arqn64-powervr-draw-frag.patch      arqN64 4f712f2: draw.frag compiles on PowerVR Rogue (libusc
#                                                  crashed on the program for any key)
#   mk/patches/arqulators-gl-compile-thread.patch  Arqulators 737a374 + fad8a1c: GL programs compile on a thread of
#                                                  their own where the driver has no parallel compile (PowerVR's
#                                                  ~2 s a program froze the game at every new combiner key)
#   mk/patches/arqn64-cache-userdata.patch        ours: the compiled-program cache goes to the device's own
#                                                  $USERDATA_PATH/arqn64 (every plorpOS launch script exports it), not
#                                                  Bios/arqN64/cache: programs are GPU-specific, Bios/ is synced
#   mk/patches/arqn64-cache-write-early.patch      ours (Arqulators): freeing the programs at exit no longer compiles
#                                                  (and caches) the whole queued backlog, ~2 s a program on the
#                                                  sync-mounted card (a cold first exit took 18-26 s): the compile
#                                                  thread is paused at the first gglDestroyProgram and resumed by the
#                                                  next gglCreateProgram (plorpos-0spp.33)
#   mk/patches/arqn64-fill-below-scissor.patch     ours: a two-colour fill wholly below the scissor's bottom draws
#                                                  nothing (it ran past a buffer: an upstream crash; plorpos-6co8)
#   mk/patches/arqn64-drawn-rows-kept.patch        ours: what the GPU drew goes back before the image's rows load
#                                                  from RDRAM again (an upstream bug: that drawing was lost)
#   mk/patches/arqn64-fill-halves.patch            ours: a 16-bit fill with two different halves is drawn on the GPU
#                                                  instead of in RDRAM, which read the whole picture back in every
#                                                  field of an F-Zero X race (50 ms a field on the H700; plorpos-6co8)
#   mk/patches/arqn64-scale-below-native.patch     ours: the resolution option has 0.75x and 0.5x too, for games the
#                                                  GPU holds back (Perfect Dark; plorpos-0spp.28)
#   mk/patches/arqn64-boot-blank.patch             ours: a screen blanked before the game has a frame buffer is black, not
#                                                  RDRAM as noise (Dr. Mario 64's first 3 s; plorpos-0spp.66)
#   mk/patches/arqulators-gl-mali-g52-samplers.patch  ours (Arqulators): Arm's Mali-G52 driver (GKD) lost blocks of the
#                                                  picture when two draws in a row had the same program, textures and
#                                                  samplers; each sampler has an equal twin there to alternate with
#                                                  (plorpos-0spp.52)
# The first two are meant to go upstream once they are stable (not offered yet); drop them if a release has them. Release build as upstream's package/cores/build.sh
# (GPU renderer on GLES, aarch64 JIT), zlib built in, stripped, in the tortos-toolchain image plus a host compiler
# (mk/toolchain-arqn64.Dockerfile). GPL-2.0-or-later (THIRD-PARTY-LICENSES.md). Installed to vendor/cores-brick.
#
# Needs: docker (podman), the tortos-toolchain image (make toolchain), network for the first clone. ~6 minutes.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${SRC:-$HOME/.cache/tortos-arqn64}
REPO=${ARQN64_REPO:-https://github.com/Arqulation/arqN64.git}
PIN=88239f407d94553fd067ec7e863e2712631d5125 # v1.9.3 (2026-12-20); its arqulators submodule is 759487a
SHA=${ARQN64_SHA:-e847dd3adc21bffb3767e4b231479915dd9fb231a8a7a6a44fdc803f737faa13} # ARQN64_SHA=- builds unpinned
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
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-powervr-draw-frag.patch"
git -C "$SRC/arqulators" apply "$ROOT/mk/patches/arqulators-gl-compile-thread.patch"
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-cache-userdata.patch"
git -C "$SRC/arqulators" apply "$ROOT/mk/patches/arqn64-cache-write-early.patch"
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-fill-below-scissor.patch"
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-drawn-rows-kept.patch"
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-fill-halves.patch"
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-scale-below-native.patch"
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-boot-blank.patch"
git -C "$SRC/arqulators" apply "$ROOT/mk/patches/arqulators-gl-mali-g52-samplers.patch"

docker run --rm -e GLIBC_MAX=$GLIBC_MAX -v "$SRC:/w:z" -w /w $IMAGE sh -c '
set -e
P=aarch64-linux-gnu
cmake -S . -B out/build -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_C_COMPILER=$P-gcc -DCMAKE_CXX_COMPILER=$P-g++ -DCMAKE_BUILD_TYPE=Release -DARQULATORS_STATIC_ZLIB=ON \
  -DCMAKE_C_STANDARD_LIBRARIES=-lrt -DCMAKE_CXX_STANDARD_LIBRARIES=-lrt >out-cmake.log 2>&1 \
  || { tail -20 out-cmake.log; exit 1; }
cmake --build out/build --target arq_n64_libretro -j"$(nproc)" >out-build.log 2>&1 \
  || { grep -m5 -B2 -A8 "error" out-build.log; exit 1; }
$P-strip -s -o out/arq_n64_libretro.so out/build/arq_n64_libretro.so
so=out/arq_n64_libretro.so
[ "$($P-nm -D -u $so | grep -v " w " | grep -vc @)" = 0 ] || { echo "!! undefined symbols" >&2; exit 1; }
g=$($P-objdump -T $so | grep -oE "GLIBC_2\.[0-9]+" | sort -uV | tail -1)
echo "glibc: $g; needs: $($P-objdump -p $so | awk "/NEEDED/{printf \"%s \", \$2}")"
[ "$(echo "$g" | cut -d. -f2)" -le "$GLIBC_MAX" ] || { echo "!! needs $g, over 2.$GLIBC_MAX" >&2; exit 1; }
'

SO=$SRC/out/arq_n64_libretro.so
[ -f "$SO" ] || { echo "!! build failed (see $SRC/out-build.log)" >&2; exit 1; }
GOT=$(sha256sum "$SO" | cut -d' ' -f1)
if [ "$SHA" != "-" ] && [ "$GOT" != "$SHA" ]; then
	echo "!! arq_n64 sha256 $GOT, expected $SHA" >&2
	echo "  The toolchain image, the source or a patch changed. Verify the core, then update SHA here." >&2
	exit 1
fi
mkdir -p "$ROOT/vendor/cores-brick"
cp "$SO" "$ROOT/vendor/cores-brick/"
echo "  built  arqN64 1.9.3 + PowerVR patches for the A133P"
echo "  sha256 $GOT"
