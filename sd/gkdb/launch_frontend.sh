#!/bin/sh
# plorpOS on the GKD 350H Ultra under BasedOS (plorpos-gkd.94). Copied
# to the card as System/launch_frontend.sh, which BasedOS's frontend-session
# runs through /bin/sh, with every /etc/basedos-release key in the environment
# (/etc/baseos-release, BASEOS_*, on a BasedOS before 0.0.4).
# The GKD's counterpart of sd/h700/launch_frontend.sh.
#
# A launcher that cannot start ends on BasedOS's own screen: frontend-session
# stops restarting a frontend that exits within 15 s five times running, stops
# what it left running and says so on the panel (no Wi-Fi or SSH: Select there
# restarts into maintenance mode, which has both). So after five failed starts
# this script leaves a mark and exits, and exits at once while the mark is
# there. /run is tmpfs: the next boot tries plorpOS again.
GAVE_UP=/run/plorpos-gave-up
[ -e $GAVE_UP ] && exit 1

SD=/mnt/SDCARD
DIR=$SD/plorpOS
# Power cut between the update's two renames: the old version goes back, and
# the update starts over (plorpos-0spp.71, ota.sh).
[ -d "$SD/plorpOS" ] || mv "$SD/plorpOS.prev" "$SD/plorpOS" 2> /dev/null
# Check for update's download goes in before anything in plorpOS/ starts, and
# this script starts again as the update has it (plorpos-koo, ota.sh).
[ -f "$SD/.ota/ready" ] && sh "$DIR/ota.sh" apply "$SD" && exec /bin/sh "$0" "$@"

# The ROCKNIX build's userdata folder: the same device, and a card that moves
# over keeps its settings.
export TORTOS_USERDATA=$SD/.userdata/gkd
export HOME=$TORTOS_USERDATA
LOGS=$TORTOS_USERDATA/logs
export TORTOS_DIR=$DIR USERDATA_PATH=$TORTOS_USERDATA LOGS_PATH=$LOGS
mkdir -p "$LOGS" "$SD/Bios" "$SD/Saves" "$SD/Roms" "$SD/.userdata/shared"
# Ten boots kept, newest first, as on ROCKNIX (sd/gkd/launch.sh).
LOG=$LOGS/tortos.log
# A card that cannot be written (plorpos-0spp.74): the log goes to RAM. A
# failed redirect on ":" would end this script, and nothing would start.
true 2> /dev/null >> "$LOG" || LOG=/tmp/tortos.log
i=9
while [ $i -gt 1 ]; do
	[ -f "$LOG.$((i - 1))" ] && mv -f "$LOG.$((i - 1))" "$LOG.$i"
	i=$((i - 1))
done
[ -f "$LOG" ] && mv -f "$LOG" "$LOG.1"
: > "$LOG"
echo "plorpOS on ${BASEDOS_MODEL:-$BASEOS_MODEL}, BasedOS ${BASEDOS_BUILD:-$BASEOS_BUILD}, uptime $(cut -d' ' -f1 /proc/uptime)" >> "$LOG"

# The launcher's jack watch finds the amp and detect lines in debugfs's gpio
# list, as on ROCKNIX; BasedOS doesn't mount debugfs.
grep -q ' /sys/kernel/debug ' /proc/mounts || mount -t debugfs debugfs /sys/kernel/debug

# What the player left (boot.env, which the launcher writes on every change).
WIFI=0 BLUETOOTH=0 SSH=0 TZRULE=
[ -f "$TORTOS_USERDATA/boot.env" ] && . "$TORTOS_USERDATA/boot.env"
# BasedOS has no zone files: the zone's rule, for Diatom and everything else
# started here. The launcher sets its own.
[ -n "$TZRULE" ] && export TZ="$TZRULE"

# Sound is PipeWire's, as on ROCKNIX, but nothing starts it at boot here:
# basedos-pipewire does, system-wide. Clients find it through
# XDG_RUNTIME_DIR, and ALSA's "default" reaches it through gkdb/asound.conf
# (BasedOS leaves the default on the bare card). Before anything opens sound.
export XDG_RUNTIME_DIR=/run/user/0
export ALSA_CONFIG_PATH=/usr/share/alsa/alsa.conf:$DIR/gkdb/asound.conf
# A new DAC or headset stays silent until the launcher has set its level; not
# after a rollback to a plorpOS/ without outgate.sh, whose launcher can't.
# WirePlumber keeps its state (volumes, the chosen output) in our HOME: from
# 0.0.4 on basedos-pipewire puts it in RAM unless told where.
(
	GATE=$(sh "$DIR/outgate.sh" 2>> "$LOG") && export XDG_CONFIG_DIRS="$GATE"
	export XDG_STATE_HOME=$HOME/.local/state
	mkdir -p /run/plorpos && : > /run/plorpos/sound-wait
	basedos-pipewire start
) >> "$LOG" 2>&1 ||
	echo "PipeWire did not start: no sound (/run/basedos/pipewire.log)" >> "$LOG"

# Wi-Fi as the player left it: BasedOS loads the driver and leaves the rest to
# the frontend. In the background, so the shelf never waits for the radio; the
# lease only once the link is up, then the clock (no time daemon here: one
# ntpd -q, and the RTC keeps it). The launcher does the same from then on
# (src/wifi.c). wlan0 is there about 0.1 s before its driver can be opened, and
# wpa_supplicant fails in between: tried again for some seconds (plorpos-lxzb.66),
# not once the launcher has started one or Wi-Fi was turned off there.
wifi_start() {
	i=1
	while :; do
		pidof wpa_supplicant > /dev/null && return 1
		grep -q "^WIFI='1'" "$TORTOS_USERDATA/boot.env" || return 1
		wpa_supplicant -B -D nl80211,wext -i wlan0 -C /run/wpa_supplicant -c "$WPA_CONF" && break
		[ $i -ge 15 ] && { echo "Wi-Fi: wpa_supplicant did not start in $i tries" >> "$LOG"; return 1; }
		sleep 1; i=$((i + 1))
	done
	# Turned off just as it started: the launcher stops it first, then notes it.
	[ $i -gt 1 ] && echo "Wi-Fi: wpa_supplicant started at try $i" >> "$LOG" && sleep 1
	grep -q "^WIFI='1'" "$TORTOS_USERDATA/boot.env" && return 0
	wpa_cli -p /run/wpa_supplicant -i wlan0 terminate
	return 1
}
WPA_CONF=$TORTOS_USERDATA/wpa_supplicant.conf
if [ "$WIFI" = 1 ] && [ -f "$WPA_CONF" ]; then
	(
		i=0
		while [ ! -e /sys/class/net/wlan0 ] && [ $i -lt 25 ]; do sleep 1; i=$((i + 1)); done
		wifi_start || exit
		i=0
		until wpa_cli -p /run/wpa_supplicant -i wlan0 status 2> /dev/null | grep -q '^wpa_state=COMPLETED'; do
			[ $i -ge 20 ] && exit
			sleep 1; i=$((i + 1))
		done
		udhcpc -i wlan0 -S -t 5 -T 7 -b -q
		ntpd -n -q -p pool.ntp.org && hwclock -w -u
	) > /dev/null 2>&1 &
fi
# Stock ROCKNIX (Start held at power-on) runs plorpOS's ROCKNIX build from
# plorpOS/launch.sh, or TortOS/launch.sh on a GKD set up before 2.0, through
# the system.d drop-ins that build installed. This build ships neither, so on a
# card moved over from it they started nothing and stock stayed black, retrying
# every 2 s (plorpos-gkd.94.16). Without them stock starts EmulationStation.
grep -qs plorpos-nzi "$SD/TortOS/launch.sh" && rm -f "$SD/TortOS/launch.sh" && rmdir "$SD/TortOS" 2> /dev/null
[ -f "$DIR/launch.sh" ] && rm -f "$DIR/launch.sh" && echo "removed the ROCKNIX build's plorpOS/launch.sh" >> "$LOG"
# SSH is the frontend's too, off unless switched on in Network Settings. It
# signs in as root / plorpos, as on the Rotate (plorpos-gkd.94.22). BasedOS
# (basedos-config, run before every frontend and by its sshd) sets root's
# password from ssh_password in the card's basedos.conf, "root" without one, so
# plorpOS puts "plorpos" there unless the card already names a password: a
# card that set one keeps it, and SSH stays root / plorpos for everyone else
# (plorpos-gkd.94.33). The next basedos-config applies it - the sshd below
# runs it - and it holds in /data, so BasedOS's maintenance mode asks for it too.
# Before 0.0.4 the file was baseos.conf, which a card from there brings along.
BCONF=$SD/basedos.conf
if [ ! -f /etc/basedos-release ]; then BCONF=$SD/baseos.conf
elif [ ! -f "$BCONF" ] && [ -f "$SD/baseos.conf" ]; then cp "$SD/baseos.conf" "$BCONF"; fi
grep -qs '^[[:space:]]*ssh_password=' "$BCONF" || echo 'ssh_password=plorpos' >> "$BCONF"
# A BasedOS from before basedos-config leaves root's password empty (and lets it
# log in so): set it while it still is. Never true on a current one.
grep -q '^root::' /etc/shadow && echo root:plorpos | chpasswd -c sha512 >> "$LOG" 2>&1
[ "$SSH" = 1 ] && [ ! -f /run/sshd.pid ] && /etc/init.d/sshd

# Bluetooth as the player left it, off unless asked for (battery), in the
# background: the attach and bluetoothd take seconds.
[ "$BLUETOOTH" = 1 ] && basedos-bluetooth start >> "$LOG" 2>&1 &

# The boot logos are plorpOS's (plorpos-gkd.94.26): U-Boot's from power-on,
# gkdb/bootlogo.bmp.gz in place of stock's GameKiddy logo, which is kept beside
# it as .stock (the device's copy, never the card's: a fresh card must not take
# our logo for stock's, the Brick's lesson); and BasedOS's until the launcher's
# first frame, which it reads from the card itself: boot-logo.bmp.gz at the
# root, with the boot keys labelled. Compares the files each boot; in the
# background, so the shelf never waits on it.
LOGO=/boot/.backup/logo_mini_plus.bmp.gz
if [ -f "$DIR/gkdb/bootlogo.bmp.gz" ] && [ -f $LOGO ] && ! cmp -s $LOGO "$DIR/gkdb/bootlogo.bmp.gz"; then
	(
		mount -o remount,rw /boot || exit
		{ [ -f $LOGO.stock ] || cp $LOGO $LOGO.stock; } &&
			cp "$DIR/gkdb/bootlogo.bmp.gz" $LOGO.new && sync && mv $LOGO.new $LOGO && sync &&
			echo "boot logo: plorpOS's in place (stock's kept as $LOGO.stock)"
		mount -o remount,ro /boot
	) >> "$LOG" 2>&1 &
fi

# The resident emulator. A child of this script, so it lives through launcher
# restarts.
export TORTOS_DIATOM_SOCKET=/tmp/diatom.sock
# Native PICO-8 in Diatom (pico8_native_libretro.so reads these at each start; plorpos-prsg.3): its own folder, the
# carts' root, wget, an SDL2 without a screen. Before Diatom and the launcher start: both need them.
export P8N_HOME="$SD/Saves/pico-8" P8N_ROOT="$SD/Roms/Pico-8" P8N_PATH="$DIR/pico8" P8N_LIBS="$DIR/pico8"
# Saves/pico-8 where it is a directory, else Saves/Pico-8: on FAT32 a mkdir of the first collides with fake08's (plorpos-prsg.4).
[ -d "$P8N_HOME" ] || P8N_HOME="$SD/Saves/Pico-8"
start_resident() {
	pidof diatom > /dev/null && return
	# One still waiting below is not called diatom yet.
	[ -n "$WAITER" ] && kill -0 "$WAITER" 2> /dev/null && return
	[ -x "$DIR/diatom" ] || return
	rm -f "$TORTOS_DIATOM_SOCKET"
	# Not before WirePlumber has chosen an output: until then it refuses a
	# stream, and a Diatom that got there first ran silent all boot ("Could not
	# connect PulseAudio stream", plorpos-lxzb.49). auto_null, there for a
	# moment, is no output. In the background, bounded at about 5 s, so the shelf
	# never waits for it; the launcher gives a starting Diatom 8 s at a game's
	# launch. sound-wait keeps the launcher off PipeWire as long: who connects in
	# the first 0.1 s of a new pipewire-pulse gets no answer for 30 s.
	(
		i=0
		until timeout 1 wpctl inspect @DEFAULT_AUDIO_SINK@ 2> /dev/null | grep -Eq 'node.name = "(alsa|bluez)_output'; do
			[ $i -ge 25 ] && { echo "no sound output after 5 s; Diatom starts anyway"; break; }
			sleep 0.1
			i=$((i + 1))
		done
		until timeout 1 pactl info > /dev/null 2>&1 || [ $i -ge 30 ]; do sleep 0.1; i=$((i + 1)); done
		rm -f /run/plorpos/sound-wait
		exec "$DIR/diatom" --socket "$TORTOS_DIATOM_SOCKET" --cores "$DIR/cores" \
			--save "$SD/Saves" --system "$SD/Bios"
	) >> "$LOG" 2>&1 &
	WAITER=$!
}

# poweroff and reboot only ask init and return: wait here, or frontend-session
# would start this script again on the way down.
leave() {
	sync
	"$1"
	while :; do sleep 3600; done
}

rm -f /tmp/tortos_poweroff /tmp/tortos_reboot
cd "$DIR" || { echo "no $DIR" >> "$LOG"; touch $GAVE_UP; exit 1; }
FAILS=0
while :; do
	start_resident
	START=$(cut -d. -f1 /proc/uptime)
	./tortos.elf >> "$LOG" 2>&1
	[ -f /tmp/tortos_poweroff ] && leave poweroff
	[ -f /tmp/tortos_reboot ] && leave reboot   # an installed update (plorpos-koo)
	END=$(cut -d. -f1 /proc/uptime)
	if [ $((END - START)) -lt 5 ]; then
		FAILS=$((FAILS + 1))
		# An update that never got as far as its first frame, five times: back to
		# the version before it, and a restart into that (plorpos-koo).
		[ $FAILS -ge 5 ] && sh "$DIR/ota.sh" rollback "$SD" >> "$LOG" 2>&1 && leave reboot
		[ $FAILS -ge 5 ] && break
	else
		FAILS=0
	fi
	sleep 1
done

echo "launcher failed $FAILS times in a row; leaving it to BasedOS" >> "$LOG"
touch $GAVE_UP
killall diatom 2> /dev/null
exit 1
