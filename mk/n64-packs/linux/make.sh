#!/bin/sh
# make.sh PARTS : (on the device) the making core builds every program of each part. FZ's id names the list.
D=/mnt/SDCARD/n64test; ID=$1; cd $D
for p in parts/part-*.keys; do n=$(basename $p .keys); cp $p ud/arqn64/$ID.keys; rm -f "saves/"*.state
 echo "make-$n|P3000|$D/mk/arq_n64_libretro.so|$D/F-Zero X.z64|$D/saves|arq_n64_gl_coverage=disabled,arq_n64_gl_shaders=${ACC:-accurate}|" > mk.spec
 s=$(cut -d. -f1 /proc/uptime); ./run.sh $D/mk.spec $D/out-$n > /dev/null; e=$(cut -d. -f1 /proc/uptime)
 echo "$n: $(grep PACKS out-$n/diatom.log) in $((e-s)) s, $(ls ud/arqn64 | grep -c bin) built" | tee -a make.log; done; echo MAKEDONE | tee -a make.log
