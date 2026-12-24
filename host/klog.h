#ifndef HENGEVM_KLOG_H
#define HENGEVM_KLOG_H

#include <stddef.h>
#include <stdint.h>

/* The guest kernel's own message buffer (what `dmesg` shows), read from guest memory. An iPhone's kernel sends little
   to the serial port, so this is where one sees what it does. Reading is all this does: nothing in the guest changes. */
typedef struct HvKlog {
    const uint8_t *ram;
    uint64_t ram_base, ram_size;
    uint64_t header;    /* offset of the kernel's struct msgbuf once found, or 0 */
    uint64_t searched;  /* where the next search goes on */
} HvKlog;

/* Copies the log, oldest line first, into out (NUL-terminated) and returns its length: 0 if there is none yet.
   ttbr1 and tcr are CPU 0's, to find the text's address. Each call searches at most 256 MB of memory. */
size_t hv_klog_read(HvKlog *k, uint64_t ttbr1, uint64_t tcr, char *out, size_t size);

#endif
