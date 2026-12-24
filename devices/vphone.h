#ifndef HENGEVM_VPHONE_H
#define HENGEVM_VPHONE_H

#include <stdint.h>

#include "gicv3.h"

/* What Apple's virtual iPhone boards (vresearch101ap, vphone600ap) have and the virtual Mac (vma2macosap) does not:

   1. the mailbox to the Secure Enclave ("iop-sep,vpiop" in the device tree), at VPHONE_SEP;
   2. a block of boot-state registers at VPHONE_BOOT, not in the device tree; iBoot has the address built in.

   Both layouts come from what iBoot-13822.42.2 (iBSS.vresearch101 in the cloudOS 26.1 IPSW) reads and writes, and are
   known only as far as that code uses them. docs/FIRMWARE.md has the details.

   There is NO Secure Enclave behind the mailbox: no SEP boot ROM, no sepOS, no keys, no attestation. It answers the
   four requests iBoot makes of the SEP *boot ROM* before any sepOS is loaded (ping, status, make a nonce, read it),
   with a nonce from the host's random number generator. Everything else is counted, logged, and left unanswered, so
   firmware that needs a real enclave reaches its own timeout instead of being told something untrue. */
#define VPHONE_SEP       0x30250000ull
#define VPHONE_SEP_SIZE  0x1000u
#define VPHONE_BOOT      0x00600000ull
#define VPHONE_BOOT_SIZE 0x8000u

#define VPHONE_BOARD_VRESEARCH101 0x90u
#define VPHONE_BOARD_VPHONE600    0x91u

/* Mailbox control words (+0x1c receive, +0x20 send). */
#define VPHONE_MBOX_FULL  (1u << 16)
#define VPHONE_MBOX_EMPTY (1u << 17)

#define VPHONE_SEP_NONCE 20 /* bytes */

typedef struct HvVphone HvVphone;

/* Adds both devices to the machine. NULL when out of memory. */
HvVphone *hv_vphone_create(HvMachine *m);
void hv_vphone_destroy(HvVphone *v);
/* Messages the guest sent that nothing answered: how much of a Secure Enclave the firmware wanted. */
uint64_t hv_vphone_sep_unanswered(const HvVphone *v);

#endif
