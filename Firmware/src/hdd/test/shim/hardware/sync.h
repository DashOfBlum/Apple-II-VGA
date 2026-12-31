#pragma once
#define __dmb() __sync_synchronize()
static inline void __wfi(void) {}
