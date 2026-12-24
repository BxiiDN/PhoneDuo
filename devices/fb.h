#ifndef HENGEVM_FB_H
#define HENGEVM_FB_H

#include <stdint.h>

#include "../core/machine.h"

/* A linear framebuffer in guest memory, read back by the host as BGRA8888.
   This is the software-rendering scanout: a guest (or iOS's IOMobileFramebuffer
   software-render fallback) draws pixels into a plain region of its own RAM, and
   the host turns them into the BGRA the app's display path and the engine's tests
   expect -- no Metal and no GPU, so it runs and is testable anywhere, including
   Linux. The register glue that lets a specific guest configure this (geometry,
   address) lives with that guest's display device; this is only the converter. */

typedef enum {
    HV_FB_BGRA8888, /* memory bytes per pixel: B, G, R, A */
    HV_FB_XRGB8888, /* little-endian 0x00RRGGBB: memory B, G, R, unused */
    HV_FB_RGB565,   /* little-endian 0bRRRRRGGGGGGBBBBB */
} HvFbFormat;

typedef struct HvFb {
    HvMachine *m;
    uint64_t gpa;              /* guest physical address of the top-left pixel */
    uint32_t width, height;    /* pixels */
    uint32_t stride;           /* bytes from one row to the next */
    HvFbFormat fmt;
    int configured;
} HvFb;

/* Bytes one source pixel takes in the named format. */
uint32_t hv_fb_bytes_per_pixel(HvFbFormat fmt);

/* Point the scanout at a guest framebuffer. stride 0 means width * bytes-per-pixel. */
void hv_fb_config(HvFb *fb, HvMachine *m, uint64_t gpa, uint32_t width, uint32_t height,
                  uint32_t stride, HvFbFormat fmt);

/* Convert the guest framebuffer into BGRA8888 at out, out_stride bytes per row, alpha
   forced opaque. Returns 0, or -1 if it is not configured or the guest range is not
   fully backed by RAM (so a half-mapped framebuffer never reads past its memory). */
int hv_fb_read_bgra(const HvFb *fb, uint8_t *out, uint32_t out_stride);

#endif
