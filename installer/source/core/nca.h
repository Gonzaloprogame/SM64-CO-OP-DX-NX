#ifndef INSTALLER_NCA_H
#define INSTALLER_NCA_H

// Builders for the Nintendo Switch content formats needed to put a program on the HOME menu:
// PFS0 (file container), RomFS (read-only file system), and NCA3 content archives with
// unencrypted sections (hashed with HierarchicalSha256 for PFS0, IVFC for RomFS) and the
// header encrypted with the console's header key. Portable C: tested on a PC (see
// installer/tests) and used by the installer on the console. No keys are built in: the
// header key comes from the player's own console (prod.keys).

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NCA_HEADER_SIZE 0xC00
#define NCA_MEDIA_SIZE  0x200

// Growable byte buffer. Allocation failures set `failed`; every builder checks it.
typedef struct {
    uint8_t *data;
    size_t size;
    size_t cap;
    bool failed;
} ByteBuf;

void bytebuf_free(ByteBuf *b);
// Appends `size` bytes (zeros when `data` is NULL).
void bytebuf_append(ByteBuf *b, const void *data, size_t size);
// Appends zeros up to the next multiple of `align`.
void bytebuf_align(ByteBuf *b, size_t align);

typedef struct {
    const char *name;
    const void *data;
    size_t size;
} NcaFile;

// PFS0 image of `files`, in order. The header is padded to a multiple of 0x20.
bool pfs0_build(ByteBuf *out, const NcaFile *files, int count);

// RomFS image with every file in the root directory.
bool romfs_build(ByteBuf *out, const NcaFile *files, int count);

typedef enum {
    NCA_CONTENT_PROGRAM = 0,
    NCA_CONTENT_META    = 1,
    NCA_CONTENT_CONTROL = 2,
} NcaContentType;

typedef enum { NCA_SECTION_PFS0, NCA_SECTION_ROMFS } NcaSectionKind;

typedef struct {
    NcaSectionKind kind;
    const uint8_t *image; // PFS0 or RomFS image
    size_t size;
} NcaSection;

// Complete NCA3: header (encrypted with `headerKey`: data key, then tweak key) followed by up
// to 4 unencrypted sections. Key generation 0, no rights ID, no signatures (the console must
// accept unsigned content, as it must for any forwarder).
bool nca_build(ByteBuf *out, NcaContentType type, uint64_t programId, const NcaSection *sections,
               int count, const uint8_t headerKey[32]);

// Decrypts the 0xC00-byte header of an NCA in place. True when the result is an NCA3 header
// (so the key is the right one).
bool nca_decrypt_header(uint8_t header[NCA_HEADER_SIZE], const uint8_t headerKey[32]);

static inline void put_le16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void put_le32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) { p[i] = (uint8_t)(v >> (8 * i)); } }
static inline void put_le64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) { p[i] = (uint8_t)(v >> (8 * i)); } }
static inline uint32_t get_le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline uint64_t get_le64(const uint8_t *p) { return (uint64_t)get_le32(p) | (uint64_t)get_le32(p + 4) << 32; }

#endif
