#!/bin/bash
# core-in.sh FILE.so : puts a core in as arq_n64 on the Mini Zero 28 (original kept as files/_z28/orig.so)
A="adb -s ${ADB_SERIAL:?}"; R="run-as com.plorp.android"

$A shell "$R sh -c 'mkdir -p files/_z28; [ -f files/_z28/orig.so ] || { cp files/cores/arq_n64_libretro.so files/_z28/orig.so; cp files/cores/arq_n64_libretro.so.sha256 files/_z28/orig.sha256 2>/dev/null; cp files/cores/arq_n64_libretro.sha256 files/_z28/ 2>/dev/null; }'"
s=$(sha256sum "$1" | cut -d' ' -f1)
$A shell "$R sh -c 'cat > files/_z28/new.so && chmod 444 files/_z28/new.so && mv -f files/_z28/new.so files/cores/arq_n64_libretro.so && echo $s > files/cores/arq_n64_libretro.so.sha256'" < "$1"
$A shell "$R ls -la files/cores | grep n64; $R sha256sum files/cores/arq_n64_libretro.so" ; echo $s
$A shell am force-stop com.plorp.android
