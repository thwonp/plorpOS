#!/bin/sh
# One named ALSA PCM per bonded headset: bt_pcm_name and bt_write_asoundrc.
#
# Sourced, never run. radio.sh sources it, so launch.sh has it at boot, to call
# bt_write_asoundrc before the emulator starts, and plat_sleep's radio.sh has
# bt_pcm_name after a wake; the launcher sources it into a shell of its own
# after a pair or a forget (bt_asoundrc in src/bt.c) and calls the same
# function.
#
# ONE COPY. This used to live in launch.sh with a second implementation in C,
# held together by a check that compared the names and nothing else - not the
# block around them, and not which bonds get one. launch.sh cannot call the
# launcher, which does not exist yet at boot, but the launcher can call this,
# and pairing is rare enough that starting a shell for it costs nobody a wait.
# What boot pays is one more small file: reading one cold off this card
# measured about 0.4ms, 2026-09-14.
#
# The file has to exist before the emulator's first PCM open. alsa-lib loads
# its config once and tracks the files it actually read: a .asoundrc created
# later is never noticed, so a config written when a headset CONNECTS arrives
# too late for a resident emulator that opened the speaker at boot. Measured
# 2026-09-05 - it failed in place and then worked immediately on restarting the
# emulator with the file already there.
#
# The bond is persistent ($TORTOS_BT_BONDS/<adapter>/<device>/), so every
# headset that could connect is known now, without waiting for one to. A PCM
# for a headset that is not connected simply fails to open, and the port falls
# back to the speaker and says so - which is ADR-0029's behavior anyway.
#
# One per device rather than one reused name, so switching headsets needs no
# restart. bt_pcm_name is the single place the naming is decided.

# Where bluetoothd keeps bonds: a path compiled into it, so the binary is
# asked. The Brick's BlueZ 5.54 was built with --localstatedir=/etc and uses
# /etc/lib/bluetooth; the Brick Pro's 5.78 uses /var/lib/bluetooth, linked to
# /etc/bluetooth/keys (TortOS-pky.10). Both firmwares have BOTH directories,
# so what is in them proves nothing. Anything short of a clear /var/lib answer
# keeps the Brick's path. Decided once and exported: launch.sh sources this
# before starting tortos.elf, whose bonds() reads it, and plat_sleep's shell
# inherits it rather than grepping 8 MB again.
#
# One grep, not two: 5.54 has no /var/lib/bluetooth string at all, and the
# second check (no /etc/lib string) read the Pro's whole 8.4 MB binary for
# nothing - 3.4 s of every Pro boot (plorpos-act.1). A hit on /var/lib stops
# early in the file.
#
# On the Pro, the link's target rather than the link: the init wrapper makes
# /var/lib/bluetooth only when bluetoothd starts, ~20 s into boot, and by then
# bt_write_asoundrc has run and found nothing - an empty .asoundrc, and every
# headset on the speaker until the next pairing (TortOS-pky.12).
#
# The grep reads the whole binary when it finds nothing - the Brick's 1.2 MB,
# 0.4 s of a cold boot - so its answer is kept on the card per bluetoothd
# build, keyed by size and date from ls -l (no stat on the device), and asked
# again only when a firmware update changes the binary (plorpos-act.7).
if [ -z "$TORTOS_BT_BONDS" ]; then
	_bk=$(ls -l /usr/bin/bluetoothd 2> /dev/null | awk '{print $5, $6, $7, $8}')
	_bc=${USERDATA_PATH:+$USERDATA_PATH/.bt_bluez}
	_bv=
	if [ -n "$_bc" ] && [ -f "$_bc" ]; then
		{ read _ck; read _cv; } < "$_bc"
		[ "$_ck" = "$_bk" ] && _bv=$_cv
	fi
	if [ -z "$_bv" ]; then
		_bv=etc
		grep -q /var/lib/bluetooth /usr/bin/bluetoothd 2> /dev/null && _bv=var
		[ -n "$_bc" ] && [ -n "$_bk" ] && printf '%s\n%s\n' "$_bk" "$_bv" > "$_bc"
	fi
	if [ "$_bv" = var ]; then
		TORTOS_BT_BONDS=/var/lib/bluetooth
		[ -d /etc/bluetooth/keys ] && TORTOS_BT_BONDS=/etc/bluetooth/keys
	else
		TORTOS_BT_BONDS=/etc/lib/bluetooth
	fi
	export TORTOS_BT_BONDS
fi

bt_pcm_name() {
	echo "bt_$(echo "$1" | tr ':' '_')"
}

bt_write_asoundrc() {
	rc=$USERDATA_PATH/.asoundrc
	: > "$rc.tmp"
	for d in "$TORTOS_BT_BONDS"/*/*:*; do
		[ -d "$d" ] || continue
		grep -q '^Trusted=true' "$d/info" 2> /dev/null || continue
		grep -q '^\[LinkKey\]' "$d/info" 2> /dev/null || continue   # see bt_reconnect
		mac=$(basename "$d")
		cat >> "$rc.tmp" <<-EOF
		pcm.$(bt_pcm_name "$mac") {
		    type bluealsa
		    device "$mac"
		    profile "a2dp"
		}
		EOF
	done
	# A USB DAC with no volume control of its own (plorpos-j0b5): the launcher
	# names it dacvol:CARD=<id>, and this puts a software volume in front of
	# it - the control "plorpOS Volume" on the DAC's card, made at the first
	# open, which the volume keys then move (src/btvol.c). Here, not later:
	# alsa-lib reads its config at a process's first open.
	cat >> "$rc.tmp" <<-'EOF'
	pcm.dacvol {
	    @args [ CARD ]
	    @args.CARD { type string }
	    type softvol
	    slave.pcm { type plug slave.pcm { type hw card $CARD } }
	    control { name "plorpOS Volume" card $CARD }
	    min_dB -51.0
	    max_dB 0.0
	    resolution 128
	}
	EOF
	# `default` is deliberately not redefined: ALSA reads this in addition to
	# /etc/asound.conf, and the speaker path must stay exactly as it was.
	mv "$rc.tmp" "$rc"
}
