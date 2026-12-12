#ifndef INSTALLER_HOME_H
#define INSTALLER_HOME_H

// HOME menu icon for sm64coopdx (console only, libnx).
//
// The icon is an installed application (program ID FORWARDER_PROGRAM_ID) whose program is the
// forwarder from port/forwarder: it opens /switch/sm64coopdx/sm64coopdx.nro with the full
// memory of the console. The three content archives are built here, on the console, with the
// header key from the player's own keys file (prod.keys, dumped with Lockpick_RCM), then
// registered on the SD card with ncm and announced to the HOME menu with ns. Like every
// forwarder, it needs a console that accepts unsigned content (signature patches).

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    HOME_KEY_NOT_FOUND,  // no keys file
    HOME_KEY_BAD_FILE,   // keys file without a valid header_key line
    HOME_KEY_WRONG,      // header_key does not decrypt this console's system contents
    HOME_KEY_UNVERIFIED, // header_key present; system contents could not be read to check it
    HOME_KEY_OK,         // header_key verified against a system content of this console
} HomeKeyStatus;

typedef struct {
    bool assetsOk;       // forwarder files present in the installer's RomFS
    bool installed;      // the icon's application is registered (content database or ns record)
    HomeKeyStatus key;
    char keyPath[64];
    uint8_t headerKey[32];
} HomeState;

// Fills `h`: assets, keys file and its check, current install state.
void home_scan(HomeState *h, const char *assetDir);

// Builds and installs (or reinstalls) the icon. On failure `msg` says why.
bool home_install(HomeState *h, const char *assetDir, char *msg, size_t msgSize);

// Removes the icon's application (contents, database entry, HOME menu record).
bool home_uninstall(HomeState *h, char *msg, size_t msgSize);

// Writes the icon's package as an NSP file, for installing with another tool.
bool home_export_nsp(HomeState *h, const char *assetDir, const char *path, char *msg, size_t msgSize);

const char *home_key_status_text(const HomeState *h);

#endif
