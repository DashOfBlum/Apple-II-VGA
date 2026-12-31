// Host-side stand-in for hardware/gpio.h, backed by the electrical model of
// the VGA red channel in host.c (used by modeswitch.c and hdd.c)
#pragma once
#include <stdbool.h>
#define GPIO_IN 0
#define GPIO_OUT 1
void gpio_init(unsigned pin);
void gpio_set_dir(unsigned pin, int out);
void gpio_put(unsigned pin, int value);
bool gpio_get(unsigned pin);
void gpio_pull_up(unsigned pin);
void gpio_pull_down(unsigned pin);
void gpio_disable_pulls(unsigned pin);
