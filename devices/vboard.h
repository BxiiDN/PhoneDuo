#ifndef HENGEVM_VBOARD_H
#define HENGEVM_VBOARD_H

#include <stddef.h>
#include <stdint.h>

#include "../core/machine.h"
#include "adt.h"
#include "aic.h"
#include "fbdev.h"

/* A generic virtual board: RAM, an Apple interrupt controller (AIC), and a
   software-rendering framebuffer, at addresses WE choose, described by a device tree
   WE generate (adt.h). It is deliberately NOT a model of any real Apple SoC: the
   addresses and interrupt numbers here are our own, not Apple's t8030. An
   iPhone-11-class hardware profile, whose addresses and device tree must come from a
   user-provided IPSW, is a separate thing and is kept out of this file.

   This is where the AIC and the framebuffer scanout come together on one machine so
   they can be exercised as an integrated system, and where the host display path
   reads frames back (hv_vboard_frame). No guest runs on it yet. */

/* Our own generic memory map (not t8030). */
#define HV_VBOARD_AIC_BASE 0x20000000ull
#define HV_VBOARD_FB_BASE  0x20010000ull
#define HV_VBOARD_RAM_BASE 0x40000000ull
#define HV_VBOARD_NR_IRQS  64u

typedef struct HvVboard {
    HvMachine *m;
    HvAic *aic;
    HvFbDev *fb;
    uint8_t *ram;
    uint64_t ram_base, ram_size;
    uint8_t *dtb;
    size_t dtb_len;
} HvVboard;

/* Build the board on m with ram_size bytes of RAM. 0 ok, -1 on failure. */
int hv_vboard_create(HvVboard *b, HvMachine *m, uint64_t ram_size);

/* The current framebuffer frame as BGRA (host display path). Returns 0, or -1 if the
   framebuffer is disabled or unreadable. See hv_fbdev_frame. */
int hv_vboard_frame(HvVboard *b, uint8_t *out, uint32_t stride, uint32_t *w, uint32_t *h);

/* The generated device tree blob (ADT). */
const uint8_t *hv_vboard_dtb(HvVboard *b, size_t *len);

void hv_vboard_destroy(HvVboard *b);

#endif
