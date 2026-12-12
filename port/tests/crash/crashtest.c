// crashtest: checks the game's crash report (port/overlay/src/pc/switch/switch_crash.c).
//
//   Default: builds a ThreadExceptionDump from the registers of a known call chain
//   (main -> level1 -> level2 -> level3) and passes it to the same report function the
//   exception handler uses. Checks that the report is written and that its backtrace,
//   run through scripts/symbolize.py with crashtest.elf, names level3/level2/level1/main.
//   Works in an emulator.
//
//   With sdmc:/crashtest_real.txt present: after that, writes through a NULL pointer, so
//   the real path runs (kernel -> hbloader -> libnx -> __libnx_exception_handler). Only
//   meaningful on a console: emulators stop at the fault instead of calling the handler.
//
// Output: sdmc:/crashtest.txt
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <switch.h>

void switch_crash_init(int fd, const char *header);
void switch_crash_report(const ThreadExceptionDump *ctx);

static int sFd = -1;
volatile int *gNull = NULL;

static __attribute__((noinline)) void report_from_here(void) {
    ThreadExceptionDump d;
    memset(&d, 0, sizeof(d));
    d.error_desc = ThreadExceptionDesc_Other;
    d.esr = 0x24u << 26; // data abort
    u64 fp, lr, sp;
    __asm__ volatile("mov %0, x29" : "=r"(fp));
    __asm__ volatile("mov %0, x30" : "=r"(lr));
    __asm__ volatile("mov %0, sp" : "=r"(sp));
    d.fp.x = fp; d.lr.x = lr; d.sp.x = sp;
    d.pc.x = (u64)&report_from_here;
    d.far.x = 0x10;
    switch_crash_report(&d);
}

__attribute__((noinline)) void level3(int real) {
    if (real) { *gNull = 1; } // real crash: data abort at address 0
    report_from_here();
    __asm__ volatile("" ::: "memory");
}
__attribute__((noinline)) void level2(int real) { level3(real); __asm__ volatile("" ::: "memory"); }
__attribute__((noinline)) void level1(int real) { level2(real); __asm__ volatile("" ::: "memory"); }

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    sFd = open("sdmc:/crashtest.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    switch_crash_init(sFd, "crashtest");
    const char *msg = "crashtest: simulated report\n";
    write(sFd, msg, strlen(msg));
    level1(0);
    FILE *f = fopen("sdmc:/crashtest_real.txt", "r");
    if (f) {
        fclose(f);
        msg = "crashtest: real crash next\n";
        write(sFd, msg, strlen(msg));
        fsync(sFd);
        level1(1);
    }
    msg = "crashtest: done\n";
    write(sFd, msg, strlen(msg));
    close(sFd);
    return 0;
}
