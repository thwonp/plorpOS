# Miyoo Mini Flip cores and tools, built from pinned source

Every core the Flip ships, and its ssh server, is built here from pinned
upstream source with the Flip's glibc toolchain (`localhost/miyoo-toolchain`,
Debian buster armhf, glibc 2.28) - none is a third-party prebuilt
(plorpos-f1p.62.3). `cores.lock` lists each one's upstream, commit, tarball
sha256, flags, licence and the md5 of the stripped result; `mk/flip-verify.sh`
checks a release zip against it.

    sh mk/flip-cores/build-all.sh      # every core + dropbear, ~10 minutes

`build-<core>.sh` (helpers in `common.sh`) fetch GitHub archive tarballs of the
pinned commits once into
`~/projects/plorpos/context/work/plorpos-miyoo-mini-flip/dist-inputs/src/` (override
with `DL`), check their sha256, unpack under `build/flip-cores/src/`, apply our
patches (`patches/`, `../patches/`) and write stripped results to
`build/flip-cores/out/` (`out/bin/dropbearmulti` for ssh). `mk/miyoo-deploy.sh
package` and `cores` take them from there. Each script fails if the `.so` has
undefined unversioned symbols or needs glibc newer than 2.28. Builds are
reproducible (same md5 on a clean rerun).

Every core is upstream HEAD (re-pin with a newer commit, never an older one), and
each was gated against the community prebuilt it replaced: per-frame cost with
`lrbench` on the Flip and the launcher sweep (plorpos-f1p.62.3). Flags: by default
a CC wrapper appends `-marm -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard
-Ofast -mtune=cortex-a7` after each Makefile's own flags. Where HEAD was slower,
the script says what closes the gap: LTO plus profile-guided optimisation
(fceumm, fake08), as the RG Nano port's picoarch does.

PGO: `PGO=gen sh mk/flip-cores/build-<core>.sh` makes an instrumented core,
`mk/flip-cores/pgo-train.sh <core> FRAMES ROM...` runs it on the Flip with
`lrbench` (launcher stopped, 120 s cap per ROM) and pulls the `.gcda` files into
`pgo/<core>/` (the exact command is `pgo/<core>/TRAIN`). Builds use them whenever
that folder exists; retrain after changing the core's pin, patches or flags.
picodrive's Cyclone.s generator runs on the host (`g++`).

Notes:
- `fbneo`: three builds of one pin (`build-fbneo.sh`, `build-fbneo.sh cps12`,
  `build-fbneo.sh neogeo`) with `patches/fbneo-lazy-cpu-maps.patch`, or the core's
  40 MB of static tables keep it from loading. The CPS and Neo Geo builds are 8 MB
  against 50 and load a second sooner; a family build also writes `out/fbneo_<family>.sets`,
  and `sort -u` of the two is `sd/miyoo/fbneo-family.txt`, the launcher's set -> core
  map. Pinned at a836e52, not HEAD. FB Alpha 2012 and MAME 2000, the arcade cores
  before it, are in git history.
- `pcsx_rearmed`: `../patches/pcsx-rearmed-flip-tc.patch` (dynarec translation
  cache 16 MB -> 4 MB) and `HAVE_PHYSICAL_CDROM=0`, or dlopen fails on
  `dir_list_new`.
- `dropbear`: `patches/dropbear-keydir.patch` (with `-D`, the key folder ends
  the permission walk: the Flip's `/` is group-writable on a read-only rootfs).
- `snes9x2005_plus`: `USE_BLARGG_APU=1` (blargg's SNES_SPC sound). Replaced snes9x2010
  as the SNES core (plorpos-f1p.70): lighter per frame, so heavy games hold the panel
  lock. snes9x2010's recipe, buffer patch and PGO profile are in git history.
- `fake08`: plorpOS's save state / rewind fixes (`../patches/fake08-states.patch`,
  `fake08-bound-lua.patch`, never merged upstream), `fake08-load.patch`,
  `fake08-stderr.patch`, `fake08-cartdata.patch`, cheats (`fake08-cheats.patch`), `fake08-env.patch`,
  `fake08-fast-states.patch` and `fake08-sin.patch`.
- `fceumm`: `HAVE_HDPACK=0`, as on the RG Nano.
- `race` (both Neo Geo Pockets) ships the DrZ80 (ARM asm Z80) build.
- `mednafen_ngp` (Beetle NeoPop): not in systems.cfg; the per-game alternative to RACE on the
  shelf Core row (`FLIP_ALT_CORES` in `mk/miyoo-deploy.sh` ships it).
- `mednafen_supafaust` (Supafaust): the same, beside snes9x2005_plus. `-O2`: it has an
  `#error` for `-Ofast`. Its renderer is always the multi-threaded one (`retro_load_game`
  sets it, whatever `supafaust_renderer` says), so it uses both cores: about 1.4-1.7 of
  them in `lrbench`, and ~18 MB more RAM than snes9x2005_plus.
- `pico8_native` (`build-pico8_native.sh`): runs the owner's own `pico8_dyn` in Diatom. One build gives the core and
  its shim, `pico8_native_shim32.so`; each has its line in `cores.lock`. The pin is the commit in the `pico8_native`
  line: change it there, build, and put the two md5s the build prints in both lines. A git clone, not a tarball;
  `P8N_SRC` (a path or URL) and `P8N_PIN` build another. `-O2`, as `-Ofast` would change PICO-8's float mode. The
  64-bit ports have a pin of their own, in `mk/build-pico8-native-core.sh`.
- Patches are applied with `git apply --directory=...` from the repo root: a
  plain `git apply` inside this repo's `build/` silently skips every file.
- `build-curl.sh` (static curl + Mbed TLS, `plorpOS/curl`) is separate.
