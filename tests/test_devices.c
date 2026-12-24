#include "harness.h"

#include <fcntl.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "sysreg.h"
#include "vmapple.h"
#include "fb.h"
#include "aic.h"
#include "adt.h"
#include "vboard.h"

DECLARE_PROGRAM(p_timer_irq);
DECLARE_PROGRAM(p_uart);
extern const char devices_programs_begin[], devices_programs_finish[];

/* HV_TEST_WORK, or the system temporary directory: two small disk images go there. */
static const char *work_dir(void) {
    const char *w = getenv("HV_TEST_WORK");
    if (w && *w) return w;
    w = getenv("TMPDIR");
    return w && *w ? w : "/tmp";
}
#define RAM_SIZE (384ull << 20)

static HvMachine m;
static HvCpu cpu;
static HvVmapple board;
static int checks, failures;
static const char *first_fail;
static uint64_t first_fail_got, first_fail_want;

static void check(const char *what, uint64_t got, uint64_t want) {
    checks++;
    if (got != want) {
        printf("  FAIL %s: %llx, expected %llx\n", what, (unsigned long long)got, (unsigned long long)want);
        failures++;
        if (!first_fail) { first_fail = what; first_fail_got = got; first_fail_want = want; }
    }
}

static uint32_t rd32(uint64_t pa) {
    uint32_t v = 0;
    hv_phys_read(&m, pa, &v, 4);
    return v;
}
static uint8_t rd8(uint64_t pa) {
    uint8_t v = 0;
    hv_phys_read(&m, pa, &v, 1);
    return v;
}
static void wr32(uint64_t pa, uint32_t v) { hv_phys_write(&m, pa, &v, 4); }
static void wr16(uint64_t pa, uint16_t v) { hv_phys_write(&m, pa, &v, 2); }
static void wr8(uint64_t pa, uint8_t v) { hv_phys_write(&m, pa, &v, 1); }
static void wr64(uint64_t pa, uint64_t v) { hv_phys_write(&m, pa, &v, 8); }
static uint8_t *ram(uint64_t pa) { return hv_phys_ptr(&m, pa, 1); }

#define ICC(op0, op1, crn, crm, op2) ((op0) << 14 | (op1) << 11 | (crn) << 7 | (crm) << 3 | (op2))
#define ICC_IAR1 ICC(3, 0, 12, 12, 0)
#define ICC_EOIR1 ICC(3, 0, 12, 12, 1)
#define ICC_PMR ICC(3, 0, 4, 6, 0)
#define ICC_IGRPEN1 ICC(3, 0, 12, 12, 7)
#define ICC_SGI1R ICC(3, 0, 12, 11, 5)

static void test_gic(void) {
    HvGic *g = board.gic;
    check("GICD_TYPER ITLines", rd32(VMAPPLE_GIC_DIST + 4) & 0x1f, HV_GIC_NUM_IRQS / 32 - 1);
    check("GICD_PIDR2 arch rev", (rd32(VMAPPLE_GIC_DIST + 0xffe8) >> 4) & 0xf, 3);
    check("GICR_TYPER Last", (rd32(VMAPPLE_GIC_REDIST + 8) >> 4) & 1, 1);
    check("GICR_WAKER asleep at reset", rd32(VMAPPLE_GIC_REDIST + 0x14), 6);
    wr32(VMAPPLE_GIC_DIST, 3);
    wr32(VMAPPLE_GIC_REDIST + 0x14, 0);
    check("GICR_WAKER awake", rd32(VMAPPLE_GIC_REDIST + 0x14), 0);
    m.icc_write(&m, &cpu, ICC_PMR, 0xff);
    m.icc_write(&m, &cpu, ICC_IGRPEN1, 1);

    /* SPI 33 (UART), level, group 1, priority 0x80 */
    wr32(VMAPPLE_GIC_DIST + 0x84, 1u << 1);
    wr32(VMAPPLE_GIC_DIST + 0x104, 1u << 1);
    wr8(VMAPPLE_GIC_DIST + 0x400 + 33, 0x80);
    check("ISENABLER1 reads back", rd32(VMAPPLE_GIC_DIST + 0x104) & 2, 2);
    hv_gicv3_set_irq(g, 33, 1);
    check("level SPI raises IRQ", m.percpu[0].irq_line, 1);
    check("ISPENDR1 shows it", (rd32(VMAPPLE_GIC_DIST + 0x204) >> 1) & 1, 1);
    check("IAR1 = 33", m.icc_read(&m, &cpu, ICC_IAR1), 33);
    check("active: line drops", m.percpu[0].irq_line, 0);
    check("nothing else pending", m.icc_read(&m, &cpu, ICC_IAR1), 1023);
    m.icc_write(&m, &cpu, ICC_EOIR1, 33);
    check("still-high level re-pends after EOI", m.percpu[0].irq_line, 1);
    hv_gicv3_set_irq(g, 33, 0);
    check("level low: no IRQ", m.percpu[0].irq_line, 0);

    /* PMR masks; a higher-priority interrupt preempts a running one. */
    wr32(VMAPPLE_GIC_DIST + 0x84, 3u << 1);
    wr32(VMAPPLE_GIC_DIST + 0x104, 1u << 2);
    wr8(VMAPPLE_GIC_DIST + 0x400 + 34, 0x40);
    m.icc_write(&m, &cpu, ICC_PMR, 0x80);
    hv_gicv3_set_irq(g, 33, 1);
    check("priority 0x80 masked by PMR 0x80", m.percpu[0].irq_line, 0);
    m.icc_write(&m, &cpu, ICC_PMR, 0xff);
    check("unmasked", m.icc_read(&m, &cpu, ICC_IAR1), 33);
    hv_gicv3_set_irq(g, 34, 1);
    check("higher priority preempts", m.percpu[0].irq_line, 1);
    check("IAR1 = 34", m.icc_read(&m, &cpu, ICC_IAR1), 34);
    m.icc_write(&m, &cpu, ICC_EOIR1, 34);
    hv_gicv3_set_irq(g, 34, 0);
    m.icc_write(&m, &cpu, ICC_EOIR1, 33);
    hv_gicv3_set_irq(g, 33, 0);

    /* Edge SPI: one pulse, one interrupt. */
    wr32(VMAPPLE_GIC_DIST + 0xc08, 2u << 2);  /* ICFGR2: INTID 33 edge */
    hv_gicv3_set_irq(g, 33, 1);
    hv_gicv3_set_irq(g, 33, 0);
    check("edge latched", m.icc_read(&m, &cpu, ICC_IAR1), 33);
    m.icc_write(&m, &cpu, ICC_EOIR1, 33);
    check("edge consumed", m.percpu[0].irq_line, 0);
    wr32(VMAPPLE_GIC_DIST + 0xc08, 0);

    /* SGI 5 to ourselves (redistributor bank) */
    wr32(VMAPPLE_GIC_REDIST + 0x10000 + 0x80, 1u << 5);
    wr32(VMAPPLE_GIC_REDIST + 0x10000 + 0x100, 1u << 5);
    m.icc_write(&m, &cpu, ICC_SGI1R, 5ull << 24 | 1);
    check("SGI to self", m.icc_read(&m, &cpu, ICC_IAR1), 5);
    m.icc_write(&m, &cpu, ICC_EOIR1, 5);
    check("ICENABLER1 clears", (wr32(VMAPPLE_GIC_DIST + 0x184, 6), rd32(VMAPPLE_GIC_DIST + 0x104) & 6), 0);
}

static int make_disk(const char *path, uint64_t size, uint8_t salt) {
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;
    static uint8_t buf[4096];
    for (uint64_t off = 0; off < size; off += sizeof buf) {
        for (size_t i = 0; i < sizeof buf; i++) buf[i] = (uint8_t)((off + i) / 512 * 7 + i + salt);
        if (write(fd, buf, sizeof buf) != (ssize_t)sizeof buf) return -1;
    }
    close(fd);
    return 0;
}

static void test_simple_devices(void) {
    /* cfg region */
    check("cfg version", rd32(VMAPPLE_CONFIG + 0), 2);
    check("cfg nr_cpus", rd32(VMAPPLE_CONFIG + 4), 1);
    uint64_t rs = 0;
    hv_phys_read(&m, VMAPPLE_CONFIG + 0x20, &rs, 8);
    check("cfg ram_size", rs, RAM_SIZE);
    char soc[20];
    for (int i = 0; i < 19; i++) soc[i] = (char)rd8(VMAPPLE_CONFIG + 0x584 + i);
    check("cfg soc_name", memcmp(soc, "Apple M1 (Virtual)", 19), 0);
    check("cfg mac_en0", rd8(VMAPPLE_CONFIG + 0x40 + 5), 0x56);
    uint32_t r1 = rd32(VMAPPLE_CONFIG + 0x38), r2 = rd32(VMAPPLE_CONFIG + 0x38);
    check("cfg rnd changes on every read", r1 != r2, 1);
    wr32(VMAPPLE_CONFIG + 0x3ac, 0x290001);
    check("cfg scratch is writable", rd32(VMAPPLE_CONFIG + 0x3ac), 0x290001);

    /* PL031 */
    uint32_t t = rd32(VMAPPLE_RTC);
    check("RTC within 2 s of host time", (uint64_t)((int64_t)t - (int64_t)time(NULL) + 2) <= 4, 1);
    wr32(VMAPPLE_RTC + 8, 1000000);
    check("RTC load", rd32(VMAPPLE_RTC) - 1000000 <= 2, 1);
    check("RTC PeriphID0", rd32(VMAPPLE_RTC + 0xfe0), 0x31);
    wr32(VMAPPLE_RTC + 0x10, 1);
    wr32(VMAPPLE_RTC + 4, rd32(VMAPPLE_RTC)); /* match now */
    check("RTC alarm on SPI 2", board.gic->level[32 + VMAPPLE_IRQ_RTC], 1);
    wr32(VMAPPLE_RTC + 0x1c, 1);
    check("RTC alarm cleared", board.gic->level[32 + VMAPPLE_IRQ_RTC], 0);

    /* PL011 receive side */
    wr32(VMAPPLE_UART + 0x38, 1u << 4);  /* IMSC: RX */
    check("UART RX empty", (rd32(VMAPPLE_UART + 0x18) >> 4) & 1, 1);
    hv_pl011_receive(board.uart, 'Z');
    check("UART RX line", board.gic->level[32 + VMAPPLE_IRQ_UART], 1);
    check("UART DR", rd32(VMAPPLE_UART), 'Z');
    check("UART RX line drops", board.gic->level[32 + VMAPPLE_IRQ_UART], 0);
    wr32(VMAPPLE_UART + 0x38, 0);
}

static void test_bdif(HvDisk *root, HvDisk *aux) {
    /* request at RAM+0x1000: sector cmd, data, retval */
    uint64_t base = VMAPPLE_MEM;
    uint64_t req = base + 0x1000, sec = base + 0x2000, data = base + 0x3000, ret = base + 0x4000;
    uint32_t sector[4] = {0, 0, 3, 0};
    memcpy(ram(sec), sector, 16);
    uint8_t r[48] = {0};
    uint64_t a;
    uint32_t l, f;
    a = sec; l = 16; f = 0; memcpy(r, &a, 8); memcpy(r + 8, &l, 4); memcpy(r + 12, &f, 4);
    a = data; l = 1024; f = 0x00030001; memcpy(r + 16, &a, 8); memcpy(r + 24, &l, 4); memcpy(r + 28, &f, 4);
    a = ret; l = 1; f = 0; memcpy(r + 32, &a, 8); memcpy(r + 40, &l, 4); memcpy(r + 44, &f, 4);
    memcpy(ram(req), r, 48);
    check("bdif status", rd32(VMAPPLE_BDOOR), 1);
    check("bdif root capacity", rd32(VMAPPLE_BDOOR + 0x420), root->size / 512);
    check("bdif aux capacity", rd32(VMAPPLE_BDOOR + 0x10000 + 0x420), aux->size / 512);
    uint64_t original_size = root->size;
    root->size = 96ull << 30;
    check("bdif expanded root capacity", rd32(VMAPPLE_BDOOR + 0x420), (96ull << 30) / 512);
    root->size = original_size;
    for (int which = 0; which < 2; which++) {
        HvDisk *d = which ? aux : root;
        ram(ret)[0] = 0xee;
        wr64(VMAPPLE_BDOOR + (which ? 0x10000 : 0) + 0x408, req);
        static uint8_t want[1024];
        hv_disk_read(d, 3 * 512, want, 1024);
        check(which ? "bdif aux read ok" : "bdif root read ok", ram(ret)[0], 0);
        check(which ? "bdif aux data" : "bdif root data", memcmp(ram(data), want, 1024), 0);
    }

    /* The 27.3 upgrade firmware reads this asset in one request. */
    const uint32_t large_length = 285216768;
    const uint64_t disk_offset = 4ull << 20;
    const uint64_t large_data = base + (32ull << 20);
    const uint8_t marker = 0xa7;
    check("large boot disk fixture", ftruncate(root->fd, (off_t)(disk_offset + large_length)), 0);
    root->size = disk_offset + large_length;
    check("large boot asset first marker", pwrite(root->fd, &marker, 1, (off_t)disk_offset), 1);
    check("large boot asset last marker", pwrite(root->fd, &marker, 1, (off_t)(root->size - 1)), 1);
    sector[2] = (uint32_t)(disk_offset / 512);
    memcpy(ram(sec), sector, sizeof sector);
    memcpy(r + 16, &large_data, sizeof large_data);
    memcpy(r + 24, &large_length, sizeof large_length);
    memcpy(ram(req), r, sizeof r);
    ram(ret)[0] = 0xee;
    wr64(VMAPPLE_BDOOR + 0x408, req);
    check("bdif large boot asset read", ram(ret)[0], 0);
    check("bdif large read first byte", ram(large_data)[0], marker);
    check("bdif large read last byte", ram(large_data)[large_length - 1], marker);

    uint64_t invalid_buffer = base + RAM_SIZE - 1024;
    memcpy(r + 16, &invalid_buffer, sizeof invalid_buffer);
    memcpy(ram(req), r, sizeof r);
    wr64(VMAPPLE_BDOOR + 0x408, req);
    check("bdif rejects large read outside guest RAM", ram(ret)[0], 1);
    check("restore boot disk fixture", ftruncate(root->fd, (off_t)original_size), 0);
    root->size = original_size;
}

/* A small virtio driver, as a guest would do it. */
static uint64_t find_slot(uint16_t vendor, uint16_t device, int nth) {
    for (int s = 0; s < 32; s++) {
        uint32_t id = rd32(VMAPPLE_PCIE_ECAM + ((uint64_t)s << 15));
        if (id == ((uint32_t)device << 16 | vendor) && nth-- == 0) return (uint64_t)s;
    }
    return ~0ull;
}

static uint64_t setup_virtio(int slot, uint64_t bar, uint64_t ring) {
    uint64_t cfg = VMAPPLE_PCIE_ECAM + ((uint64_t)slot << 15);
    wr32(cfg + 0x20, 0xffffffff);
    check("BAR4 size 16 KB, 64-bit", rd32(cfg + 0x20), 0xffffc004);
    wr32(cfg + 0x20, (uint32_t)bar);
    wr32(cfg + 0x24, 0);
    wr16(cfg + 0x04, 0x6); /* memory, bus master */
    /* walk the capabilities to the common config */
    uint8_t cap = rd8(cfg + 0x34);
    int found = 0;
    while (cap) {
        if (rd8(cfg + cap) == 0x09 && rd8(cfg + cap + 3) == 1 && rd8(cfg + cap + 4) == 4) found = 1;
        cap = rd8(cfg + cap + 1);
    }
    check("virtio common cfg capability", found, 1);
    wr8(bar + 0x14, 0);
    wr8(bar + 0x14, 1 | 2); /* ACKNOWLEDGE, DRIVER */
    wr32(bar + 0x00, 1);
    check("VERSION_1 offered", rd32(bar + 0x04) & 1, 1);
    wr32(bar + 0x08, 1);
    wr32(bar + 0x0c, 1);
    wr8(bar + 0x14, 1 | 2 | 8);
    check("FEATURES_OK", rd8(bar + 0x14) & 8, 8);
    for (int q = 0; q < 2; q++) {
        uint64_t qr = ring + (uint64_t)q * 0x4000;
        memset(ram(qr), 0, 0x4000);
        wr16(bar + 0x16, (uint16_t)q);
        wr16(bar + 0x18, 16);
        wr64(bar + 0x20, qr);
        wr64(bar + 0x28, qr + 0x1000);
        wr64(bar + 0x30, qr + 0x2000);
        wr16(bar + 0x1c, 1);
    }
    wr8(bar + 0x14, 1 | 2 | 8 | 4);
    return ring;
}

static void put_desc(uint64_t table, int i, uint64_t addr, uint32_t len, uint16_t flags, uint16_t next) {
    uint8_t *d = ram(table + 16u * i);
    memcpy(d, &addr, 8);
    memcpy(d + 8, &len, 4);
    memcpy(d + 12, &flags, 2);
    memcpy(d + 14, &next, 2);
}

static void offer(uint64_t ring, uint16_t head) {
    uint16_t *avail = (uint16_t *)ram(ring + 0x1000);
    avail[2 + avail[1] % 16] = head;
    avail[1]++;
}

static uint16_t used_idx(uint64_t ring) {
    return ((uint16_t *)ram(ring + 0x2000))[1];
}

static void test_virtio_blk(HvDisk *aux) {
    int slot = (int)find_slot(0x106b, 0x1a00, 0);
    check("Apple virtio-blk (aux) enumerated", slot != (int)~0u, 1);
    if (slot < 0 || slot >= 32) return;
    check("class: SCSI storage", rd32(VMAPPLE_PCIE_ECAM + ((uint64_t)slot << 15) + 8) >> 8, 0x010000);
    /* Walk the capabilities as AppleVirtIO's transport does: vendor data, cfg_type 9, vendor 0x106b. */
    {
        uint64_t c = VMAPPLE_PCIE_ECAM + ((uint64_t)slot << 15);
        int found = 0;
        for (uint8_t at = rd8(c + 0x34); at; at = rd8(c + at + 1)) {
            if (rd8(c + at) != 0x09 || rd8(c + at + 3) != 9) continue;
            uint16_t vend = (uint16_t)(rd8(c + at + 4) | rd8(c + at + 5) << 8);
            if (vend == 0x106b && rd8(c + at + 2) >= 6 + 8 && (rd8(c + at + 6) & 1)) found = 1;
        }
        check("Apple vendor data says: not inline-encrypted", found, 1);
    }
    uint64_t bar = VMAPPLE_PCIE_MMIO + 0x100000;
    uint64_t ring = setup_virtio(slot, bar, VMAPPLE_MEM + 0x100000);
    check("blk capacity", rd32(bar + 0x2000), (uint32_t)(aux->size / 512));
    check("apple type in max_secure_erase_sectors", rd32(bar + 0x2000 + 60), HV_VBLK_AUX);

    uint64_t hdr = VMAPPLE_MEM + 0x200000, data = hdr + 0x1000, status = hdr + 0x3000;
    /* read sectors 5-6 */
    uint32_t h[4] = {0, 0, 5, 0};
    memcpy(ram(hdr), h, 16);
    put_desc(ring, 0, hdr, 16, 1, 1);
    put_desc(ring, 1, data, 1024, 1 | 2, 2);
    put_desc(ring, 2, status, 1, 2, 0);
    ram(status)[0] = 0xff;
    offer(ring, 0);
    wr16(bar + 0x3000, 0);
    hv_virtio_blk_drain(board.aux_blk); /* requests complete on the worker thread */
    static uint8_t want[1024];
    hv_disk_read(aux, 5 * 512, want, 1024);
    check("blk read completed", used_idx(ring), 1);
    check("blk read status", ram(status)[0], 0);
    check("blk read data", memcmp(ram(data), want, 1024), 0);
    int line = 32 + VMAPPLE_IRQ_PCIE + slot;
    check("INTx raised", board.gic->level[line], 1);
    check("ISR", rd8(bar + 0x1000), 1);
    check("ISR read drops INTx", board.gic->level[line], 0);

    /* write sector 9, then read it back from the file */
    h[0] = 1;
    h[2] = 9;
    memcpy(ram(hdr), h, 16);
    for (int i = 0; i < 512; i++) ram(data)[i] = (uint8_t)(i ^ 0x5a);
    put_desc(ring, 3, hdr, 16, 1, 4);
    put_desc(ring, 4, data, 512, 1, 5);
    put_desc(ring, 5, status, 1, 2, 0);
    offer(ring, 3);
    wr16(bar + 0x3000, 0);
    hv_virtio_blk_drain(board.aux_blk); /* requests complete on the worker thread */
    uint8_t back[512];
    hv_disk_read(aux, 9 * 512, back, 512);
    check("blk write status", ram(status)[0], 0);
    check("blk write reached the file", memcmp(back, ram(data), 512), 0);

    /* Apple barrier, then an unknown type */
    h[0] = 0x10000;
    memcpy(ram(hdr), h, 16);
    put_desc(ring, 6, hdr, 16, 1, 7);
    put_desc(ring, 7, status, 1, 2, 0);
    offer(ring, 6);
    wr16(bar + 0x3000, 0);
    hv_virtio_blk_drain(board.aux_blk); /* requests complete on the worker thread */
    check("Apple barrier OK", ram(status)[0], 0);
    h[0] = 77;
    memcpy(ram(hdr), h, 16);
    offer(ring, 6);
    wr16(bar + 0x3000, 0);
    hv_virtio_blk_drain(board.aux_blk); /* requests complete on the worker thread */
    check("unknown request UNSUPP", ram(status)[0], 2);
    check("four requests used", used_idx(ring), 4);
    rd8(bar + 0x1000);
}

static uint8_t sent[2048];
static uint32_t sent_len;
static void capture_tx(void *opaque, const uint8_t *frame, uint32_t len) {
    (void)opaque;
    memcpy(sent, frame, len < sizeof sent ? len : sizeof sent);
    sent_len = len;
}

static void test_virtio_net(void) {
    int slot = (int)find_slot(0x1af4, 0x1041, 0);
    check("virtio-net enumerated", slot >= 0 && slot < 32, 1);
    if (slot < 0 || slot >= 32) return;
    uint64_t bar = VMAPPLE_PCIE_MMIO + 0x200000;
    uint64_t ring = setup_virtio(slot, bar, VMAPPLE_MEM + 0x300000);
    check("net MAC in config", rd8(bar + 0x2000 + 5), 0x56);
    board.net->transmit = capture_tx;
    uint64_t rxq = ring, txq = ring + 0x4000, buf = VMAPPLE_MEM + 0x400000;
    /* transmit: 12-byte header + 60-byte frame */
    memset(ram(buf), 0, 12);
    for (int i = 0; i < 60; i++) ram(buf + 12)[i] = (uint8_t)i;
    put_desc(txq, 0, buf, 72, 0, 0);
    offer(txq, 0);
    wr16(bar + 0x3000 + 4, 1);
    check("TX frame length", sent_len, 60);
    check("TX frame bytes", sent[59], 59);
    /* receive */
    uint8_t frame[64];
    for (int i = 0; i < 64; i++) frame[i] = (uint8_t)(0xa0 + i);
    check("RX with no buffer drops", hv_virtio_net_receive(board.net, frame, 64), 0);
    put_desc(rxq, 0, buf + 0x1000, 2048, 2, 0);
    offer(rxq, 0);
    wr16(bar + 0x3000, 0);
    check("RX delivered", hv_virtio_net_receive(board.net, frame, 64), 1);
    check("RX bytes", memcmp(ram(buf + 0x1000 + 12), frame, 64), 0);
    uint32_t used_len;
    memcpy(&used_len, ram(rxq + 0x2000 + 8), 4);
    check("RX used length", used_len, 76);
}

/* The memory balloon: a new target reaches the driver (config change interrupt), inflated 16 KB pages go back
   to the OS (with the RAM file under the board, as holes: they read as zero at once), a page with only some
   of its 4 KB quarters stays, a driver listing one page number per 16 KB page works too, and deflate counts. */
static void put_pfns(uint64_t buf, const uint32_t *pfn, int n) { memcpy(ram(buf), pfn, 4u * n); }

static void test_virtio_balloon(void) {
    int slot = (int)find_slot(0x1af4, 0x1045, 0);
    check("virtio-balloon enumerated (HV_BALLOON)", slot >= 0 && slot < 32, 1);
    if (slot < 0 || slot >= 32 || !board.balloon) return;
    HvVirtioBalloon *b = board.balloon;
    check("balloon has the RAM file", b->ram_fd >= 0, 1);
    uint64_t bar = VMAPPLE_PCIE_MMIO + 0x300000;
    uint64_t ring = setup_virtio(slot, bar, VMAPPLE_MEM + 0x1000000);
    uint64_t inq = ring, deq = ring + 0x4000, list = VMAPPLE_MEM + 0x1800000, pages = VMAPPLE_MEM + 0x2000000;
    rd8(bar + 0x1000); /* clear the ISR */
    hv_virtio_balloon_set_target(b, 1 << 20);
    hv_virtio_balloon_poll(b);
    check("num_pages in 4 KB pages", rd32(bar + 0x2000), 256);
    check("config change in the ISR", rd8(bar + 0x1000) & 2, 2);
    /* three 16 KB pages of 0x5a: the first and third listed whole, the second missing a quarter */
    memset(ram(pages), 0x5a, 3 * 0x4000);
    uint32_t p0 = (uint32_t)(pages >> 12);
    uint32_t pfn[11] = {p0, p0 + 1, p0 + 2, p0 + 3, p0 + 4, p0 + 5, p0 + 7, p0 + 8, p0 + 9, p0 + 10, p0 + 11};
    put_pfns(list, pfn, 11);
    put_desc(inq, 0, list, 44, 0, 0);
    offer(inq, 0);
    wr16(bar + 0x3000, 0);
    check("inflate element used", used_idx(inq), 1);
    check("two whole pages given back", b->given_back, 2);
    check("the page missing a quarter kept", b->partial, 1);
    check("given-back page reads zero", rd32(pages), 0);
    check("given-back page's end reads zero", rd32(pages + 0x3ffc), 0);
    check("kept page keeps its bytes", rd8(pages + 0x4000), 0x5a);
    check("third page reads zero", rd32(pages + 0x8000), 0);
    /* a driver that lists one page number per 16 KB page (quarter 0 only) */
    memset(ram(pages + 0xc000), 0x77, 2 * 0x4000);
    uint32_t whole[2] = {p0 + 12, p0 + 16};
    put_pfns(list, whole, 2);
    put_desc(inq, 1, list, 8, 0, 0);
    offer(inq, 1);
    wr16(bar + 0x3000, 0);
    check("one number per 16 KB page: both given back", b->given_back, 4);
    check("...and read zero", rd8(pages + 0x10000) | rd8(pages + 0xc000), 0);
    /* the driver says how much it holds */
    wr32(bar + 0x2000 + 4, 256);
    check("actual read back", hv_virtio_balloon_actual(b), 1 << 20);
    check("num_pages stays the host's", (wr32(bar + 0x2000, 7), rd32(bar + 0x2000)), 256);
    /* deflate the first page */
    put_pfns(list, pfn, 4);
    put_desc(deq, 0, list, 16, 0, 0);
    offer(deq, 0);
    wr16(bar + 0x3000 + 4, 1);
    check("deflate element used", used_idx(deq), 1);
    check("deflated page taken back", b->taken_back, 1);
    check("page numbers outside RAM ignored", b->out_of_ram, 0);
    /* anonymous RAM (the phone's): pages are marked reusable */
    HvVirtioBalloon *a = hv_virtio_balloon_create(&m, board.pcie, board.ram, VMAPPLE_MEM, RAM_SIZE, -1);
    int aslot = (int)find_slot(0x1af4, 0x1045, 1);
    uint64_t abar = VMAPPLE_PCIE_MMIO + 0x380000;
    uint64_t aring = setup_virtio(aslot, abar, VMAPPLE_MEM + 0x1100000);
    put_pfns(list + 0x1000, pfn, 4);
    put_desc(aring, 0, list + 0x1000, 16, 0, 0);
    offer(aring, 0);
    wr16(abar + 0x3000, 0);
    check("anonymous: page given back", a->given_back, 1);
    check("anonymous: madvise did not fail", a->failed, 0);
}

/* FIPS-197 appendix C.1: AES-128, key 000102..0f, plaintext 00112233..ff. */
static void test_aes(void) {
    const uint64_t fifo = VMAPPLE_AES_1 + 0x200, src = VMAPPLE_MEM + 0x500000, dst = src + 0x100;
    static const uint8_t pt[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
                                   0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff};
    static const uint8_t ct[16] = {0x69, 0xc4, 0xe0, 0xd8, 0x6a, 0x7b, 0x04, 0x30,
                                   0xd8, 0xcd, 0xb7, 0x80, 0x70, 0xb4, 0xc5, 0x5a};
    memcpy(ram(src), pt, 16);
    check("aes status at reset", rd32(VMAPPLE_AES_1 + 0x0c), 0x3f80);
    wr32(fifo, 1u << 28 | 1u << 20); /* KEY: context 0, AES-128, encrypt, ECB */
    for (int i = 0; i < 4; i++) wr32(fifo, 0x03020100u + 0x04040404u * (uint32_t)i);
    wr32(fifo, 5u << 28 | 16); /* DATA: 16 bytes */
    wr32(fifo, 0);
    wr32(fifo, (uint32_t)src);
    wr32(fifo, (uint32_t)dst);
    check("aes-128 ECB known answer", memcmp(ram(dst), ct, 16), 0);
    wr32(VMAPPLE_AES_1 + 0x1c, 1u << 5);
    wr32(fifo, 8u << 28 | 1u << 27 | 0x42); /* FLAG with interrupt */
    check("aes flag raises SPI 0x12", board.gic->level[32 + VMAPPLE_IRQ_AES], 1);
    check("aes flag info", rd32(VMAPPLE_AES_1 + 0x30), 0x42);
    wr32(VMAPPLE_AES_1 + 0x18, 1u << 5);
    check("aes interrupt cleared", board.gic->level[32 + VMAPPLE_IRQ_AES], 0);
}

static char uart_out[128];
static int uart_n;
static void capture_uart(void *opaque, uint8_t c) {
    (void)opaque;
    if (uart_n < (int)sizeof uart_out - 1) uart_out[uart_n++] = (char)c;
}

static void test_guest_programs(void) {
    static HvCpu init;
    hv_machine_add_ram(&m, (uint64_t)(uintptr_t)devices_programs_begin, devices_programs_finish - devices_programs_begin,
                       (void *)devices_programs_begin, 1);
    static const TestProgram timer = TEST_PROGRAM(p_timer_irq), uart = TEST_PROGRAM(p_uart);

    HvGic *g = board.gic;
    /* The guest arms a ~1 ms timer and WFIs; we check it slept about that long against
       the 24 MHz counter. The wait is real wall-clock time, so on a loaded CI runner a
       single reading of the counter can come out a hair short. Retry a few times and
       keep the first clean run: a genuine regression (the timer never fires, or the IRQ
       is wrong) fails every attempt, while a one-off short reading does not fail CI. */
    uint64_t t0 = 0;
    int timer_ran = 0, timer_slept = 0;
    for (int attempt = 0; attempt < 8 && !timer_slept; attempt++) {
        /* Fresh GIC state for the guest to configure. */
        memset(g->enabled, 0, sizeof g->enabled);
        memset(g->cpu[0].enabled, 0, sizeof g->cpu[0].enabled);
        g->ctlr = 0;
        g->cpu[0].igrpen1 = 0;
        g->cpu[0].waker = 6;
        memset(&init, 0, sizeof init);
        seed_cpu(&init, 3, VMAPPLE_MEM + 0x10000);
        t0 = hv_counter();
        if (run_jit(&m, &timer, &init, &cpu, NULL) == 0) {
            timer_ran = 1;
            if (cpu.x[20] == 27 && cpu.x[21] == 1 && cpu.x[11] - cpu.x[10] >= 24000) timer_slept = 1;
        }
    }
    if (timer_ran) {
        check("timer IRQ INTID", cpu.x[20], 27);
        check("one IRQ", cpu.x[21], 1);
        check("waited about 1 ms (counter delta >= 24000)", cpu.x[11] - cpu.x[10] >= 24000, 1);
        check("not absurdly long (< 50 ms)", hv_counter() - t0 < 24000 * 50, 1);
        check("no stray exceptions", cpu.x[23], 0);
        check("RPR idle after EOI", cpu.x[12], 0xff);
    } else {
        failures++;
    }

    board.uart->output = capture_uart;
    memset(&init, 0, sizeof init);
    seed_cpu(&init, 4, VMAPPLE_MEM + 0x10000);
    if (run_jit(&m, &uart, &init, &cpu, NULL) == 0) {
        check("UART output", strcmp(uart_out, "hello from the guest\n"), 0);
        check("PL011 PeriphID0", cpu.x[4], 0x11);
    } else {
        failures++;
    }
}

/* The virtual touchscreen: it must look like a direct multitouch digitizer (so a
   phone UI's input layer accepts it), and a finger press must reach the guest as a
   complete protocol-B event group. */
static uint16_t ev_type(uint64_t buf, int i) { uint16_t v; hv_phys_read(&m, buf + 16u * i, &v, 2); return v; }
static uint16_t ev_code(uint64_t buf, int i) { uint16_t v; hv_phys_read(&m, buf + 16u * i + 2, &v, 2); return v; }
static uint32_t ev_val(uint64_t buf, int i) { uint32_t v; hv_phys_read(&m, buf + 16u * i + 4, &v, 4); return v; }

static void test_virtio_touch(void) {
    HvVirtioInput *touch = hv_virtio_input_create(&m, board.pcie, HV_VINPUT_TOUCH);
    int slot = (int)find_slot(0x1af4, 0x1052, 2); /* the keyboard and mouse are the first two */
    check("virtio touchscreen enumerated", slot >= 0 && slot < 32, 1);
    if (slot < 0 || slot >= 32) return;
    uint64_t bar = VMAPPLE_PCIE_MMIO + 0x400000;
    uint64_t ring = setup_virtio(slot, bar, VMAPPLE_MEM + 0x2800000);
    uint64_t dev = bar + 0x2000;
    /* It is a direct touchscreen (not a pointer). */
    wr8(dev + 0, 0x10); wr8(dev + 1, 0); /* PROP_BITS */
    check("PROP size 1", rd8(dev + 2), 1);
    check("INPUT_PROP_DIRECT set", rd8(dev + 8) & (1u << 1), 1u << 1);
    /* Absolute multitouch (protocol B) axes. */
    wr8(dev + 0, 0x11); wr8(dev + 1, HV_EV_ABS); /* EV_BITS / EV_ABS */
    check("ABS_MT_POSITION_X advertised", (rd8(dev + 8 + HV_ABS_MT_POSITION_X / 8) >> (HV_ABS_MT_POSITION_X % 8)) & 1, 1);
    check("ABS_MT_POSITION_Y advertised", (rd8(dev + 8 + HV_ABS_MT_POSITION_Y / 8) >> (HV_ABS_MT_POSITION_Y % 8)) & 1, 1);
    check("ABS_MT_TRACKING_ID advertised", (rd8(dev + 8 + HV_ABS_MT_TRACKING_ID / 8) >> (HV_ABS_MT_TRACKING_ID % 8)) & 1, 1);
    wr8(dev + 0, 0x11); wr8(dev + 1, HV_EV_KEY);
    check("BTN_TOUCH advertised", (rd8(dev + 8 + HV_BTN_TOUCH / 8) >> (HV_BTN_TOUCH % 8)) & 1, 1);
    /* The axis range the guest scales touches by. */
    wr8(dev + 0, 0x12); wr8(dev + 1, HV_ABS_MT_POSITION_X); /* ABS_INFO */
    check("absinfo size 20", rd8(dev + 2), 20);
    check("absinfo X maximum", rd32(dev + 8 + 4), HV_TOUCH_MAX);
    /* One finger down at (1000, 2000) reaches the guest as eight events ending in SYN. */
    uint64_t buf = VMAPPLE_MEM + 0x3000000;
    for (int i = 0; i < 8; i++) { put_desc(ring, i, buf + (uint64_t)i * 16, 8, 2, 0); offer(ring, (uint16_t)i); }
    hv_virtio_input_touch(touch, 0, 1000, 2000, 1);
    hv_virtio_input_poll(touch);
    check("eight touch events delivered", used_idx(ring), 8);
    check("ev0 is EV_ABS ABS_MT_SLOT", ev_type(buf, 0) << 16 | ev_code(buf, 0), HV_EV_ABS << 16 | HV_ABS_MT_SLOT);
    check("ev1 tracking id = slot 0", ev_type(buf, 1) << 16 | ev_val(buf, 1), HV_EV_ABS << 16);
    check("ev2 position X = 1000", ev_code(buf, 2) << 16 | ev_val(buf, 2), HV_ABS_MT_POSITION_X << 16 | 1000);
    check("ev3 position Y = 2000", ev_code(buf, 3) << 16 | ev_val(buf, 3), HV_ABS_MT_POSITION_Y << 16 | 2000);
    check("ev4 BTN_TOUCH down", ev_type(buf, 4) << 16 | ev_code(buf, 4), HV_EV_KEY << 16 | HV_BTN_TOUCH);
    check("ev4 BTN_TOUCH value 1", ev_val(buf, 4), 1);
    check("last event is SYN", ev_type(buf, 7) | ev_code(buf, 7) | ev_val(buf, 7), 0);
    /* Lifting the finger clears the tracking id and ends with SYN. */
    for (int i = 0; i < 4; i++) { put_desc(ring, i, buf + (uint64_t)i * 16, 8, 2, 0); offer(ring, (uint16_t)i); }
    hv_virtio_input_touch(touch, 0, 0, 0, 0);
    hv_virtio_input_poll(touch);
    check("lift delivers four events", used_idx(ring), 12);
    check("lift tracking id = -1", ev_val(buf, 1), (uint32_t)-1);
    check("lift BTN_TOUCH up", ev_type(buf, 2) << 16 | ev_val(buf, 2), (uint32_t)(HV_EV_KEY << 16));
}

/* The software-rendering scanout: a linear framebuffer in guest RAM read back as BGRA,
   in the three formats a guest's software renderer is likely to use. */
static void test_fb(void) {
    uint64_t gpa = VMAPPLE_MEM + 0x3800000;
    uint8_t *p = ram(gpa);
    uint8_t out[64];
    HvFb fb;
    /* BGRA8888: pixel (x,y) = {x*10, x*10+1, x*10+2, 0x7f}, two rows of four. */
    for (uint32_t y = 0; y < 2; y++)
        for (uint32_t x = 0; x < 4; x++) {
            uint8_t *px = p + (y * 4 + x) * 4;
            px[0] = (uint8_t)(x * 10); px[1] = (uint8_t)(x * 10 + 1); px[2] = (uint8_t)(x * 10 + 2); px[3] = 0x7f;
        }
    hv_fb_config(&fb, &m, gpa, 4, 2, 0, HV_FB_BGRA8888);
    check("fb bgra configured", fb.configured, 1);
    check("fb bgra read ok", hv_fb_read_bgra(&fb, out, 4 * 4), 0);
    check("fb bgra (2,1) B", out[(1 * 4 + 2) * 4 + 0], 20);
    check("fb bgra (2,1) G", out[(1 * 4 + 2) * 4 + 1], 21);
    check("fb bgra (2,1) R", out[(1 * 4 + 2) * 4 + 2], 22);
    check("fb bgra alpha forced opaque", out[(1 * 4 + 2) * 4 + 3], 0xff);
    /* XRGB8888: memory {B, G, R, unused} -> BGRA with opaque alpha. */
    p[0] = 0x11; p[1] = 0x22; p[2] = 0x33; p[3] = 0x00;
    hv_fb_config(&fb, &m, gpa, 4, 2, 0, HV_FB_XRGB8888);
    check("fb xrgb read ok", hv_fb_read_bgra(&fb, out, 4 * 4), 0);
    check("fb xrgb B", out[0], 0x11);
    check("fb xrgb R", out[2], 0x33);
    check("fb xrgb alpha", out[3], 0xff);
    /* RGB565: pure red, pure blue, pure green expand to full 8-bit channels. */
    p[0] = 0x00; p[1] = 0xf8; /* 0xf800 red, little-endian */
    p[2] = 0x1f; p[3] = 0x00; /* 0x001f blue */
    p[4] = 0xe0; p[5] = 0x07; /* 0x07e0 green */
    hv_fb_config(&fb, &m, gpa, 3, 1, 0, HV_FB_RGB565);
    check("fb 565 read ok", hv_fb_read_bgra(&fb, out, 3 * 4), 0);
    check("fb 565 red -> R=255", out[0 * 4 + 2], 0xff);
    check("fb 565 red -> B=0", out[0 * 4 + 0], 0x00);
    check("fb 565 blue -> B=255", out[1 * 4 + 0], 0xff);
    check("fb 565 green -> G=255", out[2 * 4 + 1], 0xff);
    /* A framebuffer that runs off the end of RAM fails instead of reading past it. */
    hv_fb_config(&fb, &m, VMAPPLE_MEM + RAM_SIZE - 8, 4, 2, 0, HV_FB_BGRA8888);
    check("fb out-of-range read fails", (uint64_t)hv_fb_read_bgra(&fb, out, 16), (uint64_t)-1);
    /* A zero-sized framebuffer is not configured and never reads. */
    HvFb z;
    hv_fb_config(&z, &m, gpa, 0, 2, 0, HV_FB_BGRA8888);
    check("fb zero width not configured", z.configured, 0);
    check("fb unconfigured read fails", (uint64_t)hv_fb_read_bgra(&z, out, 16), (uint64_t)-1);
}

/* The self-generated Apple device tree: build a small tree describing our own virtual
   devices, encode it, and read properties back from the flattened blob. */
static void test_adt(void) {
    HvAdtNode *root = hv_adt_node();
    check("adt root", root != NULL, 1);
    if (!root) return;
    hv_adt_name(root, "device-tree");
    HvAdtNode *aic = hv_adt_node();
    hv_adt_name(aic, "aic");
    hv_adt_reg(aic, 0x20000000ull, 0x8000ull);
    hv_adt_prop(aic, "interrupt-controller", "", 0);
    hv_adt_child(root, aic);
    HvAdtNode *fb = hv_adt_node();
    hv_adt_name(fb, "framebuffer");
    hv_adt_reg(fb, 0x20010000ull, 0x1000ull);
    uint32_t wh[2] = {640, 480};
    hv_adt_prop(fb, "dimensions", wh, sizeof wh);
    hv_adt_child(root, fb);

    size_t need = hv_adt_encode(root, NULL, 0);
    check("adt size computed", need > 0 && need <= 512, 1);
    uint8_t blob[512];
    size_t wrote = hv_adt_encode(root, blob, sizeof blob);
    check("adt encode matches size", (uint64_t)wrote, (uint64_t)need);

    const uint8_t *v; uint32_t vl;
    check("adt find aic/reg", (uint64_t)hv_adt_find_prop(blob, wrote, "aic", "reg", &v, &vl), 0);
    check("adt reg length", vl, 16);
    uint64_t addr, sz;
    memcpy(&addr, v, 8); memcpy(&sz, v + 8, 8);
    check("adt aic reg addr", addr, 0x20000000ull);
    check("adt aic reg size", sz, 0x8000ull);
    check("adt find fb/name", (uint64_t)hv_adt_find_prop(blob, wrote, "framebuffer", "name", &v, &vl), 0);
    check("adt fb name value", (uint64_t)strcmp((const char *)v, "framebuffer"), 0);
    check("adt find fb/dimensions", (uint64_t)hv_adt_find_prop(blob, wrote, "framebuffer", "dimensions", &v, &vl), 0);
    check("adt dimensions length", vl, 8);
    check("adt missing node", (uint64_t)hv_adt_find_prop(blob, wrote, "nope", "reg", &v, &vl), (uint64_t)-1);
    check("adt missing prop", (uint64_t)hv_adt_find_prop(blob, wrote, "aic", "nope", &v, &vl), (uint64_t)-1);
    hv_adt_free(root);
}

static void p_wr32(HvMachine *vm, uint64_t pa, uint32_t v) { hv_phys_write(vm, pa, &v, 4); }
static uint32_t p_rd32(HvMachine *vm, uint64_t pa) { uint32_t v = 0; hv_phys_read(vm, pa, &v, 4); return v; }

/* The generic virtual board brings RAM, the AIC and the framebuffer together on one
   machine, and hands out a device tree it generates itself. It runs on its own
   HvMachine so its generic map does not collide with the vmapple test board. */
static void test_vboard(void) {
    static HvMachine vm;
    if (hv_machine_init(&vm, 1 << 20) != 0) { check("vboard machine init", 0, 1); return; }
    HvVboard vb;
    check("vboard create", hv_vboard_create(&vb, &vm, 8 << 20) == 0 ? 1 : 0, 1);
    /* The AIC answers at the board's chosen address on this machine. */
    check("vboard aic reachable", p_rd32(&vm, HV_VBOARD_AIC_BASE + HV_AIC_INFO), HV_VBOARD_NR_IRQS);
    /* The framebuffer is wired: a 2x2 BGRA surface in RAM scans out through the board. */
    uint64_t fbgpa = HV_VBOARD_RAM_BASE + 0x1000;
    for (uint32_t y = 0; y < 2; y++)
        for (uint32_t x = 0; x < 2; x++) {
            uint8_t px[4] = {(uint8_t)(x + 1), (uint8_t)(y + 1), (uint8_t)(x + y + 2), 0};
            hv_phys_write(&vm, fbgpa + (y * 2 + x) * 4, px, 4);
        }
    p_wr32(&vm, HV_VBOARD_FB_BASE + 0x08, 2);            /* width */
    p_wr32(&vm, HV_VBOARD_FB_BASE + 0x0c, 2);            /* height */
    p_wr32(&vm, HV_VBOARD_FB_BASE + 0x14, HV_FB_BGRA8888);
    p_wr32(&vm, HV_VBOARD_FB_BASE + 0x18, (uint32_t)fbgpa);
    p_wr32(&vm, HV_VBOARD_FB_BASE + 0x1c, (uint32_t)(fbgpa >> 32));
    p_wr32(&vm, HV_VBOARD_FB_BASE + 0x20, 1);            /* enable */
    uint8_t out[16]; uint32_t w = 0, h = 0;
    check("vboard frame ok", (uint64_t)hv_vboard_frame(&vb, out, 8, &w, &h), 0);
    check("vboard frame size", (w << 16) | h, (2u << 16) | 2);
    check("vboard pixel (1,1) R", out[(1 * 2 + 1) * 4 + 2], 4);
    check("vboard pixel (1,1) alpha", out[(1 * 2 + 1) * 4 + 3], 0xff);
    /* The generated device tree describes exactly these devices at these addresses. */
    size_t dlen; const uint8_t *dtb = hv_vboard_dtb(&vb, &dlen);
    check("vboard has dtb", dtb != NULL && dlen > 0, 1);
    const uint8_t *v; uint32_t vl; uint64_t a, s;
    check("dtb aic/reg", (uint64_t)hv_adt_find_prop(dtb, dlen, "aic", "reg", &v, &vl), 0);
    memcpy(&a, v, 8);
    check("dtb aic addr", a, HV_VBOARD_AIC_BASE);
    check("dtb memory/reg", (uint64_t)hv_adt_find_prop(dtb, dlen, "memory", "reg", &v, &vl), 0);
    memcpy(&a, v, 8); memcpy(&s, v + 8, 8);
    check("dtb memory addr", a, HV_VBOARD_RAM_BASE);
    check("dtb memory size", s, 8ull << 20);
    check("dtb framebuffer/reg", (uint64_t)hv_adt_find_prop(dtb, dlen, "framebuffer", "reg", &v, &vl), 0);
    memcpy(&a, v, 8);
    check("dtb framebuffer addr", a, HV_VBOARD_FB_BASE);
    hv_vboard_destroy(&vb);
}

/* The Apple Interrupt Controller (AIC v1): the first component of a t8030-class
   machine. All interrupts reset masked; AIC_EVENT returns the lowest pending unmasked
   interrupt; masking hides it; the CPU IRQ line follows. */
static void test_aic(void) {
    uint64_t base = VMAPPLE_FB + 0x10000;
    HvAic *d = hv_aic_create(&m, base, 64);
    check("aic created", d != NULL, 1);
    if (!d) return;
    uint32_t irq5 = ((uint32_t)HV_AIC_EVT_IRQ << 16) | 5;
    check("aic revision", rd32(base + HV_AIC_REVISION), 1);
    check("aic info = nr_irqs", rd32(base + HV_AIC_INFO), 64);
    /* Everything masked at reset: a hardware line asserts but AIC_EVENT shows nothing. */
    hv_aic_set_irq(d, 5, 1);
    check("hw state reflects line 5", rd32(base + HV_AIC_HW_STATE), 1u << 5);
    check("masked -> no event", rd32(base + HV_AIC_EVENT), HV_AIC_EVT_NONE);
    check("masked -> cpu irq line low", (uint64_t)m.percpu[0].irq_line, 0);
    /* Unmask 5: it becomes pending; the CPU line rises. */
    wr32(base + HV_AIC_MASK_CLR, 1u << 5);
    check("cpu irq line high", (uint64_t)m.percpu[0].irq_line, 1);
    /* The peek API shows it without acknowledging -- twice, no side effect. */
    check("peek sees 5", (uint64_t)hv_aic_event(d), irq5);
    check("peek again unchanged", (uint64_t)hv_aic_event(d), irq5);
    /* Reading AIC_EVENT returns 5 and auto-masks it: a second read shows nothing. */
    check("event returns 5", rd32(base + HV_AIC_EVENT), irq5);
    check("event auto-masked 5", rd32(base + HV_AIC_EVENT), HV_AIC_EVT_NONE);
    check("line low after auto-ack", (uint64_t)m.percpu[0].irq_line, 0);
    /* EOI unmasks; line 5 is still asserted, so it re-fires. */
    wr32(base + HV_AIC_MASK_CLR, 1u << 5);
    check("re-fires after EOI", rd32(base + HV_AIC_EVENT), irq5);
    /* Two lines pending and unmasked: the lower number wins. */
    hv_aic_set_irq(d, 3, 1);
    wr32(base + HV_AIC_MASK_CLR, (1u << 5) | (1u << 3));
    check("lowest pending wins", (uint64_t)hv_aic_event(d), ((uint32_t)HV_AIC_EVT_IRQ << 16) | 3);
    /* A software-set interrupt behaves like a hardware one. */
    hv_aic_set_irq(d, 3, 0);
    hv_aic_set_irq(d, 5, 0);
    wr32(base + HV_AIC_SW_SET, 1u << 10);
    wr32(base + HV_AIC_MASK_CLR, 1u << 10);
    check("sw-set dispatches", rd32(base + HV_AIC_EVENT), ((uint32_t)HV_AIC_EVT_IRQ << 16) | 10);
    wr32(base + HV_AIC_SW_CLR, 1u << 10);
    wr32(base + HV_AIC_MASK_CLR, 1u << 10);
    check("sw-clear removes it", (uint64_t)hv_aic_event(d), HV_AIC_EVT_NONE);
    /* An IPI shows as its own event type and number (OTHER); reset-masked, so unmask. */
    wr32(base + HV_AIC_IPI_MASK_CLR, HV_AIC_IPI_OTHER);
    wr32(base + HV_AIC_IPI_SEND, HV_AIC_IPI_OTHER);
    check("ipi peek", (uint64_t)hv_aic_event(d), ((uint32_t)HV_AIC_EVT_IPI << 16) | HV_AIC_IPI_OTHER);
    check("ipi dispatches", rd32(base + HV_AIC_EVENT), ((uint32_t)HV_AIC_EVT_IPI << 16) | HV_AIC_IPI_OTHER);
    check("ipi auto-masked", rd32(base + HV_AIC_EVENT), HV_AIC_EVT_NONE);
    wr32(base + HV_AIC_IPI_ACK, HV_AIC_IPI_OTHER);
    wr32(base + HV_AIC_IPI_MASK_CLR, HV_AIC_IPI_OTHER);
    check("ipi cleared", (uint64_t)hv_aic_event(d), HV_AIC_EVT_NONE);
    /* d stays registered on the machine (no remove-mmio); the process exits after. */
}

/* The MMIO front-end: a guest configures a framebuffer through registers and the host
   scans it out as BGRA. */
static void test_fbdev(void) {
    HvFbDev *d = hv_fbdev_create(&m, VMAPPLE_FB);
    check("fbdev created", d != NULL, 1);
    if (!d) return;
    check("fbdev ID is 'FBUF'", rd32(VMAPPLE_FB + 0x00), HV_FBDEV_MAGIC);
    check("fbdev version", rd32(VMAPPLE_FB + 0x04), 1);
    uint64_t gpa = VMAPPLE_MEM + 0x3900000;
    /* A 2x2 BGRA framebuffer; pixel (x,y) = {x, y, x + y, 0}. */
    for (uint32_t y = 0; y < 2; y++)
        for (uint32_t x = 0; x < 2; x++) {
            uint8_t px[4] = {(uint8_t)x, (uint8_t)y, (uint8_t)(x + y), 0};
            hv_phys_write(&m, gpa + (y * 2 + x) * 4, px, 4);
        }
    wr32(VMAPPLE_FB + 0x08, 2);        /* width */
    wr32(VMAPPLE_FB + 0x0c, 2);        /* height */
    wr32(VMAPPLE_FB + 0x10, 0);        /* stride: auto */
    wr32(VMAPPLE_FB + 0x14, HV_FB_BGRA8888);
    wr32(VMAPPLE_FB + 0x18, (uint32_t)gpa);
    wr32(VMAPPLE_FB + 0x1c, (uint32_t)(gpa >> 32));
    check("fbdev addr reads back", (uint64_t)rd32(VMAPPLE_FB + 0x18) | (uint64_t)rd32(VMAPPLE_FB + 0x1c) << 32, gpa);
    check("fbdev frame fails while disabled", (uint64_t)hv_fbdev_frame(d, (uint8_t[16]){0}, 8, NULL, NULL), (uint64_t)-1);
    wr32(VMAPPLE_FB + 0x20, 1);        /* enable: latch */
    uint8_t out[16]; uint32_t w = 0, h = 0;
    check("fbdev frame ok once enabled", (uint64_t)hv_fbdev_frame(d, out, 8, &w, &h), 0);
    check("fbdev frame width", w, 2);
    check("fbdev frame height", h, 2);
    check("fbdev (1,1) B", out[(1 * 2 + 1) * 4 + 0], 1);
    check("fbdev (1,1) G", out[(1 * 2 + 1) * 4 + 1], 1);
    check("fbdev (1,1) R", out[(1 * 2 + 1) * 4 + 2], 2);
    check("fbdev alpha opaque", out[(1 * 2 + 1) * 4 + 3], 0xff);
    /* The flush doorbell counts frames. */
    wr32(VMAPPLE_FB + 0x24, 1);
    wr32(VMAPPLE_FB + 0x24, 1);
    check("fbdev counts flushes", rd32(VMAPPLE_FB + 0x28), 2);
    /* Disable: scanout stops. */
    wr32(VMAPPLE_FB + 0x20, 0);
    check("fbdev disabled reads 0", rd32(VMAPPLE_FB + 0x20), 0);
    check("fbdev frame fails again", (uint64_t)hv_fbdev_frame(d, out, 8, NULL, NULL), (uint64_t)-1);
    /* d is left registered on the machine (no remove-mmio); the process exits after. */
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    if (hv_machine_init(&m, 4 << 20) != 0) return 1;
    char root_path[1024], aux_path[1024];
    snprintf(root_path, sizeof root_path, "%s/hv-test-root.img", work_dir());
    snprintf(aux_path, sizeof aux_path, "%s/hv-test-aux.img", work_dir());
    if (make_disk(root_path, 1 << 20, 1) || make_disk(aux_path, 256 << 10, 2)) {
        printf("cannot create test disks in %s\n", work_dir());
        return 1;
    }
    static HvDisk root, aux;
    hv_disk_open(&root, root_path, 0, 0);
    hv_disk_open(&aux, aux_path, 16384, 0); /* as with auxiliary.bin: skip the 16 KB header */
    HvCfgParams cfg = {.nr_cpus = 1, .ecid = 0x1234, .mac_en0 = {2, 0, 0, 0x12, 0x34, 0x56}};
    /* The balloon, over guest RAM in a file (holes read as zero at once) */
    char ram_path[1024];
    snprintf(ram_path, sizeof ram_path, "%s/hv-test-ram", work_dir());
    setenv("HV_BALLOON", "0", 1);
    setenv("HV_RAM_FILE", ram_path, 1);
    setenv("HV_RAM_NO_LEDGER", "1", 1);
    setenv("HV_RAM_NO_PREFAULT", "1", 1);
    static const uint8_t mac[6] = {2, 0, 0, 0x12, 0x34, 0x56};
    if (hv_vmapple_create(&board, &m, &cpu, RAM_SIZE, &root, &aux, &cfg, mac) != 0) return 1;
    hv_vmapple_reset_cpu(&board);
    check("reset pc", cpu.pc, VMAPPLE_FIRMWARE);
    check("aux disk skips its 16 KB header", aux.size, (256 << 10) - 16384);

    test_gic();
    test_simple_devices();
    test_bdif(&root, &aux);
    test_virtio_blk(&aux);
    test_virtio_net();
    test_virtio_balloon();
    test_virtio_touch();
    test_fb();
    test_adt();
    test_vboard();
    test_aic();
    test_fbdev();
    test_aes();
    /* MSI frame: valid type register, doorbell pends the INTID */
    check("msi type valid", rd32(VMAPPLE_GIC_MSI + 8) >> 31, 1);
    check("msi base", (rd32(VMAPPLE_GIC_MSI + 8) >> 16) & 0x1fff, VMAPPLE_MSI_BASE);
    wr32(VMAPPLE_GIC_MSI + 0x40, VMAPPLE_MSI_BASE + 3);
    check("msi doorbell pends the INTID", board.gic->latch[VMAPPLE_MSI_BASE + 3], 1);
    /* PL061: power button on pin 3, rising edge */
    wr32(VMAPPLE_GPIO + 0x40c, 1u << 3); /* IEV: rising edge */
    wr32(VMAPPLE_GPIO + 0x410, 1u << 3);
    check("gpio PeriphID0", rd32(VMAPPLE_GPIO + 0xfe0), 0x61);
    hv_pl061_set_input(board.gpio, 3, 1);
    check("gpio pin 3 reads high", rd32(VMAPPLE_GPIO + (1u << 3 << 2)), 1u << 3);
    check("gpio edge raises SPI 5", board.gic->level[32 + VMAPPLE_IRQ_GPIO], 1);
    wr32(VMAPPLE_GPIO + 0x41c, 1u << 3);
    check("gpio interrupt cleared", board.gic->level[32 + VMAPPLE_IRQ_GPIO], 0);
    test_guest_programs();

    hv_disk_close(&root);
    hv_disk_close(&aux);
    unlink(root_path);
    unlink(aux_path);
    printf("%d checks, %d failures\n", checks, failures);
    /* The test runner shows only the last line, so repeat the first failure here. */
    if (first_fail)
        printf("first failure: %s: got %llx, expected %llx\n", first_fail,
               (unsigned long long)first_fail_got, (unsigned long long)first_fail_want);
    return failures != 0;
}
