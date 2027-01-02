#!/bin/sh
# plorpOS boot entry on the Anbernic RG DS: essway.service runs this in place
# of EmulationStation (sd/rgds/system.d/essway.service.d, installed by
# mk/rgds-deploy.sh boot). sd/gkd/launch.sh for the RG DS's ROCKNIX, plus the
# bottom panel turned off (plorpos-rgds.3).
#
# Card out, or the launcher failing to start five times running: stock ES.

FALLBACK=/run/plorpos-fallback
# Set by an earlier run of this script that gave up. /run is tmpfs, so the
# next boot tries plorpOS again.
[ -e $FALLBACK ] && exec /usr/bin/start_es.sh

# essway's EnvironmentFile only parses /etc/profile; the Wayland variables
# are in the profile.d files it sources.
. /etc/profile

# plorpOS decides what the power and sleep keys do (gkd.7), and the lid
# (rgds.35: logind suspended on the hall sensor's every blip), so logind must
# not suspend under it. Held for the whole script, restarts included, and
# released on the way to ES.
if [ -z "$PLORPOS_INHIBITED" ]; then
	export PLORPOS_INHIBITED=1
	exec systemd-inhibit --what=handle-power-key:handle-suspend-key:handle-hibernate-key:handle-lid-switch \
		--mode=block --who=plorpOS --why="plorpOS handles the power key" \
		/bin/sh "$0"
fi

CARD=/storage/games-external
DIR=$CARD/plorpOS
# Check for update's download goes in before anything in plorpOS/ starts, and
# this script starts again as the update has it (plorpos-koo, ota.sh).
[ -f "$CARD/.ota/ready" ] && sh "$DIR/ota.sh" apply "$CARD" && exec /bin/sh "$0" "$@"
LOGS=$CARD/.userdata/rgds/logs
# The cores read this for their own device-local files (Flycastrophe's .blocks
# code cache); unset, they fell back to Saves/, which Syncthing carries away.
export USERDATA_PATH=$CARD/.userdata/rgds
mkdir -p "$LOGS" "$CARD/Saves" "$CARD/Bios"
# Ten boots kept, newest first, as on the Brick (sd/tortos/launch.sh), so
# Over The Hare's Download logs has the boots a report is about.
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

# Wi-Fi and avahi wait for the shelf (/usr/lib/rocknix/plorpos-net-gate in
# the image, plorpos-rgds.12): tell them when it is up. /run, so a previous
# boot's log cannot.
[ -e /run/plorpos-shelf ] || (
	i=0
	while [ $i -lt 100 ] && ! grep -aq 'boot: first frame' "$LOG"; do
		sleep 0.2
		i=$((i + 1))
	done
	touch /run/plorpos-shelf
) &

# A new DAC, headset or cable stays silent until the launcher has set its level
# (outgate.sh). WirePlumber runs before the card is there, so it starts again
# with the rule, once a boot, 0.1 s. By systemd's environment, not a drop-in:
# that needs a daemon-reload, 0.8 s. The next boot has none of it.
if [ ! -e /run/plorpos/xdg ] && GATE=$(sh "$DIR/outgate.sh" wired); then
	systemctl set-environment XDG_CONFIG_DIRS="$GATE"
	: > /run/plorpos/sound-wait
	systemctl restart wireplumber
fi >> "$LOG" 2>&1

# The resident emulator, as on the Brick. A child of this script, so it lives
# through launcher restarts; respawn_resident starts it again if it dies.
export TORTOS_DIATOM_SOCKET=/tmp/diatom.sock
# Native PICO-8 in Diatom (pico8_native_libretro.so reads these at each start; plorpos-prsg.3): its own folder, the
# carts' root, an SDL2 without a screen. Before Diatom and the launcher start: both need them.
export P8N_HOME="$CARD/Saves/pico-8" P8N_ROOT="$CARD/Roms/Pico-8" P8N_LIBS="$DIR/pico8"
# Saves/pico-8 where it is a directory, else Saves/Pico-8: on FAT32 a mkdir of the first collides with fake08's (plorpos-prsg.4).
[ -d "$P8N_HOME" ] || P8N_HOME="$CARD/Saves/Pico-8"
start_resident() {
	pgrep -f "plorpOS/diatom --socket" > /dev/null && return
	# One still waiting below is not called diatom yet.
	[ -n "$WAITER" ] && kill -0 "$WAITER" 2> /dev/null && return
	rm -f "$TORTOS_DIATOM_SOCKET"
	# Not before WirePlumber has chosen an output: until then it refuses a
	# stream, and a Diatom that got there first ran silent all boot ("Could not
	# connect PulseAudio stream", plorpos-lxzb.49). auto_null, there for a
	# moment, is no output. In the background, bounded at about 5 s, so the shelf
	# never waits for it; the launcher gives a starting Diatom 8 s at a game's
	# launch. sound-wait keeps the launcher off PipeWire as long: pipewire-pulse
	# crashed in 2 of 60 boots as the outputs came, and who connects in the
	# first 0.1 s of a new one gets no answer for 30 s.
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
			--save "$CARD/Saves" --system "$CARD/Bios"
	) >> "$LOG" 2>&1 &
	WAITER=$!
}

# essway starts as soon as sway.service has, before sway has made its socket:
# a diatom or launcher that gets there first fails SDL_Init (plorpos-gkd.77).
# Bounded, so a sway that never comes up still ends in the fallback below.
i=0
while [ ! -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ] && [ $i -lt 100 ]; do
	sleep 0.05
	i=$((i + 1))
done
[ $i -eq 100 ] && echo "no Wayland socket after 5 s; starting anyway" >> "$LOG"

# Two panels: DSI-2 is the top one, where plorpOS draws. ROCKNIX's sway config
# turns the bottom one (DSI-1) off only for EmulationStation's window, so say
# it here. Off is the panel and its backlight both. Neither this nor adb below
# is anything the launcher waits for: both run beside it. Waited for, they were
# 2.3 s of the boot (plorpos-rgds.12).
swaymsg output DSI-1 power off >> "$LOG" 2>&1 &

# adb, when System Settings > USB Debugging left its marker (plorpos-rgds.11).
[ -f "$CARD/.userdata/rgds/adb" ] && /bin/sh "$DIR/rgds/adb/adb.sh" start >> "$LOG" 2>&1 &

rm -f /tmp/tortos_poweroff /tmp/tortos_reboot
cd "$DIR"
FAILS=0
while : ; do
	start_resident
	read -r UP _ < /proc/uptime
	START=${UP%.*}
	# Seconds since the kernel started, so a boot's time to the shelf is this
	# plus the launcher's "boot: first frame".
	echo "launch: tortos.elf at uptime $UP" >> "$LOG"
	./tortos.elf >> "$LOG" 2>&1
	if [ -f /tmp/tortos_poweroff ]; then
		sync
		exec systemctl poweroff
	fi
	if [ -f /tmp/tortos_reboot ]; then   # an installed update (plorpos-koo)
		sync
		exec systemctl reboot
	fi
	END=$(cut -d. -f1 /proc/uptime)
	# A launcher that dies immediately, five times running, is not going to
	# start on the sixth: hand the device to ES until the next boot.
	if [ $((END - START)) -lt 5 ]; then
		FAILS=$((FAILS + 1))
		# An update that never got as far as its first frame, five times: back to
		# the version before it, and a restart into that (plorpos-koo).
		if [ $FAILS -ge 5 ] && sh "$DIR/ota.sh" rollback "$CARD" >> "$LOG" 2>&1; then
			sync
			exec systemctl reboot
		fi
		# The plorpOS card image strips EmulationStation (mk/rgds-image.sh):
		# with nothing to hand over to, keep trying, slower (plorpos-rgds.6).
		if [ $FAILS -ge 5 ] && [ ! -x /usr/bin/emulationstation ]; then
			echo "launcher failed $FAILS times; no EmulationStation here, trying again in 10 s" >> "$LOG"
			sleep 9
		elif [ $FAILS -ge 5 ]; then
			break
		fi
	else
		FAILS=0
	fi
	sleep 1
done

echo "launcher failed $FAILS times; falling back to ES" >> "$LOG"
touch $FALLBACK
pkill -f "plorpOS/diatom --socket"
systemctl start input.service
# ES would never lift outgate.sh's silence.
systemctl unset-environment XDG_CONFIG_DIRS
systemctl restart wireplumber
# essway restarts this script (Restart=always), which sees the flag and runs
# ES outside the inhibitor.
exit 0
