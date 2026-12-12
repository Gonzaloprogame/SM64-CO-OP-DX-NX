#include "forwarder.h"

#include <stdio.h>
#include <string.h>

#include "crypto.h"
#include "hash.h"

// NcmContentType values
#define CONTENT_META    0
#define CONTENT_PROGRAM 1
#define CONTENT_CONTROL 3

static const char *const sLanguages[16] = {
    "AmericanEnglish", "BritishEnglish", "Japanese", "French", "German", "LatinAmericanSpanish",
    "Spanish", "Italian", "Dutch", "CanadianFrench", "Portuguese", "Russian", "Korean",
    "TraditionalChinese", "SimplifiedChinese", "BrazilianPortuguese",
};

static void put_str(uint8_t *dst, size_t cap, const char *s) {
    size_t n = strlen(s);
    if (n >= cap) { n = cap - 1; }
    memcpy(dst, s, n);
}

void forwarder_build_nacp(uint8_t nacp[NACP_SIZE], const char *title, const char *author,
                          const char *displayVersion, uint64_t programId) {
    memset(nacp, 0, NACP_SIZE);
    for (int i = 0; i < 16; i++) {
        put_str(nacp + 0x300 * i, 0x200, title);
        put_str(nacp + 0x300 * i + 0x200, 0x100, author);
    }
    nacp[0x3025] = 0;                 // StartupUserAccount: none (no user picker at launch)
    put_le32(nacp + 0x302C, 0xFFFF);  // SupportedLanguageFlag: all 16 languages
    nacp[0x3034] = 0;                 // Screenshot: allowed
    nacp[0x3035] = 0;                 // VideoCapture: off
    put_le64(nacp + 0x3038, programId); // PresenceGroupId
    // RatingAge: the values nacptool writes for homebrew (what other forwarders carry).
    static const uint8_t ratings[0x20] = { 0x0c, 0xff, 0xff, 0x0a, 0xff, 0x0c, 0x0c, 0x0c, 0x0c, 0x0c, 0x0d, 0x0d,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
    memcpy(nacp + 0x3040, ratings, sizeof(ratings));
    put_str(nacp + 0x3060, 0x10, displayVersion);
    put_le64(nacp + 0x3070, programId + 0x1000); // AddOnContentBaseId
    put_le64(nacp + 0x3078, programId);          // SaveDataOwnerId (no save data is declared)
    for (int i = 0; i < 8; i++) { put_le64(nacp + 0x30B0 + 8 * i, programId); } // LocalCommunicationId
    nacp[0x30F0] = 2; // LogoType: Nintendo
    nacp[0x30F1] = 0; // LogoHandling: automatic (the system removes the startup logo itself)
}

static void content_info(uint8_t out[0x18], const uint8_t id[16], uint64_t size, uint8_t type) {
    memset(out, 0, 0x18);
    memcpy(out, id, 16);
    put_le32(out + 0x10, (uint32_t)size);
    out[0x14] = (uint8_t)(size >> 32);
    out[0x15] = 0;    // attributes
    out[0x16] = type;
    out[0x17] = 0;    // id offset
}

static bool finish_nca(ForwarderPackage *pkg, int i, uint8_t type) {
    if (pkg->nca[i].failed) { return false; }
    sha256(pkg->nca[i].data, pkg->nca[i].size, pkg->hash[i]);
    memcpy(pkg->contentId[i], pkg->hash[i], 16);
    pkg->contentType[i] = type;
    return true;
}

uint64_t forwarder_npdm_program_id(const void *npdm, size_t size) {
    const uint8_t *p = npdm;
    if (size < 0x80 || memcmp(p, "META", 4) != 0) { return 0; }
    uint32_t aciOffset = get_le32(p + 0x70), aciSize = get_le32(p + 0x74);
    if (aciSize < 0x18 || aciOffset > size || size - aciOffset < aciSize) { return 0; }
    if (memcmp(p + aciOffset, "ACI0", 4) != 0) { return 0; }
    return get_le64(p + aciOffset + 0x10);
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') { return c - '0'; }
    if (c >= 'a' && c <= 'f') { return c - 'a' + 10; }
    if (c >= 'A' && c <= 'F') { return c - 'A' + 10; }
    return -1;
}

bool forwarder_parse_header_key(const char *text, uint8_t key[32]) {
    // Lines look like "header_key = 0123...": name, optional spaces, '=', optional spaces, 64 hex digits.
    for (const char *line = text; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        while (*line == ' ' || *line == '\t') { line++; }
        if (strncmp(line, "header_key", 10) != 0) { continue; }
        const char *p = line + 10;
        while (*p == ' ' || *p == '\t') { p++; }
        if (*p++ != '=') { continue; }
        while (*p == ' ' || *p == '\t') { p++; }
        int i = 0;
        for (; i < 32; i++) {
            int hi = hex_digit(p[2 * i]), lo = hi < 0 ? -1 : hex_digit(p[2 * i + 1]);
            if (hi < 0 || lo < 0) { break; }
            key[i] = (uint8_t)(hi << 4 | lo);
        }
        if (i == 32 && hex_digit(p[64]) < 0) { return true; }
    }
    return false;
}

bool forwarder_build(ForwarderPackage *pkg, const ForwarderInput *in, const uint8_t headerKey[32]) {
    memset(pkg, 0, sizeof(*pkg));
    bool ok = false;
    ByteBuf exefs = { 0 }, romfs = { 0 }, metaFs = { 0 };
    static uint8_t nacp[NACP_SIZE];

    // The program ID in the NPDM must be the entry's ID, or the console refuses to start it.
    if (forwarder_npdm_program_id(in->npdm, in->npdmSize) != in->programId) { goto done; }

    // Program: exefs with the forwarder.
    const NcaFile exefsFiles[] = { { "main", in->nso, in->nsoSize }, { "main.npdm", in->npdm, in->npdmSize } };
    if (!pfs0_build(&exefs, exefsFiles, 2)) { goto done; }
    NcaSection program = { NCA_SECTION_PFS0, exefs.data, exefs.size };
    if (!nca_build(&pkg->nca[FWD_NCA_PROGRAM], NCA_CONTENT_PROGRAM, in->programId, &program, 1, headerKey) ||
        !finish_nca(pkg, FWD_NCA_PROGRAM, CONTENT_PROGRAM)) {
        goto done;
    }

    // Control: control.nacp and the icon under every language's name.
    forwarder_build_nacp(nacp, in->title, in->author, in->displayVersion, in->programId);
    NcaFile controlFiles[17];
    char iconNames[16][40];
    controlFiles[0] = (NcaFile){ "control.nacp", nacp, NACP_SIZE };
    for (int i = 0; i < 16; i++) {
        snprintf(iconNames[i], sizeof(iconNames[i]), "icon_%s.dat", sLanguages[i]);
        controlFiles[i + 1] = (NcaFile){ iconNames[i], in->icon, in->iconSize };
    }
    if (!romfs_build(&romfs, controlFiles, 17)) { goto done; }
    NcaSection control = { NCA_SECTION_ROMFS, romfs.data, romfs.size };
    if (!nca_build(&pkg->nca[FWD_NCA_CONTROL], NCA_CONTENT_CONTROL, in->programId, &control, 1, headerKey) ||
        !finish_nca(pkg, FWD_NCA_CONTROL, CONTENT_CONTROL)) {
        goto done;
    }

    // Meta: the packaged content meta (CNMT) listing program and control.
    uint8_t cnmt[0x30 + 2 * 0x38 + 0x20];
    memset(cnmt, 0, sizeof(cnmt));
    put_le64(cnmt + 0x00, in->programId);
    put_le32(cnmt + 0x08, 0);          // version
    cnmt[0x0C] = 0x80;                 // type: application
    put_le16(cnmt + 0x0E, 0x10);       // extended header size
    put_le16(cnmt + 0x10, 2);          // content count
    put_le64(cnmt + 0x20, in->programId + 0x800); // patch ID
    const int listed[2] = { FWD_NCA_PROGRAM, FWD_NCA_CONTROL };
    for (int k = 0; k < 2; k++) {
        uint8_t *e = cnmt + 0x30 + 0x38 * k;
        int i = listed[k];
        memcpy(e, pkg->hash[i], 32);
        content_info(e + 0x20, pkg->contentId[i], pkg->nca[i].size, pkg->contentType[i]);
    }
    char cnmtName[64];
    snprintf(cnmtName, sizeof(cnmtName), "Application_%016llx.cnmt", (unsigned long long)in->programId);
    const NcaFile metaFiles[] = { { cnmtName, cnmt, sizeof(cnmt) } };
    if (!pfs0_build(&metaFs, metaFiles, 1)) { goto done; }
    NcaSection meta = { NCA_SECTION_PFS0, metaFs.data, metaFs.size };
    if (!nca_build(&pkg->nca[FWD_NCA_META], NCA_CONTENT_META, in->programId, &meta, 1, headerKey) ||
        !finish_nca(pkg, FWD_NCA_META, CONTENT_META)) {
        goto done;
    }

    // Content meta for the content database: header, application header, then the contents
    // with the meta archive first (as installers lay it out).
    uint8_t *cm = pkg->contentMeta;
    memset(cm, 0, sizeof(pkg->contentMeta));
    put_le16(cm + 0, 0x10); // extended header size
    put_le16(cm + 2, 3);    // content count
    put_le16(cm + 4, 0);    // content meta count
    put_le64(cm + 8, in->programId + 0x800);
    const int order[3] = { FWD_NCA_META, FWD_NCA_PROGRAM, FWD_NCA_CONTROL };
    for (int k = 0; k < 3; k++) {
        int i = order[k];
        content_info(cm + 0x18 + 0x18 * k, pkg->contentId[i], pkg->nca[i].size, pkg->contentType[i]);
    }
    pkg->contentMetaSize = 0x18 + 3 * 0x18;
    ok = true;

done:
    bytebuf_free(&exefs);
    bytebuf_free(&romfs);
    bytebuf_free(&metaFs);
    if (!ok) { forwarder_free(pkg); }
    return ok;
}

void forwarder_free(ForwarderPackage *pkg) {
    for (int i = 0; i < FWD_NCA_COUNT; i++) { bytebuf_free(&pkg->nca[i]); }
}

void forwarder_nca_name(const ForwarderPackage *pkg, int index, char out[48]) {
    char hex[33];
    hash_to_hex(pkg->contentId[index], 16, hex);
    snprintf(out, 48, "%s%s", hex, index == FWD_NCA_META ? ".cnmt.nca" : ".nca");
}

bool forwarder_build_nsp(const ForwarderPackage *pkg, ByteBuf *out) {
    char names[FWD_NCA_COUNT][48];
    NcaFile files[FWD_NCA_COUNT];
    for (int i = 0; i < FWD_NCA_COUNT; i++) {
        forwarder_nca_name(pkg, i, names[i]);
        files[i] = (NcaFile){ names[i], pkg->nca[i].data, pkg->nca[i].size };
    }
    return pfs0_build(out, files, FWD_NCA_COUNT);
}
