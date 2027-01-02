# N64 shader packs: what to do when arqN64 changes

Packs are GPU programs built ahead, one file per game, so a first start is not slow while the driver builds them.
Average fps on a first start, every cache empty (arqN64 1.14, Zero 40, 2027-01-01), without packs and with:
F-Zero X 38 and 58.7, Ocarina of Time 44 and 58.6.

**Which devices:** only those with PowerVR's GE8300. `ge8300-1.19/` is for driver 1.19@6345021, which the Brick, Brick Pro,
Zero 40 and Zero 28 all have. The GKD, RG DS and H700 are fast on a first start without. The Rotate is a little slow
(Ocarina 46 fps, then 59) and has none.

plorp keeps its own set in its repo, `cores/arqn64-shaders/`, for the Android Zero 28 (driver 1.11@5516664, Fast):
F-Zero X 37 fps on a first start without, 54 with.

**Lists last, packs don't.** `lists/<game>.keys` says which shaders a game needs, on any GPU. Only playing makes one.
`<game>.pack` holds the built programs for one GPU and driver. A device makes them from the lists, without playing.

## When arqN64 is updated
1. Rebase the patches in `mk/patches/` (`arqn64-shader-packs`, `arqulators-gl-host-programs`, last) and `making-build.patch`.
   Settle ALL N64 patches first: any change to a shader's text makes every pack useless.
2. Build the shipping core (`mk/build-arqn64-core.sh`) and the making core (`PACKS=1 ARQN64_SHA=-`; never ship it).
3. Do the packs still fit? Run the making core once with one part (step 4), pull its `arqn64/` folder to CACHE, then
   `packs.py check lists CACHE PACKS`. 1.12 to 1.14 left them all as they were. All hashes there already: keep the packs, done. Otherwise go on.
4. Rebuild, once per GPU and driver. About 2 s a shader: 55 min on one device, half on two (split the parts).
   - `packs.py merge lists parts` (1,519 keys = 4 parts).
   - plorpOS: on the device, a folder `/mnt/SDCARD/n64test` with `linux/run.sh`, `linux/make.sh`, `drive` (linux/drive.c,
     static aarch64), `mk/` (the making core), `parts/`, and F-Zero X as `F-Zero X.z64`. Run `make.sh b30ed9783003c9f9`. It stops the
     launcher, uses its own folder for shaders and saves, and puts the launcher back.
   - Android: `android/build-android.sh MAKING.so GAMEID parts` (its header says what the screen must show).
   - Pull `arqn64/` to a CACHE folder (with two devices, join their `packs.map`), then `packs.py make lists CACHE PACKS`.
     It must say 0 and 0. Keep `packs.map` beside the packs: it is what `check` needs.
5. Test: empty the caches (`arqn64/`; on Android also `code_cache/com.android.opengl.shaders_cache`), put the packs beside the
   core in `arqn64-shaders/`, start a game. `linux/spec.py` writes the test list for `run.sh`. Pass: later-start speed on the
   first start, and at most a tiny program or two in `arqn64/`. If many appear, the packs don't match the core or the list
   lacks scenes: Ocarina's had no intro, 11 shaders.
6. Ship the core and its packs together. An old pack with a new core is harmless: nothing in it is found.

## When the lists need more work
- **`struct ProgramKey` or its bits changed in `src/glr.c`** (1.12 added three to `lod`): lines for the draws concerned
  no longer match. Play again only if step 5 or play shows many new programs. F-Zero X needed 2 more of 20 after 1.11 -> 1.12.
- **The list file's format changed** (`fscanf` in `glrCreate`): convert the lists, or play again.
- **More games or levels:** play on any device, then add the new lines of its `arqn64/<game>.keys` to `lists/`. Easiest
  source: the owner's own devices, after normal play. Unattended: `android/collect.sh`, then `android/collect2.sh` for games stuck in menus.

## Traps
- A program's hash takes in GPU, driver version, shader text and settings. So a set per driver, and these fit only the
  settings they were made with: plorpOS's are Accurate, plorp's are Fast, both at native size. Another accuracy, filter or scale needs its own.
- Use the making core's `packs.map`, not guesses: it pairs every list line with its hash.
- Without `arqn64-powervr-android.patch`, GE8300 on Android builds shaders over and over and never saves them.
- Judge speed only once nothing is building (count `gl-program-*.bin` before and after). Unfinished runs misled us twice.
- Check the picture: the launcher selects the last game played, not the one you want.
- `collect*.sh` leave saves and states for every game: back up `Saves/Nintendo 64` and `.tortos/Nintendo 64` first.
- Namco Museum 64 has no list: none was made in its run (not looked into).
