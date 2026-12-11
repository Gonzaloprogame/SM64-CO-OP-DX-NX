#include "installer.h"

#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MB (1024LL * 1024LL)
// Room kept free on top of the payload so the console and the game can still write.
#define SPACE_MARGIN (16 * MB)

// Shipped by the port; removed by an uninstall when no install manifest exists.
static const char *const sKnownGameItems[] = { "sm64coopdx.nro", "lang", "mods", "palettes", "dynos" };

static uint8_t sBuffer[512 * 1024];

void install_paths_init(InstallPaths *p, const char *payloadDir, const char *gameDir) {
    snprintf(p->payloadDir, sizeof(p->payloadDir), "%s", payloadDir);
    snprintf(p->gameDir, sizeof(p->gameDir), "%s", gameDir);
    fs_join(p->userDir, sizeof(p->userDir), gameDir, "user");
}

void install_paths_payload_manifest(const InstallPaths *p, char *out, size_t size) {
    fs_join(out, size, p->payloadDir, "manifest.txt");
}

void install_paths_installed_manifest(const InstallPaths *p, char *out, size_t size) {
    fs_join(out, size, p->gameDir, INSTALLED_MANIFEST_NAME);
}

void install_paths_installed_rom(const InstallPaths *p, char *out, size_t size) {
    fs_join(out, size, p->userDir, INSTALLED_ROM_NAME);
}

bool installer_rom_installed(const InstallPaths *p, const char *expectedRomMd5) {
    char path[FS_PATH_MAX];
    install_paths_installed_rom(p, path, sizeof(path));
    RomInfo info;
    return rom_inspect(path, expectedRomMd5, &info) == ROM_OK && info.format == ROM_FORMAT_Z64;
}

static bool manifest_copy(Manifest *dst, const Manifest *src) {
    manifest_init(dst);
    if (!src) { return true; }
    snprintf(dst->gameVersion, sizeof(dst->gameVersion), "%s", src->gameVersion);
    snprintf(dst->portVersion, sizeof(dst->portVersion), "%s", src->portVersion);
    for (int i = 0; i < src->count; i++) {
        if (!manifest_add(dst, src->entries[i].sha1, src->entries[i].size, src->entries[i].path)) { return false; }
    }
    return true;
}

static void close_files(Task *t) {
    if (t->in) { fclose(t->in); t->in = NULL; }
    if (t->out) { fclose(t->out); t->out = NULL; }
}

static TaskResult fail(Task *t, const char *fmt, const char *arg) {
    close_files(t);
    if (t->tmpPath[0]) { unlink(t->tmpPath); t->tmpPath[0] = '\0'; }
    snprintf(t->error, sizeof(t->error), fmt, arg);
    return TASK_FAILED;
}

static void task_reset(Task *t) {
    memset(t, 0, sizeof(*t));
    manifest_init(&t->payload);
    manifest_init(&t->installed);
}

bool task_start_install(Task *t, const InstallPaths *paths, const Manifest *payload,
                        const Manifest *installed, const RomInfo *rom, const char *expectedRomMd5) {
    task_reset(t);
    t->kind = TASK_KIND_INSTALL;
    t->paths = *paths;
    if (!manifest_copy(&t->payload, payload) || !manifest_copy(&t->installed, installed)) { return false; }
    t->hasInstalled = (installed != NULL && installed->count > 0);
    snprintf(t->expectedRomMd5, sizeof(t->expectedRomMd5), "%s", expectedRomMd5);
    if (rom && rom->status == ROM_OK) {
        t->rom = *rom;
        t->installRom = true;
    }
    // Every byte is written once and read back once.
    t->bytesTotal = t->payload.totalSize * 2 + (t->installRom ? (int64_t)SM64_ROM_SIZE * 2 : 0);
    if (t->bytesTotal == 0) { t->bytesTotal = 1; }
    t->phase = PHASE_CHECK_SPACE;
    snprintf(t->status, sizeof(t->status), "Checking the SD card...");
    return true;
}

bool task_start_uninstall(Task *t, const InstallPaths *paths, const Manifest *installed, bool removeUserData) {
    task_reset(t);
    t->kind = TASK_KIND_UNINSTALL;
    t->paths = *paths;
    if (!manifest_copy(&t->installed, installed)) { return false; }
    t->hasInstalled = (installed != NULL && installed->count > 0);
    t->removeUserData = removeUserData;
    t->bytesTotal = t->hasInstalled ? t->installed.count : (int64_t)(sizeof(sKnownGameItems) / sizeof(*sKnownGameItems));
    t->bytesTotal += removeUserData ? 1 : 0;
    if (t->bytesTotal == 0) { t->bytesTotal = 1; }
    t->phase = PHASE_DELETE_FILES;
    snprintf(t->status, sizeof(t->status), "Removing game files...");
    return true;
}

float task_progress(const Task *t) {
    if (t->phase == PHASE_FINISHED) { return 1.0f; }
    float p = (float)t->bytesDone / (float)t->bytesTotal;
    return p < 0.f ? 0.f : (p > 1.f ? 1.f : p);
}

void task_free(Task *t) {
    close_files(t);
    manifest_free(&t->payload);
    manifest_free(&t->installed);
}

// Removes every empty directory below `dir` (and `dir` itself when empty), skipping `keep`.
static void prune_empty_dirs(const char *dir, const char *keep) {
    if (keep && !strcmp(dir, keep)) { return; }
    DIR *d = opendir(dir);
    if (!d) { return; }
    struct dirent *e;
    char child[FS_PATH_MAX];
    while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) { continue; }
        fs_join(child, sizeof(child), dir, e->d_name);
        if (fs_is_dir(child)) { prune_empty_dirs(child, keep); }
    }
    closedir(d);
    rmdir(dir); // fails harmlessly when not empty
}

// "<dst>.tmp", or false when the result would not fit (never use a truncated path).
static bool tmp_path_for(char *out, size_t size, const char *dst) {
    int n = snprintf(out, size, "%s.tmp", dst);
    return n > 0 && (size_t)n < size;
}

static bool replace_file(const char *tmp, const char *dst) {
    // FAT/exFAT renames do not overwrite: remove the old file first.
    if (fs_exists(dst) && unlink(dst) != 0) { return false; }
    return rename(tmp, dst) == 0;
}

// ----------------------------------------------------------------------------- install

static TaskResult step_check_space(Task *t) {
    if (!fs_mkdir_p(t->paths.gameDir) || !fs_mkdir_p(t->paths.userDir)) {
        return fail(t, "Cannot create the folder %s on the SD card.", t->paths.gameDir);
    }
    int64_t needed = t->payload.totalSize + (t->installRom ? SM64_ROM_SIZE : 0) + SPACE_MARGIN;
    int64_t freeBytes = fs_free_space(t->paths.gameDir);
    if (freeBytes >= 0 && freeBytes < needed) {
        char amounts[96];
        snprintf(amounts, sizeof(amounts), "%lld MB needed, %lld MB free",
                 (long long)(needed / MB), (long long)(freeBytes / MB));
        return fail(t, "Not enough free space on the SD card (%s).", amounts);
    }
    t->phase = PHASE_REMOVE_OBSOLETE;
    return TASK_RUNNING;
}

static TaskResult step_remove_obsolete(Task *t) {
    // Files of the previous version that the new one no longer ships.
    if (t->hasInstalled) {
        snprintf(t->status, sizeof(t->status), "Removing files from the previous version...");
        for (int i = 0; i < t->installed.count; i++) {
            const char *rel = t->installed.entries[i].path;
            if (manifest_find(&t->payload, rel) || !manifest_path_is_safe(rel)) { continue; }
            char path[FS_PATH_MAX];
            fs_join(path, sizeof(path), t->paths.gameDir, rel);
            unlink(path);
            char *sep = strrchr(path, '/');
            if (sep) { *sep = '\0'; fs_remove_empty_dirs(path, t->paths.gameDir); }
        }
    }
    t->phase = PHASE_COPY;
    t->index = 0;
    return TASK_RUNNING;
}

static TaskResult step_copy(Task *t, size_t budget) {
    if (t->index >= t->payload.count) {
        t->phase = PHASE_ROM_COPY;
        return TASK_RUNNING;
    }
    const ManifestEntry *e = &t->payload.entries[t->index];

    if (!t->in) {
        char src[FS_PATH_MAX], files[FS_PATH_MAX];
        fs_join(files, sizeof(files), t->paths.payloadDir, "files");
        fs_join(src, sizeof(src), files, e->path);
        fs_join(t->dstPath, sizeof(t->dstPath), t->paths.gameDir, e->path);
        if (!tmp_path_for(t->tmpPath, sizeof(t->tmpPath), t->dstPath)) {
            return fail(t, "Path too long: %s", e->path);
        }
        snprintf(t->status, sizeof(t->status), "Copying %s", e->path);

        t->in = fopen(src, "rb");
        if (!t->in) { return fail(t, "The installer is damaged: %s is missing. Download it again.", e->path); }
        if (!fs_mkdir_parents(t->dstPath)) { return fail(t, "Cannot create the folder for %s.", e->path); }
        t->out = fopen(t->tmpPath, "wb");
        if (!t->out) { return fail(t, "Cannot write %s: is the SD card read-only or full?", t->dstPath); }
    }

    size_t done = 0;
    while (done < budget) {
        size_t n = fread(sBuffer, 1, sizeof(sBuffer), t->in);
        if (n == 0) { break; }
        if (fwrite(sBuffer, 1, n, t->out) != n) {
            return fail(t, "Write error on %s: the SD card may be full or damaged.", e->path);
        }
        done += n;
        t->bytesDone += (int64_t)n;
    }

    if (feof(t->in)) {
        bool readError = ferror(t->in);
        fclose(t->in);
        t->in = NULL;
        int closeResult = fclose(t->out);
        t->out = NULL;
        if (readError) { return fail(t, "Read error in the installer data (%s). Download the installer again.", e->path); }
        if (closeResult != 0) { return fail(t, "Write error on %s: the SD card may be full or damaged.", e->path); }
        t->phase = PHASE_VERIFY;
    } else if (ferror(t->in)) {
        return fail(t, "Read error in the installer data (%s). Download the installer again.", e->path);
    }
    return TASK_RUNNING;
}

static TaskResult step_verify(Task *t, size_t budget) {
    const ManifestEntry *e = &t->payload.entries[t->index];
    if (!t->in) {
        snprintf(t->status, sizeof(t->status), "Verifying %s", e->path);
        t->in = fopen(t->tmpPath, "rb");
        if (!t->in) { return fail(t, "Cannot read back %s for verification.", e->path); }
        sha1_init(&t->sha1);
    }

    size_t done = 0;
    while (done < budget) {
        size_t n = fread(sBuffer, 1, sizeof(sBuffer), t->in);
        if (n == 0) { break; }
        sha1_update(&t->sha1, sBuffer, n);
        done += n;
        t->bytesDone += (int64_t)n;
    }
    if (!feof(t->in)) {
        if (ferror(t->in)) { return fail(t, "Read error while verifying %s.", e->path); }
        return TASK_RUNNING;
    }

    fclose(t->in);
    t->in = NULL;
    uint8_t digest[SHA1_DIGEST_SIZE];
    char hex[41];
    sha1_final(&t->sha1, digest);
    hash_to_hex(digest, SHA1_DIGEST_SIZE, hex);
    if (strcmp(hex, e->sha1) != 0 || fs_file_size(t->tmpPath) != e->size) {
        return fail(t, "Integrity check failed for %s: the SD card may be damaged. Try again.", e->path);
    }
    if (!replace_file(t->tmpPath, t->dstPath)) {
        return fail(t, "Cannot replace %s (is the game still open?).", e->path);
    }
    t->tmpPath[0] = '\0';
    t->index++;
    t->phase = PHASE_COPY;
    return TASK_RUNNING;
}

static TaskResult step_rom_copy(Task *t, size_t budget) {
    if (!t->installRom) {
        t->phase = PHASE_WRITE_MANIFEST;
        return TASK_RUNNING;
    }
    if (!t->in) {
        install_paths_installed_rom(&t->paths, t->dstPath, sizeof(t->dstPath));
        if (!strcmp(t->rom.path, t->dstPath) && t->rom.format == ROM_FORMAT_Z64) {
            // Already the installed copy.
            t->bytesDone += (int64_t)SM64_ROM_SIZE * 2;
            t->phase = PHASE_WRITE_MANIFEST;
            return TASK_RUNNING;
        }
        if (!tmp_path_for(t->tmpPath, sizeof(t->tmpPath), t->dstPath)) {
            return fail(t, "Path too long: %s", t->dstPath);
        }
        snprintf(t->status, sizeof(t->status), "Copying your ROM (%s)", rom_format_name(t->rom.format));
        t->in = fopen(t->rom.path, "rb");
        if (!t->in) { return fail(t, "Cannot open the ROM %s.", t->rom.path); }
        t->out = fopen(t->tmpPath, "wb");
        if (!t->out) { return fail(t, "Cannot write %s.", t->tmpPath); }
    }

    size_t done = 0;
    while (done < budget) {
        // sBuffer is a multiple of 4 bytes, so conversions never split a word.
        size_t n = fread(sBuffer, 1, sizeof(sBuffer), t->in);
        if (n == 0) { break; }
        rom_to_z64(sBuffer, n & ~(size_t)3, t->rom.format);
        if (fwrite(sBuffer, 1, n, t->out) != n) { return fail(t, "Write error while copying the ROM.%s", ""); }
        done += n;
        t->bytesDone += (int64_t)n;
    }
    if (feof(t->in)) {
        fclose(t->in);
        t->in = NULL;
        int closeResult = fclose(t->out);
        t->out = NULL;
        if (closeResult != 0) { return fail(t, "Write error while copying the ROM.%s", ""); }
        t->phase = PHASE_ROM_VERIFY;
    } else if (ferror(t->in)) {
        return fail(t, "Read error on the ROM %s.", t->rom.path);
    }
    return TASK_RUNNING;
}

static TaskResult step_rom_verify(Task *t) {
    snprintf(t->status, sizeof(t->status), "Verifying the ROM copy");
    RomInfo check;
    rom_inspect(t->tmpPath, t->expectedRomMd5, &check);
    if (check.status != ROM_OK || check.format != ROM_FORMAT_Z64) {
        return fail(t, "The ROM copy failed verification: the SD card may be damaged.%s", "");
    }
    t->bytesDone += SM64_ROM_SIZE;
    if (!replace_file(t->tmpPath, t->dstPath)) { return fail(t, "Cannot write %s.", t->dstPath); }
    t->tmpPath[0] = '\0';
    t->phase = PHASE_WRITE_MANIFEST;
    return TASK_RUNNING;
}

static TaskResult step_write_manifest(Task *t) {
    char path[FS_PATH_MAX], tmp[FS_PATH_MAX];
    install_paths_installed_manifest(&t->paths, path, sizeof(path));
    if (!tmp_path_for(tmp, sizeof(tmp), path)) { return fail(t, "Path too long: %s", path); }
    if (!manifest_save(&t->payload, tmp) || !replace_file(tmp, path)) {
        unlink(tmp);
        return fail(t, "Cannot write the install record %s.", path);
    }
    snprintf(t->status, sizeof(t->status), "Done");
    t->phase = PHASE_FINISHED;
    return TASK_DONE;
}

// ----------------------------------------------------------------------------- uninstall

static TaskResult step_delete_files(Task *t) {
    char path[FS_PATH_MAX];
    if (t->hasInstalled) {
        for (int n = 0; n < 64 && t->index < t->installed.count; n++, t->index++) {
            const char *rel = t->installed.entries[t->index].path;
            snprintf(t->status, sizeof(t->status), "Removing %s", rel);
            if (manifest_path_is_safe(rel)) {
                fs_join(path, sizeof(path), t->paths.gameDir, rel);
                unlink(path);
            }
            t->bytesDone++;
        }
        if (t->index < t->installed.count) { return TASK_RUNNING; }
    } else {
        size_t count = sizeof(sKnownGameItems) / sizeof(*sKnownGameItems);
        for (size_t i = 0; i < count; i++) {
            fs_join(path, sizeof(path), t->paths.gameDir, sKnownGameItems[i]);
            if (!fs_remove_tree(path)) { return fail(t, "Cannot remove %s.", path); }
            t->bytesDone++;
        }
    }
    install_paths_installed_manifest(&t->paths, path, sizeof(path));
    unlink(path);
    t->phase = t->removeUserData ? PHASE_DELETE_USER : PHASE_FINISHED;
    if (!t->removeUserData) {
        prune_empty_dirs(t->paths.gameDir, t->paths.userDir);
        snprintf(t->status, sizeof(t->status), "Done");
        return TASK_DONE;
    }
    return TASK_RUNNING;
}

static TaskResult step_delete_user(Task *t) {
    snprintf(t->status, sizeof(t->status), "Removing saves, settings and the ROM copy...");
    if (!fs_remove_tree(t->paths.userDir)) { return fail(t, "Cannot remove %s.", t->paths.userDir); }
    t->bytesDone++;
    prune_empty_dirs(t->paths.gameDir, NULL);
    t->phase = PHASE_FINISHED;
    snprintf(t->status, sizeof(t->status), "Done");
    return TASK_DONE;
}

TaskResult task_step(Task *t, size_t byteBudget) {
    if (t->error[0]) { return TASK_FAILED; }
    switch (t->phase) {
        case PHASE_CHECK_SPACE:     return step_check_space(t);
        case PHASE_REMOVE_OBSOLETE: return step_remove_obsolete(t);
        case PHASE_COPY:            return step_copy(t, byteBudget);
        case PHASE_VERIFY:          return step_verify(t, byteBudget);
        case PHASE_ROM_COPY:        return step_rom_copy(t, byteBudget);
        case PHASE_ROM_VERIFY:      return step_rom_verify(t);
        case PHASE_WRITE_MANIFEST:  return step_write_manifest(t);
        case PHASE_DELETE_FILES:    return step_delete_files(t);
        case PHASE_DELETE_USER:     return step_delete_user(t);
        case PHASE_FINISHED:        return TASK_DONE;
    }
    return TASK_FAILED;
}
