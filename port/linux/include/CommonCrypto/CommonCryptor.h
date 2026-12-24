#ifndef PHONEDUO_LINUX_COMMONCRYPTOR_H
#define PHONEDUO_LINUX_COMMONCRYPTOR_H
#include <stddef.h>
#include <stdint.h>
/* CCCrypt for AES-ECB and AES-CBC without padding, which is all devices/aes.c asks for (port/linux/shims.c, on Mbed TLS). */
typedef int32_t CCCryptorStatus;
typedef uint32_t CCOperation, CCAlgorithm, CCOptions;
enum { kCCSuccess = 0, kCCParamError = -4300 };
enum { kCCEncrypt = 0, kCCDecrypt = 1 };
enum { kCCAlgorithmAES = 0 };
enum { kCCOptionECBMode = 2 };
CCCryptorStatus CCCrypt(CCOperation op, CCAlgorithm alg, CCOptions options, const void *key, size_t keyLength, const void *iv,
                        const void *dataIn, size_t dataInLength, void *dataOut, size_t dataOutAvailable, size_t *dataOutMoved);
#endif
