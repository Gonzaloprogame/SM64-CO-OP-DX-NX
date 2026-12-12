#ifndef INSTALLER_FSUTIL_H
#define INSTALLER_FSUTIL_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define FS_PATH_MAX 768

bool fs_exists(const char *path);
bool fs_is_dir(const char *path);
// True when the directory exists and holds no entries. Check before rmdir(): some
// implementations (the Ryujinx emulator) fault instead of failing on a non-empty one.
bool fs_dir_is_empty(const char *path);
// Size of a regular file, or -1.
int64_t fs_file_size(const char *path);
// Creates `path` and all its missing parents.
bool fs_mkdir_p(const char *path);
// Creates the parent directories of a file path.
bool fs_mkdir_parents(const char *filePath);
// Deletes a file or a whole directory tree. Missing paths count as success.
bool fs_remove_tree(const char *path);
// Removes `dir` and then its parents up to (excluding) `stop` while they are empty.
void fs_remove_empty_dirs(const char *dir, const char *stop);
// Free bytes on the filesystem holding `path`, or -1 if unknown.
int64_t fs_free_space(const char *path);
// SHA-1 of a whole file as lowercase hex. False if it cannot be read.
bool fs_sha1_file(const char *path, char hexOut[41]);
// Joins two path components with a single '/'.
void fs_join(char *out, size_t outSize, const char *a, const char *b);
// Case-insensitive suffix check.
bool fs_has_suffix(const char *name, const char *suffix);

#endif
