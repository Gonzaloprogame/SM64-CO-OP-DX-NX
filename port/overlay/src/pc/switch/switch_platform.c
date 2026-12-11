// Nintendo Switch platform layer. See switch_platform.h.
#ifdef TARGET_SWITCH

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/iosupport.h>
#include <fcntl.h>
#include <unistd.h>

#include <switch.h>

#include "switch_platform.h"

static char sExeFile[512] = SWITCH_GAME_DIR "/sm64coopdx.nro";
static char sExeDir[512]  = SWITCH_GAME_DIR;
static bool sSocketsUp = false;
static bool sNxlink = false;

// Keep paths free of the "sdmc:" device prefix: the default device is the SD card, and
// several path helpers in the game treat ':' as a Windows drive separator.
static const char *strip_device(const char *path) {
    const char *colon = strchr(path, ':');
    const char *slash = strchr(path, '/');
    if (colon && (!slash || colon < slash)) { return colon + 1; }
    return path;
}

static void make_dir(const char *path) {
    if (mkdir(path, 0777) != 0 && errno != EEXIST) {
        fprintf(stderr, "switch: could not create %s (errno %d)\n", path, errno);
    }
}

static void resolve_exe_path(int argc, char *argv[]) {
    // hbloader passes the full path of the .nro (e.g. "sdmc:/switch/sm64coopdx/sm64coopdx.nro")
    // as argv[0]. Under nxlink argv[0] is just the file name: keep the install location then.
    if (argc < 1 || !argv || !argv[0] || !strchr(argv[0], '/')) { return; }
    snprintf(sExeFile, sizeof(sExeFile), "%s", strip_device(argv[0]));
    snprintf(sExeDir, sizeof(sExeDir), "%s", sExeFile);
    char *sep = strrchr(sExeDir, '/');
    if (sep && sep != sExeDir) { *sep = '\0'; }
}

static int sLogFd = -1;
static Mutex sLogMutex;

static ssize_t log_write(struct _reent *r, void *fd, const char *ptr, size_t len) {
    (void)r; (void)fd;
    mutexLock(&sLogMutex);
    size_t done = 0;
    while (done < len) {
        ssize_t n = write(sLogFd, ptr + done, len - done);
        if (n <= 0) { break; }
        done += (size_t)n;
    }
    mutexUnlock(&sLogMutex);
    return (ssize_t)len; // never report a failure to stdio: logging must not break the game
}

static const devoptab_t sLogDevoptab = {
    .name    = "log",
    .write_r = log_write,
};

static void open_log(void) {
#ifdef DEBUG
    // Launched with `nxlink -s`: stream the log to the PC instead of the SD card.
    extern struct in_addr __nxlink_host;
    if (__nxlink_host.s_addr != 0 && nxlinkStdio() >= 0) {
        sNxlink = true;
        return;
    }
#endif
    // stdout and stderr both go to one file handle through the devoptab table, the way libnx's
    // own console redirects them. The Switch file system refuses to open a file for writing
    // twice, so the previous freopen of the log for stderr failed on hardware and every stderr
    // line (fatal errors, shader logs) was lost; emulators allow it. Replacing the devoptab
    // entries also covers the streams of every thread. Writes are unbuffered at this level.
    sLogFd = open(SWITCH_LOG_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (sLogFd < 0) { return; }
    mutexInit(&sLogMutex);
    devoptab_list[STD_OUT] = &sLogDevoptab;
    devoptab_list[STD_ERR] = &sLogDevoptab;
    setvbuf(stdout, NULL, _IOLBF, 4 * 1024);
    setvbuf(stderr, NULL, _IONBF, 0);
}

void switch_platform_init(int argc, char *argv[]) {
    resolve_exe_path(argc, argv);

    make_dir("/switch");
    make_dir(SWITCH_GAME_DIR);
    make_dir(SWITCH_USER_DIR);

    sSocketsUp = R_SUCCEEDED(socketInitializeDefault());
    open_log();

    printf("sm64coopdx Switch port\n");
    printf("  executable: %s\n", sExeFile);
    printf("  memory: %zu MB (%s mode)\n", switch_total_memory() / (1024 * 1024),
           switch_is_applet_mode() ? "applet" : "application");
    printf("  sockets: %s%s\n", sSocketsUp ? "ok" : "FAILED", sNxlink ? " (nxlink)" : "");

    // Stop auto-sleep/screen dimming while the game runs: in an online session the player
    // may spectate for a long time without touching the controller.
    appletSetMediaPlaybackState(true);
}

void switch_platform_exit(void) {
    appletSetMediaPlaybackState(false);
    fflush(stdout);
    fflush(stderr);
    if (sSocketsUp) {
        socketExit();
        sSocketsUp = false;
    }
}

bool switch_platform_should_run(void) {
    return appletMainLoop();
}

const char *switch_exe_dir(void) { return sExeDir; }
const char *switch_exe_file(void) { return sExeFile; }

bool switch_is_applet_mode(void) {
    AppletType type = appletGetAppletType();
    return type != AppletType_Application && type != AppletType_SystemApplication;
}

size_t switch_total_memory(void) {
    u64 total = 0;
    if (R_FAILED(svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0))) {
        return 0;
    }
    return (size_t)total;
}

bool switch_swkbd_edit(char *buffer, size_t bufferSize, const char *header, bool password) {
    if (!buffer || bufferSize < 2) { return false; }

    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) { return false; }

    if (password) {
        swkbdConfigMakePresetPassword(&kbd);
    } else {
        swkbdConfigMakePresetDefault(&kbd);
    }
    if (header && header[0]) { swkbdConfigSetHeaderText(&kbd, header); }
    swkbdConfigSetInitialText(&kbd, buffer);
    swkbdConfigSetStringLenMax(&kbd, (u32)(bufferSize - 1));

    // swkbd counts UTF-16 units; the UTF-8 result can take up to 3 bytes per unit.
    size_t outSize = bufferSize * 3 + 1;
    char *out = calloc(outSize, 1);
    bool ok = false;
    if (out) {
        ok = R_SUCCEEDED(swkbdShow(&kbd, out, outSize));
        if (ok) {
            // Truncate on a UTF-8 character boundary.
            size_t len = strlen(out);
            if (len > bufferSize - 1) {
                len = bufferSize - 1;
                while (len > 0 && (out[len] & 0xC0) == 0x80) { len--; }
            }
            memcpy(buffer, out, len);
            buffer[len] = '\0';
        }
        free(out);
    }
    swkbdClose(&kbd);
    return ok;
}

void switch_fatal(const char *msg) {
    fprintf(stderr, "FATAL ERROR:\n%s\n", msg);
    fflush(stdout);
    fflush(stderr);

    ErrorApplicationConfig err;
    if (R_SUCCEEDED(errorApplicationCreate(&err, "sm64coopdx encountered a fatal error.", msg))) {
        errorApplicationShow(&err);
    }
    switch_platform_exit();
    exit(1);
}

#endif // TARGET_SWITCH
