# Runs inside the h700-kmod container: /k is the work dir.
set -eu
cd /k/linux-4.9.170
export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
[ -f /k/.prepared ] || {
	make HOSTCFLAGS="-O2 -fcommon" olddefconfig modules_prepare >/k/prepare.log 2>&1 || { tail -20 /k/prepare.log; exit 1; }
	touch /k/.prepared
}
cp /k/Module.symvers Module.symvers
mkdir -p /k/out
build() { # build <name> <dir-in-tree> <files...> -- <obj-m list>
	name=$1; shift; dir=$1; shift
	rm -rf /k/m-$name; mkdir -p /k/m-$name
	files=
	while [ "$1" != -- ]; do cp "$dir/$1" /k/m-$name/; shift; done; shift
	echo "obj-m += $*" > /k/m-$name/Makefile
	make HOSTCFLAGS="-O2 -fcommon" M=/k/m-$name modules >/k/m-$name.log 2>&1 || { grep error /k/m-$name.log | head; exit 1; }
	aarch64-linux-gnu-strip --strip-debug /k/m-$name/*.ko
	cp /k/m-$name/*.ko /k/out/
}
build bt drivers/bluetooth btusb.c btintel.c btintel.h btbcm.c btbcm.h btrtl.c btrtl.h -- btusb.o btintel.o btbcm.o btrtl.o
