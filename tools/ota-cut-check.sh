#!/bin/sh
# Power cut during an update's install (plorpos-0spp.71): the real boot hook,
# the head of the real launch script and the real ota.sh on a fake card, killed
# before every command that changes the card and halfway through every delete
# and copy. The next start must end in the whole new version, the same files as
# an install nobody cut, with what was added to plorpOS/ kept.
#
# The kill is between commands: the order in which FAT gets those changes onto
# a real card is not tested here.
#   ota-cut-check.sh [SRC]   SRC: a tree whose sd/ to test (default: this one)
#   OTA_CUT_TWICE=1          cut the start after the cut at every step too (slow)
set -u
R=$(cd "${1:-$(dirname "$0")/..}" && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
C=$T/card
fails=0

# Commands that change the card, counted; the one numbered $T/cut ends the
# whole start, as a power cut does ($T/mid: with the command half done).
mkdir "$T/bin"
for c in mv rm cp mkdir sync; do
	real=$(command -v $c)
	cat > "$T/bin/$c" <<EOF
#!/bin/bash
read -r n < "$T/n"; n=\$((n + 1)); echo \$n > "$T/n"
read -r cut < "$T/cut"
echo "$c \$*" >> "$T/log"
if [ \$n = "\$cut" ]; then
	if [ -e "$T/mid" ]; then
		case $c in
		rm) i=0; find "\${@:2}" -type f 2> /dev/null | sort | while read -r f; do
			i=\$((i + 1)); [ \$((i % 2)) = 1 ] && $real -f "\$f"; done ;;
		cp) head -c 3 "\$1" > "\$2" ;;
		esac
	fi
	read -r pg < "$T/pg"
	kill -9 -- "-\$pg"
fi
[ $c = sync ] && exit 0
exec $real "\$@"
EOF
	chmod +x "$T/bin/$c"
done

# head_of SCRIPT PATTERN: SCRIPT up to and with the line that has PATTERN, on the
# fake card. Past that line the real ones touch the hardware.
head_of() {
	grep -qF -- "$2" "$R/$1" || { echo "FAIL $1 has no line with: $2" >&2; exit 1; }
	awk -v p="$2" '{ print } index($0, p) { exit }' "$R/$1" | sed "s#/mnt/SDCARD#$C#g"
}
# One version's files for PORT under $2, each marked $3.
version() {
	mkdir -p "$2/plorpOS/cores" "$2/plorpOS/lib" "$2/Roms/GB/.media"
	for f in tortos.elf cores/a.so cores/b.so lib/l.so; do echo "$3 $f" > "$2/plorpOS/$f"; done
	echo "$3 readme" > "$2/INSTALL.md"
	cp "$R/sd/tortos/ota.sh" "$2/plorpOS/"
	end="echo $3 >> $T/started; sh $C/plorpOS/ota.sh ok $C"
	case $1 in
	miyoo|brick|oakmoss) mkdir -p "$2/.tmp_update" ;;
	*) mkdir -p "$2/System" ;;
	esac
	case $1 in
	miyoo)
		{ head_of sd/miyoo/updater '|| boot_fallback'; echo 'sh "$L/launch.sh"'; } > "$2/.tmp_update/updater"
		{ head_of sd/miyoo/launch.sh 'ota.sh" apply'; echo "$end"; } > "$2/plorpOS/launch.sh" ;;
	brick)
		head_of sd/.tmp_update/tg3040.sh 'sh "$LAUNCH"' > "$2/.tmp_update/updater"; echo fi >> "$2/.tmp_update/updater"
		{ head_of sd/tortos/launch.sh 'ota.sh" apply'; echo "$end"; } > "$2/plorpOS/launch.sh" ;;
	oakmoss)
		head_of sd/oakmoss/updater 'sh "$LAUNCH"' | grep -v '@BOARD@' > "$2/.tmp_update/updater"
		{ head_of sd/oakmoss/launch.sh 'ota.sh" apply'; echo "$end"; } > "$2/plorpOS/launch.sh" ;;
	h700|gkdb)
		{ head_of sd/$1/launch_frontend.sh 'ota.sh" apply'; echo "$end"; } |
			grep -v 'GAVE_UP' > "$2/System/launch_frontend.sh" ;;
	esac
	# a hook that changed: apply leaves files that did not alone
	[ -d "$2/System" ] || echo "# $3" >> "$2/.tmp_update/updater"
}
hook() { [ -d "$C/System" ] && echo "$C/System/launch_frontend.sh" || echo "$C/.tmp_update/updater"; }
start() {   # start CUT: one start, cut at that command (0: not at all)
	echo "$1" > "$T/cut"; echo 0 > "$T/n"; : > "$T/log"; : > "$T/started"
	h=$(hook)
	[ -f "$h" ] || return 0
	# (the subshell keeps the shell's own "Killed" line off the screen)
	( timeout 20 setsid -w sh -c 'echo $$ > "$1/pg"; PATH=$1/bin:$PATH; export PATH; exec sh "$2"' x "$T" "$h" > "$T/out" 2>&1; : ) 2> /dev/null
}
fresh() { rm -rf "$C"; cp -a "$T/before" "$C"; }
# Whole: what an uncut install leaves. .ota/ without its marker is only space.
whole() {
	[ "$(cat "$T/started")" = new ] && [ ! -e "$C/.ota/ready" ] &&
		diff -r -x update.log -x .ota "$T/want" "$C" > "$T/diff"
}
bad() {
	fails=$((fails + 1))
	echo "FAIL $RUN: cut $1"; head -3 "$T/diff" 2> /dev/null; echo "     started: $(tr '\n' ' ' < "$T/started")"
}

# PORT+left: the update does not change the hook, and a cut-off copy of it from
# an earlier power cut lies beside it. That copy must never become the hook.
for RUN in miyoo brick oakmoss h700 gkdb miyoo+left brick+left oakmoss+left h700+left gkdb+left; do
	PORT=${RUN%+left}
	rm -rf "$T/before" "$T/want" "$C"
	version $PORT "$T/before" old
	mkdir -p "$T/before/plorpOS/ssh" "$T/before/Saves/GB"
	echo core > "$T/before/plorpOS/cores/added.so"
	echo key > "$T/before/plorpOS/ssh/authorized_keys"
	echo last > "$T/before/plorpOS/.last"
	echo save > "$T/before/Saves/GB/g.sav"
	version $PORT "$T/before/.ota/new" new
	mkdir -p "$T/before/.ota/new/Roms/NEW"
	printf 'new\n9.9\n' > "$T/before/.ota/ready"
	if [ $RUN != $PORT ]; then
		( cd "$T/before/.ota/new" && find .tmp_update System -type f 2> /dev/null ) > "$T/hook"
		read -r h < "$T/hook"
		cp "$T/before/.ota/new/$h" "$T/before/$h"
		head -c 3 "$T/before/$h" > "$T/before/$h.ota-new"
	fi

	fresh; rm -f "$T/mid"; start 0
	steps=$(cat "$T/n"); cp "$T/log" "$T/steps"
	cp -a "$C" "$T/want"
	if [ "$(cat "$T/started")" != new ] || [ ! -f "$C/plorpOS/cores/added.so" ] || [ ! -f "$C/plorpOS/ssh/authorized_keys" ] ||
	   [ ! -f "$C/plorpOS/.last" ] || [ -e "$C/plorpOS.prev" ] || [ ! -d "$C/Roms/NEW" ] || [ "$steps" -lt 15 ]; then
		echo "FAIL $RUN: the uncut install"; cat "$T/out"; fails=$((fails + 1)); continue
	fi
	cuts=0 before=$fails
	n=1
	while [ $n -le "$steps" ]; do
		step=$(sed -n ${n}p "$T/steps" | sed "s#$C/##g")
		for mid in "" half; do
			rm -f "$T/mid" "$T/diff"
			if [ -n "$mid" ]; then
				case $step in rm*|cp*) : > "$T/mid" ;; *) continue ;; esac
			fi
			fresh; start $n; cuts=$((cuts + 1))
			rm -f "$T/mid"
			if [ -n "${OTA_CUT_TWICE:-}" ]; then
				rm -rf "$T/once"; cp -a "$C" "$T/once"
				m=1
				while :; do
					rm -rf "$C"; cp -a "$T/once" "$C"
					start $m
					[ "$(cat "$T/n")" -lt $m ] && break
					start 0; cuts=$((cuts + 1))
					whole || bad "${mid:-before} step $n ($step), then step $m"
					m=$((m + 1))
				done
				rm -rf "$C"; cp -a "$T/once" "$C"
			fi
			start 0
			whole || bad "${mid:-before} step $n ($step)"
		done
		n=$((n + 1))
	done
	[ $fails = "$before" ] && echo "ok   $RUN: $steps steps, $cuts cuts, the next start always ends in the whole new version"
done
[ $fails -eq 0 ] && echo "ota cut: all passed" || { echo "ota cut: $fails FAILED"; exit 1; }
