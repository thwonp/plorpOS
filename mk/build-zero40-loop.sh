#!/bin/sh
# PortMaster's runtimes on the MagicX Zero 40 (plorpos-0spp.54): the image's
# kernel (4.9.191 #6) has no loop driver, and its squashfs reads xz only -
# every PortMaster runtime is gzip. Two modules make up for it, built from the
# A133 Tina SDK's kernel tree (lichee/linux-4.9) with the device's own config
# (/proc/config.gz); MODVERSIONS is off, so the vermagic is all that has to
# match:
#   loop.ko           drivers/block/loop.c, unmodified
#   squashfs_zlib.ko  fs/squashfs with zlib too, under a name of its own: the
#                     kernel's "squashfs" is built in and keeps the xz images.
#                     BusyBox's mount tries every type in /proc/filesystems,
#                     so a port's plain "mount FILE DIR" finds it.
# pm-run.sh loads them on that kernel alone (uname -rv). The Zero 28's kernel
# has both.
# The tree is no git checkout: it is lichee/linux-4.9 of MagicX's SDK archive,
# mplus_a133_tina_v1.0.tar.gz (md5 957e9383dbfd7bcae98a4766bc1011bd), so the
# two drivers' sources are pinned by their sha256, as are the config and the
# modules that come out.
# usage: build-zero40-loop.sh <kernel tree> <kernel.config> <out dir>
# Output: loop.ko squashfs_zlib.ko -> sd/oakmoss/loop/
set -eu
SRC=$(cd "${1:?usage: build-zero40-loop.sh <tree> <config> <out>}" && pwd)
CFG=$(cd "$(dirname "$2")" && pwd)/$(basename "$2")
OUT=$(mkdir -p "$3" && cd "$3" && pwd)
DOCKER=${DOCKER:-podman}
SRC_SHA=a6ddf665198c558da54b084eef8d0f5f48a5242a903ae05ffc1525d198101415
CFG_SHA=7e6c492b2a0681c6cf4e5738c552df394d92fbf88ee4039f4525421222fd3edc
LOOP_SHA=004f19f27ff24c015650cdb8665fd472fad301842d23add36d9ea4bbb1ef8139
SQFS_SHA=0c4d4281c82f9ecdf4b64b3ce4dbc7b016eca036444c51f8875069288d6cd289
[ "$(cd "$SRC" && LC_ALL=C && export LC_ALL && cat drivers/block/loop.c drivers/block/loop.h fs/squashfs/*.[ch] | sha256sum | cut -d' ' -f1)" = $SRC_SHA ] ||
	{ echo "build-zero40-loop: not the SDK's loop and squashfs sources" >&2; exit 1; }
echo "$CFG_SHA  $CFG" | sha256sum -c --quiet -
cp "$CFG" "$OUT/kernel.config"
$DOCKER run --rm -v "$SRC:/src:Z" -v "$OUT:/w:Z" docker.io/library/ubuntu:20.04 sh -c '
set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq > /dev/null
apt-get install -y -qq gcc-aarch64-linux-gnu make bc flex bison libssl-dev perl xz-utils libelf-dev > /dev/null 2>&1
cd /src
cp /w/kernel.config .config
export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
make HOSTCFLAGS="-O2 -fcommon" olddefconfig modules_prepare > /w/prepare.log 2>&1 || { tail -20 /w/prepare.log; exit 1; }
# The headers must see the config of the running kernel, unchanged: the two
# drivers are switched on here, for their own files only.
mkdir -p /m/loop /m/squashfs
cp drivers/block/loop.c drivers/block/loop.h /m/loop/
echo "obj-m := loop.o
ccflags-y := -DCONFIG_BLK_DEV_LOOP_MIN_COUNT=8" > /m/loop/Makefile
cp fs/squashfs/*.c fs/squashfs/*.h /m/squashfs/
sed -i "s/\.name = \"squashfs\"/.name = \"squashfs_zlib\"/; s/\"squashfs_inode_cache\"/\"squashfs_zlib_inode_cache\"/; s/MODULE_ALIAS_FS(\"squashfs\")/MODULE_ALIAS_FS(\"squashfs_zlib\")/" /m/squashfs/super.c
[ "$(grep -c squashfs_zlib /m/squashfs/super.c)" = 3 ]
echo "obj-m := squashfs_zlib.o
squashfs_zlib-y := block.o cache.o dir.o export.o file.o fragment.o id.o inode.o namei.o super.o symlink.o decompressor.o file_direct.o page_actor.o decompressor_multi_percpu.o xz_wrapper.o zlib_wrapper.o
ccflags-y := -DCONFIG_SQUASHFS_ZLIB" > /m/squashfs/Makefile
for m in loop squashfs; do
	make M=/m/$m modules > /w/build-$m.log 2>&1 || { grep -E "error|Error" /w/build-$m.log | head -20; exit 1; }
	cp /m/$m/*.ko /w/
done
aarch64-linux-gnu-strip --strip-debug /w/*.ko
'
rm -f "$OUT/kernel.config"
echo "$LOOP_SHA  $OUT/loop.ko
$SQFS_SHA  $OUT/squashfs_zlib.ko" | sha256sum -c -
ls -la "$OUT"/*.ko
