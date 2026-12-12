#ifndef SWITCH_CRASH_H
#define SWITCH_CRASH_H

// Crash report for the Switch build (switch_crash.c): when a thread of the game crashes,
// the registers, a backtrace and a stack scan are written to the log before the system
// closes the program. Addresses are printed as "sm64coopdx + 0x<offset>": run
// scripts/symbolize.py on the log with the matching .elf to get functions and lines.

#ifdef TARGET_SWITCH

// fd: file descriptor of the log (written to with write(), no locking). header: one line
// identifying the build, copied into each report; must stay valid.
void switch_crash_init(int fd, const char *header);

#endif // TARGET_SWITCH
#endif // SWITCH_CRASH_H
