#include "aic.h"

#include <stdlib.h>
#include <string.h>

static int masked(HvAic *d, int i) { return (d->mask[i >> 5] >> (i & 31)) & 1; }
static int pending_src(HvAic *d, int i) { return ((d->hw[i >> 5] | d->sw[i >> 5]) >> (i & 31)) & 1; }

/* The lowest-numbered interrupt that is pending and unmasked, or -1. */
static int next_irq(HvAic *d) {
    for (uint32_t i = 0; i < d->nr_irqs; i++)
        if (pending_src(d, (int)i) && !masked(d, (int)i)) return (int)i;
    return -1;
}

static int ipi_ready(HvAic *d) { return (d->ipi & 1) && !(d->ipi_mask & 1); }

/* Peek, lock held: what AIC_EVENT would return, with no side effect. Hardware IRQs
   win over IPIs, and among IRQs the lowest number wins (the reference prioritises by
   number). */
static uint32_t event_locked(HvAic *d) {
    int i = next_irq(d);
    if (i >= 0) return ((uint32_t)HV_AIC_EVT_IRQ << 16) | (uint32_t)i;
    if (ipi_ready(d)) return ((uint32_t)HV_AIC_EVT_IPI << 16) | HV_AIC_IPI_OTHER;
    return HV_AIC_EVT_NONE;
}

/* The AIC_EVENT MMIO read, lock held: like the peek, but it auto-acknowledges by
   masking the source it returns (so it will not be returned again until EOI unmasks
   it), then recomputes the CPU line. Mirrors the reference's auto-mask-on-ack. */
static uint32_t event_ack_locked(HvAic *d) {
    uint32_t e = event_locked(d);
    uint32_t type = (e >> 16) & 0xff;
    if (type == HV_AIC_EVT_IRQ) {
        uint32_t i = e & 0xffff;
        d->mask[i >> 5] |= 1u << (i & 31);
    } else if (type == HV_AIC_EVT_IPI) {
        d->ipi_mask |= 1u;            /* mask OTHER */
    }
    return e;
}

static void update_locked(HvAic *d) {
    if (!d->m) return;
    int raise = event_locked(d) != HV_AIC_EVT_NONE;
    HvPerCpu *p = &d->m->percpu[d->cpu];
    int raised = raise && !p->irq_line;
    p->irq_line = raise;
    if (raised && d->m->cpus[d->cpu] && d->m->ncpus > 1) hv_cpu_wake(d->m->cpus[d->cpu]);
}

uint32_t hv_aic_event(HvAic *d) {
    pthread_mutex_lock(&d->mu);
    uint32_t e = event_locked(d);
    pthread_mutex_unlock(&d->mu);
    return e;
}

void hv_aic_update(HvAic *d) {
    pthread_mutex_lock(&d->mu);
    update_locked(d);
    pthread_mutex_unlock(&d->mu);
}

void hv_aic_set_irq(HvAic *d, int irq, int level) {
    if (irq < 0 || (uint32_t)irq >= d->nr_irqs) return;
    pthread_mutex_lock(&d->mu);
    uint32_t bit = 1u << (irq & 31);
    if (level) d->hw[irq >> 5] |= bit;
    else d->hw[irq >> 5] &= ~bit;
    update_locked(d);
    pthread_mutex_unlock(&d->mu);
}

/* A banked register: offset `off` lies in the [base, base + words*4) window. */
static int bank(uint64_t off, uint64_t base, uint32_t words, uint32_t *w) {
    if (off < base || off >= base + (uint64_t)words * 4 || (off & 3)) return 0;
    *w = (uint32_t)(off - base) / 4;
    return 1;
}

static uint64_t aic_read(void *opaque, uint64_t off, unsigned size) {
    HvAic *d = opaque;
    (void)size;
    uint32_t w, v = 0;
    pthread_mutex_lock(&d->mu);
    if (off == HV_AIC_REVISION) v = 1;
    else if (off == HV_AIC_INFO) v = d->nr_irqs & 0xffff;
    else if (off == HV_AIC_CONFIG) v = d->config;
    else if (off == HV_AIC_WHOAMI) v = (uint32_t)d->cpu;
    else if (off == HV_AIC_EVENT) { v = event_ack_locked(d); update_locked(d); }
    else if (off == HV_AIC_IPI_SEND || off == HV_AIC_IPI_ACK) v = d->ipi;
    else if (off == HV_AIC_IPI_MASK_SET || off == HV_AIC_IPI_MASK_CLR) v = d->ipi_mask;
    else if (bank(off, HV_AIC_HW_STATE, d->nr_irqs / 32, &w)) v = d->hw[w];
    else if (bank(off, HV_AIC_SW_SET, d->nr_irqs / 32, &w)) v = d->sw[w];
    else if (bank(off, HV_AIC_MASK_SET, d->nr_irqs / 32, &w)) v = d->mask[w];
    else if (bank(off, HV_AIC_MASK_CLR, d->nr_irqs / 32, &w)) v = d->mask[w];
    pthread_mutex_unlock(&d->mu);
    return v;
}

static void aic_write(void *opaque, uint64_t off, uint64_t val, unsigned size) {
    HvAic *d = opaque;
    (void)size;
    uint32_t w, v = (uint32_t)val;
    pthread_mutex_lock(&d->mu);
    if (off == HV_AIC_CONFIG) d->config = v;
    else if (off == HV_AIC_IPI_SEND) d->ipi |= v;
    else if (off == HV_AIC_IPI_ACK) d->ipi &= ~v;
    else if (off == HV_AIC_IPI_MASK_SET) d->ipi_mask |= v;
    else if (off == HV_AIC_IPI_MASK_CLR) d->ipi_mask &= ~v;
    else if (off >= HV_AIC_TARGET_CPU && off < HV_AIC_TARGET_CPU + (uint64_t)d->nr_irqs * 4 && !(off & 3))
        d->target[(off - HV_AIC_TARGET_CPU) / 4] = (uint8_t)v;
    else if (bank(off, HV_AIC_SW_SET, d->nr_irqs / 32, &w)) d->sw[w] |= v;
    else if (bank(off, HV_AIC_SW_CLR, d->nr_irqs / 32, &w)) d->sw[w] &= ~v;
    else if (bank(off, HV_AIC_MASK_SET, d->nr_irqs / 32, &w)) d->mask[w] |= v;
    else if (bank(off, HV_AIC_MASK_CLR, d->nr_irqs / 32, &w)) d->mask[w] &= ~v;
    update_locked(d);
    pthread_mutex_unlock(&d->mu);
}

HvAic *hv_aic_create(HvMachine *m, uint64_t base_pa, uint32_t nr_irqs) {
    if (nr_irqs == 0 || nr_irqs > HV_AIC_MAX_IRQS || (nr_irqs & 31)) return NULL;
    HvAic *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->m = m;
    d->nr_irqs = nr_irqs;
    pthread_mutex_init(&d->mu, NULL);
    memset(d->mask, 0xff, sizeof d->mask); /* every interrupt masked at reset */
    d->ipi_mask = 1;                        /* OTHER masked at reset, like the reference */
    hv_machine_add_mmio(m, base_pa, 0x8000, d, aic_read, aic_write, "aic");
    return d;
}

void hv_aic_free(HvAic *d) {
    if (!d) return;
    pthread_mutex_destroy(&d->mu);
    free(d);
}
