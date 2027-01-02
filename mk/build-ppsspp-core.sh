#!/bin/sh
# Build PPSSPP's libretro core, the PSP shelf's core (plorpos-0spp.20), and its assets folder. Built from the v2.0.2
# tag in the tortos-toolchain image (GCC 10, glibc 2.31) plus cmake 3.27 and the GLES/EGL headers
# (mk/toolchain-gles.Dockerfile), tuned for the A53. GLES only: it draws through Diatom's hardware render, and without
# it falls back to its software renderer, 5-35 fps on the H700 (plorpos-0spp.13). One build for every device with that
# render: the H700s, the Brick family (Brick, Zero 40/28) and the Rotate. GPL-2.0-or-later (THIRD-PARTY-LICENSES.md).
#
# Since v2.0.1 its shader cache is kept through the libretro VFS (mode "ab" was refused, so every boot
# recompiled), with OpenGL fixes for Mali and PowerVR. Six patches, the last one after the others:
# - mk/patches/ppsspp-context-destroy.patch: Diatom destroys the GL context after retro_unload_game, which has already
#   deleted what context_destroy reaches for - every PSP exit crashed the resident (plorpos-0spp.8).
# - mk/patches/ppsspp-paths.patch: the save directory (Saves/PSP, synced by Syncthing) is the memory stick and keeps
#   only what a PSP's would. The firmware PPSSPP installs from a disc goes in Bios/PPSSPP/NAND, the shader cache in
#   $HOME/ppsspp, which every launch script sets to the card's .userdata/<device> (owner, 2026-12-16).
# - mk/patches/ppsspp-no-empty-dirs.patch: no empty PPSSPP_STATE and SAVEDATA folders in Saves/PSP before there is
#   anything to save (Syncthing would sync them): a game's own save makes SAVEDATA, the frontend keeps the states.
# - mk/patches/ppsspp-memory-when-booted.patch: the PSP boots on a thread of its own, frames after the load, and its RAM
#   is offered to the frontend (achievements) only once that is done, not while it is being mapped (plorpos-kvzz.1).
# - mk/patches/ppsspp-scale-below-native.patch: the resolution option has 360x204 and 240x136, the game drawn at 0.75 or
#   0.5 of the PSP's size and scaled up to 480x272, with 2D textures filtered so text keeps its strokes (plorpos-0spp.28),
#   but not the games in compat.ini's TextureCLUTInShader (PoPoLoCrois), which stay at 480x272.
# - mk/patches/ppsspp-limit-30fps.patch: jokubasver's 30 fps limit, which holds back a game's flips (plorpos-0spp.77), and
#   its option ppsspp_limit_30fps (Auto: his list in compat.ini, God of War and two more).
#
# PPSSPP calls GL directly, so the core is linked against libGLESv2.so.2 and libEGL.so.1 (every device above has
# both); empty stand-ins with those names are enough to link, nothing of a device's driver is needed here.
#
#   mk/build-ppsspp-core.sh     build, install the core to vendor/cores-brick and the assets to vendor/ppsspp-assets
#
# The assets go on the card as Bios/PPSSPP (the core looks in <system dir>/PPSSPP): fonts, flash0, compat.ini (its
# per-game fixes), the system dialogs' atlas and texts. Not the web debugger.
#
# Needs: docker (podman), the tortos-toolchain image (make toolchain), network for the first clone (~850 MB with its
# submodules). ~15 minutes.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${SRC:-$HOME/.cache/tortos-ppsspp}
REPO=${PPSSPP_REPO:-https://github.com/hrydgard/ppsspp.git}
PIN=facf1f401c5fe1cf56c66463352c80ec1f2f7419 # tag v2.0.2 (2026-12-22)
SHA=${PPSSPP_SHA:-584c626d57e3cec1697b86d4a643908c9081d4d37e4bcdef8ac19ffac9b2739e} # PPSSPP_SHA=- builds unpinned
IMAGE=tortos-toolchain-gles
GLIBC_MAX=30 # the Brick has 2.33, BaseOS 2.35, the Rotate 2.41
command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
docker image inspect $IMAGE >/dev/null 2>&1 ||
	docker build -q -t $IMAGE -f "$ROOT/mk/toolchain-gles.Dockerfile" "$ROOT/mk" >/dev/null
[ -d "$SRC/.git" ] || git clone -q --filter=blob:none "$REPO" "$SRC"
git -C "$SRC" fetch -q origin 2>/dev/null || true
git -C "$SRC" checkout -q -f "$PIN"
git -C "$SRC" submodule -q update --init --recursive --force
git -C "$SRC" submodule -q foreach --recursive git clean -qfdx
git -C "$SRC" clean -qfdx
git -C "$SRC" apply "$ROOT/mk/patches/ppsspp-context-destroy.patch" "$ROOT/mk/patches/ppsspp-paths.patch" "$ROOT/mk/patches/ppsspp-no-empty-dirs.patch" \
	"$ROOT/mk/patches/ppsspp-memory-when-booted.patch" "$ROOT/mk/patches/ppsspp-scale-below-native.patch" \
	"$ROOT/mk/patches/ppsspp-limit-30fps.patch"
# The image has no git: the version the core reports comes from here.
GV=$(git -C "$SRC" describe --tags --always)
# libpng stamps __DATE__ __TIME__ into its version string: the commit's time instead, so the build repeats.
SDE=$(git -C "$SRC" log -1 --format=%ct)
mkdir -p "$SRC/out/build"
printf 'const char *PPSSPP_GIT_VERSION = "%s";\n#define PPSSPP_GIT_VERSION_NO_UPDATE 1\n' "$GV" > "$SRC/out/build/git-version.cpp"

docker run --rm -e GLIBC_MAX=$GLIBC_MAX -e SOURCE_DATE_EPOCH=$SDE -v "$SRC:/w:z" -w /w $IMAGE sh -c '
set -e
P=aarch64-linux-gnu
F="-O2 -mcpu=cortex-a53 -I/opt/gles/include"
# Link-time stand-ins for the GL libraries: a soname each, no code.
mkdir -p out/gl
for l in GLESv2.so.2 EGL.so.1; do
	echo | $P-gcc -x c -shared -nostdlib -Wl,-soname,lib$l -o out/gl/lib${l%%.so*}.so -
done
cmake -S . -B out/build -G Ninja -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_C_COMPILER=$P-gcc -DCMAKE_CXX_COMPILER=$P-g++ -DCMAKE_BUILD_TYPE=Release \
  -DLIBRETRO=ON -DUSING_GLES2=ON -DUSING_EGL=OFF -DVULKAN=OFF -DUSING_X11_VULKAN=OFF -DUSE_WAYLAND_WSI=OFF \
  -DUSE_DISCORD=OFF -DUSE_MINIUPNPC=OFF \
  -DCMAKE_C_FLAGS="$F" -DCMAKE_CXX_FLAGS="$F" -DCMAKE_SHARED_LINKER_FLAGS="-L/w/out/gl" \
  -DCMAKE_CXX_STANDARD_LIBRARIES="-Wl,--no-as-needed -lGLESv2 -lEGL -Wl,--as-needed" >out/cmake.log 2>&1 \
  || { tail -20 out/cmake.log; exit 1; }
cmake --build out/build --target ppsspp_libretro -j"$(nproc)" >out/build.log 2>&1 \
  || { grep -m5 -B2 -A8 "error" out/build.log; exit 1; }
$P-strip --strip-unneeded -o out/ppsspp_libretro.so $(find out/build -name ppsspp_libretro.so | head -1)
so=out/ppsspp_libretro.so
# Never ship one that cannot load: GL and EGL entry points come from the two libraries above; anything else
# unversioned would not resolve, and nothing newer than GLIBC_MAX.
[ "$($P-nm -D -u $so | grep -v " w " | grep -v @ | grep -vcE " U (gl|egl)[A-Z]")" = 0 ] || { echo "!! undefined symbols" >&2; exit 1; }
g=$($P-objdump -T $so | grep -oE "GLIBC_2\.[0-9]+" | sort -uV | tail -1)
echo "glibc: $g; needs: $($P-objdump -p $so | awk "/NEEDED/{printf \"%s \", \$2}")"
[ "$(echo "$g" | cut -d. -f2)" -le "$GLIBC_MAX" ] || { echo "!! needs $g, over 2.$GLIBC_MAX" >&2; exit 1; }
'

SO=$SRC/out/ppsspp_libretro.so
[ -f "$SO" ] || { echo "!! build failed (see $SRC/out/build.log)" >&2; exit 1; }
GOT=$(sha256sum "$SO" | cut -d' ' -f1)
if [ "$SHA" != "-" ] && [ "$GOT" != "$SHA" ]; then
	echo "!! ppsspp sha256 $GOT, expected $SHA" >&2
	echo "  The toolchain image or the source changed. Verify the core, then update SHA here." >&2
	exit 1
fi
mkdir -p "$ROOT/vendor/cores-brick"
cp "$SO" "$ROOT/vendor/cores-brick/"
rm -rf "$ROOT/vendor/ppsspp-assets"
cp -R "$SRC/assets" "$ROOT/vendor/ppsspp-assets"
rm -rf "$ROOT/vendor/ppsspp-assets/debugger"
echo "  built  ppsspp $GV for H700/Brick/Rotate, A53, GLES"
echo "  sha256 $GOT"
echo "  assets vendor/ppsspp-assets ($(du -sh "$ROOT/vendor/ppsspp-assets" | cut -f1))"
