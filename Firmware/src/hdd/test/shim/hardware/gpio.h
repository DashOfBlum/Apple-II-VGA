#pragma once
#define GPIO_IN 0
#define GPIO_OUT 1
static inline void gpio_init(unsigned p) { (void)p; }
static inline void gpio_set_dir(unsigned p, int d) { (void)p; (void)d; }
static inline void gpio_disable_pulls(unsigned p) { (void)p; }
