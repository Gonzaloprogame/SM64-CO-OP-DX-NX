// sm64coopdx for Nintendo Switch: installer / updater / uninstaller (homebrew .nro).
//
// The game files are inside this .nro (RomFS, "romfs:/payload"), listed with their SHA-1
// in payload/manifest.txt. Nothing from the original game is shipped: the player's own
// Super Mario 64 (USA) ROM is found on the SD card, checked and copied into the game's
// user folder.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <switch.h>

#include "core/installer.h"
#include "home.h"
#include "ui/ui.h"

#define GAME_DIR    "/switch/sm64coopdx"
#define PAYLOAD_DIR "romfs:/payload"
#define MAX_ROMS    32
#define HOME_ASSET_DIR "romfs:/forwarder"
#define HOME_NSP_PATH  "/switch/sm64coopdx-installer/sm64coopdx-home.nsp"

#ifndef INSTALLER_VERSION
#define INSTALLER_VERSION "dev"
#endif

// Where players usually keep ROM dumps. Only these folders are searched (not recursive),
// so scanning stays fast on large SD cards.
static const char *const sRomDirs[] = {
    "/", "/roms", "/roms/n64", "/roms/N64", "/ROMs", "/ROMs/N64", "/n64",
    "/Download", "/Downloads", "/switch", GAME_DIR, GAME_DIR "/user", "/switch/sm64coopdx-installer",
};

typedef enum {
    SCREEN_MAIN,
    SCREEN_ROMS,
    SCREEN_CONFIRM_NO_ROM,
    SCREEN_CONFIRM_UNINSTALL,
    SCREEN_HOME,
    SCREEN_PROGRESS,
    SCREEN_RESULT,
} Screen;

typedef enum { ACTION_INSTALL, ACTION_ROMS, ACTION_RESCAN, ACTION_HOME, ACTION_UNINSTALL, ACTION_EXIT } Action;
typedef enum { HOME_OPT_ADD, HOME_OPT_REMOVE, HOME_OPT_NSP, HOME_OPT_BACK } HomeOption;

static struct {
    Screen screen;
    int cursor;

    InstallPaths paths;
    Manifest payload;
    bool payloadOk;
    char payloadError[256];

    Manifest installed;
    bool hasManifest;       // installed through this installer
    bool gameFilesPresent;  // sm64coopdx.nro exists (any install method)

    RomInfo roms[MAX_ROMS];
    int romCount;
    int selectedRom;        // index in roms[] of the ROM to install, -1 = none
    bool romInstalled;      // a verified baserom.us.z64 is already in the user folder

    int64_t freeSpace;

    Task task;
    const char *taskTitle;
    bool resultOk;
    char resultText[1024];

    Action menu[8];
    int menuCount;

    HomeState home;         // HOME menu icon
    HomeOption homeOptions[4];
    int homeOptionCount;
} S;

// ------------------------------------------------------------------ state

static void scan_state(void) {
    char path[FS_PATH_MAX], err[256];

    manifest_free(&S.installed);
    install_paths_installed_manifest(&S.paths, path, sizeof(path));
    S.hasManifest = fs_exists(path) && manifest_load(&S.installed, path, err, sizeof(err));
    fs_join(path, sizeof(path), S.paths.gameDir, "sm64coopdx.nro");
    S.gameFilesPresent = fs_exists(path);

    S.romInstalled = installer_rom_installed(&S.paths, SM64_US_ROM_MD5);
    S.romCount = rom_scan(sRomDirs, (int)(sizeof(sRomDirs) / sizeof(*sRomDirs)), SM64_US_ROM_MD5, S.roms, MAX_ROMS);

    // Default ROM: the first valid one, unless a verified copy is already installed.
    S.selectedRom = -1;
    if (!S.romInstalled) {
        for (int i = 0; i < S.romCount; i++) {
            if (S.roms[i].status == ROM_OK) { S.selectedRom = i; break; }
        }
    }

    S.freeSpace = fs_free_space("/");
    home_scan(&S.home, HOME_ASSET_DIR);
}

static void build_menu(void) {
    S.menuCount = 0;
    if (S.payloadOk) { S.menu[S.menuCount++] = ACTION_INSTALL; }
    S.menu[S.menuCount++] = ACTION_ROMS;
    S.menu[S.menuCount++] = ACTION_RESCAN;
    if (S.home.assetsOk) { S.menu[S.menuCount++] = ACTION_HOME; }
    if (S.hasManifest || S.gameFilesPresent) { S.menu[S.menuCount++] = ACTION_UNINSTALL; }
    S.menu[S.menuCount++] = ACTION_EXIT;
    if (S.cursor >= S.menuCount) { S.cursor = S.menuCount - 1; }
}

static const char *install_label(void) {
    if (!S.hasManifest && !S.gameFilesPresent) { return "Install"; }
    if (S.hasManifest && !strcmp(S.installed.gameVersion, S.payload.gameVersion) &&
        !strcmp(S.installed.portVersion, S.payload.portVersion)) {
        return "Repair / reinstall";
    }
    return "Update";
}

static const char *action_label(Action a) {
    switch (a) {
        case ACTION_INSTALL:   return install_label();
        case ACTION_ROMS:      return "Choose ROM...";
        case ACTION_RESCAN:    return "Rescan SD card";
        case ACTION_HOME:      return S.home.installed ? "HOME menu icon (installed)..." : "Add an icon to the HOME menu...";
        case ACTION_UNINSTALL: return "Uninstall";
        case ACTION_EXIT:      return "Exit";
    }
    return "";
}

static void start_install(void) {
    const RomInfo *rom = S.selectedRom >= 0 ? &S.roms[S.selectedRom] : NULL;
    const Manifest *installed = S.hasManifest ? &S.installed : NULL;
    S.taskTitle = !strcmp(install_label(), "Install") ? "Installing" : "Updating";
    if (!task_start_install(&S.task, &S.paths, &S.payload, installed, rom, SM64_US_ROM_MD5)) {
        S.resultOk = false;
        snprintf(S.resultText, sizeof(S.resultText), "Out of memory.");
        S.screen = SCREEN_RESULT;
        return;
    }
    appletBeginBlockingHomeButton(0); // keep the install from being interrupted half-way
    S.screen = SCREEN_PROGRESS;
}

static void start_uninstall(bool everything) {
    S.taskTitle = "Uninstalling";
    if (!task_start_uninstall(&S.task, &S.paths, S.hasManifest ? &S.installed : NULL, everything)) {
        S.resultOk = false;
        snprintf(S.resultText, sizeof(S.resultText), "Out of memory.");
        S.screen = SCREEN_RESULT;
        return;
    }
    appletBeginBlockingHomeButton(0);
    S.screen = SCREEN_PROGRESS;
}

static void finish_task(TaskResult r) {
    appletEndBlockingHomeButton();
    S.resultOk = (r == TASK_DONE);
    if (!S.resultOk) {
        snprintf(S.resultText, sizeof(S.resultText), "%s", S.task.error);
    } else if (S.task.kind == TASK_KIND_UNINSTALL) {
        snprintf(S.resultText, sizeof(S.resultText), S.task.removeUserData
            ? "sm64coopdx was removed, including saves, settings and the ROM copy."
            : "sm64coopdx was removed. Your saves, settings, mods and ROM copy were kept in " GAME_DIR "/user.");
        if (S.home.installed) {
            char msg[512];
            bool removed = home_uninstall(&S.home, msg, sizeof(msg));
            size_t len = strlen(S.resultText);
            snprintf(S.resultText + len, sizeof(S.resultText) - len, removed
                ? "\n\nThe HOME menu icon was removed too." : "\n\nThe HOME menu icon could not be removed: %s", msg);
        }
    } else {
        bool romOk = S.task.installRom || S.romInstalled;
        snprintf(S.resultText, sizeof(S.resultText), romOk
            ? "sm64coopdx %s is ready. Open it from the Homebrew Menu.\n\nTip: launch the Homebrew Menu by holding R while opening a game, so sm64coopdx gets the full memory of the console."
            : "sm64coopdx %s was installed, but no ROM is installed yet: the game will not start until you add your Super Mario 64 (USA) ROM and run this installer again.",
            S.payload.gameVersion);
    }
    task_free(&S.task);
    S.screen = SCREEN_RESULT;
}

// ------------------------------------------------------------------ drawing

static void draw_header(const char *subtitle) {
    ui_rect(0, 0, UI_W, 96, COLOR_PANEL);
    ui_rect(0, 96, UI_W, 4, COLOR_ACCENT);
    ui_text(48, 22, FONT_LARGE, COLOR_TEXT, ALIGN_LEFT, "Super Mario 64 Co-op DX");
    ui_textf(UI_W - 48, 26, FONT_NORMAL, COLOR_DIM, ALIGN_RIGHT, "%s", subtitle);
}

static void draw_footer(const char *const *buttons, const char *const *labels, int count) {
    ui_rect(0, UI_H - 64, UI_W, 64, COLOR_PANEL);
    int x = 48;
    for (int i = 0; i < count; i++) { x += ui_button_hint(x, UI_H - 50, buttons[i], labels[i]); }
    ui_textf(UI_W - 48, UI_H - 48, FONT_SMALL, COLOR_DIM, ALIGN_RIGHT, "Installer %s", INSTALLER_VERSION);
}

static void draw_status_line(int y, const char *label, UiColor c, const char *value) {
    ui_text(80, y, FONT_NORMAL, COLOR_DIM, ALIGN_LEFT, label);
    ui_text(300, y, FONT_NORMAL, c, ALIGN_LEFT, value);
}

static void draw_main(void) {
    draw_header("Installer for Nintendo Switch");
    char buf[FS_PATH_MAX + 64];
    int y = 130;

    // Installed game
    if (S.hasManifest) {
        snprintf(buf, sizeof(buf), "Installed: v%s (port %s)", S.installed.gameVersion, S.installed.portVersion);
        draw_status_line(y, "Game", COLOR_OK, buf);
    } else if (S.gameFilesPresent) {
        draw_status_line(y, "Game", COLOR_WARN, "Installed manually (version unknown)");
    } else {
        draw_status_line(y, "Game", COLOR_DIM, "Not installed");
    }
    y += 44;

    // Package carried by this installer
    if (S.payloadOk) {
        snprintf(buf, sizeof(buf), "v%s (port %s), %lld MB", S.payload.gameVersion, S.payload.portVersion,
                 (long long)(S.payload.totalSize / (1024 * 1024)));
        draw_status_line(y, "This package", COLOR_TEXT, buf);
    } else {
        draw_status_line(y, "This package", COLOR_ERROR, "Damaged: download the installer again");
        y += 34;
        ui_text(300, y, FONT_SMALL, COLOR_DIM, ALIGN_LEFT, S.payloadError);
    }
    y += 44;

    // ROM
    if (S.selectedRom >= 0) {
        const RomInfo *r = &S.roms[S.selectedRom];
        snprintf(buf, sizeof(buf), "%s  [%s]", r->path, r->format == ROM_FORMAT_Z64 ? "ok" : "will be converted to .z64");
        draw_status_line(y, "ROM", COLOR_OK, buf);
    } else if (S.romInstalled) {
        draw_status_line(y, "ROM", COLOR_OK, "Installed and verified");
    } else {
        int invalid = S.romCount;
        snprintf(buf, sizeof(buf), invalid ? "No valid ROM (%d unsupported file%s found, see Choose ROM)" : "Not found",
                 invalid, invalid == 1 ? "" : "s");
        draw_status_line(y, "ROM", COLOR_WARN, buf);
    }
    y += 44;

    if (S.freeSpace >= 0) {
        snprintf(buf, sizeof(buf), "%lld MB free", (long long)(S.freeSpace / (1024 * 1024)));
        draw_status_line(y, "SD card", COLOR_TEXT, buf);
    }
    y += 56;

    if (!S.romInstalled && S.selectedRom < 0) {
        y += ui_text_wrapped(80, y, UI_W - 160, FONT_SMALL, COLOR_DIM,
            "Copy your own Super Mario 64 (USA) dump (.z64, .v64 or .n64) to the SD card, for example to "
            "/roms/n64/ or /switch/sm64coopdx/user/, then choose \"Rescan SD card\". "
            "No game data is included with this installer.") + 16;
    }

    // Menu
    y = y < 420 ? 420 : y;
    for (int i = 0; i < S.menuCount; i++) {
        int rowY = y + i * 38;
        if (i == S.cursor) { ui_rect(64, rowY - 4, 560, 36, COLOR_SELECTED); ui_rect(64, rowY - 4, 6, 36, COLOR_ACCENT); }
        ui_text(90, rowY, FONT_NORMAL, COLOR_TEXT, ALIGN_LEFT, action_label(S.menu[i]));
    }

    static const char *const b[] = { "A", "+" };
    static const char *const l[] = { "Select", "Exit" };
    draw_footer(b, l, 2);
}

static void draw_roms(void) {
    draw_header("Choose ROM");
    if (S.romCount == 0) {
        ui_text_wrapped(80, 140, UI_W - 160, FONT_NORMAL, COLOR_TEXT,
            "No Nintendo 64 ROM files were found in the usual folders (/, /roms, /roms/n64, /switch, "
            "/switch/sm64coopdx/user, /Download).");
    }
    for (int i = 0; i < S.romCount && i < 10; i++) {
        const RomInfo *r = &S.roms[i];
        int y = 130 + i * 50;
        if (i == S.cursor) { ui_rect(48, y - 4, UI_W - 96, 48, COLOR_SELECTED); ui_rect(48, y - 4, 6, 48, COLOR_ACCENT); }
        ui_text(70, y, FONT_SMALL, i == S.selectedRom ? COLOR_OK : COLOR_TEXT, ALIGN_LEFT, r->path);
        ui_text(70, y + 22, FONT_SMALL, r->status == ROM_OK ? COLOR_DIM : COLOR_ERROR, ALIGN_LEFT,
                r->status == ROM_OK ? rom_format_name(r->format) : rom_status_message(r));
    }
    static const char *const b[] = { "A", "B" };
    static const char *const l[] = { "Use this ROM", "Back" };
    draw_footer(b, l, 2);
}

static void draw_confirm(const char *title, const char *text, const char *const *options, int count) {
    draw_header(title);
    int y = 140 + ui_text_wrapped(80, 140, UI_W - 160, FONT_NORMAL, COLOR_TEXT, text) + 40;
    for (int i = 0; i < count; i++) {
        int rowY = y + i * 48;
        if (i == S.cursor) { ui_rect(64, rowY - 4, 760, 44, COLOR_SELECTED); ui_rect(64, rowY - 4, 6, 44, COLOR_ACCENT); }
        ui_text(90, rowY, FONT_NORMAL, COLOR_TEXT, ALIGN_LEFT, options[i]);
    }
    static const char *const b[] = { "A", "B" };
    static const char *const l[] = { "Confirm", "Cancel" };
    draw_footer(b, l, 2);
}

static const char *const sNoRomOptions[] = { "Install without a ROM", "Cancel" };
static const char *const sUninstallOptions[] = {
    "Remove the game, keep saves, settings, mods and ROM",
    "Remove everything (saves and settings too)",
    "Cancel",
};

static void draw_progress(void) {
    draw_header(S.taskTitle);
    float p = task_progress(&S.task);
    ui_textf(UI_W / 2, 230, FONT_LARGE, COLOR_TEXT, ALIGN_CENTER, "%d%%", (int)(p * 100.f));
    ui_progress(120, 300, UI_W - 240, 28, p);
    ui_text(120, 350, FONT_SMALL, COLOR_DIM, ALIGN_LEFT, S.task.status);
    ui_text(UI_W / 2, 470, FONT_SMALL, COLOR_DIM, ALIGN_CENTER, "Please do not remove the SD card.");
}

static void draw_result(void) {
    draw_header(S.resultOk ? "Finished" : "Error");
    ui_text(80, 140, FONT_LARGE, S.resultOk ? COLOR_OK : COLOR_ERROR, ALIGN_LEFT,
            S.resultOk ? "Success" : "Something went wrong");
    ui_text_wrapped(80, 210, UI_W - 160, FONT_NORMAL, COLOR_TEXT, S.resultText);
    static const char *const b[] = { "A", "+" };
    static const char *const l[] = { "Continue", "Exit" };
    draw_footer(b, l, 2);
}

static void build_home_options(void) {
    S.homeOptionCount = 0;
    S.homeOptions[S.homeOptionCount++] = HOME_OPT_ADD;
    if (S.home.installed) { S.homeOptions[S.homeOptionCount++] = HOME_OPT_REMOVE; }
    S.homeOptions[S.homeOptionCount++] = HOME_OPT_NSP;
    S.homeOptions[S.homeOptionCount++] = HOME_OPT_BACK;
}

static const char *home_option_label(HomeOption o) {
    switch (o) {
        case HOME_OPT_ADD:    return S.home.installed ? "Reinstall the icon" : "Add the icon to the HOME menu";
        case HOME_OPT_REMOVE: return "Remove the icon from the HOME menu";
        case HOME_OPT_NSP:    return "Only save it as an .nsp file on the SD card";
        case HOME_OPT_BACK:   return "Back";
    }
    return "";
}

static void draw_home(void) {
    draw_header("HOME menu icon");
    int y = 130;
    y += ui_text_wrapped(80, y, UI_W - 160, FONT_SMALL, COLOR_TEXT,
        "Adds an sm64coopdx icon to the HOME menu. It opens the game with the full memory of the console, "
        "without the Homebrew Menu. The icon is built on this console with its own keys (/switch/prod.keys, "
        "dumped with Lockpick_RCM) and needs signature patches, like any forwarder. The game itself stays in "
        GAME_DIR ".") + 24;
    UiColor keyColor = S.home.key == HOME_KEY_OK ? COLOR_OK : S.home.key == HOME_KEY_UNVERIFIED ? COLOR_WARN : COLOR_ERROR;
    draw_status_line(y, "Keys", keyColor, home_key_status_text(&S.home));
    y += 44;
    draw_status_line(y, "Icon", S.home.installed ? COLOR_OK : COLOR_DIM, S.home.installed ? "Installed" : "Not installed");
    y += 60;
    for (int i = 0; i < S.homeOptionCount; i++) {
        int rowY = y + i * 44;
        if (i == S.cursor) { ui_rect(64, rowY - 4, 760, 40, COLOR_SELECTED); ui_rect(64, rowY - 4, 6, 40, COLOR_ACCENT); }
        ui_text(90, rowY, FONT_NORMAL, COLOR_TEXT, ALIGN_LEFT, home_option_label(S.homeOptions[i]));
    }
    static const char *const b[] = { "A", "B" };
    static const char *const l[] = { "Select", "Back" };
    draw_footer(b, l, 2);
}

// The HOME menu operations take well under a second: run them directly and show the result.
static void run_home_option(HomeOption o) {
    switch (o) {
        case HOME_OPT_ADD:    S.resultOk = home_install(&S.home, HOME_ASSET_DIR, S.resultText, sizeof(S.resultText)); break;
        case HOME_OPT_REMOVE: S.resultOk = home_uninstall(&S.home, S.resultText, sizeof(S.resultText)); break;
        case HOME_OPT_NSP:    S.resultOk = home_export_nsp(&S.home, HOME_ASSET_DIR, HOME_NSP_PATH, S.resultText, sizeof(S.resultText)); break;
        case HOME_OPT_BACK:   S.cursor = 0; S.screen = SCREEN_MAIN; return;
    }
    S.screen = SCREEN_RESULT;
}

// ------------------------------------------------------------------ input

static int move_cursor(u64 down, int count) {
    if (count <= 0) { return 0; }
    if (down & HidNpadButton_AnyUp)   { S.cursor = (S.cursor + count - 1) % count; }
    if (down & HidNpadButton_AnyDown) { S.cursor = (S.cursor + 1) % count; }
    return S.cursor;
}

// Confirmation dialogs do not wrap: one press too many must not jump from "Cancel" to a
// destructive option at the other end of the list.
static void move_cursor_clamped(u64 down, int count) {
    if ((down & HidNpadButton_AnyUp) && S.cursor > 0) { S.cursor--; }
    if ((down & HidNpadButton_AnyDown) && S.cursor < count - 1) { S.cursor++; }
}

static void back_to_main(void) {
    scan_state();
    build_menu();
    S.cursor = 0;
    S.screen = SCREEN_MAIN;
}

// Returns false to quit.
static bool handle_input(u64 down) {
    switch (S.screen) {
        case SCREEN_MAIN:
            move_cursor(down, S.menuCount);
            if (down & HidNpadButton_Plus) { return false; }
            if (down & HidNpadButton_A) {
                switch (S.menu[S.cursor]) {
                    case ACTION_INSTALL:
                        if (S.selectedRom < 0 && !S.romInstalled) { S.cursor = 1; S.screen = SCREEN_CONFIRM_NO_ROM; }
                        else { start_install(); }
                        break;
                    case ACTION_ROMS:      S.cursor = S.selectedRom > 0 ? S.selectedRom : 0; S.screen = SCREEN_ROMS; break;
                    case ACTION_RESCAN:    scan_state(); build_menu(); break;
                    case ACTION_HOME:      build_home_options(); S.cursor = 0; S.screen = SCREEN_HOME; break;
                    case ACTION_UNINSTALL: S.cursor = 2; S.screen = SCREEN_CONFIRM_UNINSTALL; break; // default: Cancel
                    case ACTION_EXIT:      return false;
                }
            }
            break;

        case SCREEN_ROMS:
            move_cursor(down, S.romCount < 10 ? S.romCount : 10);
            if ((down & HidNpadButton_A) && S.romCount > 0 && S.roms[S.cursor].status == ROM_OK) {
                S.selectedRom = S.cursor;
                S.cursor = 0;
                S.screen = SCREEN_MAIN;
            }
            if (down & HidNpadButton_B) { S.cursor = 0; S.screen = SCREEN_MAIN; }
            break;

        case SCREEN_CONFIRM_NO_ROM:
            move_cursor_clamped(down, 2);
            if (down & HidNpadButton_A) {
                if (S.cursor == 0) { start_install(); } else { S.cursor = 0; S.screen = SCREEN_MAIN; }
            }
            if (down & HidNpadButton_B) { S.cursor = 0; S.screen = SCREEN_MAIN; }
            break;

        case SCREEN_CONFIRM_UNINSTALL:
            move_cursor_clamped(down, 3);
            if (down & HidNpadButton_A) {
                if (S.cursor == 2) { S.cursor = 0; S.screen = SCREEN_MAIN; }
                else { start_uninstall(S.cursor == 1); }
            }
            if (down & HidNpadButton_B) { S.cursor = 0; S.screen = SCREEN_MAIN; }
            break;

        case SCREEN_HOME:
            move_cursor_clamped(down, S.homeOptionCount);
            if (down & HidNpadButton_A) { run_home_option(S.homeOptions[S.cursor]); }
            else if (down & HidNpadButton_B) { S.cursor = 0; S.screen = SCREEN_MAIN; }
            break;

        case SCREEN_PROGRESS:
            break;

        case SCREEN_RESULT:
            if (down & HidNpadButton_Plus) { return false; }
            if (down & HidNpadButton_A) { back_to_main(); }
            break;
    }
    return true;
}

static void run_task_slice(void) {
    // Spend up to ~25 ms per frame on I/O, in 256 KiB steps, so the screen keeps updating.
    u64 start = armGetSystemTick();
    u64 budget = armNsToTicks(25000000ULL);
    TaskResult r = TASK_RUNNING;
    while (r == TASK_RUNNING && armGetSystemTick() - start < budget) {
        r = task_step(&S.task, 256 * 1024);
    }
    if (r != TASK_RUNNING) { finish_task(r); }
}

// ------------------------------------------------------------------ main

static void show_fatal(const char *msg) {
    ErrorApplicationConfig err;
    if (R_SUCCEEDED(errorApplicationCreate(&err, "The sm64coopdx installer could not start.", msg))) {
        errorApplicationShow(&err);
    }
}

int main(int argc, char *argv[]) {
    (void)argc; (void)argv;
    memset(&S, 0, sizeof(S));
    manifest_init(&S.payload);
    manifest_init(&S.installed);

    // RomFS first: it holds the UI font as well as the payload.
    Result rc = romfsInit();

    char err[256];
    if (!ui_init(err, sizeof(err))) {
        show_fatal(err);
        ui_shutdown();
        return 1;
    }

    install_paths_init(&S.paths, PAYLOAD_DIR, GAME_DIR);
    if (R_FAILED(rc)) {
        snprintf(S.payloadError, sizeof(S.payloadError), "RomFS unavailable (0x%x)", rc);
    } else {
        char manifestPath[FS_PATH_MAX];
        install_paths_payload_manifest(&S.paths, manifestPath, sizeof(manifestPath));
        S.payloadOk = manifest_load(&S.payload, manifestPath, S.payloadError, sizeof(S.payloadError));
    }

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    back_to_main();

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 down = padGetButtonsDown(&pad);
        if (!handle_input(down)) { break; }
        if (S.screen == SCREEN_PROGRESS) { run_task_slice(); }

        ui_begin_frame();
        switch (S.screen) {
            case SCREEN_MAIN:              draw_main(); break;
            case SCREEN_ROMS:              draw_roms(); break;
            case SCREEN_CONFIRM_NO_ROM:
                draw_confirm("No ROM", "No valid Super Mario 64 (USA) ROM was found. The game can be installed "
                             "now, but it will not start until a ROM is added.", sNoRomOptions, 2);
                break;
            case SCREEN_CONFIRM_UNINSTALL:
                draw_confirm("Uninstall", "What should be removed?", sUninstallOptions, 3);
                break;
            case SCREEN_HOME:              draw_home(); break;
            case SCREEN_PROGRESS:          draw_progress(); break;
            case SCREEN_RESULT:            draw_result(); break;
        }
        ui_end_frame();
    }

    if (S.screen == SCREEN_PROGRESS) { task_free(&S.task); appletEndBlockingHomeButton(); }
    manifest_free(&S.payload);
    manifest_free(&S.installed);
    // The UI font is an open file in the RomFS: close it before the RomFS goes away.
    // (In the other order, closing it called the removed RomFS device: a NULL function
    // pointer, so leaving the installer with + or Exit crashed.)
    ui_shutdown();
    romfsExit();
    return 0;
}
