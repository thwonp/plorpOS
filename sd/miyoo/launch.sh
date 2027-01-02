#!/bin/sh
# plorpOS's session on the Miyoo Mini Flip (plorpos-f1p): the resident diatom
# and the launcher in a loop, as sd/h700/launch_frontend.sh runs them on the
# H700. Started by the card's boot hook, .tmp_update/updater.
#
# Wi-Fi and ssh come up below, from boot.env's WIFI and SSH.
# Not here yet: sleep and power-off (plorpos-f1p.7).
SD=/mnt/SDCARD
DIR=$SD/plorpOS
# Check for update's download goes in before anything in plorpOS/ starts, and
# this script starts again as the update has it (plorpos-koo, ota.sh).
[ -f "$SD/.ota/ready" ] && sh "$DIR/ota.sh" apply "$SD" && exec /bin/sh "$0" "$@"
export TORTOS_USERDATA=$SD/.userdata/miyooflip
export HOME=$TORTOS_USERDATA
# Ours first (SDL2, FFmpeg), then the firmware's (libmi_* for MI_AO).
export LD_LIBRARY_PATH=$DIR/lib:/config/lib:/customer/lib:/lib
LOGS=$TORTOS_USERDATA/logs
LOG=$LOGS/tortos.log
export TORTOS_DIR=$DIR USERDATA_PATH=$TORTOS_USERDATA LOGS_PATH=$LOGS
mkdir -p "$LOGS" "$SD/Bios" "$SD/Saves" "$SD/Roms" "$SD/.userdata/shared"
# A card that cannot be written (plorpos-0spp.74): the log goes to RAM. A
# failed redirect on ":" would end this script, and nothing would start.
true 2> /dev/null >> "$LOG" || LOG=/tmp/tortos.log
[ -f "$LOG" ] && mv -f "$LOG" "$LOG.1"
echo "plorpOS on the Miyoo Mini Flip, uptime $(cut -d' ' -f1 /proc/uptime)" > "$LOG"
# The install folder's rename (plorpos-nzi): what is left of TortOS/ moves in.
sh "$DIR/folder-move.sh" "$SD" >> "$LOG" 2>&1

# CPU governor: the launcher sets it, per game (plorpos-4ikp).

# Wi-Fi as the player left it (boot.env, which the launcher writes on every
# change; plorpos-f1p.21): join the saved networks in the background, so the
# shelf never waits for the radio. Off, the radio is not even powered. The
# launcher's own wifi_up (src/wifi.c) does the same later from the menu.
WIFI=0 SSH=0
[ -f "$TORTOS_USERDATA/boot.env" ] && . "$TORTOS_USERDATA/boot.env"
WPA_CONF=/appconfigs/wpa_supplicant.conf
if [ "$WIFI" = 1 ] && [ -f "$WPA_CONF" ]; then
	echo "wifi: up at boot (setting on)" >> "$LOG"
	(
		grep -q 8188fu /proc/modules || insmod "$DIR/8188fu.ko"
		/customer/app/axp_test wifion
		sleep 2
		ifconfig wlan0 up
		/customer/app/wpa_supplicant -B -D nl80211 -iwlan0 -c "$WPA_CONF"
		udhcpc -i wlan0 -s /etc/init.d/udhcpc.script
	) > /dev/null 2>&1 &
	# The clock (plorpos-5tm.10): nothing sets it under plorpOS. One ntpd -q
	# sets it and the RTC (UTC) once the lease has a route - BusyBox 1.20's
	# ntpd quits if the name does not resolve yet. As src/wifi.c net_time.
	(
		i=0
		until ip route | grep -q '^default'; do
			[ $i -lt 120 ] || exit
			sleep 1; i=$((i + 1))
		done
		ntpd -n -q -p pool.ntp.org && hwclock -w -u
	) > /dev/null 2>&1 &
else
	echo "wifi: off at boot (WIFI=$WIFI)" >> "$LOG"
fi
# ssh (plorpos-f1p.62.2), off unless switched on in Network Services.
if [ "$SSH" = 1 ]; then
	echo "ssh: on at boot (setting on)" >> "$LOG"
	sh "$DIR/ssh.sh" start
fi

# The vibration motor (plorpos-5tm.6): GPIO 48, active low. Exported as an
# output held high - off - for Diatom to drive; a plain "out" would start it.
MOTOR=/sys/class/gpio/gpio48
[ -d $MOTOR ] || echo 48 > /sys/class/gpio/export
echo high > $MOTOR/direction

export TORTOS_DIATOM_SOCKET=/tmp/diatom.sock
# Native PICO-8 in Diatom (pico8_native_libretro.so reads these at each start; plorpos-prsg.12): the owner's 32-bit
# build, also where pico8_64 is in Bios/ too; its own folder, which fake08 shares here (main.c p8_home); the carts'
# root, wget, our SDL2. Before Diatom and the launcher start: both need them.
export P8N_BIN="$SD/Bios/pico8_dyn" P8N_HOME="$SD/Saves/Pico-8" P8N_ROOT="$SD/Roms/Pico-8" P8N_PATH="$DIR/pico8" P8N_LIBS="$DIR/lib"
start_resident() {
	pidof diatom > /dev/null && return
	# No resident: one that died mid-rumble left the motor on. Stock main
	# does the same "in case app crash".
	echo 1 > $MOTOR/value 2> /dev/null
	[ -x "$DIR/diatom" ] || return
	rm -f "$TORTOS_DIATOM_SOCKET"
	"$DIR/diatom" --socket "$TORTOS_DIATOM_SOCKET" --cores "$DIR/cores" \
		--save "$SD/Saves" --system "$SD/Bios" >> "$LOG" 2>&1 &
}
rm -f /tmp/tortos_poweroff /tmp/tortos_reboot
cd "$DIR" || exit 1
FAILS=0
while :; do
	start_resident
	START=$(cut -d. -f1 /proc/uptime)
	./tortos.elf >> "$LOG" 2>&1
	RC=$?
	# A signal shows as 128 + its number (139 = SIGSEGV); the kernel here
	# logs no user-space faults, so this line is the only record.
	echo "launcher exited $RC" >> "$LOG"
	# The launcher's power-off (a hold, Auto Off, or sleep with no suspend to
	# go to) leaves this flag and exits 0. Without this check the loop just
	# restarted it, and Games Auto-Resume put the game back: the "Quit loop"
	# (plorpos-f1p.20). The same handshake sd/h700/launch_frontend.sh has.
	if [ -f /tmp/tortos_poweroff ]; then
		echo "power off" >> "$LOG"
		killall diatom 2> /dev/null
		sync
		# BusyBox poweroff and reboot only signal init and return: this script
		# must not end, or the boot hook takes that as plorpOS failing and
		# switches the card to the stock MainUI (.tmp_update.off).
		poweroff
		while :; do sleep 10; done
	fi
	if [ -f /tmp/tortos_reboot ]; then   # an installed update (plorpos-koo)
		echo "reboot" >> "$LOG"
		killall diatom 2> /dev/null
		sync
		reboot
		while :; do sleep 10; done
	fi
	END=$(cut -d. -f1 /proc/uptime)
	if [ $((END - START)) -lt 5 ]; then
		FAILS=$((FAILS + 1))
		# An update that never got as far as its first frame, five times: back to
		# the version before it, and a restart into that (plorpos-koo).
		if [ $FAILS -ge 5 ] && sh "$DIR/ota.sh" rollback "$SD" >> "$LOG" 2>&1; then
			killall diatom 2> /dev/null
			sync
			reboot
			while :; do sleep 10; done
		fi
		if [ $FAILS -ge 5 ]; then
			echo "launcher failed $FAILS times in a row; stopping" >> "$LOG"
			exit 1
		fi
	else
		FAILS=0
	fi
done
