#!/bin/bash
# nav.sh CODE... : presses, 0.25 s apart; CODExN repeats
A="adb -s ${ADB_SERIAL:?}"; s=""
for k; do n=1; [[ $k == *x* ]] && n=${k#*x} k=${k%x*}; for ((i=0;i<n;i++)); do s+="sh /data/local/tmp/press.sh $k; sleep 0.25;"; done; done; $A shell "$s"
