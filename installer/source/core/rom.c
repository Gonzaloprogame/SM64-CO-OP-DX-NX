#include "rom.h"
#include "fsutil.h"
#include "hash.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

RomFormat rom_detect_format(const uint8_t h[4]) {
    if (h[0] == 0x80 && h[1] == 0x37 && h[2] == 0x12 && h[3] == 0x40) { return ROM_FORMAT_Z64; }
    if (h[0] == 0x37 && h[1] == 0x80 && h[2] == 0x40 && h[3] == 0x12) { return ROM_FORMAT_V64; }
    if (h[0] == 0x40 && h[1] == 0x12 && h[2] == 0x37 && h[3] == 0x80) { return ROM_FORMAT_N64; }
    return ROM_FORMAT_UNKNOWN;
}

void rom_to_z64(uint8_t *d, size_t len, RomFormat format) {
    if (format == ROM_FORMAT_V64) {
        for (size_t i = 0; i + 1 < len; i += 2) {
            uint8_t t = d[i]; d[i] = d[i + 1]; d[i + 1] = t;
        }
    } else if (format == ROM_FORMAT_N64) {
        for (size_t i = 0; i + 3 < len; i += 4) {
            uint8_t a = d[i], b = d[i + 1];
            d[i] = d[i + 3]; d[i + 1] = d[i + 2]; d[i + 2] = b; d[i + 3] = a;
        }
    }
}

const char *rom_format_name(RomFormat format) {
    switch (format) {
        case ROM_FORMAT_Z64: return ".z64 (big endian)";
        case ROM_FORMAT_V64: return ".v64 (byte swapped)";
        case ROM_FORMAT_N64: return ".n64 (little endian)";
        default:             return "unknown";
    }
}

static const char *region_name(char code) {
    switch (code) {
        case 'E': return "USA";
        case 'J': return "Japan";
        case 'P': return "Europe";
        case 'U': return "Australia";
        default:  return NULL;
    }
}

const char *rom_status_message(const RomInfo *info) {
    static char msg[256];
    switch (info->status) {
        case ROM_OK:
            return "Valid Super Mario 64 (USA) ROM.";
        case ROM_UNREADABLE:
            return "The file could not be read from the SD card.";
        case ROM_NOT_N64:
            return "Not a Nintendo 64 ROM image.";
        case ROM_WRONG_SIZE:
            snprintf(msg, sizeof(msg), "N64 ROM \"%s\", but not an unmodified 8 MB Super Mario 64 dump.",
                     info->title);
            return msg;
        case ROM_WRONG_GAME: {
            const char *region = region_name(info->regionCode);
            if (!strncmp(info->title, "SUPER MARIO 64", 14) && region && info->regionCode != 'E') {
                snprintf(msg, sizeof(msg), "Super Mario 64 (%s): only the USA version is supported.", region);
            } else {
                snprintf(msg, sizeof(msg), "\"%s\" is not an unmodified Super Mario 64 (USA) ROM (checksum mismatch).",
                         info->title);
            }
            return msg;
        }
    }
    return "Unknown error.";
}

RomStatus rom_inspect(const char *path, const char *expectedMd5, RomInfo *out) {
    memset(out, 0, sizeof(*out));
    snprintf(out->path, sizeof(out->path), "%s", path);
    out->size = fs_file_size(path);

    FILE *f = fopen(path, "rb");
    if (!f || out->size < 0x40) {
        if (f) { fclose(f); }
        return out->status = (out->size >= 0 && out->size < 0x40) ? ROM_NOT_N64 : ROM_UNREADABLE;
    }

    static uint8_t buf[256 * 1024];
    size_t n = fread(buf, 1, sizeof(buf), f);
    if (n < 0x40) { fclose(f); return out->status = ROM_NOT_N64; }

    out->format = rom_detect_format(buf);
    if (out->format == ROM_FORMAT_UNKNOWN) { fclose(f); return out->status = ROM_NOT_N64; }

    // Header fields (after normalising the first chunk).
    uint8_t header[0x40];
    memcpy(header, buf, sizeof(header));
    rom_to_z64(header, sizeof(header), out->format);
    memcpy(out->title, header + 0x20, 20);
    out->title[20] = '\0';
    for (int i = 19; i >= 0 && (out->title[i] == ' ' || out->title[i] == '\0'); i--) { out->title[i] = '\0'; }
    for (int i = 0; out->title[i]; i++) {
        if ((unsigned char)out->title[i] < 0x20 || (unsigned char)out->title[i] > 0x7e) { out->title[i] = '?'; }
    }
    out->regionCode = (char)header[0x3E];

    if (out->size != SM64_ROM_SIZE) { fclose(f); return out->status = ROM_WRONG_SIZE; }

    Md5 ctx;
    md5_init(&ctx);
    do {
        size_t aligned = n & ~(size_t)3;
        rom_to_z64(buf, aligned, out->format);
        md5_update(&ctx, buf, n);
    } while ((n = fread(buf, 1, sizeof(buf), f)) > 0);
    bool readError = ferror(f);
    fclose(f);
    if (readError) { return out->status = ROM_UNREADABLE; }

    uint8_t digest[MD5_DIGEST_SIZE];
    md5_final(&ctx, digest);
    hash_to_hex(digest, MD5_DIGEST_SIZE, out->md5);

    return out->status = (strcmp(out->md5, expectedMd5) == 0) ? ROM_OK : ROM_WRONG_GAME;
}

static int compare_roms(const void *a, const void *b) {
    const RomInfo *ra = a, *rb = b;
    if ((ra->status == ROM_OK) != (rb->status == ROM_OK)) { return ra->status == ROM_OK ? -1 : 1; }
    return strcmp(ra->path, rb->path);
}

int rom_scan(const char *const *dirs, int dirCount, const char *expectedMd5, RomInfo *out, int maxOut) {
    int count = 0;
    for (int d = 0; d < dirCount && count < maxOut; d++) {
        DIR *dir = opendir(dirs[d]);
        if (!dir) { continue; }
        struct dirent *e;
        while ((e = readdir(dir)) != NULL && count < maxOut) {
            const char *name = e->d_name;
            if (!fs_has_suffix(name, ".z64") && !fs_has_suffix(name, ".v64") && !fs_has_suffix(name, ".n64")) {
                continue;
            }
            char path[ROM_PATH_MAX];
            fs_join(path, sizeof(path), dirs[d], name);

            // The same file can be reachable through two scanned paths: skip duplicates.
            bool dup = false;
            for (int i = 0; i < count; i++) { if (!strcmp(out[i].path, path)) { dup = true; } }
            if (dup || fs_is_dir(path)) { continue; }

            rom_inspect(path, expectedMd5, &out[count]);
            if (out[count].status != ROM_NOT_N64) { count++; }
        }
        closedir(dir);
    }
    qsort(out, (size_t)count, sizeof(RomInfo), compare_roms);
    return count;
}
