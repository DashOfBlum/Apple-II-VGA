// Card mode switch on VGA pin 1 (see modeswitch.h).
//
// VGA pin 1 is the junction of three resistors: GP22-510R, GP21-1K and
// GP20-2K. Two probes tell the three switch positions apart:
//
//   A: weak internal pull-up (50-80K) on GP22, GP20/21 floating.
//      Open: high. 4.7K or short to ground: low (<= 0.3 V).
//   B: drive GP21 high (through its 1K), read GP22.
//      Open: high. 4.7K: high (2.7 V). Short: low.
//
// Anything from about 2.2K to 10K works for the middle position.
//
// A VGA monitor (75 ohm termination) reads like a short: mode 1.

#include <pico/stdlib.h>
#include <hardware/gpio.h>
#include <hardware/sync.h>
#include "common/config.h"
#include "hdd/modeswitch.h"

#define SW_SENSE  22    // 510R to VGA pin 1
#define SW_DRIVE  21    // 1K to VGA pin 1
#define SW_OTHER  20    // 2K to VGA pin 1

volatile briel_mode_t briel_mode = BRIEL_MODE_Z80_HDD;

static void float_pin(uint pin) {
    gpio_init(pin);                 // input
    gpio_disable_pulls(pin);        // the reset default is a pull-down
}

// Majority of several reads, after letting the cable capacitance settle
static bool read_sense(void) {
    int high = 0;
    sleep_us(500);
    for(int i = 0; i < 5; i++) {
        if(gpio_get(SW_SENSE)) high++;
        sleep_us(20);
    }
    return high >= 3;
}

briel_mode_t briel_read_mode_switch(void) {
    float_pin(SW_SENSE);
    float_pin(SW_DRIVE);
    float_pin(SW_OTHER);

    // Probe A: is anything pulling pin 1 to ground?
    gpio_pull_up(SW_SENSE);
    bool a = read_sense();

    // Probe B: is it a hard short, or only 4.7K?
    gpio_put(SW_DRIVE, 1);
    gpio_set_dir(SW_DRIVE, GPIO_OUT);
    bool b = read_sense();

    float_pin(SW_DRIVE);
    float_pin(SW_SENSE);

    if(a) return BRIEL_MODE_Z80_HDD;    // open
    if(b) return BRIEL_MODE_Z80;        // 4.7K to ground
    return BRIEL_MODE_OFF;              // shorted (or a VGA monitor)
}

void briel_card_off(void) {
    // Data buffer direction: Apple bus -> Pico (never drive the bus)
    gpio_init(CONFIG_PIN_APPLEBUS_CONTROL_BASE);
    gpio_put(CONFIG_PIN_APPLEBUS_CONTROL_BASE, 0);
    gpio_set_dir(CONFIG_PIN_APPLEBUS_CONTROL_BASE, GPIO_OUT);
    // Output enables of the data, address-low and address-high buffers
    for(uint pin = CONFIG_PIN_APPLEBUS_CONTROL_BASE + 1; pin <= CONFIG_PIN_APPLEBUS_CONTROL_BASE + 3; pin++) {
        gpio_init(pin);
        gpio_put(pin, 1);
        gpio_set_dir(pin, GPIO_OUT);
    }
    for(;;) __wfi();
}
