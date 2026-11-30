# USB Wi-Fi / Bluetooth kernel modules for the H700 (BaseOS 4.9.170)

BaseOS's vendor kernel ships no `btusb` and no USB Wi-Fi drivers. We build them
as modules against its own config and export CRCs, and the launcher loads them
when a dongle is plugged in (plorpos-7ny.46).

1. Dump the target's boot partition (partition 4, ~40 MB) to `$K/p4.img` and
   pull its vendor `.ko` files (`8821cs.ko`, `rtl_btlpm.ko`, `mali_kbase.ko`).
2. `mksymvers.py` recovers `Module.symvers` and `kernel.config` from the Image
   (BaseOS `tools/kernel_abi.py` does the CRC recovery; the kernel is gzip'd).
3. `build.sh` runs the build in the `h700-kmod` container against the 4.9.170
   tree. Output: `$K/out/*.ko`, checked against the vendor vermagic and CRCs.

Sources: the 4.9.170 tree's own `btusb`, `rt2800usb`, `mt7601u` and `ath9k_htc`;
lwfinger/rtl8xxxu with our 4.9 backport (`rtl8xxxu/`); and for tier 3,
morrownr's `8821au`, `8812au`, `8821cu` and `88x2bu` (pinned in `build.sh`).

Tiers 1-2 are loaded at every boot (~1.6 MB). The tier 3 Realtek drivers carry
their firmware inside and are ~4-6 MB each; all four at boot put the shelf
~0.46 s later, so they load on demand instead: `out/ondemand.ids` (vid:pid ->
module, from their own aliases) is read by `sd/h700/usb-radio/hotplug.sh`, the
kernel's uevent helper while plorpOS runs.
