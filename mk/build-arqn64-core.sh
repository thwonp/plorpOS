#!/bin/sh
# Build arqN64, the Nintendo 64 shelf's core (plorpos-0spp.12.1.3.1), for the A133P devices (Brick, Brick Pro,
# Zero 40, Zero 28): Arqulation/arqN64 v1.12 (5752f7e) with its Arqulators at 5c2fd72, plus eight changes of ours:
#   mk/patches/arqn64-powervr-draw-frag.patch      arqN64 4f712f2: draw.frag compiles on PowerVR Rogue (libusc
#                                                  crashed on the program for any key)
#   mk/patches/arqulators-gl-powervr-first-link.patch  ours (Arqulators): no links on the game's thread as programs are
#                                                  created on PowerVR (~2 s each: a first start loaded for 11 s)
#   mk/patches/arqn64-cache-userdata.patch         ours: the compiled-program cache goes to the device's own
#                                                  $USERDATA_PATH/arqn64 (every plorpOS launch script exports it), not
#                                                  Bios/arqN64/cache: programs are GPU-specific, Bios/ is synced
#   mk/patches/arqn64-fill-halves.patch            ours: a 16-bit fill with two different halves is drawn on the GPU
#                                                  instead of in RDRAM, which read the whole picture back in every
#                                                  field of an F-Zero X race (50 ms a field on the H700; plorpos-6co8)
#   mk/patches/arqn64-boot-blank.patch             ours: a screen blanked before the game has a frame buffer is black, not
#                                                  RDRAM as noise (Dr. Mario 64's first 3 s; plorpos-0spp.66)
#   mk/patches/arqn64-powervr-k4-k5.patch          ours: two colour constants get their sign on the CPU. v1.12 does it per
#                                                  pixel, which halved the speed on PowerVR (F-Zero X 31 fps, not 58)
#   mk/patches/arqulators-gl-host-programs.patch  ours (Arqulators): the host can give GL programs it has ready
#   mk/patches/arqn64-shader-packs.patch           ours: and those are one file per game beside the core,
#                                                  cores/arqn64-shaders/, so a first start builds none (mk/n64-packs/)
# Not applied: mk/patches/arqn64-scale-below-native.patch (0.75x and 0.5x) is for v1.9.3 and does not fit v1.12;
# until it is redone the 0.75x setting draws at native size.
# Upstream has the rest of what earlier ones needed from us: the lost picture blocks on Arm's Mali-G52 driver (GKD,
# plorpos-0spp.52; Arqulators da3852c), programs link on a thread where the driver has
# no parallel compile (Arqulators 1a1579e), closing drops the ones not begun (ee2c939), and a fill below the scissor and
# rows drawn below a CPU write (574636e). Release build as upstream's package/cores/build.sh
# (GPU renderer on GLES, aarch64 JIT), zlib built in, stripped, in the tortos-toolchain image plus a host compiler
# (mk/toolchain-arqn64.Dockerfile). GPL-2.0-or-later (THIRD-PARTY-LICENSES.md). Installed to vendor/cores-brick.
#
# Needs: docker (podman), the tortos-toolchain image (make toolchain), network for the first clone. ~6 minutes.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${SRC:-$HOME/.cache/tortos-arqn64}
REPO=${ARQN64_REPO:-https://github.com/Arqulation/arqN64.git}
PIN=5752f7e1e8cc6cbcaf61f3f708eefe2a9f2c5eeb # v1.12 (2026-12-30); its arqulators submodule is 5c2fd72
SHA=${ARQN64_SHA:-1e23c5c98facf7e255b5ab17fe979f3bf37f76cb826c4a175f8adf7bcb16a0ca} # ARQN64_SHA=- builds unpinned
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
git -C "$SRC/arqulators" apply "$ROOT/mk/patches/arqulators-gl-powervr-first-link.patch"
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-cache-userdata.patch"
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-fill-halves.patch"
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-boot-blank.patch"
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-powervr-k4-k5.patch"
git -C "$SRC/arqulators" apply "$ROOT/mk/patches/arqulators-gl-host-programs.patch"
git -C "$SRC" apply "$ROOT/mk/patches/arqn64-shader-packs.patch"
# PACKS=1: the core that makes the packs (mk/n64-packs/README.md). Never shipped.
[ "${PACKS:-}" != 1 ] || git -C "$SRC" apply "$ROOT/mk/n64-packs/making-build.patch"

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
echo "  built  arqN64 1.12 + our patches"
echo "  sha256 $GOT"
