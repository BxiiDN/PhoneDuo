#ifndef PHONEDUO_LINUX_OSCACHECONTROL_H
#define PHONEDUO_LINUX_OSCACHECONTROL_H
#include <stddef.h>
static inline void sys_icache_invalidate(void *start, size_t n) { __builtin___clear_cache((char *)start, (char *)start + n); }
static inline void pthread_jit_write_protect_np(int on) { (void)on; }
#endif
