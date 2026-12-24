/* Linux arm64 test build: what the engine gets from Apple's libraries elsewhere. Never part of the app. */
#include <CommonCrypto/CommonCryptor.h>
#include <string.h>

#include "mbedtls/aes.h"
#include "pvg_lite.h"

CCCryptorStatus CCCrypt(CCOperation op, CCAlgorithm alg, CCOptions options, const void *key, size_t keyLength, const void *iv,
                        const void *in, size_t n, void *out, size_t cap, size_t *moved) {
    (void)alg;
    if (n % 16 || cap < n) return kCCParamError;
    mbedtls_aes_context c;
    mbedtls_aes_init(&c);
    int bad = op == kCCEncrypt ? mbedtls_aes_setkey_enc(&c, key, (unsigned)keyLength * 8)
                               : mbedtls_aes_setkey_dec(&c, key, (unsigned)keyLength * 8);
    int mode = op == kCCEncrypt ? MBEDTLS_AES_ENCRYPT : MBEDTLS_AES_DECRYPT;
    if (!bad && options & kCCOptionECBMode) {
        for (size_t i = 0; i < n && !bad; i += 16)
            bad = mbedtls_aes_crypt_ecb(&c, mode, (const uint8_t *)in + i, (uint8_t *)out + i);
    } else if (!bad) {
        uint8_t v[16] = {0};
        if (iv) memcpy(v, iv, 16);
        bad = mbedtls_aes_crypt_cbc(&c, mode, n, v, in, out);
    }
    mbedtls_aes_free(&c);
    if (bad) return kCCParamError;
    if (moved) *moved = n;
    return kCCSuccess;
}

/* There is no Metal here, so the paravirtual GPU has registers and rings but draws nothing. */
HvPvgMetal *hv_pvg_metal_create(HvPvgLite *l) { (void)l; return NULL; }
void hv_pvg_metal_destroy(HvPvgMetal *m) { (void)m; }
void hv_pvg_metal_submit(HvPvgMetal *m, HvPvgLite *l, uint32_t ch, uint32_t *c, uint32_t n) { (void)m, (void)l, (void)ch, (void)c, (void)n; }
int hv_pvg_metal_snapshot(HvPvgMetal *m, uint8_t *p, uint32_t w, uint32_t h) { (void)m, (void)p, (void)w, (void)h; return -1; }
int hv_pvg_metal_frame(HvPvgMetal *m, const uint8_t **p, uint32_t *w, uint32_t *h) { (void)m, (void)p, (void)w, (void)h; return -1; }
void hv_pvg_metal_unmap(HvPvgMetal *m, uint32_t id) { (void)m, (void)id; }
void hv_pvg_metal_cursor_moved(HvPvgMetal *m) { (void)m; }
void hv_pvg_metal_set_layer(HvPvgMetal *m, void *layer) { (void)m, (void)layer; }
uint64_t hv_pvg_metal_gpu_frames(HvPvgMetal *m) { (void)m; return 0; }
void hv_pvg_metal_quiesce(HvPvgMetal *m) { (void)m; }
size_t hv_pvg_metal_display_state(HvPvgMetal *m, void *out, size_t cap) { (void)m, (void)out, (void)cap; return 0; }
void hv_pvg_metal_set_display_state(HvPvgMetal *m, const void *in, size_t n) { (void)m, (void)in, (void)n; }

/* Darwin's compare-and-wait, on futexes (op 1 waits on 32 bits, 3 on 64: the low word decides either way here). */
#include <errno.h>
#include <linux/futex.h>
#include <limits.h>
#include <sys/syscall.h>
#include <unistd.h>
int __ulock_wait(uint32_t op, void *addr, uint64_t value, uint32_t timeout_us) {
    (void)op;
    struct timespec t = {timeout_us / 1000000u, (long)(timeout_us % 1000000u) * 1000};
    return (int)syscall(SYS_futex, addr, FUTEX_WAIT, (uint32_t)value, timeout_us ? &t : NULL, NULL, 0);
}
int __ulock_wake(uint32_t op, void *addr, uint64_t value) {
    (void)value;
    return (int)syscall(SYS_futex, addr, FUTEX_WAKE, op & 0x100 ? INT_MAX : 1, NULL, NULL, 0); /* 0x100: ULF_WAKE_ALL */
}

/* The translator asks Darwin's commpage how user code may read the counter. A zeroed page answers "it may not", so
   every guest counter read goes through the helper. */
#include <sys/mman.h>
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
__attribute__((constructor)) static void map_commpage(void) {
    mmap((void *)0xfffffc000ull, 0x4000, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
}
