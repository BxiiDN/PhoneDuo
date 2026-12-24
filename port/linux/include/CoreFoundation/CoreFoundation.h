#ifndef PHONEDUO_LINUX_COREFOUNDATION_H
#define PHONEDUO_LINUX_COREFOUNDATION_H
/* No layer is ever attached on Linux: the reference count has nothing to count. */
typedef const void *CFTypeRef;
static inline CFTypeRef CFRetain(CFTypeRef t) { return t; }
static inline void CFRelease(CFTypeRef t) { (void)t; }
#endif
