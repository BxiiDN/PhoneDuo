#ifndef PHONEDUO_LINUX_OS_LOCK_H
#define PHONEDUO_LINUX_OS_LOCK_H
#include <pthread.h>
typedef pthread_mutex_t os_unfair_lock;
#define OS_UNFAIR_LOCK_INIT (pthread_mutex_t) PTHREAD_MUTEX_INITIALIZER
#define os_unfair_lock_lock pthread_mutex_lock
#define os_unfair_lock_unlock pthread_mutex_unlock
#endif
