#include "nca.h"

#include <stdlib.h>
#include <string.h>

#include "crypto.h"

// ------------------------------------------------------------------ byte buffer

void bytebuf_free(ByteBuf *b) {
    free(b->data);
    memset(b, 0, sizeof(*b));
}

static bool bytebuf_reserve(ByteBuf *b, size_t extra) {
    if (b->failed) { return false; }
    if (b->size + extra <= b->cap) { return true; }
    size_t cap = b->cap ? b->cap : 4096;
    while (cap < b->size + extra) { cap *= 2; }
    uint8_t *p = realloc(b->data, cap);
    if (!p) { b->failed = true; return false; }
    b->data = p;
    b->cap = cap;
    return true;
}

void bytebuf_append(ByteBuf *b, const void *data, size_t size) {
    if (!size || !bytebuf_reserve(b, size)) { return; }
    if (data) { memcpy(b->data + b->size, data, size); }
    else { memset(b->data + b->size, 0, size); }
    b->size += size;
}

void bytebuf_align(ByteBuf *b, size_t align) {
    size_t rem = b->size % align;
    if (rem) { bytebuf_append(b, NULL, align - rem); }
}

static size_t align_up(size_t v, size_t a) { return (v + a - 1) / a * a; }

// ------------------------------------------------------------------ PFS0

bool pfs0_build(ByteBuf *out, const NcaFile *files, int count) {
    size_t strSize = 0;
    for (int i = 0; i < count; i++) { strSize += strlen(files[i].name) + 1; }
    size_t headerSize = 0x10 + 0x18 * (size_t)count + strSize;
    strSize += align_up(headerSize, 0x20) - headerSize; // pad the string table
    headerSize = align_up(headerSize, 0x20);

    size_t start = out->size;
    bytebuf_append(out, NULL, headerSize);
    if (out->failed) { return false; }
    uint8_t *h = out->data + start;
    memcpy(h, "PFS0", 4);
    put_le32(h + 4, (uint32_t)count);
    put_le32(h + 8, (uint32_t)strSize);

    uint64_t dataOff = 0;
    uint32_t strOff = 0;
    uint8_t *strTable = h + 0x10 + 0x18 * (size_t)count;
    for (int i = 0; i < count; i++) {
        uint8_t *e = h + 0x10 + 0x18 * (size_t)i;
        put_le64(e, dataOff);
        put_le64(e + 8, files[i].size);
        put_le32(e + 0x10, strOff);
        size_t n = strlen(files[i].name) + 1;
        memcpy(strTable + strOff, files[i].name, n);
        strOff += (uint32_t)n;
        dataOff += files[i].size;
    }
    for (int i = 0; i < count; i++) { bytebuf_append(out, files[i].data, files[i].size); }
    return !out->failed;
}

// ------------------------------------------------------------------ RomFS

#define ROMFS_NONE 0xFFFFFFFFu

static uint32_t romfs_hash(uint32_t parent, const char *name, size_t len) {
    uint32_t hash = parent ^ 123456789u;
    for (size_t i = 0; i < len; i++) {
        hash = (hash >> 5) | (hash << 27);
        hash ^= (uint8_t)name[i];
    }
    return hash;
}

// Bucket count used by Nintendo's tools (and hacBrewPack/build_romfs).
static uint32_t romfs_bucket_count(uint32_t entries) {
    if (entries < 3) { return 3; }
    if (entries < 19) { return entries | 1; }
    uint32_t n = entries;
    while (n % 2 == 0 || n % 3 == 0 || n % 5 == 0 || n % 7 == 0 || n % 11 == 0 || n % 13 == 0 || n % 17 == 0) { n++; }
    return n;
}

static int cmp_names(const void *a, const void *b) {
    const NcaFile *const *fa = a, *const *fb = b;
    return strcmp((*fa)->name, (*fb)->name);
}

bool romfs_build(ByteBuf *out, const NcaFile *files, int count) {
    if (count <= 0) { return false; }
    const NcaFile **sorted = malloc(sizeof(*sorted) * (size_t)count);
    uint32_t *entryOff = malloc(sizeof(*entryOff) * (size_t)count);
    uint64_t *dataOff = malloc(sizeof(*dataOff) * (size_t)count);
    if (!sorted || !entryOff || !dataOff) { free(sorted); free(entryOff); free(dataOff); return false; }
    for (int i = 0; i < count; i++) { sorted[i] = &files[i]; }
    qsort(sorted, (size_t)count, sizeof(*sorted), cmp_names);

    // File data: right after the 0x50-byte header padded to 0x200, each file 16-byte aligned.
    const uint64_t dataStart = 0x200;
    uint64_t dataSize = 0;
    for (int i = 0; i < count; i++) {
        dataSize = align_up(dataSize, 0x10);
        dataOff[i] = dataSize;
        dataSize += sorted[i]->size;
    }

    // File meta table: entries of 0x20 bytes + name padded to 4.
    uint32_t fileMetaSize = 0;
    for (int i = 0; i < count; i++) {
        entryOff[i] = fileMetaSize;
        fileMetaSize += 0x20 + (uint32_t)align_up(strlen(sorted[i]->name), 4);
    }
    const uint32_t dirMetaSize = 0x18; // the root directory, no name
    const uint32_t dirBuckets = romfs_bucket_count(1);
    const uint32_t fileBuckets = romfs_bucket_count((uint32_t)count);

    const uint64_t dirHashOff = align_up(dataStart + dataSize, 4);
    const uint64_t dirMetaOff = dirHashOff + 4ull * dirBuckets;
    const uint64_t fileHashOff = dirMetaOff + dirMetaSize;
    const uint64_t fileMetaOff = fileHashOff + 4ull * fileBuckets;
    const uint64_t total = fileMetaOff + fileMetaSize;

    size_t base = out->size;
    bytebuf_append(out, NULL, (size_t)total);
    if (out->failed) { free(sorted); free(entryOff); free(dataOff); return false; }
    uint8_t *r = out->data + base;

    put_le64(r + 0x00, 0x50);
    put_le64(r + 0x08, dirHashOff);
    put_le64(r + 0x10, 4ull * dirBuckets);
    put_le64(r + 0x18, dirMetaOff);
    put_le64(r + 0x20, dirMetaSize);
    put_le64(r + 0x28, fileHashOff);
    put_le64(r + 0x30, 4ull * fileBuckets);
    put_le64(r + 0x38, fileMetaOff);
    put_le64(r + 0x40, fileMetaSize);
    put_le64(r + 0x48, dataStart);

    for (int i = 0; i < count; i++) { memcpy(r + dataStart + dataOff[i], sorted[i]->data, sorted[i]->size); }

    // Directory hash table: every bucket empty except the root's.
    uint8_t *dirHash = r + dirHashOff;
    for (uint32_t i = 0; i < dirBuckets; i++) { put_le32(dirHash + 4 * i, ROMFS_NONE); }
    put_le32(dirHash + 4 * (romfs_hash(0, "", 0) % dirBuckets), 0);

    // Root directory entry.
    uint8_t *root = r + dirMetaOff;
    put_le32(root + 0x00, 0);          // parent: itself
    put_le32(root + 0x04, ROMFS_NONE); // next sibling
    put_le32(root + 0x08, ROMFS_NONE); // first child directory
    put_le32(root + 0x0C, 0);          // first file
    put_le32(root + 0x10, ROMFS_NONE); // next in hash bucket
    put_le32(root + 0x14, 0);          // name size

    // File entries and their hash buckets (new entries go to the front of a bucket's chain).
    uint8_t *fileHash = r + fileHashOff;
    for (uint32_t i = 0; i < fileBuckets; i++) { put_le32(fileHash + 4 * i, ROMFS_NONE); }
    for (int i = 0; i < count; i++) {
        uint8_t *e = r + fileMetaOff + entryOff[i];
        size_t nameLen = strlen(sorted[i]->name);
        uint32_t bucket = romfs_hash(0, sorted[i]->name, nameLen) % fileBuckets;
        put_le32(e + 0x00, 0); // parent: the root directory
        put_le32(e + 0x04, i + 1 < count ? entryOff[i + 1] : ROMFS_NONE);
        put_le64(e + 0x08, dataOff[i]);
        put_le64(e + 0x10, sorted[i]->size);
        put_le32(e + 0x18, get_le32(fileHash + 4 * bucket));
        put_le32(e + 0x1C, (uint32_t)nameLen);
        memcpy(e + 0x20, sorted[i]->name, nameLen);
        put_le32(fileHash + 4 * bucket, entryOff[i]);
    }

    free(sorted);
    free(entryOff);
    free(dataOff);
    return true;
}

// ------------------------------------------------------------------ NCA sections

#define PFS0_HASH_BLOCK   0x1000
#define IVFC_BLOCK_ORDER  14 // 0x4000-byte blocks on every level, as in Nintendo's content
#define IVFC_LEVELS       6  // 5 hash levels + the RomFS data

// Section body for a PFS0: hash table (SHA-256 of each 0x1000-byte block, the last one only
// over its actual size) followed by the image. Fills the FS header superblock.
static bool section_pfs0(ByteBuf *body, uint8_t *fsHeader, const uint8_t *image, size_t size) {
    size_t blocks = (size + PFS0_HASH_BLOCK - 1) / PFS0_HASH_BLOCK;
    size_t tableSize = blocks * SHA256_DIGEST_SIZE;
    bytebuf_append(body, NULL, tableSize);
    if (body->failed) { return false; }
    for (size_t i = 0; i < blocks; i++) {
        size_t off = i * PFS0_HASH_BLOCK;
        size_t n = size - off < PFS0_HASH_BLOCK ? size - off : PFS0_HASH_BLOCK;
        sha256(image + off, n, body->data + i * SHA256_DIGEST_SIZE);
    }
    uint8_t master[SHA256_DIGEST_SIZE];
    sha256(body->data, tableSize, master);
    bytebuf_align(body, NCA_MEDIA_SIZE);
    size_t imageOff = body->size;
    bytebuf_append(body, image, size);
    bytebuf_align(body, NCA_MEDIA_SIZE);
    if (body->failed) { return false; }

    fsHeader[0x2] = 1; // partition type: PFS0
    fsHeader[0x3] = 2; // hash type: HierarchicalSha256
    uint8_t *sb = fsHeader + 0x8;
    memcpy(sb, master, SHA256_DIGEST_SIZE);
    put_le32(sb + 0x20, PFS0_HASH_BLOCK);
    put_le32(sb + 0x24, 2); // layer count
    put_le64(sb + 0x28, 0);
    put_le64(sb + 0x30, tableSize);
    put_le64(sb + 0x38, imageOff);
    put_le64(sb + 0x40, size);
    return true;
}

// Section body for a RomFS: IVFC levels 0-4 (hashes of the next level, full 0x4000-byte
// blocks with zero padding) then level 5 (the image), each level aligned to the block size.
static bool section_romfs(ByteBuf *body, uint8_t *fsHeader, const uint8_t *image, size_t size) {
    const size_t block = (size_t)1 << IVFC_BLOCK_ORDER;
    size_t levelSize[IVFC_LEVELS];
    levelSize[IVFC_LEVELS - 1] = size;
    for (int i = IVFC_LEVELS - 2; i >= 0; i--) {
        levelSize[i] = (levelSize[i + 1] + block - 1) / block * SHA256_DIGEST_SIZE;
    }
    size_t levelOff[IVFC_LEVELS];
    size_t off = 0;
    for (int i = 0; i < IVFC_LEVELS; i++) {
        levelOff[i] = off;
        off = align_up(off + levelSize[i], block);
    }
    size_t total = levelOff[IVFC_LEVELS - 1] + size;
    bytebuf_append(body, NULL, align_up(total, NCA_MEDIA_SIZE));
    if (body->failed) { return false; }
    uint8_t *b = body->data;
    memcpy(b + levelOff[IVFC_LEVELS - 1], image, size);

    uint8_t *tmp = malloc(block);
    if (!tmp) { return false; }
    for (int i = IVFC_LEVELS - 2; i >= 0; i--) {
        const uint8_t *src = b + levelOff[i + 1];
        size_t srcSize = levelSize[i + 1];
        for (size_t o = 0, h = 0; o < srcSize; o += block, h++) {
            size_t n = srcSize - o < block ? srcSize - o : block;
            memcpy(tmp, src + o, n);
            if (n < block) { memset(tmp + n, 0, block - n); }
            sha256(tmp, block, b + levelOff[i] + h * SHA256_DIGEST_SIZE);
        }
    }
    uint8_t master[SHA256_DIGEST_SIZE];
    memcpy(tmp, b + levelOff[0], levelSize[0]);
    memset(tmp + levelSize[0], 0, block - levelSize[0]);
    sha256(tmp, block, master);
    free(tmp);

    fsHeader[0x2] = 0; // partition type: RomFS
    fsHeader[0x3] = 3; // hash type: HierarchicalIntegrity (IVFC)
    uint8_t *sb = fsHeader + 0x8;
    memcpy(sb, "IVFC", 4);
    put_le32(sb + 0x04, 0x20000);          // version
    put_le32(sb + 0x08, SHA256_DIGEST_SIZE); // master hash size
    put_le32(sb + 0x0C, IVFC_LEVELS + 1);  // layer count, master hash included
    for (int i = 0; i < IVFC_LEVELS; i++) {
        uint8_t *lv = sb + 0x10 + 0x18 * i;
        put_le64(lv, levelOff[i]);
        put_le64(lv + 8, levelSize[i]);
        put_le32(lv + 0x10, IVFC_BLOCK_ORDER);
    }
    memcpy(sb + 0xC0, master, SHA256_DIGEST_SIZE); // after the 0x20-byte (unused) salt
    return true;
}

bool nca_build(ByteBuf *out, NcaContentType type, uint64_t programId, const NcaSection *sections,
               int count, const uint8_t headerKey[32]) {
    if (count < 1 || count > 4) { return false; }
    uint8_t header[NCA_HEADER_SIZE];
    memset(header, 0, sizeof(header));
    size_t base = out->size;
    bytebuf_append(out, NULL, NCA_HEADER_SIZE);

    for (int i = 0; i < count; i++) {
        uint8_t *fs = header + 0x400 + 0x200 * i;
        put_le16(fs, 2); // FS header version
        fs[0x4] = 1;     // encryption: none
        ByteBuf body = { 0 };
        bool ok = sections[i].kind == NCA_SECTION_PFS0
            ? section_pfs0(&body, fs, sections[i].image, sections[i].size)
            : section_romfs(&body, fs, sections[i].image, sections[i].size);
        if (!ok) { bytebuf_free(&body); out->failed = true; return false; }
        size_t rem = (out->size - base) % NCA_MEDIA_SIZE; // sections start on a media unit
        if (rem) { bytebuf_append(out, NULL, NCA_MEDIA_SIZE - rem); }
        size_t start = out->size - base;
        bytebuf_append(out, body.data, body.size);
        bytebuf_free(&body);
        size_t end = out->size - base;
        uint8_t *entry = header + 0x240 + 0x10 * i;
        put_le32(entry, (uint32_t)(start / NCA_MEDIA_SIZE));
        put_le32(entry + 4, (uint32_t)(end / NCA_MEDIA_SIZE));
        put_le32(entry + 8, 1); // as in Nintendo's content
        sha256(fs, 0x200, header + 0x280 + 0x20 * i);
    }
    if (out->failed) { return false; }

    memcpy(header + 0x200, "NCA3", 4);
    header[0x204] = 0;                  // distribution: download
    header[0x205] = (uint8_t)type;
    header[0x206] = 0;                  // key generation (old field)
    header[0x207] = 0;                  // key area encryption key: application
    put_le64(header + 0x208, out->size - base);
    put_le64(header + 0x210, programId);
    put_le32(header + 0x218, 0);        // content index
    put_le32(header + 0x21C, 0x000C1100); // SDK version field (0.12.17.0), informative only
    header[0x220] = 0;                  // key generation

    aes128_xts_nintendo(headerKey, header, NCA_HEADER_SIZE, 0, NCA_MEDIA_SIZE, 1);
    memcpy(out->data + base, header, NCA_HEADER_SIZE);
    return true;
}

bool nca_decrypt_header(uint8_t header[NCA_HEADER_SIZE], const uint8_t headerKey[32]) {
    aes128_xts_nintendo(headerKey, header, NCA_HEADER_SIZE, 0, NCA_MEDIA_SIZE, 0);
    return memcmp(header + 0x200, "NCA3", 4) == 0;
}
