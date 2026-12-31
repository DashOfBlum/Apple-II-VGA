#pragma once

// Card mode switch for the Briel board: an optional 3-position switch on
// VGA pin 1 (the otherwise unused red line; usually wired to the pads of a
// removed VGA connector), read once at power-on.
//
//   VGA pin 1 (red)            Mode
//   ---------------------      ----------------------------------------
//   shorted to ground          1: card disabled (never drives the bus)
//   4.7K to ground             2: Z80 Applicard only (no slot ROM, no SD)
//   open / nothing plugged in  3: Z80 Applicard + SmartPort hard disk
//
// Pin 1 joins GP22 (510R), GP21 (1K) and GP20 (2K) through the VGA DAC
// resistors, so the firmware can probe it from those GPIOs.

typedef enum {
    BRIEL_MODE_OFF     = 1,
    BRIEL_MODE_Z80     = 2,
    BRIEL_MODE_Z80_HDD = 3,
} briel_mode_t;

// The mode chosen at power-on (BRIEL_MODE_Z80_HDD until read)
extern volatile briel_mode_t briel_mode;

// Probe the switch. Leaves GP20-22 as inputs with no pulls.
briel_mode_t briel_read_mode_switch(void);

// Mode 1: keep the bus transceivers off and idle forever. Never returns.
void briel_card_off(void) __attribute__((noreturn));
