// NULL file paths on the Switch. See switch_libc_compat.h.
//
// newlib (devkitA64) finds the device for a path ("sdmc:", "romfs:", ...) in FindDevice,
// which runs strchr(path, ':') first: a NULL path is a NULL pointer read and the program
// crashes. glibc and the Windows CRT return an error instead (EFAULT / EINVAL), and the
// game's code relies on that in places. Port 0.2.1 crashed this way when joining a game
// with a mod that was not in the mod cache yet: mod_activate() (src/pc/mods/mod.c) asks
// fs_sys_get_modified_time() for the file's date before mod_cache_add() has set
// file->cachedPath, so stat(NULL) runs. On Linux it returns -1 and the date is 0.
//
// The game is linked with -Wl,--wrap=<function> for each function below (Makefile.patch),
// so every call to stat(), fopen(), ... in the game and in the libraries linked into it goes
// to __wrap_<function> here. A NULL path returns the same error as glibc; any other path is
// passed unchanged to newlib (__real_<function>). The first few NULL paths are written to
// log.txt with the caller's address, so the code that sent them can be found and fixed
// (scripts/symbolize.py).
#ifdef TARGET_SWITCH

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include "switch_libc_compat.h"

extern void _start(void); // crt0 entry: offset 0 of the module

#define LOG_LIMIT 16
static volatile int sNullPathCount = 0;

static void null_path(const char *function, void *caller) {
    int n = __atomic_add_fetch(&sNullPathCount, 1, __ATOMIC_RELAXED);
    if (n <= LOG_LIMIT) {
        printf("switch: %s() got a NULL path, returning an error (call from sm64coopdx + 0x%lx)%s\n",
               function, (unsigned long)((uintptr_t)caller - (uintptr_t)&_start),
               (n == LOG_LIMIT) ? "; not logging further NULL paths" : "");
    }
    errno = EFAULT;
}

#define CALLER __builtin_extract_return_addr(__builtin_return_address(0))

int switch_libc_null_path_count(void) {
    return __atomic_load_n(&sNullPathCount, __ATOMIC_RELAXED);
}

int __real_stat(const char *path, struct stat *st);
int __wrap_stat(const char *path, struct stat *st) {
    if (path == NULL) { null_path("stat", CALLER); return -1; }
    return __real_stat(path, st);
}

FILE *__real_fopen(const char *path, const char *mode);
FILE *__wrap_fopen(const char *path, const char *mode) {
    if (path == NULL) { null_path("fopen", CALLER); return NULL; }
    return __real_fopen(path, mode);
}

int __real_open(const char *path, int flags, ...);
int __wrap_open(const char *path, int flags, ...) {
    int mode = 0;
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, int);
        va_end(ap);
    }
    if (path == NULL) { null_path("open", CALLER); return -1; }
    return __real_open(path, flags, mode);
}

DIR *__real_opendir(const char *path);
DIR *__wrap_opendir(const char *path) {
    if (path == NULL) { null_path("opendir", CALLER); return NULL; }
    return __real_opendir(path);
}

int __real_mkdir(const char *path, mode_t mode);
int __wrap_mkdir(const char *path, mode_t mode) {
    if (path == NULL) { null_path("mkdir", CALLER); return -1; }
    return __real_mkdir(path, mode);
}

int __real_rmdir(const char *path);
int __wrap_rmdir(const char *path) {
    if (path == NULL) { null_path("rmdir", CALLER); return -1; }
    return __real_rmdir(path);
}

int __real_remove(const char *path);
int __wrap_remove(const char *path) {
    if (path == NULL) { null_path("remove", CALLER); return -1; }
    return __real_remove(path);
}

int __real_unlink(const char *path);
int __wrap_unlink(const char *path) {
    if (path == NULL) { null_path("unlink", CALLER); return -1; }
    return __real_unlink(path);
}

int __real_rename(const char *from, const char *to);
int __wrap_rename(const char *from, const char *to) {
    if (from == NULL || to == NULL) { null_path("rename", CALLER); return -1; }
    return __real_rename(from, to);
}

int __real_access(const char *path, int amode);
int __wrap_access(const char *path, int amode) {
    if (path == NULL) { null_path("access", CALLER); return -1; }
    return __real_access(path, amode);
}

int __real_chdir(const char *path);
int __wrap_chdir(const char *path) {
    if (path == NULL) { null_path("chdir", CALLER); return -1; }
    return __real_chdir(path);
}

#endif // TARGET_SWITCH
