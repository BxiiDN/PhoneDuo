#include "fbdev.h"

#include <stdlib.h>
#include <string.h>

static void latch(HvFbDev *d) {
    hv_fb_config(&d->fb, d->m, d->addr, d->width, d->height, d->stride, (HvFbFormat)d->format);
}

static uint64_t fbdev_read(void *opaque, uint64_t off, unsigned size) {
    HvFbDev *d = opaque;
    (void)size;
    switch (off) {
    case 0x00: return HV_FBDEV_MAGIC;
    case 0x04: return 1;
    case 0x08: return d->width;
    case 0x0c: return d->height;
    case 0x10: return d->stride;
    case 0x14: return d->format;
    case 0x18: return (uint32_t)d->addr;
    case 0x1c: return (uint32_t)(d->addr >> 32);
    case 0x20: return d->enabled;
    case 0x28: return d->frames;
    default: return 0;
    }
}

static void fbdev_write(void *opaque, uint64_t off, uint64_t v, unsigned size) {
    HvFbDev *d = opaque;
    (void)size;
    uint32_t w = (uint32_t)v;
    switch (off) {
    case 0x08: d->width = w; break;
    case 0x0c: d->height = w; break;
    case 0x10: d->stride = w; break;
    case 0x14: d->format = w; break;
    case 0x18: d->addr = (d->addr & 0xffffffff00000000ull) | w; break;
    case 0x1c: d->addr = (d->addr & 0xffffffffull) | (uint64_t)w << 32; break;
    case 0x20:
        d->enabled = w & 1;
        if (d->enabled) latch(d);
        else d->fb.configured = 0;
        break;
    case 0x24: d->frames++; break;
    default: break;
    }
}

HvFbDev *hv_fbdev_create(HvMachine *m, uint64_t mmio_pa) {
    HvFbDev *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->m = m;
    hv_machine_add_mmio(m, mmio_pa, 0x1000, d, fbdev_read, fbdev_write, "fb");
    return d;
}

int hv_fbdev_frame(HvFbDev *d, uint8_t *out, uint32_t out_stride, uint32_t *width, uint32_t *height) {
    if (!d || !d->enabled) return -1;
    if (hv_fb_read_bgra(&d->fb, out, out_stride) != 0) return -1;
    if (width) *width = d->fb.width;
    if (height) *height = d->fb.height;
    return 0;
}

void hv_fbdev_free(HvFbDev *d) { free(d); }
