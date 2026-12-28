#!/bin/sh
# SPDX-License-Identifier: MIT
# Host check of the start scripts' start_resident (plorpos-lxzb.49), cut out of
# them, on stub tools: a launcher that starts again while Diatom still waits for
# an output gets no second Diatom, and one that died is started again.
# And of the GKD's wifi_start (plorpos-lxzb.66): wpa_supplicant fails at first.
cd "$(dirname "$0")/.." || exit 1
T=$PWD/build-native/resident
mkdir -p "$T/bin" "$T/plorpOS"
stub() { printf '#!/bin/sh\n%s\n' "$2" > "$T/$1"; chmod +x "$T/$1"; }
stub bin/wpctl "[ -e '$T/output' ] && echo 'node.name = \"alsa_output.x\"'"
stub bin/pw-cli "[ -e '$T/output' ] && echo Speaker__sink"
stub bin/pactl :
stub bin/pgrep "[ -s '$T/pid' ] && kill -0 \$(cat '$T/pid') 2> /dev/null"
stub bin/pidof "[ -s '$T/pid' ] && kill -0 \$(cat '$T/pid') 2> /dev/null"
stub plorpOS/diatom "echo \$\$ > '$T/pid'; echo >> '$T/started'; exec sleep 20"
PATH=$T/bin:$PATH DIR=$T/plorpOS CARD=$T SD=$T TORTOS_USERDATA=$T LOG=$T/log TORTOS_DIATOM_SOCKET=$T/sock
fails=0
ck() { if [ "$1" = "$2" ]; then echo "  ok   $3"; else echo "  FAIL $3 ($1, not $2)"; fails=1; fi; }
count() { wc -l < "$T/started" | tr -d ' '; }

warm_codec() { :; }
for f in sd/rgds/launch.sh sd/gkdb/launch_frontend.sh sd/rotate/launch.sh; do
	sed -n '/^start_resident() {/,/^}/p' $f | sed "s,/run/plorpos,$T,g" > "$T/fn.sh"
	. "$T/fn.sh"
	WAITER=
	rm -f "$T/output" "$T/pid"
	: > "$T/started"
	start_resident
	sleep 0.3
	start_resident
	touch "$T/output"
	sleep 1
	start_resident
	sleep 0.5
	ck "$(count)" 1 "$f: a launcher restart during the wait: one Diatom"
	kill "$(cat "$T/pid")"
	sleep 0.2
	start_resident
	sleep 0.5
	ck "$(count)" 2 "$f: one that died is started again"
	kill "$(cat "$T/pid")"
done

sed -n '/^wifi_start() {/,/^}/p' sd/gkdb/launch_frontend.sh > "$T/fn.sh"
. "$T/fn.sh"
stub bin/wpa_supplicant "echo >> '$T/started'; [ \$(wc -l < '$T/started') -ge \$(cat '$T/good') ] && echo $$ > '$T/pid'"
stub bin/wpa_cli "echo >> '$T/ended'"
WPA_CONF=x
sleep() { [ -z "$AT_WAIT" ] || eval "$AT_WAIT"; }
# wifi GOOD-TRY WHAT-HAPPENS-MEANWHILE: "result tries ended"
wifi() {
	: > "$T/started"; : > "$T/ended"; rm -f "$T/pid"
	echo "WIFI='${3:-1}'" > "$T/boot.env"
	echo "$1" > "$T/good"
	AT_WAIT=$2
	wifi_start > /dev/null 2>&1
	echo "$? $(count) $(wc -l < "$T/ended" | tr -d ' ')"
}
ck "$(wifi 1 '')" "0 1 0" "Wi-Fi, GKD: started at once where it can be"
ck "$(wifi 4 '')" "0 4 0" "Wi-Fi, GKD: tried again while the driver starts, until it runs"
ck "$(wifi 99 '')" "1 15 0" "Wi-Fi, GKD: not for ever"
ck "$(wifi 4 "echo \"WIFI='0'\" > '$T/boot.env'")" "1 1 0" "Wi-Fi, GKD: turned off meanwhile: not started"
ck "$(wifi 4 "echo $$ > '$T/pid'")" "1 1 0" "Wi-Fi, GKD: the launcher started one meanwhile: no second"
stub bin/wpa_supplicant "echo >> '$T/started'; echo \"WIFI='0'\" > '$T/boot.env'"
ck "$(wifi 1 '')" "1 1 1" "Wi-Fi, GKD: turned off just as it starts: ended again"
exit $fails
