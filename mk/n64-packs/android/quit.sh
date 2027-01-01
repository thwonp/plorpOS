#!/bin/bash
# quit.sh : Menu, up (wraps to Save and Quit), A; then diatom's figures for the run
A="adb -s ${ADB_SERIAL:?}"; P="sh /data/local/tmp/press.sh"
$A shell "$P 158; sleep 1.2; $P 103; sleep 0.4; $P 304; sleep 4"
$A exec-out "run-as com.plorp.android tail -n 45 files/userdata/android/logs/diatom.log" | grep -E "frames in|resync|work under|locked|queued|short call|stopped|PROG start.*compile|slip|fatal" | cut -c1-230
