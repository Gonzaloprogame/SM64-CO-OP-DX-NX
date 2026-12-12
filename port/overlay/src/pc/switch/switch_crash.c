// Crash report for the Switch build. See switch_crash.h.
//
// When a thread crashes (bad memory access, undefined instruction, ...), the kernel hands
// the exception to the process (hbloader forwards it to the .nro), libnx saves the
// registers and calls __libnx_exception_handler on its exception stack. The handler below
// writes a report to log.txt; when it returns, libnx ends the process with svcBreak and
// the system shows its usual "the software was closed because an error occurred" screen.
//
// The report is written without stdio, malloc or locks: the crash may have happened while
// another thread (or this one) held them. Addresses inside the game are printed as
// "sm64coopdx + 0x<offset>", the same form as Atmosphère's crash reports; the offset is
// an address in the game's .elf (scripts/symbolize.py turns it into function and line).
#ifdef TARGET_SWITCH

#include <stdalign.h>
#include <string.h>
#include <unistd.h>

#include <switch.h>

#include "switch_crash.h"

extern void _start(void); // crt0 entry: offset 0 of the module
extern char __end__[];    // end of .bss: end of the module

// libnx's default exception stack is 1 KiB; the report needs more.
alignas(16) u8 __nx_exception_stack[0x8000];
u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);

static int sCrashFd = -1;
static const char *sCrashHeader = "";

static char sBuf[2048];
static size_t sLen;

void switch_crash_init(int fd, const char *header) {
    sCrashFd = fd;
    sCrashHeader = header ? header : "";
}

static void flush_out(void) {
    if (sCrashFd >= 0 && sLen > 0) {
        size_t done = 0;
        while (done < sLen) {
            ssize_t n = write(sCrashFd, sBuf + done, sLen - done);
            if (n <= 0) { break; }
            done += (size_t)n;
        }
    }
    sLen = 0;
}

static void put(const char *s) {
    while (*s) {
        if (sLen >= sizeof(sBuf)) { flush_out(); }
        sBuf[sLen++] = *s++;
    }
}

static void put_hex(u64 v, int minDigits) {
    char tmp[17];
    int n = 0;
    do { tmp[n++] = "0123456789abcdef"[v & 0xF]; v >>= 4; } while (v && n < 16);
    while (n < minDigits && n < 16) { tmp[n++] = '0'; }
    char out[19] = "0x";
    for (int i = 0; i < n; i++) { out[2 + i] = tmp[n - 1 - i]; }
    out[2 + n] = '\0';
    put(out);
}

static void put_dec(u64 v) {
    char tmp[21];
    int n = 0;
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < 20);
    char out[21];
    for (int i = 0; i < n; i++) { out[i] = tmp[n - 1 - i]; }
    out[n] = '\0';
    put(out);
}

static u64 module_base(void) { return (u64)&_start; }
static u64 module_end(void) { return (u64)__end__; }

static bool in_module(u64 addr) { return addr >= module_base() && addr < module_end(); }

static bool in_code(u64 addr) {
    MemoryInfo mi; u32 pi;
    if (!in_module(addr) || R_FAILED(svcQueryMemory(&mi, &pi, addr))) { return false; }
    return (mi.perm & Perm_X) != 0;
}

// True if [addr, addr + len) can be read without faulting again.
static bool readable(u64 addr, u64 len) {
    MemoryInfo mi; u32 pi;
    if (R_FAILED(svcQueryMemory(&mi, &pi, addr))) { return false; }
    if (mi.type == MemType_Unmapped || !(mi.perm & Perm_R)) { return false; }
    return addr + len <= mi.addr + mi.size;
}

static void put_addr(u64 addr) {
    put_hex(addr, 16);
    if (in_module(addr)) {
        put(" (sm64coopdx + ");
        put_hex(addr - module_base(), 1);
        put(")");
    }
}

static const char *desc_name(u32 desc) {
    switch (desc) {
        case ThreadExceptionDesc_InstructionAbort: return "instruction abort";
        case ThreadExceptionDesc_MisalignedPC:     return "misaligned PC";
        case ThreadExceptionDesc_MisalignedSP:     return "misaligned SP";
        case ThreadExceptionDesc_SError:           return "SError";
        case ThreadExceptionDesc_BadSVC:           return "bad SVC";
        case ThreadExceptionDesc_Trap:             return "trap";
        case ThreadExceptionDesc_Other:            return "other (data abort, undefined instruction, ...)";
        default:                                   return "unknown";
    }
}

static const char *esr_class(u32 esr) {
    switch (esr >> 26) {
        case 0x00: return "undefined instruction";
        case 0x15: return "SVC";
        case 0x20: return "instruction abort (jump to a bad address)";
        case 0x22: return "misaligned PC";
        case 0x24: return "data abort (bad memory access)";
        case 0x26: return "misaligned SP";
        case 0x2C: return "floating-point exception";
        case 0x3C: return "BRK instruction (abort/assert)";
        default:   return "other";
    }
}

void switch_crash_report(const ThreadExceptionDump *ctx) {
    u64 tid = 0, mainTid = 0;
    svcGetThreadId(&tid, CUR_THREAD_HANDLE);
    svcGetThreadId(&mainTid, envGetMainThreadHandle());

    put("\n=== CRASH ===\n");
    put(sCrashHeader);
    put("\nexception: "); put(desc_name(ctx->error_desc));
    put(" (desc "); put_hex(ctx->error_desc, 1);
    put(", ESR "); put_hex(ctx->esr, 8); put(": "); put(esr_class(ctx->esr)); put(")\n");
    put("thread: id "); put_dec(tid); put(tid == mainTid ? " (main thread)\n" : " (not the main thread)\n");
    put("module: sm64coopdx at "); put_hex(module_base(), 16);
    put(", size "); put_hex(module_end() - module_base(), 1); put("\n");
    put("PC:  "); put_addr(ctx->pc.x); put("\n");
    put("LR:  "); put_addr(ctx->lr.x); put("\n");
    put("SP:  "); put_hex(ctx->sp.x, 16); put("\n");
    put("FP:  "); put_hex(ctx->fp.x, 16); put("\n");
    put("FAR: "); put_addr(ctx->far.x); put("  (address that was accessed)\n");
    for (int i = 0; i < 29; i++) {
        put(i < 10 ? "X0" : "X"); put_dec((u64)i); put(": "); put_addr(ctx->cpu_gprs[i].x); put("\n");
    }
    flush_out();

    // Frame records: x29 points to {previous x29, return address}.
    put("backtrace (return addresses):\n");
    u64 fp = ctx->fp.x;
    for (int depth = 0; depth < 48 && fp && (fp & 0xF) == 0 && readable(fp, 16); depth++) {
        const u64 *frame = (const u64 *)fp;
        u64 next = frame[0], ra = frame[1];
        if (!ra) { break; }
        put("  ra "); put_addr(ra); put("\n");
        if (next <= fp) { break; } // the stack grows down: callers have higher frames
        fp = next;
    }
    flush_out();

    // Fallback when frame records are missing: values on the stack that point into the
    // game's code (some are stale, so only a hint).
    put("stack scan (code addresses near SP, may include stale values):\n");
    u64 sp = ctx->sp.x & ~7ULL;
    int found = 0;
    for (u64 a = sp; a < sp + 0x1000 && found < 32; a += 8) {
        if (!readable(a, 8)) { break; }
        u64 v = *(const u64 *)a;
        if (in_code(v)) {
            put("  ["); put_hex(a - sp, 3); put("] "); put_addr(v); put("\n");
            found++;
        }
    }
    put("=== end of crash report ===\n");
    flush_out();
    if (sCrashFd >= 0) { fsync(sCrashFd); }
}

// Called by libnx (exception.o) on the exception stack. Returning ends the process.
void __libnx_exception_handler(ThreadExceptionDump *ctx) {
    switch_crash_report(ctx);
}

#endif // TARGET_SWITCH
