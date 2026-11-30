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
