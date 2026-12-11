#ifndef SWITCH_PLATFORM_H
#define SWITCH_PLATFORM_H

// Nintendo Switch platform layer (homebrew, libnx). Only built with TARGET_SWITCH=1.
//
// SD card layout (created by the installer, and by the game itself if missing):
//   /switch/sm64coopdx/sm64coopdx.nro   game executable
//   /switch/sm64coopdx/lang, mods, palettes, dynos   read-only game data shipped with the port
//   /switch/sm64coopdx/user/            user data: config, saves, user mods, baserom.us.z64, log.txt
// Updates replace everything except user/.

#ifdef TARGET_SWITCH

#include <stdbool.h>
#include <stddef.h>

#define SWITCH_GAME_DIR "/switch/sm64coopdx"
#define SWITCH_USER_DIR SWITCH_GAME_DIR "/user"
#define SWITCH_LOG_FILE SWITCH_USER_DIR "/log.txt"

// Brings up the services the game needs (sockets, log file). Call first in main().
void switch_platform_init(int argc, char *argv[]);
void switch_platform_exit(void);

// False once the system asks the application to close (HOME menu -> Close).
bool switch_platform_should_run(void);

// Directory holding the .nro, without a trailing slash.
const char *switch_exe_dir(void);
const char *switch_exe_file(void);

// True when launched through an applet (e.g. the Album), where the system only grants
// a few hundred MB of RAM. Launching through a game title ("title override") gives
// the full application memory pool.
bool switch_is_applet_mode(void);
// Total memory available to this process, in bytes.
size_t switch_total_memory(void);

// Opens the system software keyboard (blocking) prefilled with `buffer`.
// Returns true and replaces `buffer` when the user confirms; false on cancel.
bool switch_swkbd_edit(char *buffer, size_t bufferSize, const char *header, bool password);

// Shows a fatal error with the system error applet, then exits.
void switch_fatal(const char *msg) __attribute__((noreturn));

#endif // TARGET_SWITCH
#endif // SWITCH_PLATFORM_H
