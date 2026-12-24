#include "vphone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/machine.h"

/* The mailbox. A message is 16 bytes; the first eight are {u8 endpoint, u8 tag, u8 opcode, u8 parameter, u32 data}
   and iBoot leaves the rest zero. The write that ends at +0x20f sends; the read of +0x108 takes the reply away. */
enum {
    MB_RX_CTRL = 0x1c, MB_TX_CTRL = 0x20, MB_RX = 0x100, MB_TX = 0x200,
    EP_BOOTROM = 0xff,
    OP_PING = 1, OP_STATUS = 2, OP_MAKE_NONCE = 3, OP_GET_NONCE = 4, OP_REPLY = 100, /* a reply's opcode is the request's plus this */
    QUEUE = 8,
};

/* The boot-state block. Two sealed hashes, 64 bytes each, with a state word after them: bit 0 says the hash is set
   and bit 16 locks the hash and the word until reset. +0x400 collects one-way bits (iBoot only ever ORs into it). */
enum { BS_HASH0 = 0x90, BS_STATE0 = 0xd4, BS_HASH1 = 0xd8, BS_STATE1 = 0x11c, BS_STICKY = 0x400, BS_LOCK = 1u << 16 };

struct HvVphone {
    HvMachine *m;
    uint8_t sep[VPHONE_SEP_SIZE], boot[VPHONE_BOOT_SIZE];
    uint64_t reply[QUEUE];
    int head, count;
    uint8_t nonce[VPHONE_SEP_NONCE];
    int has_nonce;
    uint64_t unanswered;
};

static uint32_t get32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

static int random_bytes(uint8_t *to, size_t n) {
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f) return -1;
    size_t got = fread(to, 1, n, f);
    fclose(f);
    return got == n ? 0 : -1;
}

static void sep_message(HvVphone *v, uint64_t w) {
    uint32_t ep = w & 0xff, op = w >> 16 & 0xff, param = w >> 24 & 0xff, data = 0;
    int known = ep == EP_BOOTROM && v->count < QUEUE;
    if (known && op == OP_PING) data = 0;
    else if (known && op == OP_STATUS) data = 1;
    else if (known && op == OP_MAKE_NONCE && random_bytes(v->nonce, sizeof v->nonce) == 0) data = 8 * VPHONE_SEP_NONCE, v->has_nonce = 1;
    else if (known && op == OP_GET_NONCE && v->has_nonce && param < VPHONE_SEP_NONCE / 4) data = get32(v->nonce + 4 * param);
    else {
        v->unanswered++;
        if (v->m->log) fprintf(stderr, "hengevm: sep: no enclave to answer endpoint 0x%x opcode %u (%016llx)\n", ep, op, (unsigned long long)w);
        return;
    }
    v->reply[(v->head + v->count++) % QUEUE] = (w & 0xff00ffffull) | (uint64_t)(op + OP_REPLY) << 16 | (uint64_t)data << 32;
}

static uint64_t sep_read(void *opaque, uint64_t off, unsigned size) {
    HvVphone *v = opaque;
    uint64_t r = 0;
    if (off == MB_RX_CTRL) return v->count ? 0 : VPHONE_MBOX_EMPTY;
    if (off == MB_TX_CTRL) return VPHONE_MBOX_EMPTY; /* messages are handled as they are written */
    if (off == MB_RX) return v->count ? v->reply[v->head] : 0;
    if (off == MB_RX + 8) {
        if (v->count) v->head = (v->head + 1) % QUEUE, v->count--;
        return 0;
    }
    if (off + size <= sizeof v->sep) memcpy(&r, v->sep + off, size);
    return r;
}

static void sep_write(void *opaque, uint64_t off, uint64_t val, unsigned size) {
    HvVphone *v = opaque;
    if (off + size > sizeof v->sep) return;
    memcpy(v->sep + off, &val, size);
    if (off + size == MB_TX + 16) {
        uint64_t w;
        memcpy(&w, v->sep + MB_TX, 8);
        sep_message(v, w);
    }
}

static uint64_t boot_read(void *opaque, uint64_t off, unsigned size) {
    HvVphone *v = opaque;
    uint64_t r = 0;
    if (off + size <= sizeof v->boot) memcpy(&r, v->boot + off, size);
    if (v->m->log > 1) fprintf(stderr, "hengevm: boot state read +%llx (size %u) = %llx\n", (unsigned long long)off, size, (unsigned long long)r);
    return r;
}

static void boot_write(void *opaque, uint64_t off, uint64_t val, unsigned size) {
    HvVphone *v = opaque;
    if (v->m->log > 1) fprintf(stderr, "hengevm: boot state write +%llx (size %u) = %llx\n", (unsigned long long)off, size, (unsigned long long)val);
    if (off + size > sizeof v->boot) return;
    uint64_t end = off + size;
    if (end > BS_HASH0 && off < BS_STATE0 + 4 && (get32(v->boot + BS_STATE0) & BS_LOCK)) return;
    if (end > BS_HASH1 && off < BS_STATE1 + 4 && (get32(v->boot + BS_STATE1) & BS_LOCK)) return;
    if (off == BS_STICKY) val |= get32(v->boot + BS_STICKY);
    memcpy(v->boot + off, &val, size);
}

HvVphone *hv_vphone_create(HvMachine *m) {
    HvVphone *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    v->m = m;
    hv_machine_add_mmio(m, VPHONE_SEP, VPHONE_SEP_SIZE, v, sep_read, sep_write, "sep");
    hv_machine_add_mmio(m, VPHONE_BOOT, VPHONE_BOOT_SIZE, v, boot_read, boot_write, "boot-state");
    return v;
}

void hv_vphone_destroy(HvVphone *v) { free(v); }
uint64_t hv_vphone_sep_unanswered(const HvVphone *v) { return v->unanswered; }
