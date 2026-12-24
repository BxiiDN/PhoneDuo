#include "gxf.h"

#include <stdio.h>

#include "exception.h"
#include "machine.h"
#include "mmu.h"

/* A permission nibble: what the page allows at the normal and at the guarded levels. The descriptor picks it by
   AP[2], AP[1], UXN, PXN. (The article has PXN before UXN; the SPTM's own stack is mapped with PXN set and UXN clear,
   and is writable at GL1 only this way round. So is the nibble programs flip for their JIT pages.) */
int hv_sprr_perms(const HvCpu *cpu, int el, int ap, int pxn, int uxn, int gl) {
    enum { R = HV_SPRR_R, W = HV_SPRR_W, X = HV_SPRR_X };
    static const uint8_t el_perm[16] = {0, R | X, R, R | W, 0, R | X, R, 0, 0, X, R, R | W, 0, R | X, R, R | W};
    static const uint8_t gl_perm[4] = {0, R | X, R, R | W}; /* by the high two bits */
    int idx = ap << 2 | uxn << 1 | pxn;
    uint64_t reg = cpu->apl6[el ? HV_SPRR_PPERM : HV_SPRR_UPERM];
    int nib = (int)(reg >> (4 * idx)) & 15;
    return gl ? gl_perm[nib >> 2] : el_perm[nib];
}

static void drop_translations(HvCpu *cpu) {
    hv_tlb_flush(cpu);
    __atomic_store_n(&cpu->exit_req, 1, __ATOMIC_RELAXED); /* a chained exit must not follow the old mapping */
}

void hv_gxf_switch(HvCpu *cpu, int gl) {
    if (cpu->gl == (uint32_t)gl) return;
    /* SPSel's bank of SP_EL1/SP_GL1: the live copy is cpu->sp, the other level's waits in sp_other. */
    if (cpu->el && cpu->spsel) cpu->sp_el1 = cpu->sp;
    uint64_t t = cpu->sp_el1;
    cpu->sp_el1 = cpu->sp_other;
    cpu->sp_other = t;
    if (cpu->el && cpu->spsel) cpu->sp = cpu->sp_el1;
    cpu->gl = (uint32_t)gl;
    drop_translations(cpu);
}

int hv_gxf_insn(HvCpu *cpu, uint32_t insn, uint64_t pc) {
    if (!cpu->m->gxf || cpu->el != 1 || !(cpu->apl6[HV_GXF_CONFIG] & 1)) return 0;
    if (HV_IS_GENTER(insn)) {
        uint64_t spsr = hv_pstate_get(cpu);
        cpu->apl6[HV_ASPSR_GL1] = cpu->gl;
        hv_gxf_switch(cpu, 1);
        cpu->apl6[HV_SPSR_GL1] = spsr;
        cpu->apl6[HV_ELR_GL1] = pc + 4;
        cpu->apl6[HV_ESR_GL1] = insn & 0x1f;  /* the SPTM tells its callers apart by these bits; the class is not known */
        hv_sp_switch(cpu, 1, 1);              /* inferred: like taking an exception */
        cpu->daif = HV_PSTATE_DAIF;           /* inferred, too */
        cpu->pc = cpu->apl6[HV_GXF_ENTER];
    } else {
        if (!cpu->gl) return 0;
        uint64_t spsr = cpu->apl6[HV_SPSR_GL1], elr = cpu->apl6[HV_ELR_GL1];
        /* Inferred: the SPTM clears ASPSR's guarded bit before every GEXIT and leaves it alone for ERET. */
        hv_gxf_switch(cpu, cpu->apl6[HV_ASPSR_GL1] & 1);
        hv_pstate_set(cpu, spsr);
        cpu->pc = elr;
    }
    cpu->excl_addr = ~0ull;
    cpu->exit_reason = HV_EXIT_EXCEPTION;
    return 1;
}

/* The SPxx_GL1 family exists only at GL1. */
static int guarded_only(uint32_t idx) { return idx >= HV_APL(10, 0) && idx < HV_APL(11, 0); }

int hv_gxf_read(HvCpu *cpu, int op1, uint32_t idx, uint64_t *v) {
    if (op1 == 4) { *v = cpu->apl4[idx]; return 0; }
    if (guarded_only(idx) && !cpu->gl) return -1;
    if (idx == HV_GXF_STATUS) *v = cpu->gl;
    else if (idx == HV_SP_GL1) *v = cpu->spsel ? cpu->sp : cpu->sp_el1;
    else if (idx == HV_APSTS) *v = 1; /* the pointer-authentication keys are ready (there are none: signing is a no-op) */
    else *v = cpu->apl6[idx];
    return 0;
}

/* A mask register has two bits for each nibble: which of the nibble's low two (the normal levels' half) may change.
   Inferred from 0x40010 for PPERM, under which xnu makes read-only data writable for a moment by setting bit 8. */
static uint64_t masked(uint64_t old, uint64_t v, uint64_t mask) {
    uint64_t may = 0;
    for (int i = 0; i < 16; i++) may |= (mask >> (2 * i) & 3) << (4 * i);
    return (old & ~may) | (v & may);
}

int hv_gxf_write(HvCpu *cpu, int op1, uint32_t idx, uint64_t v) {
    if (op1 == 4) { cpu->apl4[idx] = v; return 0; }
    uint64_t cfg = cpu->apl6[HV_SPRR_CONFIG], old = cpu->apl6[idx];
    if (guarded_only(idx) && !cpu->gl) return -1;
    switch (idx) {
    case HV_GXF_STATUS: case HV_APSTS: return 0;
    case HV_SP_GL1:
        if (cpu->spsel) cpu->sp = v; else cpu->sp_el1 = v;
        return 0;
    case HV_SPRR_CONFIG:
        if ((cfg & 2) && !cpu->gl) return 0; /* locked */
        break;
    case HV_GXF_CONFIG: case HV_GXF_ENTER: case HV_GXF_ABORT:
        if ((cpu->apl6[HV_GXF_CONFIG] & 2) && !cpu->gl) return 0; /* locked: only the monitor may move its own door */
        break;
    case HV_SPRR_PPERM: /* once locked, the normal levels may flip only the bits the monitor left them */
        if ((cfg & 0x20) && !cpu->gl) v = masked(old, v, cpu->apl6[HV_SPRR_PMASK]);
        break;
    case HV_SPRR_UPERM: /* a program may flip only what its kernel lets it */
        if (cpu->el == 0) v = masked(old, v, cpu->apl6[HV_SPRR_UMASK]);
        break;
    case HV_SPRR_PMASK:
        if ((cfg & 2) && !cpu->gl) return 0;
        break;
    }
    if (old == v) return 0;
    cpu->apl6[idx] = v;
    if (idx == HV_SPRR_CONFIG || idx == HV_SPRR_PPERM || idx == HV_SPRR_UPERM) drop_translations(cpu);
    return 0;
}
