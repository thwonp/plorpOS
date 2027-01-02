#!/bin/bash
# check-payload.sh: a release build that silently drops a shelf, a core, the PSP
# assets or the wrong diatom must FAIL here (plorpos v2.0.2 release rehearsal).
#
#   check-payload.sh [PORT=]ARTIFACT...        ARTIFACT = release zip or an unpacked payload dir
#
# PORT is one of: brick gkd gkd350based gkdb h700 rgds rotate rotate-update zero40 zero28
#                 miyoominiflip nano.  For a zip it is read from the name
#                 (plorpOS-v<VER>-<port>.zip); a directory needs PORT=dir.
#
# Environment:
#   RC_DIR      plorpOS worktree the payloads came from (its vendor/ is the drift reference)   [the tree this script is in]
#   DIATOM_DIR  diatom worktree holding build/<port>/diatom, the INTENDED builds              [$RC_DIR/../diatom, as mk/payload.sh]
#   DIATOM_ELF_<port>  override of one expected diatom path (port with - as _, e.g. DIATOM_ELF_rotate)
#   MK_DIR      mk/ of the plorpOS tree whose build scripts hold the pins                   [$RC_DIR/mk]
#               Pins are READ from the build scripts (arqn64, flycastrophe, ppsspp, fake08, arqatr, pokedaisy-ds,
#               dsperate, dsperate-brick), so a re-pin there is picked up here.
#   SHA_ARQN64 SHA_FLYCASTROPHE SHA_PPSSPP SHA_FAKE08 SHA_ARQATR SHA_POKEDAISY_DS SHA_DSPERATE_BRICK SHA_SDL_H700 SHA_ZERO_LIB32 SHA_ZERO_PMTOOLS   override a pin
#   KEEP=1      keep the unpacked tree under $WORK
#   WORK        scratch (default ~/.cache/payload-check; NOT /tmp: it is tmpfs)
# The Nano zip (PORT nano) is not laid out like a regular payload: only its negative checks run;
# the vendor-drift, launcher and diatom checks are skipped with a message.
# Exit 0 only if every artifact passes every check. Prints one block per artifact and a final table.
# Never writes into the repos.
set -u
RC_DIR=${RC_DIR:-$(cd "$(dirname "$0")/.." && pwd)}
DIATOM_DIR=${DIATOM_DIR:-$RC_DIR/../diatom}
WORK=${WORK:-$HOME/.cache/payload-check}
MK_DIR=${MK_DIR:-$RC_DIR/mk}
[ -d "$MK_DIR" ] || { echo "check-payload: MK_DIR $MK_DIR is not a directory (set RC_DIR or MK_DIR)" >&2; exit 2; }
mkpin() { # build script -> the 64-hex sha on its first (SHA|FC_SHA|...)= line; empty if none
	sed -n 's/^[A-Z0-9_]*SHA=\(\${[A-Z0-9_]*:-\)\{0,1\}\([0-9a-f]\{64\}\).*/\2/p' "$MK_DIR/$1" 2>/dev/null | head -1
}
SHA_ARQN64=${SHA_ARQN64:-$(mkpin build-arqn64-core.sh)}               # arq_n64 (all WANT3 ports)
SHA_FLYCASTROPHE=${SHA_FLYCASTROPHE:-$(mkpin build-flycastrophe-core.sh)}
SHA_PPSSPP=${SHA_PPSSPP:-$(mkpin build-ppsspp-core.sh)}
SHA_FAKE08=${SHA_FAKE08:-$(mkpin build-fake08.sh)}
SHA_ARQATR=${SHA_ARQATR:-$(mkpin build-arqatr-core.sh)}               # arq_atr: both Atari shelves
SHA_POKEDAISY_DS=${SHA_POKEDAISY_DS:-$(mkpin build-pokedaisy-ds-core.sh)}  # one build; payload.sh takes it from vendor/cores-brick on every port
SDLPIN=$(sed -n 's/^SDL_OUT_SHA=\([0-9a-f]\{64\}\).*/\1/p' "$MK_DIR/fetch-h700-sysroot.sh" 2>/dev/null | head -1)
SHA_SDL_H700=${SHA_SDL_H700:-$SDLPIN}                                   # h700 lib/libSDL2-2.0.so.0 (mk/fetch-h700-sysroot.sh builds it; a checkout's sysroot copy can be stale)
# Zero 40 / Zero 28 PortMaster runtimes: mk/build-lib32-zero40.sh and mk/build-pmtools-h700.sh zero40 pull Debian bookworm
# packages with apt at build time (unpinned: glibc deb12u14 -> u15 changed them on 2026-12-18), so the field-proven v2.0.1
# files are shipped instead (copied into build/zero40/) and pinned here (sha256; identical in the 2.0.1 zero28 and zero40 zips).
SHA_ZERO_LIB32=${SHA_ZERO_LIB32:-d990e1b105f13d9b6fe64addf4aa02b5bb4fecfc8ca10cf85de9fe983dc0ba7b}      # md5 eed57753
SHA_ZERO_PMTOOLS=${SHA_ZERO_PMTOOLS:-e9b205e0cbab9ec069e81ef9313421fb52426e4c15b21bc45e57b449ef4000d3}   # md5 ae440291
SHA_DSPERATE_BRICK=${SHA_DSPERATE_BRICK:-$(mkpin build-dsperate-brick.sh)}  # v4.6.0-lr.1 glibc 2.29, no PGO: the DS shelf core of EVERY port (plorpos-me11.6)
for v in SHA_ARQN64 SHA_FLYCASTROPHE SHA_PPSSPP SHA_FAKE08 SHA_ARQATR SHA_POKEDAISY_DS SHA_DSPERATE_BRICK SHA_SDL_H700; do
	echo "${!v}" | grep -qE '^[0-9a-f]{64}$' || { echo "check-payload: no valid pin for $v (MK_DIR=$MK_DIR); fix MK_DIR or set $v" >&2; exit 2; }
done
ROTATE_MIN_MB=${ROTATE_MIN_MB:-115}   # the Rotate update zip is expected ~136 MB (26.1.6 mesa debs + portsmesa.tar.xz inside; no 25.0.7 debs since 2.0.2)
ROTATE_MAX_MB=${ROTATE_MAX_MB:-150}

[ $# -gt 0 ] || { sed -n '2,/^set -u/p' "$0" | sed 's/^# \?//' | head -30; exit 2; }
mkdir -p "$WORK"
TOTAL_FAIL=0
SUMMARY=()

pin_for() { # core port -> pinned sha or empty
	case $1 in arq_n64) echo $SHA_ARQN64;; flycastrophe) echo $SHA_FLYCASTROPHE;; ppsspp) echo $SHA_PPSSPP;;
		fake08) echo $SHA_FAKE08;; arq_atr) echo $SHA_ARQATR;; pokedaisy_ds) echo $SHA_POKEDAISY_DS;;
		dsperate) echo $SHA_DSPERATE_BRICK;; esac
}
dport_of() { # port -> diatom build dir
	case $1 in gkd350based|gkdb) echo gkd;; rotate-update) echo rotate;; miyoominiflip) echo miyoo;; *) echo "$1";; esac
}
row_of() { # file system-name -> the sys| row ('' if absent); matches field 2 exactly
	awk -F'|' -v n="$2" '$1=="sys" && $2==n {print; exit}' "$1"
}

for arg in "$@"; do
	FAIL=0; WARN=0
	ok()   { echo "  ok    $*"; }
	bad()  { echo "  FAIL  $*"; FAIL=$((FAIL+1)); }
	warn() { echo "  warn  $*"; WARN=$((WARN+1)); }
	case $arg in *=*) PORT=${arg%%=*}; ART=${arg#*=};; *) ART=$arg; PORT=;; esac
	echo "== $ART"
	if [ -z "$PORT" ]; then
		b=$(basename "$ART" .zip)
		PORT=$(echo "$b" | sed -n 's/^plorpOS-v[0-9.]*[a-z0-9-]*-\(brick\|gkd350based\|h700\|rgds\|zero40\|zero28\|rotate-update\|miyoominiflip\|nano\)$/\1/p')
		[ -n "$PORT" ] || PORT=$(echo "$b" | sed -n 's/.*-\([a-z0-9]*\)$/\1/p')
	fi
	[ -n "$PORT" ] || { bad "cannot tell the port; use PORT=path"; SUMMARY+=("$arg FAIL(port)"); TOTAL_FAIL=$((TOTAL_FAIL+1)); continue; }
	echo "  port  $PORT"
	[ -e "$ART" ] || { bad "no such artifact"; SUMMARY+=("$PORT FAIL(missing)"); TOTAL_FAIL=$((TOTAL_FAIL+1)); continue; }

	# ---- unpack -------------------------------------------------------------
	if [ -d "$ART" ]; then
		T=$(cd "$ART" && pwd); SIZE_NOTE="dir"
	else
		T=$WORK/$PORT.$$; rm -rf "$T"; mkdir -p "$T"
		ZB=$(stat -c %s "$ART"); SIZE_NOTE="$ZB bytes ($((ZB/1048576)) MB)"
		unzip -q "$ART" -d "$T" || { bad "unzip failed"; SUMMARY+=("$PORT FAIL(unzip)"); TOTAL_FAIL=$((TOTAL_FAIL+1)); continue; }
		unzip -tq "$ART" >/dev/null 2>&1 && ok "zip integrity" || bad "zip integrity (unzip -t)"
	fi
	echo "  size  $SIZE_NOTE   sha256 $([ -f "$ART" ] && sha256sum "$ART" | cut -d' ' -f1 || echo -)"
	if [ "$PORT" = rotate-update ] && [ -f "$ART" ]; then
		mb=$((ZB/1048576))
		if [ $mb -ge $ROTATE_MIN_MB ] && [ $mb -le $ROTATE_MAX_MB ]; then ok "Rotate update zip $mb MB (expected ~136, accepted $ROTATE_MIN_MB-$ROTATE_MAX_MB)"
		else bad "Rotate update zip is $mb MB, expected ~136 ($ROTATE_MIN_MB-$ROTATE_MAX_MB): mesa debs / portsmesa dropped or doubled?"; fi
	fi
	P=$(find "$T" -maxdepth 3 -type d -name plorpOS | head -1)
	[ -n "$P" ] || { bad "no plorpOS/ folder in the artifact"; SUMMARY+=("$PORT FAIL(nofolder)"); TOTAL_FAIL=$((TOTAL_FAIL+1)); continue; }
	CARD=$(dirname "$P")

	# ---- which shelves this port must carry ---------------------------------
	case $PORT in miyoominiflip|nano) WANT3=0;; *) WANT3=1;; esac
	CFG=$P/systems.cfg

	if [ "$PORT" = nano ]; then
		# The Nano has no systems.cfg and none of the three: assert none leaked in.
		[ -f "$CFG" ] && bad "Nano payload has a systems.cfg" || ok "no systems.cfg (Nano has its own shelf)"
		if find "$T" \( -iname '*n64*' -o -iname '*flycast*' -o -iname '*ppsspp*' -o -iname 'arq_*' \) | grep -q .; then
			bad "N64/DC/PSP files in the Nano payload: $(find "$T" \( -iname '*n64*' -o -iname '*flycast*' -o -iname '*ppsspp*' \) | head -3 | tr '\n' ' ')"
		else ok "no N64/DC/PSP files (Nano has none)"; fi
	else
		[ -f "$CFG" ] && ok "systems.cfg ($(grep -c '^sys|' "$CFG") shelves)" || { bad "no $CFG"; CFG=/dev/null; }
		# duplicate shelf names would mean a row appended twice
		d=$(awk -F'|' '$1=="sys"{print $2}' "$CFG" | sort | uniq -d | tr '\n' ' '); [ -z "$d" ] && ok "no duplicate shelf rows" || bad "duplicate shelf rows: $d"
		for pair in "Nintendo 64:arq_n64" "Dreamcast:flycastrophe" "PSP:ppsspp"; do
			sysn=${pair%%:*}; core=${pair##*:}
			row=$(row_of "$CFG" "$sysn")
			if [ $WANT3 = 1 ]; then
				if [ -z "$row" ]; then bad "$sysn row MISSING from systems.cfg (shelf dropped)"
				else
					rc=$(echo "$row" | awk -F'|' '{print $4}')
					[ "$rc" = "$core" ] && ok "$sysn row -> core $core" || bad "$sysn row names core '$rc', expected $core"
				fi
			else
				[ -z "$row" ] && ok "$sysn row absent (correct for $PORT)" || bad "$sysn row present on $PORT (must not ship)"
			fi
		done
		# every core any row names must be in cores/ (a dropped core with its row kept)
		f0=$FAIL
		for c in $(awk -F'|' '$1=="sys"{print $4}' "$CFG" | sort -u | grep -vx portmaster); do   # Ports shelf: PortMaster, no core
			[ -f "$P/cores/${c}_libretro.so" ] || bad "core ${c}_libretro.so named by systems.cfg but not in plorpOS/cores"
		done
		[ $FAIL -eq $f0 ] && ok "every core a shelf names is in plorpOS/cores"
	fi

	# ---- pinned cores -------------------------------------------------------
	for core in arq_n64 flycastrophe ppsspp; do
		f=$P/cores/${core}_libretro.so; want=$(pin_for $core $PORT)
		if [ $WANT3 = 1 ]; then
			if [ ! -f "$f" ]; then bad "$core core missing from payload"
			else got=$(sha256sum "$f" | cut -d' ' -f1)
				[ "$got" = "$want" ] && ok "$core sha256 ${got:0:12}.. = pin" || bad "$core sha256 $got != pin $want"
			fi
		else
			[ -f "$f" ] && bad "$core core shipped on $PORT" || ok "$core core not shipped (correct)"
		fi
	done
	# DS (DSperate per platform family, PokeDaisy DS), PICO-8 (fake08) and the Ataris (arq_atr): required where the port ships them
	# (DS + PokeDaisy on every WANT3 port; the other two where a shelf row names them); wherever present they must equal the pin.
	for core in dsperate pokedaisy_ds fake08 arq_atr; do
		[ "$PORT" = nano ] && continue   # the Nano has its own ARMv7 PicoArch cores
		f=$P/cores/${core}_libretro.so; want=$(pin_for $core $PORT)
		need=0
		[ "$PORT" != nano ] && { [ $WANT3 = 1 ] && [ $core != fake08 ] && [ $core != arq_atr ] && need=1; awk -F'|' -v c=$core '$1=="sys" && $4==c {f=1} END{exit !f}' "$CFG" && need=1; }
		if [ "$PORT" = miyoominiflip ] && { [ $core = fake08 ] || [ $core = arq_atr ]; } && [ -f "$f" ]; then
			# the Flip's are its own 32-bit builds (mk/flip-cores/build-<core>.sh), pinned by md5 in cores.lock
			lockmd5=$(awk -F'\t' -v c=$core '$1==c{print $NF}' "$RC_DIR/mk/flip-cores/cores.lock"); got=$(md5sum "$f" | cut -d' ' -f1)
			[ -n "$lockmd5" ] && [ "$got" = "$lockmd5" ] && ok "$core (Flip armv7 build) md5 $got = cores.lock" || bad "$core (Flip armv7 build) md5 $got != cores.lock ${lockmd5:-<none>}"
		elif [ -f "$f" ]; then got=$(sha256sum "$f" | cut -d' ' -f1)
			[ "$got" = "$want" ] && ok "$core sha256 ${got:0:12}.. = pin" || bad "$core sha256 $got (md5 $(md5sum "$f" | cut -d' ' -f1)) != pin $want"
		elif [ $need = 1 ]; then bad "$core core missing from payload (pin ${want:0:12}..)"
		else ok "$core core not shipped (not required on $PORT)"; fi
	done
	# Native PICO-8 in Diatom on the Flip: without the core or its shim PICO-8 runs the old way, with no states, and nobody
	# would notice (plorpos-prsg.12). PICO-8 itself is the owner's: in no zip.
	if [ "$PORT" = miyoominiflip ]; then
		for c in pico8_native:pico8_native_libretro.so pico8_native_shim32.so:pico8_native_shim32.so; do
			lockmd5=$(awk -F'\t' -v c=${c%%:*} '$1==c{print $NF}' "$RC_DIR/mk/flip-cores/cores.lock"); got=$(md5sum "$P/cores/${c##*:}" 2>/dev/null | cut -d' ' -f1)
			[ -n "$got" ] && [ "$got" = "$lockmd5" ] && ok "${c##*:} md5 $got = cores.lock" || bad "${c##*:} md5 ${got:-<not there>} != cores.lock ${lockmd5:-<none>}"
		done
	fi
	own=$(find "$T" \( -name pico8_64 -o -name pico8_dyn -o -name pico8 -type f -o -name pico8.dat \) | head -3 | tr '\n' ' ')
	[ -z "$own" ] && ok "no file of PICO-8's own" || bad "PICO-8's own files shipped: $own"
	# every shipped core equals the vendor/ build it came from (drift / stray binary)
	if [ "$PORT" = nano ]; then ok "skipped: vendor-drift check (Nano is out of scope, not laid out like a regular payload)"
	elif [ -d "$P/cores" ] && [ -d "$RC_DIR/vendor" ]; then
		n=0; drift=0
		for f in "$P"/cores/*.so; do
			[ -f "$f" ] || continue; n=$((n+1)); b=$(basename "$f"); got=$(sha256sum "$f" | cut -d' ' -f1); hit=0
			for v in "$RC_DIR"/vendor/cores*/"$b"; do [ -f "$v" ] && [ "$(sha256sum "$v" | cut -d' ' -f1)" = "$got" ] && hit=1; done
			if [ $hit = 0 ]; then
				# Flip cores are built elsewhere (FLIP_CORES); only report them
				if [ "$PORT" = miyoominiflip ]; then warn "$b not from vendor/ (Flip cores come from flip-cores/out)"; else bad "$b matches no vendor/ build"; drift=1; fi
			fi
		done
		[ $drift = 0 ] && ok "$n shipped cores, each equals a vendor/ build"
	fi

	# ---- PSP assets ---------------------------------------------------------
	if [ "$PORT" != nano ]; then
		A=$CARD/Bios/PPSSPP
		if [ $WANT3 = 1 ]; then
			if [ -d "$A" ]; then
				miss=""; for x in compat.ini font_atlas.zim ppge_atlas.zim flash0 lang shaders gamecontrollerdb.txt; do [ -e "$A/$x" ] || miss="$miss $x"; done
				[ -z "$miss" ] && ok "Bios/PPSSPP present ($(find "$A" -type f | wc -l) files)" || bad "Bios/PPSSPP missing:$miss"
				# The core's own compat.ini, not an older core's left in vendor/: 30 FPS Limit's Auto is this list.
				grep -q '^\[LimitFlipsTo30\]' "$A/compat.ini" 2>/dev/null && ok "compat.ini has the 30 fps games" ||
					bad "compat.ini is an older PPSSPP's (no LimitFlipsTo30): mk/build-ppsspp-core.sh makes vendor/ppsspp-assets"
				if [ -d "$RC_DIR/vendor/ppsspp-assets" ]; then
					a=$(cd "$RC_DIR/vendor/ppsspp-assets" && find . -type f | wc -l); b=$(cd "$A" && find . -type f | wc -l)
					[ "$a" = "$b" ] && ok "Bios/PPSSPP file count = vendor/ppsspp-assets ($a)" || bad "Bios/PPSSPP has $b files, vendor/ppsspp-assets $a"
				fi
			else bad "Bios/PPSSPP missing (PSP assets dropped)"; fi
		else
			[ -d "$A" ] && bad "Bios/PPSSPP shipped on $PORT" || ok "no Bios/PPSSPP (correct)"
		fi
	fi

	# ---- binaries: diatom md5 must equal the intended build -----------------
	DP=$(dport_of "$PORT"); ev="DIATOM_ELF_${PORT//-/_}"
	want_elf=${!ev:-$DIATOM_DIR/build/$DP/diatom}
	if [ "$PORT" = nano ]; then
		ok "no diatom on the Nano (PicoArch)"
	elif [ ! -f "$want_elf" ]; then bad "intended diatom $want_elf not found; cannot compare (set DIATOM_DIR, or DIATOM_ELF_${PORT//-/_})"
	elif [ ! -f "$P/diatom" ]; then bad "no plorpOS/diatom in the payload"
	else
		w=$(md5sum "$want_elf" | cut -d' ' -f1); g=$(md5sum "$P/diatom" | cut -d' ' -f1)
		[ "$w" = "$g" ] && ok "diatom md5 $g = intended build ($want_elf)" || bad "diatom md5 $g != intended $w ($want_elf): wrong/default ../diatom?"
		# the diatom commit in a8f995d is not stamped in the ELF; guard against the default ../diatom explicitly
		[ -f "$RC_DIR/../diatom/build/$DP/diatom" ] && [ "$(md5sum "$RC_DIR/../diatom/build/$DP/diatom" | cut -d' ' -f1)" = "$g" ] && [ "$want_elf" != "$RC_DIR/../diatom/build/$DP/diatom" ] && bad "payload diatom equals the DEFAULT ../diatom build"
	fi
	echo "  md5   launcher $(md5sum "$P/tortos.elf" 2>/dev/null | cut -d' ' -f1)   diatom $(md5sum "$P/diatom" 2>/dev/null | cut -d' ' -f1)   muse $(md5sum "$P/muse" 2>/dev/null | cut -d' ' -f1)"
	if [ "$PORT" = nano ]; then ok "skipped: launcher check (Nano is out of scope, not laid out like a regular payload)"
	else [ -f "$P/tortos.elf" ] && ok "launcher tortos.elf present" || bad "no launcher plorpOS/tortos.elf"; fi
	# The video player and its libraries' licence texts, on the same ports as the three cores above (plorpos-b94k.2).
	if [ $WANT3 = 1 ]; then
		[ -f "$P/plorpos-video" ] && ok "video player present" || bad "no video player plorpOS/plorpos-video"
		[ -f "$P/LICENSES/video/COPYING.LGPLv3" ] && ok "video player licence texts" || bad "no plorpOS/LICENSES/video (LGPL texts)"
	else [ -f "$P/plorpos-video" ] && bad "video player shipped on $PORT" || ok "no video player (correct)"; fi
	if [ "$PORT" != miyoominiflip ] && [ "$PORT" != nano ]; then
		for f in tailscaled syncthing; do [ -f "$P/$f" ] && ok "$f present" || bad "$f missing"; done
	fi

	# The bezels (plorpos-nxyf): without them the device only lacks a menu row, so nobody would notice.
	if [ "$PORT" != nano ]; then
		[ -f "$P/bezels/CREDITS.md" ] && ls "$P"/bezels/*/*.bez >/dev/null 2>&1 && ok "bezels present ($(ls "$P"/bezels/*/*.bez | wc -l) files)" || bad "no bezels or no credits in plorpOS/bezels"
	fi

	# ---- H700: the patched SDL (RG28XX turned panel) -------------------------
	# sysroot-h700 is gitignored and copied between checkouts; a stale one ships an SDL without
	# SDL_PANEL_CCW and the RG28XX shelf is drawn unturned. Exact pin + string check.
	if [ "$PORT" = h700 ]; then
		for l in lib/libSDL2-2.0.so.0 lib32/libSDL2-2.0.so.0; do
			if [ ! -f "$P/$l" ]; then bad "$l missing from the h700 payload"
			elif grep -aq SDL_PANEL_CCW "$P/$l"; then ok "$l has SDL_PANEL_CCW (RG28XX panel turn)"
			else bad "$l has NO SDL_PANEL_CCW: stale/unpatched SDL (rebuild sysroot-h700: mk/fetch-h700-sysroot.sh; lib32: mk/build-sdl2-armhf.sh)"; fi
		done
		g=$(sha256sum "$P/lib/libSDL2-2.0.so.0" 2>/dev/null | cut -d' ' -f1)
		[ "$g" = "$SHA_SDL_H700" ] && ok "lib/libSDL2-2.0.so.0 sha256 ${g:0:12}.. = pin" || bad "lib/libSDL2-2.0.so.0 sha256 ${g:-none} != pin $SHA_SDL_H700 (stale sysroot-h700?)"
	fi

	# ---- H700 / GKD: the tools image's libSDL2.so leads to the SDL in this payload ----------------------
	# An image built before the folder rename links into TortOS/lib: no libSDL2.so on a card without that
	# folder, so SoLoud starts no audio and Apotris crashes at its first sound (plorpos-7ny.44.10).
	case $PORT in h700|gkd350based|gkdb)
		case $PORT in h700) f=$P/h700/portmaster/pmtools.squashfs;; *) f=$P/gkdb/portmaster/pmtools.squashfs;; esac
		g=$(unsquashfs -ll "$f" 2>/dev/null | sed -n 's#.*lib/libSDL2\.so -> ##p')
		[ "$g" = /mnt/SDCARD/plorpOS/lib/libSDL2-2.0.so.0 ] && ok "pmtools.squashfs: libSDL2.so -> $g" || bad "pmtools.squashfs: libSDL2.so -> ${g:-missing}, want /mnt/SDCARD/plorpOS/lib/libSDL2-2.0.so.0 (a stale build/h700/pmtools.squashfs? run mk/build-pmtools-h700.sh)";;
	esac

	# ---- GKD: the logo BasedOS reads from the card's root, as it draws it ------------------------------
	case $PORT in gkd350based|gkdb)
		g=$(zcat "$CARD/boot-logo.bmp.gz" 2>/dev/null | od -An -tu4 -j18 -N8 | tr -s ' ')
		[ "$g" = " 1440 1600" ] && ok "boot-logo.bmp.gz at the card's root, 1440x1600" || bad "boot-logo.bmp.gz at the card's root:${g:- missing}, want 1440 1600";;
	esac

	# ---- Zero 40 / 28: the v2.0.1 PortMaster runtimes, not a late apt rebuild --------------------------
	if [ "$PORT" = zero40 ] || [ "$PORT" = zero28 ]; then
		for pair in "lib32:$SHA_ZERO_LIB32" "pmtools:$SHA_ZERO_PMTOOLS"; do
			f=$P/$PORT/portmaster/${pair%%:*}.squashfs; want=${pair#*:}
			g=$(sha256sum "$f" 2>/dev/null | cut -d' ' -f1)
			[ "$g" = "$want" ] && ok "$PORT/portmaster/${pair%%:*}.squashfs sha256 ${g:0:12}.. = v2.0.1 pin" || bad "$PORT/portmaster/${pair%%:*}.squashfs sha256 ${g:-missing} != v2.0.1 pin $want (a rebuild from live Debian apt? copy the 2.0.1 file into build/zero40/)"
		done
		# its kernel has no loop driver and no zlib squashfs: without these no port starts (plorpos-0spp.54)
		if [ "$PORT" = zero40 ]; then for f in loop.ko squashfs_zlib.ko; do
			cmp -s "$P/zero40/portmaster/$f" "$RC_DIR/sd/oakmoss/loop/$f" && ok "zero40/portmaster/$f = sd/oakmoss/loop" || bad "zero40/portmaster/$f missing or not sd/oakmoss/loop's: PortMaster ports cannot start"
		done; fi
	fi

	# ---- leftovers and junk -------------------------------------------------
	# The launcher is still named tortos.elf; GKD (ROCKNIX) deliberately keeps TortOS/launch.sh for pre-rename drop-ins.
	left=$(cd "$T" && find . -iname '*tortos*' | grep -v -E '(^|/)plorpOS/tortos\.elf$|^\./(copy_to_sd/)?TortOS(/launch\.sh)?$' | head -5)
	[ -z "$left" ] && ok "no 'tortos' leftovers" || bad "tortos leftovers: $(echo $left)"
	junk=$(cd "$T" && find . \( -name '.DS_Store' -o -name '._*' -o -name '*.orig' -o -name '*.rej' -o -name '*~' -o -name '*.swp' -o -name '*.pyc' -o -name '__pycache__' \
		-o -name '*.log' -o -name '*.bak' -o -name '*.new' -o -name '.git' -o -name '.beads' -o -name '.screenscraper.env' -o -name '*.tmp' -o -name '.claude' \) | head -5)
	[ -z "$junk" ] && ok "no untracked junk files" || bad "junk in payload: $(echo $junk)"
	# zero-byte files are almost always a failed copy (empty ROM folders have no files, so none are expected)
	zb=$(cd "$T" && find . -type f -size 0 | grep -v -E '/\.disable_splore$|\.gitkeep$|/\.nomedia$|/\.keep$' | head -5)
	[ -z "$zb" ] && ok "no zero-byte files" || warn "zero-byte files: $(echo $zb)"

	# ---- Rotate: mesa ------------------------------------------------------
	if [ "$PORT" = rotate-update ]; then
		nd=$(ls "$P"/rotate/mesa/*.deb 2>/dev/null | wc -l)
		[ "$nd" -eq 10 ] && ok "rotate/mesa: $nd debs + SHA256SUMS" || bad "rotate/mesa has $nd debs (want exactly 10: 26.1.6 arm64+armhf)"
		ls "$P"/rotate/mesa/*25.0.7* >/dev/null 2>&1 && bad "rotate/mesa still carries 25.0.7 debs" || ok "rotate/mesa has no 25.0.7 debs"
		ls "$P"/rotate/mesa/*.deb 2>/dev/null | grep -qv '_26\.1\.6-1~bpo13+1_' && bad "rotate/mesa has a deb that is not 26.1.6-1~bpo13+1" || ok "rotate/mesa debs are all 26.1.6-1~bpo13+1"
		grep -q 'mesa25-debs' "$P/rotate/session.sh" && bad "session.sh still references the old debs" || ok "session.sh has no old-deb rollback"
		[ -f "$P/rotate/mesa/SHA256SUMS" ] && (cd "$P/rotate/mesa" && sha256sum -c --quiet SHA256SUMS) && ok "rotate/mesa SHA256SUMS verify" || bad "rotate/mesa SHA256SUMS missing or wrong"
		if [ -f "$P/rotate/portsmesa.tar.xz" ]; then
			(cd "$P/rotate" && sha256sum -c --quiet portsmesa.tar.xz.sha256) && ok "portsmesa.tar.xz present, sha256 ok ($(stat -c %s "$P/rotate/portsmesa.tar.xz") bytes)" || bad "portsmesa.tar.xz sha256 mismatch"
			xz -t "$P/rotate/portsmesa.tar.xz" 2>/dev/null && ok "portsmesa.tar.xz is a valid xz" || bad "portsmesa.tar.xz corrupt"
		else bad "rotate/portsmesa.tar.xz missing"; fi
	fi

	[ -z "${KEEP:-}" ] && [ -f "$ART" ] && rm -rf "$T"
	if [ $FAIL -eq 0 ]; then echo "  RESULT PASS ($WARN warnings)"; SUMMARY+=("$PORT PASS"); else echo "  RESULT FAIL ($FAIL failures)"; SUMMARY+=("$PORT FAIL($FAIL)"); TOTAL_FAIL=$((TOTAL_FAIL+1)); fi
done
echo; echo "== summary"; printf '  %s\n' "${SUMMARY[@]}"
[ $TOTAL_FAIL -eq 0 ] && echo "ALL PASS" || echo "FAILED: $TOTAL_FAIL artifact(s)"
exit $([ $TOTAL_FAIL -eq 0 ] && echo 0 || echo 1)
