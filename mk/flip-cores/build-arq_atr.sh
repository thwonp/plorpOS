#!/bin/sh
# arqATR (Atari 2600, Atari 7800) for the Miyoo Mini Flip: v1.6 of Arqulation/arqATR with its arqulators
# at the submodule's commit and ../patches/arqatr-*.patch, as mk/build-arqatr-core.sh builds it for
# the other ports (plorpos-lxzb.3.2). CMake, zlib built in; no 6502 recompiler on ARM32, its interpreter.
. "$(dirname "$0")/common.sh"
fetch arq_atr Arqulation/arqATR bc4bdd44b6f04f1e4641f825d354ad6c6fd67211 7703ffb1b7ef5ec3ff22eb4dcf4588072d64fccbc97be80c901cdffb6c1893b8
fetch arq_atr-arqulators Arqulation/Arqulators 35f32b23e4f87a937cf5c73b445849096279997d 2fb06381ebc2679bf87d899a6cc270141d5e95c192411d63d0f301ea64ca59c9 arq_atr/arqulators
(cd "$R" && git apply --directory=build/flip-cores/src/arq_atr \
  mk/patches/arqatr-zip-name.patch mk/patches/arqatr-7800-ram.patch mk/patches/arqatr-tv-type.patch mk/patches/arqatr-damaged-files.patch)
echo "build arq_atr: XFLAGS=$XFLAGS"
dk src/arq_atr 'cmake -S . -B out -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=armv7l -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=/w/bin/arm-linux-gnueabihf-gcc -DARQULATORS_STATIC_ZLIB=ON &&
  cmake --build out --target arq_atr_libretro -j4' > "$W/logs/arq_atr.log" 2>&1 ||
  { tail -20 "$W/logs/arq_atr.log"; echo "RESULT arq_atr FAILED"; exit 1; }
check_so src/arq_atr/out/arq_atr_libretro.so arq_atr_libretro.so
