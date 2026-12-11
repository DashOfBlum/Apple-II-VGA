#pragma once

#include <stdint.h>

// SmartPort / ProDOS block device ("hard disk") backed by image files on a
// microSD card. Up to 8 SmartPort units; ProDOS drives 1/2 are units 1/2.
//
// Slot I/O registers (offset from $C080 + slot*16):
//   $C  R: status (bit 7 busy, else 0 or error code)  W: command
//   $D  W: parameter bytes (see hdd.c)
//       R: whole pages for the ROM to copy after a command; while sending
//          parameters, an echo of parameter byte 2
//   $E  R/W: 512-byte data port (auto-increment)
//   $F  W: begin transaction (reset parameter and data pointers)
//       R: extra bytes for the ROM to copy; while sending parameters, an
//          echo of parameter byte 3
#define HDD_REG_CMD   0xC
#define HDD_REG_PARM  0xD
#define HDD_REG_DATA  0xE
#define HDD_REG_RST   0xF

// Install the 6502 slot ROM into the $Cn00 pages (call once at startup).
void hdd_rom_install(void);

// Core 1: the Apple II was reset (leaves the disk manager).
void hdd_apple_reset(void);

// Core 0: mount the SD card and disk images.
void hdd_init(void);

// Core 0: service pending commands; call often from the main loop.
void hdd_task(void);

// Core 1: handle bus cycles to the HDD registers ($C0nC-$C0nF).
void hdd_businterface(uint32_t address, uint32_t value);
