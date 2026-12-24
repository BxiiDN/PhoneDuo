#include "klog.h"

#include <string.h>

/* XNU bsd/sys/msgbuf.h: { int msg_magic, msg_size, msg_bufx, msg_bufr; char *msg_bufc; }. bufx is where the next
   character goes; the text wraps around. */
#define MAGIC 0x063061u
#define MAX_LOG (1u << 24)

static uint64_t load(const HvKlog *k, uint64_t pa) {
    uint64_t v = 0;
    if (pa >= k->ram_base && pa - k->ram_base <= k->ram_size - 8) memcpy(&v, k->ram + (pa - k->ram_base), 8);
    return v;
}

/* A kernel address through the guest's tables (16 KB pages). 0 if it is not mapped. */
static uint64_t translate(const HvKlog *k, uint64_t ttbr1, uint64_t tcr, uint64_t va) {
    const uint64_t field = 0x0000ffffffffc000ull;
    int bits = 64 - (int)(tcr >> 16 & 0x3f);
    if (bits < 26 || bits > 48 || va >> bits != ~0ull >> bits) return 0;
    uint64_t table = ttbr1 & field;
    for (int level = bits > 47 ? 0 : bits > 36 ? 1 : bits > 25 ? 2 : 3; level <= 3; level++) {
        int shift = 14 + 11 * (3 - level), top = bits < shift + 11 ? bits : shift + 11;
        uint64_t d = load(k, table + ((va & ((1ull << top) - 1)) >> shift) * 8);
        if (!(d & 1)) return 0;
        if (level == 3) return d & 2 ? (d & field) | (va & 0x3fff) : 0;
        if (!(d & 2)) return level == 2 ? (d & field & ~((1ull << shift) - 1)) | (va & ((1ull << shift) - 1)) : 0;
        table = d & field;
    }
    return 0;
}

/* Copies n bytes at a kernel address, page by page. */
static int copy(const HvKlog *k, uint64_t ttbr1, uint64_t tcr, uint64_t va, char *out, size_t n) {
    while (n) {
        size_t here = 0x4000 - (va & 0x3fff);
        if (here > n) here = n;
        uint64_t pa = translate(k, ttbr1, tcr, va);
        if (pa < k->ram_base || pa - k->ram_base > k->ram_size - here) return -1;
        memcpy(out, k->ram + (pa - k->ram_base), here);
        out += here, va += here, n -= here;
    }
    return 0;
}

static size_t read_at(const HvKlog *k, uint64_t at, uint64_t ttbr1, uint64_t tcr, char *out, size_t size) {
    uint32_t h[4];
    uint64_t text;
    memcpy(h, k->ram + at, 16);
    memcpy(&text, k->ram + at + 16, 8);
    if (h[0] != MAGIC || h[1] < 0x1000 || h[1] > MAX_LOG || h[2] > h[1] || h[3] > h[1] || text >> 40 != 0xffffff - 1) return 0;
    uint32_t next = h[2] % h[1], want = h[1];
    if (want > size - 1) want = (uint32_t)(size - 1);
    /* the last `want` characters before `next` */
    uint32_t from = (next + h[1] - want) % h[1], first = h[1] - from < want ? h[1] - from : want;
    if (copy(k, ttbr1, tcr, text + from, out, first) || copy(k, ttbr1, tcr, text, out + first, want - first)) return 0;
    size_t n = 0;
    for (uint32_t i = 0; i < want; i++) /* the part not written yet is zeros */
        if (out[i]) out[n++] = out[i] == '\n' || out[i] == '\t' || (out[i] >= ' ' && out[i] < 127) ? out[i] : '.';
    out[n] = 0;
    return n;
}

size_t hv_klog_read(HvKlog *k, uint64_t ttbr1, uint64_t tcr, char *out, size_t size) {
    if (size < 2) return 0;
    out[0] = 0;
    if (!k->ram || k->ram_size < 0x4000 || !(ttbr1 & 0xffffffffc000ull)) return 0;
    if (k->header) {
        size_t n = read_at(k, k->header, ttbr1, tcr, out, size);
        if (n) return n;
        k->header = 0; /* another kernel, or none */
    }
    uint64_t end = k->ram_size & ~7ull;
    for (uint64_t left = 256u << 20; left && k->searched + 24 <= end; k->searched += 8, left -= 8) {
        uint32_t w;
        memcpy(&w, k->ram + k->searched, 4);
        if (w != MAGIC) continue;
        size_t n = read_at(k, k->searched, ttbr1, tcr, out, size);
        if (n) return k->header = k->searched, n;
    }
    if (k->searched + 24 > end) k->searched = 0;
    out[0] = 0;
    return 0;
}
