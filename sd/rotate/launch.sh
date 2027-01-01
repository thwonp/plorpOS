#!/bin/sh
# plorpOS on the RG Rotate (plorpos-3yv): sway runs this (sway.conf), so the
# launcher and the resident Diatom are Wayland clients, as on the GKD
# (sd/gkd/launch.sh, which this follows).
#
# A launcher failing to start five times running gives the device back to
# the login prompt until the next boot.
SD=/mnt/SDCARD
DIR=$SD/plorpOS
export TORTOS_USERDATA=$SD/.userdata/rotate
export HOME=$TORTOS_USERDATA
LOGS=$TORTOS_USERDATA/logs
export TORTOS_DIR=$DIR USERDATA_PATH=$TORTOS_USERDATA LOGS_PATH=$LOGS
mkdir -p "$LOGS" "$SD/Bios" "$SD/Saves" "$SD/Roms" "$SD/Music" "$SD/Videos/Movies" "$SD/Videos/TV Shows" "$SD/.userdata/shared"
# Ten boots kept, newest first, as on the Brick and the GKD.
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
echo "plorpOS on the RG Rotate, $(uname -r), uptime $(cut -d' ' -f1 /proc/uptime)" >> "$LOG"

# SDL's own PipeWire driver: its pulseaudio one, through pipewire-pulse,
# dropped 7037 frames at a game's start where this dropped none, and once
# stalled for good (2026-10-17). pactl still lists its streams (child_quiet).
export SDL_VIDEODRIVER=wayland SDL_AUDIODRIVER=pipewire
export TORTOS_DIATOM_SOCKET=/tmp/diatom.sock
# Native PICO-8 in Diatom (pico8_native_libretro.so reads these at each start; plorpos-prsg.3): its own folder, the
# carts' root, an SDL2 without a screen. Before Diatom and the launcher start: both need them.
export P8N_HOME="$SD/Saves/pico-8" P8N_ROOT="$SD/Roms/Pico-8" P8N_LIBS="$DIR/pico8"
# Saves/pico-8 where it is a directory, else Saves/Pico-8: on FAT32 a mkdir of the first collides with fake08's (plorpos-prsg.4).
[ -d "$P8N_HOME" ] || P8N_HOME="$SD/Saves/Pico-8"

# The first PCM open after PipeWire starts never runs: the sc2730's DMA
# stalls at hw_ptr 360 with the stream "RUNNING", every time (2026-10-17,
# 4 of 4 session starts), and every later open works (7 of 7). A stream
# that is open then - Diatom's - stays silent all session. So that first
# open is spent here on 0.1 s of silence, the sink is suspended to close
# it, and a second one checks the codec now plays. ~2.5 s, before Diatom
# and in the background: the shelf does not wait.
warm_codec() {
	silence() { head -c 19200 /dev/zero | timeout 2 pw-cat --playback --raw \
		--format s16 --rate 48000 --channels 2 - 2> /dev/null; }
	silence
	pactl suspend-sink @DEFAULT_SINK@ 1
	pactl suspend-sink @DEFAULT_SINK@ 0
	silence || echo "codec: still stalled after the warm-up; no sound this session"
}
# Bonded headsets connected at the session's start (plorpos-3yv.18.4), as
# the Brick's bt_reconnect: one already out of its case when the Rotate starts
# does not reach for it itself. Bonded = trusted with a link key, bt.c's
# rule. Stops at the first link; a few rounds, as WirePlumber registers its
# A2DP endpoints a moment after it starts. After warm_codec: a headset there
# first would be the default sink its suspend went to.
bt_reconnect() {
	for round in 1 2 3 4; do
		bonds=
		for d in /var/lib/bluetooth/*/*:*; do
			grep -q '^Trusted=true' "$d/info" 2> /dev/null || continue
			grep -q '^\[LinkKey\]' "$d/info" 2> /dev/null || continue
			bonds="$bonds ${d##*/}"
		done
		[ -n "$bonds" ] || return 0
		for mac in $bonds; do
			timeout 5 bluetoothctl info "$mac" 2> /dev/null | grep -q 'Connected: yes' && return 0
		done
		for mac in $bonds; do
			timeout 10 bluetoothctl connect "$mac" > /dev/null 2>&1
			# By info, never by connect's return (the Brick's rule).
			sleep 1
			if timeout 5 bluetoothctl info "$mac" 2> /dev/null | grep -q 'Connected: yes'; then
				echo "bluetooth: reconnected $mac (round $round)"
				return 0
			fi
		done
		sleep 5
	done
	echo "bluetooth: no bonded headset answered"
}
start_resident() {
	pgrep -f "plorpOS/diatom --socket" > /dev/null && return
	# One still waiting below is not called diatom yet.
	[ -n "$WAITER" ] && kill -0 "$WAITER" 2> /dev/null && return
	[ -x "$DIR/diatom" ] || return
	rm -f "$TORTOS_DIATOM_SOCKET"
	# Not before the speaker's sink exists: session.sh starts PipeWire beside
	# sway, and a Diatom that got there first ran silent all session
	# ("Could not connect PulseAudio stream", 2026-10-17). In the background,
	# bounded at 5 s, so the shelf never waits for it; the launcher gives a
	# starting Diatom 8 s at a game's launch.
	(
		i=0
		until pw-cli ls Node 2> /dev/null | grep -q 'Speaker__sink'; do
			[ $i -ge 50 ] && { echo "no speaker sink after 5 s; Diatom starts anyway"; break; }
			sleep 0.1
			i=$((i + 1))
		done
		warm_codec
		# Only with Bluetooth on - boot.env again, as the player may have
		# turned it on since this script started (plorpos-3yv.92).
		BLUETOOTH=0
		[ -f "$TORTOS_USERDATA/boot.env" ] && . "$TORTOS_USERDATA/boot.env"
		[ "$BLUETOOTH" = 1 ] && bt_reconnect &
		exec "$DIR/diatom" --socket "$TORTOS_DIATOM_SOCKET" --cores "$DIR/cores" \
			--save "$SD/Saves" --system "$SD/Bios"
	) >> "$LOG" 2>&1 &
	WAITER=$!
}

# Wi-Fi as the player left it (boot.env, which the launcher writes on every
# change), on the data partition's saved networks - the H700's way, which
# src/wifi.c follows from then on (plorpos-3yv.17). systemd-networkd asks for
# the address once the link is up (/etc/systemd/network/20-wlan0.network).
# In the background: the shelf never waits for the radio.
WIFI=0
BLUETOOTH=0
[ -f "$TORTOS_USERDATA/boot.env" ] && . "$TORTOS_USERDATA/boot.env"
WPA_CONF=$TORTOS_USERDATA/wpa_supplicant.conf
if [ "$WIFI" = 1 ] && [ -f "$WPA_CONF" ] &&
   ! wpa_cli -p /run/wpa_supplicant -i wlan0 ping > /dev/null 2>&1; then
	(
		i=0
		while [ ! -e /sys/class/net/wlan0 ] && [ $i -lt 25 ]; do sleep 1; i=$((i + 1)); done
		wpa_supplicant -B -D nl80211,wext -i wlan0 -C /run/wpa_supplicant -c "$WPA_CONF"
	) >> "$LOG" 2>&1 &
fi

# Bluetooth as the player left it, off on a fresh card (plorpos-3yv.92).
# BlueZ powers the adapter on by itself (AutoEnable) and the launcher shows
# the adapter's state, so off has to be said; the adapter can register a
# moment after this runs.
if [ "$BLUETOOTH" != 1 ]; then
	(
		i=0
		until timeout 2 bluetoothctl show 2> /dev/null | grep -q 'Powered:'; do
			[ $i -ge 25 ] && exit 0
			sleep 1
			i=$((i + 1))
		done
		timeout 5 bluetoothctl power off > /dev/null
	) >> "$LOG" 2>&1 &
fi

rm -f /tmp/tortos_poweroff /tmp/tortos_reboot
cd "$DIR" || exit 1
FAILS=0
while : ; do
	start_resident
	START=$(cut -d. -f1 /proc/uptime)
	./tortos.elf >> "$LOG" 2>&1
	if [ -f /tmp/tortos_poweroff ]; then
		sync
		exec systemctl poweroff
	fi
	# A new device tree from session.sh, taken at the next boot (plorpos-5eq.25).
	if [ -f /tmp/tortos_reboot ]; then
		sync
		exec systemctl reboot
	fi
	END=$(cut -d. -f1 /proc/uptime)
	if [ $((END - START)) -lt 5 ]; then
		FAILS=$((FAILS + 1))
		# An update that never got as far as its first frame, five times: back to
		# the version before it, and a restart into that (plorpos-koo).
		if [ $FAILS -ge 5 ] && sh "$DIR/ota.sh" rollback "$SD" >> "$LOG" 2>&1; then
			sync
			exec systemctl reboot
		fi
		[ $FAILS -ge 5 ] && break
	else
		FAILS=0
	fi
	sleep 1
done

echo "launcher failed $FAILS times; back to the login prompt" >> "$LOG"
pkill -f "plorpOS/diatom --socket"
exec systemctl start getty@tty1.service
