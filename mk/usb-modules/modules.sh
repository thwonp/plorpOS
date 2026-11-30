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
	make HOSTCFLAGS="-O2 -fcommon" KCFLAGS="${KCF:-}" M=/k/m-$name modules >/k/m-$name.log 2>&1 || { grep error /k/m-$name.log | head; exit 1; }
	aarch64-linux-gnu-strip --strip-debug /k/m-$name/*.ko
	cp /k/m-$name/*.ko /k/out/
}
build bt drivers/bluetooth btusb.c btintel.c btintel.h btbcm.c btbcm.h btrtl.c btrtl.h -- btusb.o btintel.o btbcm.o btrtl.o

# rtl8xxxu: RTL8188EU/FU/CU/CUS, 8192CU/EU/FU, 8723AU/BU, 8710BU in one module.
rm -rf /k/m-rtl; mkdir /k/m-rtl; cp /k/rtl-work/*.c /k/rtl-work/*.h /k/m-rtl/
cat > /k/m-rtl/Makefile <<'M'
rtl8xxxu-y := rtl8xxxu_core.o rtl8xxxu_8192e.o rtl8xxxu_8723b.o rtl8xxxu_8723a.o rtl8xxxu_8192c.o rtl8xxxu_8188e.o rtl8xxxu_8188f.o rtl8xxxu_8192f.o rtl8xxxu_8710b.o
obj-m += rtl8xxxu.o
M
make HOSTCFLAGS="-O2 -fcommon" KCFLAGS="-include /k/m-rtl/compat49.h" M=/k/m-rtl modules >/k/m-rtl.log 2>&1 || { grep error /k/m-rtl.log | head; exit 1; }
aarch64-linux-gnu-strip --strip-debug /k/m-rtl/rtl8xxxu.ko
cp /k/m-rtl/rtl8xxxu.ko /k/out/
