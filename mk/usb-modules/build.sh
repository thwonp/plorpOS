#!/bin/sh
# Build the USB radio modules for the H700 4.9.170 vendor kernel (plorpos-7ny.46).
# usage: build.sh <work dir>   -- the dir holds p4.img + vendor *.ko (see README.md)
# Needs podman/docker and the 4.9.170 tarball (BaseOS work/audio-build has it).
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
K=$(cd "${1:?usage: build.sh <work dir>}" && pwd)
TARBALL=${LINUX_TARBALL:-$HOME/projects/plorpos/git/BaseOS/work/audio-build/linux-4.9.170.tar.xz}
DOCKER=${DOCKER:-podman}

$DOCKER image exists localhost/h700-kmod 2>/dev/null ||
	$DOCKER build -q -t localhost/h700-kmod -f "$HERE/Containerfile" "$HERE" >/dev/null

[ -f "$K/Module.symvers" ] || (cd "$K" && python3 -I "$HERE/mksymvers.py" p4.img 8821cs.ko rtl_btlpm.ko mali_kbase.ko)
[ -d "$K/linux-4.9.170" ] || tar -xJf "$TARBALL" -C "$K"
cat "$K/kernel.config" "$HERE/extra.config" > "$K/linux-4.9.170/.config"
cp "$HERE/modules.sh" "$K/modules.sh"

# lwfinger/rtl8xxxu (mac80211, mainline-style) pinned, plus our 4.9 backport.
RTL_COMMIT=b6411d673759740b5cf94f150937383dc2efeda6
if [ ! -f "$K/rtl-work/.done-$RTL_COMMIT" ]; then
	rm -rf "$K/rtl-src" "$K/rtl-work"
	git clone -q https://github.com/lwfinger/rtl8xxxu.git "$K/rtl-src"
	git -C "$K/rtl-src" checkout -q "$RTL_COMMIT"
	mkdir "$K/rtl-work"
	cp "$K"/rtl-src/*.c "$K"/rtl-src/*.h "$K/rtl-work/"
	(cd "$K/rtl-work" && git apply "$HERE/rtl8xxxu/4.9.patch")
	cp "$HERE/rtl8xxxu/compat49.h" "$K/rtl-work/"
	touch "$K/rtl-work/.done-$RTL_COMMIT"
fi

# Tier 3 (plorpos-7ny.46.5): morrownr's Realtek drivers, pinned. Each is a full
# vendor stack with its firmware inside (~4-6 MB): loaded only when a dongle
# for it is present (ondemand.ids, hotplug.sh), not at boot.
for rc in 8821au-20210708:1a819991f5b75e64dfcf922b96a6681f367cbba0 \
          8812au-20210820:4722250273e4316daf9d8688e9916ea94c36a5ff \
          8821cu-20210916:bda65aac150d2cde0df9603206eec23a6f3b77c4 \
          88x2bu-20210702:418d71cc00cd18b4a671f8c49ecce9b19cbfd3c9; do
	r=${rc%%:*}; c=${rc#*:}
	[ "$(git -C "$K/t3/$r" rev-parse HEAD 2> /dev/null)" = "$c" ] && continue
	rm -rf "$K/t3/$r"; mkdir -p "$K/t3/$r"
	git -C "$K/t3/$r" init -q
	git -C "$K/t3/$r" fetch -q --depth 1 "https://github.com/morrownr/$r.git" "$c"
	git -C "$K/t3/$r" checkout -q FETCH_HEAD
done

$DOCKER run --rm -v "$K:/k:Z" localhost/h700-kmod sh /k/modules.sh
python3 -I "$HERE/verify.py" "$K"
# vid:pid -> module for the on-demand drivers, from their own USB aliases.
python3 -I - "$K/out" > "$K/out/ondemand.ids" <<'PY'
import re, sys
for m in ('8821au', '8812au', '8821cu', '88x2bu'):
    ids = set(re.findall(rb'alias=usb:v([0-9A-F]{4})p([0-9A-F]{4})', open(f'{sys.argv[1]}/{m}.ko', 'rb').read()))
    for v, p in sorted(ids):
        print(f'{v.decode().lower()}:{p.decode().lower()} {m}')
PY
echo "modules in $K/out"
