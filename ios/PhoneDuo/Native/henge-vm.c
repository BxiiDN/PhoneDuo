/* The bridge between the app (Swift) and the engine (host/vm.h). */
#include "henge-vm.h"

#include <os/proc.h>
#include <TargetConditionals.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "dispatch.h"
#include "dns_proxy.h"
#include "henge-ios-jit.h"
#include "klog.h"
#include "net_slirp.h"
#include "pvg_lite.h"
#include "usb_host.h"
#include "vm.h"
#include "vphone.h"

HENGE_EXPORT HengeDualMapping *henge_ios_jit_get_mapping(void);

static _Atomic int state;
static int exit_reason, exit_outcome;
static pthread_rwlock_t api_lock = PTHREAD_RWLOCK_INITIALIZER;
static _Atomic uint64_t generation;
static uint64_t stopped_blocks, stopped_tx, stopped_rx;
static _Atomic int usb_users; /* threads inside a transfer: the machine is not released under them */
static pthread_mutex_t klog_mu = PTHREAD_MUTEX_INITIALIZER;
static HvKlog klog;
static const char *exit_description(void);
static int lock_running(void);

/* api_lock held for writing and state no longer 1, so no new transfer starts; those waiting end as "gone". */
static void release_machine(void) {
    HvVmapple *b = hv_vm_board();
    if (b && b->vusb) {
        while (atomic_load(&usb_users)) {
            hv_vusb_set_online(b->vusb, 0);
            usleep(1000);
        }
    }
    pthread_mutex_lock(&klog_mu);
    klog = (HvKlog){0};
    pthread_mutex_unlock(&klog_mu);
    hv_vm_destroy();
}

static void on_exit(int reason) {
    pthread_rwlock_wrlock(&api_lock);
    state = 3;
    exit_reason = reason;
    int halt = hv_vm_cpu(0)->halted;
    exit_outcome = HENGE_VM_OUTCOME_ERROR;
    if (reason == HV_EXIT_HALT) switch (halt) {
    case HV_HALT_SHUTDOWN: exit_outcome = HENGE_VM_OUTCOME_SHUTDOWN; break;
    case HV_HALT_RESET: exit_outcome = HENGE_VM_OUTCOME_RESTART; break;
    case HV_HALT_HOST: exit_outcome = HENGE_VM_OUTCOME_HOST_STOP; break;
    case HV_HALT_PANIC: exit_outcome = HENGE_VM_OUTCOME_PANIC; break;
    }
    stopped_blocks = hv_vm_machine()->stats.blocks;
    stopped_tx = hv_net_tx_frames;
    stopped_rx = hv_net_rx_frames;
    release_machine();
    state = 2;
    fprintf(stderr, "henge: the machine stopped (%s, halt reason %d); CPU threads ended, disks flushed, machine released\n",
            exit_description(), halt);
    pthread_rwlock_unlock(&api_lock);
}

/* Holds api_lock through creation so the UI's readers cannot see a partial board. */
static int begin_start(char *err, size_t errlen) {
    pthread_rwlock_wrlock(&api_lock);
    if (state != 0 && state != 2) {
        snprintf(err, errlen, "Another virtual iPhone is still running or finishing its shutdown.");
        pthread_rwlock_unlock(&api_lock);
        return -1;
    }
    state = 3;
    return 0;
}

static int failed_start(void) {
    release_machine();
    state = 0;
    pthread_rwlock_unlock(&api_lock);
    return -1;
}

int henge_vm_start(const HengeVmConfig *cfg, char *err, size_t errlen) {
    { extern void hv_prof_ios_start(void); hv_prof_ios_start(); }
    if (begin_start(err, errlen)) return -1;
    HengeDualMapping *jit = henge_ios_jit_get_mapping();
    if (!jit || !jit->rw_addr) {
        snprintf(err, errlen, "There is no JIT memory. Turn on JIT first.");
        return failed_start();
    }
    HvVmConfig c = {.boot = cfg->boot, .boot_len = cfg->boot_len, .boot_address = cfg->boot_address, .boot_stack = cfg->boot_stack,
                    .board_id = cfg->board_id, .disk = cfg->disk, .aux = cfg->aux, .ecid = cfg->ecid, .seed = cfg->ecid,
                    .ram_mb = cfg->ram_mb, .ncpus = cfg->cpus, .log = 1, .no_net = !cfg->network, .no_sound = !cfg->sound, .usb_port = 1,
                    .jit_rx = jit->rx_addr, .jit_rw = jit->rw_addr, .jit_bytes = jit->size};
    fprintf(stderr, "henge: starting a virtual iPhone with %d CPUs, %llu MB RAM, a %zu MB JIT region\n", cfg->cpus,
            (unsigned long long)cfg->ram_mb, jit->size >> 20);
    if (hv_vm_create(&c, err, errlen) != 0) return failed_start();
    pthread_mutex_lock(&klog_mu);
    klog = (HvKlog){.ram = hv_vm_board()->ram, .ram_base = VMAPPLE_MEM, .ram_size = hv_vm_board()->ram_size};
    pthread_mutex_unlock(&klog_mu);
    stopped_blocks = stopped_tx = stopped_rx = 0;
    exit_reason = exit_outcome = 0;
    state = 1;
    if (hv_vm_start(1, on_exit) != 0) {
        state = 3;
        snprintf(err, errlen, "There are not enough resources to start the guest's CPU threads.");
        return failed_start();
    }
    atomic_fetch_add(&generation, 1);
    pthread_rwlock_unlock(&api_lock);
    return 0;
}

int henge_vm_pause(void) {
    if (state == 4) return 0;
    if (!lock_running()) return -1;
    /* It may stop by itself at the same moment: on_exit takes it from here once the lock is free. */
    int r = hv_vm_pause();
    if (r == 0) state = 4;
    pthread_rwlock_unlock(&api_lock);
    return r;
}

int henge_vm_continue(void) {
    pthread_rwlock_wrlock(&api_lock);
    if (state != 4) {
        pthread_rwlock_unlock(&api_lock);
        return -1;
    }
    state = 1;
    int r = hv_vm_continue();
    if (r != 0) {
        /* No threads for its CPUs: it cannot run on. Release it, as a stop would. */
        release_machine();
        exit_outcome = HENGE_VM_OUTCOME_ERROR;
        state = 2;
    }
    pthread_rwlock_unlock(&api_lock);
    return r;
}

/* VZMacAuxiliaryStorage's new file: a 64-byte header, the rest zero (32 MB + 16 KB). */
int henge_make_aux(const char *path) {
    static const unsigned char header[24] = {0xa5, 0xd5, 0xb3, 0xfe, 0x97, 0xad, 0x1d, 0x27, 1, 0, 0, 0, 0, 0, 0, 0,
                                             1, 0, 0, 0, 0, 0, 0, 0};
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return -1;
    int ok = write(fd, header, sizeof header) == (ssize_t)sizeof header && ftruncate(fd, 33570816) == 0;
    close(fd);
    return ok ? 0 : -1;
}

/* ---- The USB device port, for restore mode. Blocking calls, any thread but the main one. ---- */
static HvVirtioUsb *usb_begin(void) {
    if (!lock_running()) return NULL;
    HvVirtioUsb *d = hv_vm_board()->vusb;
    if (d) atomic_fetch_add(&usb_users, 1);
    pthread_rwlock_unlock(&api_lock);
    return d;
}
static int usb_end(int r) { atomic_fetch_sub(&usb_users, 1); return r; }

int henge_usb_wait_online(int timeout_ms) {
    for (int t = 0; t < timeout_ms; t += 100) { /* in slices, so a machine that stops is noticed */
        HvVirtioUsb *d = usb_begin();
        if (!d) return HV_USB_EGONE;
        if (usb_end(hv_usb_wait_online(d, 90) >= 0)) return 0;
    }
    return HV_USB_ETIMEOUT;
}
int henge_usb_reset(void) {
    HvVirtioUsb *d = usb_begin();
    return d ? usb_end(hv_usb_reset(d, 5000)) : HV_USB_EGONE;
}
int henge_usb_control(uint8_t type, uint8_t request, uint16_t value, uint16_t index, void *data, uint16_t len) {
    HvVirtioUsb *d = usb_begin();
    return d ? usb_end(hv_usb_control(d, type, request, value, index, data, len, 10000)) : HV_USB_EGONE;
}
int henge_usb_bulk(uint8_t endpoint, void *data, uint32_t len) {
    HvVirtioUsb *d = usb_begin();
    return d ? usb_end(hv_usb_bulk(d, endpoint, data, len, 10000)) : HV_USB_EGONE;
}

size_t henge_vm_kernel_log(char *out, size_t size) {
    if (size) out[0] = 0;
    if (!lock_running()) return 0;
    pthread_mutex_lock(&klog_mu);
    size_t n = klog.ram ? hv_klog_read(&klog, hv_vm_cpu(0)->ttbr1_el1, hv_vm_cpu(0)->tcr_el1, out, size) : 0;
    pthread_mutex_unlock(&klog_mu);
    pthread_rwlock_unlock(&api_lock);
    return n;
}
uint64_t henge_vm_sep_unanswered(void) {
    if (!lock_running()) return 0;
    HvVphone *v = hv_vm_board()->vphone;
    uint64_t n = v ? hv_vphone_sep_unanswered(v) : 0;
    pthread_rwlock_unlock(&api_lock);
    return n;
}

int henge_vm_state(void) { return state; }
uint64_t henge_vm_generation(void) { return atomic_load(&generation); }
int henge_vm_can_start(void) {
    pthread_rwlock_rdlock(&api_lock);
    int ready = (state == 0 || state == 2);
    pthread_rwlock_unlock(&api_lock);
    return ready;
}
int henge_vm_exit_outcome(void) {
    pthread_rwlock_rdlock(&api_lock);
    int outcome = state == 2 ? exit_outcome : HENGE_VM_OUTCOME_ERROR;
    pthread_rwlock_unlock(&api_lock);
    return outcome;
}
static const char *exit_description(void) {
    switch (exit_outcome) {
    case HENGE_VM_OUTCOME_SHUTDOWN: return "guest shut down";
    case HENGE_VM_OUTCOME_RESTART: return "guest requested a restart";
    case HENGE_VM_OUTCOME_HOST_STOP: return "stopped by host";
    case HENGE_VM_OUTCOME_PANIC: return "guest panic";
    default: return hv_vm_reason_name(exit_reason);
    }
}
const char *henge_vm_exit_reason(void) {
    pthread_rwlock_rdlock(&api_lock);
    const char *reason = state == 2 ? exit_description() : "running";
    pthread_rwlock_unlock(&api_lock);
    return reason;
}
static int lock_running(void) {
    if (state != 1) return 0;
    pthread_rwlock_rdlock(&api_lock);
    if (state == 1) return 1;
    pthread_rwlock_unlock(&api_lock);
    return 0;
}
void henge_vm_stop(void) {
    if (state == 4) { /* paused: its CPU threads have ended already, so nothing calls on_exit */
        pthread_rwlock_wrlock(&api_lock);
        if (state == 4) {
            state = 3;
            release_machine();
            exit_reason = HV_EXIT_HALT;
            exit_outcome = HENGE_VM_OUTCOME_HOST_STOP;
            state = 2;
            fprintf(stderr, "henge: the paused machine was stopped and released\n");
        }
        pthread_rwlock_unlock(&api_lock);
        return;
    }
    if (!lock_running()) return;
    hv_vm_stop();
    state = 3;
    pthread_rwlock_unlock(&api_lock);
}

uint64_t henge_vm_dns(int which) {
    uint64_t n[3];
    hv_dns_proxy_stats(&n[0], &n[1], &n[2]);
    return which >= 0 && which < 3 ? n[which] : 0;
}

int henge_vm_knob(const char *name, int value) {
    if (!lock_running()) return 0;
    int result = hv_knob_set(hv_vm_machine(), name, value);
    pthread_rwlock_unlock(&api_lock);
    return result;
}
uint64_t henge_vm_blocks(void) {
    pthread_rwlock_rdlock(&api_lock);
    uint64_t result = state == 1 ? hv_vm_machine()->stats.blocks : stopped_blocks;
    pthread_rwlock_unlock(&api_lock);
    return result;
}
uint64_t henge_vm_net_frames(int sent) {
    pthread_rwlock_rdlock(&api_lock);
    uint64_t result = state == 1 ? (sent ? hv_net_tx_frames : hv_net_rx_frames) : (sent ? stopped_tx : stopped_rx);
    pthread_rwlock_unlock(&api_lock);
    return result;
}
int henge_vm_cpus_on(void) {
    if (!lock_running()) return 0;
    int n = 0;
    for (int i = 0; i < hv_vm_ncpus(); i++)
        if (!hv_vm_cpu(i)->off && !hv_vm_cpu(i)->halted) n++;
    pthread_rwlock_unlock(&api_lock);
    return n;
}
int henge_vm_guest_el0(void) {
    if (!lock_running()) return 0;
    int found = 0;
    for (int i = 0; i < hv_vm_ncpus(); i++)
        if (!hv_vm_cpu(i)->off && hv_vm_cpu(i)->el == 0) { found = 1; break; }
    pthread_rwlock_unlock(&api_lock);
    return found;
}

void henge_vm_set_display(uint32_t width, uint32_t height) { hv_pvg_lite_set_mode(width, height); }
void henge_vm_set_display_mm(uint32_t width_mm, uint32_t height_mm) { hv_pvg_lite_set_size_mm(width_mm, height_mm); }

int henge_vm_snapshot(uint8_t *bgra, int width, int height) {
    if (!lock_running()) return -1;
    int result = hv_vm_snapshot(bgra, width, height);
    pthread_rwlock_unlock(&api_lock);
    return result;
}
void henge_vm_set_display_layer(void *layer) {
    /* vm.c serializes this with unpublishing the old display before free.
       Main-thread layer detachment need not wait for disk/GPU teardown. */
    hv_vm_set_display_layer(layer);
}
uint64_t henge_vm_gpu_frames(void) {
    if (!lock_running()) return 0;
    uint64_t result = hv_vm_gpu_frames();
    pthread_rwlock_unlock(&api_lock);
    return result;
}
int henge_vm_boot_display(const uint8_t **pixels, int *width, int *height, int *stride) {
    if (!lock_running()) return -1;
    HvBootDisplay d;
    int result = -1;
    if (hv_vm_boot_display(&d) == 0) {
        size_t bytes = (size_t)d.stride * d.height;
        uint8_t *copy = malloc(bytes);
        if (copy) {
            memcpy(copy, d.pixels, bytes);
            *pixels = copy;
            *width = (int)d.width;
            *height = (int)d.height;
            *stride = (int)d.stride;
            result = 0;
        }
    }
    pthread_rwlock_unlock(&api_lock);
    return result;
}
void henge_vm_free_display(const uint8_t *pixels) { free((void *)pixels); }

#if TARGET_OS_IPHONE
size_t henge_available_memory(void) { return os_proc_available_memory(); }
#else
size_t henge_available_memory(void) { return 0; } /* macOS has no per-app limit (the lifecycle test links this file) */
#endif

uint64_t henge_largest_mapping_mb(void) {
    for (uint64_t mb = 16896; mb >= 1024; mb -= 512) { /* 16 GB, plus what the caller keeps back */
        void *p = mmap(NULL, mb << 20, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (p != MAP_FAILED) {
            munmap(p, mb << 20);
            return mb;
        }
    }
    return 0;
}
