/* The virtual iPhone's own devices (devices/vphone.c), driven the way iBoot drives them. */
#include <stdio.h>
#include <string.h>

#include "vmapple.h"

static HvMachine m;
static HvCpu cpu;
static int fails, checks;

static void check(const char *what, uint64_t got, uint64_t want) {
    checks++;
    if (got == want) return;
    fails++;
    printf("FAIL %s: got %llx, want %llx\n", what, (unsigned long long)got, (unsigned long long)want);
}

static uint32_t rd32(uint64_t pa) { uint32_t v = 0xdeadbeef; hv_phys_read(&m, pa, &v, 4); return v; }
static uint64_t rd64(uint64_t pa) { uint64_t v = 0xdeadbeef; hv_phys_read(&m, pa, &v, 8); return v; }
static void wr32(uint64_t pa, uint32_t v) { hv_phys_write(&m, pa, &v, 4); }
static void wr64(uint64_t pa, uint64_t v) { hv_phys_write(&m, pa, &v, 8); }

static void sep_send(unsigned ep, unsigned tag, unsigned op, unsigned param) {
    wr64(VPHONE_SEP + 0x200, ep | tag << 8 | op << 16 | (uint64_t)param << 24);
    wr64(VPHONE_SEP + 0x208, 0);
}
static int sep_waiting(void) { return !(rd32(VPHONE_SEP + 0x1c) & VPHONE_MBOX_EMPTY); }
static uint64_t sep_take(void) {
    uint64_t v = rd64(VPHONE_SEP + 0x100);
    rd64(VPHONE_SEP + 0x108);
    return v;
}

int main(void) {
    if (hv_machine_init(&m, 16 << 20) != 0) return 1;
    HvVmapple mac = {.ram_fd = -1}, phone = {.ram_fd = -1};
    HvCfgParams cfg = {.nr_cpus = 1};
    /* A virtual Mac has neither device. */
    if (hv_vmapple_create(&mac, &m, &cpu, 64 << 20, NULL, NULL, &cfg, NULL) != 0) return 1;
    check("a Mac board has no iPhone devices", mac.vphone != NULL, 0);
    uint32_t v;
    check("nothing at the SEP address on a Mac", hv_phys_read(&m, VPHONE_SEP + 0x1c, &v, 4) == 0, 0);
    hv_vmapple_destroy(&mac);
    hv_machine_free(&m);

    memset(&m, 0, sizeof m);
    if (hv_machine_init(&m, 16 << 20) != 0) return 1;
    cfg.board_id = VPHONE_BOARD_VRESEARCH101;
    if (hv_vmapple_create(&phone, &m, &cpu, 64 << 20, NULL, NULL, &cfg, NULL) != 0) return 1;
    check("an iPhone board has them", phone.vphone != NULL, 1);
    check("the config region names the board", rd32(VMAPPLE_CONFIG + 0x10), 0x90);

    /* Mailbox */
    wr32(VPHONE_SEP + 0x14, 1u << 31);
    check("the start bit sticks", rd32(VPHONE_SEP + 0x14), 1u << 31);
    check("room to send", rd32(VPHONE_SEP + 0x20), VPHONE_MBOX_EMPTY);
    check("nothing received yet", sep_waiting(), 0);
    sep_send(0xff, 0x11, 1, 0);
    check("ping", sep_take(), 0x6511ff | 0ull << 32);
    sep_send(0xff, 0x12, 4, 0);
    check("no nonce to read before one is made", sep_waiting(), 0);
    check("which counts as unanswered", hv_vphone_sep_unanswered(phone.vphone), 1);
    sep_send(0xff, 0x13, 3, 0);
    check("making a nonce: 160 bits", sep_take(), 0x6713ff | 160ull << 32);
    check("the reply is taken once", sep_waiting(), 0);
    uint32_t a[5], b[5], any = 0;
    for (unsigned i = 0; i < 5; i++) {
        sep_send(0xff, 0x20 + i, 4, i);
        uint64_t r = sep_take();
        check("nonce word header", (uint32_t)r, 0x6800ff | (0x20 + i) << 8 | i << 24);
        any |= a[i] = (uint32_t)(r >> 32);
    }
    check("the nonce is not zero (iBoot panics on that)", any != 0, 1);
    sep_send(0xff, 0x30, 4, 5);
    check("there is no sixth nonce word", sep_waiting(), 0);
    sep_send(0xff, 0x31, 3, 0), sep_take();
    for (unsigned i = 0; i < 5; i++) sep_send(0xff, 0x40, 4, i), b[i] = (uint32_t)(sep_take() >> 32);
    check("a new nonce is a different one", memcmp(a, b, sizeof a) != 0, 1);
    uint64_t before = hv_vphone_sep_unanswered(phone.vphone);
    sep_send(0xff, 0x50, 5, 0); /* start sepOS */
    sep_send(7, 0x51, 1, 0);    /* a sepOS endpoint */
    check("nothing pretends to be sepOS", sep_waiting(), 0);
    check("both requests are counted", hv_vphone_sep_unanswered(phone.vphone), before + 2);
    for (int i = 0; i < 12; i++) sep_send(0xff, i, 1, 0);
    int n = 0;
    while (sep_waiting() && n < 100) sep_take(), n++;
    check("replies nobody reads do not overflow", n, 8);

    /* Boot state */
    check("no sealed hash after reset", rd32(VPHONE_BOOT + 0xd4), 0);
    wr32(VPHONE_BOOT + 0x90, 0x12345678);
    wr32(VPHONE_BOOT + 0xd4, 1);
    wr32(VPHONE_BOOT + 0xd4, 1u << 16 | 1);
    wr32(VPHONE_BOOT + 0x90, 0);
    wr32(VPHONE_BOOT + 0xd4, 0);
    check("a locked hash stays", rd32(VPHONE_BOOT + 0x90), 0x12345678);
    check("and so does its lock", rd32(VPHONE_BOOT + 0xd4), 0x10001);
    wr32(VPHONE_BOOT + 0xd8, 7);
    check("the second hash has its own lock", rd32(VPHONE_BOOT + 0xd8), 7);
    wr32(VPHONE_BOOT + 0x400, 1u << 30);
    wr32(VPHONE_BOOT + 0x400, 2);
    check("one-way bits only get set", rd32(VPHONE_BOOT + 0x400), 1u << 30 | 2);

    hv_vmapple_destroy(&phone);
    printf("vphone: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
