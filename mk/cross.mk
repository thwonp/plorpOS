# Runs inside the TortOS toolchain container. CC comes from the image; SYSROOT
# is passed in and holds the device's own SDL2 libraries, so what links is
# byte-identical to what runs.
BUILD := build
# One device file per build: src/platform_brick.c or src/platform_gkd.c, never
# both - they define the same functions. The Makefile passes PLATFORM and, for
# the GKD, BUILD=build/gkd (and the H700, build/h700).
PLATFORM ?= brick
# The RG DS runs ROCKNIX as the GKD does and shares its device file (rgds below).
# The MagicX boards run the Brick's device file on oakMOSS (zero40, zero28 below).
PLATFORM_SRC := $(if $(filter rgds gkdb,$(PLATFORM)),gkd,$(if $(filter zero40 zero28,$(PLATFORM)),brick,$(PLATFORM)))
SRC := $(filter-out src/platform_%.c,$(wildcard src/*.c)) src/platform_$(PLATFORM_SRC).c
CC ?= aarch64-linux-gnu-gcc

VERSION ?= 0.0
# The CPU every device but the Flip has; the Flip is 32-bit (below).
CPU := -mcpu=cortex-a53
ifeq ($(PLATFORM),miyoo)
CPU := -marm -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard
endif
CFLAGS := -DTORTOS_VERSION='"$(VERSION)"' -O2 $(CPU) -Wall -Wextra -Wno-unused-parameter -std=gnu11 \
          -I$(SYSROOT)/usr/include/SDL2 -D_GNU_SOURCE
# The Brick's own name: until Tailscale (plorpos-8ns.7), it was simply the
# build with none of the others, which a host tool or the Nano also is.
ifeq ($(PLATFORM),brick)
CFLAGS += -DPLATFORM_BRICK
endif
ifeq ($(PLATFORM),gkd)
# The one use outside the device files: bt.c, wifi.c and btvol.c keep their
# host stubs on the GKD until it has radio code of its own (gkd.9, gkd.10).
CFLAGS += -DPLATFORM_GKD
endif
ifeq ($(PLATFORM),rgds)
# Anbernic RG DS on ROCKNIX (plorpos-rgds): the GKD's branches all fit - same
# sway, PipeWire and libmali - and PLATFORM_RGDS where the hardware differs
# (two panels, InputPlumber's pad, backlight names; src/platform_gkd.c).
CFLAGS += -DPLATFORM_GKD -DPLATFORM_RGDS
endif
ifeq ($(PLATFORM),gkdb)
# The GKD 350H Ultra on the BasedOS fork (plorpos-gkd.94): the same device, so
# the GKD's branches all fit, and PLATFORM_BASEDOS where the system under it
# differs - no sway, systemd or ConnMan there (src/platform_gkd.c).
CFLAGS += -DPLATFORM_GKD -DPLATFORM_BASEDOS
endif
# MagicX boards on oakMOSS: the Brick's branches all fit - same A133P, GE8300
# and SDL2. PLATFORM_OAKMOSS where the OS differs from the Brick's (paths, adb,
# ssh, the supplicant), OAKMOSS_BOARD names the board in paths and hostnames,
# and PLATFORM_ZERO40 / PLATFORM_ZERO28 where the hardware differs (the pad,
# touch, Wi-Fi chip, panel; src/platform_brick.c).
ifeq ($(PLATFORM),zero40)
# Zero 40 (plorpos-auv): 480x800 portrait panel, touch, XR829.
CFLAGS += -DPLATFORM_OAKMOSS -DPLATFORM_ZERO40 -DOAKMOSS_BOARD='"zero40"'
endif
ifeq ($(PLATFORM),zero28)
# Zero 28 (plorpos-08c): 640x480 landscape (G2D-rotated panel), two sticks,
# R3, no touch, RTL8189ES, no Bluetooth.
CFLAGS += -DPLATFORM_OAKMOSS -DPLATFORM_ZERO28 -DOAKMOSS_BOARD='"zero28"'
endif
ifneq ($(filter brick zero40 zero28,$(PLATFORM)),)
# Muse lets the codec go while nothing plays, or the speaker hisses
# (src/muse/muse.c, MUSE_HANDOVER_CODEC).
MUSE_DEFS := -DMUSE_HANDOVER -DMUSE_HANDOVER_CODEC
endif
ifeq ($(PLATFORM),h700)
# Anbernic H700 on BaseOS (plorpos-7ny), NOT "on ROCKNIX": bt.c, btvol.c and
# wifi.c keep their host stubs until it has radio code of its own (.5, v2).
CFLAGS += -DPLATFORM_H700
# One opener at a time on its codec, so Muse takes it only to play
# (src/muse/muse.c, MUSE_HANDOVER).
MUSE_DEFS := -DMUSE_HANDOVER
endif
ifeq ($(PLATFORM),rotate)
# Anbernic RG Rotate on Armbian (plorpos-3yv): the H700's branches all fit a
# Linux handheld that is not a Brick, so it takes them, and PLATFORM_ROTATE
# where it differs (src/platform_rotate.c says which). Its sound is PipeWire's,
# as on the GKD (PLAT_PIPEWIRE in platform.h), so Muse keeps the codec open
# like the GKD's: no MUSE_HANDOVER.
CFLAGS += -DPLATFORM_H700 -DPLATFORM_ROTATE
# Debian's SDL_config.h includes <SDL2/_real_SDL_config.h>. -idirafter, so
# trixie's own libc headers in the sysroot never shadow the toolchain's.
CFLAGS += -idirafter $(SYSROOT)/usr/include
endif
ifeq ($(PLATFORM),miyoo)
# Miyoo Mini Flip on its stock firmware (plorpos-f1p): the H700's branches,
# as the Rotate takes them, and PLATFORM_MIYOO where it differs
# (src/platform_miyoo.c). One opener at a time on its sound (MI_AO), so Muse
# takes it only to play, as on the H700.
CFLAGS += -DPLATFORM_H700 -DPLATFORM_MIYOO
# Its MI_AO is owned by the resident diatom, so Muse plays into diatom's music
# socket rather than ALSA (src/muse/pcm.c, plorpos-f1p.9).
MUSE_DEFS := -DMUSE_HANDOVER -DMUSE_PCM_DIATOM
endif
# --allow-shlib-undefined: the device's SDL2_ttf pulls FT_* out of freetype,
# and SDL2/SDL2_image reach for more of the firmware besides. Those resolve on
# the device at runtime, where they exist. The flag permits undefined symbols
# in SHARED LIBRARIES only - anything THIS code calls and cannot find is still
# a link error, which is what makes the link a real check that TortOS uses no
# SDL function the shipped libraries lack.
LDFLAGS := -L$(SYSROOT)/usr/lib -Wl,-rpath-link,$(SYSROOT)/usr/lib \
           -Wl,--allow-shlib-undefined
LDLIBS := -lSDL2 -lSDL2_image -lSDL2_ttf -lm -ldl -lpthread
ifneq ($(filter gkd rgds gkdb rotate,$(PLATFORM)),)
# The volume worker (platform_gkd.c, platform_rotate.c). glibc 2.31 here still has it apart from
# libc; the device's 2.40 keeps libpthread.so.0 as a stub, so it resolves.
LDLIBS += -lpthread
endif

# The ScreenScraper developer pair, from the environment into a GENERATED
# HEADER rather than onto the compile line.
#
# -DSS_DEVPASS='"..."' would work and would put the password in an argument
# make echoes on every build, into the terminal and into any log the build is
# piped to. The header goes under $(BUILD), which is gitignored, is written
# with a 077 umask, and is replaced only when its contents change so an
# unchanged environment does not force a relink.
#
# AN UNSET ENVIRONMENT IS A SUPPORTED BUILD. Both come out empty, ss_have_dev()
# is false, and the launcher scrapes from libretro alone - so a stranger
# cloning this repository gets a launcher that works. The credentials are never
# committed; see BACKLOG 31 for why that is the whole of the protection and
# what it does not buy.
CREDS := $(BUILD)/ss_creds.h
CFLAGS += -I$(BUILD)

TP_OUT := $(BUILD)/tp
TP_OPT := -O2 $(CPU)
include mk/third_party.mk
CFLAGS += $(TP_CFLAGS)

.PHONY: creds
creds:
	@mkdir -p $(BUILD)
	@umask 077; { \
	  echo '/* Generated by the build from the environment. Not in the'; \
	  echo '   repository, and not a secret from anyone holding the card:'; \
	  echo '   see BACKLOG 31. */'; \
	  printf '#define SS_DEVID   "%s"\n' "$$(printf '%s' "$$SS_DEVID"   | sed 's/[\\"]/\\\\&/g')"; \
	  printf '#define SS_DEVPASS "%s"\n' "$$(printf '%s' "$$SS_DEVPASS" | sed 's/[\\"]/\\\\&/g')"; \
	} > $(CREDS).new
	@cmp -s $(CREDS).new $(CREDS) 2>/dev/null || mv -f $(CREDS).new $(CREDS)
	@rm -f $(CREDS).new

$(BUILD)/tortos.elf: $(SRC) $(CREDS) $(wildcard src/*.h) src/video/session.h $(TP_OBJ)
	mkdir -p $(BUILD)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRC) $(TP_OBJ) $(LDLIBS)

# A libc-only helper with no SDL: setbright puts the panel at the configured
# brightness before the boot animation, while the launcher is still starting.
# Muse, the audio player's engine: a second binary, like setbright, and not
# part of tortos.elf - SRC above is src/*.c, which does not descend into
# src/muse/. Linked against the device's own FFmpeg 6.1 (mk/fetch-sysroot.sh
# puts the libraries and the matching headers in the sysroot); ALSA is reached
# with dlopen, so it needs no header and no -lasound.
#
# On the Brick it RUNS on the H700's build of the same 6.1, shipped in
# plorpOS/lib (mk/payload.sh): the firmware's has no TLS, and a podcast's
# https episode had to be downloaded before it played (plorpos-5eq.2). Found
# by an rpath beside muse - not LD_LIBRARY_PATH, which would hand the lean
# build to every port that wants the firmware's - and DT_RPATH (not RUNPATH),
# so the libraries find each other there too. The Zero 40 has the same five
# on its LD_LIBRARY_PATH (sd/oakmoss/launch.sh). The GKD on the BasedOS fork
# (gkdb) finds them by the same rpath: BasedOS has no FFmpeg.
ifneq ($(filter brick gkdb,$(PLATFORM)),)
MUSE_LDFLAGS := -Wl,--disable-new-dtags,-rpath,'$$ORIGIN/lib'
endif
MUSE_SRC := $(wildcard src/muse/*.c)
$(BUILD)/muse: $(MUSE_SRC) $(wildcard src/muse/*.h)
	mkdir -p $(BUILD)
	$(CC) -O2 $(CPU) -Wall -Wextra -Wno-unused-parameter -std=gnu11 \
	      -D_GNU_SOURCE $(MUSE_DEFS) -I$(SYSROOT)/usr/include $(LDFLAGS) $(MUSE_LDFLAGS) -o $@ $(MUSE_SRC) \
	      -lavformat -lavcodec -lavfilter -lswresample -lavutil -lpthread -ldl -lm

# The video player (plorpos-b94k.2): a program of its own, with libmpv and all
# under it linked in (mk/build-video-libs.sh) and the device's SDL2 and ALSA
# shared. It reads the pad with the launcher's own code, the device file's:
# every launcher source is compiled apart into an archive, the link takes the
# few it calls for, and --gc-sections drops the rest of those.
VIDEO := vendor/video/aarch64
# The libavcodec that can use the firmware's decoder (mk/cedardec.c), before the plain one.
VP_CEDAR := $(if $(filter brick,$(PLATFORM)),-L$(VIDEO)/lib/cedar)
VP_SRC := $(filter-out src/video/host.c,$(wildcard src/video/*.c))
VP_LIB := $(patsubst src/%.c,$(BUILD)/vp/%.o,$(filter-out src/main.c,$(SRC)))
VP_OBJ := $(patsubst src/%.c,$(BUILD)/vp/%.o,$(VP_SRC))
$(VP_OBJ): CFLAGS += -I$(VIDEO)/include
$(BUILD)/vp/%.o: src/%.c $(CREDS) $(wildcard src/*.h src/video/*.h) mk/cross.mk
	@mkdir -p $(@D)
	@$(CC) $(CFLAGS) -ffunction-sections -fdata-sections -c $< -o $@
$(BUILD)/plorpos-video: $(VP_OBJ) $(VP_LIB) $(VIDEO)/link.txt
	@grep -aq vd-lavc-thin $(VIDEO)/lib/libmpv.a || { \
		echo "$(VIDEO) is older than mk/mpv-thin.patch, and mpv ignores an option it lacks without a word;" \
		     "run: mk/build-video-libs.sh" >&2; exit 1; }
	@[ -z "$(VP_CEDAR)" ] || [ -f $(VIDEO)/lib/cedar/libavcodec.a ] || { \
		echo "$(VIDEO) is older than mk/cedardec.c; run: mk/build-video-libs.sh" >&2; exit 1; }
	@rm -f $(BUILD)/vp/launcher.a
	@$(patsubst %gcc,%ar,$(CC)) rcs $(BUILD)/vp/launcher.a $(VP_LIB)
	$(patsubst %gcc,%g++,$(CC)) -s -o $@ $(VP_OBJ) $(BUILD)/vp/launcher.a \
	      $(VP_CEDAR) $$(sed 's#@P@#$(VIDEO)#g' $(VIDEO)/link.txt) $(LDFLAGS) -lSDL2 -lm -ldl -lpthread \
	      -static-libstdc++ -static-libgcc -Wl,--gc-sections -Wl,--as-needed

# Talks to Muse by hand over ssh; the device's BusyBox nc has no -U.
$(BUILD)/musectl: tools/musectl.c
	mkdir -p $(BUILD)
	$(CC) -O2 $(CPU) -Wall -Wextra -std=gnu11 -o $@ $<

# Registers a do-nothing media player with BlueZ so a headset's absolute
# volume is not dropped; see the file. libdbus by dlopen, like ALSA in Muse.
$(BUILD)/btplayer: tools/btplayer.c src/btlevel.h src/outgate.h
	mkdir -p $(BUILD)
	$(CC) -O2 $(CPU) -Wall -Wextra -std=gnu11 -o $@ $< -ldl

# Preloaded into native PICO-8 on the Brick (the firmware SDL has no sensors
# and PICO-8 asks for them) and the H700: quiet while Muse plays, and its
# sound follows the headset. See the file.
$(BUILD)/pico8sdl.so: tools/pico8sdl.c
	mkdir -p $(BUILD)
	$(CC) -O2 $(CPU) -Wall -Wextra -std=gnu11 -shared -fPIC -pthread \
		-o $@ $< -ldl

# Preloaded into the owner's pico8_dyn on the Miyoo Mini Flip: the screen,
# the buttons and the sound the card's offscreen-only SDL2 cannot give it.
# See the file. SDL from the sysroot, so it links against what runs.
$(BUILD)/flip-pico8.so: tools/flip-pico8.c
	mkdir -p $(BUILD)
	$(CC) -O2 $(CPU) -Wall -Wextra -std=gnu11 -shared -fPIC -pthread \
		-I$(SYSROOT)/usr/include/SDL2 -o $@ $< \
		-L$(SYSROOT)/usr/lib -lSDL2 -ldl

# Preloaded into PortMaster ports on the H700 (sd/h700/portmaster/pm-run.sh).
$(BUILD)/portcompat.so: tools/portcompat.c
	mkdir -p $(BUILD)
	$(CC) -O2 $(CPU) -Wall -Wextra -std=gnu11 -shared -fPIC \
		-o $@ $< -ldl

# Preloaded into ports on a turned panel (RG28XX): raw-GL frames drawn turned.
# Linked against GLES and EGL (stand-ins with their sonames: the blob is on
# the device) so gl4es, pointed at it, finds every other name through it.
$(BUILD)/glrot.so: tools/glrot.c
	mkdir -p $(BUILD)/glrot-stub
	echo | $(CC) -shared -x c - -o $(BUILD)/glrot-stub/libGLESv2.so -Wl,-soname,libGLESv2.so.2
	echo | $(CC) -shared -x c - -o $(BUILD)/glrot-stub/libEGL.so -Wl,-soname,libEGL.so.1
	$(CC) -O2 $(CPU) -Wall -Wextra -std=gnu11 -shared -fPIC \
		-o $@ $< -ldl -Wl,--no-as-needed -L$(BUILD)/glrot-stub -lGLESv2 -lEGL

$(BUILD)/setbright: tools/setbright.c
	mkdir -p $(BUILD)
	$(CC) -O2 $(CPU) -Wall -std=gnu11 -o $@ $<

# A libc-only probe, no SDL. It dlopens the device's own libsqlite3 rather than
# linking it, because there is no sqlite3.h on the device or in the sysroot.
$(BUILD)/storeprobe: tools/storeprobe.c
	mkdir -p $(BUILD)
	$(CC) -O2 $(CPU) -Wall -Wextra -std=gnu11 -o $@ $< -ldl
