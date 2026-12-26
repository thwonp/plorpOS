#!/bin/bash
# Build the libraries the video player is linked with (plorpos-b94k.2): libmpv 0.42.0 and, under it, FFmpeg 8.1.4,
# libass, libplacebo, dav1d, Mbed TLS and the font libraries - all static, LGPL or freer, nothing GPL or nonfree
# (THIRD-PARTY-LICENSES.md). From the release tarballs pinned below, unmodified but for one number and one
# option (mk/mpv-thin.patch) in mpv, in the launcher's toolchain (GCC 10, glibc 2.31) plus meson
# (mk/toolchain-video.Dockerfile). One A53 build serves every port: what differs
# between them - SDL2, ALSA, GLES - is the device's own and shared.
#
#   mk/build-video-libs.sh            -> vendor/video/aarch64, for `make PLATFORM=...` (mk/cross.mk, plorpos-video)
#   mk/build-video-libs.sh x86_64     -> vendor/video/x86_64, for the desktop build (mk/native.mk, video)
#
# Needs: docker (podman), the tortos-toolchain image (make toolchain), sysroot-h700 (ALSA's headers), network for
# the first run (~45 MB). About 4 minutes on 20 cores. JOBS=6 to hold it back.
#
# Where there is no docker, unpack the image's filesystem and run the second half in it:
#   ARCH=aarch64 WORK=/dir INNER=1 bash mk/build-video-libs.sh    (WORK holds dl/, and alsa/ from the sysroot)
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)

if [ -z "${INNER:-}" ]; then
	ROOT=$(cd "$(dirname "$0")/.." && pwd)
	ARCH=${1:-aarch64}
	WORK=${WORK:-$HOME/.cache/plorpos-video}
	OUT=$ROOT/vendor/video/$ARCH
	IMAGE=tortos-toolchain-video
	mkdir -p "$WORK/dl"
	get() { # name url sha256
		if [ ! -f "$WORK/dl/$1" ]; then
			curl -fsSL -o "$WORK/dl/$1.part" "$2"
			mv "$WORK/dl/$1.part" "$WORK/dl/$1"
		fi
		echo "$3  $WORK/dl/$1" | sha256sum -c --quiet || { echo "!! $1: wrong sha256" >&2; exit 1; }
	}
	GH=https://github.com
	get zlib-1.3.1.tar.gz $GH/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz \
		9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
	get mbedtls-3.6.8.tar.bz2 $GH/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2 \
		bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
	get dav1d-1.5.5.tar.xz https://downloads.videolan.org/pub/videolan/dav1d/1.5.5/dav1d-1.5.5.tar.xz \
		ca96b1d0ba3f01f55de7231d775892b64994ba061aaeeaaa4f662a390b3abf9e
	get freetype-2.13.3.tar.xz https://download.savannah.gnu.org/releases/freetype/freetype-2.13.3.tar.xz \
		0550350666d427c74daeb85d5ac7bb353acba5f76956395995311a9c6f063289
	get fribidi-1.0.16.tar.xz $GH/fribidi/fribidi/releases/download/v1.0.16/fribidi-1.0.16.tar.xz \
		1b1cde5b235d40479e91be2f0e88a309e3214c8ab470ec8a2744d82a5a9ea05c
	get harfbuzz-10.4.0.tar.xz $GH/harfbuzz/harfbuzz/releases/download/10.4.0/harfbuzz-10.4.0.tar.xz \
		480b6d25014169300669aa1fc39fb356c142d5028324ea52b3a27648b9beaad8
	get libass-0.17.5.tar.xz $GH/libass/libass/releases/download/0.17.5/libass-0.17.5.tar.xz \
		2dca25c0e0c837ddf00b52011b3f82cac1e4ddd3ad018227806b0c2288864acc
	get ffmpeg-8.1.4.tar.xz https://ffmpeg.org/releases/ffmpeg-8.1.4.tar.xz \
		8155bdaf6640bfcec206d543a152832d1737a225eb64edf7d9e4f912f0f04bac
	get libplacebo-7.387.0.tar.gz https://code.videolan.org/videolan/libplacebo/-/archive/v7.387.0/libplacebo-v7.387.0.tar.gz \
		3bf5d72786682c194387c33d563872f6bfe202a9816f9dde6535a31a9b2e0d74
	get fast_float-8.0.2.tar.gz $GH/fastfloat/fast_float/archive/refs/tags/v8.0.2.tar.gz \
		e14a33089712b681d74d94e2a11362643bd7d769ae8f7e7caefe955f57f7eacd
	get Vulkan-Headers-1.4.309.tar.gz $GH/KhronosGroup/Vulkan-Headers/archive/refs/tags/v1.4.309.tar.gz \
		437925ada160d86ed763d29dcb9318c1bb0d024d7deaf77bc7c170b8eb6b6f10
	get mpv-0.42.0.tar.gz $GH/mpv-player/mpv/archive/refs/tags/v0.42.0.tar.gz \
		bcfebbfa2b65a6d88dc97ea18117831072373e38b5785a2afb874ed4df5070dd
	if [ "$ARCH" = aarch64 ]; then
		S=$ROOT/sysroot-h700/usr
		[ -d "$S/include/alsa" ] || { echo "no $S/include/alsa; run mk/fetch-h700-sysroot.sh" >&2; exit 1; }
		rm -rf "$WORK/alsa"; mkdir -p "$WORK/alsa"
		cp -r "$S/include/alsa" "$WORK/alsa/include"
		cp -L "$S/lib/libasound.so.2" "$WORK/alsa/"
	fi
	docker image inspect $IMAGE >/dev/null 2>&1 ||
		docker build -q -t $IMAGE -f "$ROOT/mk/toolchain-video.Dockerfile" "$ROOT/mk" >/dev/null
	docker run --rm -e INNER=1 -e ARCH="$ARCH" -e WORK=/w -e JOBS="${JOBS:-}" -v "$WORK:/w:z" \
		-v "$ROOT/mk/build-video-libs.sh:/build.sh:ro,z" -v "$ROOT/mk/mpv-thin.patch:/mpv-thin.patch:ro,z" \
		-v "$ROOT/mk/cedardec.c:/cedardec.c:ro,z" \
		$IMAGE bash /build.sh
	rm -rf "$OUT"; mkdir -p "$(dirname "$OUT")"
	cp -r "$WORK/out-$ARCH" "$OUT"
	echo "  built  vendor/video/$ARCH ($(du -sh "$OUT" | cut -f1))"
	exit 0
fi

# ---- in the toolchain image ----
S=$WORK/src-$ARCH; P=$WORK/out-$ARCH; L=$WORK/log-$ARCH; J=${JOBS:-$(nproc)}
rm -rf "$S" "$P" "$L"; mkdir -p "$S" "$P/lib/pkgconfig" "$P/include" "$P/licenses" "$L"
for f in "$WORK"/dl/*.tar.*; do tar --no-same-owner -xf "$f" -C "$S"; done
if [ "$ARCH" = aarch64 ]; then
	H=aarch64-linux-gnu; X=$H-; CPU=-mcpu=cortex-a53
	CROSS="--enable-cross-compile --arch=aarch64 --target-os=linux --cross-prefix=$X"
	cp -r "$WORK/alsa/include" "$P/include/alsa"
	cp "$WORK/alsa/libasound.so.2" "$P/lib/"; ln -s libasound.so.2 "$P/lib/libasound.so"
	printf 'prefix=%s\nName: alsa\nDescription: alsa\nVersion: 1.2.4\nLibs: -L${prefix}/lib -lasound\nCflags: -I${prefix}/include\n' \
		"$P" > "$P/lib/pkgconfig/alsa.pc"
	export PKG_CONFIG_LIBDIR=$P/lib/pkgconfig
else
	H=$ARCH-linux-gnu; X=; CPU=; CROSS=
	export PKG_CONFIG_LIBDIR=$P/lib/pkgconfig:/usr/lib/$H/pkgconfig
fi
# Sections, so the player's link keeps only what it uses.
CF="-O2 -fPIC -ffunction-sections -fdata-sections $CPU"
list() { printf "'%s'," $1; }
cat > "$S/cross.ini" <<I
[binaries]
c = '${X}gcc'
cpp = '${X}g++'
ar = '${X}ar'
strip = '${X}strip'
pkg-config = 'pkg-config'
[built-in options]
c_args = [$(list "$CF -I$P/include")]
cpp_args = [$(list "$CF -I$P/include")]
c_link_args = ['-L$P/lib']
cpp_link_args = ['-L$P/lib']
[host_machine]
system = 'linux'
cpu_family = '$ARCH'
cpu = '$ARCH'
endian = 'little'
I

step() { # name command...: its output to a log, shown when it fails
	local n=$1 rc; shift
	echo "$(date +%T) $n"
	set +e; ( set -e; "$@" ) > "$L/$n.log" 2>&1; rc=$?; set -e
	[ $rc = 0 ] || { echo "!! $n"; tail -40 "$L/$n.log"; exit 1; }
}
mes() { # folder options...
	cd "$S/$1"; shift
	meson setup b --cross-file "$S/cross.ini" --prefix "$P" --libdir lib --buildtype release -Doptimization=2 \
		--default-library static --wrap-mode nofallback "$@"
	ninja -C b -j"$J" install
}
b_zlib() {
	cd "$S/zlib-1.3.1"
	CHOST=$H CC=${X}gcc AR=${X}ar RANLIB=${X}ranlib CFLAGS="$CF" ./configure --static --prefix="$P"
	make -j"$J" install
}
b_mbedtls() {
	cd "$S/mbedtls-3.6.8"
	cmake -B b -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR="$ARCH" -DCMAKE_C_COMPILER=${X}gcc \
		-DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="$CF" -DCMAKE_INSTALL_PREFIX="$P" -DCMAKE_INSTALL_LIBDIR=lib \
		-DENABLE_PROGRAMS=OFF -DENABLE_TESTING=OFF -DGEN_FILES=OFF -DUSE_SHARED_MBEDTLS_LIBRARY=OFF
	cmake --build b -j"$J"; cmake --install b
}
conf_ffmpeg() { # what films and episodes come in, and the servers' HLS; no encoders, no muxers
	./configure $CROSS --prefix="$P" --pkg-config=pkg-config --pkg-config-flags=--static \
		--enable-static --disable-shared --enable-pic --disable-programs --disable-doc --disable-debug \
		--disable-autodetect --disable-avdevice --enable-version3 --enable-mbedtls --enable-zlib --enable-libdav1d \
		--extra-cflags="-ffunction-sections -fdata-sections $CPU -I$P/include" --extra-ldflags="-L$P/lib" \
		--disable-everything --enable-network \
		--enable-protocol=file,http,https,tcp,tls,httpproxy,hls,crypto,data,udp \
		--enable-demuxer=matroska,mov,avi,mpegts,mpegps,hls,aac,ac3,eac3,dts,mp3,flac,ogg,wav,srt,ass,webvtt,sup,h264,hevc,m4v,mpegvideo \
		--enable-decoder=h264,hevc,mpeg4,mpeg2video,mpegvideo,mpeg1video,vp9,libdav1d,aac,aac_latm,ac3,eac3,dca,mp3,mp3float,mp2float,opus,vorbis,flac,pcm_s16le,pcm_s16be,pcm_s24le,pcm_s24be,pcm_s32le,pcm_f32le,pcm_u8,pcm_bluray,pcm_dvd,srt,subrip,ass,ssa,text,webvtt,movtext,pgssub \
		--enable-parser=h264,hevc,mpeg4video,mpegvideo,vp9,av1,aac,aac_latm,ac3,dca,mpegaudio,opus,vorbis,flac \
		--enable-bsf=h264_mp4toannexb,hevc_mp4toannexb,aac_adtstoasc,extract_extradata,vp9_superframe_split,av1_frame_merge,null \
		--enable-filter=buffer,buffersink,abuffer,abuffersink,scale,format,aformat,aresample,yadif,bwdif,transpose,hflip,vflip,rotate,null,anull "$@"
	grep -q '^#define FFMPEG_LICENSE "LGPL version 3 or later"' config.h
}
b_ffmpeg() {
	cd "$S/ffmpeg-8.1.4"
	conf_ffmpeg
	make -j"$J" install
}
b_cedar() { # libavcodec once more with mk/cedardec.c, for the Brick's player alone (mk/cross.mk)
	mkdir "$S/cedar"
	tar --no-same-owner --strip-components=1 -xf "$WORK/dl/ffmpeg-8.1.4.tar.xz" -C "$S/cedar"
	cd "$S/cedar"
	cp "$HERE/cedardec.c" libavcodec/
	# After FFmpeg's own, which are the first by codec, as they were.
	sed -i -E 's/^extern const FFCodec ff_(h264|hevc)_decoder;$/&\nextern const FFCodec ff_\1_cedar_decoder;/' libavcodec/allcodecs.c
	printf '%s\n' 'OBJS-$(CONFIG_H264_CEDAR_DECODER) += cedardec.o' 'OBJS-$(CONFIG_HEVC_CEDAR_DECODER) += cedardec.o' \
		>> libavcodec/Makefile
	conf_ffmpeg --enable-decoder=h264_cedar,hevc_cedar
	grep -q '^#define CONFIG_HEVC_CEDAR_DECODER 1$' config_components.h
	make -j"$J" libavcodec/libavcodec.a
	mkdir "$P/lib/cedar"; cp libavcodec/libavcodec.a "$P/lib/cedar/"
}
b_libplacebo() { # mpv will not build without it; the tarball leaves two header-only submodules out
	local t=$S/libplacebo-v7.387.0/3rdparty
	rm -rf "$t/fast_float" "$t/Vulkan-Headers"
	ln -s "$S/fast_float-8.0.2" "$t/fast_float"; ln -s "$S/Vulkan-Headers-1.4.309" "$t/Vulkan-Headers"
	mes libplacebo-v7.387.0 -Dvulkan=disabled -Dopengl=disabled -Dd3d11=disabled -Dglslang=disabled -Dshaderc=disabled \
		-Dlcms=disabled -Ddovi=disabled -Dlibdovi=disabled -Dunwind=disabled -Dxxhash=disabled -Ddemos=false -Dtests=false
}
step zlib b_zlib
step mbedtls b_mbedtls
step dav1d mes dav1d-1.5.5 -Denable_tools=false -Denable_tests=false
step freetype mes freetype-2.13.3 -Dzlib=system -Dbzip2=disabled -Dpng=disabled -Dharfbuzz=disabled -Dbrotli=disabled
step fribidi mes fribidi-1.0.16 -Ddocs=false -Dbin=false -Dtests=false
step harfbuzz mes harfbuzz-10.4.0 -Dauto_features=disabled -Dtests=disabled -Ddocs=disabled -Dutilities=disabled
step libass mes libass-0.17.5 -Dauto_features=disabled -Drequire-system-font-provider=false -Dasm=enabled
step ffmpeg b_ffmpeg
[ "$ARCH" != aarch64 ] || step cedar b_cedar
step libplacebo b_libplacebo
# Turning a subtitle track on reads the stream again from 10 s back, for a line that began before: over Wi-Fi the
# picture stands still for 6 s and more meanwhile. From 1 s back instead.
sed -i 's/^            pts -= 10\.0;$/            pts -= 1.0;/' "$S/mpv-0.42.0/player/loadfile.c"
grep -q '^            pts -= 1\.0;$' "$S/mpv-0.42.0/player/loadfile.c" || { echo "!! mpv: the line to change is gone" >&2; exit 1; }
# 1080p at 60 fps on four A53 cores: see the patch.
patch -s -p1 -d "$S/mpv-0.42.0" < "$HERE/mpv-thin.patch"
# gpl=false: mpv's LGPL 2.1 or later build.
step mpv mes mpv-0.42.0 -Dauto_features=disabled -Dgpl=false -Dcplayer=false -Dlibmpv=true -Dbuild-date=false \
	-Dgl=enabled -Dplain-gl=enabled -Dalsa=enabled -Dzlib=enabled -Diconv=enabled

# The link line, for a toolchain image without pkg-config; @P@ is this folder, wherever it is by then.
pkg-config --static --libs mpv | sed "s#$P#@P@#g" > "$P/link.txt"
# What is in the player goes with it (THIRD-PARTY-LICENSES.md).
l() { cp "$S/$1" "$P/licenses/$2"; }
l ffmpeg-8.1.4/COPYING.LGPLv3 COPYING.LGPLv3; l ffmpeg-8.1.4/COPYING.GPLv3 COPYING.GPLv3
l mpv-0.42.0/LICENSE.LGPL COPYING.LGPLv2.1; l mpv-0.42.0/Copyright mpv-Copyright.txt
l dav1d-1.5.5/COPYING LICENSE.dav1d; l freetype-2.13.3/docs/FTL.TXT LICENSE.freetype
l harfbuzz-10.4.0/COPYING LICENSE.harfbuzz; l libass-0.17.5/COPYING LICENSE.libass
l mbedtls-3.6.8/LICENSE LICENSE.mbedtls; l zlib-1.3.1/LICENSE LICENSE.zlib
l fast_float-8.0.2/LICENSE-MIT LICENSE.fast_float
rm -rf "$P/bin" "$P/share"
cat "$P/link.txt"
