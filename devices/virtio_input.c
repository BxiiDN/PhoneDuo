#include "virtio_input.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EVENTQ 0
#define STATUSQ 1

/* Config space (virtio 1.x, 5.8.4): the driver writes select and subsel,
   then reads size and up to 128 bytes of data from offset 8. */
#define CFG_ID_NAME 0x01
#define CFG_ID_SERIAL 0x02
#define CFG_ID_DEVIDS 0x03
#define CFG_PROP_BITS 0x10
#define CFG_EV_BITS 0x11
#define CFG_ABS_INFO 0x12

static void set_bit(uint8_t *bits, unsigned n) {
    bits[n / 8] |= (uint8_t)(1u << (n % 8));
}

static const char *kind_name(int kind) {
    return kind == HV_VINPUT_KEYBOARD ? "keyboard" : kind == HV_VINPUT_TOUCH ? "touchscreen" : "mouse";
}

/* virtio_input_absinfo: five little-endian u32 {min, max, fuzz, flat, res}. */
static uint32_t abs_info(uint8_t *data, int axis) {
    uint32_t v[5] = {0, 0, 0, 0, 0};
    switch (axis) {
    case HV_ABS_X: case HV_ABS_Y:
    case HV_ABS_MT_POSITION_X: case HV_ABS_MT_POSITION_Y: v[1] = HV_TOUCH_MAX; break;
    case HV_ABS_MT_SLOT: v[1] = HV_TOUCH_SLOTS - 1; break;
    case HV_ABS_MT_TRACKING_ID: v[1] = 0xffff; break;
    default: return 0; /* no such axis: size 0 */
    }
    memcpy(data, v, sizeof v);
    return sizeof v;
}

/* Answer a query: fill size and data for the current select/subsel. */
static void answer(HvVirtioInput *d) {
    uint8_t *c = d->vio.config;
    uint8_t select = c[0], subsel = c[1];
    uint8_t *data = c + 8;
    memset(c + 2, 0, 6 + 128);
    uint32_t size = 0;
    int kbd = d->kind == HV_VINPUT_KEYBOARD, touch = d->kind == HV_VINPUT_TOUCH;
    switch (select) {
    case CFG_ID_NAME: {
        const char *name = kbd ? "HengeVM Keyboard" : touch ? "HengeVM Touchscreen" : "HengeVM Mouse";
        size = (uint32_t)strlen(name);
        memcpy(data, name, size);
        break;
    }
    case CFG_ID_SERIAL:
        data[0] = '0';
        size = 1;
        break;
    case CFG_ID_DEVIDS: { /* bustype BUS_VIRTUAL, vendor, product, version */
        /* AppleVirtIOInputKeyboard always says vendor Apple (0x5ac) and takes the
           product from here; HV_KBD_PRODUCT tries others (experiment). */
        uint16_t prod = (uint16_t)(kbd ? (getenv("HV_KBD_PRODUCT") ? atoi(getenv("HV_KBD_PRODUCT")) : 1) : touch ? 3 : 2);
        uint16_t ids[4] = {0x06, 0x0627, prod, 1};
        memcpy(data, ids, sizeof ids);
        size = sizeof ids;
        break;
    }
    case CFG_PROP_BITS:
        if (touch) {
            data[0] = 1 << HV_INPUT_PROP_DIRECT; /* a touchscreen, not a pointer */
            size = 1;
        } else if (!kbd) {
            data[0] = 1; /* INPUT_PROP_POINTER */
            size = 1;
        }
        break;
    case CFG_EV_BITS:
        if (kbd && subsel == HV_EV_KEY) {
            for (unsigned k = 1; k < 0x100; k++) set_bit(data, k); /* every key, no buttons */
            size = 0x100 / 8;
        } else if (touch && subsel == HV_EV_KEY) {
            set_bit(data, HV_BTN_TOUCH);
            size = HV_BTN_TOUCH / 8 + 1;
        } else if (touch && subsel == HV_EV_ABS) {
            set_bit(data, HV_ABS_X);
            set_bit(data, HV_ABS_Y);
            set_bit(data, HV_ABS_MT_SLOT);
            set_bit(data, HV_ABS_MT_POSITION_X);
            set_bit(data, HV_ABS_MT_POSITION_Y);
            set_bit(data, HV_ABS_MT_TRACKING_ID);
            size = HV_ABS_MT_TRACKING_ID / 8 + 1;
        } else if (!kbd && !touch && subsel == HV_EV_KEY) {
            set_bit(data, HV_BTN_LEFT);
            set_bit(data, HV_BTN_RIGHT);
            set_bit(data, HV_BTN_MIDDLE);
            size = HV_BTN_MIDDLE / 8 + 1;
        } else if (!kbd && !touch && subsel == HV_EV_REL) {
            set_bit(data, HV_REL_X);
            set_bit(data, HV_REL_Y);
            set_bit(data, HV_REL_HWHEEL);
            set_bit(data, HV_REL_WHEEL);
            size = 2;
        }
        break;
    case CFG_ABS_INFO:
        if (touch) size = abs_info(data, subsel);
        break;
    default:
        break;
    }
    c[2] = (uint8_t)size;
    if (getenv("HV_INPUT_LOG")) /* debugging: what the guest driver asks */
        fprintf(stderr, "virtio-input %s: select %#x subsel %u -> size %u\n", kind_name(d->kind), select, subsel, size);
}

static void config_write(HvVirtio *v, uint32_t off, uint64_t val, unsigned size) {
    HvVirtioInput *d = v->dev;
    for (unsigned i = 0; i < size && off + i < 2; i++) v->config[off + i] = (uint8_t)(val >> (8 * i));
    answer(d);
}

/* The status queue carries LED changes: hand the buffers straight back. */
static void notify(HvVirtio *v, int q) {
    if (getenv("HV_INPUT_LOG")) fprintf(stderr, "virtio-input %s: notify queue %d\n", kind_name(((HvVirtioInput *)v->dev)->kind), q);
    if (q != STATUSQ) return; /* new event buffers: delivered at the next poll */
    static HvVirtqElem e;
    int any = 0;
    while (hv_virtq_pop(v, q, &e) > 0) {
        hv_virtq_push(v, q, &e, 0);
        any = 1;
    }
    if (any) hv_virtio_interrupt(v);
}

void hv_virtio_input_send(HvVirtioInput *d, uint16_t type, uint16_t code, int32_t value) {
    if (!d) return;
    pthread_mutex_lock(&d->mu);
    if (d->tail - d->head == HV_VINPUT_RING) {
        d->head++; /* full: lose the oldest */
        d->dropped++;
    }
    uint32_t i = d->tail++ % HV_VINPUT_RING;
    d->ring[i].type = type;
    d->ring[i].code = code;
    d->ring[i].value = (uint32_t)value;
    pthread_mutex_unlock(&d->mu);
    hv_machine_wake(d->vio.m);
}

void hv_virtio_input_touch(HvVirtioInput *d, int slot, int32_t x, int32_t y, int down) {
    if (!d || d->kind != HV_VINPUT_TOUCH) return;
    if (slot < 0 || slot >= HV_TOUCH_SLOTS) return;
    /* Multitouch protocol B: name the slot, then its finger. A new finger gets a
       tracking id (the slot number serves, since one finger lives in a slot at a
       time); lifting sends tracking id -1. The single-touch BTN_TOUCH/ABS_X/Y
       mirror keeps a guest that only reads the old protocol working. */
    hv_virtio_input_send(d, HV_EV_ABS, HV_ABS_MT_SLOT, slot);
    hv_virtio_input_send(d, HV_EV_ABS, HV_ABS_MT_TRACKING_ID, down ? slot : -1);
    if (down) {
        if (x < 0) x = 0; else if (x > HV_TOUCH_MAX) x = HV_TOUCH_MAX;
        if (y < 0) y = 0; else if (y > HV_TOUCH_MAX) y = HV_TOUCH_MAX;
        hv_virtio_input_send(d, HV_EV_ABS, HV_ABS_MT_POSITION_X, x);
        hv_virtio_input_send(d, HV_EV_ABS, HV_ABS_MT_POSITION_Y, y);
        hv_virtio_input_send(d, HV_EV_KEY, HV_BTN_TOUCH, 1);
        hv_virtio_input_send(d, HV_EV_ABS, HV_ABS_X, x);
        hv_virtio_input_send(d, HV_EV_ABS, HV_ABS_Y, y);
    } else {
        hv_virtio_input_send(d, HV_EV_KEY, HV_BTN_TOUCH, 0);
    }
    hv_virtio_input_send(d, HV_EV_SYN, 0, 0);
}

void hv_virtio_input_poll(HvVirtioInput *d) {
    if (!d) return;
    HvVirtio *v = &d->vio;
    if (!(v->status & 4) || !v->q[EVENTQ].enabled) return; /* DRIVER_OK */
    static HvVirtqElem e;
    int any = 0;
    pthread_mutex_lock(&d->mu);
    while (d->head != d->tail) {
        if (hv_virtq_pop(v, EVENTQ, &e) <= 0) break; /* no buffer posted: keep it for later */
        uint32_t i = d->head++ % HV_VINPUT_RING;
        uint8_t ev[8];
        memcpy(ev, &d->ring[i].type, 2);
        memcpy(ev + 2, &d->ring[i].code, 2);
        memcpy(ev + 4, &d->ring[i].value, 4);
        hv_virtq_write(v, &e, 0, ev, 8);
        hv_virtq_push(v, EVENTQ, &e, 8);
        d->delivered++;
        any = 1;
    }
    pthread_mutex_unlock(&d->mu);
    if (any) hv_virtio_interrupt(v);
}

HvVirtioInput *hv_virtio_input_create(HvMachine *m, HvPcie *bus, int kind) {
    HvVirtioInput *d = calloc(1, sizeof *d);
    HvVirtio *v = &d->vio;
    hv_virtio_init(v, m, 18, 0x098000, 2, 0); /* input device, "other" subclass */
    v->dev = d;
    v->notify = notify;
    v->config_write = config_write;
    v->config_len = 8 + 128;
    d->kind = kind;
    pthread_mutex_init(&d->mu, NULL);
    answer(d);
    hv_pcie_attach(bus, &v->pci);
    return d;
}
