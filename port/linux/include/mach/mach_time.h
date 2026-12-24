#ifndef PHONEDUO_LINUX_MACH_TIME_H
#define PHONEDUO_LINUX_MACH_TIME_H
#include <stdint.h>
#include <time.h>
/* The engine takes this as the guest's 24 MHz counter. */
static inline uint64_t mach_absolute_time(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 24000000u + (uint64_t)ts.tv_nsec * 24u / 1000u;
}
typedef struct { uint32_t numer, denom; } mach_timebase_info_data_t;
static inline int mach_timebase_info(mach_timebase_info_data_t *t) { return t->numer = 125, t->denom = 3, 0; } /* 24 MHz in ns */
#endif
