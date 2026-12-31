# Upstream and local changes

This directory is based on the V2 Retro Computing Analog firmware, which is
MIT licensed (see `LICENSE`):

* Upstream: https://github.com/V2RetroComputing/analog-firmware
* Imported from commit `a82b03e6317ad8c81de0663bd5b18b999b86af13` (branch `main`)
* Copyright (c) 2022-2023 David Kuder, (c) 2021-2022 Mark Aikens

`hdd/fatfs/` is ChaN's FatFs R0.15a (1-clause BSD style license, see
`hdd/fatfs/LICENSE.txt`). Its `ffconf.h` is configured for code page 437,
long file names, fast seek, exFAT and no RTC.

## Local changes for the Briel / Retrotink Apple II VGA board

* `CMakeLists.txt`: new `-briel` board token (build dirs named like
  `v2-analog-briel-8ns-z80`). With `-z80` it also enables `FUNCTION_HDD` and
  adds the `hdd/` sources.
* `common/build.h`: Briel hardware string (reports `HWBYTE` 'L' since the
  pinout matches the V2 Analog LC).
* `common/abus.h`: on Briel, `CARD_IOSEL` includes slot 7.
* `common/main.c`: on Briel, slot ROM space starts as `$FF` (no V2 preload
  image in flash). The HDD ROM is installed when `FUNCTION_HDD` is set, and
  the V2 config window at `$CnEC-$CnFF` is compiled out so the SmartPort ROM
  can use the whole page. The optional mode switch (`hdd/modeswitch.c`) is
  read before `abus_init()`; in the disabled mode the bus interface is never
  started.
* `common/config.h`: SD card SPI pin definitions.
* `z80/businterface.c`: `$C0nC-$C0nF` (formerly the second 6551) are routed
  to the hard disk. An Apple reset leaves the disk manager.
* `z80/z80main.c`: calls `hdd_init()` / `hdd_task()`.
* New: `hdd/` (SD card driver, FatFs glue, block device, 6502 slot ROM and
  disk manager in `hdd/rom/`, host test harness in `hdd/test/`) and
  `build-briel.sh`.
