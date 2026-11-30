#!/bin/sh
# SPDX-License-Identifier: MIT
# The kernel's uevent helper while plorpOS runs (plorpos-7ny.46.5): the big
# Realtek USB Wi-Fi drivers (8821au, 8812au, 8821cu, 88x2bu: ~4-6 MB each) are
# loaded only when a dongle for one appears, not at boot - all four at boot
# put the shelf ~0.46 s later (measured 2026-11-30). launch_frontend.sh points
# /proc/sys/kernel/hotplug here, where BaseOS has nothing, and runs it once
# per USB interface already present. The kernel runs it for EVERY uevent, so
# anything but a USB interface being added leaves at once.
case "$ACTION:$MODALIAS" in add:usb:v*) ;; *) exit 0 ;; esac
D=${0%/*}
# usb:vVVVVpPPPP... -> VVVV:PPPP, matched against ondemand.ids (build.sh).
m=$(grep -i -m 1 "^${MODALIAS:5:4}:${MODALIAS:10:4} " "$D/ondemand.ids") || exit 0
m=${m#* }
[ -d "/sys/module/$m" ] || insmod "$D/$m.ko"
