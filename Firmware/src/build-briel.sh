#!/bin/bash
# Build the firmware for the Briel Computers / Retrotink Apple II VGA board
# and copy the UF2 files to Firmware/.
#
#   PICO_SDK_PATH  path to pico-sdk 1.5.1 (with lib/tinyusb checked out)
#   PICO_TOOLCHAIN_PATH (optional) Arm GNU toolchain directory
set -e
cd "$(dirname "$0")"

if [ -z "${PICO_SDK_PATH:+x}" ]; then
  echo "You must set PICO_SDK_PATH to the path where you downloaded https://github.com/raspberrypi/pico-sdk.git (1.5.1)"
  exit 1
fi
if [ -n "$PICO_TOOLCHAIN_PATH" ]; then
  export PATH="$PICO_TOOLCHAIN_PATH/bin:$PATH"
fi

build_firmware() {
  if [ ! -d build/$1 ]; then
    ( mkdir -p build/$1 && cd build/$1 && cmake ../.. )
  fi
  make -C build/$1 -j"$(nproc)"
  cp build/$1/$1.uf2 ../$2
  echo "==> Firmware/$2"
}

# Z80 Applicard + ProDOS hard disk on microSD.
# (For VGA, keep using Firmware/applevgae.uf2 / applevgaplus.uf2. The V2 VGA
# build, "v2-analog-briel-8ns-vga", also compiles for this board but needs
# its font data preloaded into flash first.)
build_firmware v2-analog-briel-8ns-z80 briel-z80-hdd.uf2
