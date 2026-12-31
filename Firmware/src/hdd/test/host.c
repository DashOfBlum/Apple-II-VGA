// Host-side harness for the HDD firmware (hdd.c + diskio.c + FatFs).
//
// Built as a shared library and driven from Python (test_hdd.py), which
// runs the real 6502 slot ROM and disk manager in the py65 emulator.
// The "SD card" is a FAT-formatted image file on the host.

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "ff.h"
#include "common/config.h"
#include "hdd/hdd.h"
#include "hdd/sdspi.h"

volatile uint8_t apple_memory[64 * 1024];
int64_t host_time_offset_us = 0;

// ---- SD card emulation (replaces sdspi.c) --------------------------------

static FILE *card;
static bool card_inited;
static uint32_t card_sectors;
static int card_fail_after = -1;   // inject I/O errors after N transfers
static bool card_fail_once;

bool sd_init(void) {
    card_inited = (card != NULL);
    return card_inited;
}
bool sd_present(void) { return card_inited; }
uint32_t sd_sector_count(void) { return card_sectors; }

static bool fail_now(void) {
    if(card_fail_after < 0) return false;
    if(card_fail_after == 0) {
        if(card_fail_once) card_fail_after = -1;
        return true;
    }
    card_fail_after--;
    return false;
}

bool sd_read_block(uint32_t lba, uint8_t *buf) {
    if(!card_inited || lba >= card_sectors || fail_now()) return false;
    fseek(card, (long)lba * 512, SEEK_SET);
    return fread(buf, 1, 512, card) == 512;
}
bool sd_write_block(uint32_t lba, const uint8_t *buf) {
    if(!card_inited || lba >= card_sectors || fail_now()) return false;
    fseek(card, (long)lba * 512, SEEK_SET);
    return fwrite(buf, 1, 512, card) == 512;
}
bool sd_sync(void) {
    if(!card_inited) return false;
    fflush(card);
    return true;
}

// ---- API for the Python test -----------------------------------------

int host_insert_card(const char *path) {
    if(card) fclose(card);
    card = fopen(path, "r+b");
    if(!card) return -1;
    fseek(card, 0, SEEK_END);
    card_sectors = (uint32_t)(ftell(card) / 512);
    card_inited = false;
    return 0;
}

void host_remove_card(void) {
    if(card) fclose(card);
    card = NULL;
    card_inited = false;
}

// Fail every transfer after n good ones (once=0), or just one (once=1)
void host_fail_after(int n, int once) { card_fail_after = n; card_fail_once = once; }
void host_advance_ms(int ms) { host_time_offset_us += (int64_t)ms * 1000; }

// Direct FatFs access for preparing/inspecting the card. host_mount() is
// only for preparing the card before hdd_init(); after that these helpers
// share the firmware's mounted volume (FF_VOLUMES is 1).
static FATFS hostfs;

int host_mount(void) {
    sd_init();
    return f_mount(&hostfs, "", 1);
}

int host_mkdir(const char *path) {
    FRESULT r = f_mkdir(path);
    return (r == FR_EXIST) ? 0 : r;
}

int host_write_file(const char *path, const uint8_t *data, uint32_t len) {
    FIL f;
    UINT n;
    FRESULT r = f_open(&f, path, FA_WRITE | FA_CREATE_ALWAYS);
    if(r) return r;
    r = f_write(&f, data, len, &n);
    f_close(&f);
    if(r) return r;
    return (n == len) ? 0 : -1;
}

// Returns bytes read, or -1
int host_read_file(const char *path, uint32_t offset, uint8_t *data, uint32_t len) {
    FIL f;
    UINT n;
    if(f_open(&f, path, FA_READ)) return -1;
    if(f_lseek(&f, offset)) { f_close(&f); return -1; }
    if(f_read(&f, data, len, &n)) { f_close(&f); return -1; }
    f_close(&f);
    return (int)n;
}

// Emulate one Apple II bus cycle to the card's $C0nC-$C0nF registers, the
// way core 1 handles it: reads return the current register value and then
// let hdd_businterface() update it.
uint8_t host_bus(uint16_t address, int write, uint8_t data) {
    uint32_t value = ((uint32_t)address << 10) | data;
    uint8_t rv = 0;
    if(!write) {
        rv = apple_memory[address];
        value |= 1u << (CONFIG_PIN_APPLEBUS_RW - CONFIG_PIN_APPLEBUS_DATA_BASE);
    }
    hdd_businterface(address, value);
    return rv;
}

uint8_t host_peek(uint16_t address) { return apple_memory[address]; }

// ---- GPIO and the VGA red channel (for modeswitch.c) -----------------------
//
// VGA pin 1 joins GP20 (2K), GP21 (1K) and GP22 (510R). The test chooses what
// pin 1 is wired to and how strong the RP2040's internal pulls are; gpio_get()
// solves the node voltage and applies the RP2040 input thresholds. A voltage
// between VIL and VIH counts as an ambiguous read.

#include <math.h>
#include "hardware/gpio.h"

#define VDD 3.3
#define VIL 0.8
#define VIH 2.0

typedef struct { bool out, level, up, down; } pin_t;
static pin_t pins[30];
static double pull_ohms = 50000;
static double switch_ohms = INFINITY;  // pin 1 to ground: INFINITY = open
static int ambiguous_reads;
static const double red_r[30] = { [20] = 2000, [21] = 1000, [22] = 510 };

void host_gpio_reset(double pull) {
    pull_ohms = pull;
    ambiguous_reads = 0;
    for(int i = 0; i < 30; i++) pins[i] = (pin_t){ .down = true };  // RP2040 reset default
}
void host_set_switch(double ohms) { switch_ohms = (ohms < 0) ? INFINITY : ohms; }
int host_ambiguous_reads(void) { return ambiguous_reads; }
int host_pin_state(unsigned pin) {   // bit 0 out, 1 level, 2 up, 3 down
    return pins[pin].out | (pins[pin].level << 1) | (pins[pin].up << 2) | (pins[pin].down << 3);
}

void gpio_init(unsigned p) { pins[p].out = false; pins[p].level = false; }
void gpio_set_dir(unsigned p, int out) { pins[p].out = out; }
void gpio_put(unsigned p, int v) { pins[p].level = v; }
void gpio_pull_up(unsigned p) { pins[p].up = true; pins[p].down = false; }
void gpio_pull_down(unsigned p) { pins[p].up = false; pins[p].down = true; }
void gpio_disable_pulls(unsigned p) { pins[p].up = pins[p].down = false; }

// Thevenin view of one GPIO's branch into the node: resistance and voltage
static bool branch(int p, double *r, double *v) {
    if(pins[p].out) { *r = red_r[p]; *v = pins[p].level ? VDD : 0; return true; }
    if(pins[p].up)   { *r = red_r[p] + pull_ohms; *v = VDD; return true; }
    if(pins[p].down) { *r = red_r[p] + pull_ohms; *v = 0;   return true; }
    return false;
}

bool gpio_get(unsigned p) {
    if(pins[p].out) return pins[p].level;
    if(red_r[p] == 0) return false;                  // not modelled

    double g = 0, i = 0, r, v;
    for(int q = 20; q <= 22; q++) {
        if(branch(q, &r, &v)) { g += 1 / r; i += v / r; }
    }
    if(isfinite(switch_ohms)) g += 1 / fmax(switch_ohms, 0.01);
    double vin;
    if(g == 0) {
        vin = NAN;                                   // floating
    } else {
        double node = i / g;
        vin = node;
        if(branch(p, &r, &v)) vin = node + (v - node) * red_r[p] / r;
    }
    if(!(vin <= VIL) && !(vin >= VIH)) { ambiguous_reads++; return false; }
    return vin >= VIH;
}
