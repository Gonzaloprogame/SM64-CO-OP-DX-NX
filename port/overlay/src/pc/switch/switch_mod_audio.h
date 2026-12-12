// Mod audio (miniaudio) on the Switch.
//
// Mods load their own sounds and music with miniaudio (src/pc/lua/utils/smlua_audio_utils.c).
// On a PC miniaudio opens its own output device; on the Switch it has no backend for the
// console (only its "null" device, which plays nothing), and SDL, which the game's own
// audio uses, does not allow a second output device there. So on the Switch the engine runs
// without a device: a thread of ours reads the mixed mod audio from the engine into a ring
// buffer, and the game adds it to its own audio just before handing it to SDL
// (buffer_audio() in src/pc/pc_main.c). Details in switch_mod_audio.c.
#ifndef SWITCH_MOD_AUDIO_H
#define SWITCH_MOD_AUDIO_H

#ifdef TARGET_SWITCH

#include <stdint.h>
#include "pc/utils/miniaudio.h"

// The game's audio output (src/pc/audio/audio_sdl.c): 32 kHz, stereo.
#define SWITCH_MOD_AUDIO_SAMPLE_RATE 32000
#define SWITCH_MOD_AUDIO_CHANNELS    2

// Replaces ma_engine_init(NULL, engine): engine without a device, and the reader thread.
ma_result switch_mod_audio_engine_init(ma_engine *engine);

// Replaces ma_engine_uninit(engine): stops the reader thread first.
void switch_mod_audio_engine_uninit(ma_engine *engine);

// Adds `frames` stereo frames of mod audio to `samples` (interleaved 16-bit, clamped).
// With samples == NULL the mod audio is consumed without mixing (game audio muted), so it
// keeps playing in time. Does nothing while no engine is running.
void switch_mod_audio_mix(int16_t *samples, uint32_t frames);

// Diagnostics for tests and the log.
uint32_t switch_mod_audio_underruns(void); // calls that got fewer frames than asked for
int switch_mod_audio_thread_core(void);    // core of the reader thread (-1: not running)

#endif

#endif
