#ifndef INSTALLER_FORWARDER_H
#define INSTALLER_FORWARDER_H

// The HOME menu entry for sm64coopdx: an application whose program (the forwarder, built from
// port/forwarder) opens /switch/sm64coopdx/sm64coopdx.nro. This module builds its three
// content archives (program, control = name and icon, meta) with the console's header key,
// the content meta record that the console's content database needs, and optionally an NSP
// file with all of it. Portable C (tested on a PC); installing is done in source/home.c (console only).

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "nca.h"

// Fixed program ID of the entry: 0x05 prefix (outside Nintendo's 0x01 range) + 44 bits of
// SHA-256("sm64coopdx Switch port HOME menu forwarder"). Must match port/forwarder/forwarder.json.
#define FORWARDER_PROGRAM_ID 0x050B81EEA266B000ull

#define NACP_SIZE 0x4000

enum { FWD_NCA_PROGRAM, FWD_NCA_CONTROL, FWD_NCA_META, FWD_NCA_COUNT };

typedef struct {
    const void *nso;  size_t nsoSize;  // exefs "main" (port/forwarder/forwarder.nso)
    const void *npdm; size_t npdmSize; // exefs "main.npdm"
    const void *icon; size_t iconSize; // 256x256 baseline JPEG
    const char *title;                 // shown on the HOME menu
    const char *author;
    const char *displayVersion;
    uint64_t programId;
} ForwarderInput;

typedef struct {
    ByteBuf nca[FWD_NCA_COUNT];
    uint8_t hash[FWD_NCA_COUNT][32];      // SHA-256 of each NCA
    uint8_t contentId[FWD_NCA_COUNT][16]; // its first 16 bytes
    uint8_t contentType[FWD_NCA_COUNT];   // NcmContentType: Program 1, Control 3, Meta 0
    uint8_t contentMeta[0x60];            // ncm ContentMeta: header, application header, 3 contents
    size_t contentMetaSize;
} ForwarderPackage;

// Control data (control.nacp): name/author in all 16 languages, no save data, no user
// account selection at launch, no screenshots/video restrictions beyond the defaults.
void forwarder_build_nacp(uint8_t nacp[NACP_SIZE], const char *title, const char *author,
                          const char *displayVersion, uint64_t programId);

// Program ID in an NPDM's ACI0 section (0 if the data is not an NPDM).
uint64_t forwarder_npdm_program_id(const void *npdm, size_t size);

// Finds "header_key = <64 hex digits>" in the text of a keys file (prod.keys, as written by
// Lockpick_RCM). Fails if the line is missing or malformed.
bool forwarder_parse_header_key(const char *text, uint8_t key[32]);

// Builds the three NCAs. Fails if the NPDM's program ID is not `in->programId`.
bool forwarder_build(ForwarderPackage *pkg, const ForwarderInput *in, const uint8_t headerKey[32]);
void forwarder_free(ForwarderPackage *pkg);

// "<content id>.nca" (".cnmt.nca" for the meta) as the NSP and the content storage name them.
void forwarder_nca_name(const ForwarderPackage *pkg, int index, char out[48]);

// The whole package as an NSP (PFS0 of the three NCAs), for installing with another tool.
bool forwarder_build_nsp(const ForwarderPackage *pkg, ByteBuf *out);

#endif
