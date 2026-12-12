#ifndef INSTALLER_CRYPTO_H
#define INSTALLER_CRYPTO_H

// SHA-256 (FIPS 180-4) and AES-128 (FIPS 197) with the XTS mode that Nintendo uses for NCA
// headers. Portable C, like hash.c, so the same code is unit-tested on a PC and runs on the
// console. Only small amounts of data go through it (three 0xC00-byte NCA headers and the
// hashes of a few hundred KiB), so speed does not matter.

#include <stddef.h>
#include <stdint.h>

#define SHA256_DIGEST_SIZE 32

typedef struct {
    uint32_t state[8];
    uint64_t length;
    uint8_t buffer[64];
    size_t used;
} Sha256;

void sha256_init(Sha256 *ctx);
void sha256_update(Sha256 *ctx, const void *data, size_t size);
void sha256_final(Sha256 *ctx, uint8_t out[SHA256_DIGEST_SIZE]);
void sha256(const void *data, size_t size, uint8_t out[SHA256_DIGEST_SIZE]);

typedef struct {
    uint32_t rk[44]; // expanded key (round keys 0..10)
} Aes128;

void aes128_init(Aes128 *ctx, const uint8_t key[16]);
void aes128_encrypt_block(const Aes128 *ctx, const uint8_t in[16], uint8_t out[16]);
void aes128_decrypt_block(const Aes128 *ctx, const uint8_t in[16], uint8_t out[16]);

// AES-128-XTS over whole sectors, in place. `key` is 32 bytes: the data key, then the tweak
// key (the layout of "header_key" in prod.keys). Nintendo's variant: the tweak of a sector is
// its number as a 128-bit big-endian integer (standard XTS uses little-endian). `size` must be
// a multiple of `sectorSize`, itself a multiple of 16.
void aes128_xts_nintendo(const uint8_t key[32], void *data, size_t size, uint64_t firstSector,
                         size_t sectorSize, int encrypt);

#endif
