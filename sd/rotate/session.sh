#!/bin/sh
# The Rotate's session (plorpos-3yv): plorpos.service runs this under its own
# D-Bus. PipeWire owns the codec, so Muse and a game share it the GKD's way
# and the sc2730's habit of resetting HPL/HPR Gain at every PCM open happens
# once, not at every track. sway then runs launch.sh (sway.conf).
DIR=$(cd "$(dirname "$0")/.." && pwd)
# Check for update's download goes in before anything in plorpOS/ starts, and
# this script starts again as the update has it (plorpos-koo, ota.sh).
[ -f "${DIR%/*}/.ota/ready" ] && sh "$DIR/ota.sh" apply "${DIR%/*}" && exec /bin/sh "$0" "$@"
export XDG_RUNTIME_DIR=/run/plorpos
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
# base618's device tree, so opening the swivel wakes from deep sleep
# (plorpos-5eq.25), with 15 ms key debounce (plorpos-3yv.116: at 2 ms a
# button bounced on release into a second press) and active pull-ups on
# all 16 gamepad inputs, over the ones earlier
# cards shipped - only those exact files: a device tree someone changed is
# theirs. U-Boot reads it at boot, so the launcher says so and restarts once
# (system-updated).
dtb_update() {
	CUR=/boot/dtb/sprd/ums512-rg-rotate.dtb
	NEW=$DIR/rotate/boot/ums512-rg-rotate.dtb
	NEW_MD5=d10d3fa78ba39050d5056a997a2f597f
	[ -f "$CUR" ] && [ -f "$NEW" ] || return 0
	CUR_MD5=$(md5sum < "$CUR" | cut -c1-32)
	case $CUR_MD5 in
	f71e3340bc8266d88ac6eff107f09c29|ee1a8c4efcfef4270fba3036e79e3b78|978f10eef851b295d16865e8b07aed6e) ;;
	*) return 0 ;;
	esac
	[ "$(md5sum < "$NEW" | cut -c1-32)" = $NEW_MD5 ] || return 0
	cp "$CUR" "$CUR.bak-$(echo $CUR_MD5 | cut -c1-8)" && cp "$NEW" "$CUR.new" && sync &&
		[ "$(md5sum < "$CUR.new" | cut -c1-32)" = $NEW_MD5 ] &&
		mv -f "$CUR.new" "$CUR" && sync || { rm -f "$CUR.new"; return 0; }
	echo "session: device tree updated (swivel wake, key debounce, gamepad pull-ups); restarting once"
	: > "$XDG_RUNTIME_DIR/system-updated"
}
dtb_update
# Mesa 26.1.6 (Debian trixie-backports, plorpos-0spp.11.4.1) over the 25.0.7
# every card so far has: Dreamcast at 640x480 52.3 -> 58.0 fps, and the Panfrost
# preload over-write mesa_fix works around is fixed in it. The ten packages
# (arm64 and armhf: libegl-mesa0 libgbm1 libgl1-mesa-dri libglx-mesa0
# mesa-libgallium) ride in plorpOS/rotate/mesa/ with a SHA256SUMS and are put in
# only where arm64 (and armhf, if it is there) is exactly Debian's 25.0.7-2+deb13u1.
# The update does not carry 25.0.7 back: going back is reinstalling the v2.0.1
# update (docs/install-rotate.md). If dpkg refuses the new packages it has
# changed nothing it could not finish, so the card is left as it was, the reason
# is in .userdata/rotate/mesa26-update.log and mesa26.skip stops a retry at every
# start (delete it to try again). .userdata/rotate/mesa26.skip = leave it be.
# .userdata/rotate/mesa26.inprogress is written before dpkg starts and removed
# after it: power lost in between leaves it, and the next start finishes the
# install (dpkg -i again over the half-done one) before sway loads anything.
# sway starts after this, so nothing has the old libraries mapped and no
# restart is needed (the update's own restart is the only one).
mesa26_update() {
	M=$DIR/rotate/mesa
	U=${DIR%/*}/.userdata/rotate
	OLDV=25.0.7-2+deb13u1
	NEWV=26.1.6-1~bpo13+1
	PKGS="libegl-mesa0 libgbm1 libgl1-mesa-dri libglx-mesa0 mesa-libgallium"
	[ -f "$M/SHA256SUMS" ] && mkdir -p "$U" && [ ! -e "$U/mesa26.skip" ] || return 0
	pkgver() { dpkg-query -W -f '${db:Status-Status} ${Version}' "mesa-libgallium:$1" 2>/dev/null; }
	if [ -e "$U/mesa26.inprogress" ]; then
		dpkg --configure -a > /dev/null 2>&1
		echo "session: finishing an interrupted Mesa 26 install"
	else
		[ "$(pkgver arm64)" = "installed $OLDV" ] || return 0
		case $(pkgver armhf) in "installed $OLDV"|"") ;; *) return 0 ;; esac
	fi
	ARCHES=arm64
	[ -n "$(pkgver armhf)" ] && ARCHES="arm64 armhf"
	NEW=
	for a in $ARCHES; do for p in $PKGS; do
		NEW="$NEW $M/${p}_${NEWV}_$a.deb"
	done; done
	for f in $NEW; do
		[ -f "$f" ] && [ "$(awk -v n="${f##*/}" '$2 == n {print $1}' "$M/SHA256SUMS")" = "$(sha256sum < "$f" | cut -d' ' -f1)" ] ||
			{ echo "session: Mesa 26 update skipped, ${f##*/} is missing or damaged"; return 0; }
	done
	[ "$(df -Pk / | awk 'NR==2 {print $4}')" -gt 204800 ] || { echo "session: Mesa 26 update skipped, / is nearly full"; return 0; }
	: > "$U/mesa26.inprogress" && sync
	export DEBIAN_FRONTEND=noninteractive
	# shellcheck disable=SC2086
	if dpkg -i $NEW > "$U/mesa26-update.log" 2>&1; then
		echo "session: Mesa $NEWV installed"
	else
		echo "session: Mesa $NEWV would not install (see $U/mesa26-update.log); left as it was"
		dpkg --configure -a >> "$U/mesa26-update.log" 2>&1
		: > "$U/mesa26.skip"
	fi
	rm -f "$U/mesa26.inprogress"
	sync
}
mesa26_update
# The ports' own Mesa (/usr/lib/plorpos-mesa, mk/build-ports-mesa.sh, for
# PortMaster's ports) goes 25.0.7 -> 26.1.6 the same way (plorpos-3yv.117: it has
# the same Panfrost preload over-write): only where it is the 25.0.7 build, from
# rotate/portsmesa.tar.xz beside its .sha256, unpacked next to it and renamed in,
# the old one kept as plorpos-mesa.25.0.7. A cut between the two renames leaves
# no plorpos-mesa (ports then use Debian's Mesa) and a .new, which the next start
# renames in. mesa26.skip leaves it alone too.
portsmesa_update() {
	T=$DIR/rotate/portsmesa.tar.xz
	D=/usr/lib/plorpos-mesa
	U=${DIR%/*}/.userdata/rotate
	[ ! -d "$D" ] && [ -d "$D.new" ] && [ -f "$D.new/lib/libgallium-26.1.6.so" ] && mv "$D.new" "$D" && sync
	[ -f "$T" ] && [ -f "$T.sha256" ] && [ ! -e "$U/mesa26.skip" ] || return 0
	[ -f "$D/lib/libgallium-25.0.7.so" ] || return 0
	[ "$(sha256sum < "$T" | cut -d' ' -f1)" = "$(cut -d' ' -f1 "$T.sha256")" ] || { echo "session: ports Mesa update skipped, damaged"; return 0; }
	[ "$(df -Pk / | awk 'NR==2 {print $4}')" -gt 102400 ] || return 0
	rm -rf "$D.new" "$D.25.0.7"
	mkdir "$D.new" && tar -C "$D.new" -xJf "$T" && [ -f "$D.new/lib/libgallium-26.1.6.so" ] || { rm -rf "$D.new"; echo "session: ports Mesa update skipped, unpack failed"; return 0; }
	sync
	mv "$D" "$D.25.0.7" && mv "$D.new" "$D" && sync && echo "session: ports Mesa 26.1.6 installed (old: $D.25.0.7)"
}
portsmesa_update
# Debian trixie's Mesa 25.0.7 packs Panfrost's padding attribute buffer 256
# bytes into a 32-byte allocation instead of 16 (a cast without parentheses,
# Mesa 455b9360, fixed in 25.3). Where the allocation ends a pool page that
# store segfaults: Sonic Adventure 2 on Flycastrophe crashed at boot in 2 of 6
# runs (plorpos-0spp.11.3). One byte of the Mali-G52 (v7) copy of
# pan_preload_emit_pre_frame_dcd, str q31, [x0, #256] -> #16, in that exact
# file only, once, before anything maps it. Skips by itself on Mesa 26 (the
# file is gone) and on a card whose Mesa is anyone else's.
mesa_fix() {
	LIB=/usr/lib/aarch64-linux-gnu/libgallium-25.0.7-2+deb13u1.so
	OFF=19500565
	[ -f "$LIB" ] && [ "$(od -An -tx1 -j $OFF -N1 "$LIB" | tr -d ' ')" = 40 ] || return 0
	[ "$(md5sum < "$LIB" | cut -c1-32)" = 972321be041b7779f9c36277cd373a81 ] || return 0
	cp -p "$LIB" "$LIB.new" && printf '\004' | dd of="$LIB.new" bs=1 seek=$OFF conv=notrunc 2>/dev/null &&
		[ "$(md5sum < "$LIB.new" | cut -c1-32)" = 11d29ea2bc9a9677152a9860590abea5 ] &&
		mv -f "$LIB.new" "$LIB" && sync && echo "session: Mesa Panfrost preload fix applied" ||
		rm -f "$LIB.new"
}
mesa_fix
# /run outlives a restart of the service: an old sway's IPC socket would be
# the first swaymsg finds.
rm -f "$XDG_RUNTIME_DIR"/sway-ipc.*.sock
pipewire &
# A new DAC or headset stays silent until the launcher has set its level.
if GATE=$(sh "$DIR/outgate.sh"); then XDG_CONFIG_DIRS=$GATE wireplumber & else wireplumber & fi
pipewire-pulse &
exec sway -c "$DIR/rotate/sway.conf"
