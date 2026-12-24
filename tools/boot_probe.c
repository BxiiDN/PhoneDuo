/* boot_probe: run real firmware code on the engine and say how far it got.
 *
 *   boot_probe --load FILE@ADDR [--load FILE@ADDR ...] --entry ADDR [--sp ADDR] [--rom FILE] [--disk F --aux F]
 *              [--seconds N] [--ram MB] [--cpus N] [--ecid N] [--board-id N] [--installer] [--usb-socket PATH] [--save DIR | --resume DIR] [--dump-ram FILE] [--log N]
 *
 * Images are raw (what `phoneduo-fw extract` writes) and go into guest memory unchanged; nothing is patched. With
 * --rom the machine starts in that boot ROM as usual, otherwise CPU 0 starts at --entry as if a boot ROM had just
 * jumped there. The guest's serial port goes to standard output, everything else to standard error.
 * --usb-socket offers the guest's USB device port, one transfer at a time on each connection (see usb_client).
 * The report at the end is what the guest did, not a verdict that anything booted. */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <ucontext.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "dispatch.h"
#include "gxf.h"
#include "klog.h"
#include "sysreg.h"
#include "usb_host.h"
#include "vmapple.h"

static HvMachine m;
static HvCpu cpus[HV_MAX_CPUS];
static int ncpus = 1;
static HvVmapple board = {.ram_fd = -1};
static int seconds = 20;
static _Atomic int finished;

static void *watchdog(void *unused) {
    (void)unused;
    for (int ms = 0; ms < seconds * 1000 && !finished; ms++) {
        usleep(1000);
        hv_machine_kick_all(&m);
    }
    if (!finished) hv_machine_halt(&m, HV_HALT_HOST);
    return NULL;
}

static int load(const char *arg) {
    char path[1024];
    const char *at = strrchr(arg, '@');
    if (!at || (size_t)(at - arg) >= sizeof path) return fprintf(stderr, "boot_probe: %s: want FILE@ADDR\n", arg), -1;
    memcpy(path, arg, (size_t)(at - arg));
    path[at - arg] = 0;
    uint64_t pa = strtoull(at + 1, NULL, 0);
    FILE *f = fopen(path, "rb");
    if (!f) return perror(path), -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    uint8_t *to = n > 0 ? hv_phys_ptr(&m, pa, (uint64_t)n) : NULL;
    int bad = !to || fread(to, 1, (size_t)n, f) != (size_t)n;
    fclose(f);
    if (bad) return fprintf(stderr, "boot_probe: %s: %ld bytes do not fit in guest memory at 0x%llx\n", path, n, (unsigned long long)pa), -1;
    fprintf(stderr, "boot_probe: %s: %ld bytes at 0x%llx\n", path, n, (unsigned long long)pa);
    return 0;
}

/* --save DIR: when the guest first touches Apple's SPRR registers (iBoot has just handed over to the SPTM), write guest
   memory and the CPU to DIR and stop. --resume DIR starts there again, so what comes after can be tried without an
   upload each time. Devices start fresh, which holds at that point only: this is a debugging aid, not a saved machine. */
static const char *save_dir, *resume_dir, *dump_path;
static int write_ram(FILE *f) { /* pages of zeros become holes */
    static const uint8_t zero[0x4000];
    for (uint64_t o = 0; o < board.ram_size; o += sizeof zero)
        if (memcmp(board.ram + o, zero, sizeof zero) ? fwrite(board.ram + o, sizeof zero, 1, f) != 1 : fseek(f, sizeof zero, SEEK_CUR) != 0) return -1;
    return 0;
}
typedef struct { uint64_t x[31], sp, pc, nzcv, sp_el0, sp_el1, daif, pstate_extra, sctlr, tcr, ttbr0, ttbr1, mair, vbar, cpacr, tpidr, tpidr0, tpidrro, mpidr; uint32_t spsel, el; } SavedCpu;
static int save_state(HvCpu *c, uint64_t pc) {
    char path[1024];
    SavedCpu s = {.sp = c->sp, .pc = pc, .nzcv = c->nzcv, .sp_el0 = c->sp_el0, .sp_el1 = c->sp_el1, .daif = c->daif, .pstate_extra = c->pstate_extra,
                  .sctlr = c->sctlr_el1, .tcr = c->tcr_el1, .ttbr0 = c->ttbr0_el1, .ttbr1 = c->ttbr1_el1, .mair = c->mair_el1, .vbar = c->vbar_el1,
                  .cpacr = c->cpacr_el1, .tpidr = c->tpidr_el1, .tpidr0 = c->tpidr_el0, .tpidrro = c->tpidrro_el0, .mpidr = c->mpidr, .spsel = c->spsel, .el = c->el};
    memcpy(s.x, c->x, sizeof s.x);
    snprintf(path, sizeof path, "%s/cpu", save_dir);
    FILE *f = fopen(path, "wb");
    int bad = !f || fwrite(&s, sizeof s, 1, f) != 1;
    if (f) fclose(f);
    snprintf(path, sizeof path, "%s/ram", save_dir);
    f = fopen(path, "wb");
    if (!f || write_ram(f) != 0 || fclose(f) != 0) bad = 1;
    fprintf(stderr, "boot_probe: %s\n", bad ? "saving failed" : "saved at the hand-over to the SPTM");
    hv_machine_halt(&m, HV_HALT_HOST);
    return 1;
}
static int resume_state(HvCpu *c) {
    char path[1024];
    SavedCpu s;
    snprintf(path, sizeof path, "%s/cpu", resume_dir);
    FILE *f = fopen(path, "rb");
    if (!f || fread(&s, sizeof s, 1, f) != 1) return -1;
    fclose(f);
    snprintf(path, sizeof path, "%s/ram", resume_dir);
    if (!(f = fopen(path, "rb"))) return -1;
    size_t n = fread(board.ram, 1, board.ram_size, f);
    fclose(f);
    if (!n) return -1;
    memcpy(c->x, s.x, sizeof s.x);
    c->sp = s.sp, c->pc = s.pc, c->nzcv = s.nzcv, c->sp_el0 = s.sp_el0, c->sp_el1 = s.sp_el1, c->daif = s.daif, c->pstate_extra = s.pstate_extra;
    c->sctlr_el1 = s.sctlr, c->tcr_el1 = s.tcr, c->ttbr0_el1 = s.ttbr0, c->ttbr1_el1 = s.ttbr1, c->mair_el1 = s.mair, c->vbar_el1 = s.vbar;
    c->cpacr_el1 = s.cpacr, c->tpidr_el1 = s.tpidr, c->tpidr_el0 = s.tpidr0, c->tpidrro_el0 = s.tpidrro, c->mpidr = s.mpidr, c->spsel = s.spsel, c->el = s.el;
    return 0;
}

/* The guest's USB device port for a script: each request is {u8 kind, u8 a, u8 b, u16 value, u16 index, u32 length} and,
   when sending, the data; each answer is {i32 result} and, when receiving, that many bytes. kind 0: control transfer
   (a = bmRequestType, b = bRequest); 1: bulk (a = endpoint); 2: wait until the guest is on the bus; 3: bus reset.
   4 to 7 are the port's own messages, for the restore tools (port/linux/restore.c): 4 sends one (a = type, b = endpoint), 5 asks for
   data (b = endpoint), 6 takes the next answer (b = endpoint, value = ms to wait), 7 asks if the guest is on the bus, 8 reads the
   kernel's log. These answer
   {i32 result, u32 type or session, u32 length} and the data. */
static const char *usb_path;
static int all(int fd, void *p, size_t n, int out) {
    for (uint8_t *b = p; n;) {
        ssize_t r = out ? write(fd, b, n) : read(fd, b, n);
        if (r <= 0) return -1;
        b += r, n -= (size_t)r;
    }
    return 0;
}

static void *usb_client(void *arg) {
    int c = (int)(intptr_t)arg;
    struct __attribute__((packed)) { uint8_t kind, a, b; uint16_t value, index; uint32_t len; } q;
    while (all(c, &q, sizeof q, 0) == 0 && q.len <= 16u << 20) {
        uint8_t *data = calloc(1, q.len + 1);
        int in = q.kind < 2 && (q.a & 0x80);
        if (!data || (!in && q.kind != 5 && q.len && all(c, data, q.len, 0) != 0)) { free(data); break; }
        if (q.kind >= 4) {
            HvVusbMsg got = {0};
            uint32_t session = 0;
            if (q.kind == 8 && (got.data = calloc(1, 1 << 20))) { /* the kernel's log so far, read while the guest runs */
                HvKlog k = {.ram = board.ram, .ram_base = VMAPPLE_MEM, .ram_size = board.ram_size};
                for (int i = 0; i < 16 && !hv_klog_read(&k, cpus[0].ttbr1_el1, cpus[0].tcr_el1, (char *)got.data, 1 << 20); i++) {}
                got.len = (uint32_t)strlen((char *)got.data);
            }
            int32_t r = q.kind == 8 ? 1 : q.kind == 4 ? hv_vusb_send(board.vusb, q.a, q.b, data, q.len) : q.kind == 5 ? hv_vusb_send_in(board.vusb, q.b, q.len)
                      : q.kind == 6 ? hv_vusb_recv(board.vusb, q.b, &got, q.value) : hv_vusb_online(board.vusb, &session);
            uint32_t head[3] = {(uint32_t)r, q.kind == 7 ? session : (uint32_t)got.type, r > 0 ? got.len : 0};
            int bad = all(c, head, sizeof head, 1) != 0 || (head[2] && all(c, got.data, head[2], 1) != 0);
            free(got.data), free(data);
            if (bad) break;
            continue;
        }
        int32_t r = q.kind == 0 ? hv_usb_control(board.vusb, q.a, q.b, q.value, q.index, data, (uint16_t)q.len, 10000)
                  : q.kind == 1 ? hv_usb_bulk(board.vusb, q.a, data, q.len, 10000)
                  : q.kind == 2 ? (int32_t)hv_usb_wait_online(board.vusb, 60000) : hv_usb_reset(board.vusb, 5000);
        int bad = all(c, &r, 4, 1) != 0 || (in && r > 0 && all(c, data, (size_t)r, 1) != 0);
        free(data);
        if (bad) break;
    }
    close(c);
    return NULL;
}

static void *usb_server(void *unused) {
    (void)unused;
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    snprintf(a.sun_path, sizeof a.sun_path, "%s", usb_path);
    unlink(usb_path);
    int l = socket(AF_UNIX, SOCK_STREAM, 0);
    if (l < 0 || bind(l, (struct sockaddr *)&a, sizeof a) != 0 || listen(l, 8) != 0) return perror("boot_probe: usb socket"), NULL;
    for (int c; (c = accept(l, NULL, NULL)) >= 0;) {
        pthread_t t;
        if (pthread_create(&t, NULL, usb_client, (void *)(intptr_t)c) != 0) close(c);
        else pthread_detach(t);
    }
    return NULL;
}

/* A crash in translated code: the host instruction, what is around it, and where the guest was. */
static void on_crash(int sig, siginfo_t *info, void *ctx) {
    uint64_t pc = 0, rx = (uint64_t)(uintptr_t)m.jit.base;
#ifdef __linux__
    pc = ((ucontext_t *)ctx)->uc_mcontext.pc;
#else
    pc = ((ucontext_t *)ctx)->uc_mcontext->__ss.__pc;
#endif
    fprintf(stderr, "boot_probe: signal %d at host %llx (jit %+lld), address %p, guest pc %llx el%u gl%u\n", sig, (unsigned long long)pc,
            (long long)(pc - rx), info->si_addr, (unsigned long long)cpus[0].pc, cpus[0].el, cpus[0].gl);
    if (pc >= rx + 64 && pc < rx + (uint64_t)m.jit.capacity * 4)
        for (int i = -16; i < 8; i++) fprintf(stderr, "%s%08x", i ? " " : " >", ((const uint32_t *)(uintptr_t)pc)[i]);
    fprintf(stderr, "\n");
    fflush(stderr);
    _exit(3);
}

static void crash_setup(void) { /* on every thread that runs guest code: its SP is the guest's */
    stack_t ss = {.ss_sp = malloc(1 << 16), .ss_size = 1 << 16};
    sigaltstack(&ss, NULL);
    struct sigaction crash = {.sa_flags = SA_SIGINFO | SA_ONSTACK};
    crash.sa_sigaction = on_crash;
    sigaction(SIGILL, &crash, NULL), sigaction(SIGSEGV, &crash, NULL), sigaction(SIGBUS, &crash, NULL);
}
static void *secondary(void *cpu) { /* waits in hv_run until the guest turns it on */
    crash_setup();
    hv_run(cpu);
    return NULL;
}

int main(int argc, char **argv) {
    const char *loads[16], *rom = NULL, *disk_path = NULL, *aux_path = NULL;
    int nloads = 0, installer = 0, log = 0;
    uint64_t entry = 0, ram_mb = 2048, ecid = 0x1234, sp = 0, board_id = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (!strcmp(a, "--installer")) { installer = 1; continue; }
        if (!strcmp(a, "--load") && nloads < 16) loads[nloads++] = v;
        else if (!strcmp(a, "--entry")) entry = strtoull(v, NULL, 0);
        else if (!strcmp(a, "--sp")) sp = strtoull(v, NULL, 0); /* the stack a boot ROM would have left */
        else if (!strcmp(a, "--rom")) rom = v;
        else if (!strcmp(a, "--disk")) disk_path = v;
        else if (!strcmp(a, "--aux")) aux_path = v;
        else if (!strcmp(a, "--seconds")) seconds = atoi(v);
        else if (!strcmp(a, "--ram")) ram_mb = strtoull(v, NULL, 0);
        else if (!strcmp(a, "--ecid")) ecid = strtoull(v, NULL, 0);
        else if (!strcmp(a, "--board-id")) board_id = strtoull(v, NULL, 0);
        else if (!strcmp(a, "--usb-socket")) usb_path = v, installer = 1;
        else if (!strcmp(a, "--save")) save_dir = v;
        else if (!strcmp(a, "--resume")) resume_dir = v;
        else if (!strcmp(a, "--cpus")) ncpus = atoi(v);
        else if (!strcmp(a, "--dump-ram")) dump_path = v;
        else if (!strcmp(a, "--log")) log = atoi(v);
        else return fprintf(stderr, "boot_probe: unknown option %s\n", a), 2;
        i++;
    }
    if (ncpus < 1 || ncpus > HV_MAX_CPUS || (ncpus > 1 && (save_dir || resume_dir))) return fprintf(stderr, "boot_probe: --cpus is 1 to %d, and 1 with --save and --resume\n", HV_MAX_CPUS), 2;
    if (!rom && !entry && !resume_dir) return fprintf(stderr, "usage: boot_probe --load FILE@ADDR --entry ADDR | --rom FILE\n"), 2;
    static HvDisk disk = {.fd = -1, .wfd = -1}, aux = {.fd = -1, .wfd = -1};
    if ((disk_path && hv_disk_open(&disk, disk_path, 0, 0)) || (aux_path && hv_disk_open(&aux, aux_path, 0, 0)))
        return perror("boot_probe: disk"), 1;
    if (hv_machine_init(&m, (size_t)256 << 20) != 0) return fprintf(stderr, "boot_probe: no JIT memory\n"), 1;
    m.log = log;
    HvCfgParams cfg = {.nr_cpus = (uint32_t)ncpus, .ecid = ecid, .seed = 1, .board_id = (uint32_t)board_id};
    if (installer) cfg.run_installer1 = cfg.run_installer2 = 1;
    const uint8_t mac[6] = {0x02, 0x50, 0x44, 0, 0, 1};
    if (hv_vmapple_create(&board, &m, cpus, ram_mb << 20, disk_path ? &disk : NULL, aux_path ? &aux : NULL, &cfg, mac) != 0)
        return fprintf(stderr, "boot_probe: cannot build the machine\n"), 1;
    if (rom && hv_vmapple_load_rom(&board, rom) != 0) return fprintf(stderr, "boot_probe: cannot read the ROM\n"), 1;
    for (int i = 0; i < nloads; i++)
        if (load(loads[i]) != 0) return 1;
    hv_vmapple_reset_cpu(&board);
    if (entry) cpus[0].pc = entry;
    if (sp) cpus[0].sp = sp;
    if (resume_dir && resume_state(&cpus[0]) != 0) return fprintf(stderr, "boot_probe: cannot resume from %s\n", resume_dir), 1;
    if (save_dir) m.gxf_first = save_state;

    pthread_t w, u;
    if (usb_path && board.vusb) pthread_create(&u, NULL, usb_server, NULL);
    else if (installer && board.vusb) hv_usb_probe_start(board.vusb); /* read the descriptors, as a restoring host would first */
    pthread_create(&w, NULL, watchdog, NULL);
    pthread_t others[HV_MAX_CPUS];
    for (int i = 1; i < ncpus; i++) pthread_create(&others[i], NULL, secondary, &cpus[i]);
    crash_setup();
    int r = hv_run(&cpus[0]);
    finished = 1;
    pthread_join(w, NULL);
    for (int i = 1; i < ncpus; i++) pthread_join(others[i], NULL);
    HvCpu *c = &cpus[0];
    fflush(stdout);
    fprintf(stderr, "\nboot_probe: stopped (exit %d, halt %d) after %llu blocks\n", r, (int)c->halted, (unsigned long long)c->icount);
    fprintf(stderr, "  pc %016llx el%u sp %016llx lr %016llx\n", (unsigned long long)c->pc, c->el, (unsigned long long)c->sp, (unsigned long long)c->x[30]);
    fprintf(stderr, "  sctlr %llx vbar %llx esr %llx elr %llx far %llx\n", (unsigned long long)c->sctlr_el1, (unsigned long long)c->vbar_el1,
            (unsigned long long)c->esr_el1, (unsigned long long)c->elr_el1, (unsigned long long)c->far_el1);
    for (int i = 0; i < 30; i++) fprintf(stderr, "  x%-2d %016llx%s", i, (unsigned long long)c->x[i], i % 4 == 3 ? "\n" : "");
    fprintf(stderr, "\n");
    for (int i = 0; i < ncpus && m.gxf; i++) {
        const uint64_t *g = cpus[i].apl6;
        fprintf(stderr, "  cpu %d guarded: vbar %llx esr %llx elr %llx far %llx spsr %llx enter %llx config %llx sprr %llx, el1 sctlr %llx spsel %u\n", i,
                (unsigned long long)g[HV_VBAR_GL1], (unsigned long long)g[HV_ESR_GL1], (unsigned long long)g[HV_ELR_GL1],
                (unsigned long long)g[HV_FAR_GL1], (unsigned long long)g[HV_SPSR_GL1], (unsigned long long)g[HV_GXF_ENTER],
                (unsigned long long)g[HV_GXF_CONFIG], (unsigned long long)g[HV_SPRR_CONFIG], (unsigned long long)cpus[i].sctlr_el1, cpus[i].spsel);
    }
    for (int i = 1; i < ncpus; i++)
        fprintf(stderr, "  cpu %d: %s pc %016llx el%u gl%u sp %016llx lr %016llx esr %llx elr %llx far %llx, %llu blocks\n", i, cpus[i].off ? "off" : "on",
                (unsigned long long)cpus[i].pc, cpus[i].el, cpus[i].gl, (unsigned long long)cpus[i].sp, (unsigned long long)cpus[i].x[30],
                (unsigned long long)cpus[i].esr_el1, (unsigned long long)cpus[i].elr_el1, (unsigned long long)cpus[i].far_el1, (unsigned long long)cpus[i].icount);
    static char text[1 << 20];
    HvKlog k = {.ram = board.ram, .ram_base = VMAPPLE_MEM, .ram_size = board.ram_size};
    for (int i = 0; i < 16 && !hv_klog_read(&k, c->ttbr1_el1, c->tcr_el1, text, sizeof text); i++) {}
    if (text[0]) fprintf(stderr, "\n---- the kernel's log ----\n%s\n----\n", text);
    if (dump_path) { /* all of guest memory, for a look with other tools */
        FILE *f = fopen(dump_path, "wb");
        if (!f || write_ram(f) != 0 || fclose(f) != 0) perror(dump_path);
    }
    if (board.vphone) fprintf(stderr, "\n  messages no Secure Enclave answered: %llu", (unsigned long long)hv_vphone_sep_unanswered(board.vphone));
    fprintf(stderr, "\n");
    return 0;
}
