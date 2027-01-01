#!/bin/bash
# collect.sh FROM COUNT SECS : from row FROM of the N64 list (selected now), each game SECS with Start and A pressed; log in collect/run.log
cd "$(dirname "$0")"; A="adb -s ${ADB_SERIAL:?}"; P="sh /data/local/tmp/press.sh"; LL=files/userdata/android/logs/launcher.log; D=files/userdata/arqn64
R() { $A shell "run-as com.plorp.android sh -c '$1'" | tr -d '\r'; }
c() { R "grep -c \"game: $1\" $LL"; }
for ((r=$1;r<$1+$2;r++)); do
 u=$(c up); o=$(c over); $A shell "$P 304; sleep 4"; [ "$(c up)" = "$u" ] && $A shell "sleep 5"
 [ "$(c up)" = "$u" ] && { $A shell "$P 304; sleep 6"; [ "$(c up)" = "$u" ] && { echo "row $r: did not start"; $A exec-out screencap -p > collect/fail$r.png; ./nav.sh 108; continue; }; }
 $A shell "t=0; while [ \$t -lt $3 ]; do sleep 5; $P 315; sleep 2.5; $P 304; sleep 2.5; $P 304; t=\$((t+11)); done"
 $A exec-out screencap -p > collect/r$r.png
 for q in 1 2 3; do $A shell "$P 158; sleep 1.2; $P 103; sleep 0.4; $P 304; sleep 5"; [ "$(c over)" != "$o" ] && break; $A shell sleep 5; [ "$(c over)" != "$o" ] && break; done
 [ "$(c over)" = "$o" ] && { echo "row $r: DID NOT QUIT"; $A exec-out screencap -p > collect/stuck$r.png; exit 1; }
 k=$(R "cd $D; ls -t *.keys | head -1"); n=$(grep -i "${k%.keys}" collect/roms.tsv | cut -f1 | head -1); echo "row $r: $n $k $(R "wc -l < $D/$k") keys, $(R "ls $D | grep -c bin") built"
 ./nav.sh 108; sleep 1.2
done; echo "done"
