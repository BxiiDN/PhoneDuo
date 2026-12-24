#ifndef HENGEVM_VIRTIO_INPUT_H
#define HENGEVM_VIRTIO_INPUT_H

#include <pthread.h>

#include "virtio.h"

/* virtio-input (device type 18), Linux input event codes, as macOS's
   AppleVirtIOInput drivers expect: it calls a device with relative X/Y a
   mouse, one with absolute X/Y a trackpad, and one with keys but no left
   button a keyboard. A third kind, HV_VINPUT_TOUCH, is a touchscreen: it
   declares INPUT_PROP_DIRECT and absolute multitouch (protocol B), which is
   what a phone UI's digitizer layer looks for before it accepts touches.
   Events come from the host UI on any thread (hv_virtio_input_send) and
   reach the guest from the CPU thread (hv_virtio_input_poll, from the
   board's tick). */
enum { HV_VINPUT_KEYBOARD, HV_VINPUT_MOUSE, HV_VINPUT_TOUCH };

#define HV_EV_SYN 0
#define HV_EV_KEY 1
#define HV_EV_REL 2
#define HV_EV_ABS 3
#define HV_REL_X 0
#define HV_REL_Y 1
#define HV_REL_HWHEEL 6
#define HV_REL_WHEEL 8
#define HV_BTN_LEFT 0x110
#define HV_BTN_RIGHT 0x111
#define HV_BTN_MIDDLE 0x112
#define HV_BTN_TOUCH 0x14a
#define HV_ABS_X 0
#define HV_ABS_Y 1
#define HV_ABS_MT_SLOT 0x2f
#define HV_ABS_MT_POSITION_X 0x35
#define HV_ABS_MT_POSITION_Y 0x36
#define HV_ABS_MT_TRACKING_ID 0x39
#define HV_INPUT_PROP_DIRECT 1
/* Touch coordinates are reported on this logical 0..HV_TOUCH_MAX grid on both
   axes; the guest scales them to the panel from the absinfo maximum. Up to
   HV_TOUCH_SLOTS fingers at once. */
#define HV_TOUCH_MAX 32767
#define HV_TOUCH_SLOTS 10

#define HV_VINPUT_RING 4096

typedef struct HvVirtioInput {
    HvVirtio vio;
    int kind;
    pthread_mutex_t mu;
    struct { uint16_t type, code; uint32_t value; } ring[HV_VINPUT_RING];
    uint32_t head, tail; /* under mu */
    uint64_t delivered, dropped;
} HvVirtioInput;

HvVirtioInput *hv_virtio_input_create(HvMachine *m, HvPcie *bus, int kind);
/* Any thread: queue one event (send HV_EV_SYN, 0, 0 after each group). */
void hv_virtio_input_send(HvVirtioInput *d, uint16_t type, uint16_t code, int32_t value);
/* Any thread, HV_VINPUT_TOUCH only: report one finger's state as a complete
   multitouch (protocol B) group, ending with SYN_REPORT. slot is 0..HV_TOUCH_SLOTS-1;
   x and y are on the 0..HV_TOUCH_MAX grid; down 0 lifts the finger. Call once
   per finger that changed, then the guest sees them together at the SYN. */
void hv_virtio_input_touch(HvVirtioInput *d, int slot, int32_t x, int32_t y, int down);
/* CPU thread: hand queued events to the guest's buffers. */
void hv_virtio_input_poll(HvVirtioInput *d);

#endif
