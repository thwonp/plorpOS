#!/bin/sh
# USB Bluetooth for the MagicX Zero 28 (plorpos-0bko): oakMOSS's 4.9.191 kernel
# has the Bluetooth core built in but no btusb. Built from the A133 Tina SDK's
# kernel tree (lichee/linux-4.9, the tree the Zero 28's USB audio modules came
# from) with the device's own config (/proc/config.gz); MODVERSIONS is off, so
# the vermagic is all that has to match.
# usage: build-zero28-btusb.sh <kernel tree> <kernel.config> <out dir>
# Output: btusb.ko btintel.ko btbcm.ko btrtl.ko -> sd/oakmoss/usb-bt/
set -eu
SRC=$(cd "${1:?usage: build-zero28-btusb.sh <tree> <config> <out>}" && pwd)
CFG=$(cd "$(dirname "$2")" && pwd)/$(basename "$2")
OUT=$(mkdir -p "$3" && cd "$3" && pwd)
DOCKER=${DOCKER:-podman}
cp "$CFG" "$OUT/kernel.config"
$DOCKER run --rm -v "$SRC:/src:Z" -v "$OUT:/w:Z" docker.io/library/ubuntu:20.04 sh -c '
set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq > /dev/null
apt-get install -y -qq gcc-aarch64-linux-gnu make bc flex bison libssl-dev perl xz-utils libelf-dev > /dev/null 2>&1
cd /src
cp /w/kernel.config .config
export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
scripts/config --module BT_HCIBTUSB --enable BT_HCIBTUSB_BCM --enable BT_HCIBTUSB_RTL
make HOSTCFLAGS="-O2 -fcommon" olddefconfig modules_prepare > /w/prepare.log 2>&1 || { tail -20 /w/prepare.log; exit 1; }
grep -E "^CONFIG_BT_(HCIBTUSB|INTEL|BCM|RTL)" .config
make HOSTCFLAGS="-O2 -fcommon" M=drivers/bluetooth modules > /w/build.log 2>&1 || { grep -E "error|Error" /w/build.log | head -20; exit 1; }
for m in btusb btintel btbcm btrtl; do cp drivers/bluetooth/$m.ko /w/; done
aarch64-linux-gnu-strip --strip-debug /w/*.ko
'
rm -f "$OUT/kernel.config"
ls -la "$OUT"/*.ko
