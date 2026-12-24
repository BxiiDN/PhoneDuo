#ifndef HENGEVM_FBDEV_H
#define HENGEVM_FBDEV_H

#include <stdint.h>

#include "../core/machine.h"
#include "fb.h"

/* A minimal MMIO front-end for the software-rendering scanout (fb.h). A guest tells
   it where its linear framebuffer is and its geometry/format through registers, then
   enables it; the host reads whole frames back as BGRA with hv_fbdev_frame. No GPU,
   no Metal -- the guest does the drawing into its own RAM. This is the simple
   framebuffer path (like the ramfb other iOS-on-emulator work uses for first output)
   that comes before any GPU acceleration. Off the board by default (HV_TOUCH-style
   HV_FB), so a guest that does not know it is unaffected.

   Registers (little-endian u32):
     0x00 ID (r)       'FBUF' = 0x46425546
     0x04 VERSION (r)  1
     0x08 WIDTH  (rw)  pixels
     0x0c HEIGHT (rw)  pixels
     0x10 STRIDE (rw)  bytes per row (0 = width * bytes-per-pixel)
     0x14 FORMAT (rw)  0 BGRA8888, 1 XRGB8888, 2 RGB565 (HvFbFormat)
     0x18 ADDR_LO (rw) framebuffer guest address, low 32 bits
     0x1c ADDR_HI (rw) framebuffer guest address, high 32 bits
     0x20 ENABLE (rw)  write bit0=1 latches the config for scanout; 0 disables
     0x24 FLUSH  (w)   doorbell: the guest finished a frame
     0x28 FRAMES (r)   flushes seen so far */

#define HV_FBDEV_MAGIC 0x46425546u
#define HV_FBDEV_REGS  0x2c

typedef struct HvFbDev {
    HvMachine *m;
    HvFb fb;                /* the latched scanout, valid while enabled */
    uint32_t width, height, stride, format; /* pending register values */
    uint64_t addr;
    uint32_t enabled;
    uint64_t frames;
} HvFbDev;

HvFbDev *hv_fbdev_create(HvMachine *m, uint64_t mmio_pa);

/* The current frame as BGRA8888 into out (out_stride bytes per row); writes the width
   and height through the pointers. Returns 0, or -1 if the device is disabled or its
   framebuffer is not readable. Safe to call from a host display thread. */
int hv_fbdev_frame(HvFbDev *d, uint8_t *out, uint32_t out_stride, uint32_t *width, uint32_t *height);

void hv_fbdev_free(HvFbDev *d);

#endif
