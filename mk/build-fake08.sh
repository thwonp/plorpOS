#!/bin/sh
# Build the PICO-8 core, fake08, from jtothebell's tree.
#
# Built from source for the glibc reason build-pcsx-rearmed.sh gives (ROCKNIX's
# fake08 demands GLIBC_2.38, the Brick has 2.33) and for the patches below;
# without the first two, save states, rewind and resume do not work:
#
#   fake08-load.patch - upstream's retro_load_game only queues the cart
#   and loads it on the first retro_run, but diatom restores the autosave
#   before that first frame. A reused resident core crashed on the restore, a
#   fresh one had the late cart load wipe it. The patch loads and starts the
#   cart inside retro_load_game; a cart that will not load refuses the game.
#   It also keeps a copy of the cart for retro_reset, which reloaded by file
#   name - a cart from memory has none, so Reset fell into the fake08 shell.
#
#   fake08-states.patch - a 2024 debugging commit (47c48ad) disabled eris's
#   init_persist_all, so every state silently saved no Lua at all: a load put
#   back RAM and the game drew itself over it. Re-enabled, the restore then
#   corrupted the heap: eris hooks half-built protos into objects the
#   incremental GC has already marked, so a GC step mid-restore frees them
#   (found with ASan). The patch holds the GC for the restore, then runs a
#   full collection: restarting the GC zeroes its debt, so without one every
#   restored heap was garbage nothing paid for - rewind (a restore a frame)
#   grew Celeste by ~170 MB a second until the GKD swapped and OOM-killed
#   diatom (plorpos-gkd.50.9). It also
#   points the registry's __PICO8_SANDBOX (z8lua's nil-global fallback) at
#   the restored sandbox: the cart coroutine sets it on its first frame, which
#   a restore skips, so a resumed cart in a reused core ran the previous
#   cart's _update60 and ignored input.
#
#   fake08-bound-lua.patch - the Lua state was copied into a fixed 1 MB buffer
#   with no bound, and fake08 does not enforce PICO-8's 2 MB Lua limit (Ma
#   Puzzle's state reached 2.5 MB). The budget is now 2 MB; a state that does
#   not fit makes the save fail before anything is written, and a load checks
#   every size the state claims before restoring any of it.
#
#   fake08-stderr.patch - fake08 opened its files (settings.ini, cart data,
#   pico.log) with freopen(path, mode, stderr) and then fclose'd them, which
#   closes the HOST's stderr: after the first PICO-8 game every diatom log line
#   on stderr went nowhere, or into whatever took fd 2 next (seen on the Flip:
#   /dev/fb0, so the text was written into the framebuffer). fopen instead
#   (TortOS plorpos-f1p.69).
#
#   fake08-cartdata.patch - a restore skips the cart's cartdata() call, so after
#   a resume the core no longer wrote the cart's saved data to the card, and
#   Reset lost everything saved since. A state now notes the name and what the
#   file held: a resume over a newer save is refused, and a state picked by
#   hand keeps the file as NAME.p8d.txt.kept (plorpos-gj6q).
#
#   fake08-cheats.patch - upstream's retro_cheat_set is empty. A code is a line
#   of Lua, run in the cart's own environment before each _update; an error or
#   running too long turns it off (plorpos-4k08.3). It adds nothing to _G: eris
#   numbers the globals, and one more would break every older save state. Its
#   tests are in thwonp/fake-08, branch feat/204-cheats-all (test/cheattests.cpp).
#
#   fake08-env.patch - a field a table does not have came back as the cart's
#   global of that name (z8lua's fallback for carts that replace _ENV), and
#   Across The River fell into the fake08 shell on O (plorpos-3s5z). Now only
#   for _ENV, and only the part of the API native PICO-8 still finds there.
#
#   fake08-fast-states.patch - eris noted the path to every value for its error
#   texts and moved numbers byte by byte; states take under half the time and
#   keep their format (plorpos-gkd.50.8).
#
#   fake08-sin.patch - the sine table was one entry short, so cos(0) and
#   sin(0.75) returned what followed it, about 1.4 (plorpos-gkd.50.27).
#
# The last three reach into the z8lua submodule. Their tests are in thwonp/fake-08, branch
# fix/204-pico8 (test/envtests.cpp, trigtests.cpp).
#
# The pin is the commit ROCKNIX ships (fake08-lr package.mk), which is also
# upstream master as of 2026-10-01 (still master on 2026-12-17). Pinned sha
# f0e5e4f1 is the build WITH all nine patches.
# z8lua is a submodule.
#
# Needs: docker, and the tortos-toolchain image (mk/toolchain.Dockerfile).
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${1:-/tmp/tortos-fake08}
PIN=814991a2571ad3970e386cef48f3b148aa1c27b9   # jtothebell/fake-08 master, 2026-06-13
SHA=f0e5e4f1564ba2155b2e71272792cc9057c7c51a4a4b6601cbb2b12667f6cad5

command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }

if [ ! -d "$SRC/.git" ]; then
	git clone -q https://github.com/jtothebell/fake-08.git "$SRC"
fi
cd "$SRC"
git fetch -q origin "$PIN" 2>/dev/null || git fetch -q origin
git checkout -q -f "$PIN"
git submodule update -q --init --recursive --force
git apply "$ROOT/mk/patches/fake08-load.patch"
git apply "$ROOT/mk/patches/fake08-states.patch"
git apply "$ROOT/mk/patches/fake08-bound-lua.patch"
git apply "$ROOT/mk/patches/fake08-stderr.patch"
git apply "$ROOT/mk/patches/fake08-cartdata.patch"
git apply "$ROOT/mk/patches/fake08-cheats.patch"
git apply "$ROOT/mk/patches/fake08-env.patch"
git apply "$ROOT/mk/patches/fake08-fast-states.patch"
git apply "$ROOT/mk/patches/fake08-sin.patch"
EPOCH=$(git log -1 --format=%ct)

# Flags through the environment: the Makefile appends to CFLAGS and CXXFLAGS.
H="-D_FORTIFY_SOURCE=2 -fstack-protector-strong"
docker run --rm -v "$SRC:/src:z" -w /src/platform/libretro \
	-e SOURCE_DATE_EPOCH="$EPOCH" -e CFLAGS="$H" -e CXXFLAGS="$H" \
	tortos-toolchain bash -c '
set -e
make clean >/dev/null 2>&1 || true
make platform=unix CC=aarch64-linux-gnu-gcc CXX=aarch64-linux-gnu-g++ \
  AR=aarch64-linux-gnu-ar -j$(nproc) >/dev/null
so=fake08_libretro.so
aarch64-linux-gnu-strip --strip-unneeded $so
# Never ship one that cannot load: an unversioned undefined symbol cannot
# resolve (see build-fbneo.sh).
[ "$(aarch64-linux-gnu-nm -D -u $so | grep -v " w " | grep -vc "@")" = 0 ] \
  || { echo "!! undefined symbols - the core will not dlopen" >&2; exit 1; }
[ "$(aarch64-linux-gnu-objdump -T $so | grep -cE "__stack_chk|_chk$")" -ge 9 ] \
  || { echo "!! not hardened - the first build had 9 such symbols" >&2; exit 1; }
'
SO=platform/libretro/fake08_libretro.so
# The Brick refuses anything newer, see above.
TOP=$(objdump -T "$SO" | grep -oE 'GLIBC(XX)?_[0-9.]+' | sort -uV)
if echo "$TOP" | grep -qE '^GLIBC_2\.(3[4-9])|^GLIBCXX_3\.4\.(29|3[0-9])'; then
	echo "!! fake08 needs a newer glibc/libstdc++ than the Brick has:" >&2
	echo "$TOP" | tail -3 >&2
	exit 1
fi
GOT=$(shasum -a 256 "$SO" | cut -d' ' -f1)
git checkout -q -- .   # leave the clone clean for the next run
git -C libs/z8lua checkout -q -- .
if [ "$GOT" != "$SHA" ]; then
	echo "!! fake08 sha256 $GOT, expected $SHA" >&2
	echo "  The toolchain image or the source changed. Verify the core, then" >&2
	echo "  update SHA here." >&2
	exit 1
fi
mkdir -p "$ROOT/vendor/cores"
cp "$SO" "$ROOT/vendor/cores/"
echo "  built  fake08 ($PIN)"
echo "  sha256 $GOT"
