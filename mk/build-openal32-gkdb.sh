#!/bin/sh
# build/gkdb/openal32/libopenal.so.1: OpenAL Soft for the GKD's 32-bit ports (plorpos-b94k.69).
#
# BasedOS 0.1.0-rc.1's own /usr/lib32/libopenal.so.1 was built without the PulseAudio backend, the only way a 32-bit
# program reaches PipeWire: ports on OpenAL (MEGA MAN Sunrise) were silent. The same version, 1.22.0, unmodified, with
# that backend and ALSA, both loaded at run time from the system. sd/gkdb/portmaster/pm-run.sh lays it over the
# system's while a port runs, only where the system's lacks the backend.
#
# Debian bullseye's cross compiler from a fixed snapshot, as mk/toolchain.Dockerfile: glibc 2.31 (BasedOS has 2.41).
# Needs docker and curl.
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=$ROOT/build/gkdb/openal32
DL=$ROOT/build/gkdb/openal32-dl
VER=1.22.0
SHA=814831a8013d7365dfd1917b27f1fb6e723f3be3fe1c6a7ff4516425d8392f68
mkdir -p "$DL" "$OUT"
[ -f "$DL/openal-soft-$VER.tar.gz" ] ||
	curl -sSfL -o "$DL/openal-soft-$VER.tar.gz" "https://github.com/kcat/openal-soft/archive/$VER/openal-soft-$VER.tar.gz"
[ "$(sha256sum "$DL/openal-soft-$VER.tar.gz" | cut -d' ' -f1)" = "$SHA" ] || { echo "OpenAL Soft: hash mismatch" >&2; exit 1; }
rm -rf "$DL/src"
mkdir -p "$DL/src"
tar -xzf "$DL/openal-soft-$VER.tar.gz" -C "$DL/src" --strip-components=1
docker run --rm -i -v "$DL/src:/src:Z" -v "$OUT:/out:Z" \
	docker.io/library/debian:bullseye-slim@sha256:f313b4bd62667092a59b3a664d7d3ab8b5e65f41675f48e81455a15dc5abe792 sh -s << 'INNER'
set -e
export DEBIAN_FRONTEND=noninteractive
S=http://snapshot.debian.org/archive
printf '%s\n' "deb $S/debian/20260901T000000Z bullseye main" \
	"deb $S/debian-security/20260901T000000Z bullseye-security main" > /etc/apt/sources.list
apt-get -o Acquire::Check-Valid-Until=false update -qq > /dev/null
apt-get install -y -qq --no-install-recommends g++-arm-linux-gnueabihf cmake make > /dev/null 2>&1
# The headers of the two sound libraries, and stand-ins for the files cmake looks for (they are never linked).
cd /tmp && apt-get download -qq libpulse-dev libasound2-dev 2> /dev/null
mkdir -p /sys32/usr/lib
for d in libpulse-dev_*.deb libasound2-dev_*.deb; do dpkg-deb -x "$d" /tmp/dev; done
cp -r /tmp/dev/usr/include /sys32/usr/
: > /sys32/usr/lib/libpulse.so
: > /sys32/usr/lib/libasound.so
cat > /tmp/tc.cmake << T
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_C_COMPILER arm-linux-gnueabihf-gcc)
set(CMAKE_CXX_COMPILER arm-linux-gnueabihf-g++)
set(CMAKE_FIND_ROOT_PATH /sys32)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
T
# As BasedOS builds it: Release, NEON, no tools; the REQUIREs stop the build if a backend is missing.
F="-mcpu=cortex-a53 -mfpu=neon-fp-armv8"
cmake -S /src -B /tmp/b -DCMAKE_TOOLCHAIN_FILE=/tmp/tc.cmake -DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_C_FLAGS="$F" -DCMAKE_CXX_FLAGS="$F" \
	-DALSOFT_UTILS=OFF -DALSOFT_EXAMPLES=OFF -DALSOFT_TESTS=OFF \
	-DALSOFT_REQUIRE_PULSEAUDIO=ON -DALSOFT_REQUIRE_ALSA=ON -DALSOFT_REQUIRE_NEON=ON \
	-DALSOFT_BACKEND_PIPEWIRE=OFF > /tmp/build.log 2>&1 &&
	cmake --build /tmp/b -j"$(nproc)" >> /tmp/build.log 2>&1 || { tail -30 /tmp/build.log; exit 1; }
cp -L /tmp/b/libopenal.so.1 /out/libopenal.so.1
arm-linux-gnueabihf-strip --strip-unneeded /out/libopenal.so.1
cp /src/COPYING /src/BSD-3Clause /out/
sed '/\*\//q' /src/core/bs2b.h > /out/LICENSE.bs2b     # MIT, its headphone crossfeed
grep -q 'libpulse\.so\.0' /out/libopenal.so.1 || { echo "!! no PulseAudio backend" >&2; exit 1; }
if arm-linux-gnueabihf-objdump -T /out/libopenal.so.1 | grep -E 'GLIBC_2\.(4[2-9]|[5-9][0-9])'; then
	echo "!! needs glibc newer than BasedOS's 2.41" >&2
	exit 1
fi
INNER
rm -rf "$DL/src"
sha256sum "$OUT/libopenal.so.1"
