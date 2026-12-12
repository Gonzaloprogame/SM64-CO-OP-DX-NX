// HOME menu icon: see home.h.
//
// Install sequence (the same one other homebrew installers use):
//   1. build the program, control and meta NCAs (core/forwarder.c) with the player's header key;
//   2. ncm, SD card content storage: placeholder -> write -> register, for each NCA;
//   3. ncm, SD card content meta database: set the application's content meta, commit;
//   4. ns: push the application record (this makes the icon appear on the HOME menu) and drop
//      any cached name/icon for the program ID.
// ns has no libnx wrapper for PushApplicationRecord, DeleteApplicationRecord and
// InvalidateApplicationControlCache, so those three are sent directly (commands 16, 27 and 404
// of IApplicationManagerInterface).
#include "home.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <switch.h>

#include "core/crypto.h"
#include "core/forwarder.h"
#include "core/nca.h"

#define APP_ID FORWARDER_PROGRAM_ID

static const char *const sKeyFiles[] = { "/switch/prod.keys", "/prod.keys" };

// "2xxx-yyyy" as the console's error screens show it, plus the raw value.
static void format_rc(char *out, size_t size, const char *what, Result rc) {
    snprintf(out, size, "%s failed: error %04d-%04d (0x%x).", what, 2000 + R_MODULE(rc), R_DESCRIPTION(rc), rc);
}

// ------------------------------------------------------------------ ns commands without a libnx wrapper

typedef struct {
    NcmContentMetaKey key;
    u8 storageId;
    u8 padding[7];
} ContentStorageRecord;

// IApplicationManagerInterface: on [3.0.0+] it has to be requested from ns:am2 (libnx keeps
// only the getter session open; nsGetServiceSession_ApplicationManagerInterface() is an empty
// session there, and commands sent to it fail with 0xe401, invalid handle).
static Result ns_app_manager_open(Service *srv) {
    if (hosversionBefore(3, 0, 0)) {
        *srv = *nsGetServiceSession_ApplicationManagerInterface();
        return 0;
    }
    return nsGetApplicationManagerInterface(srv);
}

static void ns_app_manager_close(Service *srv) {
    if (!hosversionBefore(3, 0, 0)) { serviceClose(srv); }
}

static Result ns_push_application_record(u64 appId, const ContentStorageRecord *records, u32 count) {
    const struct {
        u8 lastModifiedEvent; // ApplicationEvent: 3 = Installed
        u8 padding[7];
        u64 applicationId;
    } in = { 3, { 0 }, appId };
    Service srv;
    Result rc = ns_app_manager_open(&srv);
    if (R_FAILED(rc)) { return rc; }
    rc = serviceDispatchIn(&srv, 16, in,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
        .buffers = { { records, count * sizeof(*records) } });
    ns_app_manager_close(&srv);
    return rc;
}

static Result ns_dispatch_u64(u32 cmd, u64 value) {
    Service srv;
    Result rc = ns_app_manager_open(&srv);
    if (R_FAILED(rc)) { return rc; }
    rc = serviceDispatchIn(&srv, cmd, value);
    ns_app_manager_close(&srv);
    return rc;
}

static Result ns_delete_application_record(u64 appId) { return ns_dispatch_u64(27, appId); }

static Result ns_invalidate_application_control_cache(u64 appId) { return ns_dispatch_u64(404, appId); }

static bool ns_has_record(u64 appId) {
    NsApplicationRecord records[32];
    for (s32 offset = 0;; ) {
        s32 count = 0;
        if (R_FAILED(nsListApplicationRecord(records, 32, offset, &count)) || count <= 0) { return false; }
        for (s32 i = 0; i < count; i++) {
            if (records[i].application_id == appId) { return true; }
        }
        offset += count;
    }
}

// ------------------------------------------------------------------ helpers

static void *read_file(const char *path, size_t maxSize, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) { return NULL; }
    void *data = NULL;
    if (fseek(f, 0, SEEK_END) == 0) {
        long n = ftell(f);
        if (n > 0 && (size_t)n <= maxSize && fseek(f, 0, SEEK_SET) == 0) {
            data = malloc((size_t)n + 1);
            if (data && fread(data, 1, (size_t)n, f) == (size_t)n) {
                ((char *)data)[n] = '\0';
                *size = (size_t)n;
            } else {
                free(data);
                data = NULL;
            }
        }
    }
    fclose(f);
    return data;
}

static NcmContentMetaKey meta_key(void) {
    NcmContentMetaKey key;
    memset(&key, 0, sizeof(key));
    key.id = APP_ID;
    key.version = 0;
    key.type = NcmContentMetaType_Application;
    key.install_type = NcmContentInstallType_Full;
    return key;
}

static bool meta_registered(void) {
    NcmContentMetaDatabase db;
    if (R_FAILED(ncmOpenContentMetaDatabase(&db, NcmStorageId_SdCard))) { return false; }
    NcmContentMetaKey key;
    bool found = R_SUCCEEDED(ncmContentMetaDatabaseGetLatestContentMetaKey(&db, &key, APP_ID));
    ncmContentMetaDatabaseClose(&db);
    return found;
}

// Decrypts the start of a few of this console's system contents with the key. Their headers
// begin with "NCA3" (or "NCA2" for very old contents) only when the key is right.
static HomeKeyStatus check_key(const uint8_t key[32]) {
    NcmContentStorage cs;
    if (R_FAILED(ncmOpenContentStorage(&cs, NcmStorageId_BuiltInSystem))) { return HOME_KEY_UNVERIFIED; }
    HomeKeyStatus status = HOME_KEY_UNVERIFIED;
    NcmContentId ids[8];
    s32 count = 0;
    if (R_SUCCEEDED(ncmContentStorageListContentId(&cs, ids, 8, &count, 0))) {
        int read = 0;
        for (s32 i = 0; i < count && read < 3; i++) {
            uint8_t header[0x400];
            if (R_FAILED(ncmContentStorageReadContentIdFile(&cs, header, sizeof(header), &ids[i], 0))) { continue; }
            read++;
            aes128_xts_nintendo(key, header, sizeof(header), 0, 0x200, 0);
            if (memcmp(header + 0x200, "NCA3", 4) == 0 || memcmp(header + 0x200, "NCA2", 4) == 0) {
                status = HOME_KEY_OK;
                break;
            }
            status = HOME_KEY_WRONG;
        }
    }
    ncmContentStorageClose(&cs);
    return status;
}

static bool with_services(Result *rc) {
    *rc = ncmInitialize();
    if (R_FAILED(*rc)) { return false; }
    *rc = nsInitialize();
    if (R_FAILED(*rc)) { ncmExit(); return false; }
    return true;
}

static void end_services(void) {
    nsExit();
    ncmExit();
}

typedef struct {
    void *nso, *npdm, *icon;
    size_t nsoSize, npdmSize, iconSize;
} Assets;

static void assets_free(Assets *a) {
    free(a->nso);
    free(a->npdm);
    free(a->icon);
    memset(a, 0, sizeof(*a));
}

static bool assets_load(Assets *a, const char *dir) {
    char path[256];
    memset(a, 0, sizeof(*a));
    snprintf(path, sizeof(path), "%s/forwarder.nso", dir);
    a->nso = read_file(path, 4 << 20, &a->nsoSize);
    snprintf(path, sizeof(path), "%s/forwarder.npdm", dir);
    a->npdm = read_file(path, 64 << 10, &a->npdmSize);
    snprintf(path, sizeof(path), "%s/icon.jpg", dir);
    a->icon = read_file(path, 0x20000, &a->iconSize); // the HOME menu takes icons up to 128 KiB
    if (a->nso && a->npdm && a->icon) { return true; }
    assets_free(a);
    return false;
}

static bool build_package(ForwarderPackage *pkg, const HomeState *h, const char *assetDir, char *msg, size_t msgSize) {
    Assets a;
    if (!assets_load(&a, assetDir)) {
        snprintf(msg, msgSize, "The HOME menu files are missing from this installer: download it again.");
        return false;
    }
    ForwarderInput in = {
        .nso = a.nso, .nsoSize = a.nsoSize, .npdm = a.npdm, .npdmSize = a.npdmSize,
        .icon = a.icon, .iconSize = a.iconSize,
        .title = "SM64 Co-op DX", .author = "sm64coopdx Switch port", .displayVersion = "1.5.1",
        .programId = APP_ID,
    };
    bool ok = forwarder_build(pkg, &in, h->headerKey);
    assets_free(&a);
    if (!ok) {
        forwarder_free(pkg);
        snprintf(msg, msgSize, "Could not build the HOME menu icon (out of memory or damaged installer files).");
    }
    return ok;
}

static bool key_usable(const HomeState *h, char *msg, size_t msgSize) {
    switch (h->key) {
        case HOME_KEY_NOT_FOUND:
            snprintf(msg, msgSize, "No keys file found. Dump your console's keys with Lockpick_RCM: it saves them "
                     "to /switch/prod.keys. The icon is built with them on this console; they are not stored anywhere else.");
            return false;
        case HOME_KEY_BAD_FILE:
            snprintf(msg, msgSize, "%s has no valid header_key line. Dump the keys again with Lockpick_RCM.", h->keyPath);
            return false;
        case HOME_KEY_WRONG:
            snprintf(msg, msgSize, "The header_key in %s is not this console's key (it does not decrypt the "
                     "system files). Dump the keys of this console again with Lockpick_RCM.", h->keyPath);
            return false;
        default:
            return true;
    }
}

// Removes the application whatever state a previous install left it in.
static Result remove_entry(void) {
    Result rc = nsDeleteApplicationCompletely(APP_ID);

    // Make sure the database entry and the contents are gone too (ns does not remove them if
    // the record is missing, e.g. after an interrupted install).
    NcmContentMetaDatabase db;
    NcmContentStorage cs;
    if (R_SUCCEEDED(ncmOpenContentMetaDatabase(&db, NcmStorageId_SdCard))) {
        NcmContentMetaKey key;
        if (R_SUCCEEDED(ncmContentMetaDatabaseGetLatestContentMetaKey(&db, &key, APP_ID))) {
            if (R_SUCCEEDED(ncmOpenContentStorage(&cs, NcmStorageId_SdCard))) {
                NcmContentInfo infos[8];
                s32 count = 0;
                if (R_SUCCEEDED(ncmContentMetaDatabaseListContentInfo(&db, &count, infos, 8, &key, 0))) {
                    for (s32 i = 0; i < count; i++) { ncmContentStorageDelete(&cs, &infos[i].content_id); }
                }
                ncmContentStorageClose(&cs);
            }
            ncmContentMetaDatabaseRemove(&db, &key);
            ncmContentMetaDatabaseCommit(&db);
        }
        ncmContentMetaDatabaseClose(&db);
    }
    ns_delete_application_record(APP_ID); // fails harmlessly when there is no record
    ns_invalidate_application_control_cache(APP_ID);

    if (meta_registered() || ns_has_record(APP_ID)) { return R_FAILED(rc) ? rc : MAKERESULT(Module_Libnx, LibnxError_IoError); }
    return 0;
}

static Result install_content(NcmContentStorage *cs, const uint8_t id[16], const ByteBuf *data) {
    NcmContentId contentId;
    memcpy(contentId.c, id, sizeof(contentId.c));
    bool has = false;
    if (R_SUCCEEDED(ncmContentStorageHas(cs, &has, &contentId)) && has) { return 0; } // same bytes already there

    NcmPlaceHolderId ph;
    Result rc = ncmContentStorageGeneratePlaceHolderId(cs, &ph);
    if (R_FAILED(rc)) { return rc; }
    rc = ncmContentStorageCreatePlaceHolder(cs, &contentId, &ph, (s64)data->size);
    if (R_FAILED(rc)) { return rc; }
    for (size_t off = 0; off < data->size && R_SUCCEEDED(rc); off += 0x100000) {
        size_t n = data->size - off < 0x100000 ? data->size - off : 0x100000;
        rc = ncmContentStorageWritePlaceHolder(cs, &ph, off, data->data + off, n);
    }
    if (R_SUCCEEDED(rc)) { rc = ncmContentStorageRegister(cs, &contentId, &ph); }
    if (R_FAILED(rc)) { ncmContentStorageDeletePlaceHolder(cs, &ph); }
    return rc;
}

// ------------------------------------------------------------------ public

void home_scan(HomeState *h, const char *assetDir) {
    memset(h, 0, sizeof(*h));
    Assets a;
    h->assetsOk = assets_load(&a, assetDir);
    assets_free(&a);

    h->key = HOME_KEY_NOT_FOUND;
    for (size_t i = 0; i < sizeof(sKeyFiles) / sizeof(*sKeyFiles); i++) {
        size_t size = 0;
        char *text = read_file(sKeyFiles[i], 1 << 20, &size);
        if (!text) { continue; }
        snprintf(h->keyPath, sizeof(h->keyPath), "%s", sKeyFiles[i]);
        h->key = forwarder_parse_header_key(text, h->headerKey) ? HOME_KEY_UNVERIFIED : HOME_KEY_BAD_FILE;
        free(text);
        if (h->key == HOME_KEY_UNVERIFIED) { break; }
    }

    Result rc;
    if (!with_services(&rc)) { return; }
    if (h->key == HOME_KEY_UNVERIFIED) { h->key = check_key(h->headerKey); }
    h->installed = meta_registered() || ns_has_record(APP_ID);
    end_services();
}

bool home_install(HomeState *h, const char *assetDir, char *msg, size_t msgSize) {
    if (!key_usable(h, msg, msgSize)) { return false; }
    ForwarderPackage pkg;
    if (!build_package(&pkg, h, assetDir, msg, msgSize)) { return false; }

    Result rc;
    bool ok = false;
    if (!with_services(&rc)) {
        format_rc(msg, msgSize, "Opening the system's install services", rc);
        forwarder_free(&pkg);
        return false;
    }
    NcmContentStorage cs;
    NcmContentMetaDatabase db;
    bool csOpen = false, dbOpen = false;

    if ((meta_registered() || ns_has_record(APP_ID)) && R_FAILED(rc = remove_entry())) {
        format_rc(msg, msgSize, "Removing the previous HOME menu icon", rc);
        goto done;
    }
    if (R_FAILED(rc = ncmOpenContentStorage(&cs, NcmStorageId_SdCard))) {
        format_rc(msg, msgSize, "Opening the SD card's content storage", rc);
        goto done;
    }
    csOpen = true;
    for (int i = 0; i < FWD_NCA_COUNT; i++) {
        if (R_FAILED(rc = install_content(&cs, pkg.contentId[i], &pkg.nca[i]))) {
            format_rc(msg, msgSize, "Writing the icon's files to the SD card", rc);
            goto rollback;
        }
    }
    if (R_FAILED(rc = ncmOpenContentMetaDatabase(&db, NcmStorageId_SdCard))) {
        format_rc(msg, msgSize, "Opening the SD card's content database", rc);
        goto rollback;
    }
    dbOpen = true;
    NcmContentMetaKey key = meta_key();
    if (R_FAILED(rc = ncmContentMetaDatabaseSet(&db, &key, pkg.contentMeta, pkg.contentMetaSize)) ||
        R_FAILED(rc = ncmContentMetaDatabaseCommit(&db))) {
        format_rc(msg, msgSize, "Registering the icon in the content database", rc);
        goto rollback;
    }
    ContentStorageRecord record;
    memset(&record, 0, sizeof(record));
    record.key = key;
    record.storageId = NcmStorageId_SdCard;
    if (R_FAILED(rc = ns_push_application_record(APP_ID, &record, 1))) {
        format_rc(msg, msgSize, "Adding the icon to the HOME menu", rc);
        goto rollback;
    }
    ns_invalidate_application_control_cache(APP_ID); // show the new name and icon right away
    snprintf(msg, msgSize, "The sm64coopdx icon is on the HOME menu. It opens the game with the full memory of the "
             "console (no need to hold R over a game).\n\nIf the icon shows an error when opened, this console does "
             "not accept unsigned content: it needs signature patches, like any forwarder.");
    ok = true;
    goto done;

rollback:
    if (dbOpen) { ncmContentMetaDatabaseClose(&db); dbOpen = false; }
    if (csOpen) { ncmContentStorageClose(&cs); csOpen = false; }
    remove_entry();
done:
    if (dbOpen) { ncmContentMetaDatabaseClose(&db); }
    if (csOpen) { ncmContentStorageClose(&cs); }
    h->installed = meta_registered() || ns_has_record(APP_ID);
    end_services();
    forwarder_free(&pkg);
    return ok;
}

bool home_uninstall(HomeState *h, char *msg, size_t msgSize) {
    Result rc;
    if (!with_services(&rc)) {
        format_rc(msg, msgSize, "Opening the system's install services", rc);
        return false;
    }
    rc = remove_entry();
    h->installed = meta_registered() || ns_has_record(APP_ID);
    end_services();
    if (R_FAILED(rc)) {
        format_rc(msg, msgSize, "Removing the HOME menu icon", rc);
        return false;
    }
    snprintf(msg, msgSize, "The sm64coopdx icon was removed from the HOME menu.");
    return true;
}

bool home_export_nsp(HomeState *h, const char *assetDir, const char *path, char *msg, size_t msgSize) {
    if (!key_usable(h, msg, msgSize)) { return false; }
    ForwarderPackage pkg;
    if (!build_package(&pkg, h, assetDir, msg, msgSize)) { return false; }
    ByteBuf nsp = { 0 };
    bool ok = forwarder_build_nsp(&pkg, &nsp);
    forwarder_free(&pkg);
    if (!ok) {
        snprintf(msg, msgSize, "Out of memory.");
        bytebuf_free(&nsp);
        return false;
    }
    FILE *f = fopen(path, "wb");
    ok = f && fwrite(nsp.data, 1, nsp.size, f) == nsp.size;
    if (f && fclose(f) != 0) { ok = false; }
    if (!ok) { remove(path); }
    snprintf(msg, msgSize, ok ? "Saved %s (%u KB). It can be installed with any NSP installer; it only works on this "
             "console (it is built with this console's key)." : "Could not write %s (SD card full or read-only?).",
             path, (unsigned)(nsp.size / 1024));
    bytebuf_free(&nsp);
    return ok;
}

const char *home_key_status_text(const HomeState *h) {
    static char text[128];
    switch (h->key) {
        case HOME_KEY_NOT_FOUND:  return "Not found (/switch/prod.keys)";
        case HOME_KEY_BAD_FILE:   snprintf(text, sizeof(text), "%s: no valid header_key", h->keyPath); break;
        case HOME_KEY_WRONG:      snprintf(text, sizeof(text), "%s: not this console's keys", h->keyPath); break;
        case HOME_KEY_UNVERIFIED: snprintf(text, sizeof(text), "%s (could not be checked)", h->keyPath); break;
        case HOME_KEY_OK:         snprintf(text, sizeof(text), "%s (checked)", h->keyPath); break;
    }
    return text;
}
