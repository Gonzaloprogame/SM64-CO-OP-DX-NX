#include "fsutil.h"
#include "hash.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

bool fs_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

bool fs_is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

int64_t fs_file_size(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) { return -1; }
    return (int64_t)st.st_size;
}

bool fs_mkdir_p(const char *path) {
    char tmp[FS_PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s", path);
    size_t len = strlen(tmp);
    while (len > 1 && tmp[len - 1] == '/') { tmp[--len] = '\0'; }

    // Skip a device prefix such as "sdmc:" and the leading '/'.
    char *p = strchr(tmp, ':');
    p = p ? p + 1 : tmp;
    if (*p == '/') { p++; }

    for (; *p; p++) {
        if (*p != '/') { continue; }
        *p = '\0';
        if (!fs_is_dir(tmp) && mkdir(tmp, 0777) != 0 && errno != EEXIST) { return false; }
        *p = '/';
    }
    if (!fs_is_dir(tmp) && mkdir(tmp, 0777) != 0 && errno != EEXIST) { return false; }
    return fs_is_dir(tmp);
}

bool fs_mkdir_parents(const char *filePath) {
    char dir[FS_PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", filePath);
    char *sep = strrchr(dir, '/');
    if (!sep || sep == dir) { return true; }
    *sep = '\0';
    return fs_mkdir_p(dir);
}

bool fs_remove_tree(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) { return errno == ENOENT; }
    if (!S_ISDIR(st.st_mode)) { return unlink(path) == 0; }

    DIR *d = opendir(path);
    if (!d) { return false; }
    bool ok = true;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) { continue; }
        char child[FS_PATH_MAX];
        fs_join(child, sizeof(child), path, e->d_name);
        if (!fs_remove_tree(child)) { ok = false; }
    }
    closedir(d);
    if (!ok || rmdir(path) != 0) { ok = false; } // never rmdir a directory known to be non-empty
    return ok;
}

bool fs_dir_is_empty(const char *path) {
    DIR *d = opendir(path);
    if (!d) { return false; }
    struct dirent *e;
    bool empty = true;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) { empty = false; break; }
    }
    closedir(d);
    return empty;
}

void fs_remove_empty_dirs(const char *dir, const char *stop) {
    char cur[FS_PATH_MAX];
    snprintf(cur, sizeof(cur), "%s", dir);
    size_t stopLen = strlen(stop);
    while (strlen(cur) > stopLen && !strncmp(cur, stop, stopLen)) {
        if (!fs_is_dir(cur) || !fs_dir_is_empty(cur) || rmdir(cur) != 0) { return; }
        char *sep = strrchr(cur, '/');
        if (!sep) { return; }
        *sep = '\0';
    }
}

int64_t fs_free_space(const char *path) {
    struct statvfs sv;
    if (statvfs(path, &sv) != 0) { return -1; }
    return (int64_t)sv.f_bavail * (int64_t)sv.f_frsize;
}

bool fs_sha1_file(const char *path, char hexOut[41]) {
    FILE *f = fopen(path, "rb");
    if (!f) { return false; }
    static uint8_t buf[256 * 1024];
    Sha1 ctx;
    sha1_init(&ctx);
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) { sha1_update(&ctx, buf, n); }
    bool ok = !ferror(f);
    fclose(f);
    uint8_t digest[SHA1_DIGEST_SIZE];
    sha1_final(&ctx, digest);
    hash_to_hex(digest, SHA1_DIGEST_SIZE, hexOut);
    return ok;
}

void fs_join(char *out, size_t outSize, const char *a, const char *b) {
    size_t la = strlen(a);
    while (*b == '/') { b++; }
    if (la > 0 && a[la - 1] == '/') {
        snprintf(out, outSize, "%s%s", a, b);
    } else {
        snprintf(out, outSize, "%s/%s", a, b);
    }
}

bool fs_has_suffix(const char *name, const char *suffix) {
    size_t ln = strlen(name), ls = strlen(suffix);
    if (ls > ln) { return false; }
    for (size_t i = 0; i < ls; i++) {
        if (tolower((unsigned char)name[ln - ls + i]) != tolower((unsigned char)suffix[i])) { return false; }
    }
    return true;
}
