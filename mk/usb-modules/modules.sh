# Runs inside the h700-kmod container: /k is the work dir.
set -eu
cd /k/linux-4.9.170
export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
# ath9k_htc selects MAC80211_LEDS, which the vendor's built-in mac80211 lacks: drop the select.
sed -i '/select MAC80211_LEDS/d' drivers/net/wireless/ath/ath9k/Kconfig
# Prepared again whenever the config changed (cfg stamp), not just once.
cfg=$(md5sum .config | cut -d' ' -f1)
[ "$(cat /k/.prepared 2>/dev/null)" = "$cfg" ] || {
	make HOSTCFLAGS="-O2 -fcommon" olddefconfig modules_prepare >/k/prepare.log 2>&1 || { tail -20 /k/prepare.log; exit 1; }
	md5sum .config | cut -d' ' -f1 > /k/.prepared
}
grep -E "CONFIG_MAC80211_LEDS|CONFIG_RT2800USB=|CONFIG_MT7601U=|CONFIG_ATH9K_HTC=" .config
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
	mkdir -p /k/sym; cp /k/m-$name/Module.symvers /k/sym/$name.symvers 2>/dev/null || true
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

# Tier 3: morrownr's Realtek drivers (build.sh fetched them). cfg80211, no WEXT
# (this kernel has none; verify.py would catch an import of it).
for r in 8821au-20210708 8812au-20210820 8821cu-20210916 88x2bu-20210702; do
	make -C /k/t3/$r ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- KSRC=/k/linux-4.9.170 KVER=4.9.170 \
		HOSTCFLAGS="-O2 -fcommon" -j"$(nproc)" modules > /k/m-$r.log 2>&1 || { grep error /k/m-$r.log | head; exit 1; }
	aarch64-linux-gnu-strip --strip-debug /k/t3/$r/*.ko
	cp /k/t3/$r/*.ko /k/out/
done

# In-tree USB Wi-Fi drivers of the 4.9 tree (tier 2): Ralink RT2870/3070/5370..,
# MediaTek MT7601U, Atheros AR9271. They sit on the built-in mac80211 as they are.
mkdir -p /k/sym
for d in drivers/net/wireless/ralink/rt2x00 drivers/net/wireless/mediatek/mt7601u drivers/net/wireless/ath; do
	n=$(echo $d | tr / _)
	make HOSTCFLAGS="-O2 -fcommon" M=$d modules >/k/m-$n.log 2>&1 || { grep -E "error|Error" /k/m-$n.log | head; exit 1; }
	cp $d/Module.symvers /k/sym/$n.symvers 2>/dev/null || true
	for ko in $(find $d -name '*.ko'); do
		aarch64-linux-gnu-strip --strip-debug $ko
		cp $ko /k/out/
	done
done
