#ifndef PHONEDUO_LINUX_MACH_H
#define PHONEDUO_LINUX_MACH_H
/* The few Mach names the engine uses, for Linux arm64 test builds only: nothing here ships in the app.
   Ports are inert, a thread always reads as running, and calls Linux has no counterpart for fail, so the
   engine takes the fallback it already has (plain mmap for guest RAM, one mapping for JIT memory). */
#include <pthread.h>
#include <stdint.h>
#include <sys/mman.h>

typedef int kern_return_t;
typedef unsigned mach_port_t;
typedef mach_port_t task_t;
typedef unsigned mach_msg_type_number_t;
typedef unsigned long vm_address_t;
typedef unsigned long vm_size_t;
typedef uint64_t memory_object_size_t;
typedef int vm_prot_t;
#define KERN_SUCCESS 0
#define KERN_FAILURE 5
#define MACH_PORT_NULL 0u
#define TASK_NULL 0u
#define VM_FLAGS_ANYWHERE 1
#define VM_FLAGS_OVERWRITE 0x4000
#define VM_INHERIT_NONE 2
#define VM_PROT_READ 1
#define VM_PROT_WRITE 2
#ifndef FALSE
#define FALSE 0
#endif
#ifndef MAP_JIT
#define MAP_JIT 0 /* Linux: one read-write-execute mapping */
#endif

typedef struct { int seconds, microseconds; } time_value_t;
typedef struct {
    time_value_t user_time, system_time;
    int cpu_usage, policy, run_state, flags, suspend_count, sleep_time;
} thread_basic_info_data_t;
typedef void *thread_info_t;
#define THREAD_BASIC_INFO 3
#define THREAD_BASIC_INFO_COUNT 10
#define TH_STATE_RUNNING 1

static inline mach_port_t mach_thread_self(void) { return 1; }
static inline mach_port_t mach_task_self(void) { return 1; }
static inline kern_return_t mach_port_deallocate(mach_port_t t, mach_port_t p) { (void)t, (void)p; return KERN_SUCCESS; }
static inline kern_return_t thread_info(mach_port_t t, int flavor, thread_info_t out, mach_msg_type_number_t *n) {
    (void)t, (void)flavor, (void)n;
    *(thread_basic_info_data_t *)out = (thread_basic_info_data_t){.run_state = TH_STATE_RUNNING};
    return KERN_SUCCESS;
}
static inline kern_return_t vm_allocate(mach_port_t t, vm_address_t *a, vm_size_t n, int f) { (void)t, (void)a, (void)n, (void)f; return KERN_FAILURE; }
static inline kern_return_t vm_deallocate(mach_port_t t, vm_address_t a, vm_size_t n) { (void)t, (void)a, (void)n; return KERN_FAILURE; }
static inline kern_return_t vm_map(mach_port_t t, vm_address_t *a, vm_size_t n, vm_size_t mask, int f, mach_port_t e, uint64_t off, int copy,
                                   vm_prot_t cur, vm_prot_t max, int inherit) {
    (void)t, (void)a, (void)n, (void)mask, (void)f, (void)e, (void)off, (void)copy, (void)cur, (void)max, (void)inherit;
    return KERN_FAILURE;
}
static inline kern_return_t vm_remap(mach_port_t t, vm_address_t *a, vm_size_t n, vm_size_t mask, int f, mach_port_t src, vm_address_t from,
                                     int copy, vm_prot_t *cur, vm_prot_t *max, int inherit) {
    (void)t, (void)mask, (void)f, (void)src, (void)from, (void)copy, (void)inherit;
#ifdef PHONEDUO_SPLIT_JIT /* jit_region.c: the executable half came from linux.h's memfd, so map that again */
    void *p = phoneduo_split_fd < 0 ? MAP_FAILED : mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, phoneduo_split_fd, 0);
    if (p == MAP_FAILED) return KERN_FAILURE;
    *a = (vm_address_t)p, *cur = *max = VM_PROT_READ | VM_PROT_WRITE;
    return KERN_SUCCESS;
#else
    (void)a, (void)n, (void)cur, (void)max;
    return KERN_FAILURE;
#endif
}
static inline kern_return_t mach_make_memory_entry_64(mach_port_t t, memory_object_size_t *n, uint64_t off, int prot, mach_port_t *e, mach_port_t parent) {
    (void)t, (void)n, (void)off, (void)prot, (void)e, (void)parent;
    return KERN_FAILURE;
}
#endif
#ifdef PHONEDUO_SPLIT_JIT
#define mmap phoneduo_mmap /* jit_region.c only, and only after the inline functions above it */
#endif
