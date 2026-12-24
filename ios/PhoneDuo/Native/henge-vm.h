/* The engine (../../../host/vm.h) as the Swift side sees it. One virtual iPhone at a time. */
#ifndef HENGE_VM_H
#define HENGE_VM_H

#include <stddef.h>
#include <stdint.h>

typedef struct HengeVmConfig {
    const void *boot;         /* iBSS, unpacked: put at boot_address and entered there with SP at boot_stack */
    size_t boot_len;
    uint64_t boot_address, boot_stack;
    uint32_t board_id;
    const char *disk, *aux;   /* files the machine keeps */
    uint64_t ecid, ram_mb;
    int cpus, network, sound;
} HengeVmConfig;

/* Builds the machine on the JIT memory the app holds (henge_ios_jit_prewarm) and starts it. 0, or -1 with a reason. */
int henge_vm_start(const HengeVmConfig *cfg, char *err, size_t errlen);
/* Stops every CPU where it is and keeps the machine in memory; henge_vm_continue runs it on. Both 0 or -1. */
int henge_vm_pause(void);
int henge_vm_continue(void);
void henge_vm_stop(void); /* pulls the plug: the guest is not asked */
/* Writes a blank auxiliary storage file. 0 or -1. */
int henge_make_aux(const char *path);

/* 0 not started, 1 running, 2 stopped and released, 3 starting or stopping, 4 paused. */
int henge_vm_state(void);
uint64_t henge_vm_generation(void); /* goes up with each start */
int henge_vm_can_start(void);
/* Why it stopped, once state is 2. */
const char *henge_vm_exit_reason(void);
enum HengeVmOutcome {
    HENGE_VM_OUTCOME_ERROR, HENGE_VM_OUTCOME_SHUTDOWN, HENGE_VM_OUTCOME_RESTART,
    HENGE_VM_OUTCOME_HOST_STOP, HENGE_VM_OUTCOME_PANIC
};
int henge_vm_exit_outcome(void);

/* The host's end of the machine's USB device port, which iBoot and the restore system use. These block (up to 10 s):
   never call them on the main thread. A negative number is a failure (HV_USB_E* in host/usb_host.h). */
int henge_usb_wait_online(int timeout_ms); /* 0 once the guest is on the bus */
int henge_usb_reset(void);
int henge_usb_control(uint8_t type, uint8_t request, uint16_t value, uint16_t index, void *data, uint16_t len);
int henge_usb_bulk(uint8_t endpoint, void *data, uint32_t len);

/* What the guest is doing. */
size_t henge_vm_kernel_log(char *out, size_t size); /* the kernel's own log (host/klog.h); 0 before there is one */
uint64_t henge_vm_sep_unanswered(void);    /* messages to the Secure Enclave that nothing answered */
uint64_t henge_vm_blocks(void);            /* blocks the CPUs entered */
uint64_t henge_vm_net_frames(int sent);    /* Ethernet frames out (sent = 1) and in */
uint64_t henge_vm_dns(int which);          /* DNS queries answered by iOS's resolver (0), handed to libslirp (1), unanswered (2) */
int henge_vm_cpus_on(void);                /* CPUs the guest has started */
int henge_vm_guest_el0(void);              /* any CPU running a program right now, not the kernel */
/* Testing: sets a translation knob (core/machine.h) in the running machine; nonzero if it exists. */
int henge_vm_knob(const char *name, int value);

/* The display. The mode the paravirtual GPU offers: before henge_vm_start. */
void henge_vm_set_display(uint32_t width, uint32_t height);
void henge_vm_set_display_mm(uint32_t width_mm, uint32_t height_mm);
/* Where the guest's GPU frames go: a CAMetalLayer, or NULL. Keep it alive while the machine runs. */
void henge_vm_set_display_layer(void *layer);
uint64_t henge_vm_gpu_frames(void);        /* how many have gone there */
/* The boot framebuffer, 32-bit BGRA, or -1 while the kernel has none. The copy is the caller's: henge_vm_free_display. */
int henge_vm_boot_display(const uint8_t **pixels, int *width, int *height, int *stride);
void henge_vm_free_display(const uint8_t *pixels);
int henge_vm_snapshot(uint8_t *bgra, int width, int height);

/* The largest single mapping the address space takes right now, in MB. */
uint64_t henge_largest_mapping_mb(void);
/* Bytes this process may still allocate before iOS ends it (os_proc_available_memory). */
size_t henge_available_memory(void);

#endif
