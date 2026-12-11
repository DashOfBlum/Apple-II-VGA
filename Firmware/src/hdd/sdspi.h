#pragma once

#include <stdbool.h>
#include <stdint.h>

// Minimal SD/SDHC/SDXC card driver in SPI mode, single-block transfers.

bool sd_init(void);
bool sd_present(void);
uint32_t sd_sector_count(void);
bool sd_read_block(uint32_t lba, uint8_t *buf);
bool sd_write_block(uint32_t lba, const uint8_t *buf);
bool sd_sync(void);
