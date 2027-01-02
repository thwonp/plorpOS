# plorpOS's own toolchain: a stock Debian cross-compiler pinned by digest, with
# the device's SDL2 in sysroot/. Build it once with `make toolchain`, and the
# Brick sysroot once with `mk/fetch-sysroot.sh` (needs the device on adb).
# docs/building.md covers every port.
IMAGE := tortos-toolchain
# Which device: brick (the Brick and Brick Pro, the default), gkd, h700, rotate,
# miyoo (the Mini Flip), rgds (the RG DS), zero40 (the MagicX Zero 40), zero28 (the MagicX Zero 28),
# gkdb (the GKD on the BasedOS fork) or nano. The Brick builds into build/
# against sysroot/, the others into build/<platform>/ against sysroot-<platform>/
# (the Nano: sdk-nano/, mk/nano.mk). All but the Nano compile one device file,
# src/platform_$(PLATFORM).c.
PLATFORM ?= brick
# The GKD, over ssh with its key. ROCKNIX, so no password to leak.
GKD ?= root@192.168.0.55
# The Brick is .100. The .101 this used to say is the address in the global
# notes, and it is wrong - every SSH target needed BRICK= on the command line
# to work at all.
BRICK ?= 192.168.1.100
# UserKnownHostsFile=/dev/null is not laziness: when the recorded host key does
# not match, ssh DISABLES password authentication to protect the password, and
# every SSH target here fails with "Permission denied (publickey,password)"
# while the credential is perfectly correct. The device is on the LAN and gets
# reflashed, so its key changes; there is nothing here worth pinning it for.
SSH := sshpass -p 'tina' ssh -o StrictHostKeyChecking=no \
       -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR root@$(BRICK)

.PHONY: check-paused all clean native toolchain vendor boot payload release install-card \
        adb adb-elf adb-res adb-vendor adb-restart adb-run adb-log \
        check check-all check-cheevos check-hare check-httpd check-idle check-rahash \
        check-cheats check-raset check-rasignin check-xfer check-menus check-artscrape check-artrun check-audioout check-childvol \
        check-db check-stats check-sort check-bt check-backlog check-ss check-shortcut check-hkbind check-btnmap check-shaderlist check-battery \
        check-gbpal check-titles check-clock check-gpufloor check-sysorder check-ota-names check-otawarn check-ota-android check-relnotes check-coreopt check-h700seed check-payload-selftest check-replace check-samefile check-notsaved check-p8stage check-statemig check-movefiles check-chdread check-coredl check-vscroll hooks storeprobe deploy restart logs

ifeq ($(PLATFORM),gkd)
all: build/gkd/tortos.elf build/gkd/muse build/gkd/musectl build/gkd/portfullscreen.so
else ifeq ($(PLATFORM),rgds)
all: build/rgds/tortos.elf build/rgds/muse build/rgds/musectl build/rgds/portfullscreen.so build/rgds/adbroot.so
else ifeq ($(PLATFORM),gkdb)
all: build/gkdb/tortos.elf build/gkdb/muse build/gkdb/musectl build/gkdb/portscale.so
else ifeq ($(PLATFORM),zero40)
all: build/zero40/tortos.elf build/zero40/muse build/zero40/musectl build/zero40/btplayer build/zero40/pico8sdl.so build/zero40/portsdl/libSDL2-2.0.so.0
else ifeq ($(PLATFORM),zero28)
all: build/zero28/tortos.elf build/zero28/muse build/zero28/musectl build/zero28/btplayer build/zero28/pico8sdl.so build/zero40/portsdl/libSDL2-2.0.so.0
else ifeq ($(PLATFORM),nano)
all: nano
else ifeq ($(PLATFORM),h700)
all: build/h700/tortos.elf build/h700/muse build/h700/musectl build/h700/btplayer build/h700/pico8sdl.so build/h700/portcompat.so build/h700/glrot.so
else ifeq ($(PLATFORM),miyoo)
all: build/miyoo/tortos.elf build/miyoo/muse build/miyoo/musectl build/miyoo/flip-pico8.so
else ifeq ($(PLATFORM),rotate)
all: build/rotate/tortos.elf build/rotate/muse build/rotate/musectl build/rotate/btplayer build/rotate/pico8sdl.so
else
all: build/tortos.elf
endif

# The video player beside them (plorpos-b94k.2), on all but the Flip and the
# Nano: too little machine for it.
ifeq ($(filter miyoo nano,$(PLATFORM)),)
VIDEO_OUT := $(if $(filter brick,$(PLATFORM)),build,build/$(PLATFORM))
VIDEO_SYSROOT := sysroot$(if $(filter brick zero40 zero28,$(PLATFORM)),,-$(PLATFORM))
all: $(VIDEO_OUT)/plorpos-video
endif

# Everything offline, in one command. There was no umbrella target: every check
# had to be remembered by name, which is a suite in the same sense that a list
# of good intentions is a plan. A check nobody runs is a check that does not
# exist, and check-menus was about to join eight others in that state.
CHECKS = check-jellyfin check-plex check-vid check-cheevos check-hare check-httpd check-idle check-rahash \
         check-raset check-rasignin check-xfer check-menus check-artscrape check-artrun check-audioout check-childvol \
         check-db check-stats check-sort check-bt check-backlog check-ss \
         check-muselib check-musequeue check-museart check-controls check-shortcut check-hkbind check-btnmap check-shaderlist check-battery check-gbpal \
         check-gamelist check-logpack check-titles check-clock check-gpufloor check-sysorder check-paused \
         check-playlist check-podfeed check-ota check-ota-names check-otawarn check-ota-android check-emptywrap check-rg check-eq \
         check-libscan check-abswap check-autoeq check-lyrics check-procwait check-chldwait check-relnotes check-coreopt check-h700seed check-payload-selftest check-replace check-samefile check-notsaved check-p8stage check-statemig check-movefiles check-cardslice check-chdread \
         check-video check-coredl check-vscroll check-musemove check-cheats check-bezel

# src/bezel.c: a player's PNG into what Diatom reads, the list of them, and the
# files that ship, each in a folder some system reads (plorpos-nxyf).
.PHONY: check-bezel
check-bezel: build-native/bezel-check
	build-native/bezel-check res/bezels
	@for d in res/bezels/*/; do t=$$(basename $$d); [ $$t = src ] || \
		awk -F'|' -v t=$$t '$$1 == "sys" && tolower($$5) == t { f = 1 } END { exit !f }' config/systems*.cfg || \
		{ echo "  FAIL $$d is no system's tag"; exit 1; }; done

build-native/bezel-check: tools/bezel-check.c src/bezel.c src/bezel.h src/atomic.c
	@mkdir -p build-native
	$(CC) -std=gnu11 -D_GNU_SOURCE -Wall -Wextra -O1 -g -Isrc $$(pkg-config --cflags sdl2 SDL2_image) \
		-Wl,--wrap=IMG_Load -o $@ tools/bezel-check.c src/bezel.c src/atomic.c \
		$$(pkg-config --libs sdl2 SDL2_image) -lpthread

# In a /tmp of their own, per worktree (tools/private-tmp.sh).
check:
	@sh tools/private-tmp.sh $(MAKE) --no-print-directory check-all

check-all:
	@fail=0; for c in $(CHECKS); do \
		printf '\n=== %s ===\n' "$$c"; \
		$(MAKE) --no-print-directory "$$c" || fail=1; \
	done; \
	if [ $$fail -ne 0 ]; then printf '\nsome checks FAILED\n' >&2; exit 1; fi; \
	printf '\nok: every check passed\n'

# One version number for every port (the Miyoo Mini Flip too, since 1.9):
# the zip name and the About page both read it from here.
VERSION ?= 2.1.3

# It reaches the code on the compile line, where make cannot see it change, so
# v1.0.1 first built as a 1.0 elf. A different VERSION from the last build's
# deletes the elf here, while the makefile is read and before any target is
# looked at, and has the container rebuild with -B. Both halves were measured:
# a stamp file the elf depends on is not enough, because make compares whole
# seconds and one written in the second the last build finished is not newer;
# and the deletion alone is not enough, because the container can still see
# the deleted elf (the same stale view described under build/tortos.elf).
#
# One stamp per build directory (plorpos-gkd.85.4): with one shared stamp, a
# Brick build at the new VERSION left the GKD's elf at the old one, and the
# GKD build never passed -B at all - a 1.01 GKD zip would have said 1.0.
VBUILD := $(if $(filter gkd rgds gkdb h700 rotate miyoo zero40 zero28,$(PLATFORM)),build/$(PLATFORM),build)
ifneq ($(VERSION),$(shell cat $(VBUILD)/version 2>/dev/null))
$(shell mkdir -p $(VBUILD) && rm -f $(VBUILD)/tortos.elf && echo '$(VERSION)' > $(VBUILD)/version)
VERSION_CHANGED := -B
endif

# The ScreenScraper developer pair, from .screenscraper.env in this directory
# (gitignored, never committed). A value already in the environment wins, and
# no file is still a supported build: the defines come out empty and art falls
# back to libretro. payload.sh is what refuses to ship a build like that.
SS_ENV := .screenscraper.env
ss_value = $(shell [ -f $(SS_ENV) ] && sed -n 's/^$(1)=//p' $(SS_ENV) | head -1)
SS_DEVID ?= $(call ss_value,SS_DEVID)
SS_DEVPASS ?= $(call ss_value,SS_DEVPASS)
export SS_DEVID SS_DEVPASS

# The header the pair is compiled from, regenerated on the host every run.
# mk/cross.mk's creds target only replaces it when the contents change, so the
# elf relinks exactly when the pair does - not when the file's date says so.
build/ss_creds.h: FORCE
	@$(MAKE) --no-print-directory -f mk/cross.mk creds

# Each device's sources: everything but the other device's file, so that editing
# platform_gkd.c does not make the Brick build look stale (and the reverse).
SRC_BRICK  := $(filter-out src/platform_gkd.c src/platform_h700.c src/platform_rotate.c src/platform_miyoo.c,$(wildcard src/*.c))
SRC_GKD    := $(filter-out src/platform_brick.c src/platform_h700.c src/platform_rotate.c src/platform_miyoo.c,$(wildcard src/*.c))
SRC_H700   := $(filter-out src/platform_brick.c src/platform_gkd.c src/platform_rotate.c src/platform_miyoo.c,$(wildcard src/*.c))
SRC_ROTATE := $(filter-out src/platform_brick.c src/platform_gkd.c src/platform_h700.c src/platform_miyoo.c,$(wildcard src/*.c))
SRC_MIYOO  := $(filter-out src/platform_brick.c src/platform_gkd.c src/platform_h700.c src/platform_rotate.c,$(wildcard src/*.c))
# And the vendored code both link (mk/third_party.mk), so a change there rebuilds.
THIRD_PARTY := mk/third_party.mk $(shell find third_party -name '*.[ch]')

build/tortos.elf: $(SRC_BRICK) $(wildcard src/*.h) tools/setbright.c mk/cross.mk $(THIRD_PARTY) \
                  $(wildcard src/muse/*.c) $(wildcard src/muse/*.h) tools/musectl.c \
                  tools/btplayer.c tools/pico8sdl.c \
                  build/ss_creds.h
	@docker image inspect $(IMAGE) > /dev/null 2>&1 || { \
		echo "toolchain image missing; run: make toolchain" >&2; exit 1; }
	@[ -d sysroot/usr/include/SDL2 ] || { \
		echo "no sysroot; run: mk/fetch-sysroot.sh (needs the device)" >&2; exit 1; }
	@# -e VAR with no value passes the HOST's value through, so the pair
	@# reaches the container without appearing in this command line.
	docker run --rm -e SS_DEVID -e SS_DEVPASS -v $(CURDIR):/work -w /work $(IMAGE) \
		make $(VERSION_CHANGED) -f mk/cross.mk SYSROOT=/work/sysroot VERSION=$(VERSION) creds build/tortos.elf build/setbright build/muse build/musectl build/btplayer build/pico8sdl.so
	@# Refuse to be quiet about an output older than its own source.
	@#
	@# Docker on macOS can show the container a stale mtime for a file the host
	@# just wrote, so make inside the container decides a target is current when
	@# it is not. Nothing fails: the build reports success, the push reports
	@# success, and the device runs the PREVIOUS binary. It happened on
	@# 2026-09-04 - a string change to src/main.c produced a byte-identical elf
	@# and was deployed and "verified" before anyone noticed the elf was older
	@# than the file it was built from.
	@#
	@# Diatom's tools/brick-make.sh has carried this check since 2026-08-25,
	@# where the same thing cost an hour twice. A comment here used to claim
	@# mk/cross.mk carried one too. It did not.
	@for src in $(SRC_BRICK) $(wildcard src/*.h) mk/cross.mk build/ss_creds.h; do \
		if [ "$$src" -nt build/tortos.elf ]; then \
			echo "STALE: build/tortos.elf is older than $$src" >&2; \
			echo "  the container did not rebuild. rm build/tortos.elf and try again." >&2; \
			exit 1; \
		fi; \
	done
	@[ tools/setbright.c -nt build/setbright ] && { \
		echo "STALE: build/setbright is older than tools/setbright.c" >&2; exit 1; } || true
	@# And the other binaries this builds, which went unchecked until
	@# 2026-09-26: build/btplayer came out 26 minutes older than its source,
	@# silently, and a deploy's hash check could not see it - it compares the
	@# stale build with the copy made from it. Caught only by grepping the
	@# binary for a string from the change.
	@for src in $(wildcard src/muse/*.c) $(wildcard src/muse/*.h); do \
		if [ "$$src" -nt build/muse ]; then \
			echo "STALE: build/muse is older than $$src" >&2; \
			echo "  the container did not rebuild. rm build/muse and try again." >&2; \
			exit 1; \
		fi; \
	done
	@for pair in musectl:tools/musectl.c btplayer:tools/btplayer.c pico8sdl.so:tools/pico8sdl.c; do \
		bin=build/$${pair%%:*}; src=$${pair#*:}; \
		if [ "$$src" -nt "$$bin" ]; then \
			echo "STALE: $$bin is older than $$src" >&2; \
			echo "  the container did not rebuild. rm $$bin and try again." >&2; \
			exit 1; \
		fi; \
	done

# The GKD: the launcher and Muse. No setbright (it serves the Brick's boot
# animation), no btplayer (gkd.9). Same toolchain: its glibc is older than the
# device's 2.40, which is the direction that works. Muse links against the
# GKD's own FFmpeg 6.0.1 and reaches PipeWire through ALSA's "default", which
# ROCKNIX's pipewire-alsa plugin provides - no source change from the Brick.
build/gkd/ss_creds.h: FORCE
	@$(MAKE) --no-print-directory -f mk/cross.mk BUILD=build/gkd creds

# PortMaster's scaling shim on the GKD under BasedOS (tools/portscale.c).
build/gkdb/portscale.so: tools/portscale.c
	@mkdir -p $(@D)
	docker run --rm -v $(CURDIR):/work -w /work $(IMAGE) \
		aarch64-linux-gnu-gcc -shared -fPIC -O2 -Wall -Wextra \
		-I/work/sysroot-gkdb/usr/include/SDL2 -o $@ $< -ldl

# The MagicX boards' SDL for PortMaster ports, by name ahead of the firmware's
# (tools/portsdl.c): one build for both, beside their other oakMOSS tools. It
# needs the firmware's SDL by absolute path, so it links a stub of that name.
build/zero40/portsdl/libSDL2-2.0.so.0: tools/portsdl.c
	@mkdir -p $(@D)
	docker run --rm -v $(CURDIR):/work -w /work $(IMAGE) sh -c '\
		aarch64-linux-gnu-gcc -shared -o /tmp/stub.so -Wl,-soname,/usr/magicx/lib/libSDL2-2.0.so.0 -x c /dev/null && \
		aarch64-linux-gnu-gcc -shared -fPIC -O2 -Wall -Wextra -I/work/sysroot/usr/include/SDL2 \
			-Wl,-soname,libSDL2-2.0.so.0 -o $@ $< -Wl,--no-as-needed /tmp/stub.so -ldl'

build/gkd/portfullscreen.so: tools/portfullscreen.c
	@mkdir -p $(@D)
	docker run --rm -v $(CURDIR):/work -w /work $(IMAGE) \
		aarch64-linux-gnu-gcc -shared -fPIC -O2 -Wall -Wextra \
		-I/work/sysroot-gkd/usr/include/SDL2 -o $@ $< -ldl

# Grouped (&:), so that any one of the three missing runs the build.
build/gkd/tortos.elf build/gkd/muse build/gkd/musectl &: \
                      $(SRC_GKD) $(wildcard src/*.h) mk/cross.mk $(THIRD_PARTY) build/gkd/ss_creds.h \
                      $(wildcard src/muse/*.c) $(wildcard src/muse/*.h) tools/musectl.c
	@docker image inspect $(IMAGE) > /dev/null 2>&1 || { \
		echo "toolchain image missing; run: make toolchain" >&2; exit 1; }
	@[ -d sysroot-gkd/usr/include/SDL2 ] || { \
		echo "no GKD sysroot; run: mk/fetch-gkd-sysroot.sh (needs the GKD over ssh)" >&2; exit 1; }
	docker run --rm -e SS_DEVID -e SS_DEVPASS -v $(CURDIR):/work -w /work $(IMAGE) \
		make $(VERSION_CHANGED) -f mk/cross.mk PLATFORM=gkd BUILD=build/gkd SYSROOT=/work/sysroot-gkd \
		VERSION=$(VERSION) creds build/gkd/tortos.elf build/gkd/muse build/gkd/musectl
	@# The same staleness checks as the Brick's, for the same reason.
	@for src in $(SRC_GKD) $(wildcard src/*.h) mk/cross.mk build/gkd/ss_creds.h; do \
		if [ "$$src" -nt build/gkd/tortos.elf ]; then \
			echo "STALE: build/gkd/tortos.elf is older than $$src" >&2; \
			echo "  the container did not rebuild. rm build/gkd/tortos.elf and try again." >&2; \
			exit 1; \
		fi; \
	done
	@for src in $(wildcard src/muse/*.c) $(wildcard src/muse/*.h); do \
		if [ "$$src" -nt build/gkd/muse ]; then \
			echo "STALE: build/gkd/muse is older than $$src" >&2; \
			echo "  the container did not rebuild. rm build/gkd/muse and try again." >&2; \
			exit 1; \
		fi; \
	done
	@[ tools/musectl.c -nt build/gkd/musectl ] && { \
		echo "STALE: build/gkd/musectl is older than tools/musectl.c" >&2; exit 1; } || true

# The GKD on the BasedOS fork (plorpos-gkd.94): the GKD's sources again, with
# -DPLATFORM_BASEDOS from mk/cross.mk, against a sysroot that needs no device
# (mk/fetch-gkdb-sysroot.sh: SDL from the fork's Buildroot output, the H700's
# FFmpeg for Muse).
build/gkdb/ss_creds.h: FORCE
	@$(MAKE) --no-print-directory -f mk/cross.mk BUILD=build/gkdb creds

build/gkdb/tortos.elf build/gkdb/muse build/gkdb/musectl &: \
                      $(SRC_GKD) $(wildcard src/*.h) mk/cross.mk $(THIRD_PARTY) build/gkdb/ss_creds.h \
                      $(wildcard src/muse/*.c) $(wildcard src/muse/*.h) tools/musectl.c
	@docker image inspect $(IMAGE) > /dev/null 2>&1 || { \
		echo "toolchain image missing; run: make toolchain" >&2; exit 1; }
	@[ -d sysroot-gkdb/usr/include/SDL2 ] || { \
		echo "no gkdb sysroot; run: mk/fetch-gkdb-sysroot.sh" >&2; exit 1; }
	docker run --rm -e SS_DEVID -e SS_DEVPASS -v $(CURDIR):/work -w /work $(IMAGE) \
		make $(VERSION_CHANGED) -f mk/cross.mk PLATFORM=gkdb BUILD=build/gkdb SYSROOT=/work/sysroot-gkdb \
		VERSION=$(VERSION) creds build/gkdb/tortos.elf build/gkdb/muse build/gkdb/musectl
	@for src in $(SRC_GKD) $(wildcard src/*.h) mk/cross.mk build/gkdb/ss_creds.h; do \
		if [ "$$src" -nt build/gkdb/tortos.elf ]; then \
			echo "STALE: build/gkdb/tortos.elf is older than $$src" >&2; \
			echo "  the container did not rebuild. rm build/gkdb/tortos.elf and try again." >&2; \
			exit 1; \
		fi; \
	done

# The RG DS (plorpos-rgds): the GKD's sources (SRC_GKD - it shares
# platform_gkd.c, with -DPLATFORM_RGDS from mk/cross.mk) against the RG DS's own
# sysroot, whose ROCKNIX is newer (FFmpeg 9.0).
build/rgds/ss_creds.h: FORCE
	@$(MAKE) --no-print-directory -f mk/cross.mk BUILD=build/rgds creds

# PortMaster's fullscreen shim, as the GKD's (tools/portfullscreen.c).
build/rgds/portfullscreen.so: tools/portfullscreen.c
	@mkdir -p $(@D)
	docker run --rm -v $(CURDIR):/work -w /work $(IMAGE) \
		aarch64-linux-gnu-gcc -shared -fPIC -O2 -Wall -Wextra \
		-I/work/sysroot-rgds/usr/include/SDL2 -o $@ $< -ldl

# Keeps adbd root (tools/adbroot.c, plorpos-rgds.11).
build/rgds/adbroot.so: tools/adbroot.c
	@mkdir -p $(@D)
	docker run --rm -v $(CURDIR):/work -w /work $(IMAGE) \
		aarch64-linux-gnu-gcc -shared -fPIC -O2 -Wall -Wextra -o $@ $<

build/rgds/tortos.elf build/rgds/muse build/rgds/musectl &: \
                      $(SRC_GKD) $(wildcard src/*.h) mk/cross.mk $(THIRD_PARTY) build/rgds/ss_creds.h \
                      $(wildcard src/muse/*.c) $(wildcard src/muse/*.h) tools/musectl.c
	@docker image inspect $(IMAGE) > /dev/null 2>&1 || { \
		echo "toolchain image missing; run: make toolchain" >&2; exit 1; }
	@[ -d sysroot-rgds/usr/include/SDL2 ] || { \
		echo "no RG DS sysroot; run: mk/fetch-rgds-sysroot.sh (needs the RG DS over ssh)" >&2; exit 1; }
	docker run --rm -e SS_DEVID -e SS_DEVPASS -v $(CURDIR):/work -w /work $(IMAGE) \
		make $(VERSION_CHANGED) -f mk/cross.mk PLATFORM=rgds BUILD=build/rgds SYSROOT=/work/sysroot-rgds \
		VERSION=$(VERSION) creds build/rgds/tortos.elf build/rgds/muse build/rgds/musectl
	@for src in $(SRC_GKD) $(wildcard src/*.h) mk/cross.mk build/rgds/ss_creds.h; do \
		if [ "$$src" -nt build/rgds/tortos.elf ]; then \
			echo "STALE: build/rgds/tortos.elf is older than $$src" >&2; \
			echo "  the container did not rebuild. rm build/rgds/tortos.elf and try again." >&2; \
			exit 1; \
		fi; \
	done

# The MagicX Zero 40 on oakMOSS (plorpos-auv): the Brick's sources (SRC_BRICK -
# it shares platform_brick.c, with -DPLATFORM_ZERO40 from mk/cross.mk) against the
# Brick's sysroot. Same A133P, PowerVR GE8300 and TrimUI SDL2 2.26 family; oakMOSS's
# glibc 2.38 is newer than the sysroot's.
build/zero40/ss_creds.h: FORCE
	@$(MAKE) --no-print-directory -f mk/cross.mk BUILD=build/zero40 creds

build/zero40/tortos.elf build/zero40/muse build/zero40/musectl build/zero40/btplayer build/zero40/pico8sdl.so &: \
                      $(SRC_BRICK) $(wildcard src/*.h) mk/cross.mk $(THIRD_PARTY) build/zero40/ss_creds.h \
                      $(wildcard src/muse/*.c) $(wildcard src/muse/*.h) tools/musectl.c tools/btplayer.c tools/pico8sdl.c
	@docker image inspect $(IMAGE) > /dev/null 2>&1 || { \
		echo "toolchain image missing; run: make toolchain" >&2; exit 1; }
	@[ -d sysroot/usr/include/SDL2 ] || { \
		echo "no sysroot; run: mk/fetch-sysroot.sh (needs the Brick)" >&2; exit 1; }
	docker run --rm -e SS_DEVID -e SS_DEVPASS -v $(CURDIR):/work -w /work $(IMAGE) \
		make $(VERSION_CHANGED) -f mk/cross.mk PLATFORM=zero40 BUILD=build/zero40 SYSROOT=/work/sysroot \
		VERSION=$(VERSION) creds build/zero40/tortos.elf build/zero40/muse build/zero40/musectl build/zero40/btplayer build/zero40/pico8sdl.so
	@for src in $(SRC_BRICK) $(wildcard src/*.h) mk/cross.mk build/zero40/ss_creds.h; do \
		if [ "$$src" -nt build/zero40/tortos.elf ]; then \
			echo "STALE: build/zero40/tortos.elf is older than $$src" >&2; \
			echo "  the container did not rebuild. rm build/zero40/tortos.elf and try again." >&2; \
			exit 1; \
		fi; \
	done


# The MagicX Zero 28 on oakMOSS (plorpos-08c): as the Zero 40, PLATFORM=zero28.
build/zero28/ss_creds.h: FORCE
	@$(MAKE) --no-print-directory -f mk/cross.mk BUILD=build/zero28 creds

build/zero28/tortos.elf build/zero28/muse build/zero28/musectl build/zero28/btplayer build/zero28/pico8sdl.so &: \
                      $(SRC_BRICK) $(wildcard src/*.h) mk/cross.mk $(THIRD_PARTY) build/zero28/ss_creds.h \
                      $(wildcard src/muse/*.c) $(wildcard src/muse/*.h) tools/musectl.c tools/btplayer.c tools/pico8sdl.c
	@docker image inspect $(IMAGE) > /dev/null 2>&1 || { \
		echo "toolchain image missing; run: make toolchain" >&2; exit 1; }
	@[ -d sysroot/usr/include/SDL2 ] || { \
		echo "no sysroot; run: mk/fetch-sysroot.sh (needs the Brick)" >&2; exit 1; }
	docker run --rm -e SS_DEVID -e SS_DEVPASS -v $(CURDIR):/work -w /work $(IMAGE) \
		make $(VERSION_CHANGED) -f mk/cross.mk PLATFORM=zero28 BUILD=build/zero28 SYSROOT=/work/sysroot \
		VERSION=$(VERSION) creds build/zero28/tortos.elf build/zero28/muse build/zero28/musectl build/zero28/btplayer build/zero28/pico8sdl.so
	@for src in $(SRC_BRICK) $(wildcard src/*.h) mk/cross.mk build/zero28/ss_creds.h; do \
		if [ "$$src" -nt build/zero28/tortos.elf ]; then \
			echo "STALE: build/zero28/tortos.elf is older than $$src" >&2; \
			echo "  the container did not rebuild. rm build/zero28/tortos.elf and try again." >&2; \
			exit 1; \
		fi; \
	done

# The H700 on BaseOS (plorpos-7ny): the launcher alone, against the SDL2 that
# mk/fetch-h700-sysroot.sh builds - no device needed. Muse links the FFmpeg
# that script builds too, BaseOS having none (plorpos-7ny.10).
build/h700/ss_creds.h: FORCE
	@$(MAKE) --no-print-directory -f mk/cross.mk BUILD=build/h700 creds

build/h700/tortos.elf: $(SRC_H700) $(wildcard src/*.h) mk/cross.mk $(THIRD_PARTY) build/h700/ss_creds.h
	@docker image inspect $(IMAGE) > /dev/null 2>&1 || { \
		echo "toolchain image missing; run: make toolchain" >&2; exit 1; }
	@[ -d sysroot-h700/usr/include/SDL2 ] || { \
		echo "no H700 sysroot; run: mk/fetch-h700-sysroot.sh" >&2; exit 1; }
	docker run --rm -e SS_DEVID -e SS_DEVPASS -v $(CURDIR):/work -w /work $(IMAGE) \
		make $(VERSION_CHANGED) -f mk/cross.mk PLATFORM=h700 BUILD=build/h700 SYSROOT=/work/sysroot-h700 \
		VERSION=$(VERSION) creds build/h700/tortos.elf
	@for src in $(SRC_H700) $(wildcard src/*.h) mk/cross.mk build/h700/ss_creds.h; do \
		if [ "$$src" -nt build/h700/tortos.elf ]; then \
			echo "STALE: build/h700/tortos.elf is older than $$src" >&2; \
			echo "  the container did not rebuild. rm build/h700/tortos.elf and try again." >&2; \
			exit 1; \
		fi; \
	done

# btplayer with them: same container, and it needs nothing from the sysroot.
build/h700/muse build/h700/musectl build/h700/btplayer build/h700/pico8sdl.so build/h700/portcompat.so build/h700/glrot.so &: $(wildcard src/muse/*.c) \
                                      $(wildcard src/muse/*.h) tools/musectl.c tools/btplayer.c tools/pico8sdl.c tools/portcompat.c tools/glrot.c mk/cross.mk
	@[ -f sysroot-h700/usr/include/libavcodec/avcodec.h ] || { \
		echo "no FFmpeg in the H700 sysroot; run: mk/fetch-h700-sysroot.sh" >&2; exit 1; }
	docker run --rm -v $(CURDIR):/work -w /work $(IMAGE) \
		make -f mk/cross.mk PLATFORM=h700 BUILD=build/h700 SYSROOT=/work/sysroot-h700 \
		build/h700/muse build/h700/musectl build/h700/btplayer build/h700/pico8sdl.so build/h700/portcompat.so build/h700/glrot.so

# The RG Rotate on Armbian (plorpos-3yv): Debian trixie's own SDL2 and FFmpeg,
# unpacked by mk/fetch-rotate-sysroot.sh - no device needed.
build/rotate/ss_creds.h: FORCE
	@$(MAKE) --no-print-directory -f mk/cross.mk BUILD=build/rotate creds
build/miyoo/ss_creds.h: FORCE
	@$(MAKE) --no-print-directory -f mk/cross.mk BUILD=build/miyoo creds

# The Miyoo Mini Flip (plorpos-f1p): 32-bit, glibc 2.28, so its own buster
# image (mk/miyoo-toolchain.Dockerfile) and sysroot (mk/fetch-miyoo-sysroot.sh).
MIYOO_IMAGE := miyoo-toolchain
build/miyoo/tortos.elf build/miyoo/muse build/miyoo/musectl &: $(SRC_MIYOO) $(wildcard src/*.h) mk/cross.mk $(THIRD_PARTY) \
		$(wildcard src/muse/*.c) $(wildcard src/muse/*.h) tools/musectl.c build/miyoo/ss_creds.h
	@docker image inspect $(MIYOO_IMAGE) > /dev/null 2>&1 || { \
		echo "toolchain image missing; run: docker build -t $(MIYOO_IMAGE) -f mk/miyoo-toolchain.Dockerfile mk" >&2; exit 1; }
	@[ -d sysroot-miyoo/usr/include/SDL2 ] || { \
		echo "no Miyoo sysroot; run: mk/fetch-miyoo-sysroot.sh" >&2; exit 1; }
	docker run --rm -e SS_DEVID -e SS_DEVPASS -v $(CURDIR):/work:z -w /work $(MIYOO_IMAGE) \
		make $(VERSION_CHANGED) -f mk/cross.mk PLATFORM=miyoo BUILD=build/miyoo SYSROOT=/work/sysroot-miyoo \
		VERSION=$(VERSION) creds build/miyoo/tortos.elf build/miyoo/muse build/miyoo/musectl

build/miyoo/flip-pico8.so: tools/flip-pico8.c mk/cross.mk
	docker run --rm -v $(CURDIR):/work:z -w /work $(MIYOO_IMAGE) \
		make -f mk/cross.mk PLATFORM=miyoo BUILD=build/miyoo SYSROOT=/work/sysroot-miyoo build/miyoo/flip-pico8.so

build/rotate/tortos.elf: $(SRC_ROTATE) $(wildcard src/*.h) mk/cross.mk $(THIRD_PARTY) build/rotate/ss_creds.h
	@docker image inspect $(IMAGE) > /dev/null 2>&1 || { \
		echo "toolchain image missing; run: make toolchain" >&2; exit 1; }
	@[ -d sysroot-rotate/usr/include/SDL2 ] || { \
		echo "no Rotate sysroot; run: mk/fetch-rotate-sysroot.sh" >&2; exit 1; }
	docker run --rm -e SS_DEVID -e SS_DEVPASS -v $(CURDIR):/work -w /work $(IMAGE) \
		make $(VERSION_CHANGED) -f mk/cross.mk PLATFORM=rotate BUILD=build/rotate SYSROOT=/work/sysroot-rotate \
		VERSION=$(VERSION) creds build/rotate/tortos.elf
	@for src in $(SRC_ROTATE) $(wildcard src/*.h) mk/cross.mk build/rotate/ss_creds.h; do \
		if [ "$$src" -nt build/rotate/tortos.elf ]; then \
			echo "STALE: build/rotate/tortos.elf is older than $$src" >&2; \
			echo "  the container did not rebuild. rm build/rotate/tortos.elf and try again." >&2; \
			exit 1; \
		fi; \
	done

# btplayer with them: same container, and it needs nothing from the sysroot.
build/rotate/muse build/rotate/musectl build/rotate/btplayer build/rotate/pico8sdl.so &: $(wildcard src/muse/*.c) \
                                      $(wildcard src/muse/*.h) tools/musectl.c tools/btplayer.c tools/pico8sdl.c mk/cross.mk
	@[ -f sysroot-rotate/usr/include/libavcodec/avcodec.h ] || { \
		echo "no FFmpeg in the Rotate sysroot; run: mk/fetch-rotate-sysroot.sh" >&2; exit 1; }
	docker run --rm -v $(CURDIR):/work -w /work $(IMAGE) \
		make -f mk/cross.mk PLATFORM=rotate BUILD=build/rotate SYSROOT=/work/sysroot-rotate \
		build/rotate/muse build/rotate/musectl build/rotate/btplayer build/rotate/pico8sdl.so

# The video player, one rule for every port that has it.
ifdef VIDEO_OUT
$(VIDEO_OUT)/plorpos-video: $(wildcard src/*.c src/*.h src/video/*.c src/video/*.h) mk/cross.mk $(VIDEO_OUT)/ss_creds.h
	@[ -f vendor/video/aarch64/link.txt ] || { \
		echo "no libmpv for the video player; run: mk/build-video-libs.sh" >&2; exit 1; }
	docker run --rm -e SS_DEVID -e SS_DEVPASS -v $(CURDIR):/work -w /work $(IMAGE) \
		make -j4 -f mk/cross.mk PLATFORM=$(PLATFORM) BUILD=$(VIDEO_OUT) SYSROOT=/work/$(VIDEO_SYSROOT) \
		VERSION=$(VERSION) $@
endif

# The RG Nano (plorpos-ggv): FunKey's SDK and FFmpeg from mk/fetch-nano-sdk.sh,
# no device needed. Its own makefile, mk/nano.mk - nothing of cross.mk applies.
NANO_VERSION ?= 1.0
NANO_BIN := build/nano/nanoshelf build/nano/muse build/nano/musectl build/nano/nanokey
.PHONY: nano
nano:
	@[ -x sdk-nano/sdk/bin/arm-funkey-linux-musleabihf-gcc ] || { \
		echo "no Nano SDK; run: mk/fetch-nano-sdk.sh" >&2; exit 1; }
	docker run --rm -v $(CURDIR):/work -v $(CURDIR)/sdk-nano/sdk:/sdk:ro -w /work $(IMAGE) \
		make -f mk/nano.mk NANO_VERSION=$(NANO_VERSION) $(NANO_BIN)

# PicoArch for the Nano: the fork thwonp/picoarch (branch plorpos-nano) at
# PICOARCH_REF, cloned to build/nano/picoarch and built in the container with
# its build-nano.sh. PICOARCH=<dir> builds a local checkout of it instead.
PICOARCH_URL := https://github.com/thwonp/picoarch.git
PICOARCH_REF := bc7e8931b1807d3b4e09ad3182ec88263053be41
PICOARCH_DIR := $(CURDIR)/build/nano/picoarch
PICOARCH ?= $(PICOARCH_DIR)
.PHONY: nano-picoarch
nano-picoarch:
	@if [ "$(PICOARCH)" = "$(PICOARCH_DIR)" ]; then \
		[ -d $(PICOARCH_DIR)/.git ] || git clone -q $(PICOARCH_URL) $(PICOARCH_DIR) || exit 1; \
		git -C $(PICOARCH_DIR) cat-file -e $(PICOARCH_REF)^{commit} 2>/dev/null || git -C $(PICOARCH_DIR) fetch -q origin; \
		git -C $(PICOARCH_DIR) checkout -q $(PICOARCH_REF) && \
		git -C $(PICOARCH_DIR) submodule update -q --init; \
	fi
	$(MAKE) -s -C $(PICOARCH) libpicofe/.patched   # host: the image has no patch(1)
	docker run --rm -v $(PICOARCH):/w -v $(CURDIR)/sdk-nano/sdk:/sdk:ro -w /w $(IMAGE) ./build-nano.sh

# The glibc + SDL2 runtime for the owner's native PICO-8 on the Nano
# (plorpos-ggv.42), into build/nano/pico8rt.
.PHONY: nano-pico8rt
nano-pico8rt:
	mk/build-nano-pico8rt.sh

# out/plorpOS-nano-v$(NANO_VERSION)-UPDATE.zip: plorpOS/ for the card's /mnt, with
# PicoArch from PICOARCH (mk/nano-payload.sh).
.PHONY: nano-zip
nano-zip: nano nano-picoarch nano-pico8rt
	PICOARCH=$(PICOARCH) ./mk/nano-payload.sh $(NANO_VERSION)

# out/plorpOS-nano-v$(NANO_VERSION)-sdcard.zip: DrUm78's FunKey-OS image with
# that payload installed and plorpOS's boot logo in its kernel (build/nano/zImage,
# make nano-kernel), flashed once (mk/nano-image.sh; plorpos-ggv.41).
.PHONY: nano-kernel
nano-kernel:
	mk/build-nano-kernel.sh

.PHONY: nano-image
nano-image: nano-zip
	./mk/nano-image.sh $(NANO_VERSION)

# The check binaries are rebuilt every time, deliberately.
#
# They take about a second each, and make's mtime comparison is second-granular
# - so editing a source and re-running a check inside the same second silently
# tests the PREVIOUS binary. That is not theoretical: it happened three times on
# 2026-08-30 while checking whether a check actually catches the bug it claims
# to, and each time a clean source read as a failing one. The device build above
# now carries a staleness check for the same reason, where a rebuild is
# too slow to just repeat.
#
# A check that quietly tests the wrong binary is worse than no check.
FORCE:

# The achievement half, checked on the host. It parses a file and filters a
# list - no SDL, no device, no emulator - and every one of its claims fails
# invisibly on hardware, which is the argument for checking it here.
check-cheevos: build-native/cheevos-check
	@./build-native/cheevos-check

build-native/cheevos-check: tools/cheevos-check.c src/cheevos.c src/cheevos.h \
                            src/atomic.c src/atomic.h src/db.c src/db.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/cheevos-check.c src/cheevos.c src/config.c src/atomic.c src/db.c

# Hare's routes: is anything reachable without the PIN? check-xfer proves a
# path cannot climb out of a root; this proves the routes actually ask it, and
# that they are behind the lock - separate claims, and the ones that regress
# when an endpoint is added.
check-jellyfin: build-native/jellyfin-check
	@./build-native/jellyfin-check

# Jellyfin's replies read into tracks, and ids kept as keys (plorpos-vgr.2).
build-native/jellyfin-check: tools/jellyfin-check.c src/jfparse.c src/rajson.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/jellyfin-check.c src/jfparse.c src/rajson.c

check-plex: build-native/plex-check
	@./build-native/plex-check

# Plex's track listings read into the index's records (plorpos-v5ex).
build-native/plex-check: tools/plex-check.c src/plexparse.c src/rajson.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/plex-check.c src/plexparse.c src/rajson.c

check-vid: build-native/vid-check build-native/vidsrv-check
	@./build-native/vid-check
	@./build-native/vidsrv-check 2>/dev/null

# The server video sources' replies, play decision, playlists, names and
# download journal (plorpos-b94k.4-.6).
build-native/vid-check: tools/vid-check.c src/vidparse.c src/vidname.c src/rajson.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/vid-check.c src/vidparse.c src/vidname.c src/rajson.c

# The same sources against a real server, by hand: see tools/vid-live.c.
VID_LIVE_SRC := src/vidsrv.c src/vid_plex.c src/vid_jellyfin.c src/vidparse.c src/vidname.c src/plex.c src/plexparse.c \
	src/jellyfin.c src/jfparse.c src/msrv.c src/net.c src/urlenc.c src/rajson.c src/coverq.c src/atomic.c \
	src/tailscale.c src/muselib.c src/playlist.c src/vidmark.c src/db.c
build-native/vidsrv-check: tools/vidsrv-check.c $(VID_LIVE_SRC) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -D_GNU_SOURCE -DTORTOS_VERSION='"check"' \
	      -DVIDSRV_CHECK -DFLUSH=262144 -O1 -g $(VIDSRV_CHECK_FLAGS) -o $@ tools/vidsrv-check.c $(VID_LIVE_SRC) -lpthread -lm -ldl

build-native/vid-live: tools/vid-live.c $(VID_LIVE_SRC) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation -D_GNU_SOURCE -DTORTOS_VERSION='"check"' \
	      -O1 -g $(VID_LIVE_CFLAGS) -o $@ tools/vid-live.c $(VID_LIVE_SRC) -lpthread -lm -ldl

check-hare: build-native/hare-check
	@./build-native/hare-check

build-native/hare-check: tools/hare-check.c src/hare.c src/httpd.c src/xfer.c src/muselib.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/hare-check.c src/hare.c src/httpd.c src/xfer.c src/muselib.c

# Hare's transport, driven by a real client over a real socket. An HTTP parser
# is where "looks right" and "is right" part company: every browser sends the
# well-formed case, and only the interesting failures send anything else.
check-httpd: build-native/httpd-check
	@./build-native/httpd-check

build-native/httpd-check: tools/httpd-check.c src/httpd.c src/httpd.h src/xfer.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/httpd-check.c src/httpd.c

# Hare's path safety: can a browser on the LAN climb out of the three roots?
# Every other check in here protects a feature; this one protects the device.
check-xfer: build-native/xfer-check
	@./build-native/xfer-check

# What a menu contains, for a given state. The point of ADR-0001: a screen's
# build function takes state and produces rows with no renderer and no device,
# so this is answerable here instead of by looking at a handheld. Every menu
# defect this screen has had was some form of "nobody noticed the list was
# wrong", and every one of them needed a device to see.
#
# It links the pure halves of the screens and NOT SDL. If it ever needs SDL to
# link, ADR-0001 has failed - reopen it rather than adding the flag.
check-menus: build-native/menu-check
	@./build-native/menu-check

# Lists under a finger (the touch ports): the follow, the fling and the ends, against
# OverScroller's own formula.
check-vscroll: build-native/vscroll-check
	@./build-native/vscroll-check
build-native/vscroll-check: tools/vscroll-check.c src/vscroll.c src/vscroll.h src/fingers.h src/edge.h FORCE
	@mkdir -p build-native
	@cc -std=c11 -O1 -Wall -Wextra -o $@ tools/vscroll-check.c src/vscroll.c -lm

# Muse+'s empty Local Source lines on every port and face (plorpos-5tm.23):
# three lines at most, each inside the list - SDL_ttf and the shipped fonts.
check-emptywrap: build-native/emptywrap-check
	@./build-native/emptywrap-check
build-native/emptywrap-check: tools/emptywrap-check.c src/vidmenu.c src/vidmenu.h src/textwrap.c src/textwrap.h src/muse_empty.h FORCE
	@mkdir -p build-native
	@cc -std=gnu11 -O1 -Wall -Wextra -o $@ tools/emptywrap-check.c src/textwrap.c src/vidmenu.c src/abswap.c \
		$$(pkg-config --cflags --libs SDL2_ttf) -lm

# Muse's parametric EQ (plorpos-3rzo): a squig.link/AutoEQ profile parses to
# the bands it says, each filter answers with its gain at its frequency, and a
# profile switch fades rather than clicks.
check-eq: build-native/eq-check
	@./build-native/eq-check

build-native/eq-check: tools/eq-check.c src/muse/eq.c src/muse/eq.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O2 -g \
	      -o $@ tools/eq-check.c src/muse/eq.c -lm

# AutoEq's index (plorpos-ne0j): its lines parse, parentheses in a path
# included; a search finds every word; a saved name is safe for exFAT.
check-autoeq: build-native/autoeq-check
	@./build-native/autoeq-check

build-native/autoeq-check: tools/autoeq-check.c src/autoeq.c src/autoeq.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -DAUTOEQ_NO_NET -O1 -g \
	      -o $@ tools/autoeq-check.c src/autoeq.c -lpthread

# Lyrics (plorpos-au1t): LRC's tags, several to a line and an offset; plain
# lyrics; the line being sung at a time.
check-lyrics: build-native/lyrics-check
	@./build-native/lyrics-check

build-native/lyrics-check: tools/lyrics-check.c src/lyrics.c src/lyrics.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -DLYRICS_NO_NET -O1 -g \
	      -o $@ tools/lyrics-check.c src/lyrics.c -lpthread

# ReplayGain's arithmetic (plorpos-rhfw): which tag wins, the peak cap, the
# Opus R128 offset and saturation - the parts a wrong sign makes loud.
check-rg: build-native/rg-check
	@./build-native/rg-check

build-native/rg-check: tools/rg-check.c src/muse/rg.c src/muse/rg.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/rg-check.c src/muse/rg.c -lm

# What a system's folder lists (plorpos-tcx9): games one folder down, disc
# sets as one game, and the scan cache noticing a game copied into a folder.
check-libscan: build-native/libscan-check
	@./build-native/libscan-check

build-native/libscan-check: tools/libscan-check.c src/library.c src/library.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/libscan-check.c src/library.c

# Where sound goes, given a cable, a headset and a setting. Eight combinations
# and a five-line rule, which is exactly the kind of thing that is obviously
# right until a headset connects mid-game and it is not.
check-audioout: build-native/audioout-check
	@./build-native/audioout-check

build-native/audioout-check: tools/audioout-check.c src/audioout.c \
                            src/audioout.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/audioout-check.c src/audioout.c

WWALK = build-native/wiredwalk-gkd build-native/wiredwalk-rgds build-native/wiredwalk-brick build-native/wiredwalk-h700
# The volume of a DAC or headset under a video or PICO-8: main.c's own lines
# (plorpos-lxzb.44).
check-childvol: build-native/childvol-check build-native/outgate-check build-native/portsnd-check build-native/pwvol-check-gkd build-native/pwvol-check-rgds build-native/pwvol-check-rotate $(WWALK)
	@./build-native/childvol-check
	@./build-native/outgate-check
	@./build-native/portsnd-check
	@./build-native/pwvol-check-gkd
	@./build-native/pwvol-check-rgds
	@./build-native/pwvol-check-rotate
	@./build-native/wiredwalk-gkd
	@./build-native/wiredwalk-rgds
	@./build-native/wiredwalk-brick
	@./build-native/wiredwalk-h700
	@sh tools/resident-check.sh

build-native/childvol-check: tools/childvol-check.c src/main.c src/platform_brick.c src/audioout.c src/audioout.h src/jackwatch.h FORCE
	@mkdir -p build-native
	sed -n "/^static bool g_game_ticking/,/^\/\* Where the system's sound goes, for both players/p" src/main.c \
	      | sed '$$d' > build-native/childvol.inc
	sed -n '/^#define \(GAIN\|HP\|SPK\)_RAW_/p; /^#define \(GAIN\|SPEAKER\|HP\)_CTL/p; /^static \(int jack_was\|bool jack_coming\)/p; /^void apply_volume(int v)$$/,/^}/p; /^void plat_audio_jack_poll(void)$$/,/^}/p; /^static bool jack_quiet/,/^}/p; /^static void jack_loud/,/^}/p; /^#define JACK_EVENT_MS/p; /^static void jack_step/,/^}/p' \
	    src/platform_brick.c > build-native/jackvol.inc
	mkdir -p build-native/og
	sed -n '/^\/\* What the kernel made for a connection/,/^static char g_bt_link/p' src/main.c \
	      | sed '$$d; $(OG_PATHS)' > build-native/outnodes.inc
	sed -i '$(OG_PATHS)' build-native/childvol.inc
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Ibuild-native -DOUTGATE_FILE='"build-native/og/ok-child"' \
	      -o $@ tools/childvol-check.c src/audioout.c -lm

# Who may open a DAC or headset, and when (plorpos-lxzb.48, .50): the launcher's
# look at them and aout_apply too, on a made-up /proc, /dev and /sys.
OG_PATHS = s,/proc/asound/,build-native/og/proc/,g; s,/dev/snd/,build-native/og/dev/,g; \
           s,/sys/class/bluetooth,build-native/og/bt,g; s,/tmp/tortos_bt,build-native/og/bt_,g
build-native/outgate-check: tools/outgate-check.c src/outgate.h src/btlevel.h build-native/childvol-check FORCE
	sed -n '/^\/\* What the kernel made for a connection/,/^static aout_state aout_now/p' src/main.c \
	      | sed '1i #if 1  /* the PLAT_PIPEWIRE one it stands in */' \
	      | sed '/^static aout_state aout_now/d; $(OG_PATHS)' > build-native/outlook.inc
	sed -n '/^static void aout_apply(bool force)$$/,/^}/p' src/main.c > build-native/outapply.inc
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Ibuild-native -DOUTGATE_FILE='"build-native/og/ok"' \
	      -o $@ tools/outgate-check.c src/audioout.c -lm

# A port's own /dev/snd (plorpos-lxzb.55), over the same made-up one.
build-native/portsnd-check: tools/portsnd-check.c src/portsnd.c src/portsnd.h build-native/outgate-check FORCE
	sed -n '/^static void port_sound(/,/^}/p' src/main.c > build-native/portsound.inc
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Ibuild-native -DOUTGATE_FILE='"build-native/og/ok-port"' \
	      -DPORTSND_CONF='"build-native/og/port.conf"' -DPORTSND_DEV='"build-native/og/dev"' \
	      -DPORTSND_DIR='"build-native/og/port"' -DPORTSND_CARDS='"build-native/og/proc/cards"' \
	      -DPORTSND_SYS='"build-native/og/sys"' -o $@ tools/portsnd-check.c src/audioout.c -lpthread -lm

# The same for the PipeWire ports, each on its own output code.
PWVOL_gkd    = /^static pthread_mutex_t vol_mu/,/^static void backlight_write/p; \
               /^\#define JACK_/p; /^static volatile uint32_t \*jack_regs/p; /^static bool  *jack_in/p; \
               /^static bool  *route_speaker_only/p; /^static .*jack_\(cap\|lower\|set\)(.*);/p; /^static int  *jack_back/p; \
               /^static void \*jack_worker/,/^}/p; /^static bool route_bt;/,/^static void \*route_worker/p; \
               /^static int wpctl_level(void)$$/,/^void plat_settings_init/p
# The RG DS: platform_gkd.c with its own jack.
JACK_rgds    = /^static pthread_mutex_t vol_mu/,/^static void backlight_write/p; /^static volatile uint32_t \*jack_regs/p; \
               /^static bool  *jack_in/p; /^static bool  *route_speaker_only/p; /^static int wpctl_level(void)$$/,/^void plat_settings_init/p
PWVOL_rgds   = $(JACK_rgds); /^static bool route_bt;/,/^static void \*route_worker/p
PWVOL_rotate = /^static pthread_mutex_t vol_mu/,/^static void \*route_worker/p; \
               /^int plat_sink_level/,/^void plat_audio_settle/p
build-native/pwvol-check-%: tools/pwvol-check.c src/platform.c src/platform_gkd.c src/platform_rotate.c src/audioout.c build-native/childvol-check FORCE
	@mkdir -p build-native/pwvol-$*
	sed -n '$(PWVOL_$*)' src/platform_$(subst rgds,gkd,$*).c \
	      | sed '/^static void backlight_write/d; /^static void \*route_worker/d; /^void plat_settings_init/d; /^void plat_audio_settle/d' \
	      > build-native/pwvol-$*/pwvol-port.inc
	sed -n '/^			bool came = false;/,/&sink_level, .*wpctl_level/p' src/platform_$(subst rgds,gkd,$*).c > build-native/pwvol-$*/pwvol-look.inc
	sed -n '/^int plat_volume_get(void)/,/^}/p; /^static int vol_top = /,/^}/p' src/platform.c > build-native/pwvol-$*/pwvol-keys.inc
	sed -n '/^bool plat_light_sleep(/,/^}/p' src/platform.c > build-native/pwvol-$*/pwvol-sleep.inc
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -pthread -DPWVOL_$* $(if $(filter rgds,$*),-DPLATFORM_RGDS) -Ibuild-native/pwvol-$* -Ibuild-native \
	      -o $@ tools/pwvol-check.c src/audioout.c

# Every state of the wired output and every event from it (plorpos-lxzb.63, .64).
WWALK_gkd   = /^static pthread_mutex_t vol_mu/,/^static void backlight_write/p; \
              /^\#define JACK_/p; /^static volatile uint32_t \*jack_regs/p; /^static bool  *jack_in/p; \
              /^static bool  *route_speaker_only/p; /^static .*jack_\(cap\|lower\|set\)(.*);/p; /^static int  *jack_back/p; \
              /^static void \*jack_worker/,/^}/p; /^static bool route_bt;/,/^\/\* ---- headset buttons/p; \
              /^static int wpctl_level(void)$$/,/^void plat_settings_init/p
WWALK_rgds  = $(JACK_rgds); /^static bool route_bt;/,/^\/\* ---- headset buttons/p
WWALK_brick = /^\#define \(GAIN\|HP\|SPK\)_RAW_/p; /^\#define \(GAIN\|SPEAKER\|HP\)_CTL/p; /^static \(int jack_was\|bool jack_coming\)/p; \
              /^void apply_volume(int v)$$/,/^}/p; /^void plat_audio_jack_poll(void)$$/,/^}/p; \
              /^static bool jack_quiet/,/^}/p; /^static void jack_loud/,/^}/p; /^\#define JACK_EVENT_MS/p; /^static void jack_step/,/^}/p
WWALK_h700  = /^static bool jack_coming/p; /^\#define \(LINEOUT_CTL\|VOL_RAW_\|JACK_LOOK\|JACK_EVENT\|PIO_\)/p; /^static long vol_raw/,/^}/p; \
              /^void apply_volume(int v)$$/,/^}/p; /^void plat_audio_jack_poll(void)$$/,/^}/p; /^static void \*jack_watch/,/^}/p
build-native/wiredwalk-%: tools/wiredwalk-check.c src/main.c src/platform.c src/platform_gkd.c src/platform_brick.c src/platform_h700.c src/audioout.c src/jackwatch.h build-native/outgate-check FORCE
	@mkdir -p build-native/wwalk-$*
	sed -n '$(WWALK_$*)' src/platform_$(subst rgds,gkd,$*).c | sed '/^static void backlight_write/d; /^void plat_settings_init/d; /^\/\* ---- headset buttons/d' \
	      > build-native/wwalk-$*/wwalk-port.inc
	sed -n '/^static int vol_top = /p; /^int plat_volume_get(void)/,/^}/p; /^void plat_volume_ceiling/p; /^void plat_volume_nudge/,/^}/p' \
	      src/platform.c > build-native/wwalk-$*/wwalk-keys.inc
	sed -n '/^static aout_state aout_now(void)/,/^}/p' src/main.c > build-native/wwalk-$*/wwalk-aoutnow.inc
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O2 -g $(if $(filter rgds,$*),-DWALK_gkd -DPLATFORM_RGDS) -DWALK_$* -Ibuild-native/wwalk-$* -Ibuild-native \
	      -DOUTGATE_FILE='"build-native/og/ok-walk"' -o $@ tools/wiredwalk-check.c src/audioout.c -lm

# What MENU > Controls says: every button on exactly one page, and rows short
# enough to sit still. The page is the device's own copy of the controls list,
# so what it omits is invisible until somebody goes looking for a button.
check-controls: build-native/controls-check
	@./build-native/controls-check

build-native/controls-check: tools/controls-check.c src/controls.c \
                            src/controls.h src/menu.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/controls-check.c src/controls.c src/abswap.c

# System Settings > Shortcuts (plorpos-b94k.64): what each button gives where,
# the one that is always Menu, and START alone.
check-shortcut: build-native/shortcut-check
	@./build-native/shortcut-check

build-native/shortcut-check: tools/shortcut-check.c src/shortcut.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/shortcut-check.c

# Swap A and B in Menus (plorpos-ip8t): what a press counts as, and every
# text that names A or B naming the button that does it.
check-abswap: build-native/abswap-check
	@./build-native/abswap-check $(filter-out src/btnmap.c src/gbpal.c src/hkbind.c src/abswap.c,$(wildcard src/*.c))

build-native/abswap-check: tools/abswap-check.c src/abswap.c src/abswap.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/abswap-check.c src/abswap.c

build-native/menu-check: tools/menu-check.c src/wifi_menu.c src/wifi.c \
                        src/sys_menu.c src/menu.c src/game_menu.c \
                        src/audioout.c src/wifi_menu.h src/sys_menu.h src/shortcut.h \
                        src/game_menu.h src/menu.h src/audioout.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ \
	      tools/menu-check.c src/wifi_menu.c src/wifi.c src/sys_menu.c \
	      src/menu.c src/game_menu.c src/audioout.c

build-native/xfer-check: tools/xfer-check.c src/xfer.c src/xfer.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/xfer-check.c src/xfer.c

# Auto Off's clock. It has broken five times, once in this arithmetic and four
# times in wiring; this covers the arithmetic, and `grep -n idle_due src/main.c`
# covers the wiring by listing every screen that honors it.
check-procwait: build-native/procwait-check
	@./build-native/procwait-check

build-native/procwait-check: tools/procwait-check.c src/procwait.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/procwait-check.c

check-chldwait: build-native/chldwait-check
	@./build-native/chldwait-check

build-native/chldwait-check: tools/chldwait-check.c src/chldwait.h src/procwait.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/chldwait-check.c -lpthread

check-idle: build-native/idle-check
	@./build-native/idle-check

build-native/idle-check: tools/idle-check.c src/idle.c src/idle.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/idle-check.c src/idle.c

# The device's title matcher against the host tool's. A drift here does not
# fail, it just finds fewer games - see tools/artscrape-check.c.
check-artscrape: build-native/artscrape-check
	@ART_SCORING=1 ./build-native/artscrape-check
	@python3 tools/artscrape-check.py

build-native/artscrape-check: tools/artscrape-check.c src/artscrape.c src/artscrape.h src/urlenc.c \
                              src/fbneodat.c
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Isrc \
	      -DTORTOS_VERSION='"check"' \
	      -o $@ tools/artscrape-check.c src/artscrape.c src/config.c src/net.c src/tailscale.c src/urlenc.c src/fbneodat.c src/setmap.c src/library.c

# Replace fetches over a cover rather than deleting it first. The real scraper
# against a stubbed network, so a hit and a miss are both pinned with no device
# and no download - see tools/artrun-check.c.
check-artrun: build-native/artrun-check
	@./build-native/artrun-check

build-native/artrun-check: tools/artrun-check.c src/artscrape.c src/artscrape.h src/urlenc.c \
                           src/fbneodat.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Isrc -DSS_BUSY_WAIT=0 -DART_QUIET \
	      -o $@ tools/artrun-check.c src/artscrape.c src/config.c src/urlenc.c src/fbneodat.c src/setmap.c src/library.c

# The two hashers - one C for the device, one Python for the host tools - over
# every ROM in the library. A wrong rule does not crash; it produces a hash RA
# has never seen, which is indistinguishable from a game RA does not know.
check-rahash: build-native/rahash-check
	@python3 tools/rahash-check.py

# Discs are hashed by vendored code (mk/third_party.mk), built here for the host.
TP_OUT := build-native/tp
TP_OPT := -O2
include mk/third_party.mk

build-native/rahash-check: tools/rahash-check.c src/rahash.c src/rahash.h src/chdread.c $(TP_OBJ) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g $(TP_CFLAGS) \
	      -o $@ tools/rahash-check.c src/rahash.c src/chdread.c $(TP_OBJ) -ldl

# Every kind of CHD, on discs it makes itself: no games needed.
check-chdread: build-native/chdread-check
	@./build-native/chdread-check

build-native/chdread-check: tools/chdread-check.c src/rahash.c src/rahash.h src/chdread.c $(TP_OBJ) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g $(TP_CFLAGS) \
	      -o $@ tools/chdread-check.c src/rahash.c src/chdread.c $(TP_OBJ) -ldl

# The two set converters - one C on the device, one Python in the bulk tool -
# over real RetroAchievements responses. Needs credentials and a network;
# skips cleanly without them.
check-raset: build-native/raset-check
	@python3 tools/raset-check.py

build-native/raset-check: tools/raset-check.c src/rafetch.c src/rajson.c src/rahash.c src/chdread.c src/net.c src/tailscale.c src/atomic.c src/db.c $(TP_OBJ) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -DTORTOS_VERSION='"check"' $(TP_CFLAGS) \
	      -o $@ tools/raset-check.c src/rafetch.c src/rajson.c src/rahash.c src/chdread.c src/net.c src/tailscale.c src/atomic.c src/db.c $(TP_OBJ)

# What sign-in says to a wrong password, a refusal and no server, against a
# server on this machine.
check-rasignin: build-native/rasignin-check
	@./build-native/rasignin-check 2>/dev/null

build-native/rasignin-check: tools/rasignin-check.c src/rafetch.c src/rajson.c src/rahash.c src/chdread.c src/net.c src/tailscale.c src/atomic.c src/db.c $(TP_OBJ) FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -DTORTOS_VERSION='"check"' -DRASIGNIN_CHECK $(TP_CFLAGS) \
	      -o $@ tools/rasignin-check.c src/rafetch.c src/rajson.c src/rahash.c src/chdread.c src/net.c src/tailscale.c src/atomic.c src/db.c $(TP_OBJ) -lpthread

# Whether this build can reach ScreenScraper, and whether an account survives
# a restart. The live half needs a network and .screenscraper.env, and skips
# cleanly without them - the same bargain check-raset makes.
check-ss: build-native/ss-check
	@./build-native/ss-check

build-native/ss-check: tools/ss-check.c src/ss.c src/ss.h src/ssfetch.c src/ssfetch.h src/db.c src/net.c src/tailscale.c src/urlenc.c src/rajson.c FORCE
	@mkdir -p build-native
	@$(MAKE) -f mk/native.mk creds
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Ibuild-native \
	      -DTORTOS_VERSION='"check"' \
	      -o $@ tools/ss-check.c src/ss.c src/ssfetch.c src/db.c src/net.c src/tailscale.c src/urlenc.c src/rajson.c

# One-time: the cross-compiler image. Pinned by digest, so it does not drift.
toolchain:
	docker build -f mk/toolchain.Dockerfile -t $(IMAGE) mk

# Host build of the launcher, for working on how the shelf looks.
native:
	$(MAKE) -f mk/native.mk VERSION=$(VERSION)

# The libretro cores TortOS redistributes, hash-pinned from libretro's own
# buildbot. Needed once, before the first payload. No runtime libraries: the
# cores need only what the device's firmware already has.
vendor:
	./mk/fetch-vendor.sh

# Assets in res/ are committed ready to ship; nothing needs generating to build.
#
# The Brick's boot pictures still have a generator. The system cards do not: they
# are drawn by hand, gencards.py could not reproduce any of the nine, and its
# only remaining effect would have been to overwrite three of them. Their accent
# rule is kept in step with config/systems.cfg by tools/recolor-cards.py.
boot:
	python3 mk/brick-bootlogo.py res/boot/plorpos-wordmark.png res/boot

# What a session record costs to commit, measured on the filesystem you point
# it at. Built here rather than described in a commit message, because the
# numbers behind the game-stats storage decision will be re-run: the SD card
# and /mnt/UDISK answer differently, and so did this Mac, which is the reason
# the probe exists rather than an argument about fsync counts.
#
#   make storeprobe && adb push build/storeprobe /tmp/storeprobe
#   adb shell '/tmp/storeprobe /mnt/SDCARD/.userdata/tg3040 60'
#
# It writes only inside <dir>/storeprobe.tmp and removes it on the way out.
storeprobe:
	@docker image inspect $(IMAGE) > /dev/null 2>&1 || { \
		echo "toolchain image missing; run: make toolchain" >&2; exit 1; }
	docker run --rm -v $(CURDIR):/work -w /work $(IMAGE) \
		make -f mk/cross.mk build/storeprobe
	@# The same guard build/tortos.elf carries, and it earned its place on the
	@# first run of this target: after `rm -f build/storeprobe` the container
	@# still reported "up to date" and produced nothing, because Docker on macOS
	@# showed it a stale view of a file the host had just deleted.
	@[ -f build/storeprobe ] || { \
		echo "STALE: the container reported success and produced nothing." >&2; \
		echo "  run it again." >&2; exit 1; }
	@[ tools/storeprobe.c -nt build/storeprobe ] && { \
		echo "STALE: build/storeprobe is older than tools/storeprobe.c" >&2; \
		exit 1; } || true

# A worktree is a checkout of TRACKED files, so the four gitignored working
# documents stay behind in the main tree and a worktree session starts without
# the device rules. git runs post-checkout after `git worktree add`, and hooks
# come from the shared common dir, so this is a one-time install per clone.
hooks:
	git config core.hooksPath mk/hooks
	@echo "hooks: post-checkout will copy the working documents into new worktrees"

# BACKLOG.md is the other open-item store, and until 2026-09-05 it was the only
# one with nothing checking it. It drifted exactly that far: a heading still
# reading DECIDED, NOT BUILT while that work was being finished, and four
# Diatom-owned sections sitting where check-register could not see them.
#
# The file is gitignored, so this skips cleanly when it is absent rather than
# failing a worktree over a file a worktree cannot have.
# Fourteen config files became two databases, so properties that used to be
# obvious from looking at a text file now need asserting - chiefly that a
# shipped default never overwrites a choice, which is a bug this project
# already shipped once.
#
# Exit 77 means no libsqlite3 on this machine. That fails rather than skips:
# the launcher needs it too, so a machine without it cannot run TortOS at all.
check-db: build-native/db-check
	@./build-native/db-check; s=$$?; \
	if [ $$s -eq 77 ]; then \
		echo "  install sqlite3 - the launcher needs it, not just this check" >&2; \
	fi; exit $$s

build-native/db-check: tools/db-check.c src/db.c src/db.h src/atomic.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/db-check.c src/db.c src/atomic.c

# The DS states folder fold (plorpos-0spp.42), over a scratch tree.
# Replacing a file on the old vendor exFAT driver, stopped after each step (plorpos-7ny.48).
check-replace: build-native/replace-check
	@./build-native/replace-check

build-native/replace-check: tools/replace-check.c src/replace.h
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -O1 -g -Isrc -o $@ tools/replace-check.c -lpthread

# What Diatom could not write, and the Auto card's picture then (plorpos-0spp.67).
check-notsaved: build-native/notsaved-check
	@./build-native/notsaved-check

build-native/notsaved-check: tools/notsaved-check.c src/notsaved.c src/notsaved.h src/atomic.c src/atomic.h src/replace.h
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -DNOTSAVED_FILE='"build-native/notsaved"' -o $@ tools/notsaved-check.c src/notsaved.c src/atomic.c -lpthread

# A file a server refresh rewrites unchanged is left alone (plorpos-7ny.48.1).
check-samefile: build-native/samefile-check
	@./build-native/samefile-check

build-native/samefile-check: tools/samefile-check.c src/atomic.c src/atomic.h src/replace.h
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/samefile-check.c src/atomic.c -lpthread

# The Android app's copy of the player's PICO-8 (pdroid-0v3.4).
check-p8stage: build-native/p8stage-check
	@./build-native/p8stage-check

build-native/p8stage-check: tools/p8stage-check.c src/p8stage.h
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/p8stage-check.c

check-statemig: build-native/statemig-check
	@./build-native/statemig-check

build-native/statemig-check: tools/statemig-check.c src/statemig.c src/statemig.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/statemig-check.c src/statemig.c

check-movefiles: build-native/movefiles-check
	@./build-native/movefiles-check

build-native/movefiles-check: tools/movefiles-check.c src/movefiles.c src/movefiles.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/movefiles-check.c src/movefiles.c -lpthread

# The on-device gamelist.xml import (TortOS-mh0), against its fixtures and
# against tools/gamelist-import.py's reading of the same fixtures - the two
# must map every field the same way.
GL_FIX = tools/fixtures/gamelist/Roms
check-gamelist: build-native/gamelist-check
	@python3 tools/gamelist-import.py --roms $(GL_FIX) \
	         --out build-native/gamelist.meta 2>/dev/null
	@./build-native/gamelist-check $(GL_FIX) build-native/gamelist.meta

build-native/gamelist-check: tools/gamelist-check.c src/gamelist.c src/gamelist.h \
                             src/db.c src/db.h src/atomic.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/gamelist-check.c src/gamelist.c src/config.c src/db.c src/atomic.c -lm

# The in-game Hotkeys screen's binding parser (sibling Diatom feature,
# ADR-0035 there). Links src/hkbind.c and NOT SDL, same split as db-check.
check-hkbind: build-native/hkbind-check
	@./build-native/hkbind-check

build-native/hkbind-check: tools/hkbind-check.c src/hkbind.c src/hkbind.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/hkbind-check.c src/hkbind.c

# Button Mapping's per-system rows and the map they resolve to (plorpos-c4l).
check-btnmap: build-native/btnmap-check
	@./build-native/btnmap-check

build-native/btnmap-check: tools/btnmap-check.c src/btnmap.c src/btnmap.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/btnmap-check.c src/btnmap.c

# The in-game Shader list (plorpos-gkd.72.4): its parser, and the shipped
# res/shaders/shaders.cfg with every file it names. Links src/shaderlist.c
# and NOT SDL, same split as check-hkbind.
check-shaderlist: build-native/shaderlist-check
	@./build-native/shaderlist-check

build-native/shaderlist-check: tools/shaderlist-check.c src/shaderlist.c src/shaderlist.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/shaderlist-check.c src/shaderlist.c

# The Android app's core downloads and app list. SHA-256, the manifest, and what
# is left on disk when a download goes wrong; the network is a stand-in.
check-coredl: build-native/coredl-check
	@./build-native/coredl-check

build-native/coredl-check: tools/coredl-check.c src/coredl.c src/coredl.h src/apps.c src/apps.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -DANDROID_HOST_CHECK -O1 -g \
	      -o $@ tools/coredl-check.c src/coredl.c src/apps.c

# plat_battery's reader (plorpos-b8b): the kernel's capacity, the cell's own
# counters or voltage when that reads 0, the Battery node found by type. Links
# src/battery.c only, no SDL.
check-battery: build-native/battery-check
	@./build-native/battery-check

build-native/battery-check: tools/battery-check.c src/battery.c src/platform_dev.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Isrc \
	      -o $@ tools/battery-check.c src/battery.c

# The in-game Palette list (plorpos-gkd.76): every value one mgba declares.
check-gbpal: build-native/gbpal-check
	@./build-native/gbpal-check

build-native/gbpal-check: tools/gbpal-check.c src/gbpal.c src/gbpal.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/gbpal-check.c src/gbpal.c

# Cheats (plorpos-4a6l): a RetroArch .cht file read - CRLF, broken, huge - and
# every code in the form its core reads, or not offered.
check-cheats: build-native/cheats-check
	@./build-native/cheats-check

build-native/cheats-check: tools/cheats-check.c src/cheats.c src/cheats.h src/cheatmem.c src/cheatmem.h src/cheats_ds.c src/cheats_ds.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/cheats-check.c src/cheats.c src/cheatmem.c src/cheats_ds.c

# Play time. The assertion that earns this its place is that a LAUNCH writes
# nothing: that is a claim about a path nobody watches, and it stops being true
# one reasonable-looking write at a time.
check-stats: build-native/stats-check
	@./build-native/stats-check; s=$$?; \
	if [ $$s -eq 77 ]; then \
		echo "  install sqlite3 - the launcher needs it, not just this check" >&2; \
	fi; exit $$s

build-native/stats-check: tools/stats-check.c src/stats.c src/stats.h src/db.c src/atomic.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/stats-check.c src/stats.c src/db.c src/atomic.c

# What order a shelf ends up in. Two of the four orders read the session rows,
# so this links stats and the database - but not library.c: game_entry is a
# struct in the header and nothing here scans a directory.
check-sort: build-native/sort-check
	@./build-native/sort-check; s=$$?; \
	if [ $$s -eq 77 ]; then \
		echo "  install sqlite3 - the launcher needs it, not just this check" >&2; \
	fi; exit $$s

# Date & Time: each row moving only itself, the 12-hour words, and the zone
# list running west to east - see tools/clock-check.c.
check-clock: build-native/clock-check
	@./build-native/clock-check

build-native/clock-check: tools/clock-check.c src/clock.c src/clock.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/clock-check.c src/clock.c

# The update's release notes: device filter, cap, id - see tools/relnotes-check.c.
check-relnotes: build-native/relnotes-check build-native/relnotes-pages
	@./build-native/relnotes-check && ./build-native/relnotes-pages

build-native/relnotes-check: tools/relnotes-check.c src/relnotes.c src/relnotes.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/relnotes-check.c src/relnotes.c

build-native/relnotes-pages: tools/relnotes-pages.c src/relnotes.c src/relnotes.h src/textwrap.c res/RELEASE-NOTES.txt FORCE
	@mkdir -p build-native
	@cc -std=c11 -O1 -Wall -Wextra -D_GNU_SOURCE -o $@ tools/relnotes-pages.c src/relnotes.c src/textwrap.c \
		$$(pkg-config --cflags --libs SDL2_ttf) -lm

# Each port's coreopt.* rows (seeded + core settings) fit platform.c's table - see tools/coreopt-count.c.
COREOPT_PORTS = brick:-DPLATFORM_BRICK gkd:-DPLATFORM_GKD rgds:'-DPLATFORM_GKD -DPLATFORM_RGDS' \
  gkdb:'-DPLATFORM_GKD -DPLATFORM_BASEDOS' zero40:'-DPLATFORM_OAKMOSS -DPLATFORM_ZERO40' zero28:'-DPLATFORM_OAKMOSS -DPLATFORM_ZERO28' h700:-DPLATFORM_H700 \
  rotate:'-DPLATFORM_H700 -DPLATFORM_ROTATE' miyoo:'-DPLATFORM_H700 -DPLATFORM_MIYOO'
check-coreopt: tools/coreopt-count.c src/db.c src/game_menu.c src/platform.h FORCE
	@mkdir -p build-native; fail=0; for p in $(COREOPT_PORTS); do \
		name=$${p%%:*}; flags=$$(eval echo $${p#*:}); \
		$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 $$(sdl2-config --cflags) $$flags -o build-native/coreopt-count \
		      tools/coreopt-count.c src/db.c src/atomic.c src/game_menu.c src/menu.c src/audioout.c src/clock.c -ldl \
		  && ./build-native/coreopt-count $$name || fail=1; \
	done; exit $$fail

# The per-platform DS thread seed: layout on the BaseOS H700 family (plorpos-oe0.53), free on the GKD 350H
# BasedOS build (plorpos-me11.6), absent on every other port (value or "no" per port).
H700SEED_PORTS = h700:layout:-DPLATFORM_H700 rotate:no:'-DPLATFORM_H700 -DPLATFORM_ROTATE' miyoo:no:'-DPLATFORM_H700 -DPLATFORM_MIYOO' \
  brick:no:-DPLATFORM_BRICK gkd:no:-DPLATFORM_GKD rgds:no:'-DPLATFORM_GKD -DPLATFORM_RGDS' gkdb:free:'-DPLATFORM_GKD -DPLATFORM_BASEDOS' \
  zero40:no:'-DPLATFORM_OAKMOSS -DPLATFORM_ZERO40' zero28:no:'-DPLATFORM_OAKMOSS -DPLATFORM_ZERO28'
check-h700seed: tools/h700seed-check.c src/db.c FORCE
	@mkdir -p build-native; fail=0; for p in $(H700SEED_PORTS); do \
		name=$${p%%:*}; r=$${p#*:}; want=$${r%%:*}; flags=$$(eval echo $${r#*:}); \
		$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 $$flags -o build-native/h700seed-check \
		      tools/h700seed-check.c src/db.c src/atomic.c src/clock.c -ldl \
		  && ./build-native/h700seed-check $$want $$name || fail=1; \
	done; exit $$fail

# The N64 GPU floor against a fake sysfs tree - see tools/gpufloor-check.c.
check-gpufloor: build-native/gpufloor-check
	@./build-native/gpufloor-check

build-native/gpufloor-check: tools/gpufloor-check.c src/gpufloor.c src/gpufloor.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -DPLATFORM_GKD \
	      -o $@ tools/gpufloor-check.c src/gpufloor.c

# Portrait widening stretches columns x=55 / x=584 of every classic card: they must be flat.
check-cardslice:
	@python3 tools/cardslice-check.py

# System Order over the shipped systems.cfg (plorpos-xpt.9).
check-sysorder: build-native/sysorder-check
	@./build-native/sysorder-check

build-native/sysorder-check: tools/sysorder-check.c src/config.c src/config.h config/systems.cfg FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/sysorder-check.c src/config.c

check-titles: build-native/titles-check
	@./build-native/titles-check; s=$$?; \
	if [ $$s -eq 77 ]; then \
		echo "  install sqlite3 - the launcher needs it, not just this check" >&2; \
	fi; exit $$s

build-native/titles-check: tools/titles-check.c src/titles.c src/titles.h src/fbneodat.c \
                           src/library.c src/library.h src/db.c src/db.h src/atomic.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/titles-check.c src/titles.c src/fbneodat.c src/setmap.c src/library.c src/db.c \
	         src/atomic.c

build-native/sort-check: tools/sort-check.c src/sort.h src/library.h src/stats.c \
                         src/stats.h src/db.c src/atomic.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/sort-check.c src/stats.c src/db.c src/atomic.c

# Bluetooth. A device NAME is arbitrary bytes chosen by whoever owns the
# headset, arriving over the air into a process running as root; an ADDRESS is
# the one value handed back to bluetoothctl. This checks the boundary between
# them.
check-bt: build-native/bt-check
	@./build-native/bt-check

build-native/bt-check: tools/bt-check.c src/bt.c src/bt.h src/bt_menu.c src/bt_menu.h src/abswap.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/bt-check.c src/bt.c src/bt_menu.c src/abswap.c

# Muse's view of the Music folder: the two shapes it reads, the litter a Mac
# leaves beside every track, and where an album's cover is kept.
check-muselib: build-native/muselib-check
	@./build-native/muselib-check

build-native/muselib-check: tools/muselib-check.c src/muselib.c src/muselib.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/muselib-check.c src/muselib.c

# The logs pack: names and Bluetooth addresses masked, and a whole pack
# unpacked with the same tar and read back.
check-logpack: build-native/logpack-check
	@./build-native/logpack-check

build-native/logpack-check: tools/logpack-check.c src/logpack.c src/logpack.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/logpack-check.c src/logpack.c

# The play modes: the last track, the first, a shuffle running out, a track
# that will not open, and a mode changed under a playing track.
check-playlist: build-native/playlist-check
	@./build-native/playlist-check

build-native/playlist-check: tools/playlist-check.c src/playlist.c src/playlist.h src/muselib.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/playlist-check.c src/playlist.c src/muselib.c

# What Muse keeps under a name, after the transfer page renamed it (plorpos-b94k.63).
check-musemove: build-native/musemove-check
	@./build-native/musemove-check

build-native/musemove-check: tools/musemove-check.c src/musemove.c src/musemove.h src/muselib.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/musemove-check.c src/musemove.c src/muselib.c src/playlist.c src/xfer.c src/db.c src/atomic.c

# Podcast feeds and OPML (plorpos-7ni.2): the reader's edge cases.
# Video (plorpos-b94k): names and headers, the card's library on a card made
# in /tmp, and what the screens and the player's files say.
check-video: build-native/vidname-check build-native/vidlocal-check build-native/vidui-check build-native/vidplay-check build-native/vid2-check build-native/video-check
	@./build-native/vidname-check
	@./build-native/vidlocal-check
	@./build-native/vidui-check
	@./build-native/vidplay-check 2>/dev/null
	@./build-native/vidplay-check-android 2>/dev/null
	@./build-native/vid2-check 2>/dev/null
	@./build-native/video-check

build-native/video-check: tools/video-check.c tools/video-play-check.c src/video/player.c src/video/session.c src/video/osd.c src/video/audio.c src/video/player.h src/vidrun.c src/vidrun.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ -Itools/videofake $$(pkg-config --cflags sdl2) \
	      tools/video-check.c tools/video-play-check.c src/video/session.c src/video/osd.c src/vidrun.c src/abswap.c -lm -lpthread

build-native/vidname-check: tools/vidname-check.c src/vidname.c src/vidname.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/vidname-check.c src/vidname.c

build-native/vidlocal-check: tools/vidlocal-check.c src/vidlocal.c src/vidmark.c src/vidmark.h src/vidparse.c src/rajson.c src/vidname.c src/vid.h src/db.c src/atomic.c FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/vidlocal-check.c src/vidlocal.c \
	      src/vidmark.c src/vidparse.c src/rajson.c src/vidname.c src/db.c src/atomic.c -ldl -lpthread

build-native/vidui-check: tools/vidui-check.c src/vidmenu.c src/vidmenu.h src/vidrun.c src/vidrun.h src/vidcaps.c src/vidhw.c src/vidhw.h src/vidname.c src/vid.h src/menu.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/vidui-check.c src/vidmenu.c src/vidrun.c \
	      src/vidcaps.c src/vidhw.c src/vidname.c src/abswap.c $$(pkg-config --cflags sdl2)

build-native/vid2-check: tools/vid2-check.c src/vid2_ui.h src/edge.h src/vidplay.c src/vidplay.h src/vidrun.c src/vidrun.h src/vid.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/vid2-check.c src/vidplay.c src/vidrun.c -lm

build-native/vidplay-check: tools/vidplay-check.c src/vidplay.c src/vidplay.h src/vidrun.c src/vidrun.h src/vid.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -o $@ tools/vidplay-check.c src/vidplay.c src/vidrun.c
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -DPLATFORM_ANDROID -O1 -g -o $@-android tools/vidplay-check.c src/vidplay.c src/vidrun.c

check-podfeed: build-native/podfeed-check
	@./build-native/podfeed-check

build-native/podfeed-check: tools/podfeed-check.c src/podfeed.c src/podfeed.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g -Isrc \
	      -o $@ tools/podfeed-check.c src/podfeed.c

check-musequeue: build-native/musequeue-check
	@./build-native/musequeue-check

build-native/musequeue-check: tools/musequeue-check.c src/musequeue.c src/musequeue.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/musequeue-check.c src/musequeue.c

# Album covers from MusicBrainz: the rule that picks the record, against what
# MusicBrainz said about the first card's albums, and a run on stubbed network.
check-museart: build-native/museart-check
	@./build-native/museart-check

build-native/museart-check: tools/museart-check.c src/museart.c src/museart.h \
                            src/urlenc.c src/rajson.c tools/fixtures/musicbrainz/*.json FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/museart-check.c src/museart.c src/urlenc.c src/rajson.c

check-backlog:
	@python3 tools/backlog-check.py

# sd/tortos/ota.sh on a fake card (plorpos-koo), and power cut at every step of
# the install, through each port's own boot scripts (plorpos-0spp.71)
check-ota:
	@sh tools/ota-check.sh
	@sh tools/ota-cut-check.sh

# Each port's update check finds its own release zip, and only it (plorpos-fbay)
check-ota-names:
	@sh tools/ota-names-check.sh

# The pre-update warning in a release body (plorpos-lmh.4)
check-otawarn: build-native/otawarn-check
	@./build-native/otawarn-check

build-native/otawarn-check: tools/otawarn-check.c src/otawarn.c src/otawarn.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -O1 -g \
	      -o $@ tools/otawarn-check.c src/otawarn.c

# The Android app's own update (src/ota.c), the network a stand-in
check-ota-android: build-native/ota-android-check
	@rm -rf /tmp/ota-android-check; ./build-native/ota-android-check; r=$$?; rm -rf /tmp/ota-android-check; exit $$r

build-native/ota-android-check: tools/ota-android-check.c src/ota.c src/ota.h src/otawarn.c src/rajson.c src/coredl.c src/replace.h FORCE
	@mkdir -p build-native
	$(CC) -std=gnu11 -Wall -Wextra -D_GNU_SOURCE -DPLATFORM_ANDROID -DPD_OTA -DTORTOS_VERSION='"0.1.0"' \
	      -DPLAT_TMP='"/tmp/ota-android-check"' -O1 -g \
	      -o $@ tools/ota-android-check.c src/ota.c src/otawarn.c src/rajson.c src/coredl.c

# tools/check-payload.sh against a tiny good and a corrupted payload
check-payload-selftest:
	@sh tools/check-payload-selftest.sh

payload: all
	PLATFORM=$(PLATFORM) VERSION=$(VERSION) ./mk/payload.sh

# payload.sh names the zip: out/plorpOS-v$(VERSION)-brick.zip for the Brick,
# out/plorpOS-v$(VERSION)-gkd350based.zip for PLATFORM=gkdb (docs/building.md,
# "Releases"); make check-ota-names checks each port's name against src/ota.h.
# The zip is then checked against the pinned cores, shelves, PSP assets and
# diatom (tools/check-payload.sh; fails the release on a stale or dropped core).
# Needs the intended diatom: DIATOM_ELF as for payload.sh (the checker reads it
# as DIATOM_ELF_<port>). Other ports: run the checker by hand (docs/building.md).
RELEASE_PORT = $(if $(filter gkdb,$(PLATFORM)),gkd350based,$(PLATFORM))
release: payload
	@case "$(PLATFORM)" in brick|h700|gkdb|rgds|zero40|zero28) \
		p=$(RELEASE_PORT); \
		env DIATOM_ELF_$$p=$${DIATOM_ELF:-$(CURDIR)/../diatom/build/$(if $(filter gkdb,$(PLATFORM)),gkd,$(PLATFORM))/diatom} \
			./tools/check-payload.sh out/plorpOS-v$(VERSION)-$$p.zip ;; \
	*) echo "release: no payload check wired for PLATFORM=$(PLATFORM); run tools/check-payload.sh by hand" ;; esac

# Copy the assembled payload onto a mounted FAT32 card. CARD must be set.
install-card: payload
	@[ -n "$(CARD)" ] || { echo "usage: make install-card CARD=/Volumes/YOURCARD"; exit 1; }
	./mk/install-card.sh "$(CARD)"

# --- ADB over USB: works with no WiFi and no SSH, whenever the device is on.
adb: all
	./mk/adb-deploy.sh all
adb-elf: all
	./mk/adb-deploy.sh elf
adb-res:
	./mk/adb-deploy.sh res
adb-vendor:
	./mk/adb-deploy.sh vendor

# Every target below picks the TrimUI out of whatever else is plugged in, the
# same way mk/adb-deploy.sh does. A bare `adb shell` fails with "more than one
# device" the moment anything else is attached - and adb re-connects remembered
# network devices BY ITSELF, so this breaks without anyone plugging anything in.
# It failed exactly that way on 2026-09-04 with a stale 192.168.1.247:5555 entry
# reappearing between one command and the next, and the failure looks like the
# restart simply not happening.
ADBSEL = adb -s $$(adb devices | awk '/\tdevice$$/{print $$1}' | while read s; do \
	if adb -s "$$s" shell 'grep -qi TG.040 /proc/cpuinfo && echo yes' 2>/dev/null \
	   | grep -q yes; then echo "$$s"; break; fi; done)

# Kill the launcher so launch.sh's restart loop picks up a freshly pushed
# build. NEVER kill launch.sh itself: the boot hook's failsafe powers the
# device off when the launch loop exits.
adb-restart:
	$(ADBSEL) shell 'killall -q tortos.elf; exit 0'

# Restart the resident emulator too -- needed after pushing a new diatom.
adb-restart-all:
	$(ADBSEL) shell 'killall -q diatom; killall -q tortos.elf; exit 0'

# Run the launcher by hand with its output on your terminal: the fastest way
# to tell "the scan is wrong" from "the display is wrong".
adb-run:
	$(ADBSEL) shell 'killall -q tortos.elf; cd /mnt/SDCARD/plorpOS && \
	  ROMS_PATH=/mnt/SDCARD/Roms \
	  LD_LIBRARY_PATH=/mnt/SDCARD/plorpOS/lib:/usr/trimui/lib \
	  ./tortos.elf 2>&1' | head -60

adb-log:
	$(ADBSEL) shell 'tail -60 /mnt/SDCARD/.userdata/tg3040/logs/tortos.log 2>/dev/null'

# --- Push to a running device over SSH. BRICK=<ip> to override.
#
# The card art rides along, because a set of system images that does not reach
# the device is a change that silently does nothing - and the only sign is the
# shelf looking exactly as it did before.
#
# THREE FAULTS LIVED IN HERE, all of them invisible because BRICK defaulted to
# an address the device is not at, so this target was never once run:
#
#   - tortos.cfg was in the file list. It was deleted in 89ca6e5 when settings
#     moved into the database.
#   - the -C chain is RELATIVE AND CUMULATIVE. After `-C ../sd/tortos` the
#     working directory is sd/tortos, so `-C ../res/fonts` resolved to
#     sd/res/fonts and the font was never sent. It needs ../../ from there.
#   - the card art was never included at all.
#
# The first two both surface at the far end as "tar: short read", which names
# neither the file nor even which side failed. Run the sending tar on its own
# if this ever breaks again; it says exactly what it could not find.
#
# NOT a match for `make adb all`, which also sends Over The Hare's web assets,
# the boot video, the bootlogo and splash, the CA bundle and Diatom itself.
# Those change rarely and two of them are applied once and guarded by markers;
# this target is for the loop you are actually in, which is the launcher and
# what it draws.
ifeq ($(PLATFORM),gkd)
# The GKD: over ssh with its key. mk/gkd-deploy.sh has the other modes.
# No restart: nothing supervises the launcher there until gkd.4.
deploy: all
	GKD=$(GKD) mk/gkd-deploy.sh elf

logs:
	@ssh $(GKD) 'tail -60 /storage/games-external/.userdata/gkd/logs/tortos.log 2>/dev/null'
else
deploy: all
	@# Silent, every line that carries $(SSH): it expands to the password, and
	@# make echoes a recipe before running it - into a terminal, a CI log, or a
	@# transcript. The same reason mk/cross.mk writes the ScreenScraper key
	@# into a header rather than onto a compile line.
	@tar -cf - -C build tortos.elf setbright muse musectl btplayer -C ../config systems.cfg \
	    -C ../sd/tortos launch.sh bt-alsa.sh radio.sh -C ../../res/fonts menu.ttf head.ttf josefin.ttf lato.ttf jp.ttf | \
	    $(SSH) 'tar -xf - -C /mnt/SDCARD/plorpOS'
	@tar -cf - -C res cards | $(SSH) 'tar -xf - -C /mnt/SDCARD/plorpOS'

restart:
	@$(SSH) 'killall -q tortos.elf; exit 0'

logs:
	@$(SSH) 'tail -60 /mnt/SDCARD/.userdata/tg3040/logs/tortos.log 2>/dev/null'
endif

clean:
	rm -rf build build-native out

# Real paused-preview rendering against an offscreen SDL software renderer.
# SDL_ttf is only needed for declarations in platform.c's UI header; the GKD
# sysroot can supply that header when the host only has SDL2 development files.
check-paused:
	@if ! command -v sdl2-config >/dev/null; then \
		echo 'skip: paused renderer check needs SDL2 development files'; \
	elif [ ! -f sysroot-gkd/usr/include/SDL2/SDL_ttf.h ] && ! pkg-config --exists SDL2_ttf; then \
		echo 'skip: paused renderer check needs SDL_ttf headers or the GKD sysroot'; \
	else \
		mkdir -p build-native && \
		$(CC) -std=gnu11 -D_GNU_SOURCE -DPLATFORM_GKD -O1 \
		-ffunction-sections -fdata-sections $$(sdl2-config --cflags) \
		$$(pkg-config --cflags SDL2_ttf 2>/dev/null) -Isysroot-gkd/usr/include/SDL2 \
		-o build-native/paused-check tools/paused-check.c -Wl,--gc-sections \
		$$(sdl2-config --libs) -lm -ldl -lpthread && \
		SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build-native/paused-check; \
	fi
