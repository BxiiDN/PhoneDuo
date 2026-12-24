#ifndef PHONEDUO_LINUX_MACH_ERROR_H
#define PHONEDUO_LINUX_MACH_ERROR_H
static inline const char *mach_error_string(int kr) { return kr ? "not available on Linux" : "ok"; }
#endif
