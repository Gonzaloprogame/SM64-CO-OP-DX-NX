// glibc behaviour for NULL file paths on the Switch.
//
// newlib crashes when stat(), fopen(), open(), opendir(), mkdir(), rmdir(), remove(),
// unlink(), rename(), access() or chdir() get a NULL path; glibc returns -1 (or NULL) with
// errno EFAULT. The game is linked with -Wl,--wrap for these functions (see
// SWITCH_LIBC_WRAP in port/patches/sm64coopdx/Makefile.patch) so that a NULL path gives
// the glibc result. Details in switch_libc_compat.c.
#ifndef SWITCH_LIBC_COMPAT_H
#define SWITCH_LIBC_COMPAT_H

#ifdef TARGET_SWITCH

// How many calls got a NULL path since the program started.
int switch_libc_null_path_count(void);

#endif

#endif
