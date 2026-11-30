# SPDX-License-Identifier: MIT
# Bluetooth on an H700 under BaseOS (plorpos-7ny.26): the Brick's radio.sh
# shape - bt_on, bt_off, bt_reconnect, the same files to the launcher - on
# BaseOS's tools. Wi-Fi is not here: the launcher runs it (src/wifi.c).
#
# Sourced by launch_frontend.sh at boot and by plat_sleep() around a suspend
# (src/platform_h700.c), as `/bin/sh -c '. "$0" && fn' radio.sh`. Shipped as
# plorpOS/radio.sh, the name the launcher calls on every platform.
#
# What differs from the Brick, and why:
#   - The bring-up is BaseOS's own: /mnt/vendor/ctrl/setBluetooth.sh attaches
#     the RTL8821CS over ttyS1 and raises hci0, BaseOS's systemctl shim starts
#     dbus and bluetoothd. Neither unblocks rfkill, so that is done here.
#   - Everything long-lived under setsid: started from a shell that later
#     ends, bluetoothd and bluealsa died with it (SIGHUP, 2026-10-06).
#   - No hcitool on BaseOS. Who is connected comes from bluetoothctl; a link
#     is told apart by its A2DP transport's path, whose fdN BlueZ numbers
#     afresh for every stream (fd0, then fd1 after a reconnect, 2026-10-06).
#   - a2dp-source only, no hfp-ag: audio out is the whole job, and a headset
#     played with a2dp-source alone.

# bt_pcm_name and bt_write_asoundrc. Guarded: `.` on a missing file ends a
# non-interactive shell.
[ -f "$TORTOS_DIR/bt-alsa.sh" ] && . "$TORTOS_DIR/bt-alsa.sh"

BT_RECONNECT_PIDFILE=/tmp/tortos_bt_reconnect.pid
# The headset last published, dialed first: with two in reach, a wake or a
# boot brings back the one in use rather than the first in address order
# (the Brick's way; the user's choice, 2026-10-06). On the card, so a reboot
# keeps it; written only when it changes.
BT_LAST=$USERDATA_PATH/bt_last

# Stop one process by name and wait up to 2 s for it to be gone.
bt_stop_proc() {
	killall -q "$1" 2> /dev/null
	n=0
	while pidof "$1" > /dev/null && [ $n -lt 20 ]; do
		sleep 0.1; n=$((n + 1))
	done
}

# The kernel's own list of links: one hci0:<handle> per ACL connection.
bt_any_link() {
	ls -d /sys/class/bluetooth/hci0:* > /dev/null 2>&1
}

# The same list as a word, without a process: the loop's wait below ends
# when it changes.
bt_link_set() {
	set -- /sys/class/bluetooth/hci0:*
	BT_LINKS="$*"
}

# A USB Wi-Fi adapter across a suspend (plorpos-7ny.46): rtl8xxxu has no
# suspend support, and suspending with it loaded froze the RG28XX (powered on,
# dark, 2026-11-30). With the driver unloaded the kernel sleeps and wakes
# normally; the port loses its power meanwhile, so the dongle enumerates anew
# and the driver is loaded again after the wake. plat_sleep() calls these.
# Only a driver with a dongle bound to it is touched: on an H700 with its own
# radio nothing happens.
USBWIFI_STATE=/tmp/tortos_usbwifi
# USB driver[:module] - the Realtek vendor drivers' module names differ.
USBWIFI_DRIVERS="rtl8xxxu mt7601u rt2800usb ath9k_htc rtl8821au:8821au rtl8812au:8812au rtl8821cu:8821cu rtl88x2bu:88x2bu"

usbwifi_off() {
	loaded=
	for p in $USBWIFI_DRIVERS; do
		ls /sys/bus/usb/drivers/${p%%:*}/ 2> /dev/null | grep -q '^[0-9]' && loaded="$loaded ${p#*:}"
	done
	[ -n "$loaded" ] || return 0
	echo "$loaded" > $USBWIFI_STATE
	# Joined (or joining) when the player slept: rejoin on the wake.
	pidof wpa_supplicant > /dev/null && touch $USBWIFI_STATE.joined
	killall wpa_supplicant udhcpc 2> /dev/null
	ip link set wlan0 down 2> /dev/null
	for d in $loaded; do rmmod $d; done
}

usbwifi_on() {
	[ -f $USBWIFI_STATE ] || return 0
	loaded=$(cat $USBWIFI_STATE)
	rm -f $USBWIFI_STATE
	# The dongle comes back with the wake and hotplug.sh may load its driver
	# first: loaded is what counts, not who loaded it.
	for d in $loaded; do
		[ -d /sys/module/$d ] || insmod "$TORTOS_DIR/h700/usb-radio/$d.ko" 2> /dev/null
		[ -d /sys/module/$d ] || return 1
	done
	[ -f $USBWIFI_STATE.joined ] || return 0
	rm -f $USBWIFI_STATE.joined
	i=0
	while [ ! -e /sys/class/net/wlan0 ] && [ $i -lt 20 ]; do sleep 1; i=$((i + 1)); done
	[ -e /sys/class/net/wlan0 ] || return 1
	ip link set wlan0 up 2> /dev/null
	wpa_supplicant -B -D nl80211,wext -i wlan0 -C /run/wpa_supplicant -c "$USERDATA_PATH/wpa_supplicant.conf" || return 1
	i=0
	until wpa_cli -p /run/wpa_supplicant -i wlan0 status 2> /dev/null | grep -q '^wpa_state=COMPLETED'; do
		[ $i -ge 25 ] && return 1
		sleep 1; i=$((i + 1))
	done
	udhcpc -i wlan0 -S -t 5 -T 7 -b -q
}

bt_off() {
	if [ -f "$BT_RECONNECT_PIDFILE" ]; then
		kill "$(cat "$BT_RECONNECT_PIDFILE")" 2> /dev/null
		rm -f "$BT_RECONNECT_PIDFILE"
	fi
	# No radio, no sink: the launcher must not route at a headset that is gone.
	rm -f /tmp/tortos_btsink
	killall -q btplayer 2> /dev/null
	# The Brick's order (radio.sh, plorpos-pky.11): close the links while
	# bluetoothd still owns them, then the daemons, then the adapter, then
	# the UART and the rail. Pulling them all at once, with a headset
	# streaming, corrupted the 4.9 kernel's L2CAP state there. bluetoothctl
	# only with a bluetoothd to talk to: without one it waits forever.
	if pidof bluetoothd > /dev/null; then
		for mac in $(timeout 5 bluetoothctl devices Connected 2> /dev/null | awk '/^Device/{print $2}'); do
			timeout 5 bluetoothctl disconnect "$mac" > /dev/null 2>&1
		done
		i=0
		while bt_any_link && [ $i -lt 30 ]; do
			sleep 0.1; i=$((i + 1))
		done
	fi
	bt_stop_proc bluealsa
	bt_stop_proc bluetoothd
	hciconfig hci0 down 2> /dev/null
	bt_stop_proc rtk_hciattach
	rfkill block bluetooth 2> /dev/null
	# setBluetooth.sh's lock: a stale one makes the next init skip the attach.
	rm -f /tmp/.init_bt
}

# bluealsa as the settings ask (plorpos-g50z). --keep-alive holds the link
# 30 s after the last player lets go, so a pause and play, or Muse handing
# the headset to a game, reuse it instead of setting the stream up again.
# --sbc-quality is Muse's Bluetooth Quality row (boot.env BT_QUALITY: 0 High,
# bluealsa's default, 1 Balanced (the default, also when unset), 2 Most Stable): fewer bits per packet leave
# a weak or busy link more room to resend. v4's names, not v3's numbers.
bt_alsa_start() {
	case $(. "$USERDATA_PATH/boot.env" 2> /dev/null; echo "$BT_QUALITY") in
	0) q= ;;
	2) q=--sbc-quality=low ;;
	*) q=--sbc-quality=medium ;;
	esac
	setsid bluealsa -p a2dp-source --a2dp-volume --keep-alive=30 $q > /dev/null 2>&1 < /dev/null &
}

# A new Bluetooth Quality: the headset is let go first (bt_off says why the
# order matters), bluealsa restarts with it, and bt_dial brings the
# headset back - its stream is set up again at the new quality.
bt_alsa_restart() {
	pidof bluealsa > /dev/null || return 0
	macs=$(timeout 5 bluetoothctl devices Connected 2> /dev/null | awk '/^Device/{print $2}')
	for mac in $macs; do
		timeout 5 bluetoothctl disconnect "$mac" > /dev/null 2>&1
	done
	i=0
	while bt_any_link && [ $i -lt 30 ]; do
		sleep 0.1; i=$((i + 1))
	done
	bt_stop_proc bluealsa
	bt_alsa_start
	bt_dial $macs        # back again: nothing else dials them now
}

# Dialing like a phone (plorpos-g50z.6). bt_reconnect used to dial every
# bonded headset every 20 s for as long as none was connected - so a
# handheld left on pulled a multipoint headset away from a phone, and two
# handhelds pulled it from each other (2026-11-30, the WF-C510). Now it
# dials only in a 30 s window that something opened, and only whom that
# named: bt_on the headset used last (boot, the Bluetooth toggle), bt_resume
# the one connected when the device went to sleep, if any. Otherwise the
# headset connects itself - powered on, it reaches for the device it was
# last with - and the loop only watches. Bluetooth > Connect dials on its own
# (src/bt.c).
BT_DIAL=/tmp/tortos_bt_dial       # "<until, epoch s> <mac>...": who may be dialed
BT_ASLEEP=/tmp/tortos_bt_asleep   # who was connected when sleep took it down

bt_dial() {
	rm -f "$BT_DIAL"
	[ -n "$*" ] && echo "$(($(date +%s) + 30)) $*" > "$BT_DIAL"
	touch /tmp/tortos_btpass      # a pass now, not in up to 20 s
}

# Whom this pass dials: the window's bonds, while it is open and nothing is
# connected. A connection, or the time running out, closes it.
bt_dial_now() {     # bt_dial_now <connected> <bonds>
	[ -f "$BT_DIAL" ] || return 0
	read -r t macs < "$BT_DIAL"
	if [ -n "$1" ] || [ "$(date +%s)" -ge "${t:-0}" ]; then
		rm -f "$BT_DIAL"
		return 0
	fi
	for m in $macs; do
		case " $2 " in *" $m "*) echo "$m" ;; esac
	done
}

# Sleep's own Bluetooth off and on, unlike the toggle's: the headset
# connected now is the one a wake gives back, and nobody when none was.
bt_suspend() {
	timeout 5 bluetoothctl devices Connected 2> /dev/null | awk '/^Device/{print $2}' > "$BT_ASLEEP"
	bt_off
}
bt_resume() {
	BT_DIAL_ON_START=$(cat "$BT_ASLEEP" 2> /dev/null)
	rm -f "$BT_ASLEEP"
	bt_on
}

bt_player() {
	[ -x "$TORTOS_DIR/btplayer" ] || return 0
	pidof btplayer > /dev/null && return 0
	setsid "$TORTOS_DIR/btplayer" >> "$LOGS_PATH/tortos.log" 2>&1 < /dev/null &
}

# Whether bluealsa has an A2DP stream for this address yet; see the Brick's
# radio.sh for why publishing before it is a headset nothing can open.
bt_a2dp_ready() {
	bluealsa-aplay -l 2> /dev/null |
		awk -v m="$1" '/^hci/ { on = index($0, m) > 0 } on && /A2DP/ { f = 1 } END { exit !f }'
}

# Every A2DP transport BlueZ has: dev_<mac>/sepN/fdM, one per line.
bt_streams() {
	dbus-send --system --print-reply --dest=org.bluez / \
		org.freedesktop.DBus.ObjectManager.GetManagedObjects 2> /dev/null |
		grep -oE 'dev_[0-9A-F_]+/sep[0-9]+/fd[0-9]+' | sort -u
}

# This address's stream id out of bt_streams' list, or nothing: sepN/fdM
# after bluetoothd's pid, because a bluetoothd started again (bt_off, then
# bt_on at a wake) counts from fd0 again, and the same id twice is a
# reconnect the launcher never sees (2026-10-06).
bt_stream_of() {
	s=$(echo "$2" | sed -n "s|^dev_$(echo "$1" | tr ':' '_')/||p" | head -1)
	[ -n "$s" ] && echo "$(pidof bluetoothd)/$s"
}

bt_on() {
	rfkill unblock bluetooth 2> /dev/null
	# A USB adapter (plorpos-7ny.46) is hci0 as soon as btusb binds it, and the
	# UART attach below is for the built-in chip. With no built-in chip
	# (BASEOS_BLUETOOTH=0, the RG28XX) there is nothing to attach: the stack
	# starts anyway and waits for a dongle, which bluetoothd powers on when it
	# appears (AutoEnable=true) and bt_reconnect then dials (plorpos-7ny.46.7).
	usb_only=
	grep -q '^BASEOS_BLUETOOTH=0' /etc/baseos-release 2> /dev/null && usb_only=1
	try=0
	[ -d /sys/class/bluetooth/hci0 ] || [ -n "$usb_only" ] && try=2    # skip the attach
	# Twice at most. The attach logged an H5 sync timeout once and then came
	# up; one that does not gets a clean second go.
	while [ $try -lt 2 ]; do
		setsid /mnt/vendor/ctrl/setBluetooth.sh all > /dev/null 2>&1 < /dev/null
		i=0
		while [ ! -d /sys/class/bluetooth/hci0 ] && [ $i -lt 10 ]; do
			sleep 1; i=$((i + 1))
		done
		[ -d /sys/class/bluetooth/hci0 ] && break
		try=$((try + 1))
		echo "bt: attach attempt $try produced no hci0" >> "$LOGS_PATH/tortos.log"
		bt_stop_proc rtk_hciattach
		rm -f /tmp/.init_bt
	done
	[ -d /sys/class/bluetooth/hci0 ] || [ -z "$usb_only" ] ||
		echo "bt: no adapter yet, waiting for a USB one" >> "$LOGS_PATH/tortos.log"
	if [ ! -d /sys/class/bluetooth/hci0 ] && [ -z "$usb_only" ]; then
		echo "bt: gave up after $try attach attempts" >> "$LOGS_PATH/tortos.log"
		return 1
	fi
	# Started already by an earlier enable, setBluetooth.sh's hciconfig may
	# have run before hci0 existed.
	hciconfig hci0 up 2> /dev/null
	setsid systemctl start bluetooth > /dev/null 2>&1 < /dev/null
	# --a2dp-volume leaves volume with the headset, as on the Brick. Its
	# debug build logs every step, so not to the card.
	pidof bluealsa > /dev/null || bt_alsa_start
	sleep 2          # registered with BlueZ before any connect
	bt_player
	# The dial window (bt_dial): the headset used last, or bt_resume's.
	bt_dial ${BT_DIAL_ON_START-$(cat "$BT_LAST" 2> /dev/null)}
	# Its own session too, so it outlives the shell that started it. One only:
	# the menu can start the stack while it is already up, waiting for a dongle.
	# (BusyBox's `kill -0 ""` succeeds, so an empty pid is ruled out first.)
	p=$(cat "$BT_RECONNECT_PIDFILE" 2> /dev/null)
	[ -n "$p" ] && kill -0 "$p" 2> /dev/null && return 0
	setsid /bin/sh -c '. "$0" && bt_reconnect' "$TORTOS_DIR/radio.sh" \
		> /dev/null 2>&1 < /dev/null &
	echo $! > "$BT_RECONNECT_PIDFILE"
}

# The Brick's bt_reconnect (radio.sh has the reasoning for every rule here);
# only how a link is seen differs, see the header.
bt_reconnect() {
	latest=
	prev_links=
	soon=0
	last=$(cat "$BT_LAST" 2> /dev/null)
	while :; do
		# Every pass: a USB adapter comes and goes, and a different dongle has
		# its own address and so its own bonds (plorpos-7ny.46.7).
		adapter=$(hciconfig hci0 2> /dev/null | sed -n 's/.*BD Address: \([0-9A-F:]*\).*/\1/p')
		if [ -z "$adapter" ]; then
			rm -f /tmp/tortos_btsink
			sleep 2
			continue
		fi
		bt_player
		connected=
		bonds=
		for d in "$TORTOS_BT_BONDS/$adapter"/*:*; do
			[ -d "$d" ] || continue
			grep -q '^Trusted=true' "$d/info" 2> /dev/null || continue
			grep -q '^\[LinkKey\]' "$d/info" 2> /dev/null || continue
			mac=$(basename "$d")
			if [ "$mac" = "$last" ]; then bonds="$mac $bonds"; else bonds="$bonds $mac"; fi
		done
		streams=$(bt_streams)
		links=
		for mac in $bonds; do
			timeout 5 bluetoothctl info "$mac" 2> /dev/null | grep -q 'Connected: yes' || continue
			h=$(bt_stream_of "$mac" "$streams")
			links="$links $mac/$h"
			case " $prev_links " in *" $mac/$h "*) ;; *) latest=$mac ;; esac
		done
		prev_links=$links
		case "$links " in
		*" $latest/"*) connected=$latest ;;
		*) set -- $links; connected=${1%%/*} ;;
		esac
		[ -n "$connected" ] || rm -f /tmp/tortos_btsink
		for mac in $(bt_dial_now "$connected" "$bonds"); do
			[ -z "$connected" ] || break
			timeout 10 bluetoothctl connect "$mac" > /dev/null 2>&1
			# Judge by info, never by connect's return (see the Brick's).
			sleep 1
			timeout 5 bluetoothctl info "$mac" 2> /dev/null | grep -q 'Connected: yes' &&
				connected=$mac
		done
		if [ -n "$connected" ] && ! bt_a2dp_ready "$connected"; then
			soon=$((soon + 1))
		elif [ -n "$connected" ]; then
			soon=0
			# PCM name, then this stream's id: new on every connection. Read
			# again, not the pass's: the stream may have come up since.
			link=$(bt_stream_of "$connected" "$(bt_streams)")
			printf '%s\n%s\n' "$(bt_pcm_name "$connected")" "$link" \
				> /tmp/tortos_btsink.tmp && mv /tmp/tortos_btsink.tmp /tmp/tortos_btsink
			if [ "$connected" != "$last" ]; then
				last=$connected
				echo "$last" > "$BT_LAST"
			fi
		else
			soon=0
			rm -f /tmp/tortos_btsink
		fi
		n=0
		wait=20
		[ $soon -gt 0 ] && [ $soon -le 15 ] && wait=1
		[ -z "$connected" ] && [ -f "$BT_DIAL" ] && wait=3   # the window's next try
		# Cut short when a link comes or goes: a headset that drops, or that
		# reconnects by itself out of its case, is published in a second or
		# two rather than at the next pass up to 20 s on (plorpos-7ny.35).
		bt_link_set
		was=$BT_LINKS
		while [ $n -lt $wait ] && [ ! -e /tmp/tortos_btpass ]; do
			sleep 1
			n=$((n + 1))
			bt_link_set
			[ "$BT_LINKS" = "$was" ] || break
		done
		rm -f /tmp/tortos_btpass
	done
}
