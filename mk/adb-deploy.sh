#!/bin/sh
# Push a build to the device over ADB-USB. No card pulling, no WiFi, no SSH.
#
# The TrimUI exposes "TRIMUI ADB" over USB whenever it is powered on, including
# when it has fallen back to stock. The SD card has to be IN the device and
# mounted at /mnt/SDCARD -- that is where everything lives.
#
# Usage: mk/adb-deploy.sh [all|elf|res|diatom]
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/mk/plorpos-files.sh"
WHAT=${1:-all}
P=/mnt/SDCARD/plorpOS
case $WHAT in elf|all)
	[ -f "$ROOT/build/pmtools.squashfs" ] || { echo "run mk/build-pmtools-brick.sh first"; exit 1; }
	[ -f "$ROOT/vendor/portmaster/PortMaster.zip" ] || { echo "run mk/fetch-vendor.sh first"; exit 1; }
esac

# Pick the TrimUI out of whatever else is plugged in.
SER=${ADB_SERIAL:-$(adb devices | awk '/\tdevice$/{print $1}' | while read s; do
	if adb -s "$s" shell 'grep -qi TG.040 /proc/cpuinfo && echo yes' 2>/dev/null | grep -q yes; then
		echo "$s"; break
	fi
done)}
[ -n "$SER" ] || { echo "no TrimUI found over adb (is it powered on?)"; exit 1; }
A="adb -s $SER"

# Is the card actually mounted? This has to be judged by OUTPUT, not by an exit
# status: `adb shell` returns 0 regardless of what the remote command exited
# with, so the obvious `adb shell '... | grep -q ...' || exit 1` guard is
# silently always-true. With the card dropped off the bus, that guard waves the
# deploy through and every file lands in the RAM overlay under the empty
# mountpoint -- reporting success and changing nothing.
case "$($A shell 'mount | grep -q " /mnt/SDCARD " && echo MOUNTED')" in
*MOUNTED*) ;;
*)
	echo "!! /mnt/SDCARD is not mounted on the device -- nothing was deployed."
	echo "   Anything written there now would go to RAM, not the card."
	echo "   Reseat the SD card and reboot the device, then run this again."
	exit 1
	;;
esac

$A shell "mkdir -p $P/cards $P/cores $P/lib $P/bin /mnt/SDCARD/.tmp_update \
          /mnt/SDCARD/.userdata/shared /mnt/SDCARD/.system/res" > /dev/null

case $WHAT in elf|all)
	[ -f "$ROOT/build/tortos.elf" ] || { echo "run make first"; exit 1; }
	$A push "$ROOT/build/tortos.elf"        "$P/" > /dev/null
	$A push "$ROOT/build/setbright"         "$P/" > /dev/null
	# Muse and its test client, as `make deploy` ships them. They were missing
	# here, and until 2026-09-25 the card ran a daemon built before the last
	# change to its source. A running Muse keeps the binary it started with -
	# it outlives the launcher - so a new one takes effect when that daemon is
	# stopped.
	$A push "$ROOT/build/muse"              "$P/" > /dev/null
	# Its FFmpeg with TLS, the H700's build (plorpos-5eq.2; mk/payload.sh).
	# Pushed aside and renamed: a running Muse has the old ones mapped.
	for l in libavformat.so.60 libavcodec.so.60 libavfilter.so.9 libswresample.so.4 libavutil.so.58; do
		f=$(readlink -f "$ROOT/sysroot-h700/usr/lib/$l")
		[ -f "$f" ] || { echo "no $l; run mk/fetch-h700-sysroot.sh" >&2; exit 1; }
		$A push "$f" "$P/lib/$l.new" > /dev/null
		$A shell "mv -f $P/lib/$l.new $P/lib/$l"
	done
	for t in COPYING.LGPLv3 COPYING.GPLv3 LICENSE.mbedtls; do
		$A push "$ROOT/sysroot-h700/usr/lib/$t" "$P/lib/" > /dev/null
	done
	$A push "$ROOT/build/musectl"           "$P/" > /dev/null
	$A push "$ROOT/build/plorpos-video"     "$P/" > /dev/null
	# Tailscale (plorpos-8ns.7), around a running daemon, which keeps the old
	# binary until it is switched off and on.
	if [ -f "$ROOT/build/tailscaled" ]; then
		$A push "$ROOT/build/tailscaled" "$P/tailscaled.new" > /dev/null
		$A shell "mv -f $P/tailscaled.new $P/tailscaled"
		$A push "$ROOT/sd/tortos/tailscale.sh" "$ROOT/build/LICENSE-tailscale.md" "$P/" > /dev/null
	fi
	# Syncthing (plorpos-5jh), the same way.
	if [ -f "$ROOT/build/syncthing-arm64/syncthing" ]; then
		$A push "$ROOT/build/syncthing-arm64/syncthing" "$P/syncthing.new" > /dev/null
		$A shell "chmod +x $P/syncthing.new && mv -f $P/syncthing.new $P/syncthing"
		$A push "$ROOT/sd/tortos/syncthing.sh" "$ROOT/build/syncthing-arm64/LICENSE-syncthing.md" "$P/" > /dev/null
	fi
	$A push "$ROOT/build/btplayer"          "$P/" > /dev/null
	$A push "$ROOT/build/pico8sdl.so"       "$P/" > /dev/null
	# systems.cfg only. tortos.cfg, coreopts.cfg and turbo.cfg are compiled
	# into the launcher and seed the settings database, so there is nothing
	# left to push - and pushing a stale copy would leave a file on the card
	# that looks like configuration and is read by nothing.
	$A push "$ROOT/config/systems.cfg"      "$P/" > /dev/null
	# The same Ports payload as the Brick release zip.
	$A shell "mkdir -p $P/brick/portmaster /mnt/SDCARD/Roms/Ports" > /dev/null
	$A push "$ROOT/sd/brick/portmaster/." "$P/brick/portmaster/" > /dev/null
	$A push "$ROOT/sd/portmaster/pm-runtimes.py" "$ROOT/vendor/portmaster/PortMaster.zip" "$ROOT/build/pmtools.squashfs" "$P/brick/portmaster/" > /dev/null
	# Through a file: a pipe into `adb shell cat` can wait for an EOF that never comes.
	ROWS=$(mktemp)
	grep -E '^sys\|(Nintendo DS|PSP|Ports)\|' "$ROOT/config/systems-rotate.cfg" > "$ROWS"
	$A push "$ROWS" /tmp/rows.cfg > /dev/null
	$A shell "cat /tmp/rows.cfg >> $P/systems.cfg; rm -f /tmp/rows.cfg"
	rm -f "$ROWS"
	$A push "$ROOT/sd/tortos/launch.sh"     "$P/" > /dev/null
	$A push "$ROOT/sd/tortos/bt-alsa.sh"    "$P/" > /dev/null
	$A push "$ROOT/sd/tortos/radio.sh"      "$P/" > /dev/null
	$A shell "mkdir -p $P/pico8" > /dev/null
	$A push "$ROOT/sd/tortos/pico8/wget"    "$P/pico8/" > /dev/null
	$A push "$ROOT/sd/.tmp_update/updater"   /mnt/SDCARD/.tmp_update/ > /dev/null
	$A push "$ROOT/sd/.tmp_update/tg3040.sh" /mnt/SDCARD/.tmp_update/ > /dev/null
	$A shell "chmod +x $P/tortos.elf $P/setbright $P/muse $P/musectl $P/plorpos-video $P/btplayer $P/launch.sh $P/pico8/wget \
	          /mnt/SDCARD/.tmp_update/updater /mnt/SDCARD/.tmp_update/tg3040.sh"
	echo "  + launcher"
esac
case $WHAT in res|all)
	$A push "$ROOT/res/cards/."             "$P/cards/" > /dev/null
	$A push "$ROOT/res/fonts/menu.ttf"      "$P/" > /dev/null
	$A push "$ROOT/res/fonts/head.ttf"      "$P/" > /dev/null   # the heading face (ui.c)
	$A push "$ROOT/res/fonts/josefin.ttf"   "$P/" > /dev/null   # UI Settings > Font
	$A push "$ROOT/res/fonts/lato.ttf"      "$P/" > /dev/null
	$A push "$ROOT/res/fonts/jp.ttf"        "$P/" > /dev/null   # Japanese (plorpos-g8i)
	$A push "$ROOT/res/singles.png"         "$P/" > /dev/null
	# Over The Hare's page, served off the card so it can be restyled without
	# a rebuild. The font goes in twice rather than being kept in the repo
	# twice: the launcher reads $P/menu.ttf and a browser asks for
	# /web/menu.ttf, and one copy in git is worth two on a 117 GB card.
	$A shell "mkdir -p $P/res/web" > /dev/null
	$A push "$ROOT/res/web/."               "$P/res/web/" > /dev/null
	$A push "$ROOT/res/fonts/menu.ttf"      "$P/res/web/menu.ttf" > /dev/null
	# The bootloader splash and the pic2fb splash. launch.sh installs these
	# when its BOOT_ART differs from the one in .bootlogo_applied /
	# .splash_applied, so a new picture needs BOOT_ART bumped too.
	$A push "$ROOT/res/boot/bootlogo.bmp"   "$P/" > /dev/null
	$A push "$ROOT/res/boot/splash.png"     "$P/" > /dev/null
	# The device has curl and OpenSSL but no trust store, so without this
	# every HTTPS request fails verification - see res/ssl/README.md.
	$A push "$ROOT/res/ssl/cacert.pem"      "$P/" > /dev/null
	T=$(mktemp -d); plorpos_bezels "$T"
	$A shell "mkdir -p $P/bezels" > /dev/null
	$A push "$T/bezels/."                   "$P/bezels/" > /dev/null
	rm -rf "$T"
	echo "  + assets"
esac
case $WHAT in diatom|all)
	D=${DIATOM_ELF:-$ROOT/../diatom/build/brick/diatom}
	[ -f "$D" ] || { echo "no diatom at $D (set DIATOM_ELF)"; exit 1; }
	$A push "$D" "$P/diatom" > /dev/null
	$A shell "chmod +x $P/diatom"
	echo "  + diatom"
esac
case $WHAT in vendor)
	$A push "$ROOT/vendor/cores/."  "$P/cores/" > /dev/null
	$A push "$ROOT/vendor/cores-brick/." "$P/cores/" > /dev/null   # the DS (plorpos-reo.21)
	$A shell "mkdir -p $P/cores/arqn64-shaders"
	$A push "$ROOT/mk/n64-packs/ge8300-1.19/." "$P/cores/arqn64-shaders/" > /dev/null   # arqN64's ready-made GPU programs
	$A shell "mkdir -p $P/pico8" > /dev/null
	$A push "$ROOT/vendor/pico8-sdl2/." "$P/pico8/" > /dev/null    # native PICO-8's SDL2 (mk/build-pico8-sdl2.sh)
	echo "  + cores and runtime"
esac
$A shell sync
# Does the card name a core it does not have?
#
# `vendor` is its own case and is NOT part of `all`, deliberately: 28MB of
# cores do not belong in every deploy. The gap was that nothing checked, so
# adding a system to systems.cfg and running `make adb` left a shelf that
# scanned, counted its games and opened onto nothing - which looked like a
# working system rather than a missing file.
#
# mk/payload.sh already refuses a card in this state; this is the same
# question asked of the device, and it warns rather than failing because the
# push has already happened by the time it can be asked.
# Piped through cat ON THE DEVICE: busybox ls colorizes when it thinks it has
# a terminal, and adb shell looks like one, so the names come back wrapped in
# escape codes and every comparison fails. That reads as "no cores on the
# card" - a warning that is always wrong is worse than no warning.
have=$($A shell "ls $P/cores/ 2>/dev/null | cat" | tr -d '\r')
missing=
for core in $(awk -F'|' '$1=="sys"{gsub(/^[ \t]+|[ \t]+$/,"",$4); print $4}' \
              "$ROOT/config/systems.cfg" | sort -u); do
	echo "$have" | grep -qx "${core}_libretro.so" || missing="$missing $core"
done
if [ -n "$missing" ]; then
	echo "!! the card's systems.cfg names cores it does not have:$missing"
	echo "   those shelves will scan and count games and open onto nothing."
	echo "   run: make adb-vendor"
fi

echo "deployed '$WHAT' to $SER"
