#!/bin/sh
# Build pico8-native-libretro (plorpos-prsg): the core that runs the owner's own pico8_64 in Diatom, and the shim it
# loads into it, for every aarch64 port. Into vendor/cores-brick, side by side: the core looks for its shim there.
# Built in the tortos-toolchain image, whose glibc is no newer than the Brick's (2.33); the shim also asks for no more
# than pico8_64's own process has. Headers of the Brick's SDL2 only: neither links SDL2.
# P8N_SRC: the core's repository, a path or a URL. P8N_PIN: the commit.
# Needs: docker (podman), the tortos-toolchain image (make toolchain), sysroot/. Seconds.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${P8N_SRC:-$ROOT/../pico8-native-libretro}
PIN=${P8N_PIN:-07ca4b6a41d94ea70f4c5182de6d7ae2a48d8063}   # not final
IMAGE=${TOOLCHAIN_IMAGE:-tortos-toolchain}
W=$ROOT/build/pico8-native

command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
[ -f "$ROOT/sysroot/usr/include/SDL2/SDL.h" ] || { echo "no sysroot; run mk/fetch-sysroot.sh" >&2; exit 1; }
rm -rf "$W"
git clone -q "$SRC" "$W"
git -C "$W" checkout -q "$PIN"

docker run --rm -v "$W:/src" -v "$ROOT/sysroot/usr/include/SDL2:/sdl:ro" -w /src "$IMAGE" sh -c '
set -e
make -s core shim64 B=out CC=aarch64-linux-gnu-gcc SDL_CFLAGS=-I/sdl LDFLAGS=-s
for f in out/pico8_native_libretro.so out/pico8_native_shim64.so; do
	g=$(aarch64-linux-gnu-objdump -T $f | grep -oE "GLIBC_2\.[0-9]+" | sort -uV | tail -1)
	echo "  $f: $g"
	[ "$(echo "$g" | cut -d. -f2)" -le 29 ] || { echo "!! needs $g" >&2; exit 1; }
done'
mkdir -p "$ROOT/vendor/cores-brick"
cp "$W/out/pico8_native_libretro.so" "$W/out/pico8_native_shim64.so" "$ROOT/vendor/cores-brick/"
echo "  built  pico8-native-libretro ($PIN) for the aarch64 ports"
