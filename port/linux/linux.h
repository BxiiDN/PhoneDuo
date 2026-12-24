#ifndef PHONEDUO_LINUX_H
#define PHONEDUO_LINUX_H
/* Included ahead of every engine file in the Linux arm64 test build (-include): Darwin spellings of things Linux has. */
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <time.h>

#define F_NOCACHE (-1)       /* fcntl answers EINVAL, as for any command it does not have */
#define F_BARRIERFSYNC (-1)
#define F_PUNCHHOLE 0x7001
struct fpunchhole { unsigned fp_flags, reserved; off_t fp_offset, fp_length; };
#define MADV_FREE_REUSABLE MADV_DONTNEED
#define MADV_FREE_REUSE MADV_NORMAL

static inline int pthread_cond_timedwait_relative_np(pthread_cond_t *c, pthread_mutex_t *mu, const struct timespec *rel) {
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_sec += rel->tv_sec, t.tv_nsec += rel->tv_nsec;
    if (t.tv_nsec >= 1000000000L) t.tv_sec++, t.tv_nsec -= 1000000000L;
    return pthread_cond_timedwait(c, mu, &t);
}

/* Holes in the file under guest RAM (the balloon), which Linux makes with fallocate. */
#include <errno.h>
#include <stdarg.h>
#include <unistd.h>
static inline int phoneduo_fcntl(int fd, int cmd, ...) {
    va_list ap;
    va_start(ap, cmd);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    if (cmd == F_PUNCHHOLE) {
        const struct fpunchhole *h = arg;
        return fallocate(fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, h->fp_offset, h->fp_length);
    }
    if (cmd < 0) return errno = EINVAL, -1;
    return fcntl(fd, cmd, arg);
}
#define fcntl(fd, ...) phoneduo_fcntl(fd, __VA_ARGS__, NULL)

#ifdef PHONEDUO_SPLIT_JIT
/* The split JIT shape (one executable view, one writable) needs shared memory here: jit_region.c's mapping comes from a memfd. */
static int phoneduo_split_fd = -1;
static inline void *phoneduo_mmap(void *at, size_t n, int prot, int flags, int fd, off_t off) {
    if (prot & PROT_EXEC) return mmap(at, n, prot, flags, fd, off); /* the single-mapping shape */
    if (phoneduo_split_fd >= 0) close(phoneduo_split_fd);
    phoneduo_split_fd = memfd_create("jit", 0);
    if (phoneduo_split_fd < 0 || ftruncate(phoneduo_split_fd, (off_t)n) != 0) return MAP_FAILED;
    return mmap(at, n, prot, MAP_SHARED, phoneduo_split_fd, off);
}
#endif
#endif
