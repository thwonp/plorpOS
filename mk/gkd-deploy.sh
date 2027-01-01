#!/bin/sh
# Push a build to the GKD 350H Ultra over ssh (key auth; ROCKNIX). The GKD's
# counterpart of mk/adb-deploy.sh.
#
# Everything lives on the SD card, mounted by ROCKNIX at /storage/games-external
# (and again at /storage/roms). Binaries go in under a new name and are renamed
# over the old, so a running launcher or diatom is not in the way; the new one
# runs from its next start. Nothing is restarted.
#
# boot installs the switch from ES to plorpOS: sd/gkd/launch.sh on the card and
# the systemd drop-ins under sd/gkd/system.d in /storage/.config/system.d. It
# takes effect at the next boot. Card out = stock ES; delete the drop-ins
# (the plorpos.conf files) to remove it for good.
#
# Usage: mk/gkd-deploy.sh [elf|res|vendor|diatom|boot]
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/mk/plorpos-files.sh"
WHAT=${1:-elf}
GKD=${GKD:-root@192.168.0.55}
CARD=/storage/games-external
P=$CARD/plorpOS

S="ssh -o ConnectTimeout=5 $GKD"
$S true 2> /dev/null || { echo "no GKD over ssh at $GKD"; exit 1; }

# The card, not the directory under it: with the card out, /storage/games-
# external is an empty directory on internal storage and a push "succeeds".
$S "grep -q ' $CARD ' /proc/mounts" || {
	echo "!! $CARD is not mounted on the GKD -- nothing was deployed."
	exit 1
}
$S "mkdir -p $P/cards $P/cores $P/res/web $P/shaders"

# scp, not tar: a handful of files, and the card is exFAT, which keeps no
# owners or modes for tar to restore (its fmask leaves every file executable).
put() { scp -q -r "$@"; }
# One binary, to $P/<name>, around whatever is running it.
swap() { put "$1" "$GKD:$P/$2.new" && $S "mv -f $P/$2.new $P/$2"; }

case $WHAT in elf)
	[ -f "$ROOT/build/gkd/tortos.elf" ] || { echo "run make PLATFORM=gkd first"; exit 1; }
	swap "$ROOT/build/gkd/tortos.elf" tortos.elf
	# The DS and Ports shelves as on the Rotate (plorpos-46o.4, .5), and the N64, Dreamcast and PSP ones unless
	# GLES_GKD=0 (the release gate in mk/payload.sh, plorpos-0spp.26).
	cat "$ROOT/config/systems.cfg" "$ROOT/config/systems-rotate.cfg" | { [ "${GLES_GKD:-1}" = 1 ] && cat || grep -Ev '^sys\|(Nintendo 64|Dreamcast|PSP)\|'; } | $S "cat > $P/systems.cfg"
	$S "mkdir -p $P/gkd/portmaster"
	put "$ROOT/sd/gkd/portmaster/"* "$ROOT/vendor/portmaster/PortMaster.zip" "$GKD:$P/gkd/portmaster/"
	put "$ROOT/build/gkd/portfullscreen.so" "$GKD:$P/gkd/portmaster/"
	echo "  + launcher, PortMaster runner"
	# Muse runs until it is told to quit or dies; the launcher starts the new
	# one the next time it finds no socket.
	swap "$ROOT/build/gkd/muse" muse
	swap "$ROOT/build/gkd/musectl" musectl
	swap "$ROOT/build/gkd/plorpos-video" plorpos-video
	echo "  + muse, musectl"
	# Tailscale (plorpos-8ns.5): a running daemon keeps the old binary until
	# it is switched off and on.
	if [ -f "$ROOT/build/gkd/tailscaled" ]; then
		swap "$ROOT/build/gkd/tailscaled" tailscaled
		put "$ROOT/sd/tortos/tailscale.sh" "$ROOT/build/gkd/LICENSE-tailscale.md" "$GKD:$P/"
		echo "  + tailscaled, tailscale.sh"
	fi
	# Syncthing (plorpos-5jh), the same way.
	if [ -f "$ROOT/build/syncthing-arm64/syncthing" ]; then
		swap "$ROOT/build/syncthing-arm64/syncthing" syncthing
		put "$ROOT/sd/tortos/syncthing.sh" "$ROOT/build/syncthing-arm64/LICENSE-syncthing.md" "$GKD:$P/"
		echo "  + syncthing, syncthing.sh"
	fi
esac
case $WHAT in res)
	put "$ROOT/res/cards/"* "$GKD:$P/cards/"
	put "$ROOT/res/fonts/menu.ttf" "$ROOT/res/fonts/head.ttf" "$ROOT/res/fonts/josefin.ttf" "$ROOT/res/fonts/lato.ttf" "$ROOT/res/fonts/jp.ttf" "$ROOT/res/ssl/cacert.pem" "$ROOT/res/singles.png" "$GKD:$P/"
	put "$ROOT/res/web/"* "$GKD:$P/res/web/"
	put "$ROOT/res/fbneo-titles.tsv" "$GKD:$P/res/"
	put "$ROOT/res/fonts/menu.ttf" "$GKD:$P/res/web/menu.ttf"
	# diatom's GLSL passes and the in-game menu's list of them (plorpos-gkd.72)
	put "$ROOT/res/shaders/"* "$GKD:$P/shaders/"
	T=$(mktemp -d); plorpos_bezels "$T" gkd; put "$T/bezels" "$GKD:$P/"; rm -rf "$T"
	echo "  + assets"
esac
case $WHAT in diatom)
	D=${DIATOM_ELF:-$ROOT/../diatom/build/gkd/diatom}
	[ -f "$D" ] || { echo "no diatom at $D (set DIATOM_ELF)"; exit 1; }
	swap "$D" diatom
	echo "  + diatom"
esac
case $WHAT in boot)
	put "$ROOT/sd/gkd/launch.sh" "$GKD:$P/"
	$S "mkdir -p /storage/.config/system.d"
	put "$ROOT/sd/gkd/system.d/"* "$GKD:/storage/.config/system.d/"
	$S "systemctl daemon-reload"
	echo "  + boot (from the next boot)"
esac
case $WHAT in vendor)
	put "$ROOT/vendor/cores/"* "$GKD:$P/cores/"
	# The GKD's own builds; DSperate itself comes from cores-brick below (one core everywhere).
	put "$ROOT/vendor/cores-gkd/"* "$GKD:$P/cores/"
	# The GB/GBC and GBA defaults since plorpos-881, built for every aarch64
	# port (mk/build-gambatte-core.sh, mk/fetch-armgba-core.sh), and the
	# PokeDaisy cores the Core rows switch to (ALT_CORES): mk/payload.sh ships
	# them all to the GKD from cores-brick too - without them a game turned to
	# PokeDaisy fails with core_missing (plorpos-49j).
	put "$ROOT/vendor/cores-brick/dsperate_libretro.so" "$ROOT/vendor/cores-brick/gambatte_libretro.so" "$ROOT/vendor/cores-brick/armgba_libretro.so" \
	    "$ROOT/vendor/cores-brick/pokedaisy_gba_libretro.so" "$ROOT/vendor/cores-brick/pokedaisy_gbc_libretro.so" \
	    "$ROOT/vendor/cores-brick/pokedaisy_ds_libretro.so" "$ROOT/vendor/cores-brick/arq_snes_libretro.so" \
	    "$ROOT/vendor/cores-brick/yabanjin_libretro.so" "$ROOT/vendor/cores-brick/arq_atr_libretro.so" \
	    "$ROOT/vendor/cores-brick/pico8_native_libretro.so" "$ROOT/vendor/cores-brick/pico8_native_shim64.so" "$GKD:$P/cores/"
	$S "mkdir -p $P/pico8"
	put "$ROOT/vendor/pico8-sdl2/"* "$GKD:$P/pico8/"   # native PICO-8's SDL2 (mk/build-pico8-sdl2.sh)
	echo "  + cores"
esac
$S sync
echo "deployed '$WHAT' to $GKD"
