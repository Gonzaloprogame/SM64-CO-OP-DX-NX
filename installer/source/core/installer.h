#ifndef INSTALLER_CORE_H
#define INSTALLER_CORE_H

// Install / update / uninstall logic, independent from the user interface.
//
// Work is split in small steps (task_step) so the UI keeps drawing and the progress bar
// moves. Every game file is written to "<file>.tmp", read back and checked against the
// SHA-1 in the payload manifest, and only then renamed over the old file: an interrupted
// update never leaves a half-written file in place. The user folder (config, saves,
// user mods, ROM) is never touched by install or update.

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "fsutil.h"
#include "hash.h"
#include "manifest.h"
#include "rom.h"

#define INSTALLED_MANIFEST_NAME ".install-manifest.txt"
#define INSTALLED_ROM_NAME      "baserom.us.z64"

typedef struct {
    char payloadDir[FS_PATH_MAX]; // holds manifest.txt and files/
    char gameDir[FS_PATH_MAX];    // e.g. /switch/sm64coopdx
    char userDir[FS_PATH_MAX];    // e.g. /switch/sm64coopdx/user
} InstallPaths;

void install_paths_init(InstallPaths *p, const char *payloadDir, const char *gameDir);
void install_paths_payload_manifest(const InstallPaths *p, char *out, size_t size);
void install_paths_installed_manifest(const InstallPaths *p, char *out, size_t size);
void install_paths_installed_rom(const InstallPaths *p, char *out, size_t size);

typedef enum { TASK_RUNNING, TASK_DONE, TASK_FAILED } TaskResult;
typedef enum { TASK_KIND_INSTALL, TASK_KIND_UNINSTALL } TaskKind;

typedef enum {
    PHASE_CHECK_SPACE,
    PHASE_REMOVE_OBSOLETE,
    PHASE_COPY,
    PHASE_VERIFY,
    PHASE_ROM_COPY,
    PHASE_ROM_VERIFY,
    PHASE_WRITE_MANIFEST,
    PHASE_DELETE_FILES,
    PHASE_DELETE_USER,
    PHASE_FINISHED,
} TaskPhase;

typedef struct {
    TaskKind kind;
    TaskPhase phase;
    InstallPaths paths;
    Manifest payload;    // files to install (copy, owned by the task)
    Manifest installed;  // what is on the SD card now (copy, may be empty)
    bool hasInstalled;
    bool removeUserData;

    RomInfo rom;         // ROM to install (status ROM_OK) or none
    bool installRom;
    char expectedRomMd5[33];

    int index;           // current entry in the phase's list
    FILE *in;
    FILE *out;
    Md5 md5;
    Sha1 sha1;
    char tmpPath[FS_PATH_MAX];
    char dstPath[FS_PATH_MAX];

    int64_t bytesDone;
    int64_t bytesTotal;
    char status[FS_PATH_MAX + 64];
    char error[FS_PATH_MAX + 160];
} Task;

// `installed` may be NULL for a fresh install. `rom` may be NULL when a valid ROM is
// already installed. Takes copies of both manifests.
bool task_start_install(Task *t, const InstallPaths *paths, const Manifest *payload,
                        const Manifest *installed, const RomInfo *rom, const char *expectedRomMd5);
// `installed` may be NULL: then only the files the port is known to ship are removed.
bool task_start_uninstall(Task *t, const InstallPaths *paths, const Manifest *installed, bool removeUserData);
// Performs up to roughly `byteBudget` bytes of I/O.
TaskResult task_step(Task *t, size_t byteBudget);
float task_progress(const Task *t);
void task_free(Task *t);

// Checks the ROM already installed in the user folder.
bool installer_rom_installed(const InstallPaths *p, const char *expectedRomMd5);

#endif
