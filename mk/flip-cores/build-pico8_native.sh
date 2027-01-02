#!/bin/sh
# pico8-native-libretro for the Miyoo Mini Flip (plorpos-prsg.12): the core that runs the owner's own pico8_dyn in
# Diatom, and the 32-bit shim it loads into it. The source of mk/build-pico8-native-core.sh, at the commit in the
# pico8_native line of cores.lock.
# P8N_SRC: the core's repository, a path or a URL. P8N_PIN: another commit or branch.
# -O2, not common.sh's -Ofast: linked with that, the shim would change the float mode of PICO-8 itself.
# Needs sysroot-miyoo/ for SDL2's headers; neither file links SDL2.
. "$(dirname "$0")/common.sh"
XFLAGS="$ARCH -O2"
SRC=${P8N_SRC:-$R/../pico8-native-libretro}
PIN=${P8N_PIN:-$(awk -F'\t' '$1=="pico8_native"{print $3}' "$R/mk/flip-cores/cores.lock")}
H=$R/sysroot-miyoo/usr/include/SDL2
[ -f "$H/SDL.h" ] || { echo "no Miyoo sysroot; run mk/fetch-miyoo-sysroot.sh" >&2; exit 1; }
rm -rf "$W/src/pico8_native"
git clone -q "$SRC" "$W/src/pico8_native"
git -C "$W/src/pico8_native" checkout -q "$PIN"
cp -RL "$H" "$W/src/pico8_native/sdl"
mk pico8_native pico8_native core shim32 B=out $XCW CC32=/w/bin/arm-linux-gnueabihf-gcc SDL_CFLAGS=-Isdl
check_so src/pico8_native/out/pico8_native_libretro.so pico8_native_libretro.so
check_so src/pico8_native/out/pico8_native_shim32.so pico8_native_shim32.so
