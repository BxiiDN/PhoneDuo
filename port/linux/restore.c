// SPDX-License-Identifier: GPL-2.0-or-later
/* restore: Apple's own restore, run from Linux on a machine boot_probe is running.
 *
 *   restore SOCKET FIRMWARE.ipsw WORKDIR ECID
 *
 * The same restore tools the app would link (host/install.c), with the guest's USB port reached over boot_probe's
 * --usb-socket. Images go to the guest as Apple ships them, with a ticket Apple's server signs for this machine. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "install.h"
#include "usb_host.h"

static const char *path;
static _Thread_local int fd = -1; /* one connection a thread: a wait for one endpoint must not hold up another */

static int all(void *p, size_t n, int out) {
    for (uint8_t *b = p; n;) {
        ssize_t r = out ? send(fd, b, n, MSG_NOSIGNAL) : read(fd, b, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return -1;
        b += r, n -= (size_t)r;
    }
    return 0;
}

static int ask(uint8_t kind, uint8_t type, uint8_t ep, uint16_t value, const void *data, uint32_t len, uint32_t head[3], uint8_t **got) {
    struct __attribute__((packed)) { uint8_t kind, a, b; uint16_t value, index; uint32_t len; } q = {kind, type, ep, value, 0, len};
    if (fd < 0) {
        struct sockaddr_un a = {.sun_family = AF_UNIX};
        snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
        fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof a) != 0) goto gone;
    }
    if (all(&q, sizeof q, 1) || (data && len && all((void *)(uintptr_t)data, len, 1)) || all(head, 12, 0)) goto gone;
    if (head[2]) {
        uint8_t *b = malloc(head[2]);
        if (!b || all(b, head[2], 0)) { free(b); goto gone; }
        if (got) *got = b;
        else free(b);
    }
    return (int)head[0];
gone:
    if (fd >= 0) close(fd);
    fd = -1;
    return -1;
}

int hv_vusb_send(HvVirtioUsb *d, uint8_t type, uint8_t ep, const void *data, uint32_t len) {
    (void)d;
    uint32_t h[3];
    return ask(4, type, ep, 0, data, len, h, NULL);
}

int hv_vusb_send_in(HvVirtioUsb *d, uint8_t ep, uint32_t len) {
    (void)d;
    uint32_t h[3];
    return ask(5, 0, ep, 0, NULL, len, h, NULL);
}

int hv_vusb_recv(HvVirtioUsb *d, uint8_t ep, HvVusbMsg *m, int timeout_ms) {
    (void)d;
    uint32_t h[3];
    memset(m, 0, sizeof *m);
    int r = ask(6, 0, ep, (uint16_t)(timeout_ms > 60000 ? 60000 : timeout_ms), NULL, 0, h, &m->data);
    if (r > 0) m->type = (uint8_t)h[1], m->ep = ep, m->len = h[2];
    return r;
}

int hv_vusb_online(HvVirtioUsb *d, uint32_t *session) {
    (void)d;
    uint32_t h[3];
    int r = ask(7, 0, 0, 0, NULL, 0, h, NULL);
    if (r > 0 && session) *session = h[1];
    return r > 0;
}

void hv_vusb_flush(HvVirtioUsb *d) { (void)d; }

static void progress(int step, double p, void *user) {
    (void)user;
    static int last = -1, tenth = -1;
    if (step == last && (int)(p * 10) == tenth) return;
    last = step, tenth = (int)(p * 10);
    fprintf(stderr, "restore: [%ld] step %d, %d%%\n", (long)time(NULL), step, (int)(p * 100));
}

int main(int argc, char **argv) {
    if (argc != 5) return fprintf(stderr, "usage: restore SOCKET FIRMWARE.ipsw WORKDIR ECID\n"), 2;
    path = argv[1];
    static int port; /* only its address is used: the port itself is at the other end of the socket */
    if (hv_install_start((HvVirtioUsb *)&port, argv[2], argv[3], strtoull(argv[4], NULL, 0), progress, NULL) != 0) return 1;
    while (hv_install_result() > 0) usleep(200000);
    return hv_install_result() == 0 ? 0 : 1;
}
