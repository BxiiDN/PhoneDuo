#include "klog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BASE 0x70000000ull
#define SIZE (4u << 20)
static uint8_t *ram;
static int bad, checks;
static void check(const char *what, int ok) {
    checks++;
    if (!ok) bad++, fprintf(stderr, "FAIL: %s\n", what);
}
static void put(uint64_t pa, uint64_t v) { memcpy(ram + (pa - BASE), &v, 8); }
static void header(uint64_t at, uint32_t size, uint32_t next, uint64_t text) {
    uint32_t h[4] = {0x063061, size, next, 0};
    memcpy(ram + at, h, 16);
    memcpy(ram + at + 16, &text, 8);
}

int main(void) {
    ram = calloc(1, SIZE);
    /* 47-bit kernel addresses, 16 KB pages: three levels. The text's two pages lie apart in memory. */
    const uint64_t tcr = 17ull << 16, l1 = BASE + 0x4000, l2 = BASE + 0x8000, l3 = BASE + 0xc000;
    const uint64_t va = 0xfffffe0043360000ull, text = va + 0x2a50;
    put(l1 + ((va & ((1ull << 47) - 1)) >> 36) * 8, l2 | 3);
    put(l2 + ((va >> 25) & 0x7ff) * 8, l3 | 3);
    put(l3 + ((va >> 14) & 0x7ff) * 8, (BASE + 0x100000) | 3);
    put(l3 + (((va >> 14) & 0x7ff) + 1) * 8, (BASE + 0x200000) | 3);
    char out[0x5000];
    HvKlog k = {.ram = ram, .ram_base = BASE, .ram_size = SIZE};
    check("nothing before the kernel has one", hv_klog_read(&k, l1, tcr, out, sizeof out) == 0 && out[0] == 0);
    check("nothing without tables", hv_klog_read(&k, 0, tcr, out, sizeof out) == 0);

    header(0x30000, 0x4000, 0, 0x1234);                /* the magic by accident, with no kernel address */
    header(0x30100, 0x4000, 0, 0xfffffe0099990000ull); /* one that is not mapped */
    const uint64_t at = 0x3a628;
    header(at, 0x4000, 14, text);
    memcpy(ram + 0x100000 + 0x2a50, "Darwin Kernel\n", 14);
    size_t n = hv_klog_read(&k, l1, tcr, out, sizeof out);
    check("found, and only what was written", n == 14 && !strcmp(out, "Darwin Kernel\n") && k.header == at);

    /* Full and wrapped: the oldest text starts where the next character goes. */
    for (uint32_t i = 0; i < 0x4000; i++) {
        uint32_t o = 0x2a50 + i;
        ram[(o < 0x4000 ? 0x100000 : 0x200000) + (o & 0x3fff)] = "abcdefghijklmnopqrstuvwxyz012345"[i & 31];
    }
    header(at, 0x4000, 0x721, text);
    n = hv_klog_read(&k, l1, tcr, out, sizeof out);
    check("whole", n == 0x4000);
    check("in order", out[0] == 'b' && out[n - 1] == 'a' && !strncmp(out + 0x4000 - 0x721 - 2, "45ab", 4));
    n = hv_klog_read(&k, l1, tcr, out, 11);
    check("a short buffer gets the newest", n == 10 && !strcmp(out, "xyz012345a"));
    ram[0x100000 + 0x2a50 + 0x720] = 0x1b;
    hv_klog_read(&k, l1, tcr, out, 11);
    check("control characters do not reach the screen", out[9] == '.');

    header(at, 0x4000, 0x5000, text);
    check("a broken header is not followed", hv_klog_read(&k, l1, tcr, out, sizeof out) == 0 && k.header == 0);
    printf("test_klog: %d checks, %d failed\n", checks, bad);
    return bad != 0;
}
