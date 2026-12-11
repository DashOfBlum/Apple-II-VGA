// Minimal SD card driver (SPI mode) for the Briel board's microSD option.
//
// Only single-block reads/writes are used: ProDOS works one 512-byte block
// at a time, and keeping it simple makes the timing easy to reason about.

#include <pico/stdlib.h>
#include <hardware/spi.h>
#include <hardware/gpio.h>
#include "common/config.h"
#include "hdd/sdspi.h"

// The SCK line on the Briel board can pass through a 2K resistor (when the
// card is attached at the DB15 connector), so keep the clock moderate.
#ifndef CONFIG_SD_BAUD
#define CONFIG_SD_BAUD (4 * 1000 * 1000)
#endif
#define SD_INIT_BAUD (400 * 1000)

#define CMD0   0   // GO_IDLE_STATE
#define CMD8   8   // SEND_IF_COND
#define CMD9   9   // SEND_CSD
#define CMD16  16  // SET_BLOCKLEN
#define CMD17  17  // READ_SINGLE_BLOCK
#define CMD24  24  // WRITE_BLOCK
#define CMD55  55  // APP_CMD
#define CMD58  58  // READ_OCR
#define ACMD41 41  // SD_SEND_OP_COND

static bool card_ok = false;
static bool card_block_addressing = false;
static uint32_t card_sectors = 0;

static inline void cs_high(void) { gpio_put(CONFIG_PIN_SD_CS, 1); }
static inline void cs_low(void)  { gpio_put(CONFIG_PIN_SD_CS, 0); }

static uint8_t xfer(uint8_t out) {
    uint8_t in;
    spi_write_read_blocking(CONFIG_SD_SPI, &out, &in, 1);
    return in;
}

static bool wait_ready(uint32_t timeout_ms) {
    uint32_t start = to_ms_since_boot(get_absolute_time());
    do {
        if(xfer(0xFF) == 0xFF) return true;
    } while((to_ms_since_boot(get_absolute_time()) - start) < timeout_ms);
    return false;
}

static void deselect(void) {
    cs_high();
    xfer(0xFF); // release DO
}

static bool select_card(void) {
    cs_low();
    xfer(0xFF);
    if(wait_ready(500)) return true;
    deselect();
    return false;
}

// Send a command and return the R1 response (0xFF on timeout).
// Leaves the card selected; the caller must deselect().
static uint8_t send_cmd(uint8_t cmd, uint32_t arg) {
    uint8_t r1;

    if(cmd & 0x80) { // ACMD: prefix with CMD55
        cmd &= 0x7F;
        r1 = send_cmd(CMD55, 0);
        if(r1 > 1) return r1;
    }

    deselect();
    if(!select_card()) return 0xFF;

    uint8_t frame[6];
    frame[0] = 0x40 | cmd;
    frame[1] = arg >> 24;
    frame[2] = arg >> 16;
    frame[3] = arg >> 8;
    frame[4] = arg;
    // Only CMD0 and CMD8 need a valid CRC in SPI mode
    frame[5] = (cmd == CMD0) ? 0x95 : (cmd == CMD8) ? 0x87 : 0x01;
    spi_write_blocking(CONFIG_SD_SPI, frame, 6);

    int n = 10;
    do {
        r1 = xfer(0xFF);
    } while((r1 & 0x80) && --n);
    return r1;
}

#define ACMD(n) (0x80 | (n))

static bool read_data(uint8_t *buf, uint32_t len) {
    uint32_t start = to_ms_since_boot(get_absolute_time());
    uint8_t token;
    do {
        token = xfer(0xFF);
    } while((token == 0xFF) && ((to_ms_since_boot(get_absolute_time()) - start) < 200));
    if(token != 0xFE) return false;

    spi_read_blocking(CONFIG_SD_SPI, 0xFF, buf, len);
    xfer(0xFF); // CRC
    xfer(0xFF);
    return true;
}

static uint32_t read_capacity(void) {
    uint8_t csd[16];
    uint32_t sectors = 0;

    if((send_cmd(CMD9, 0) == 0) && read_data(csd, 16)) {
        if((csd[0] >> 6) == 1) {
            // CSD v2 (SDHC/SDXC)
            uint32_t c_size = ((uint32_t)(csd[7] & 0x3F) << 16) | ((uint32_t)csd[8] << 8) | csd[9];
            sectors = (c_size + 1) << 10;
        } else {
            // CSD v1 (SDSC)
            uint32_t c_size = ((uint32_t)(csd[6] & 0x03) << 10) | ((uint32_t)csd[7] << 2) | (csd[8] >> 6);
            uint32_t c_mult = ((csd[9] & 0x03) << 1) | (csd[10] >> 7);
            uint32_t read_bl_len = csd[5] & 0x0F;
            sectors = (c_size + 1) << (c_mult + 2 + read_bl_len - 9);
        }
    }
    deselect();
    return sectors;
}

bool sd_init(void) {
    card_ok = false;
    card_sectors = 0;

    spi_init(CONFIG_SD_SPI, SD_INIT_BAUD);
    spi_set_format(CONFIG_SD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(CONFIG_PIN_SD_MISO, GPIO_FUNC_SPI);
    gpio_set_function(CONFIG_PIN_SD_MOSI, GPIO_FUNC_SPI);
    gpio_set_function(CONFIG_PIN_SD_SCK, GPIO_FUNC_SPI);
    gpio_pull_up(CONFIG_PIN_SD_MISO);
    gpio_disable_pulls(CONFIG_PIN_SD_MOSI);
    gpio_disable_pulls(CONFIG_PIN_SD_SCK);

    gpio_init(CONFIG_PIN_SD_CS);
    gpio_disable_pulls(CONFIG_PIN_SD_CS);
    gpio_set_dir(CONFIG_PIN_SD_CS, GPIO_OUT);
    cs_high();

    // At least 74 clocks with CS high to enter native mode
    for(int i = 0; i < 10; i++) xfer(0xFF);

    uint8_t r1 = 0xFF;
    for(int tries = 0; (tries < 10) && (r1 != 0x01); tries++) {
        r1 = send_cmd(CMD0, 0);
    }
    if(r1 != 0x01) {
        deselect();
        return false;
    }

    bool v2 = false;
    if(send_cmd(CMD8, 0x1AA) == 0x01) {
        uint8_t r7[4];
        for(int i = 0; i < 4; i++) r7[i] = xfer(0xFF);
        if((r7[2] & 0x0F) != 0x01 || r7[3] != 0xAA) {
            deselect();
            return false; // unusable voltage range
        }
        v2 = true;
    }

    uint32_t start = to_ms_since_boot(get_absolute_time());
    do {
        r1 = send_cmd(ACMD(ACMD41), v2 ? 0x40000000 : 0);
    } while((r1 == 0x01) && ((to_ms_since_boot(get_absolute_time()) - start) < 1000));
    if(r1 != 0x00) {
        deselect();
        return false;
    }

    card_block_addressing = false;
    if(v2) {
        if(send_cmd(CMD58, 0) == 0x00) {
            uint8_t ocr[4];
            for(int i = 0; i < 4; i++) ocr[i] = xfer(0xFF);
            card_block_addressing = (ocr[0] & 0x40) != 0;
        }
    }
    if(!card_block_addressing) {
        if(send_cmd(CMD16, 512) != 0x00) {
            deselect();
            return false;
        }
    }
    deselect();

    spi_set_baudrate(CONFIG_SD_SPI, CONFIG_SD_BAUD);

    card_sectors = read_capacity();
    card_ok = true;
    return true;
}

bool sd_present(void) {
    return card_ok;
}

uint32_t sd_sector_count(void) {
    return card_sectors;
}

bool sd_read_block(uint32_t lba, uint8_t *buf) {
    if(!card_ok) return false;
    bool ok = (send_cmd(CMD17, card_block_addressing ? lba : lba * 512) == 0x00) && read_data(buf, 512);
    deselect();
    return ok;
}

bool sd_write_block(uint32_t lba, const uint8_t *buf) {
    if(!card_ok) return false;
    bool ok = false;

    if(send_cmd(CMD24, card_block_addressing ? lba : lba * 512) == 0x00) {
        xfer(0xFF);
        xfer(0xFE); // start block token
        spi_write_blocking(CONFIG_SD_SPI, buf, 512);
        xfer(0xFF); // dummy CRC
        xfer(0xFF);
        uint8_t resp = xfer(0xFF);
        if((resp & 0x1F) == 0x05) {
            ok = wait_ready(500); // card busy while programming
        }
    }
    deselect();
    return ok;
}

bool sd_sync(void) {
    if(!card_ok) return false;
    bool ok = select_card();
    deselect();
    return ok;
}
