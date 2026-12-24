#ifndef HENGEVM_GXF_H
#define HENGEVM_GXF_H

#include <stdint.h>

#include "cpu.h"

/* Apple's guarded execution (GXF) and shadow permission remapping (SPRR), as far as the iPhone's Secure Page Table
   Monitor (SPTM) needs them. Only for guests whose board asks for it (HvMachine.gxf): a virtual Mac does not have it,
   and there GENTER stays undefined and the registers read as zero.

   Guarded levels are lateral to the exception levels: GL1 and GL0 are EL1 and EL0 with HvCpu.gl set. They share the
   page tables but have their own stack pointer, vectors and exception registers, and see each page with the other half
   of its SPRR permissions. GENTER #imm goes from EL1 to GXF_ENTER at GL1, GEXIT comes back.

   Where this comes from: the register names and the permission table are public research (Sven Peter,
   "Apple Silicon Hardware Secrets: SPRR and Guarded Exception Levels", and the m1n1 project), and how the pieces are
   used was read from sptm.vresearch1 (cloudOS 26.1). No Apple or m1n1 code is copied. What is only inferred from how
   the SPTM behaves is marked "inferred" in gxf.c. */

/* HvCpu.apl6 holds S3_6_C15_Cm_op2, HvCpu.apl4 S3_4_C15_Cm_op2. */
#define HV_APL(crm, op2) ((crm) << 3 | (op2))
enum {
    HV_SPRR_CONFIG = HV_APL(1, 0), HV_GXF_CONFIG = HV_APL(1, 2), HV_SPRR_UPERM = HV_APL(1, 5), HV_SPRR_PPERM = HV_APL(1, 6),
    HV_SPRR_UMASK = HV_APL(3, 0), HV_SPRR_PMASK = HV_APL(3, 1),
    HV_GXF_STATUS = HV_APL(8, 0), HV_GXF_ENTER = HV_APL(8, 1), HV_GXF_ABORT = HV_APL(8, 2),
    HV_SP_GL1 = HV_APL(10, 0), HV_TPIDR_GL1 = HV_APL(10, 1), HV_VBAR_GL1 = HV_APL(10, 2), HV_SPSR_GL1 = HV_APL(10, 3),
    HV_ASPSR_GL1 = HV_APL(10, 4), HV_ESR_GL1 = HV_APL(10, 5), HV_ELR_GL1 = HV_APL(10, 6), HV_FAR_GL1 = HV_APL(10, 7),
    HV_APSTS = HV_APL(12, 4),
};

/* GENTER #imm is 0x00201420 | imm, GEXIT is 0x00201400. */
#define HV_IS_GENTER(insn) (((insn) & 0xffffffe0u) == 0x00201420u)
#define HV_IS_GEXIT(insn)  ((insn) == 0x00201400u)

/* Runs a GENTER or GEXIT at pc. Returns 0 if it is undefined here (the caller raises that). */
int hv_gxf_insn(HvCpu *cpu, uint32_t insn, uint64_t pc);

/* Moves between the guarded and the normal levels: banks the stack pointer and drops translations, whose permissions differ. */
void hv_gxf_switch(HvCpu *cpu, int gl);

/* The register at apl6/apl4[idx], op1 being 6 or 4. Returns 0, or -1 if it does not exist at this level. */
int hv_gxf_read(HvCpu *cpu, int op1, uint32_t idx, uint64_t *v);
int hv_gxf_write(HvCpu *cpu, int op1, uint32_t idx, uint64_t v);

/* Whether page permissions go through SPRR now, and what a page with these descriptor bits allows at el (0 or 1). */
static inline int hv_sprr_on(const HvCpu *cpu) { return cpu->apl6[HV_SPRR_CONFIG] & 1; }
enum { HV_SPRR_R = 1, HV_SPRR_W = 2, HV_SPRR_X = 4 };
int hv_sprr_perms(const HvCpu *cpu, int el, int ap, int pxn, int uxn, int gl);

#endif
