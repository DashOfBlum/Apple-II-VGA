// SmartPort / ProDOS block device backed by disk images on a microSD card.
//
// Split across the two RP2040 cores:
//   core 1 (bus interface, time critical): hdd_businterface() latches
//     parameters, streams the 512-byte data buffer and flags commands.
//   core 0 (main loop, shared with the Z80 emulation): hdd_task() does the
//     actual SD card I/O and posts the result to the status register.
//
// The 6502 side is the slot ROM in hdd/rom/hddrom.s, plus the disk manager
// utility in hdd/rom/hddutil.s which the card serves on request.

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <pico/stdlib.h>
#include <hardware/gpio.h>
#include <hardware/sync.h>
#include "common/config.h"
#include "common/buffers.h"
#include "hdd/hdd.h"
#include "hdd/hddrom.h"
#include "hdd/hddutil.h"
#include "hdd/sdspi.h"
#include "hdd/modeswitch.h"
#include "ff.h"

#define HDD_UNITS 8         // SmartPort units 1-8 (ProDOS drives 1/2 = units 1/2)

// ProDOS MLI error codes returned by the block driver
#define PRODOS_OK         0x00
#define PRODOS_BADCMD     0x01
#define PRODOS_IOERR      0x27
#define PRODOS_NODEV      0x28
#define PRODOS_WPROT      0x2B
#define PRODOS_NOTFOUND   0x46

// SmartPort error codes (in addition to the ProDOS ones above)
#define SP_BADPCNT        0x04
#define SP_BADUNIT        0x11
#define SP_BADCTL         0x21
#define SP_BADBLOCK       0x2D
#define SP_OFFLINE        0x2F

#define STATUS_BUSY       0x80

// ProDOS block driver commands
#define CMD_STATUS  0x00
#define CMD_READ    0x01
#define CMD_WRITE   0x02
#define CMD_FORMAT  0x03
// ProDOS commands: parameter 0 is the ProDOS unit byte. The ROM uses its
// otherwise unused low bits to flag the boot read:
#define UNIT_ARM    0x01  // serve the disk manager as drive 1 from now on
#define UNIT_BOOT   0x02  // boot read: fail unless block 0 is a boot block
// SmartPort: command $80 + SmartPort command, parameters = the first 8
// bytes of the caller's parameter list.
#define CMD_SMARTPORT 0x80
#define SP_STATUS     0x00
#define SP_READBLOCK  0x01
#define SP_WRITEBLOCK 0x02
#define SP_FORMAT     0x03
#define SP_CONTROL    0x04
#define SP_INIT       0x05
// Card management commands (used by the disk manager; parameter 0 is the
// drive index 0-7)
#define CMD_ARM     0x40  // serve the disk manager as drive 1 until disarmed
#define CMD_DISARM  0x41
#define CMD_LIST    0x42  // block = index: image info for /A2 entry #index
#define CMD_INFO    0x43  // drive: image info for the mounted image
#define CMD_MOUNT   0x44  // drive, block = index ($FFFF = eject); saves config
#define CMD_RESCAN  0x45  // re-initialise the SD card and remount

// Image info record (CMD_LIST / CMD_INFO), returned in the data buffer:
//   +0 drive the image is in (1-8), or 0
//   +1 flags: bit 7 read-only
//   +2 blocks lo, +3 blocks hi
//   +4 file name, zero terminated (at most HDD_NAME_MAX characters)
#define INFO_RDONLY  0x80
#define HDD_NAME_MAX 63

#define IMAGE_DIR    "/A2"
#define CONFIG_FILE  "/A2/CONFIG.TXT"
#define PATH_MAX_LEN (FF_MAX_LFN + 8)   // room for IMAGE_DIR "/" + longest name

// Fast-seek cluster link map size per image (DWORDs). Enough for images
// fragmented into ~60 pieces; more fragmented images fall back to normal
// (slower) seeking.
#define CLMT_SIZE 128

typedef struct {
    bool mounted;
    bool readonly;
    uint32_t offset;     // byte offset of block 0 within the file (2MG header)
    uint32_t blocks;     // capped at 65535
    char path[PATH_MAX_LEN];
    FIL file;
    DWORD clmt[CLMT_SIZE];
} hdd_unit_t;

static FATFS fatfs;
static bool fs_mounted = false;
static hdd_unit_t units[HDD_UNITS];

// Shared between cores
static volatile uint8_t hdd_param[8];
static volatile uint8_t hdd_param_ptr;
static volatile uint8_t hdd_buf[512];
static volatile uint16_t hdd_data_ptr;
static volatile bool hdd_readmode;
static volatile bool hdd_pending;
static volatile uint8_t hdd_cmd;
static volatile uint8_t *hdd_io;     // $C080 + slot*16 for the pending command
static volatile bool util_armed;     // drive 1 reads come from hdd_util[]

// Core 0 only
static bool dirty = false;
static absolute_time_t sync_deadline;
static absolute_time_t retry_deadline;

// ---------------------------------------------------------------------------
// Slot ROM
// ---------------------------------------------------------------------------

void hdd_rom_install(void) {
    for(int slot = 1; slot <= 7; slot++) {
        // The ROM is assembled for each slot; it fills the whole page (the
        // V2 config window is disabled in this build, see common/main.c)
        volatile uint8_t *page = apple_memory + 0xC000 + (slot << 8);
        for(int i = 0; i < 256; i++) page[i] = hdd_rom[(slot - 1) * 256 + i];

        // Sane idle values for the HDD registers of every slot
        volatile uint8_t *io = apple_memory + 0xC080 + (slot << 4);
        io[HDD_REG_CMD] = PRODOS_OK;
        io[HDD_REG_PARM] = 0;
        io[HDD_REG_DATA] = 0;
        io[HDD_REG_RST] = 0;
    }
}

void __time_critical_func(hdd_apple_reset)(void) {
    util_armed = false;
}

// ---------------------------------------------------------------------------
// Core 1: bus interface
// ---------------------------------------------------------------------------

void __time_critical_func(hdd_businterface)(uint32_t address, uint32_t value) {
    if(briel_mode != BRIEL_MODE_Z80_HDD) return;    // Z80-only mode

    volatile uint8_t *io = apple_memory + (address & 0xFFF0);
    bool write = (value & (1u << (CONFIG_PIN_APPLEBUS_RW - CONFIG_PIN_APPLEBUS_DATA_BASE))) == 0;
    uint8_t data = value & 0xFF;

    switch(address & 0xF) {
    case HDD_REG_CMD:
        if(write && !hdd_pending) {
            hdd_cmd = data;
            hdd_io = io;
            io[HDD_REG_CMD] = STATUS_BUSY;
            __dmb();
            hdd_pending = true;
        }
        break;

    case HDD_REG_PARM:
        if(write && !hdd_pending && (hdd_param_ptr < sizeof(hdd_param))) {
            // Echo parameter bytes 2/3 (the SmartPort buffer pointer) in
            // the PARM/RST read registers for the ROM
            if(hdd_param_ptr == 2) io[HDD_REG_PARM] = data;
            if(hdd_param_ptr == 3) io[HDD_REG_RST] = data;
            hdd_param[hdd_param_ptr++] = data;
        }
        break;

    case HDD_REG_DATA:
        // Reads only advance after a completed command. This also makes
        // the NMOS 6502's dummy read in "STA abs,X" harmless while the
        // driver is sending WRITE data.
        if(write) {
            if(!hdd_readmode && (hdd_data_ptr < 512)) {
                hdd_buf[hdd_data_ptr++] = data;
            }
        } else if(hdd_readmode) {
            hdd_data_ptr = (hdd_data_ptr + 1) & 0x1FF;
            io[HDD_REG_DATA] = hdd_buf[hdd_data_ptr];
        }
        break;

    case HDD_REG_RST:
        if(write && !hdd_pending) {
            hdd_param_ptr = 0;
            hdd_data_ptr = 0;
            hdd_readmode = false;
        }
        break;
    }
}

// ---------------------------------------------------------------------------
// Core 0: image handling
// ---------------------------------------------------------------------------

static void park_unused_vga_pins(void) {
    // The RGB pins that are not used for the SD card share resistor
    // ladders with SCK and CS. Leave them floating so they don't load
    // those signals.
    const uint pins[] = { 15, 16, 18, 19, 20, 21, 22 };
    for(unsigned i = 0; i < sizeof(pins)/sizeof(pins[0]); i++) {
        gpio_init(pins[i]);
        gpio_set_dir(pins[i], GPIO_IN);
        gpio_disable_pulls(pins[i]);
    }
}

static uint32_t le32(const uint8_t *p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void close_unit(int u) {
    if(units[u].mounted) {
        f_close(&units[u].file);
    }
    units[u].mounted = false;
    units[u].path[0] = 0;
}

static bool open_image(int u, const char *path) {
    hdd_unit_t *unit = &units[u];
    BYTE mode = FA_READ | FA_WRITE;
    FILINFO info;

    close_unit(u);

    if(strlen(path) >= sizeof(unit->path)) return false;
    if(f_stat(path, &info) != FR_OK) return false;
    if(info.fattrib & AM_DIR) return false;

    unit->readonly = (info.fattrib & AM_RDO) != 0;
    if(unit->readonly) mode = FA_READ;
    if(f_open(&unit->file, path, mode) != FR_OK) {
        // Fall back to read-only (e.g. card write-protect switch)
        if(f_open(&unit->file, path, FA_READ) != FR_OK) return false;
        unit->readonly = true;
    }

    FSIZE_t size = f_size(&unit->file);
    unit->offset = 0;

    // 2IMG header?
    uint8_t hdr[64];
    UINT got = 0;
    if((f_read(&unit->file, hdr, sizeof(hdr), &got) == FR_OK) && (got == sizeof(hdr)) &&
       (memcmp(hdr, "2IMG", 4) == 0)) {
        uint32_t format = le32(hdr + 0x0C);
        uint32_t flags  = le32(hdr + 0x10);
        uint32_t nblk   = le32(hdr + 0x14);
        uint32_t offset = le32(hdr + 0x18);
        uint32_t length = le32(hdr + 0x1C);
        if(format != 1) { // only ProDOS-order 2MG images are block devices
            f_close(&unit->file);
            return false;
        }
        if(flags & 0x80000000u) unit->readonly = true;
        unit->offset = offset;
        size = length ? length : (FSIZE_t)nblk * 512;
    }

    uint32_t blocks = (uint32_t)(size / 512);
    if(blocks == 0) {
        f_close(&unit->file);
        return false;
    }
    unit->blocks = (blocks > 0xFFFF) ? 0xFFFF : blocks;

    // Build a cluster link map so seeks inside large images are O(1)
    unit->clmt[0] = CLMT_SIZE;
    unit->file.cltbl = unit->clmt;
    if(f_lseek(&unit->file, CREATE_LINKMAP) != FR_OK) {
        unit->file.cltbl = NULL;
    }

    strcpy(unit->path, path);
    unit->mounted = true;
    return true;
}

static void trim(char *s) {
    char *e = s + strlen(s);
    while((e > s) && isspace((unsigned char)e[-1])) *--e = 0;
}

typedef enum {
    CFG_NONE,    // no config file, or no line for this drive
    CFG_EMPTY,   // "HDDn=" with no value: drive deliberately left empty
    CFG_PATH,    // "HDDn=/path"
} cfg_result_t;

// Optional /A2/CONFIG.TXT with lines like:  HDD1=/A2/MyDisk.po
static cfg_result_t configured_path(int u, char *out, size_t outlen) {
    FIL cfg;
    char line[PATH_MAX_LEN + 16];
    char key[6] = "HDDn=";
    cfg_result_t result = CFG_NONE;

    key[3] = '1' + u;
    if(f_open(&cfg, CONFIG_FILE, FA_READ) != FR_OK) return CFG_NONE;

    // Simple line reader (FF_USE_STRFUNC is off)
    UINT n;
    size_t len = 0;
    char c;
    for(;;) {
        bool eof = (f_read(&cfg, &c, 1, &n) != FR_OK) || (n == 0);
        if(eof || (c == '\n') || (c == '\r')) {
            line[len] = 0;
            trim(line);
            char *p = line;
            while(isspace((unsigned char)*p)) p++;
            if(strncasecmp(p, key, 5) == 0) {
                p += 5;
                while(isspace((unsigned char)*p)) p++;
                if(*p) {
                    strncpy(out, p, outlen - 1);
                    out[outlen - 1] = 0;
                    result = CFG_PATH;
                } else {
                    result = CFG_EMPTY;
                }
            }
            len = 0;
            if(eof || (result != CFG_NONE)) break;
        } else if(len < sizeof(line) - 1) {
            line[len++] = c;
        }
    }
    f_close(&cfg);
    return result;
}

static bool save_config(void) {
    FIL cfg;
    char line[PATH_MAX_LEN + 16];
    UINT n;
    bool ok = true;

    if(f_open(&cfg, CONFIG_FILE, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    for(int u = 0; u < HDD_UNITS; u++) {
        int len = snprintf(line, sizeof(line), "HDD%d=%s\r\n", u + 1, units[u].mounted ? units[u].path : "");
        if((f_write(&cfg, line, len, &n) != FR_OK) || (n != (UINT)len)) ok = false;
    }
    if(f_close(&cfg) != FR_OK) ok = false;
    return ok;
}

static void mount_images(void) {
    static const char *const suffixes[] = { "PO", "HDV", "2MG" };
    char path[PATH_MAX_LEN];

    for(int u = 0; u < HDD_UNITS; u++) {
        switch(configured_path(u, path, sizeof(path))) {
        case CFG_PATH:
            open_image(u, path);
            break;
        case CFG_EMPTY:
            break;
        case CFG_NONE:
            for(unsigned s = 0; s < sizeof(suffixes)/sizeof(suffixes[0]); s++) {
                snprintf(path, sizeof(path), IMAGE_DIR "/HDD%d.%s", u + 1, suffixes[s]);
                if(open_image(u, path)) break;
            }
            break;
        }
    }
}

static void try_mount(void) {
    for(int u = 0; u < HDD_UNITS; u++) close_unit(u);
    if(fs_mounted) f_unmount("");
    fs_mounted = false;

    if(!sd_init()) return;
    if(f_mount(&fatfs, "", 1) != FR_OK) return;
    fs_mounted = true;
    mount_images();
}

void hdd_init(void) {
    if(briel_mode != BRIEL_MODE_Z80_HDD) return;    // leave the SD card alone
    park_unused_vga_pins();
    try_mount();
    retry_deadline = make_timeout_time_ms(2000);
}

// ---------------------------------------------------------------------------
// Core 0: image directory (disk manager support)
// ---------------------------------------------------------------------------

static bool is_image_name(const char *name) {
    const char *dot = strrchr(name, '.');
    if(!dot) return false;
    return (strcasecmp(dot, ".PO") == 0) || (strcasecmp(dot, ".HDV") == 0) || (strcasecmp(dot, ".2MG") == 0);
}

// Find the index'th disk image in IMAGE_DIR (in directory order).
static bool find_image(uint16_t index, FILINFO *info) {
    DIR dir;
    bool found = false;

    if(f_opendir(&dir, IMAGE_DIR) != FR_OK) return false;
    for(;;) {
        if((f_readdir(&dir, info) != FR_OK) || (info->fname[0] == 0)) break;
        if(info->fattrib & (AM_DIR | AM_HID | AM_SYS)) continue;
        if(info->fname[0] == '.') continue;   // macOS "._" resource files etc.
        if(!is_image_name(info->fname)) continue;
        if(index-- == 0) {
            found = true;
            break;
        }
    }
    f_closedir(&dir);
    return found;
}

static void put_info(const char *path, const char *name, uint32_t blocks, bool readonly) {
    uint8_t drive = 0;
    for(int u = 0; u < HDD_UNITS; u++) {
        if(units[u].mounted && (strcasecmp(units[u].path, path) == 0)) drive = u + 1;
    }
    if(blocks > 0xFFFF) blocks = 0xFFFF;

    memset((void *)hdd_buf, 0, sizeof(hdd_buf));
    hdd_buf[0] = drive;
    hdd_buf[1] = readonly ? INFO_RDONLY : 0;
    hdd_buf[2] = blocks & 0xFF;
    hdd_buf[3] = (blocks >> 8) & 0xFF;
    for(int i = 0; (i < HDD_NAME_MAX) && name[i]; i++) {
        hdd_buf[4 + i] = name[i];
    }
}

static uint8_t do_list(uint16_t index) {
    static FILINFO info;
    char path[PATH_MAX_LEN];

    if(!fs_mounted) return PRODOS_NODEV;
    if(!find_image(index, &info)) return PRODOS_NOTFOUND;
    snprintf(path, sizeof(path), IMAGE_DIR "/%s", info.fname);
    put_info(path, info.fname, (uint32_t)(info.fsize / 512), (info.fattrib & AM_RDO) != 0);
    return PRODOS_OK;
}

static uint8_t do_info(int u) {
    if(u >= HDD_UNITS) return PRODOS_BADCMD;
    if(!fs_mounted || !units[u].mounted) return PRODOS_NODEV;
    const char *name = strrchr(units[u].path, '/');
    name = name ? name + 1 : units[u].path;
    put_info(units[u].path, name, units[u].blocks, units[u].readonly);
    return PRODOS_OK;
}

static uint8_t do_mount(int u, uint16_t index) {
    static FILINFO info;
    char path[PATH_MAX_LEN];

    if(u >= HDD_UNITS) return PRODOS_BADCMD;
    if(!fs_mounted) return PRODOS_NODEV;

    if(index == 0xFFFF) {
        close_unit(u);
    } else {
        if(!find_image(index, &info)) return PRODOS_NOTFOUND;
        snprintf(path, sizeof(path), IMAGE_DIR "/%s", info.fname);
        // Never open the same image twice for writing: move it instead
        for(int o = 0; o < HDD_UNITS; o++) {
            if((o != u) && units[o].mounted && (strcasecmp(units[o].path, path) == 0)) close_unit(o);
        }
        if(!open_image(u, path)) return PRODOS_IOERR;
    }

    return save_config() ? PRODOS_OK : PRODOS_IOERR;
}

// ---------------------------------------------------------------------------
// Core 0: block I/O
// ---------------------------------------------------------------------------

static uint8_t do_status(hdd_unit_t *unit) {
    hdd_buf[0] = unit->blocks & 0xFF;
    hdd_buf[1] = (unit->blocks >> 8) & 0xFF;
    return PRODOS_OK;
}

static bool block_io(hdd_unit_t *unit, uint32_t block, bool write) {
    UINT n;
    if(f_lseek(&unit->file, unit->offset + (FSIZE_t)block * 512) != FR_OK) return false;
    if(write) {
        return (f_write(&unit->file, (const void *)hdd_buf, 512, &n) == FR_OK) && (n == 512);
    }
    return (f_read(&unit->file, (void *)hdd_buf, 512, &n) == FR_OK) && (n == 512);
}

// FatFs latches an I/O error inside the FIL, failing every later access.
// Recover from a transient SD error by resetting the card and reopening.
static bool reopen_unit(hdd_unit_t *unit) {
    static char path[PATH_MAX_LEN];
    strcpy(path, unit->path);      // open_image() clears unit->path
    sd_init();
    return open_image((int)(unit - units), path);
}

static uint8_t do_blockio(hdd_unit_t *unit, uint32_t block, bool write) {
    if(write && unit->readonly) return PRODOS_WPROT;
    if(block >= unit->blocks) return PRODOS_IOERR;

    if(!block_io(unit, block, write)) {
        if(!reopen_unit(unit) || !block_io(unit, block, write)) return PRODOS_IOERR;
    }
    if(write) {
        dirty = true;
        sync_deadline = make_timeout_time_ms(1000);
    }
    return PRODOS_OK;
}

// The disk manager utility, served as a read-only drive 1 while armed.
#define UTIL_BLOCKS ((sizeof(hdd_util) + 511) / 512)

static uint8_t do_util(uint8_t cmd, uint32_t block) {
    switch(cmd) {
    case CMD_STATUS:
        hdd_buf[0] = UTIL_BLOCKS;
        hdd_buf[1] = 0;
        return PRODOS_OK;
    case CMD_READ:
        if(block >= UTIL_BLOCKS) return PRODOS_IOERR;
        memset((void *)hdd_buf, 0, sizeof(hdd_buf));
        for(uint32_t i = 0; (i < 512) && ((block * 512 + i) < sizeof(hdd_util)); i++) {
            hdd_buf[i] = hdd_util[block * 512 + i];
        }
        return PRODOS_OK;
    case CMD_WRITE:
    case CMD_FORMAT:
        return PRODOS_WPROT;
    }
    return PRODOS_BADCMD;
}

static void flush_writes(void) {
    for(int u = 0; u < HDD_UNITS; u++) {
        if(units[u].mounted) f_sync(&units[u].file);
    }
    dirty = false;
}

// ---------------------------------------------------------------------------
// Core 0: SmartPort
// ---------------------------------------------------------------------------

// Units reported to SmartPort: up to the highest one with an image, at
// least 2 (the two ProDOS drives).
static int sp_unit_count(void) {
    int n = 2;
    for(int u = 2; u < HDD_UNITS; u++) {
        if(units[u].mounted) n = u + 1;
    }
    return n;
}

// Device status byte (SmartPort STATUS code 0 / DIB)
static uint8_t sp_status_byte(int u, uint32_t *blocks) {
    uint8_t st = 0xA8;              // block device, read and format allowed
    *blocks = 0;
    if(util_armed && (u == 0)) {
        *blocks = UTIL_BLOCKS;
        return st | 0x10 | 0x04;    // online, write protected
    }
    if(fs_mounted && units[u].mounted) {
        *blocks = units[u].blocks;
        st |= 0x10;                 // online
        st |= units[u].readonly ? 0x04 : 0x40;
    } else {
        st |= 0x40;
    }
    return st;
}

static uint8_t sp_status(int unit, uint8_t code, uint16_t *len) {
    int count = sp_unit_count();

    memset((void *)hdd_buf, 0, 32);
    if(unit == 0) {
        if(code != 0) return SP_BADCTL;
        hdd_buf[0] = count;         // number of devices
        hdd_buf[1] = 0x40;          // no interrupt pending
        *len = 8;
        return PRODOS_OK;
    }
    if(unit > count) return PRODOS_NODEV;

    uint32_t blocks;
    hdd_buf[0] = sp_status_byte(unit - 1, &blocks);
    hdd_buf[1] = blocks & 0xFF;
    hdd_buf[2] = (blocks >> 8) & 0xFF;
    hdd_buf[3] = (blocks >> 16) & 0xFF;
    switch(code) {
    case 0:     // device status
        *len = 4;
        return PRODOS_OK;
    case 3: {   // device information block
        char name[17];
        snprintf(name, sizeof(name), "BRIEL HDD %d", unit);
        size_t n = strlen(name);
        hdd_buf[4] = n;
        memset((void *)(hdd_buf + 5), ' ', 16);
        memcpy((void *)(hdd_buf + 5), name, n);
        hdd_buf[21] = 0x02;         // type: hard disk
        hdd_buf[22] = 0x00;         // subtype
        hdd_buf[23] = 0x01;         // firmware version 1.0
        hdd_buf[24] = 0x00;
        *len = 25;
        return PRODOS_OK;
    }
    }
    return SP_BADCTL;
}

static uint8_t do_smartport(uint8_t cmd, uint16_t *len) {
    static const uint8_t pcounts[] = { 3, 3, 3, 1, 3, 1 };
    uint8_t pcount = hdd_param[0];
    int unit = hdd_param[1];
    uint32_t block = hdd_param[4] | (hdd_param[5] << 8) | ((uint32_t)hdd_param[6] << 16);

    if(cmd > SP_INIT) return PRODOS_BADCMD;   // also extended and char cmds
    if(pcount != pcounts[cmd]) return SP_BADPCNT;

    switch(cmd) {
    case SP_STATUS:
        return sp_status(unit, hdd_param[4], len);
    case SP_INIT:
        return (unit == 0) ? PRODOS_OK : SP_BADUNIT;
    case SP_CONTROL:
        if(unit > sp_unit_count()) return PRODOS_NODEV;
        return (hdd_param[4] == 0) ? PRODOS_OK : SP_BADCTL;   // 0 = reset
    }

    // Block commands
    if(unit == 0) return SP_BADUNIT;
    if(unit > sp_unit_count()) return PRODOS_NODEV;
    int u = unit - 1;
    if(util_armed && (u == 0)) {
        uint8_t result = do_util(cmd, block);
        if((cmd == SP_READBLOCK) && (result == PRODOS_OK)) *len = 512;
        return result;
    }
    if(!fs_mounted || !units[u].mounted) return SP_OFFLINE;
    hdd_unit_t *uptr = &units[u];
    switch(cmd) {
    case SP_READBLOCK:
    case SP_WRITEBLOCK: {
        if(block >= uptr->blocks) return SP_BADBLOCK;
        uint8_t result = do_blockio(uptr, block, cmd == SP_WRITEBLOCK);
        if((cmd == SP_READBLOCK) && (result == PRODOS_OK)) *len = 512;
        return result;
    }
    case SP_FORMAT:
        return uptr->readonly ? PRODOS_WPROT : PRODOS_OK;
    }
    return PRODOS_BADCMD;
}

// ---------------------------------------------------------------------------
// Core 0: command dispatch
// ---------------------------------------------------------------------------

// ProDOS block driver command (drive 1/2 of the slot)
static uint8_t do_prodos(uint8_t cmd, uint16_t *len) {
    uint8_t unitbyte = hdd_param[0];
    int u = (unitbyte >> 7) & 1;
    uint32_t block = hdd_param[1] | ((uint32_t)hdd_param[2] << 8);
    hdd_unit_t *unit = &units[u];
    uint8_t result;

    if(unitbyte & UNIT_ARM) util_armed = true;

    if(util_armed && (u == 0)) {
        result = do_util(cmd, block);
    } else if(!fs_mounted || !unit->mounted) {
        result = PRODOS_NODEV;
    } else {
        switch(cmd) {
        case CMD_STATUS: result = do_status(unit); break;
        case CMD_READ:   result = do_blockio(unit, block, false); break;
        case CMD_WRITE:  result = do_blockio(unit, block, true); break;
        case CMD_FORMAT: result = unit->readonly ? PRODOS_WPROT : PRODOS_OK; break;
        default:         result = PRODOS_BADCMD; break;
        }
    }

    if((cmd == CMD_READ) && (result == PRODOS_OK)) {
        // Boot read: an empty block 0 is not bootable, so let the ROM
        // carry on with the next slot instead of jumping into zeros
        if((unitbyte & UNIT_BOOT) && (hdd_buf[0] == 0)) return PRODOS_IOERR;
        *len = 512;
    }
    return result;
}

void hdd_task(void) {
    if(briel_mode != BRIEL_MODE_Z80_HDD) return;
    if(!hdd_pending) {
        // Idle housekeeping
        if(dirty && time_reached(sync_deadline)) {
            flush_writes();
        }
        if(!fs_mounted && time_reached(retry_deadline)) {
            // Card inserted after power-on?
            try_mount();
            retry_deadline = make_timeout_time_ms(2000);
        }
        return;
    }

    __dmb();
    uint8_t cmd = hdd_cmd;
    volatile uint8_t *io = hdd_io;
    int u = hdd_param[0];
    uint16_t index = hdd_param[1] | (hdd_param[2] << 8);
    uint16_t len = 0;      // bytes the ROM copies into the caller's buffer
    uint8_t result;

    if(cmd & CMD_SMARTPORT) {
        result = do_smartport(cmd & 0x7F, &len);
    } else if(cmd >= CMD_ARM) {
        switch(cmd) {
        case CMD_ARM:    util_armed = true;  result = PRODOS_OK; break;
        case CMD_DISARM: util_armed = false; result = PRODOS_OK; break;
        case CMD_LIST:   result = do_list(index); break;
        case CMD_INFO:   result = do_info(u); break;
        case CMD_MOUNT:  result = do_mount(u, index); break;
        case CMD_RESCAN:
            if(dirty) flush_writes();
            try_mount();
            result = fs_mounted ? PRODOS_OK : PRODOS_NODEV;
            break;
        default:         result = PRODOS_BADCMD; break;
        }
    } else {
        result = do_prodos(cmd, &len);
    }

    // Present the first data byte and the copy length, re-arm command
    // handling, then release the busy flag last: the 6502 only issues its
    // next command after it has seen the status change.
    hdd_data_ptr = 0;
    hdd_readmode = true;
    io[HDD_REG_DATA] = hdd_buf[0];
    io[HDD_REG_PARM] = len >> 8;      // whole pages
    io[HDD_REG_RST] = len & 0xFF;     // plus this many bytes
    hdd_pending = false;
    __dmb();
    io[HDD_REG_CMD] = result;
}
