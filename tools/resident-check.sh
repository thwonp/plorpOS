#!/bin/sh
# SPDX-License-Identifier: MIT
# Host check of the start scripts' start_resident (plorpos-lxzb.49), cut out of
# them, on stub tools: a launcher that starts again while Diatom still waits for
# an output gets no second Diatom, and one that died is started again.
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
exit $fails
