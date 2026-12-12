#ifndef INSTALLER_MANIFEST_H
#define INSTALLER_MANIFEST_H

// List of the files that make up the game, generated at build time
// (scripts/package.sh) and stored both in the installer payload and, after an
// install, in the game folder. Text format, one file per line:
//   # comment / "key=value" metadata on lines starting with '#'
//   <sha1 hex> <size in bytes> <relative path, may contain spaces>

#include <stdbool.h>
#include <stdint.h>

#define MANIFEST_PATH_MAX 512
#define MANIFEST_VALUE_MAX 64

typedef struct {
    char sha1[41];
    int64_t size;
    char path[MANIFEST_PATH_MAX];
} ManifestEntry;

typedef struct {
    ManifestEntry *entries;
    int count;
    int capacity;
    int64_t totalSize;
    char gameVersion[MANIFEST_VALUE_MAX]; // "# game=1.5.1"
    char portVersion[MANIFEST_VALUE_MAX]; // "# port=0.1.0"
} Manifest;

void manifest_init(Manifest *m);
void manifest_free(Manifest *m);
// Returns false (with a reason) if the file is missing or malformed.
bool manifest_load(Manifest *m, const char *path, char *error, int errorSize);
bool manifest_save(const Manifest *m, const char *path);
bool manifest_add(Manifest *m, const char *sha1, int64_t size, const char *path);
const ManifestEntry *manifest_find(const Manifest *m, const char *path);
// Rejects absolute paths and ".." components so a manifest can never write
// outside the game folder.
bool manifest_path_is_safe(const char *path);

#endif
