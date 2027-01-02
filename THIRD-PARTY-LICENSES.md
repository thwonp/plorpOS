# Third-party notices

plorpOS (working name) itself - everything under `src/`, `tools/`, `mk/`, and
the configs, scripts and generated art written for this project - is licensed
**MIT** (`LICENSE`), except the NextUI-derived parts listed in `NOTICE`, which
keep NextUI's **PolyForm Noncommercial 1.0.0** (`LICENSES/`). It is a fork of
Eric Reinsmidt's TortOS, also MIT.

A built plorpOS card (`out/sd/`, `out/gkd/`, `out/h700/`) also redistributes third-party software that
keeps its own license. This file lists those components and their terms, and is
copied onto the card as `plorpOS/THIRD-PARTY-LICENSES.md` by `mk/payload.sh`.

---

## diatom (the in-game libretro host)

- **Origin:** an independent frontend, built in its own repository and shipped
  as `plorpOS/diatom`. This fork's copy: https://github.com/thwonp/diatom
  (upstream: https://github.com/ericreinsmidt/diatom)
- **License:** **MIT**, like plorpOS, except its NextUI-derived parts
  (fast-forward, rewind and the hotkeys), which are PolyForm Noncommercial
  1.0.0 - its `NOTICE` lists them. Its vendored `libretro.h` and `rcheevos`
  stay MIT, `lz4` BSD-2-Clause and `stb_image_write` (the screenshot PNG
  encoder) public domain or MIT, under their own notices.
- plorpOS's launcher runs it as a resident process and talks to it over a Unix
  socket; it does not link against it. Diatom ships no cores of its own.

## No third-party launcher components

plorpOS ships no launcher, emulator or settings library from another project.
Volume and brightness are plorpOS's own code against the device's ALSA control
and display-engine interfaces, and the toolchain is a stock Debian
cross-compiler pinned by digest (`mk/toolchain.Dockerfile`).

On the TrimUI devices the SDL2 libraries plorpOS links against are the device's
own, in `/usr/trimui/lib`, and are not redistributed on the card. The H700 card
carries its own; see Runtime libraries.

---

## libretro cores (`vendor/cores/`, shipped as `plorpOS/cores/`)

| Core | System | License |
|------|--------|---------|
| `fceumm_libretro.so` | NES | GPL-2.0-or-later |
| `mednafen_pce_fast_libretro.so` | TurboGrafx-16 / PC Engine | GPL-2.0-or-later (Mednafen-derived) |
| `mgba_libretro.so` | Game Boy, Game Boy Color, Game Boy Advance | MPL-2.0 |
| `snes9x2010_libretro.so` | SNES | **Non-commercial** |
| `picodrive_libretro.so` | Genesis, 32X, Sega CD, Master System, Game Gear | **Non-commercial** (PicoDrive's own MAME-style license) |
| `mednafen_ngp_libretro.so` | Neo Geo Pocket, Neo Geo Pocket Color | GPL-2.0 (Beetle NeoPop, Mednafen-derived) |
| `pcsx_rearmed_libretro.so` | PlayStation | GPL-2.0 (built from libretro/pcsx_rearmed source, `mk/build-pcsx-rearmed.sh`) |
| `fake08_libretro.so` | PICO-8 | MIT, with components under their own terms (Lua MIT, Zepto 8 WTFPL 2, LodePNG custom, an oval routine CC BY-SA 3.0, others); full text in `LICENSE-fake08.md` (built from jtothebell/fake-08 source with eight patches of ours, `mk/build-fake08.sh`; the patches are MIT) |
| `fbneo_libretro.so` | Arcade, Neo Geo | **Non-commercial**, FBNeo's own license plus MAME's; full text in `LICENSE-FBNeo.txt` (built from libretro/FBNeo source with the patches in `mk/build-fbneo.sh`) |
| `dsperate_libretro.so` | Nintendo DS | GPL-3.0 (DSperate, https://github.com/beebono/DSperate, in our libretro wrapper https://github.com/thwonp/dsperate-lr, pinned in `mk/build-dsperate-brick.sh`, v4.6.0-lr.1 with cheats connected in the wrapper, the one build every port ships; the frame skip (`dsperate_frameskip`) is nelynes's slotPlus design, https://github.com/nelynes/slotPlus, `cores/dsperate/wrapper-0001-frameskip.patch`, folded into the wrapper) |

Every card ships all of them, with `LICENSE-fake08.md` and `LICENSE-FBNeo.txt`
beside them.

**snes9x2010, picodrive and fbneo carry a non-commercial restriction.** They are not open source
under either the OSI or FSF definition and they restrict commercial
redistribution outright, which constrains what a card carrying them may be
sold as - hobby redistribution is what every firmware shipping them relies
on. The reasoning is worked through in diatom's ADR-0023. FBNeo's license also
requires its full text on the card, verbatim (`LICENSE-FBNeo.txt`), and its
source changes published (`mk/patches/fbneo-*.patch`). A card built
without SNES, the Sega systems, Arcade and Neo Geo carries no such restriction.

Core source: the libretro organization and each core's upstream repository
(https://github.com/libretro).

---

## pico8-native-libretro (`pico8_native_libretro.so`, `pico8_native_shim64.so`, `vendor/cores-brick/`; the Flip's, with `pico8_native_shim32.so`, in its own core set; not on the RG Nano)

A libretro core, loaded by Diatom and never linked into the launcher, that runs the user's own copy of PICO-8; its shim is
preloaded into that program. **MIT**, copyright Thwonp, https://github.com/thwonp/pico8-native-libretro, at the
commit `mk/build-pico8-native-core.sh` names (the Flip's: `mk/flip-cores/cores.lock`). The licence text is `LICENSE`'s,
which names the same holder. PICO-8 is Lexaloffle Games' and is not part of plorpOS: nothing of it ships.

PICO-8 runs there on its own SDL2 (`plorpOS/pico8/libSDL2-2.0.so.0`): SDL 2.32.10, unmodified, built by
`mk/build-pico8-sdl2.sh` with the dummy drivers and the software renderer only. **zlib licence**, `LICENSE.SDL2.txt` beside it. On the Flip it runs on the SDL2 the launcher uses, in `plorpOS/lib/`.

## Gambatte (`gambatte_libretro.so`, `vendor/cores-brick/`; the Flip's in its own core set)

A libretro core, loaded by Diatom and never linked into the launcher: Gambatte by Sindre Aamås and contributors,
**GPL-2.0-only**, as libretro's https://github.com/libretro/gambatte-libretro at commit
77f2567d718b8973d02caa2daa8dce4953faf811, unmodified, built by `mk/build-gambatte-core.sh` (aarch64 ports) and
`mk/flip-cores/build-gambatte.sh` (the Flip). The Game Boy and Game Boy Color shelves' default core (plorpos-ssa). The
source is at that commit.

## arqGBA, formerly armGBA (`armgba_libretro.so`, `vendor/cores-brick/`)

A libretro core, loaded by Diatom and never linked into the launcher: arqGBA, https://github.com/Arqulation/arqGBA
(armGBA renamed; https://github.com/MagnominusGit/armGBA redirects there), release v2.4 (tag v2.4, commit
57068b11427f6853af44c013e96106e15f68880c), upstream's own aarch64 build (`arq_gba_libretro.so`), unmodified, installed
under the old file name and hash-pinned by `mk/fetch-armgba-core.sh`. **GPL-2.0** (the repository's licence, and
upstream's `arq_gba_libretro.info`: `license = "GPLv2"`). The Game Boy Advance shelf's default core (plorpos-9i7,
plorpos-lxzb.1), and a choice on the Game Boy and Color shelves (plorpos-ov4a). The source is at that tag.

## arqSNES (`arq_snes_libretro.so`, `vendor/cores-brick/`, every device but the Miyoo Flip)

A libretro core, loaded by Diatom and never linked into the launcher: arqSNES, https://github.com/Arqulation/arqSNES,
release v1.2 (tag v1.2, commit 2286005f07b32b646b6a21c8f9018ebb21351452), upstream's own aarch64 build, unmodified and
hash-pinned by `mk/fetch-arqsnes-core.sh`. **GPL-2.0** (the repository's licence, and upstream's
`arq_snes_libretro.info`: `license = "GPLv2"`). The SNES shelf's second core, chosen per game in the Core
row (plorpos-lxzb.2, plorpos-lxzb.2.1). The source is at that tag.

## arqN64 (`arq_n64_libretro.so`, `vendor/cores-brick/`, every device but the Miyoo Mini Flip and RG Nano)

A Nintendo 64 libretro core, loaded by Diatom and never linked into the launcher: arqN64, https://github.com/Arqulation/arqN64,
release v1.14 (commit e6529f07dc62dd588e56c6be047f4dee5ac95e34) with its Arqulators submodule
(https://github.com/Arqulation/Arqulators, commit 140c3fd5f436ad69dac610edf258242c87191f1d), built by
`mk/build-arqn64-core.sh` with seven changes of ours, applied as the patches
`mk/patches/arqn64-powervr-draw-frag.patch` and `mk/patches/arqulators-gl-powervr-first-link.patch` (PowerVR fixes),
`mk/patches/arqn64-cache-userdata.patch` (the compiled-program cache goes to the device's `.userdata/`, not `Bios/`),
`mk/patches/arqn64-boot-blank.patch` (a screen blanked at the start is black, not noise),
`mk/patches/arqn64-powervr-k4-k5.patch` (full speed on PowerVR), and
`mk/patches/arqulators-gl-host-programs.patch` with `mk/patches/arqn64-shader-packs.patch` (ready-made GPU programs per game);
all GPL-2.0-or-later like the code they change. **GPL-2.0-or-later** (its source files' SPDX lines; `arq_n64_libretro.info`:
`license = "GPLv2+"`); every card with the Nintendo 64 shelf ships the repository's LICENSE, the GPL-2.0 text, as
`LICENSE-arqn64.txt`. Bundled code keeps its own licence, as its README's Credits list: mupen64plus-rsp-hle
(GPL-2.0-or-later), ares (ISC), zlib (zlib licence), and paraLLEl-RDP's rasterization, dither and texture sampling
(MIT):

> Copyright (c) 2020 Themaister
>
> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
> documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
> rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
> permit persons to whom the Software is furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or substantial portions of
> the Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
> WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
> COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
> OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

The Nintendo 64 shelf's core (plorpos-0spp.12.1.3.1). The source is at that tag plus those four patches.

## PokeDaisy for Game Boy and Game Boy Color (`pokedaisy_gbc_libretro.so`, `vendor/cores-brick/`)

A libretro core, loaded by Diatom and never linked into the launcher: PokeDaisy,
https://github.com/lidor30/pokedaisy, by Lidor Itzhari, **GPL-3.0**, as our fork
https://gitlab.com/thwonp/pokedaisy-lr (its `libretro/` core, plus our commits,
GPL-3.0 like the code they change) over mGBA's own libretro core (MPL-2.0) at the
commit the fork pins, built by `mk/build-pokedaisy-gbc-core.sh`. The Game Boy and Color shelves' Core row offers it per game.

## PokeDaisy for Game Boy Advance, over arqGBA (`pokedaisy_gba_libretro.so`, `vendor/cores-brick/`)

A libretro core, loaded by Diatom and never linked into the launcher: the same PokeDaisy fork
(https://gitlab.com/thwonp/pokedaisy-lr, its `libretro/armgba/` core, **GPL-3.0**) with the Game Boy Advance run by
arqGBA v2.5 (https://github.com/Arqulation/arqGBA, 17e84e8; **GPL-2.0-or-later**, with MPL-2.0 files where it follows mGBA's
code) and its Arqulators submodule (GPL-2.0-or-later, parts under their own licences), and zlib (zlib License), at the commits
the fork pins, built by `mk/build-pokedaisy-gba-core.sh`. arqGBA's Game Boy side is NOT built into it. The Game Boy Advance
shelf's Core row offers it per game as "PokeDaisy"; the Game Boy and Color shelves keep `pokedaisy_gbc` above.

## PokeDaisy DS (`pokedaisy_ds_libretro.so`, `vendor/cores-brick/`)

A libretro core, loaded by Diatom and never linked into the launcher: the same PokeDaisy fork
(https://gitlab.com/thwonp/pokedaisy-lr, its `linux/libretro-ds/` core, **GPL-3.0**) over DSperate
(https://github.com/beebono/DSperate, GPL-3.0) in our libretro wrapper https://github.com/thwonp/dsperate-lr,
at the commits the fork pins, built by `mk/build-pokedaisy-ds-core.sh`. The DS shelf's Core row offers it per game.

## arqATR (`arq_atr_libretro.so`, `vendor/cores-brick/`; the Flip's in its own core set; every device but the RG Nano)

A libretro core for Atari's consoles, loaded by Diatom and never linked into the launcher: arqATR,
https://github.com/Arqulation/arqATR, release v1.6 (tag v1.6, commit bc4bdd44b6f04f1e4641f825d354ad6c6fd67211, its `arqulators`
submodule https://github.com/Arqulation/Arqulators at 35f32b23e4f87a937cf5c73b445849096279997d), built by `mk/build-arqatr-core.sh`
(aarch64 ports) and `mk/flip-cores/build-arq_atr.sh` (the Flip) with four patches, `mk/patches/arqatr-zip-name.patch` (a zipped
2600 game starts, and the 2600's folder is believed), `mk/patches/arqatr-7800-ram.patch` (the cartridge RAM old headers
leave out), `mk/patches/arqatr-tv-type.patch` (a PAL 2600 game is told before it starts) and
`mk/patches/arqatr-damaged-files.patch` (damaged games and states), GPL-2.0-or-later as the core.
**GPL-2.0-or-later**: its README says so and its `LICENSE` is the GPL-2.0 text, which every card with an Atari shelf ships as
`LICENSE-arqatr.txt`, followed by the notices of Avery Lee's AltirraOS and Altirra BASIC, built in and all-permissive. zlib, built in, is under the zlib licence. The Atari 2600 and Atari 7800 shelves' core
(plorpos-lxzb.3.2). The source is at those commits plus the four patches.

## Yabanjin (`yabanjin_libretro.so`, `vendor/cores-brick/`, every device but the Miyoo Flip and RG Nano)

A Sega Saturn libretro core, loaded by Diatom and never linked into the launcher: Yabanjin, https://github.com/PitiBatou/yabanjin,
release v0.7.0 (tag v0.7.0, commit 29de5c8ba1a323a6d8992e70cf6a2d7b9ee06ec2), a fork of Yabause / Yabadabadoo. Built from that
tag by `mk/build-yabanjin-core.sh` with one build change: the Makefile's `arcs` target tuned `-mcpu=cortex-a53` instead of
`-mcpu=cortex-a55`, and optimised with a GCC profile trained on our device (`mk/pgo/yabanjin.tgz`, data about
how the code ran, not code). **GPL-2.0-or-later.** The repository has no top-level LICENSE file; its README (at that commit, section
"License") states:

> Yabanjin is free software, licensed under the GNU General Public License version 2 or (at your
> option) any later version, like Yabause. See `yabause/COPYING`.

`yabause/COPYING` at that tag is the GPL-2.0 text; every card with the Saturn shelf ships it as
`LICENSE-yabanjin.txt`. Bundled code keeps its own licence, as the README lists and the
repository's `THIRD-PARTY-NOTICES.txt` collects: libchdr (with miniz, Zstandard, the LZMA SDK and dr_flac), Musashi,
JUnzip, libretro-common; the ST-V support follows Mednafen's (GPL-2.0-or-later). The Saturn shelf's core
(plorpos-0spp.15, plorpos-0spp.16). The source is at that tag.

## Flycastrophe (`flycastrophe_libretro.so`, `vendor/cores-brick/`, every device but the Miyoo Mini Flip and RG Nano)

A Sega Dreamcast libretro core, loaded by Diatom and never linked into the launcher: Flycastrophe,
https://github.com/Helaas/Flycastrophe, main of 2026-12-20 (commit 9ad3d78639d608779a94e90aae7d337e375525c1, after 0.4.0, no tag), Flycast's libretro
core (https://github.com/flyinghead/flycast) with Deadcast's speed changes. Built from that commit by
`mk/build-flycastrophe-core.sh` with five patches (`mk/patches/flycastrophe-one-port.patch`: the memory card attaches when the
frontend sets only the first controller port; `mk/patches/flycastrophe-cache-userdata.patch`: the code cache goes to the
device's `.userdata/`, not `Saves/`; `mk/patches/flycastrophe-powervr-uploads.patch`: new textures no longer make a frame
late on PowerVR; `mk/patches/flycastrophe-flat-as-smooth.patch`: flat polygons use the smooth ones' shader on PowerVR;
`mk/patches/flycastrophe-vmu-flush.patch`: a memory card write reaches its file at once) (`-O2 -mcpu=cortex-a53`, GLES, no Vulkan; the version string set from the commit, since the
build image has no git). **GPL-2.0.** Its README (section "Credits and licence"): "Flycastrophe is GPL-2.0, like Flycast:
see LICENSE." Every card with the Dreamcast shelf ships that LICENSE as `LICENSE-flycastrophe.txt`. Bundled code keeps
its own licence (libchdr with zlib and Zstandard, xxHash, glm, nowide and the rest of Flycast's `core/deps`).
The Dreamcast shelf's core (plorpos-0spp.11, plorpos-0spp.23). The source is at that commit plus those five patches.

## PPSSPP (`ppsspp_libretro.so`, `vendor/cores-brick/`; its assets as `Bios/PPSSPP`; H700, Brick family, Rotate, GKD, RG DS)

A PSP libretro core, loaded by Diatom and never linked into the launcher: PPSSPP, https://github.com/hrydgard/ppsspp,
release v2.0.2 (tag v2.0.2, commit facf1f401c5fe1cf56c66463352c80ec1f2f7419), built from that tag by
`mk/build-ppsspp-core.sh` with six patches (`mk/patches/ppsspp-context-destroy.patch`: a null check in the libretro
port's `context_destroy`; `mk/patches/ppsspp-paths.patch`: the firmware goes to `Bios/PPSSPP/NAND` and the shader cache to
`.userdata/`, off the memory stick; `mk/patches/ppsspp-no-empty-dirs.patch`: no empty folders in `Saves/PSP`;
`mk/patches/ppsspp-memory-when-booted.patch`: the PSP's RAM is not handed out while it is still being set up;
`mk/patches/ppsspp-scale-below-native.patch`: drawing at 0.75 or 0.5 of the PSP's size), all GPL-2.0-or-later. **GPL-2.0-or-later**: the source headers say "version 2.0 or later versions", the README
"GPL 2.0 (and later)". Its `LICENSE.TXT` (the GPL-2.0 text, after the PSPSDK's BSD-style notice) ships on every card
with the PSP shelf as `LICENSE-ppsspp.txt`. Bundled code built into the core keeps its own licence, as the repository's
`ext/` folders state: FFmpeg's decoders (LGPL-2.1-or-later), glslang, SPIRV-Cross, libchdr, Zstandard, zlib, libpng,
libzip, libdeflate, Snappy, xxHash, the LZMA SDK, rcheevos, Lua, basis_universal, CityHash, pugixml, armips, SFMT,
xBRZ (GPL, per its header), udis86, cpu_features, Vulkan Memory Allocator, gason, kirk-engine, aemu_postoffice. `Bios/PPSSPP` is the
repository's `assets/` folder at that tag without its web debugger: fonts, flash0, `compat.ini`, the system dialogs'
atlases and translations, all PPSSPP's own distribution. The PSP shelf's core (plorpos-0spp.20, plorpos-0spp.24). The
source is at that tag plus those six patches. `mk/patches/ppsspp-limit-30fps.patch` (the 30 fps limit, and its list of games in
`compat.ini`) is jokubasver's work, from https://github.com/lcdyk0517/3326_cores_builds/pull/5: GPL-2.0-or-later, as PPSSPP.

---

## Runtime libraries

None are redistributed. Measured 2026-08-26, the cores need only
`libc`, `libm`, `librt`, `libstdc++`, `libgcc_s` and `ld-linux`, and the
launcher needs those plus `libSDL2`, `libSDL2_image` and `libSDL2_ttf` - every
one of which ships in the device's own firmware. The eight compression and
codec libraries TortOS once carried were a previous emulator's dependencies and
left with it.

### Anbernic H700 on BaseOS (`plorpOS/lib/` on the H700 card; FFmpeg on the Zero 40's and Zero 28's too)

BaseOS has no aarch64 SDL2 and no FFmpeg, so the H700 card carries both,
built from upstream source by `mk/fetch-h700-sysroot.sh` (tarball URLs and
SHA-256 pins are in the script, as is every configure option):

| Library | Version | License |
|---|---|---|
| SDL2 (`libSDL2-2.0.so.0`) | 2.30.8 + `mk/patches/sdl2-h700.patch` | zlib (the patch too) |
| SDL2_image (`libSDL2_image-2.0.so.0`) | 2.6.3, stb_image backend | zlib; stb_image public domain / MIT |
| SDL2_ttf (`libSDL2_ttf-2.0.so.0`) | 2.20.2, vendored FreeType | zlib; FreeType under the FreeType License (FTL) |
| FFmpeg (`libavformat.so.60`, `libavcodec.so.60`, `libavfilter.so.9`, `libswresample.so.4`, `libavutil.so.58`) | 6.1, unmodified | LGPL 3 or later |
| Mbed TLS, statically inside `libavformat.so.60` (https for podcasts) | 3.6.2, TLS 1.3 switched off in its config | Apache-2.0 (dual-licensed Apache-2.0 OR GPL-2.0-or-later; used under Apache-2.0) |

FFmpeg is built with `--enable-version3 --enable-mbedtls` and nothing GPL or
nonfree - the build fails unless configure reports "License: LGPL version 3 or
later" - with only the demuxers, decoders, parsers and filters Muse uses, and
the file, http, https and tls protocols (podcast episodes stream over https,
plorpos-7ni.1). LGPL 3 applies to this component only; plorpOS stays MIT. It
is linked dynamically, so any of the five libraries can be replaced with
another build of the same sonames. The corresponding source is the unmodified
release tarballs, https://ffmpeg.org/releases/ffmpeg-6.1.tar.gz (SHA-256
`938dd778baa04d353163ca5cb06c909c918850055f549205b29b1224e45a5316`) and
https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.2/mbedtls-3.6.2.tar.bz2
(SHA-256 `8b54fb9bcf4d5a7078028e0520acddefb7900b3e66fec7f7175bb5b7d85ccdca`),
and the script above rebuilds the shipped libraries from them. The licence
texts ship on the card beside them in `plorpOS/lib/`: `COPYING.LGPLv3`,
`COPYING.GPLv3` (which the LGPL 3 builds on) and `LICENSE.mbedtls`.

The MagicX Zero 40's and Zero 28's cards carry the same five FFmpeg libraries, copied from
this build, in their own `plorpOS/lib/` with the same licence texts: oakMOSS has
no FFmpeg for Muse either. Its SDL2 is oakMOSS's own.

The TrimUI Brick's card carries them too, the same way: the firmware's own
FFmpeg has no TLS, and Muse needs it to stream podcast episodes.

The Miyoo Mini Flip's card carries the same FFmpeg 6.1 and Mbed TLS 3.6.2,
built the same way for 32-bit ARM by `mk/fetch-miyoo-sysroot.sh`, with the
same three licence texts in its `plorpOS/lib/`.

### The video player (`plorpOS/plorpos-video`, every port but the Miyoo Mini Flip and the RG Nano)

A program of its own, plorpOS's MIT source (`src/video/`, and the launcher's
pad code) linked **statically** with these, each the upstream
release (URLs, SHA-256 pins and every option are in `mk/build-video-libs.sh`):

| Library | Version | License |
|---|---|---|
| FFmpeg (libavformat, libavcodec, libavfilter, libswresample, libswscale, libavutil) | 8.1.4 | LGPL 3 or later |
| mpv (libmpv, built with `-Dgpl=false`; one number in `player/loadfile.c` changed, see `mk/build-video-libs.sh`, and one option added to `video/decode/vd_lavc.c`, `mk/mpv-thin.patch`) | 0.42.0 | LGPL 2.1 or later |
| libplacebo | 7.387.0 | LGPL 2.1 or later |
| FriBidi | 1.0.16 | LGPL 2.1 or later |
| libass | 0.17.5 | ISC |
| HarfBuzz | 10.4.0 | Old MIT |
| FreeType | 2.13.3 | FreeType License (FTL) |
| dav1d | 1.5.5 | BSD 2-Clause |
| Mbed TLS (with its bundled p256-m and Everest) | 3.6.8 | Apache-2.0 (dual-licensed Apache-2.0 OR GPL-2.0-or-later; used under Apache-2.0) |
| zlib | 1.3.1 | zlib |
| fast_float (headers, in libplacebo) | 8.0.2 | MIT (of MIT, Apache-2.0 or Boost) |

Vulkan-Headers 1.4.309 (Apache-2.0 or MIT) is needed to compile libplacebo;
its Vulkan support is off. SDL2, ALSA and the C library are the device's, shared.

FFmpeg is configured with `--enable-version3 --enable-mbedtls` and nothing GPL
or nonfree, and the build fails unless it reports "LGPL version 3 or later". The
LGPL applies to those four components; plorpOS stays MIT. On the Brick and
Brick Pro its libavcodec has one file more, `mk/cedardec.c` (LGPL 2.1 or later,
ours): it loads the video decoder in TrimUI's firmware (Allwinner's CedarC,
closed, `/usr/lib/libvdecoder.so` and what it needs) while a film plays. plorpOS
ships nothing of that decoder. Portions of this
software are copyright The FreeType Project (www.freetype.org).

**Relinking.** The LGPL gives you the right to run this program with your own
build of those libraries. Being linked statically, it takes everything needed
to link it again, and all of it is public: the program's source and build
files are this repository at the release's tag, and the libraries' source is the
pinned tarballs. Change a library (its source, or the pin) and run
`mk/build-video-libs.sh`, then `make PLATFORM=<port>`; put the new
`plorpos-video` in place of the one in `plorpOS/`. Nothing on the device checks
it. The licence texts are on the card in `plorpOS/LICENSES/video/`.

### Ports on the Brick (`plorpOS/brick/portmaster/`)

PortMaster (MIT), CPython 3.12.16 (PSF License, python-build-standalone), and
Bash 5.2.015 (GPL 3 or later, robxu9/bash-static) are redistributed unmodified.
`mk/build-pmtools-brick.sh` pins their downloads; Python includes its licence
in the tools image. Bash source is the upstream 5.2.015 release and
the [bash-static build scripts](https://github.com/robxu9/bash-static/tree/5.2.015-1.2.3-2).
SDL2 and its image, font and mixer libraries come from the user's Brick
firmware and are not included in this tools image.

### Ports on the H700 (`plorpOS/lib32/`, `plorpOS/h700/portmaster/`)

PortMaster (MIT; the release zip, unpacked on first use) runs the ports on the
H700 with these, none of them modified:

| What | Version | License |
|---|---|---|
| SDL2 for 32-bit ARM (`plorpOS/lib32/libSDL2-2.0.so.0`), `mk/build-sdl2-armhf.sh` | 2.30.8 + `mk/patches/sdl2-h700.patch` | zlib |
| `pmtools.squashfs`: CPython (python-build-standalone) | 3.12.16 | PSF License |
| `pmtools.squashfs`: bash (robxu9/bash-static) | 5.2.015 | GPL 3 or later |
| `pmtools.squashfs`: SDL2_mixer for PortMaster's own GUI, `mk/build-sdl2mixer-h700.sh` (built-in decoders only: stb_vorbis, dr_flac, dr_mp3) | 2.8.0 | zlib (stb_vorbis, dr_libs: public domain or MIT-0; the licence is in `lib/licenses/SDL2_mixer`) |
| `pmtools.squashfs`: zip, libopenal, libvorbis, libvorbisfile, libvorbisenc, libogg, libmpg123, libsndio, libbsd, libmd | Debian bookworm arm64 packages | Info-ZIP, LGPL 2 or later, BSD, ISC and others; each package's `copyright` file is in `lib/licenses/` inside the squashfs |

`mk/build-pmtools-h700.sh` builds the squashfs from the pinned downloads, so
the corresponding source of the GPL and LGPL parts is the upstream releases and
Debian source packages named in it and in `lib/VERSIONS`. The squashfs is
loop-mounted read-only while a port runs, so any of the files can be replaced
by rebuilding it.

### Ports on the Zero 40 and Zero 28 (`plorpOS/zero40/portmaster/`, `plorpOS/zero28/portmaster/`)

PortMaster (MIT) runs the ports on the MagicX boards with these, none of them
modified except where said:

| What | Version | License |
|---|---|---|
| `pmtools.squashfs`: everything in the H700's (above), `mk/build-pmtools-h700.sh zero40` | as above | as above |
| `pmtools.squashfs`: SDL2_image (the H700 sysroot's, stb_image decoders) | 2.6.3 | zlib |
| `pmtools.squashfs`: libpng16, cairo, pixman, fontconfig, freetype, brotli, libpulse, libasyncns, libsystemd, libcap, liblzma, liblz4, libzstd, libtheora, libmodplug, libX11, libX11-xcb, libXau, libxcb, libxcb-render, libxcb-shm, libXdmcp, libXext, libXrender | Debian bookworm arm64 packages | MIT, BSD, LGPL 2.1 or later, FTL or GPL 2, public domain and others; each package's `copyright` file is in `lib/licenses/` |
| `pmtools.squashfs`: libjpeg-turbo8 | Ubuntu 22.04, 2.1.2-0ubuntu1 | IJG, BSD, zlib |
| `lib32.squashfs`: a 32-bit ARM userland - glibc, libstdc++, SDL2, OpenAL, ALSA, Mesa (llvmpipe) with LLVM, and what they link - `mk/build-lib32-zero40.sh` | Debian bookworm armhf packages, listed in `VERSIONS` | LGPL 2.1 or later (glibc, OpenAL, ALSA), GPL 3 with the runtime exception (libstdc++), MIT (Mesa), Apache 2.0 with LLVM exception (LLVM), zlib (SDL2) and others; each package's `copyright` file is in `share/doc/` |
| `lib32.squashfs`: `ld-linux-armhf.so.3` | glibc 2.36, its preload path changed from `/etc/ld.so.preload` to `/tmp/plorpos32.pre` | LGPL 2.1 or later |

The same applies: both images are built from pinned downloads and Debian or
Ubuntu packages, loop-mounted read-only while a port runs, and can be replaced
by rebuilding them.

---

### USB audio modules on the H700 (`plorpOS/h700/usb-audio/`)

- `snd-hwdep.ko`, `snd-usbmidi-lib.ko`, `snd-usb-audio.ko` - **Linux kernel** ALSA USB audio driver and
  its two helpers, from vanilla linux-4.9.170 (`sound/usb/`, `sound/core/hwdep*.c`, unmodified), built by
  this project as modules for the RG35XX H / RG35XX SP stock kernels, which lack them. **GPL-2.0**.
  Source: linux-4.9.170 from kernel.org; the build script and notes are in `sd/h700/usb-audio/`.

### USB Wi-Fi and Bluetooth modules on the H700 (`plorpOS/h700/usb-radio/`, `plorpOS/firmware/`)

Kernel modules for USB dongles, built by this project for the H700's BaseOS 4.9.170 kernel
(`mk/usb-modules/`). All **GPL-2.0**.

- `btusb.ko`, `btintel.ko`, `btbcm.ko`, `btrtl.ko`, `rt2x00lib.ko`, `rt2x00usb.ko`, `rt2800lib.ko`,
  `rt2800usb.ko`, `mt7601u.ko`, `ath.ko`, `ath9k_hw.ko`, `ath9k_common.ko`, `ath9k_htc.ko` - **Linux kernel**
  drivers from vanilla linux-4.9.170 (kernel.org), unmodified.
- `rtl8xxxu.ko` - https://github.com/lwfinger/rtl8xxxu at commit `b6411d673759740b5cf94f150937383dc2efeda6`,
  with this project's 4.9 backport (`mk/usb-modules/rtl8xxxu/`).
- `8821au.ko`, `8812au.ko`, `8821cu.ko`, `88x2bu.ko` - Realtek's drivers as kept by morrownr
  (https://github.com/morrownr/8821au-20210708, `8812au-20210820`, `8821cu-20210916`, `88x2bu-20210702`), at the
  commits pinned in `mk/usb-modules/build.sh`, unmodified. Their firmware is compiled into the modules.

`plorpOS/firmware/` holds unmodified firmware from linux-firmware (git.kernel.org) at commit
`45a6ea8a2bf17b5e02fb13c5e0e4ba975e21f5da`, redistributable under the licences beside it
(`plorpOS/firmware/licenses/`); `plorpOS/firmware/SOURCES.md` says which file is under which.

### Kernel modules on the Zero 40 and Zero 28 (`plorpOS/usb-audio/`, `plorpOS/usb-bt/`, `plorpOS/uinput.ko`, `plorpOS/zero40/portmaster/*.ko`)

**Linux kernel** drivers from the Allwinner A133 Tina SDK's linux-4.9.191 tree (the tree oakMOSS builds
its kernel from), unmodified except where said, built by this project as modules for oakMOSS's kernel, which lacks them.
**GPL-2.0**.

- `snd-hwdep.ko`, `snd-rawmidi.ko`, `snd-usbmidi-lib.ko`, `snd-usb-audio.ko` - ALSA USB audio, for USB DACs.
- `btusb.ko`, `btintel.ko`, `btbcm.ko`, `btrtl.ko` - USB Bluetooth adapters (Zero 28; `mk/build-zero28-btusb.sh`).
  The Realtek Bluetooth firmware beside them (`plorpOS/firmware/rtl_bt/`) is the H700's, from linux-firmware
  (see above).
- `uinput.ko` - user-space input, for a Bluetooth headset's buttons and the ports' keyboard (Zero 40).
- `loop.ko`, `squashfs_zlib.ko` - loop devices, and squashfs with zlib under a file system name of its own (the only
  change; the script holds it), for PortMaster's runtimes (Zero 40; `mk/build-zero40-loop.sh`). Sources:
  `drivers/block/loop.[ch]` and `fs/squashfs/` of `lichee/linux-4.9` in MagicX's SDK archive
  `mplus_a133_tina_v1.0.tar.gz`; the script pins their sha256, the kernel config's and the modules'.

### Mesa on the RG Rotate (`plorpOS/rotate/mesa/`, `plorpOS/rotate/portsmesa.tar.xz` in the update zip)

The Rotate's graphics driver stack (Panfrost). Mesa is **MIT**; Debian's `copyright` file in each package (installed to
`/usr/share/doc/<package>/copyright`) lists the few parts under other permissive licences, and the source is Debian's
`mesa` source package and upstream https://gitlab.freedesktop.org/mesa/mesa (plorpos-0spp.11.4.1).

| What | Version | Notes |
|---|---|---|
| `plorpOS/rotate/mesa/*.deb`: libegl-mesa0, libgbm1, libgl1-mesa-dri, libglx-mesa0, mesa-libgallium (arm64 and armhf) | 26.1.6-1~bpo13+1 | Debian trixie-backports packages, unmodified, pinned by `sd/rotate/mesa/SHA256SUMS`; fetched by `mk/fetch-vendor.sh`; installed once by `sd/rotate/session.sh` |
| `portsmesa.tar.xz`: the ports' own Mesa (`/usr/lib/plorpos-mesa`), `mk/build-ports-mesa.sh` | 26.1.6, built from Debian's source tarball | no LLVM, GLES 1 enabled |
| `sd/rotate/session.sh` byte patch of Debian's `libgallium-25.0.7` | one byte | fixes Mesa's `pan_fb_preload` over-write (upstream Mesa 455b9360, in 25.3); skipped on any other Mesa (a card that did not take the update still has 25.0.7) |

### adb on the Anbernic RG DS (`plorpOS/rgds/adb/`)

ROCKNIX has no adb daemon, so the RG DS card carries Debian buster's, none of
it modified, for System Settings > USB Debugging:

| What | Version | License |
|---|---|---|
| `adbd` (Debian `android-tools-adbd`) | 5.1.1.r38-1.1 | Apache 2.0 |
| `libbsd.so.0` (Debian `libbsd0`) | 0.9.1-2+deb10u1 | BSD-3-Clause and others |
| `libpcre.so.3` (Debian `libpcre3`) | 8.39-12 | BSD-3-Clause |
| `libcrypto.so.1.1` (Debian `libssl1.1`) | 1.1.1n-0+deb10u3 | OpenSSL and SSLeay |

`mk/fetch-rgds-adbd.sh` pins the four packages by sha256; each package's
`copyright` file is in `plorpOS/rgds/adb/licenses/`. `adbroot.so` beside them
is plorpOS's own (`tools/adbroot.c`).

## Launcher code derived from NextUI (sleep and suspend, CHD reading)

- **Origin:** NextUI, an independent handheld-launcher fork.
  https://github.com/LoveRetro/NextUI
- **License:** **PolyForm Noncommercial 1.0.0** (source-available, not OSI
  open source). Full text in `LICENSES/PolyForm-Noncommercial-1.0.0.txt`.
- Which code: `src/chdread.{c,h}` whole, and the fenced sleep and suspend
  regions of `src/main.c`, `src/platform.c`, `src/platform.h`,
  `src/platform_brick.c` and `sd/tortos/radio.sh` - `NOTICE` has the list.
  The launcher's fast-forward, rewind and hotkey bindings are this fork's own
  (MIT); the ones ported from NextUI live in diatom and are marked there.
- **Noncommercial only.** A card carrying this code may not be sold or
  otherwise put to commercial use - the same restriction the noncommercial
  cores above already put on it. Everything else in plorpOS is MIT.

## Disc hashing and QR codes, linked into the launcher (`third_party/`)

The launcher identifies a CD game for RetroAchievements with RA's own code,
reads CHD images with libchdr and draws the Tailscale sign-in link as a QR code
with Nayuki's library; all are compiled into `tortos.elf`. Sources and
pinned versions: `third_party/README.md`.

- **rcheevos** (rhash only) - Copyright (c) 2018 RetroAchievements.org -
  **MIT**. Full text below.
- **libchdr** - Copyright Romain Tisserand - **BSD-3-Clause**. Full text below.
- **zstd** (decoder, bundled with libchdr) - Copyright (c) Meta Platforms, Inc.
  and affiliates - **BSD**. Full text below.
- **LZMA SDK** (decoder, bundled with libchdr) - Igor Pavlov - **public domain**.
- **miniz** (inflate, bundled with libchdr) - Rich Geldreich and contributors -
  **Unlicense** (public domain).
- **QR Code generator library (C)** 1.8.0 - Copyright (c) Project Nayuki -
  **MIT**. Full text below.

## Shaders (`res/shaders/`, shipped as `plorpOS/shaders/`)

Copied unmodified from NextUI (`skeleton/BASE/Shaders/glsl`), which collected
them from libretro's shader repositories; NextUI's license does not cover them.
Each file's terms are its own, traced to the libretro original where the copy
states none:

| File | Origin | License |
|------|--------|---------|
| barrel-distortion.glsl | davej, 2015 | GPL-2.0-or-later |
| fast-sharpen.glsl | guest(r), 2005-2019 | GPL-2.0-or-later |
| lcd1x.glsl | as stated in the file | GPL-2.0-or-later |
| retro-v2.glsl | Hyllian, 2013 (libretro common-shaders `handheld/shaders/retro-v2.cg`) | GPL-2.0-or-later |
| pixellate.glsl | Fes, 2011-2012 | ISC-style notice, in the file |
| lcd3x.glsl | Gigaherz (common-shaders `handheld/shaders/lcd3x.cg`) | public domain |
| scanline.glsl | Themaister (common-shaders `misc/scanline.cg`) | public domain |
| res-independent-scanlines.glsl | RiskyJumps | public domain |
| sharp-shimmerless.glsl, sharp-shimmerless-grid.glsl | zadpos | public domain |
| stock.glsl | libretro's pass-through (common-shaders `stock.cg`) | none stated; a pass-through with no expression in it |
| PT_SkyWalker541.glsl | SkyWalker541, v1.8.0 (github.com/SkyWalker541/PT-SkyWalker541; not from NextUI) | MIT, full text below |
| fakelottes-geom-mini.glsl | Rogalian aka cools (glsl-shaders `crt/shaders/fakelottes-geom-mini.glsl`), a hack-together of fakelottes and fake-CRT-geom | **No license stated in the file** (see below) |
| edge1pixel.glsl | decavoid (glsl-shaders `pixel-art-scaling/shaders/edge1pixel.glsl`) | **No license could be found** (see below) |

**edge1pixel.glsl: no license could be found.** Neither the file nor libretro's
glsl-shaders or slang-shaders repositories, where it is published, state terms
for it (checked 2026-10-03). It is shipped as published there, unmodified and
credited to its author, decavoid, as libretro distributes it. It is not covered
by this project's MIT license. If the author objects, it will be removed.

**fakelottes-geom-mini.glsl: no license is stated in the file.** Its header says it is a hack-together of fakelottes and fake-CRT-geom, two other libretro shaders whose own terms were not checked for this entry. It is shipped as published in libretro's glsl-shaders (2026-11-07), unmodified and credited to its author, and is not covered by this project's MIT license. If the author objects, it will be removed.

GPL-2.0-or-later shaders are source files, shipped as source. `shaders.cfg`,
the list itself, is this project's (MIT).

## libretro cores on the Miyoo Mini Flip (`plorpOS/cores/`)

Built by this project from the upstream commits pinned in
`mk/flip-cores/cores.lock` (each core's HEAD as of 2026-11-10) (with each source tarball's sha256; the source of a
GPL core is that tarball plus the patches named there), by
`mk/flip-cores/build-<core>.sh`. None is a third-party binary.

| Core | System | Upstream @ commit | License |
|------|--------|-------------------|---------|
| `fceumm_libretro.so` | NES | libretro/libretro-fceumm @ e0f3086 | GPL-2.0 |
| `picodrive_libretro.so` | Master System, Game Gear, Genesis, Sega CD, 32X | libretro/picodrive @ 1890c29 (+ its submodules at the commits it pins) | **Non-commercial** (PicoDrive's own licence) |
| `arq_atr_libretro.so` | Atari 2600, Atari 7800 | Arqulation/arqATR @ bc4bdd4 (+ Arqulators @ 35f32b2) + `mk/patches/arqatr-*.patch` | GPL-2.0-or-later (`LICENSE-arqatr.txt`) |
| `mgba_libretro.so` | Game Boy, Game Boy Color | libretro/mgba @ 7a12d6d | MPL-2.0 |
| `gpsp_libretro.so` | Game Boy Advance | libretro/gpsp @ 5819380 | GPL-2.0 |
| `mednafen_pce_fast_libretro.so` | TurboGrafx-16 | libretro/beetle-pce-fast-libretro @ 2de1ce1 | GPL-2.0 |
| `snes9x2005_plus_libretro.so` | SNES | libretro/snes9x2005 @ a79dfe9, built with `USE_BLARGG_APU=1` | **Non-commercial** (Snes9x licence, `copyright` in the repo; its ndssfc port layer GPL-2.0-or-later, libretro glue MIT) |
| `race_libretro.so` | Neo Geo Pocket (Color) | libretro/RACE @ c7810dd | GPL-2.0-or-later |
| `mednafen_supafaust_libretro.so` | SNES, per-game alternative to Snes9x 2005 Plus | libretro/supafaust @ 642d1d1 + `mk/flip-cores/patches/supafaust-work-ram.patch` | GPL-2.0 |
| `mednafen_ngp_libretro.so` | Neo Geo Pocket (Color), per-game alternative to RACE | libretro/beetle-ngp-libretro @ a50d5ac | GPL-2.0 |
| `fbneo_libretro.so`, `fbneo_cps12_libretro.so`, `fbneo_neogeo_libretro.so` | Arcade, Neo Geo (the launcher picks the build per set) | finalburnneo/FBNeo @ a836e52 + `mk/flip-cores/patches/fbneo-*.patch`, `mk/patches/fbneo-cheats.patch` | **Non-commercial** (FBNeo's licence plus MAME's; full text in `LICENSE-FBNeo.txt`) |
| `pcsx_rearmed_libretro.so` | PlayStation | libretro/pcsx_rearmed @ 7b0e8f8 + `mk/patches/pcsx-rearmed-flip-tc.patch` | GPL-2.0 |
| `fake08_libretro.so` | PICO-8 | jtothebell/fake-08 @ 814991a + `mk/patches/fake08-{load,states,bound-lua,stderr,cheats,env,fast-states,sin}.patch` | MIT, components under their own terms (`LICENSE-fake08.md`) |

## Network tools (Miyoo Mini Flip; Dropbear on the Zero 40 and Zero 28, Tailscale and Syncthing on every Wi-Fi device but the Flip, unzip on the Brick and Rotate)

- `plorpOS/curl` - **curl 8.10.1** (curl licence, MIT-style) statically linked with **Mbed TLS 3.6.2**
  (used under **Apache-2.0**; it is dual-licensed Apache-2.0 OR GPL-2.0-or-later). Built by
  `mk/flip-cores/build-curl.sh`, which pins both source tarballs by sha256; HTTP/HTTPS only.
  The Flip's firmware has no curl; other devices use their system one.
- `plorpOS/bin/dropbear`, `plorpOS/bin/dropbearkey` - **Dropbear SSH** (MIT-style licence, Matt Johnston
  and contributors; its `LICENSE` also covers the bundled libtomcrypt/libtommath, public domain), built
  from the release tarball pinned in `mk/flip-cores/cores.lock` by `mk/flip-cores/build-dropbear.sh`.
  Off until switched on in Network Services; login plorpos / plorpos or a key.
- `plorpOS/dropbearmulti` (MagicX Zero 40 and Zero 28 only) - the same **Dropbear SSH** source and licence, built for
  aarch64 by `mk/build-dropbear-zero40.sh`. Off until switched on in Network Services; key login only.
- `plorpOS/tailscaled` (every device with Wi-Fi but the Miyoo Mini Flip) - **Tailscale 1.104.7** (BSD-3-Clause, Tailscale Inc &
  contributors), one static binary with the `tailscale` CLI built in, from the release tarball pinned
  by sha256 in `mk/build-tailscale.sh`. Its licence and the licences of the Go packages linked into it
  are in `LICENSE-tailscale.md`. Off until switched on in Network Services.
- `plorpOS/syncthing` (every device with Wi-Fi but the Miyoo Mini Flip) - **Syncthing 2.1.7** (MPL-2.0, the
  Syncthing contributors), one static binary built unmodified (with its self-upgrade left out) from the
  release's source tarball, pinned by sha256 in `mk/build-syncthing.sh`. Source:
  https://github.com/syncthing/syncthing/releases/tag/v2.1.7. Its licence and the licences of the Go
  modules linked into it are in `LICENSE-syncthing.md`. Off until switched on in Network Services.
- `plorpOS/unzip` (TrimUI Brick, Brick Pro and RG Rotate, whose systems have none) - **BusyBox 1.37.0**
  (GPL-2.0, Erik Andersen, Rob Landley, Denys Vlasenko and others), its unzip applet alone, built
  unmodified and statically from the release tarball, pinned by sha256 in `mk/build-unzip.sh` (which
  holds the configuration). Source: https://busybox.net/downloads/busybox-1.37.0.tar.bz2. Its licence
  is in `LICENSE-busybox.txt`. It unpacks the release zip for Check for update.

## Wi-Fi driver (Miyoo Mini Flip only)

- `plorpOS/8188fu.ko` - **Realtek RTL8188FU wireless driver**, `version=v5.7.4.2_36687.20200421`,
  `author=Realtek Semiconductor Corp.`, `license=GPL` (the module's own `modinfo`), built by Miyoo for the
  Flip's kernel (`vermagic=4.9.84 SMP preempt mod_unload ARMv7 thumb2 p2v8`). md5
  `085ee00a031c401ea7d5a6a6b2ed2b0c`. Shipped unmodified, because the Flip's stock firmware loads the radio
  driver from the SD card and has no copy of its own. **GPL-2.0** (the kernel's `GPL` tag): it is
  Realtek's out-of-tree `rtl8188FU` Linux driver at that version, built against Miyoo's kernel tree;
  this project did not build it and holds no build tree for it beyond that version string; its source
  is Realtek's rtl8188FU driver at that version, as distributed by Miyoo with the Flip's firmware.

## Miyoo firmware component (optional fast-boot image, Flip only)

- The separate "fast boot" download's `miyoo285_fw.img` is an update image holding the `/customer` and
  `miservice` partitions of Miyoo's own firmware for the Mini Flip (build 202510011046, as published by Miyoo
  on its firmware page) with two scripts changed (`/customer/main`, `/customer/demo.sh`:
  `mk/flip-fw/lean-customer.patch`) and one byte of `mi_sys.ko` changed (`mk/flip-fw/build-lean.sh`). It
  contains Miyoo's binaries, drivers and fonts, which are **not covered by this project's licence** and whose terms were not checked
  here; the community already redistributes the same firmware. It is not affiliated with or endorsed by Miyoo
  and is not part of the release zip. It will be removed if Miyoo objects. `mk/flip-fw/build-lean.sh` rebuilds
  it from the user's own copy of the stock firmware.

## Certificates

- `res/ssl/cacert.pem` - Mozilla's root CA list as published by the curl
  project; **MPL-2.0**. Source and checksum in `res/ssl/README.md`.

## Video's card in the fancy set (`res/cards/fancy/VIDEO.png`)

- **Origin:** "Sony Sports Watchman" by Austin Calhoon (http://austincalhoon.com),
  https://commons.wikimedia.org/wiki/File:Sony_Sports_Watchman_-_Austin_Calhoon_Photograph.jpg
- **License:** **CC BY-SA 3.0**, https://creativecommons.org/licenses/by-sa/3.0/
- **Changes:** background removed, rotated and scaled. The changed picture is
  under the same license.

## Bezels (`res/bezels/`, shipped as `plorpOS/bezels/`)

Art by others, scaled and trimmed by `tools/bezels.py`; a `.bez` file keeps the
license of the art it is made from. The originals are in `res/bezels/src/`, and
`CREDITS.md` (on the card too) says which file is whose and what was changed.

- **mugwomp93**, **KugelFanger** and **chrizzo-hb**, from
  https://github.com/chrizzo-hb/knulli-bezels.
  **CC BY-SA 4.0**, https://creativecommons.org/licenses/by-sa/4.0/
- **SkyWalker541**, from
  https://github.com/SkyWalker541/TrimUI-Brick-Overlays and
  https://github.com/SkyWalker541/Retroid-Pocket-Classic-Overlays. **CC0 1.0**,
  https://creativecommons.org/publicdomain/zero/1.0/
- **NyNy77**, from https://github.com/libretro/overlay-borders. **MIT**, full
  text in `LICENSES/overlay-borders-MIT.txt`.
- **The FBNeo team**: the FBNeo logo, from
  https://github.com/finalburnneo/FBNeo. FBNeo's own license, non-commercial:
  `LICENSE-FBNeo.txt`.

## Fonts

All six are under the SIL Open Font License 1.1; each family's copyright notice
and the licence text are in the `res/fonts/` file named below.

- `res/fonts/menu.ttf` - **Quicksand** (`OFL.txt`). plorpOS's UI face, the
  in-game menu's face, and the face the boot animation and the system cards
  are lettered in.
- `res/fonts/head.ttf` - **Fredoka** (`OFL-Fredoka.txt`). The heading face for
  titles, menu headings and the cards.
- `res/fonts/josefin.ttf` - **Josefin Sans** (`OFL-JosefinSans.txt`). One of the
  faces UI Settings > Font offers.
- `res/fonts/lato.ttf` - **Lato** (`OFL-Lato.txt`). The other one.
- `res/fonts/jp.ttf` - **Kosugi Maru** Regular (Apache License 2.0,
  `LICENSE-KosugiMaru.txt`). The face with Japanese (kana and kanji) as well
  as Latin, in UI Settings beside the others. Modified: `tools/jp-fold.py` maps
  the accented letters it lacks onto their plain ones (ú to u) in its cmap.
- `res/fonts/wordmark.ttf` - **Josefin Sans** too (`OFL-JosefinSans.txt`), for
  the plorpOS wordmark.

---

## Full license texts for `third_party/`

### rcheevos (MIT)

```
MIT License

Copyright (c) 2018 RetroAchievements.org

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### QR Code generator library (MIT)

```
QR Code generator library (C)

Copyright (c) Project Nayuki. (MIT License)
https://www.nayuki.io/page/qr-code-generator-library

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of
the Software, and to permit persons to whom the Software is furnished to do so,
subject to the following conditions:
- The above copyright notice and this permission notice shall be included in
  all copies or substantial portions of the Software.
- The Software is provided "as is", without warranty of any kind, express or
  implied, including but not limited to the warranties of merchantability,
  fitness for a particular purpose and noninfringement. In no event shall the
  authors or copyright holders be liable for any claim, damages or other
  liability, whether in an action of contract, tort or otherwise, arising from,
  out of or in connection with the Software or the use or other dealings in the
  Software.
```

### libchdr (BSD-3-Clause)

```
Copyright Romain Tisserand
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the <organization> nor the
      names of its contributors may be used to endorse or promote products
      derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL <COPYRIGHT HOLDER> BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

### zstd (BSD)

```
BSD License

For Zstandard software

Copyright (c) Meta Platforms, Inc. and affiliates. All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

 * Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

 * Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

 * Neither the name Facebook, nor Meta, nor the names of its contributors may
   be used to endorse or promote products derived from this software without
   specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

### PT_SkyWalker541.glsl (MIT)

```
MIT License

Copyright (c) 2026 SkyWalker541

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
