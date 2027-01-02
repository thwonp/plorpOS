#!/bin/sh
# make check-payload-selftest: tools/check-payload.sh passes a tiny good payload,
# fails a corrupted one and a missing shelf, and can read every pin from mk/.
cd "$(dirname "$0")/.." || exit 1
ROOT=$(pwd)
CHK=$ROOT/tools/check-payload.sh
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
FAIL=0
expect() { # want-exit description command...
	w=$1; d=$2; shift 2
	"$@" >"$T/out" 2>&1; g=$?
	if [ "$g" = "$w" ]; then echo "  ok    $d"; else echo "  FAIL  $d (exit $g, want $w)"; sed 's/^/        /' "$T/out" | tail -8; FAIL=1; fi
}

# fixture: a card for the h700 port with the three shelves, DS cores and PSP assets
C=$T/card; P=$C/plorpOS; V=$T/rc/vendor
mkdir -p "$P/cores" "$V/cores-brick" "$V/ppsspp-assets/flash0" "$V/ppsspp-assets/lang" "$V/ppsspp-assets/shaders" "$T/mk"
for c in arq_n64 arq_atr flycastrophe ppsspp dsperate pokedaisy_ds; do
	echo "core $c" >"$P/cores/${c}_libretro.so"; cp "$P/cores/${c}_libretro.so" "$V/cores-brick/"
done
printf 'sys|Nintendo 64|arq_n64\nsys|Dreamcast|flycastrophe\nsys|PSP|ppsspp\nsys|Atari 2600|arq_atr\n' | awk -F'|' '{print $1"|"$2"|x|"$3}' >"$P/systems.cfg"
for f in tortos.elf diatom tailscaled syncthing plorpos-video; do echo "$f" >"$P/$f"; done
mkdir -p "$P/bezels/gb"; echo art >"$P/bezels/gb/side.bez"; echo who >"$P/bezels/CREDITS.md"
mkdir -p "$P/LICENSES/video"; echo LGPL >"$P/LICENSES/video/COPYING.LGPLv3"
for f in compat.ini font_atlas.zim ppge_atlas.zim gamecontrollerdb.txt flash0/f lang/l shaders/s; do echo "$f" >"$V/ppsspp-assets/$f"; done
echo "[LimitFlipsTo30]" >"$V/ppsspp-assets/compat.ini"
mkdir -p "$C/Bios"; cp -r "$V/ppsspp-assets" "$C/Bios/PPSSPP"
mkdir -p "$P/lib" "$P/lib32"; echo "libSDL2 SDL_PANEL_CCW" >"$P/lib/libSDL2-2.0.so.0"; echo "libSDL2 SDL_PANEL_CCW 32" >"$P/lib32/libSDL2-2.0.so.0"
sha() { sha256sum "$P/cores/${1}_libretro.so" | cut -d' ' -f1; }
export RC_DIR=$T/rc MK_DIR=$T/mk WORK=$T/work DIATOM_ELF_h700=$P/diatom
export SHA_ARQN64=$(sha arq_n64) SHA_FLYCASTROPHE=$(sha flycastrophe) SHA_PPSSPP=$(sha ppsspp)
export SHA_SDL_H700=$(sha256sum "$P/lib/libSDL2-2.0.so.0" | cut -d' ' -f1)
export SHA_POKEDAISY_DS=$(sha pokedaisy_ds) SHA_DSPERATE_BRICK=$(sha dsperate) SHA_FAKE08=$(sha dsperate) SHA_ARQATR=$(sha arq_atr)

pmtools() { # libSDL2.so's target: the h700 tools image
	rm -rf "$T/pm"; mkdir -p "$T/pm/lib" "$P/h700/portmaster"; ln -s "$1" "$T/pm/lib/libSDL2.so"
	mksquashfs "$T/pm" "$P/h700/portmaster/pmtools.squashfs" -noappend -quiet >/dev/null 2>&1
}
pmtools /mnt/SDCARD/plorpOS/lib/libSDL2-2.0.so.0
mkdir -p "$P/zero40/portmaster"; echo "lib32 pinned" >"$P/zero40/portmaster/lib32.squashfs"; echo "pmtools pinned" >"$P/zero40/portmaster/pmtools.squashfs"
mkdir -p "$T/rc/sd/oakmoss/loop"   # the kernel modules PortMaster needs there (plorpos-0spp.54)
for f in loop.ko squashfs_zlib.ko; do echo "$f" >"$T/rc/sd/oakmoss/loop/$f"; echo "$f" >"$P/zero40/portmaster/$f"; done
export SHA_ZERO_LIB32=$(sha256sum "$P/zero40/portmaster/lib32.squashfs" | cut -d' ' -f1) SHA_ZERO_PMTOOLS=$(sha256sum "$P/zero40/portmaster/pmtools.squashfs" | cut -d' ' -f1)
export DIATOM_ELF_zero40=$P/diatom
echo "check-payload self-test"
expect 0 "good payload passes" "$CHK" h700="$C"
echo corrupt >>"$P/cores/dsperate_libretro.so"
expect 1 "corrupted core fails" "$CHK" h700="$C"
cp "$V/cores-brick/dsperate_libretro.so" "$P/cores/"
expect 0 "restored payload passes again" "$CHK" h700="$C"
cp "$P/lib/libSDL2-2.0.so.0" "$T/sdl.good"; echo "libSDL2 stale" >"$P/lib/libSDL2-2.0.so.0"
expect 1 "stale/unpatched h700 SDL (no SDL_PANEL_CCW, wrong pin) fails" "$CHK" h700="$C"
cp "$T/sdl.good" "$P/lib/libSDL2-2.0.so.0"
echo "lib32 stale" >"$P/lib32/libSDL2-2.0.so.0"
expect 1 "h700 lib32 SDL without SDL_PANEL_CCW fails" "$CHK" h700="$C"
echo "libSDL2 SDL_PANEL_CCW 32" >"$P/lib32/libSDL2-2.0.so.0"
echo "libSDL2 SDL_PANEL_CCW but not the pinned build" >"$P/lib/libSDL2-2.0.so.0"
expect 1 "h700 SDL with PANEL but off the pin fails" "$CHK" h700="$C"
cp "$T/sdl.good" "$P/lib/libSDL2-2.0.so.0"
expect 0 "good SDL restored passes" "$CHK" h700="$C"
pmtools /mnt/SDCARD/TortOS/lib/libSDL2-2.0.so.0
expect 1 "h700 tools image from before the folder rename fails" "$CHK" h700="$C"
pmtools /mnt/SDCARD/plorpOS/lib/libSDL2-2.0.so.0
expect 0 "rebuilt tools image passes" "$CHK" h700="$C"
expect 0 "zero40 with the pinned PortMaster squashfs passes" "$CHK" zero40="$C"
echo "rebuilt from apt" >"$P/zero40/portmaster/lib32.squashfs"
expect 1 "zero40 with a rebuilt lib32.squashfs fails" "$CHK" zero40="$C"
echo "lib32 pinned" >"$P/zero40/portmaster/lib32.squashfs"
echo "rebuilt" >"$P/zero40/portmaster/pmtools.squashfs"
expect 1 "zero40 with a rebuilt pmtools.squashfs fails" "$CHK" zero40="$C"
echo "pmtools pinned" >"$P/zero40/portmaster/pmtools.squashfs"
rm "$P/zero40/portmaster/loop.ko"
expect 1 "zero40 without loop.ko fails" "$CHK" zero40="$C"
echo "loop.ko" >"$P/zero40/portmaster/loop.ko"
expect 0 "zero40 restored passes" "$CHK" zero40="$C"
mv "$P/plorpos-video" "$T/pv"
expect 1 "dropped video player fails" "$CHK" h700="$C"
mv "$T/pv" "$P/plorpos-video"
mv "$P/bezels" "$T/bz"
expect 1 "dropped bezels fail" "$CHK" h700="$C"
mv "$T/bz" "$P/bezels"
echo "[ForceMax60FPS]" >"$C/Bios/PPSSPP/compat.ini"
expect 1 "an older PPSSPP's compat.ini fails" "$CHK" h700="$C"
cp "$V/ppsspp-assets/compat.ini" "$C/Bios/PPSSPP/"
sed -i '/Dreamcast/d' "$P/systems.cfg"
expect 1 "dropped shelf fails" "$CHK" h700="$C"
# PICO-8: never its own files, and on the Flip the core with its shim, as cores.lock has them
mkdir -p "$T/flip/plorpOS/cores" "$T/flip/plorpOS/bezels/gb" "$T/rc/mk/flip-cores"; F=$T/flip/plorpOS
echo 'sys|Game Boy|x|gambatte' >"$F/systems.cfg"
for f in tortos.elf diatom bezels/gb/side.bez bezels/CREDITS.md cores/gambatte_libretro.so cores/pico8_native_libretro.so cores/pico8_native_shim32.so; do echo "$f" >"$F/$f"; done
for c in pico8_native:pico8_native_libretro.so pico8_native_shim32.so:pico8_native_shim32.so; do
	printf '%s\t%s\n' "${c%%:*}" "$(md5sum <"$F/cores/${c##*:}" | cut -d' ' -f1)"
done >"$T/rc/mk/flip-cores/cores.lock"
export DIATOM_ELF_miyoominiflip=$F/diatom
expect 0 "the Flip with native PICO-8's core and shim passes" "$CHK" miyoominiflip="$T/flip"
mv "$F/cores/pico8_native_shim32.so" "$T/shim"
expect 1 "the Flip without the shim fails" "$CHK" miyoominiflip="$T/flip"
mv "$T/shim" "$F/cores/pico8_native_shim32.so"
mkdir -p "$T/flip/Bios"; echo x >"$T/flip/Bios/pico8_dyn"
expect 1 "PICO-8 itself in a payload fails" "$CHK" miyoominiflip="$T/flip"
rm -rf "$T/rc/vendor"; unset SHA_ZERO_LIB32 SHA_ZERO_PMTOOLS SHA_SDL_H700 SHA_ARQN64 SHA_FLYCASTROPHE SHA_PPSSPP SHA_POKEDAISY_DS SHA_DSPERATE_BRICK SHA_FAKE08 SHA_ARQATR
# every pin must parse from the real mk/: exit 1 (artifact missing), never 2 (no pin)
MK_DIR=$ROOT/mk expect 1 "all pins parse from mk/" "$CHK" h700="$T/none"
[ $FAIL = 0 ] && echo "ok: check-payload self-test passed" || { echo "check-payload self-test FAILED" >&2; exit 1; }
