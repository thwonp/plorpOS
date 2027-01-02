#!/bin/sh
# run.sh SPEC OUT : (on the device) launcher stopped, our own resident on its own socket with the real one's environment, all back after.
# The installed Diatom, our cores. CLEAR=1 empties our shader cache first.
D=/mnt/SDCARD/n64test; SPEC=$1; export OUT=$2; rm -rf $OUT; mkdir -p $OUT $D/ud/arqn64 $D/saves; B0=$(cat /proc/sys/kernel/random/boot_id)
SUP=$( (ps axww 2>/dev/null || ps w) | grep -E 'launch(_frontend)?\.sh' | grep -v grep | awk '{print $1}'); for i in 1 2 3 4 5 6 7 8 9 10 11 12; do LP=$(pidof diatom | cut -d' ' -f1); [ -n "$LP" ] && [ -n "$(pidof tortos.elf)" ] && break; sleep 5; done
[ -n "$LP" ] && [ -n "$SUP" ] || { echo "no diatom or launcher"; exit 3; }
tr '\0' '\n' < /proc/$LP/environ | grep -E '^[A-Za-z_][A-Za-z_0-9]*=' | grep -vE '^(USERDATA_PATH|OUT|SYS|PWD|_)=' | sed "s/'/'\\\\''/g; s/=/='/; s/\$/'/; s/^/export /" > /tmp/n64env
restore() { killall diatom 2>/dev/null; sleep 2; killall -9 diatom 2>/dev/null; rm -f /tmp/n64.sock; for p in $SUP; do kill -CONT $p; done; echo "restored $SUP"; exit ${1:-0}; }
trap 'restore 130' INT TERM HUP
sleep 12; for p in $SUP; do kill -STOP $p; done
killall -9 tortos.elf 2>/dev/null; killall diatom 2>/dev/null; sleep 2; killall -9 diatom 2>/dev/null; sleep 1
. /tmp/n64env; export USERDATA_PATH=$D/ud; cd $D
/mnt/SDCARD/plorpOS/diatom --socket /tmp/n64.sock --cores $D/new --system ${SYS:-/mnt/SDCARD/Bios} --save $D/saves > $OUT/diatom.log 2>&1 &
sleep 1; ./drive /tmp/n64.sock $SPEC > $OUT/drive.log 2>&1
[ "$B0" = "$(cat /proc/sys/kernel/random/boot_id)" ] && echo same boot
restore 0
