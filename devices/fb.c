#include "fb.h"

#include <string.h>

uint32_t hv_fb_bytes_per_pixel(HvFbFormat fmt) {
    return fmt == HV_FB_RGB565 ? 2 : 4;
}

void hv_fb_config(HvFb *fb, HvMachine *m, uint64_t gpa, uint32_t width, uint32_t height,
                  uint32_t stride, HvFbFormat fmt) {
    fb->m = m;
    fb->gpa = gpa;
    fb->width = width;
    fb->height = height;
    fb->fmt = fmt;
    fb->stride = stride ? stride : width * hv_fb_bytes_per_pixel(fmt);
    fb->configured = m && width && height && fb->stride >= width * hv_fb_bytes_per_pixel(fmt);
}

/* Expand an n-bit channel to 8 bits, keeping 0 at 0 and the maximum at 255. */
static uint8_t expand(uint32_t v, int bits) {
    return (uint8_t)((v << (8 - bits)) | (v >> (2 * bits - 8)));
}

int hv_fb_read_bgra(const HvFb *fb, uint8_t *out, uint32_t out_stride) {
    if (!fb || !fb->configured || !out) return -1;
    uint32_t bpp = hv_fb_bytes_per_pixel(fb->fmt);
    for (uint32_t y = 0; y < fb->height; y++) {
        const uint8_t *src = hv_phys_ptr(fb->m, fb->gpa + (uint64_t)y * fb->stride, (uint64_t)fb->width * bpp);
        if (!src) return -1; /* this row is not fully backed by RAM */
        uint8_t *dst = out + (uint64_t)y * out_stride;
        for (uint32_t x = 0; x < fb->width; x++, dst += 4) {
            const uint8_t *p = src + (uint64_t)x * bpp;
            switch (fb->fmt) {
            case HV_FB_BGRA8888:
            case HV_FB_XRGB8888:
                dst[0] = p[0]; /* B */
                dst[1] = p[1]; /* G */
                dst[2] = p[2]; /* R */
                break;
            case HV_FB_RGB565: {
                uint32_t v = (uint32_t)p[0] | (uint32_t)p[1] << 8;
                dst[0] = expand(v & 0x1f, 5);         /* B */
                dst[1] = expand((v >> 5) & 0x3f, 6);  /* G */
                dst[2] = expand((v >> 11) & 0x1f, 5); /* R */
                break;
            }
            }
            dst[3] = 0xff; /* opaque */
        }
    }
    return 0;
}
