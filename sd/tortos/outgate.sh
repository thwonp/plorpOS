#!/bin/sh
# A USB DAC or Bluetooth headset is silent from the moment PipeWire makes its
# output until the launcher has seen it at a safe level (plorpos-lxzb.49).
# Without this it plays at its own stored level, up to full, for the 30 to 100
# ms until the launcher's cap lands. The launcher's side: sink_resync in
# src/platform_gkd.c and src/platform_rotate.c.
#
# Writes the WirePlumber rule under /run and prints the XDG_CONFIG_DIRS to start
# WirePlumber with. On the GKD, RG DS and Rotate, from their start scripts, and
# only where this file is: a launcher from before it would leave the outputs
# silent, and after a rollback both are gone. Fails, with no rule, where there
# is no pw-cli for the launcher to open the output with.
#
# "wired", the RG DS: its headphones' own output too, which comes with the cable
# (plorpos-lxzb.57). Not on the others: their launcher would not open it.
command -v pw-cli > /dev/null || exit 1
D=/run/plorpos/xdg
C=$D/wireplumber/wireplumber.conf.d
WIRED=
[ "$1" = wired ] && WIRED='{ node.name = "~alsa_output.*HiFi__Headphones__.*" }'
mkdir -p $C && cat > $C/60-plorpos-outgate.conf << EOF || exit 1
monitor.alsa.rules = [ {
  matches = [ { node.name = "~alsa_output.usb-.*" } $WIRED ]
  actions = { update-props = { channelmix.max-volume = 0.0 } }
} ]
monitor.bluez.rules = [ {
  matches = [ { node.name = "~bluez_output.*" } ]
  actions = { update-props = { channelmix.max-volume = 0.0 } }
} ]
EOF
echo "$D:${XDG_CONFIG_DIRS:-/etc/xdg}"
