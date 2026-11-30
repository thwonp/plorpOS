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
cp "$K/kernel.config" "$K/linux-4.9.170/.config"
cat "$HERE/extra.config" >> "$K/linux-4.9.170/.config"
cp "$HERE/modules.sh" "$K/modules.sh"

$DOCKER run --rm -v "$K:/k:Z" localhost/h700-kmod sh /k/modules.sh
echo "modules in $K/out"
