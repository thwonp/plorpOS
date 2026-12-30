#!/bin/sh
# The SDL2 native PICO-8 runs on inside Diatom (plorpos-prsg.3), into vendor/pico8-sdl2; the cards carry it as
# plorpOS/pico8/libSDL2-2.0.so.0 (P8N_LIBS in the launch scripts). Diatom has the screen, the sound and the pad, so
# this one has only the dummy drivers and the software renderer - which the Brick firmware's SDL2 is built without.
# No joystick driver either: PICO-8 would read the pad behind Diatom's back.
# Built in the tortos-toolchain image, for the oldest glibc of the aarch64 ports.
# Needs: docker (podman), the tortos-toolchain image (make toolchain), network for SDL's release tarball. ~1 minute.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=$ROOT/vendor/pico8-sdl2
SDL=SDL2-2.32.10
SDL_SHA=5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165   # as mk/build-nano-pico8rt.sh
IMAGE=${TOOLCHAIN_IMAGE:-tortos-toolchain}

command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
TAR=$ROOT/build/$SDL.tar.gz
mkdir -p "$ROOT/build"
[ -f "$TAR" ] || curl -sfL -o "$TAR" \
	"https://github.com/libsdl-org/SDL/releases/download/release-${SDL#SDL2-}/$SDL.tar.gz"
echo "$SDL_SHA  $TAR" | sha256sum -c --quiet

rm -rf "$OUT"
mkdir -p "$OUT"
docker run --rm -v "$TAR:/sdl.tar.gz:ro" -v "$OUT:/out" -e SDL="$SDL" "$IMAGE" sh -c '
set -eu
cd /tmp && tar xzf /sdl.tar.gz && mkdir b && cd b
../$SDL/configure --host=aarch64-linux-gnu --disable-static --disable-joystick --disable-haptic --disable-sensor \
  --disable-hidapi --disable-video-x11 --disable-video-wayland --disable-video-kmsdrm --disable-video-rpi \
  --disable-video-vivante --disable-video-offscreen --disable-video-opengl --disable-video-opengles \
  --disable-video-opengles1 --disable-video-opengles2 --disable-video-vulkan --enable-video-dummy \
  --disable-alsa --disable-pulseaudio --disable-pipewire --disable-jack --disable-sndio --disable-nas --disable-oss \
  --disable-esd --disable-arts --disable-fusionsound --disable-diskaudio --enable-dummyaudio \
  --disable-dbus --disable-ime --disable-ibus --disable-fcitx --disable-libudev >/tmp/configure.log 2>&1 ||
	{ tail -20 /tmp/configure.log >&2; exit 1; }
make -j"$(nproc)" >/tmp/make.log 2>&1 || { tail -20 /tmp/make.log >&2; exit 1; }
aarch64-linux-gnu-strip --strip-unneeded -o /out/libSDL2-2.0.so.0 build/.libs/libSDL2-2.0.so.0
cp ../$SDL/LICENSE.txt /out/LICENSE.SDL2.txt
aarch64-linux-gnu-objdump -p /out/libSDL2-2.0.so.0 | grep NEEDED
g=$(aarch64-linux-gnu-objdump -T /out/libSDL2-2.0.so.0 | grep -oE "GLIBC_2\.[0-9]+" | sort -uV | tail -1)
echo "  glibc: $g"
[ "$(echo "$g" | cut -d. -f2)" -le 29 ] || { echo "!! needs $g" >&2; exit 1; }
'
ls -l "$OUT"
