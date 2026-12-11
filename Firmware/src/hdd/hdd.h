#pragma once

#include <stdint.h>

// ProDOS block device ("hard disk") backed by image files on a microSD card.
//
// Slot I/O registers (offset from $C080 + slot*16):
//   $C  R: status (bit 7 busy, else 0 or ProDOS error code)  W: command
//   $D  W: parameters: drive (0/1), block lo, block hi
//   $E  R/W: 512-byte data port (auto-increment)
//   $F  W: begin transaction (reset parameter and data pointers)
#define HDD_REG_CMD   0xC
#define HDD_REG_PARM  0xD
#define HDD_REG_DATA  0xE
#define HDD_REG_RST   0xF

// Install the 6502 slot ROM into the $Cn00 pages (call once at startup).
void hdd_rom_install(void);

// Restore the ProDOS ID bytes at $CnFC-$CnFF (the V2 config window
// shares those addresses).
void hdd_restore_ids(void);

// Core 1: the Apple II was reset (restores ID bytes, leaves the disk
// manager).
void hdd_apple_reset(void);

// Core 0: mount the SD card and disk images.
void hdd_init(void);

// Core 0: service pending commands; call often from the main loop.
void hdd_task(void);

// Core 1: handle bus cycles to the HDD registers ($C0nC-$C0nF).
void hdd_businterface(uint32_t address, uint32_t value);
