#!/bin/bash
# build-android.sh MAKING.so GAMEID PARTS : on the Android Zero 28 with the N64 list's system tile shown and GAMEID's
# game the last one played: starts it once per part and waits until every program of the part is built. Then pull arqn64/.
A="adb -s ${ADB_SERIAL:?}"; W=$(cd "$(dirname "$0")" && pwd); D=files/userdata/arqn64; L=files/userdata/android/logs/diatom.log; P="sh /data/local/tmp/press.sh"
R() { $A shell "run-as com.plorp.android sh -c '$1'" | tr -d '\r'; }
if [ "${NOPRE:-}" != 1 ]; then # NOPRE=1: the making core is in and the game is selected in its list (the app may reopen on another system)
(cd $W; ./core-in.sh "$1" | tail -1 | cut -c1-12); R "rm -f $D/packs.map"
$A shell am start -n com.plorp.android/.MainActivity >/dev/null 2>&1; sleep 10; $A shell "$P 304; sleep 2"
fi
for p in "$3"/part-*.keys; do n=$(R "grep -c PACKS $L"); s=$SECONDS
 $A push $p /data/local/tmp/k.keys >/dev/null 2>&1; $A shell "cat /data/local/tmp/k.keys | run-as com.plorp.android sh -c 'cat > $D/$2.keys'"; $A shell "$P 304"
 while [ "$(R "grep -c PACKS $L")" = "$n" ]; do sleep 5; [ "$($A get-state 2>/dev/null)" = device ] || { echo "device gone"; exit 1; }; [ $((SECONDS-s)) -gt 3000 ] && { echo "$p: gave up"; exit 1; }; done
 echo "$(basename $p): $(R "grep PACKS $L | tail -1") in $((SECONDS-s)) s, $(R "ls $D | grep -c bin") built"; $A shell sleep 2; (cd $W; ./quit.sh >/dev/null); sleep 3
done
