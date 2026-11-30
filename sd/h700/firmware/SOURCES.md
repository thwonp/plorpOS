# Firmware sources

Binary firmware for the USB Wi-Fi and Bluetooth adapters (plorpos-7ny.46), copied
unmodified from the linux-firmware repository at commit
`45a6ea8a2bf17b5e02fb13c5e0e4ba975e21f5da` (git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git).
The kernel looks for them in `plorpOS/firmware/` first (`firmware_class.path`).
Licence texts are in `licenses/`; each file's licence is named in that repo's WHENCE.

| Files | For | Licence |
|---|---|---|
| `rtlwifi/*` | Realtek RTL8188EU/CU/FU, 8192CU/EU/FU, 8723AU/BU, 8710BU (rtl8xxxu) | LICENCE.rtlwifi_firmware.txt |
| `rtl_bt/*` | Realtek USB Bluetooth (btrtl) | LICENCE.rtlwifi_firmware.txt |
| `rt2870.bin` | Ralink RT2870/3070/3572/5370 etc. (rt2800usb) | LICENCE.ralink-firmware.txt |
| `mt7601u.bin` | MediaTek MT7601U | LICENCE.ralink_a_mediatek_company_firmware |
| `ath9k_htc/*` | Atheros AR9271, AR7010 (ath9k_htc) | LICENCE.open-ath9k-htc-firmware |
