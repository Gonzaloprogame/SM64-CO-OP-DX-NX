#ifndef INSTALLER_HASH_H
#define INSTALLER_HASH_H

// Small streaming MD5 (RFC 1321) and SHA-1 (FIPS 180-4) implementations.
// Portable C so the installer core can be unit-tested on a PC.

#include <stddef.h>
#include <stdint.h>

#define MD5_DIGEST_SIZE  16
#define SHA1_DIGEST_SIZE 20

typedef struct {
    uint32_t state[4];
    uint64_t length;
    uint8_t buffer[64];
    size_t used;
} Md5;

typedef struct {
    uint32_t state[5];
    uint64_t length;
    uint8_t buffer[64];
    size_t used;
} Sha1;

void md5_init(Md5 *ctx);
void md5_update(Md5 *ctx, const void *data, size_t size);
void md5_final(Md5 *ctx, uint8_t out[MD5_DIGEST_SIZE]);

void sha1_init(Sha1 *ctx);
void sha1_update(Sha1 *ctx, const void *data, size_t size);
void sha1_final(Sha1 *ctx, uint8_t out[SHA1_DIGEST_SIZE]);

// Writes 2*size lowercase hex characters plus a terminator into `out`.
void hash_to_hex(const uint8_t *digest, size_t size, char *out);

#endif
