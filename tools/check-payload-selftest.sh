#!/bin/sh
# make check-payload-selftest: tools/check-payload.sh passes a tiny good payload,
# fails a corrupted one and a missing shelf, and can read every pin from mk/.
cd "$(dirname "$0")/.." || exit 1
ROOT=$(pwd)
CHK=$ROOT/tools/check-payload.sh
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
FAIL=0
expect() { # want-exit description command...
	w=$1; d=$2; shift 2
	"$@" >"$T/out" 2>&1; g=$?
	if [ "$g" = "$w" ]; then echo "  ok    $d"; else echo "  FAIL  $d (exit $g, want $w)"; sed 's/^/        /' "$T/out" | tail -8; FAIL=1; fi
}

# fixture: a card for the h700 port with the three shelves, DS cores and PSP assets
C=$T/card; P=$C/plorpOS; V=$T/rc/vendor
mkdir -p "$P/cores" "$V/cores-brick" "$V/ppsspp-assets/flash0" "$V/ppsspp-assets/lang" "$V/ppsspp-assets/shaders" "$T/mk"
for c in arq_n64 flycastrophe ppsspp dsperate pokedaisy_ds; do
	echo "core $c" >"$P/cores/${c}_libretro.so"; cp "$P/cores/${c}_libretro.so" "$V/cores-brick/"
done
printf 'sys|Nintendo 64|arq_n64\nsys|Dreamcast|flycastrophe\nsys|PSP|ppsspp\n' | awk -F'|' '{print $1"|"$2"|x|"$3}' >"$P/systems.cfg"
for f in tortos.elf diatom tailscaled syncthing; do echo "$f" >"$P/$f"; done
for f in compat.ini font_atlas.zim ppge_atlas.zim gamecontrollerdb.txt flash0/f lang/l shaders/s; do echo "$f" >"$V/ppsspp-assets/$f"; done
mkdir -p "$C/Bios"; cp -r "$V/ppsspp-assets" "$C/Bios/PPSSPP"
sha() { sha256sum "$P/cores/${1}_libretro.so" | cut -d' ' -f1; }
export RC_DIR=$T/rc MK_DIR=$T/mk WORK=$T/work DIATOM_ELF_h700=$P/diatom
export SHA_ARQN64=$(sha arq_n64) SHA_FLYCASTROPHE=$(sha flycastrophe) SHA_PPSSPP=$(sha ppsspp)
# two DSperate builds: non-PGO (the pin of most ports) and PGO (the four glibc >= 2.40 ports), different bytes
echo "core dsperate pgo" >"$T/dsperate-pgo.so"
export SHA_POKEDAISY_DS=$(sha pokedaisy_ds) SHA_DSPERATE_BRICK=$(sha dsperate) SHA_DSPERATE_PGO=$(sha256sum "$T/dsperate-pgo.so" | cut -d' ' -f1) SHA_FAKE08=$(sha dsperate)

echo "check-payload self-test"
expect 0 "good payload passes" "$CHK" h700="$C"
echo corrupt >>"$P/cores/dsperate_libretro.so"
expect 1 "corrupted core fails" "$CHK" h700="$C"
cp "$V/cores-brick/dsperate_libretro.so" "$P/cores/"
expect 0 "restored payload passes again" "$CHK" h700="$C"
sed -i '/Dreamcast/d' "$P/systems.cfg"
expect 1 "dropped shelf fails" "$CHK" h700="$C"
# DSperate by port class (plorpos-me11.6): only the dsperate line of the report is judged, since the fixture
# is an h700-style card. Each class passes its own build and fails the other.
dsline() { # port core-file -> the checker's dsperate line
	cp "$2" "$P/cores/dsperate_libretro.so"; "$CHK" "$1=$C" 2>&1 | grep -E '^  (ok|FAIL) +dsperate sha256'
}
for pt in gkd gkdb gkd350based rgds rotate rotate-update; do
	dsline $pt "$T/dsperate-pgo.so" | grep -q '^  ok' && echo "  ok    PGO dsperate passes on $pt" || { echo "  FAIL  PGO dsperate on $pt"; FAIL=1; }
	dsline $pt "$V/cores-brick/dsperate_libretro.so" | grep -q 'FAIL.*non-PGO on a PGO port' && echo "  ok    non-PGO dsperate fails on $pt" || { echo "  FAIL  non-PGO dsperate accepted on $pt"; FAIL=1; }
done
for pt in brick h700 zero40 zero28 miyoominiflip; do
	dsline $pt "$V/cores-brick/dsperate_libretro.so" | grep -q '^  ok' && echo "  ok    non-PGO dsperate passes on $pt" || { echo "  FAIL  non-PGO dsperate on $pt"; FAIL=1; }
	dsline $pt "$T/dsperate-pgo.so" | grep -q 'FAIL.*PGO on a non-PGO port' && echo "  ok    PGO dsperate fails on $pt" || { echo "  FAIL  PGO dsperate accepted on $pt"; FAIL=1; }
done
cp "$V/cores-brick/dsperate_libretro.so" "$P/cores/"
rm -rf "$T/rc/vendor"; unset SHA_ARQN64 SHA_FLYCASTROPHE SHA_PPSSPP SHA_POKEDAISY_DS SHA_DSPERATE_BRICK SHA_DSPERATE_PGO SHA_FAKE08
# every pin must parse from the real mk/: exit 1 (artifact missing), never 2 (no pin)
MK_DIR=$ROOT/mk expect 1 "all pins parse from mk/" "$CHK" h700="$T/none"
[ $FAIL = 0 ] && echo "ok: check-payload self-test passed" || { echo "check-payload self-test FAILED" >&2; exit 1; }
