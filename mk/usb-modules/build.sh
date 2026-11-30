#!/bin/sh
# Build the USB radio modules for the H700 4.9.170 vendor kernel (plorpos-7ny.46).
# usage: build.sh <work dir>   -- the dir holds p4.img + vendor *.ko (see README.md)
# Needs podman/docker and the 4.9.170 tarball (BaseOS work/audio-build has it).
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
K=$(cd "${1:?usage: build.sh <work dir>}" && pwd)
TARBALL=${LINUX_TARBALL:-$HOME/projects/git/BaseOS/work/audio-build/linux-4.9.170.tar.xz}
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

$DOCKER run --rm -v "$K:/k:Z" localhost/h700-kmod sh /k/modules.sh
python3 -I "$HERE/verify.py" "$K"
echo "modules in $K/out"
