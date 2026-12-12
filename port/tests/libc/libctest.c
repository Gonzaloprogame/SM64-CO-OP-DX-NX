// libctest: checks the NULL-path wrappers (port/overlay/src/pc/switch/switch_libc_compat.c).
//
//   libctest.nro (linked with the game's -Wl,--wrap flags):
//     1. every wrapped function given a NULL path returns -1 / NULL with errno EFAULT,
//        and the wrapper logs the caller's address;
//     2. the game's fs_sys_get_modified_time(NULL) (copied from src/pc/fs/fs.c) returns 0,
//        the case that crashed port 0.2.1 when joining with a mod not in the cache yet;
//     3. real paths still work through the wrappers (mkdir, fopen, stat, access, open,
//        rename, opendir, remove, unlink, rmdir, chdir).
//   libctest_nowrap.nro (same source, -DNO_WRAP, no --wrap): calls stat(NULL) the way
//   0.2.1 did. It is expected to crash (shows that newlib really crashes there).
//
// Output: sdmc:/libctest.txt (stdout), ends with "RESULT: PASS" or "RESULT: FAIL".
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <switch.h>

#define OUT_FILE "sdmc:/libctest.txt"
#define DIR_PATH "sdmc:/libctest_dir"

static int sFailed = 0;
static int sChecks = 0;

static __attribute__((unused)) void check(int ok, const char *what) {
    sChecks++;
    if (!ok) { sFailed++; }
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    fflush(stdout);
}

// src/pc/fs/fs.c, non-Windows branch
static uint64_t fs_sys_get_modified_time(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) { return 0; }
    return (uint64_t)st.st_mtime;
}

// Through a volatile pointer so the compiler cannot see the NULL (gcc warns, or drops calls).
static const char *volatile sNullPath = NULL;

#ifndef NO_WRAP
int switch_libc_null_path_count(void);

static void null_checks(void) {
    const char *np = sNullPath;
    struct stat st;
    int fd;
    errno = 0; check(stat(np, &st) == -1 && errno == EFAULT, "stat(NULL) = -1, EFAULT");
    errno = 0; check(fopen(np, "rb") == NULL && errno == EFAULT, "fopen(NULL) = NULL, EFAULT");
    errno = 0; fd = open(np, O_RDONLY); check(fd == -1 && errno == EFAULT, "open(NULL) = -1, EFAULT");
    errno = 0; fd = open(np, O_WRONLY | O_CREAT, 0644); check(fd == -1 && errno == EFAULT, "open(NULL, O_CREAT) = -1, EFAULT");
    errno = 0; check(opendir(np) == NULL && errno == EFAULT, "opendir(NULL) = NULL, EFAULT");
    errno = 0; check(mkdir(np, 0755) == -1 && errno == EFAULT, "mkdir(NULL) = -1, EFAULT");
    errno = 0; check(rmdir(np) == -1 && errno == EFAULT, "rmdir(NULL) = -1, EFAULT");
    errno = 0; check(remove(np) == -1 && errno == EFAULT, "remove(NULL) = -1, EFAULT");
    errno = 0; check(unlink(np) == -1 && errno == EFAULT, "unlink(NULL) = -1, EFAULT");
    errno = 0; check(rename(np, DIR_PATH "/x") == -1 && errno == EFAULT, "rename(NULL, x) = -1, EFAULT");
    errno = 0; check(rename(DIR_PATH "/x", np) == -1 && errno == EFAULT, "rename(x, NULL) = -1, EFAULT");
    errno = 0; check(access(np, F_OK) == -1 && errno == EFAULT, "access(NULL) = -1, EFAULT");
    errno = 0; check(chdir(np) == -1 && errno == EFAULT, "chdir(NULL) = -1, EFAULT");
    check(switch_libc_null_path_count() == 13, "13 NULL paths counted");
    check(fs_sys_get_modified_time(np) == 0, "fs_sys_get_modified_time(NULL) = 0 (the 0.2.1 crash)");
}

static void real_path_checks(void) {
    struct stat st;
    char buf[16] = { 0 };

    // leftovers from an earlier run
    remove(DIR_PATH "/a.txt"); remove(DIR_PATH "/b.txt"); remove(DIR_PATH "/c.txt"); rmdir(DIR_PATH);

    check(mkdir(DIR_PATH, 0755) == 0, "mkdir");
    check(stat(DIR_PATH, &st) == 0 && S_ISDIR(st.st_mode), "stat directory");

    FILE *f = fopen(DIR_PATH "/a.txt", "wb");
    check(f != NULL, "fopen for writing");
    if (f) { fwrite("hello", 1, 5, f); fclose(f); }
    check(stat(DIR_PATH "/a.txt", &st) == 0 && st.st_size == 5, "stat file size 5");
    check(fs_sys_get_modified_time(DIR_PATH "/a.txt") > 0, "fs_sys_get_modified_time(file) > 0");
    check(access(DIR_PATH "/a.txt", F_OK) == 0, "access existing file");

    int fd = open(DIR_PATH "/a.txt", O_RDONLY);
    check(fd >= 0, "open for reading");
    if (fd >= 0) {
        check(read(fd, buf, sizeof(buf)) == 5 && memcmp(buf, "hello", 5) == 0, "read back 'hello'");
        close(fd);
    }

    check(rename(DIR_PATH "/a.txt", DIR_PATH "/b.txt") == 0, "rename");
    errno = 0;
    check(stat(DIR_PATH "/a.txt", &st) == -1 && errno == ENOENT, "stat old name = ENOENT");

    int found = 0;
    DIR *d = opendir(DIR_PATH);
    check(d != NULL, "opendir");
    if (d) {
        struct dirent *e;
        while ((e = readdir(d)) != NULL) { if (strcmp(e->d_name, "b.txt") == 0) { found = 1; } }
        closedir(d);
    }
    check(found, "readdir finds b.txt");
    check(remove(DIR_PATH "/b.txt") == 0, "remove");

    fd = open(DIR_PATH "/c.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    check(fd >= 0, "open with O_CREAT");
    if (fd >= 0) { write(fd, "x", 1); close(fd); }
    check(unlink(DIR_PATH "/c.txt") == 0, "unlink");
    check(rmdir(DIR_PATH) == 0, "rmdir");
    errno = 0;
    check(fopen(DIR_PATH "/none.txt", "rb") == NULL && errno == ENOENT, "fopen missing file = ENOENT");
    check(chdir("sdmc:/") == 0, "chdir sdmc:/");
    check(switch_libc_null_path_count() == 14, "no NULL paths counted for real paths (still 14)");
}
#endif

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!freopen(OUT_FILE, "w", stdout)) { return 1; }
    setvbuf(stdout, NULL, _IOLBF, 1024);
#ifdef NO_WRAP
    printf("libctest (no wrappers): stat(NULL) next, newlib is expected to crash\n");
    fflush(stdout);
    fsync(fileno(stdout));
    uint64_t t = fs_sys_get_modified_time(sNullPath);
    printf("returned %llu: no crash\n", (unsigned long long)t);
    printf("RESULT: NO CRASH\n");
#else
    printf("libctest: NULL paths\n");
    null_checks();
    printf("libctest: real paths\n");
    real_path_checks();
    printf("checks: %d, failed: %d\n", sChecks, sFailed);
    printf("RESULT: %s\n", sFailed ? "FAIL" : "PASS");
#endif
    fclose(stdout);
    return 0;
}
