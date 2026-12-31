// Host-side stand-in for the parts of pico/stdlib.h used by hdd/*.c
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

typedef unsigned int uint;
typedef uint64_t absolute_time_t;

#define __time_critical_func(f) f
#define __noinline __attribute__((noinline))

static inline absolute_time_t get_absolute_time(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + ts.tv_nsec / 1000;
}
extern int64_t host_time_offset_us; // lets tests skip ahead in time
static inline absolute_time_t host_now(void) { return get_absolute_time() + host_time_offset_us; }
static inline absolute_time_t make_timeout_time_ms(uint32_t ms) { return host_now() + (uint64_t)ms * 1000; }
static inline bool time_reached(absolute_time_t t) { return host_now() >= t; }
static inline uint32_t to_ms_since_boot(absolute_time_t t) { return (uint32_t)(t / 1000); }
static inline void sleep_us(uint64_t us) { (void)us; }
