#ifndef HENGEVM_AIC_H
#define HENGEVM_AIC_H

#include <pthread.h>
#include <stdint.h>

#include "machine.h"

/* Apple Interrupt Controller, version 1 -- the interrupt controller on Apple's
   own SoCs (A7..A13, so the t8030/iPhone 11 generation), in place of the ARM GIC.
   Real iOS runs on this, not on GICv3, so a t8030-class machine model needs it.
   This is the first component of that model; it is not wired to a board yet and no
   guest drives it, so its behaviour is proven only by its unit test.

   The register layout and event encoding follow the public, open-source Apple AIC
   description (the Linux kernel's irq-apple-aic driver and the GPL qemu-t8030), at
   the level of the programming interface -- which registers exist and what they
   mean -- not any Apple firmware. This implements a faithful subset: interrupt
   masking, hardware and software pending, the dispatch/acknowledge register, and a
   minimal IPI path. Priorities and multi-die routing are not modelled.

   Usage model (as the AIC driver uses it): all interrupts reset masked. Software
   unmasks an interrupt (MASK_CLR); when it fires, the CPU reads AIC_EVENT, which
   returns the pending interrupt AND auto-acknowledges it by masking it (the reference
   driver's comment: "reading the interrupt reason automatically acknowledges and
   masks the IRQ"). The handler services it and unmasks it at EOI (MASK_CLR). Reading
   AIC_EVENT does not clear a still-asserted hardware source; it only masks it.

   AIC drives the CPU's IRQ line only. FIQ sources on these SoCs (the ARM generic
   timer, fast IPIs) are delivered straight to the CPU's FIQ through system registers,
   not through the AIC, so this device never touches the FIQ line -- matching the
   reference, where aic_handle_fiq() reads CNTV_CTL/CNTP_CTL, not AIC_EVENT.

   Offsets and the event encoding below are the public AIC v1 interface (Linux
   irq-apple-aic.c, GPL qemu-t8030), confirmed against both. */

#define HV_AIC_MAX_IRQS 1024          /* AIC_MAX_IRQ = 0x400 in the reference */
#define HV_AIC_WORDS    (HV_AIC_MAX_IRQS / 32)

/* AIC v1 register offsets. */
#define HV_AIC_REVISION      0x0000
#define HV_AIC_INFO          0x0004   /* [15:0] = number of interrupts */
#define HV_AIC_CONFIG        0x0010   /* global config; stored, not enforced */
#define HV_AIC_WHOAMI        0x2000
#define HV_AIC_EVENT         0x2004   /* read: (type << 16) | num; auto-acks+masks it */
#define HV_AIC_IPI_SEND      0x2008   /* write BIT(cpu): send an IPI to that CPU */
#define HV_AIC_IPI_ACK       0x200c   /* write to acknowledge (clear) a pending IPI */
#define HV_AIC_IPI_MASK_SET  0x2024
#define HV_AIC_IPI_MASK_CLR  0x2028
#define HV_AIC_TARGET_CPU    0x3000   /* + irq*4; value = BIT(cpu) affinity */
#define HV_AIC_SW_SET        0x4000   /* + (irq>>5)*4 */
#define HV_AIC_SW_CLR        0x4080
#define HV_AIC_MASK_SET      0x4100
#define HV_AIC_MASK_CLR      0x4180
#define HV_AIC_HW_STATE      0x4200   /* INT_RO in qemu-t8030: raw input state */

/* AIC_EVENT fields: [31:24] die, [23:16] type, [15:0] number. */
#define HV_AIC_EVT_NONE 0
#define HV_AIC_EVT_FIQ  0             /* software use only; AIC never delivers it */
#define HV_AIC_EVT_IRQ  1             /* a hardware interrupt */
#define HV_AIC_EVT_IPI  4
#define HV_AIC_IPI_OTHER 1            /* AIC_EVENT_IPI_OTHER: the IPI number */

typedef struct HvAic {
    HvMachine *m;
    pthread_mutex_t mu;
    uint32_t nr_irqs;
    int cpu;                        /* which CPU its IRQ line drives (one, for now) */
    uint32_t hw[HV_AIC_WORDS];      /* hardware input lines, by hv_aic_set_irq */
    uint32_t sw[HV_AIC_WORDS];      /* software-set pending (SW_SET/SW_CLR) */
    uint32_t mask[HV_AIC_WORDS];    /* 1 = masked; all masked at reset */
    uint8_t target[HV_AIC_MAX_IRQS];
    uint32_t config;                /* AIC_CONFIG, stored only */
    uint32_t ipi;                   /* pending IPIs (bit per target CPU) */
    uint32_t ipi_mask;              /* 1 = masked; OTHER (bit 0) masked at reset */
} HvAic;

HvAic *hv_aic_create(HvMachine *m, uint64_t base_pa, uint32_t nr_irqs);

/* Drive a hardware interrupt line (level): 1 asserts, 0 deasserts. */
void hv_aic_set_irq(HvAic *d, int irq, int level);

/* Peek: the interrupt AIC_EVENT would return right now, WITHOUT acknowledging or
   masking it. (type << 16) | number, or 0 if none is pending and unmasked. The real
   AIC_EVENT MMIO read, by contrast, auto-masks what it returns.) */
uint32_t hv_aic_event(HvAic *d);

/* Recompute the CPU IRQ line from the pending/masked state (and wake it if raised). */
void hv_aic_update(HvAic *d);

void hv_aic_free(HvAic *d);

#endif
