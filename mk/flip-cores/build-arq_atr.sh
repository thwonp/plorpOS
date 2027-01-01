#!/bin/sh
# arqATR (Atari 2600, Atari 7800) for the Miyoo Mini Flip: v1.3 of Arqulation/arqATR with its arqulators
# at the submodule's commit and ../patches/arqatr-*.patch, as mk/build-arqatr-core.sh builds it for
# the other ports (plorpos-lxzb.3.2). CMake, zlib built in; no 6502 recompiler on ARM32, its interpreter.
. "$(dirname "$0")/common.sh"
fetch arq_atr Arqulation/arqATR bf944c764a36e4d9261ef7a36be070f6dc6d1c21 51a84de77695c52396280e0b74283b51c79604c0bb13e20d2bde9267396c41d6
fetch arq_atr-arqulators Arqulation/Arqulators fdff99fe2fdef31cd3138cef0fa845e038821a63 2e6ba0ee8a71b7862f0893b4307aafa0327db9a565aa179d921022cead7040b3 arq_atr/arqulators
(cd "$R" && git apply --directory=build/flip-cores/src/arq_atr \
  mk/patches/arqatr-zip-name.patch mk/patches/arqatr-7800-ram.patch mk/patches/arqatr-tv-type.patch mk/patches/arqatr-damaged-files.patch)
echo "build arq_atr: XFLAGS=$XFLAGS"
dk src/arq_atr 'cmake -S . -B out -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=armv7l -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=/w/bin/arm-linux-gnueabihf-gcc -DARQULATORS_STATIC_ZLIB=ON &&
  cmake --build out --target arq_atr_libretro -j4' > "$W/logs/arq_atr.log" 2>&1 ||
  { tail -20 "$W/logs/arq_atr.log"; echo "RESULT arq_atr FAILED"; exit 1; }
check_so src/arq_atr/out/arq_atr_libretro.so arq_atr_libretro.so
