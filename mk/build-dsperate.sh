#!/bin/sh
# UNUSED since plorpos-me11.6 (v2.0.2): every port ships the Brick's non-PGO
# core (mk/build-dsperate-brick.sh, the one with device evidence), so the DS
# shelf core is byte-identical everywhere and plorpos_files only takes dsperate
# from vendor/cores-brick. This is the PGO variant of the same v4.6.0-lr.1
# (GCC 13.3, glibc 2.38) for GKD/RG DS/Rotate, kept as the v2.0.3 candidate; it
# installs to vendor/cores-dsperate-pgo, which no payload reads.
#
# Build the alternative Nintendo DS core, DSperate, for the RG Rotate
# (plorpos-3yv.80). dsperate-lr is our libretro wrapper; it carries DSperate
# itself as a submodule pinned to a release, so LR pins both.
#
# PGO: DSperate commits a GCC profile with each release and the wrapper's
# build.sh applies it - it has to be built with the profile's compiler (GCC
# 13.3, dsperate-lr's Ubuntu 24.04 Dockerfile) rather than our trixie image,
# and build.sh prints how much of the profile applied (expect 0 functions
# without theirs). Ubuntu 24.04's glibc (2.39) is older than trixie's, so the
# core loads on the card.
#
#   mk/build-dsperate.sh      build, install to vendor/cores-dsperate-pgo
#
# Both devices use the same ARMv8.0 + upstream PGO build. The six-game,
# three-run A/B found no consistent benefit from -mcpu (plorpos-46o.13);
# the user chose untuned for both. Keep tuning support in the pinned wrapper
# for later measurements, but do not enable it in the shipped build.
#
# Needs: docker (podman), network for the first clone. ~5 minutes.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=${SRC:-/tmp/tortos-dsperate}
REPO=${DSPERATE_LR:-https://github.com/thwonp/dsperate-lr.git}
LR=aaa949075c23bd361302c24b1e6da1981579f6d8 # v4.6.0-lr.1: DSperate v4.6.0, dsperate_threads layout, dsperate_timing classic; the same pin as mk/build-dsperate-brick.sh (plorpos-me11.6)
TUNE=
SHA=${SHA:-421e24e181e37db84e371ecb6086d9dbf5fa79e27932470fc9c55d1d3848d1ca} # v4.6.0-lr.1 + PGO, GCC 13.3, glibc 2.38; two builds identical
IMAGE=dsperate-lr-cross

command -v docker >/dev/null || { echo "need docker" >&2; exit 1; }
[ -d "$SRC/.git" ] || git clone -q "$REPO" "$SRC"
git -C "$SRC" fetch -q origin 2>/dev/null || true
git -C "$SRC" checkout -q -f "$LR"
git -C "$SRC" submodule -q update --init --force
git -C "$SRC" clean -qfdx
docker image inspect $IMAGE >/dev/null 2>&1 ||
	docker build -q -t $IMAGE "$SRC" >/dev/null

docker run --rm -e DSPERATE_TUNE="$TUNE" -v "$SRC:/w:z" -w /w $IMAGE sh -c "
set -e
./build.sh /w/build | grep -v '^\['
so=/w/build/dsperate_libretro.so
# Never ship one that cannot load: an unversioned undefined symbol will not dlopen.
[ \"\$(aarch64-linux-gnu-nm -D -u \$so | grep -v ' w ' | grep -vc '@')\" = 0 ] \
  || { echo '!! undefined symbols - the core will not dlopen' >&2; exit 1; }
# Nothing newer than trixie's glibc (2.41).
aarch64-linux-gnu-objdump -T \$so | grep -oE 'GLIBC_2\.[0-9]+' | sort -uV | tail -1
"

SO=$SRC/build/dsperate_libretro.so
GOT=$(sha256sum "$SO" | cut -d' ' -f1)
if [ "$GOT" != "$SHA" ]; then
	echo "!! dsperate sha256 $GOT, expected $SHA" >&2
	echo "  The toolchain image, the source or the profile changed." >&2
	echo "  Verify the core, then update SHA here." >&2
	exit 1
fi
mkdir -p "$ROOT/vendor/cores-dsperate-pgo"
cp "$SO" "$ROOT/vendor/cores-dsperate-pgo/"
echo "  built  dsperate (dsperate-lr ${LR%${LR#???????}}) + PGO, untuned ARMv8.0"
echo "  sha256 $GOT"
