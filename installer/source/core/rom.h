#ifndef INSTALLER_ROM_H
#define INSTALLER_ROM_H

// Detection and normalisation of the user's Super Mario 64 ROM dump.
// sm64coopdx only accepts the USA release in big-endian (.z64) byte order and checks it
// by MD5; dumps in .v64 (byte-swapped) or .n64 (little-endian) order are converted.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SM64_US_ROM_MD5  "20b854b239203baf6c961b850a4a51a2"
#define SM64_ROM_SIZE    (8 * 1024 * 1024)
#define ROM_PATH_MAX     768

typedef enum {
    ROM_FORMAT_UNKNOWN = 0,
    ROM_FORMAT_Z64, // big endian (native)          80 37 12 40
    ROM_FORMAT_V64, // 16-bit byte swapped          37 80 40 12
    ROM_FORMAT_N64, // 32-bit little endian         40 12 37 80
} RomFormat;

typedef enum {
    ROM_OK = 0,
    ROM_UNREADABLE,  // cannot open/read the file
    ROM_NOT_N64,     // not an N64 ROM image
    ROM_WRONG_SIZE,  // N64 ROM but not 8 MiB: modified or another game
    ROM_WRONG_GAME,  // right size, wrong checksum: other region/revision or modified
} RomStatus;

typedef struct {
    char path[ROM_PATH_MAX];
    RomFormat format;
    RomStatus status;
    int64_t size;
    char md5[33];      // MD5 of the data in .z64 order
    char title[21];    // internal name from the header, trimmed
    char regionCode;   // header byte 0x3E: 'E' USA, 'J' Japan, 'P' Europe, ...
} RomInfo;

RomFormat rom_detect_format(const uint8_t header[4]);
// Converts `len` bytes (a multiple of 4) to .z64 order in place.
void rom_to_z64(uint8_t *data, size_t len, RomFormat format);
const char *rom_format_name(RomFormat format);
// Human readable explanation of a non-OK status, in English.
const char *rom_status_message(const RomInfo *info);

// Reads the whole file and fills `out`. `expectedMd5` is the MD5 of the accepted ROM.
RomStatus rom_inspect(const char *path, const char *expectedMd5, RomInfo *out);

// Looks for *.z64 / *.v64 / *.n64 files directly inside each directory in `dirs`.
// Every N64 ROM found is inspected and stored (valid ones first). Returns the count.
int rom_scan(const char *const *dirs, int dirCount, const char *expectedMd5, RomInfo *out, int maxOut);

#endif
