#!/bin/sh
# plorpOS on an Anbernic H700 under BaseOS (plorpos-7ny). Copied to the card as
# System/launch_frontend.sh, which BaseOS's frontend-session runs through
# /bin/sh from /mnt/sdcard, with its output in /tmp/generic.log.
#
# THIS SCRIPT MUST NOT EXIT. busybox init respawns frontend-session when it
# does, and a launcher that cannot start would then loop forever. So a failing
# launcher ends in a sleep, with the reason in the log.
SD=/mnt/SDCARD
DIR=$SD/plorpOS
# Power cut between the update's two renames: the old version goes back, and
# the update starts over (plorpos-0spp.71, ota.sh).
[ -d "$SD/plorpOS" ] || mv "$SD/plorpOS.prev" "$SD/plorpOS" 2> /dev/null
# TortOS/ on a card the rename has not reached yet (plorpos-nzi).
[ -d "$DIR" ] || DIR=$SD/TortOS
# Check for update's download goes in before anything in plorpOS/ starts, and
# this script starts again as the update has it (plorpos-koo, ota.sh).
[ -f "$SD/.ota/ready" ] && sh "$DIR/ota.sh" apply "$SD" && exec /bin/sh "$0" "$@"

# Which device: BaseOS writes it at build time. The userdata directory is per
# device, so one card can move between H700s without mixing their settings.
DEVICE=rgsp
[ -f /etc/baseos-release ] && . /etc/baseos-release && DEVICE=${BASEOS_DEVICE:-rgsp}
export TORTOS_USERDATA=$SD/.userdata/$DEVICE
# A portrait panel shown landscape (the RG28XX's 480x640, plorpos-7ny.44): our
# SDL's GLES2 renderer and Diatom turn every frame onto it by this.
[ -n "${BASEOS_PANEL_ROTATION_CCW:-}" ] && [ "$BASEOS_PANEL_ROTATION_CCW" != 0 ] &&
	export SDL_PANEL_CCW=$BASEOS_PANEL_ROTATION_CCW
export HOME=$TORTOS_USERDATA
# Our SDL2: BaseOS has no aarch64 one (mk/fetch-h700-sysroot.sh).
export LD_LIBRARY_PATH=$DIR/lib
LOGS=$TORTOS_USERDATA/logs
LOG=$LOGS/tortos.log
# For radio.sh and bt-alsa.sh, here and in plat_sleep()'s shell, which sees
# only the launcher's environment. Bonds live where BaseOS's bluetoothd keeps
# them (/var/lib/bluetooth -> /data/bluetooth); bt-alsa.sh's guess would miss.
export TORTOS_DIR=$DIR USERDATA_PATH=$TORTOS_USERDATA LOGS_PATH=$LOGS
export TORTOS_BT_BONDS=/var/lib/bluetooth
# .asoundrc as a top-level config file, so a headset paired after Diatom or
# Muse opened ALSA is found at their next open (the Brick's launch.sh says
# how that was measured). alsa.conf still loads BaseOS's own asound.conf.
export ALSA_CONFIG_PATH=/usr/share/alsa/alsa.conf:$HOME/.asoundrc
# Into the log, without the bluealsa ALSA plugin's debug lines: BaseOS ships
# a debug build, ~20 `[pid] D: ...` lines on every open and close of a
# headset. awk with fflush so the rest still lands line by line.
logf() { awk '!/^\[[0-9]+\] D: /{ print; fflush() }' >> "$LOG"; }
mkdir -p "$LOGS" "$SD/Bios" "$SD/Saves" "$SD/Roms" "$SD/.userdata/shared"
# A card that cannot be written (plorpos-0spp.74): the log goes to RAM. A
# failed redirect on ":" would end this script, and nothing would start.
true 2> /dev/null >> "$LOG" || LOG=/tmp/tortos.log
# Emptied first: this kernel's exFAT never frees a file that mv replaced (src/replace.h).
[ -f "$LOG.1" ] && : > "$LOG.1"
[ -f "$LOG" ] && mv -f "$LOG" "$LOG.1"
: > "$LOG"
echo "plorpOS on $BASEOS_MODEL, BaseOS $BASEOS_VERSION, uptime $(cut -d' ' -f1 /proc/uptime)" >> "$LOG"
# The install folder's rename (plorpos-nzi): what is left of TortOS/ moves in.
[ -f "$SD/plorpOS/folder-move.sh" ] && sh "$SD/plorpOS/folder-move.sh" "$SD" >> "$LOG" 2>&1

# Wi-Fi as the player left it (boot.env, which the launcher writes on every
# change): join the saved networks in the background, so the shelf never waits
# for a radio that can take until ~7 s uptime. The lease is asked for only once
# the link is up - asked earlier, udhcpc burns its tries on a dead link. The
# launcher does the same from then on (src/wifi.c).
WIFI=0
[ -f "$TORTOS_USERDATA/boot.env" ] && . "$TORTOS_USERDATA/boot.env"
WPA_CONF=$TORTOS_USERDATA/wpa_supplicant.conf
# Network time with Wi-Fi (plorpos-2wl.25): BaseOS's ntpd supervisor waits for
# the link itself. A never-set clock reads 1970, and every https download fails
# until it is right. Off with Wi-Fi off; the launcher switches it with Wi-Fi.
if [ -x /usr/bin/timedatectl ]; then
	if [ "$WIFI" = 1 ]; then timedatectl set-ntp true; else timedatectl set-ntp false; fi > /dev/null 2>&1 &
fi
if [ "$WIFI" = 1 ] && [ -f "$WPA_CONF" ] && [ -z "$PLORPOS_RESTART" ]; then
	(
		i=0
		while [ ! -e /sys/class/net/wlan0 ] && [ $i -lt 25 ]; do sleep 1; i=$((i + 1)); done
		wpa_supplicant -B -D nl80211,wext -i wlan0 -C /run/wpa_supplicant -c "$WPA_CONF" || exit
		i=0
		until wpa_cli -p /run/wpa_supplicant -i wlan0 status 2> /dev/null | grep -q '^wpa_state=COMPLETED'; do
			[ $i -ge 20 ] && exit
			sleep 1; i=$((i + 1))
		done
		udhcpc -i wlan0 -S -t 5 -T 7 -b -q
	) > /dev/null 2>&1 &
fi

# USB DACs on the RG35XX H and RG35XX SP (plorpos-2wl.15): their stock kernels
# have no USB audio; the RG SP's has it built in (so /sys/module has it). The
# modules match only this 4.9.170 build, and insmod refuses any other. In the
# background: a DAC already plugged in is probed when the module arrives.
if [ ! -d /sys/module/snd_usb_audio ] && [ "$(uname -r)" = 4.9.170 ]; then
	(
		for m in snd-hwdep snd-usbmidi-lib snd-usb-audio; do
			insmod "$DIR/h700/usb-audio/$m.ko" || { echo "usb audio: $m did not load"; exit; }
		done
		echo "usb audio: modules loaded"
	) >> "$LOG" 2>&1 &
fi

# USB Wi-Fi and Bluetooth adapters (plorpos-7ny.46): the stock kernel has no
# driver for any dongle. btusb (+ its helpers) and the USB Wi-Fi drivers -
# rtl8xxxu (RTL8188EU/CU/FU, 8192CU/EU/FU, 8723AU/BU, 8710BU), rt2800usb
# (RT2870/3070/3572/5370..), mt7601u, ath9k_htc (AR9271/7010) - are loaded for
# whatever is plugged in, now or later; the kernel binds a dongle to its
# driver when it appears (mk/usb-modules builds them). The
# firmware sits in plorpOS/firmware: the kernel looks there first and then in
# /lib/firmware, so the system's own firmware still loads. 4.9.170 only: insmod
# refuses a module built for another kernel. In the background, like the DACs.
if [ "$(uname -r)" = 4.9.170 ] && [ -d "$DIR/h700/usb-radio" ]; then
	(
		fwp=/sys/module/firmware_class/parameters/path
		# printf, not echo: the parameter keeps a raw string, newline and all, and
		# a path ending in one finds no file (measured 2026-11-30: error -2).
		[ -z "$(cat $fwp 2> /dev/null)" ] && printf %s "$DIR/firmware/" > $fwp 2> /dev/null
		for m in btintel btbcm btrtl btusb rtl8xxxu mt7601u rt2x00lib rt2x00usb rt2800lib rt2800usb ath ath9k_hw ath9k_common ath9k_htc; do
			[ -d /sys/module/$m ] && continue
			insmod "$DIR/h700/usb-radio/$m.ko" || echo "usb radio: $m did not load"
		done
		# The big Realtek drivers on demand (usb-radio/hotplug.sh): the kernel's
		# helper path is unused on BaseOS (it names a /sbin/hotplug that is not
		# there), so it is ours until the next boot; printf, as above. Then one
		# pass for a dongle that is already in.
		hp=$(cat /proc/sys/kernel/hotplug 2> /dev/null)
		if [ -z "$hp" ] || [ ! -e "$hp" ]; then
			printf %s "$DIR/h700/usb-radio/hotplug.sh" > /proc/sys/kernel/hotplug
			for f in /sys/bus/usb/devices/*/modalias; do
				ACTION=add MODALIAS=$(cat "$f") sh "$DIR/h700/usb-radio/hotplug.sh"
			done
		fi
		echo "usb radio: modules loaded"
	) >> "$LOG" 2>&1 &
fi

# Bluetooth as the player left it, off unless asked for (battery), in the
# background: the attach and bluetoothd take seconds. radio.sh says the rest.
# After the USB radio modules start loading, so a Bluetooth dongle plugged in
# at boot has btusb by the time bt_on looks for it.
[ -f "$DIR/radio.sh" ] && . "$DIR/radio.sh"
[ "$BLUETOOTH" = 1 ] && [ -z "$PLORPOS_RESTART" ] && bt_on > /dev/null 2>&1 &

export TORTOS_DIATOM_SOCKET=/tmp/diatom.sock
# Native PICO-8 in Diatom (pico8_native_libretro.so reads these at each start; plorpos-prsg.3): its own folder, the
# carts' root, wget, an SDL2 without a screen. Before Diatom and the launcher start: both need them.
export P8N_HOME="$SD/Saves/pico-8" P8N_ROOT="$SD/Roms/Pico-8" P8N_PATH="$DIR/pico8" P8N_LIBS="$DIR/pico8"
# Saves/pico-8 where it is a directory, else Saves/Pico-8: on FAT32 a mkdir of the first collides with fake08's (plorpos-prsg.4).
[ -d "$P8N_HOME" ] || P8N_HOME="$SD/Saves/Pico-8"
start_resident() {
	pidof diatom > /dev/null && return
	[ -x "$DIR/diatom" ] || return
	rm -f "$TORTOS_DIATOM_SOCKET"
	# Idle I/O class (the card is on CFQ): its premap of every core reads
	# ~1.8 s of fbneo alone off the card at boot, beside the launcher's own
	# start, and put the shelf up 2184 ms after the launcher began instead of
	# 1615 (plorpos-7ny.8). Idle only yields while someone else reads; in a
	# game the launcher reads nothing.
	ionice -c 3 "$DIR/diatom" --socket "$TORTOS_DIATOM_SOCKET" --cores "$DIR/cores" \
		--save "$SD/Saves" --system "$SD/Bios" 2>&1 &   # into the loop's logf, below
}

# The rollback (plorpos-koo) restarts plorpOS, not the device: what runs from
# plorpOS/ stops, then this script starts again from the top. Wi-Fi, Bluetooth
# and the modules are the system's and stay up (PLORPOS_RESTART).
restart_plorpos() {
	sh "$DIR/syncthing.sh" stop
	sh "$DIR/tailscale.sh" stop
	killall muse btplayer diatom 2> /dev/null
	i=0
	while pidof diatom > /dev/null && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
	rm -f /tmp/tortos_reboot
	sync
	export PLORPOS_RESTART=1
	exec /bin/sh "$SD/System/launch_frontend.sh"
}
# Restart to install (plorpos-koo.7): a real reboot, the update installed at
# the top of this script. Not BaseOS's reboot: its shutdown (rcK, then init's
# kill sweep) leaves the RG35XX SP black until reset, modules loaded or not
# (2wl.18), while the kernel's restart called directly came back 3/3 there -
# NextUI's way, and BaseOS's own lab restart on the RG40XX V. So: plorpOS
# stopped, the log closed, every disk read-only, then the kernel restart.
reboot_device() {
	sh "$DIR/syncthing.sh" stop
	sh "$DIR/tailscale.sh" stop
	killall muse btplayer diatom 2> /dev/null
	i=0
	while pidof diatom > /dev/null && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
	rm -f /tmp/tortos_reboot
	echo "reboot: uptime $(cut -d' ' -f1 /proc/uptime)"
	# The loop's output is logf's only writer: closed, awk ends and lets go of
	# the log, the card's last open file for writing.
	exec > /dev/null 2>&1
	sleep 0.3
	sync
	mount -o remount,ro "$(readlink -f "$SD")"   # /mnt/SDCARD is a link
	mount -o remount,ro /data
	mount -o remount,ro /
	sync
	exec /usr/bin/busybox reboot -f
}
rm -f /tmp/tortos_poweroff /tmp/tortos_reboot
cd "$DIR" || { echo "no $DIR" >> "$LOG"; while :; do sleep 3600; done; }
FAILS=0
# One PCM per bonded headset, BEFORE the first start_resident: alsa-lib reads
# its config at the first open.
bt_write_asoundrc
# One filter for the whole loop, not one per launcher run: Muse, which the
# launcher starts and which outlives it, inherits that output. A filter per
# run waited for Muse to let go of it, so after the launcher exited the loop
# never got as far as poweroff (2026-10-06).
while :; do
	start_resident
	START=$(cut -d. -f1 /proc/uptime)
	./tortos.elf
	if [ -f /tmp/tortos_poweroff ]; then
		sync
		exec poweroff        # BaseOS's: the PMIC's own power-off
	fi
	[ -f /tmp/tortos_reboot ] && reboot_device
	END=$(cut -d. -f1 /proc/uptime)
	if [ $((END - START)) -lt 5 ]; then
		FAILS=$((FAILS + 1))
		# An update that never got as far as its first frame, five times: back to
		# the version before it, and a restart into that (plorpos-koo).
		[ $FAILS -ge 5 ] && sh "$DIR/ota.sh" rollback "$SD" && restart_plorpos
		if [ $FAILS -ge 5 ]; then
			echo "launcher failed $FAILS times in a row; idling (see above)"
			killall diatom 2> /dev/null
			while :; do sleep 3600; done
		fi
	else
		FAILS=0
	fi
	sleep 1
done 2>&1 | logf
