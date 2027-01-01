#!/bin/sh
# make check-bezel: each device's card, as plorpos_bezels fills it, has a Bezel row for the right systems on its panel.
# SPDX-License-Identifier: MIT
ROOT=$(cd "$(dirname "$0")/.." && pwd)
. "$ROOT/mk/plorpos-files.sh"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
FAIL=0
row() { # device port width height systems
	mkdir -p "$T/$2"; plorpos_bezels "$T/$2" "$2" || FAIL=1
	got=$("$CHK" "$T/$2" "$3" "$4") || FAIL=1
	got=$(echo $got)
	if [ "$got" = "$5" ] && [ -f "$T/$2/bezels/CREDITS.md" ] && [ ! -e "$T/$2/bezels/src" ]; then echo "  ok    $1, $3x$4: ${got:-none}"
	else echo "  FAIL  $1, $3x$4: '$got', want '$5'"; FAIL=1; fi
}
CHK=$1
echo "Bezel rows by device"
row "Brick"           brick  1024 768  "GB GBC GBA"
row "Brick Pro"       brick  1280 720  "GB GBC GBA"
row "RG35XX, RG28XX"  h700   640  480  "GB GBC GBA"
row "RG SP, RG34XXSP" h700   720  480  "GB GBC"
row "Zero 28"         zero28 640  480  "GB GBC GBA"
row "Zero 40"         zero40 480  800  "GB GBC GBA"
row "RG Rotate"       rotate 720  720  "GB GBC GBA"
row "RG DS"           rgds   640  480  "GB GBC GBA"
row "GKD, ROCKNIX"    gkd    1600 1440 "GBA"
row "GKD, BasedOS"    gkdb   1600 1440 "GBA"
row "Mini Flip"       miyoo  752  560  "GB GBC GBA"
row "a card for another panel" zero40 640 480 ""
[ $FAIL = 0 ] || { echo "bezel check FAILED" >&2; exit 1; }
