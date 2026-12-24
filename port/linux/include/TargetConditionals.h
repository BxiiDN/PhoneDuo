#ifndef PHONEDUO_LINUX_TARGETCONDITIONALS_H
#define PHONEDUO_LINUX_TARGETCONDITIONALS_H
/* Linux test builds take the macOS shape of the engine: it owns its JIT memory. */
#define TARGET_OS_OSX 1
#define TARGET_OS_IPHONE 0
#endif
