/* Guarded execution and SPRR (core/gxf.c): GENTER, GEXIT and ERET through the translator, exceptions taken at GL1,
   the banked stack pointer, the permission table through the page walker, the locks, and that a virtual Mac has none
   of it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dispatch.h"
#include "exception.h"
#include "gxf.h"
#include "machine.h"
#include "mmu.h"

#define PA 0x80000000ull
#define SIZE (1u << 20)

static HvMachine m;
static HvCpu cpu;
static uint8_t *ram;
static int failures, checks;

static void check(const char *what, uint64_t got, uint64_t want) {
    checks++;
    if (got == want) return;
    printf("  FAIL %s: %llx, expected %llx\n", what, (unsigned long long)got, (unsigned long long)want);
    failures++;
}

static void code(uint64_t at, const uint32_t *w, size_t n) { memcpy(ram + (at - PA), w, n); }

/* Runs from PA until the instruction at stop. */
static void run(uint64_t stop) {
    m.stop_pc = stop;
    cpu.pc = PA;
    hv_run(&cpu);
}

static void start(int gxf) {
    m.gxf = gxf;
    hv_cpu_reset(&cpu, &m);
    cpu.el = 1, cpu.spsel = 1, cpu.sp = PA + 0x10000, cpu.daif = 0;
    cpu.vbar_el1 = PA + 0x4000;
    cpu.esr_el1 = 0x1111, cpu.elr_el1 = 0x2222;
    if (!gxf) return;
    hv_gxf_write(&cpu, 6, HV_GXF_CONFIG, 1);
    hv_gxf_write(&cpu, 6, HV_GXF_ENTER, PA + 0x1000);
    cpu.gl = 1; /* as the monitor does while it sets itself up */
    hv_gxf_write(&cpu, 6, HV_VBAR_GL1, PA + 0x2000);
    cpu.gl = 0;
    cpu.sp_other = PA + 0x20000; /* SP_GL1 */
}

static void instructions(void) {
    static const uint32_t caller[] = {
        0x00201423,             /* genter #3 */
        0xd28000f4, 0xd503201f, /* mov x20, #7; nop */
    };
    static const uint32_t enter[] = {
        0x910003e1, 0xd53ef802, /* mov x1, sp; mrs x2, GXF_STATUS */
        0xd53efaa3, 0xd53efac4, /* mrs x3, ESR_GL1; mrs x4, ELR_GL1 */
        0xd53efa68, 0xd40000a1, /* mrs x8, SPSR_GL1; svc #5 */
    };
    static const uint32_t vector[] = {
        0xd53efac5, 0xd53efaa6, 0xd53efa87, /* mrs x5, ELR_GL1; mrs x6, ESR_GL1; mrs x7, ASPSR_GL1 */
        0xd51efac4, 0xd51efa68, 0xd51efa9f, /* msr ELR_GL1, x4; msr SPSR_GL1, x8; msr ASPSR_GL1, xzr */
        0x00201400,                         /* gexit */
    };
    start(1);
    code(PA, caller, sizeof caller);
    code(PA + 0x1000, enter, sizeof enter);
    code(PA + 0x2200, vector, sizeof vector);
    run(PA + 8);
    check("stops after the call", cpu.pc, PA + 8);
    check("SP at GL1 is its own", cpu.x[1], PA + 0x20000);
    check("GXF_STATUS at GL1", cpu.x[2], 1);
    check("GENTER's number in ESR_GL1", cpu.x[3] & 0x1f, 3);
    check("ELR_GL1 after GENTER", cpu.x[4], PA + 4);
    check("SPSR_GL1 after GENTER", cpu.x[8] & 0x3cf, 5);
    check("ELR_GL1 of an SVC at GL1", cpu.x[5], PA + 0x1018);
    check("ESR_GL1 of an SVC at GL1", cpu.x[6], 0x56000005);
    check("ASPSR_GL1 says it came from GL1", cpu.x[7] & 1, 1);
    check("back at EL1", cpu.gl, 0);
    check("ran on after GEXIT", cpu.x[20], 7);
    check("SP is EL1's again", cpu.sp, PA + 0x10000);
    check("interrupt mask restored", cpu.daif, 0);
    check("ESR_EL1 untouched", cpu.esr_el1, 0x1111);
    check("ELR_EL1 untouched", cpu.elr_el1, 0x2222);

    /* ERET at GL1 goes to GL0 and stays guarded: that is how the SPTM runs the TXM. */
    static const uint32_t eret[] = {0xd69f03e0};
    static const uint32_t user[] = {0xd503201f, 0xd4000001}; /* nop; svc #0 */
    static const uint32_t caught[] = {0xd503201f, 0xd503201f};
    start(1);
    code(PA, caller, sizeof caller);
    code(PA + 0x1000, eret, sizeof eret);
    code(PA + 0x3000, user, sizeof user);
    code(PA + 0x2400, caught, sizeof caught);
    hv_flush_blocks(&m);
    cpu.gl = 0;
    cpu.pc = PA;
    check("GENTER runs", (uint64_t)hv_gxf_insn(&cpu, 0x00201420, PA), 1);
    cpu.apl6[HV_ELR_GL1] = PA + 0x3000, cpu.apl6[HV_SPSR_GL1] = 0;
    m.stop_pc = PA + 0x2404;
    hv_run(&cpu);
    check("SVC at GL0 goes to GL1's vector", cpu.pc, PA + 0x2404);
    check("still guarded", cpu.gl, 1);
    check("at level 1", cpu.el, 1);
    check("SPSR_GL1 says EL0", cpu.apl6[HV_SPSR_GL1] & 0xf, 0);

    /* An IRQ, too. */
    start(1);
    hv_gxf_insn(&cpu, 0x00201420, PA);
    cpu.pc = PA + 0x3000;
    hv_take_exception(&cpu, HV_EXC_IRQ, 0, 0, 0, PA + 0x3000);
    check("IRQ at GL1", cpu.pc, PA + 0x2280);
    check("IRQ's ELR_GL1", cpu.apl6[HV_ELR_GL1], PA + 0x3000);

    /* GEXIT outside GL1, and everything on a Mac board, is undefined. */
    start(1);
    check("GEXIT at EL1", (uint64_t)hv_gxf_insn(&cpu, 0x00201400, PA), 0);
    cpu.el = 0;
    check("GENTER at EL0", (uint64_t)hv_gxf_insn(&cpu, 0x00201420, PA), 0);
    start(0);
    hv_flush_blocks(&m);
    static const uint32_t nop[] = {0xd503201f, 0xd503201f};
    code(PA, caller, sizeof caller);
    code(PA + 0x4200, nop, sizeof nop);
    run(PA + 0x4204);
    check("GENTER on a Mac board is undefined", cpu.pc, PA + 0x4204);
    check("its syndrome", cpu.esr_el1, 0x02000000);
}

static void registers(void) {
    uint64_t v = 0;
    start(1);
    check("SP_GL1 does not exist at EL1", (uint64_t)hv_gxf_read(&cpu, 6, HV_SP_GL1, &v), (uint64_t)-1);
    check("nor can it be written", (uint64_t)hv_gxf_write(&cpu, 6, HV_VBAR_GL1, 1), (uint64_t)-1);
    hv_gxf_read(&cpu, 6, HV_APSTS, &v);
    check("APSTS: keys ready", v & 1, 1);
    /* The locks the SPTM leaves behind, with the value it uses. */
    hv_gxf_write(&cpu, 6, HV_SPRR_PPERM, 0x2020a52a302abae6ull);
    hv_gxf_write(&cpu, 6, HV_SPRR_PMASK, 0x40010);
    hv_gxf_write(&cpu, 6, HV_SPRR_CONFIG, 0xff);
    hv_gxf_write(&cpu, 6, HV_SPRR_PPERM, 0x2020a52a302abbe6ull);
    check("EL1 may flip a bit the mask leaves it", cpu.apl6[HV_SPRR_PPERM], 0x2020a52a302abbe6ull);
    hv_gxf_write(&cpu, 6, HV_SPRR_PPERM, ~0ull);
    check("and no other", cpu.apl6[HV_SPRR_PPERM] & ~((3ull << 8) | (3ull << 36)), 0x2020a52a302abbe6ull & ~((3ull << 8) | (3ull << 36)));
    hv_gxf_write(&cpu, 6, HV_SPRR_CONFIG, 0);
    check("SPRR cannot be turned off from EL1", cpu.apl6[HV_SPRR_CONFIG], 0xff);
    hv_gxf_write(&cpu, 6, HV_GXF_CONFIG, 0x2f);
    hv_gxf_write(&cpu, 6, HV_GXF_ENTER, 0x1234);
    check("nor GXF_ENTER moved", cpu.apl6[HV_GXF_ENTER], PA + 0x1000);
}

/* One page through a two-level 16 KB table, for each of the 16 permission numbers and all four levels. */
static void permissions(void) {
    static const char *const el[16] = {"---", "r-x", "r--", "rw-", "---", "r-x", "r--", "---", "---", "--x", "r--", "rw-", "---", "r-x", "r--", "rw-"};
    static const char *const gl[4] = {"---", "r-x", "r--", "rw-"};
    uint64_t l2 = PA + 0x40000, l3 = PA + 0x44000, va = 0x8000;
    for (int idx = 0; idx < 16; idx++)
        for (int nib = 0; nib < 16; nib++)
            for (int level = 0; level < 4; level++) {
                int is1 = level & 1, guarded = level >> 1;
                start(1);
                memset(ram + 0x40000, 0, 0x8000);
                *(uint64_t *)(ram + 0x40000) = l3 | 3;
                *(uint64_t *)(ram + 0x44000 + 8 * (va >> 14)) = (PA + 0x8000) | 3 | 1 << 10 | (uint64_t)(idx >> 2) << 6 | (uint64_t)(idx & 1) << 53 | (uint64_t)(idx >> 1 & 1) << 54;
                cpu.tcr_el1 = 28 | 2ull << 14 | 1ull << 23 | 2ull << 32;
                cpu.ttbr0_el1 = l2;
                cpu.sctlr_el1 = 1 | 1ull << 19; /* WXN does not take part */
                cpu.pstate_extra = 1u << 22;    /* nor does PAN */
                hv_gxf_write(&cpu, 6, HV_SPRR_PPERM, is1 ? (uint64_t)nib << (4 * idx) : 0);
                hv_gxf_write(&cpu, 6, HV_SPRR_UPERM, is1 ? 0 : (uint64_t)nib << (4 * idx));
                hv_gxf_write(&cpu, 6, HV_SPRR_CONFIG, 1);
                cpu.gl = (uint32_t)guarded;
                const char *want = guarded ? gl[nib >> 2] : el[nib];
                char got[4] = "---";
                HvWalk w;
                hv_mmu_walk(&cpu, va, HV_ACC_READ, is1, &w); if (!w.fsc) got[0] = 'r';
                hv_mmu_walk(&cpu, va, HV_ACC_WRITE, is1, &w); if (!w.fsc) got[1] = 'w';
                hv_mmu_walk(&cpu, va, HV_ACC_EXEC, is1, &w); if (!w.fsc) got[2] = 'x';
                checks++;
                if (strcmp(got, want)) {
                    printf("  FAIL index %d nibble %x at %s%d: %s, expected %s\n", idx, nib, guarded ? "GL" : "EL", is1, got, want);
                    failures++;
                }
            }
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    hv_machine_init(&m, 4 << 20);
    ram = aligned_alloc(65536, SIZE);
    memset(ram, 0, SIZE);
    hv_machine_add_ram(&m, PA, SIZE, ram, 0);
    instructions();
    registers();
    permissions();
    printf("test_gxf: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
