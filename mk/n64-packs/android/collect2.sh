#!/bin/bash
# collect2.sh AT SECS ROW... : as collect.sh for these rows (AT = the row selected now), mostly A and directions, from each game's own state
cd "$(dirname "$0")"; A="adb -s ${ADB_SERIAL:?}"; P="sh /data/local/tmp/press.sh"; LL=files/userdata/android/logs/launcher.log; D=files/userdata/arqn64; at=$1; S=$2; shift 2
R() { $A shell "run-as com.plorp.android sh -c '$1'" | tr -d '\r'; }
c() { R "grep -c \"game: $1\" $LL"; }
for r; do [ "$($A get-state 2>/dev/null)" = device ] || { echo "row $r: DEVICE GONE"; exit 1; }; d=$((r-at)); at=$r; if ((d<0)); then ./nav.sh 103x$((-d)); elif ((d>0)); then ./nav.sh 108x$d; fi; sleep 1.5
 u=$(c up); o=$(c over); $A shell "$P 304; sleep 8"; [ "$(c up)" = "$u" ] && { echo "row $r: did not start"; $A exec-out screencap -p > collect/fail$r.png; exit 1; }
 s=""; t=0; n=0; q=(304 304 108 304 304 106 304 315 304 103 304 305 304 304 105 304 108 304); while ((t<S*10)); do s+="$P ${q[n%18]}; sleep 1.8; "; t=$((t+20)); n=$((n+1)); done; $A shell "$s"
 $A exec-out screencap -p > collect/s$r.png
 for q in 1 2 3; do $A shell "$P 158; sleep 1.2; $P 103; sleep 0.4; $P 304; sleep 6"; [ "$(c over)" != "$o" ] && break; done
 [ "$(c over)" = "$o" ] && { echo "row $r: DID NOT QUIT"; exit 1; }
 k=$(R "cd $D; ls -t *.keys | head -1"); echo "row $r: $(grep -i "${k%.keys}" collect/roms.tsv | cut -f1 | head -1) $k $(R "wc -l < $D/$k") keys"
done; echo "done"
