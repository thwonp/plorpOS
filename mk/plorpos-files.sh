# The plorpOS folder's device-independent files, for every device's card:
# sourced by mk/payload.sh (Brick, GKD, H700) and mk/rotate-deploy.sh (the
# Rotate). One list, so a card can no longer miss what another one ships - the
# Rotate's own copy of it went without the arcade titles, the licences and two
# ROM folders (plorpos-3yv.89). Needs ROOT; the caller writes P/systems.cfg first.
#
# SPDX-License-Identifier: MIT

# plorpos_files P COREDIRS [EXTRA_CORES]
#   P            the plorpOS folder being built, its systems.cfg already in it
#   COREDIRS     folders to take cores from, the first that has one wins
#   EXTRA_CORES  cores no shelf names but the launcher can switch to (ALT_CORES)
# plorpos_tailscale P B - Tailscale (plorpos-8ns): the one start script every
# port shares and the tailscaled built for this one (mk/build-tailscale.sh),
# with its licences. Every card with Wi-Fi but the Flip's, for now.
plorpos_tailscale() {
	[ -f "$2/tailscaled" ] || { echo "no $2/tailscaled; run mk/build-tailscale.sh <port>" >&2; return 1; }
	cp "$ROOT/sd/tortos/tailscale.sh" "$2/tailscaled" "$2/LICENSE-tailscale.md" "$1/"
	chmod +x "$1/tailscale.sh" "$1/tailscaled"
}

# plorpos_syncthing P - Syncthing (plorpos-5jh): its start script and the one
# arm64 build every card with Wi-Fi but the Flip's runs (mk/build-syncthing.sh),
# with its licences.
plorpos_syncthing() {
	_st=$ROOT/build/syncthing-arm64
	[ -f "$_st/syncthing" ] || { echo "no $_st/syncthing; run mk/build-syncthing.sh" >&2; return 1; }
	cp "$ROOT/sd/tortos/syncthing.sh" "$_st/syncthing" "$_st/LICENSE-syncthing.md" "$1/"
	chmod +x "$1/syncthing.sh" "$1/syncthing"
}

# plorpos_pico8 P - native PICO-8 in Diatom (plorpos-prsg.3), on every aarch64 port: the core with its shim beside it,
# and the SDL2 PICO-8 runs on (P8N_LIBS in the launch scripts). PICO-8 itself is the owner's, in Bios/. A card without
# them runs PICO-8 the old way (main.c p8_diatom), so a missing one stops the build here.
plorpos_pico8() {
	for _f in cores-brick/pico8_native_libretro.so cores-brick/pico8_native_shim64.so pico8-sdl2/libSDL2-2.0.so.0; do
		[ -f "$ROOT/vendor/$_f" ] ||
			{ echo "no vendor/$_f; run mk/build-pico8-native-core.sh and mk/build-pico8-sdl2.sh" >&2; return 1; }
	done
	mkdir -p "$1/cores" "$1/pico8"
	cp "$ROOT/vendor/cores-brick/pico8_native_libretro.so" "$ROOT/vendor/cores-brick/pico8_native_shim64.so" "$1/cores/"
	cp "$ROOT/vendor/pico8-sdl2/"* "$1/pico8/"
}

# unzip, where the system has none (the Brick and Rotate; plorpos-koo): the
# update check unpacks the release zip with it. mk/build-unzip.sh.
plorpos_unzip() {
	_uz=$ROOT/build/unzip-aarch64
	[ -f "$_uz/unzip" ] || { echo "no $_uz/unzip; run mk/build-unzip.sh" >&2; return 1; }
	cp "$_uz/unzip" "$_uz/LICENSE-busybox.txt" "$1/"
	chmod +x "$1/unzip"
}

# plorpos_bezels P PORT - the Game Boy, Color and Advance bezels (plorpos-nxyf) for the panels this port runs on, with
# who made them: P/bezels/<tag>/<panel>-<picture>.bez. Panels a system's picture fills have none (RG SP and GBA).
# The Brick's card is the Brick Pro's too, and the H700's is every H700 device's.
plorpos_bezels() {
	case $2 in
	brick)     _panels="1024x768 1280x720" ;;
	h700)      _panels="640x480 720x480" ;;
	zero28|rgds) _panels=640x480 ;;
	zero40)    _panels=480x800 ;;
	rotate)    _panels=720x720 ;;
	gkd|gkdb)  _panels=1600x1440 ;;
	miyoo)     _panels=752x560 ;;
	*) echo "plorpos_bezels: no panel for '$2'" >&2; return 1 ;;
	esac
	mkdir -p "$1/bezels"
	cp "$ROOT/res/bezels/CREDITS.md" "$1/bezels/" || return 1
	for _s in $_panels; do
		for _f in "$ROOT"/res/bezels/gb*/"$_s"-*.bez; do
			[ -f "$_f" ] || { echo "no bezels for $_s in res/bezels; run tools/bezels.py" >&2; return 1; }
			_t=$(basename "$(dirname "$_f")")
			mkdir -p "$1/bezels/$_t"
			cp "$_f" "$1/bezels/$_t/" || return 1
		done
	done
}

# The video player from build folder $2 into plorpOS folder $1, with the licence
# texts of what is linked into it (THIRD-PARTY-LICENSES.md). Not on the Flip or
# the Nano.
plorpos_video() {
	[ -f "$2/plorpos-video" ] || { echo "no $2/plorpos-video; run mk/build-video-libs.sh, then make" >&2; exit 1; }
	cp "$2/plorpos-video" "$1/"
	chmod +x "$1/plorpos-video"
	mkdir -p "$1/LICENSES/video"
	cp "$ROOT/vendor/video/aarch64/licenses/"* "$1/LICENSES/video/"
}

plorpos_files() {
	_p=$1 _dirs=$2 _extra=${3:-}
	mkdir -p "$_p/cards" "$_p/cores" "$_p/res/web" "$_p/shaders"
	# diatom's GLSL passes and the in-game menu's list of them, one list on
	# every device (plorpos-gkd.72, plorpos-reo.4)
	cp "$ROOT/res/shaders/"* "$_p/shaders/"
	cp -R "$ROOT/res/cards/." "$_p/cards/"     # the classic/ and fancy/ sets, as adb-deploy.sh pushes them
	rm -rf "$_p/cards/src"                    # art sources for tools/genportscard.py, not the card's
	cp "$ROOT/res/fonts/head.ttf" "$_p/"       # the heading face (ui.c, plorpos-8m1.2)
	cp "$ROOT/res/fonts/josefin.ttf" "$ROOT/res/fonts/lato.ttf" "$_p/"   # UI Settings > Font (plorpos-8m1.3)
	cp "$ROOT/res/fonts/jp.ttf" "$_p/"         # the Japanese face, also in UI Settings (plorpos-g8i)
	cp "$ROOT/res/fonts/menu.ttf" "$_p/"       # the UI face, and the in-game menu's
	cp "$ROOT/res/RELEASE-NOTES.txt" "$_p/"   # shown once on the first boot of an update (plorpos-mjqs)
	cp "$ROOT/res/singles.png" "$_p/"          # Muse's cover for Singles, the loose songs
	mkdir -p "$_p/EQ"
	cp "$ROOT/res/eq/"*.txt "$_p/EQ/"          # Equalizer presets (plorpos-ne0j); AutoEq downloads go beside them
	# Over The Hare's page. The launcher serves these off the card at P_WEB, so a
	# payload without them is a card whose transfer screen starts a server and then
	# answers its own page with a 404. adb-deploy.sh has always pushed them and
	# this did not, which is a difference that only shows on a built card - the
	# reason to build one before calling it a release. The font goes in twice
	# rather than being kept in the repo twice: the launcher reads $P/menu.ttf and
	# a browser asks for /web/menu.ttf.
	cp "$ROOT/res/web/"* "$_p/res/web/"
	cp "$ROOT/res/fonts/menu.ttf" "$_p/res/web/menu.ttf"
	# The device has curl and OpenSSL but nothing to trust - see res/ssl/README.md.
	# Without this, every HTTPS request fails verification and achievements never
	# arrive, with an error that reads like the network being down.
	cp "$ROOT/res/ssl/cacert.pem" "$_p/"
	cp "$ROOT/sd/tortos/ota.sh" "$_p/"         # Check for update: unpack, swap, roll back (plorpos-koo)
	cp "$ROOT/LICENSE" "$ROOT/NOTICE" "$_p/"  # MIT, and which files are not (NOTICE)
	cp -r "$ROOT/LICENSES" "$_p/"            # PolyForm Noncommercial, for the NextUI-derived parts
	cp "$ROOT/THIRD-PARTY-LICENSES.md" "$_p/"  # notices for the redistributed software
	# What a core needs on the card besides itself, only when it ships.
	if grep -q '^sys|[^|]*|[^|]*|fbneo|' "$_p/systems.cfg"; then
		cp "$ROOT/res/fbneo-titles.tsv" "$_p/res/"   # Arcade and Neo Geo titles (src/titles.c)
		cp "$ROOT/LICENSE-FBNeo.txt" "$_p/"     # FBNeo requires its full text, verbatim
	fi
	if grep -q '^sys|[^|]*|[^|]*|yabanjin|' "$_p/systems.cfg"; then
		cp "$ROOT/LICENSE-yabanjin.txt" "$_p/"  # Yabanjin's GPL-2.0 text, its yabause/COPYING (plorpos-0spp.16)
	fi
	if grep -q '^sys|[^|]*|[^|]*|arq_atr|' "$_p/systems.cfg"; then
		cp "$ROOT/LICENSE-arqatr.txt" "$_p/"    # arqATR's GPL-2.0 text, its LICENSE (plorpos-lxzb.3.2)
	fi
	if grep -q '^sys|[^|]*|[^|]*|arq_n64|' "$_p/systems.cfg"; then
		cp "$ROOT/LICENSE-arqn64.txt" "$_p/"    # arqN64's GPL-2.0 text, its LICENSE (plorpos-0spp.12.1.3.1)
	fi
	if grep -q '^sys|[^|]*|[^|]*|flycastrophe|' "$_p/systems.cfg"; then
		cp "$ROOT/LICENSE-flycastrophe.txt" "$_p/"  # Flycastrophe's GPL-2.0 text, its LICENSE (plorpos-0spp.11)
	fi
	if grep -q '^sys|[^|]*|[^|]*|ppsspp|' "$_p/systems.cfg"; then
		cp "$ROOT/LICENSE-ppsspp.txt" "$_p/"    # PPSSPP's LICENSE.TXT, the GPL-2.0 text (plorpos-0spp.20)
	fi
	if grep -q '^sys|[^|]*|[^|]*|fake08|' "$_p/systems.cfg"; then
		cp "$ROOT/LICENSE-fake08.md" "$_p/"     # fake08's MIT notice and its components' terms
	fi

	# The cores are the ones the card's systems.cfg names - no more, no fewer.
	#
	# This used to be a glob over vendor/cores, which ships whatever that folder
	# happens to hold and says nothing about what is missing. That is how a card was
	# nearly built with four of nine systems dead - systems.cfg gained SNES and the
	# Sega machines, vendor/ still held the original three, and nothing failed. A
	# shelf whose cards open onto nothing is a worse failure than a build that
	# refuses. "portmaster" is no core: the Ports shelf runs scripts (main.c is_ports).
	_missing=
	for _core in $(awk -F'|' '$1=="sys"{gsub(/^[ \t]+|[ \t]+$/,"",$4); print $4}' \
	               "$_p/systems.cfg" | sort -u) $_extra; do
		[ "$_core" = portmaster ] && continue
		_found=
		for _d in $_dirs; do
			[ -f "$_d/${_core}_libretro.so" ] || continue
			# One DSperate on every port (v4.6.0-lr.1, mk/build-dsperate-brick.sh): never a stale
			# vendor/cores-gkd or cores-rotate copy (plorpos-me11.6).
			[ "$_core" != dsperate ] || case $_d in */cores-brick) ;; *) continue ;; esac
			cp "$_d/${_core}_libretro.so" "$_p/cores/"
			_found=1
			break
		done
		[ -n "$_found" ] || _missing="$_missing $_core"
	done
	if [ -n "$_missing" ]; then
		echo "payload: systems.cfg needs cores that vendor/ does not have:$_missing" >&2
		echo "payload: run mk/fetch-vendor.sh (dsperate: mk/build-dsperate-brick.sh, pokedaisy_gba: mk/build-pokedaisy-gba-core.sh, pokedaisy_gbc: mk/build-pokedaisy-gbc-core.sh, pokedaisy_ds: mk/build-pokedaisy-ds-core.sh, arq_snes: mk/fetch-arqsnes-core.sh, yabanjin: mk/build-yabanjin-core.sh, arq_n64: mk/build-arqn64-core.sh, arq_atr: mk/build-arqatr-core.sh, flycastrophe: mk/build-flycastrophe-core.sh, ppsspp: mk/build-ppsspp-core.sh)" >&2
		exit 1
	fi
}

# plorpos_bios P CARD - what a core reads from the card's Bios/ that we ship
# rather than the player: PPSSPP's assets folder, Bios/PPSSPP (fonts, flash0,
# compat.ini; mk/build-ppsspp-core.sh), when P/systems.cfg has the PSP.
plorpos_bios() {
	grep -q '^sys|[^|]*|[^|]*|ppsspp|' "$1/systems.cfg" || return 0
	[ -f "$ROOT/vendor/ppsspp-assets/compat.ini" ] ||
		{ echo "no vendor/ppsspp-assets; run mk/build-ppsspp-core.sh" >&2; return 1; }
	mkdir -p "$2/Bios"
	rm -rf "$2/Bios/PPSSPP"
	cp -R "$ROOT/vendor/ppsspp-assets" "$2/Bios/PPSSPP"
}

# plorpos_rom_folders P: the ROM folder of every system in P/systems.cfg, one a
# line, each to be made with the .media folder box art goes in. awk, not sed:
# folder names contain spaces.
plorpos_rom_folders() {
	awk -F'|' '$1=="sys"{gsub(/^[ \t]+|[ \t]+$/,"",$3); print $3}' "$1/systems.cfg"
}
# plorpos_save_folders P: the Saves folder of every system that keeps its saves
# there - named as its ROM folder (main.c), Ports not (a port keeps its own).
# Made up front so saves brought from another device have somewhere to go
# (plorpos-3yv.96). PSP saves go in its SAVEDATA (plorpos-me34; main.c
# card_dirs_ensure makes the same on a card that was updated).
plorpos_save_folders() {
	awk -F'|' '$1=="sys"{gsub(/^[ \t]+|[ \t]+$/,"",$3); gsub(/^[ \t]+|[ \t]+$/,"",$4)
		if ($4 != "portmaster") print $3 ($3 == "PSP" ? "/SAVEDATA" : "")}' "$1/systems.cfg"
}
