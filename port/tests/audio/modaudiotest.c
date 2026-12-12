// modaudiotest: checks mod audio on the Switch (port/overlay/src/pc/switch/switch_mod_audio.c)
// with the game's own miniaudio build (src/pc/utils/miniaudio.c and stb_vorbis.c).
//
// Test sounds, made by gen_files.sh with ffmpeg and copied to sdmc:/modaudiotest/ (the three
// formats smlua_audio_utils.c accepts for mods: .ogg, .mp3, .aiff):
//   stream_440.ogg   Ogg Vorbis, 44.1 kHz stereo, 1.5 s, 440 Hz sine at half scale
//   stream_660.mp3   MP3, 48 kHz mono, 1.5 s, 660 Hz sine at half scale
//   sample_880.aiff  AIFF, 22.05 kHz stereo 16-bit, 0.5 s, 880 Hz sine at half scale
//
// It runs the game's audio path: an SDL audio device opened as in src/pc/audio/audio_sdl.c
// (32 kHz, 16-bit stereo, queue), one tick every 1/30 s like produce_one_frame(), buffer
// sizes chosen as in buffer_audio() (2 x 544 or 2 x 528 frames), switch_mod_audio_mix() on
// each buffer before it is queued. Sounds are loaded and played as smlua_audio_utils.c does:
// whole file in memory, ma_decoder_init_memory(), ma_sound_init_from_data_source() with the
// same flags, and a new decoder and sound with an end callback for a sample played while it
// is still playing.
//
// Checks (all on the mixed 16-bit output, timed in engine frames):
//   * exact mixing: a constant (DC) sound adds exactly its value, for exactly its length;
//     clamping at +32767 / -32768 instead of wrapping around;
//   * each format decodes and plays: the right frequency dominates, the level matches half
//     scale, and there is silence after it ends; latency from start to sound;
//   * sample copies: three overlapping plays, end callbacks arrive from the reader thread;
//   * muted game audio (mix with NULL): mod audio keeps its timing;
//   * mixes short of decoded audio: at most 2 per round (an emulator can hold the reader
//     thread up; a console should show 0); the reader thread runs on another core;
//   * three init/play/uninit rounds (each join/leave of a game does one).
//
// Output: sdmc:/modaudiotest.txt, ending in "RESULT: PASS" or "RESULT: FAIL", and
// sdmc:/modaudiotest_mix.raw (first round's mixed output, 32 kHz 16-bit stereo little endian).
#include <dirent.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <switch.h>
#include <SDL2/SDL.h>

#include "pc/utils/miniaudio.h"
#include "switch_mod_audio.h"

#define OUT_FILE  "sdmc:/modaudiotest.txt"
#define RAW_FILE  "sdmc:/modaudiotest_mix.raw"
#define TEST_DIR  "sdmc:/modaudiotest/"
#define RATE      SWITCH_MOD_AUDIO_SAMPLE_RATE
#define TICK_NS   (1000000000ULL / 30)
#define SAMPLES_HIGH 544 // pc_main.c, US version
#define SAMPLES_LOW  528

// smlua_audio_utils.c
#define MA_SOUND_STREAM_FLAGS (MA_SOUND_FLAG_NO_SPATIALIZATION | MA_SOUND_FLAG_STREAM)
#define MA_SOUND_SAMPLE_FLAGS (MA_SOUND_FLAG_NO_SPATIALIZATION | MA_SOUND_FLAG_NO_PITCH | MA_SOUND_FLAG_DECODE)

static int sChecks = 0, sFailed = 0;
static void check(int ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void check(int ok, const char *fmt, ...) {
    va_list ap;
    sChecks++;
    if (!ok) { sFailed++; }
    printf("%s ", ok ? "ok  " : "FAIL");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

  ///////////////////////////////////
 // the game's audio loop (ticks) //
///////////////////////////////////

static SDL_AudioDeviceID sDev = 0;
#define CAPTURE_FRAMES (RATE * 6)
static int16_t sCapture[CAPTURE_FRAMES * 2];
static size_t sCaptured = 0; // frames
static int16_t sBuf[SAMPLES_HIGH * 2 * 2];
static u64 sNextTick = 0;

// Next game frame. In the game a frame is drawn between two buffer_audio() calls, so they
// are never back to back even when the game catches up after a slow frame: keep >= 5 ms.
static void wait_tick(void) {
    u64 now = armTicksToNs(armGetSystemTick());
    if (sNextTick == 0) { sNextTick = now; }
    sNextTick += TICK_NS;
    if (sNextTick < now + 5000000ULL) { sNextTick = now + 5000000ULL; }
    svcSleepThread(sNextTick - now);
}

// One produce_one_frame() worth of audio, as buffer_audio() does it.
static void game_audio_tick(int16_t base, bool muted) {
    wait_tick();
    u32 queued = sDev ? SDL_GetQueuedAudioSize(sDev) / 4 : 0;
    u32 frames = 2 * ((queued < 1100) ? SAMPLES_HIGH : SAMPLES_LOW);
    for (u32 i = 0; i < frames * 2; i++) { sBuf[i] = base; }
    if (muted) {
        switch_mod_audio_mix(NULL, frames);
        return;
    }
    switch_mod_audio_mix(sBuf, frames);
    if (sDev && queued < 6000) { SDL_QueueAudio(sDev, sBuf, frames * 4); }
    if (sCaptured + frames <= CAPTURE_FRAMES) {
        memcpy(&sCapture[sCaptured * 2], sBuf, frames * 4);
        sCaptured += frames;
    }
}

static void run_until_frame(size_t frame, int16_t base) {
    while (sCaptured < frame && sCaptured < CAPTURE_FRAMES) { game_audio_tick(base, false); }
}

  //////////////
 // analysis //
//////////////

static size_t sec(double s) { return (size_t)(s * RATE); }

static double rms(size_t from, size_t to, int16_t base) {
    double sum = 0;
    size_t n = 0;
    for (size_t f = from; f < to && f < sCaptured; f++) {
        for (int c = 0; c < 2; c++) {
            double v = (double)sCapture[f * 2 + c] - base;
            sum += v * v;
            n++;
        }
    }
    return n ? sqrt(sum / n) : 0;
}

static double goertzel(size_t from, size_t to, double freq) {
    double coeff = 2.0 * cos(2.0 * M_PI * freq / RATE);
    double s1 = 0, s2 = 0;
    size_t n = 0;
    for (size_t f = from; f < to && f < sCaptured; f++, n++) {
        double s = (double)sCapture[f * 2] + coeff * s1 - s2;
        s2 = s1;
        s1 = s;
    }
    if (n == 0) { return 0; }
    return (s1 * s1 + s2 * s2 - coeff * s1 * s2) / ((double)n * n);
}

// The frequency `freq` carries at least 50x the power of each of the others.
static void check_tone(const char *what, size_t from, size_t to, double freq) {
    static const double others[] = { 220, 330, 440, 550, 660, 770, 880, 1320 };
    double p = goertzel(from, to, freq);
    double worst = 0;
    for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++) {
        if (fabs(others[i] - freq) < 1) { continue; }
        double q = goertzel(from, to, others[i]);
        if (q > worst) { worst = q; }
    }
    check(p > 50 * worst && p > 0, "%s: %.0f Hz dominates (power ratio %.0f)", what, freq,
          worst > 0 ? p / worst : 1e9);
}

static size_t onset(size_t from, size_t to, int thresh) {
    for (size_t f = from; f < to && f < sCaptured; f++) {
        if (abs(sCapture[f * 2]) > thresh) { return f; }
    }
    return (size_t)-1;
}

  ///////////////////////////////////////
 // loading, as smlua_audio_utils.c does //
///////////////////////////////////////

typedef struct {
    void *data;
    size_t size;
    ma_decoder decoder;
    ma_sound sound;
    bool decoderInit, soundInit;
} TestSound;

typedef struct {
    ma_decoder decoder;
    ma_sound sound;
    volatile int ended;
    Handle endThread;
} SampleCopy;

static bool read_file(const char *path, void **data, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) { return false; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    *data = calloc((size_t)n, 1);
    bool ok = *data && n > 0 && fread(*data, 1, (size_t)n, f) == (size_t)n;
    fclose(f);
    *size = (size_t)n;
    return ok;
}

static bool sound_load(TestSound *s, ma_engine *engine, const char *name, bool isStream) {
    memset(s, 0, sizeof(*s));
    char path[256];
    snprintf(path, sizeof(path), TEST_DIR "%s", name);
    if (!read_file(path, &s->data, &s->size)) {
        check(0, "%s: read file", name);
        return false;
    }
    ma_result r = ma_decoder_init_memory(s->data, s->size, NULL, &s->decoder);
    check(r == MA_SUCCESS, "%s: ma_decoder_init_memory = %d", name, r);
    if (r != MA_SUCCESS) { return false; }
    s->decoderInit = true;
    r = ma_sound_init_from_data_source(engine, &s->decoder,
                                       isStream ? MA_SOUND_STREAM_FLAGS : MA_SOUND_SAMPLE_FLAGS, NULL, &s->sound);
    check(r == MA_SUCCESS, "%s: ma_sound_init_from_data_source = %d", name, r);
    if (r != MA_SUCCESS) { return false; }
    s->soundInit = true;
    return true;
}

static void sound_free(TestSound *s) {
    if (s->soundInit) { ma_sound_uninit(&s->sound); }
    if (s->decoderInit) { ma_decoder_uninit(&s->decoder); }
    free(s->data);
    memset(s, 0, sizeof(*s));
}

static void copy_end_callback(void *user, ma_sound *sound) {
    (void)sound;
    SampleCopy *c = user;
    c->endThread = threadGetCurHandle();
    __atomic_store_n(&c->ended, 1, __ATOMIC_RELEASE);
}

// audio_sample_play(): the sample itself if idle, otherwise a new decoder and sound.
static SampleCopy *sample_play(TestSound *s, ma_engine *engine) {
    if (!ma_sound_is_playing(&s->sound)) {
        ma_sound_start(&s->sound);
        return NULL;
    }
    SampleCopy *c = calloc(1, sizeof(SampleCopy));
    if (!c) { return NULL; }
    if (ma_decoder_init_memory(s->data, s->size, NULL, &c->decoder) != MA_SUCCESS) { free(c); return NULL; }
    if (ma_sound_init_from_data_source(engine, &c->decoder, MA_SOUND_SAMPLE_FLAGS, NULL, &c->sound) != MA_SUCCESS) {
        ma_decoder_uninit(&c->decoder);
        free(c);
        return NULL;
    }
    ma_sound_set_end_callback(&c->sound, copy_end_callback, c);
    ma_sound_start(&c->sound);
    return c;
}

  ///////////
 // tests //
///////////

static float sDcPos[3200], sDcNeg[3200];

static void test_exact_mix(ma_engine *engine) {
    printf("-- exact mixing and clamping (constant sound, 3200 frames)\n");
    for (int i = 0; i < 3200; i++) { sDcPos[i] = 0.25f; sDcNeg[i] = -0.25f; }
    struct { float *data; int16_t base; int16_t expect; const char *what; } cases[] = {
        { sDcPos,   1000,   9191, "1000 + 0.25 = 9191" },
        { sDcPos,  30000,  32767, "30000 + 0.25 clamps to 32767" },
        { sDcNeg, -30000, -32768, "-30000 - 0.25 clamps to -32768" },
    };
    for (size_t k = 0; k < sizeof(cases) / sizeof(cases[0]); k++) {
        ma_audio_buffer ab;
        ma_audio_buffer_config cfg = ma_audio_buffer_config_init(ma_format_f32, 1, 3200, cases[k].data, NULL);
        cfg.sampleRate = RATE;
        ma_sound snd;
        if (ma_audio_buffer_init(&cfg, &ab) != MA_SUCCESS ||
            ma_sound_init_from_data_source(engine, &ab, MA_SOUND_SAMPLE_FLAGS, NULL, &snd) != MA_SUCCESS) {
            check(0, "%s: set up", cases[k].what);
            continue;
        }
        sCaptured = 0;
        game_audio_tick(cases[k].base, false);
        ma_sound_start(&snd);
        run_until_frame(sec(0.4), cases[k].base);
        size_t hit = 0, base = 0, other = 0;
        for (size_t f = 0; f < sCaptured; f++) {
            int16_t l = sCapture[f * 2], r = sCapture[f * 2 + 1];
            if (l == cases[k].expect && r == cases[k].expect) { hit++; }
            else if (l == cases[k].base && r == cases[k].base) { base++; }
            else { other++; }
        }
        check(hit == 3200 && other == 0, "%s: %zu frames with the sum (3200 expected), %zu untouched, %zu other",
              cases[k].what, hit, base, other);
        check(ma_sound_at_end(&snd), "%s: sound at end", cases[k].what);
        ma_sound_uninit(&snd);
        ma_audio_buffer_uninit(&ab);
    }
}

static void test_formats_and_samples(ma_engine *engine, int round) {
    printf("-- streams (ogg, mp3) and samples (aiff, three overlapping plays)\n");
    TestSound ogg, mp3, aiff;
    bool okOgg = sound_load(&ogg, engine, "stream_440.ogg", true);
    bool okMp3 = sound_load(&mp3, engine, "stream_660.mp3", true);
    bool okAiff = sound_load(&aiff, engine, "sample_880.aiff", false);
    SampleCopy *copies[2] = { NULL, NULL };
    Handle mainThread = threadGetCurHandle();

    sCaptured = 0;
    game_audio_tick(0, false);
    size_t oggStart = sCaptured;
    if (okOgg) { ma_sound_start(&ogg.sound); }
    run_until_frame(sec(2.0), 0);
    size_t mp3Start = sCaptured;
    if (okMp3) { ma_sound_start(&mp3.sound); }
    run_until_frame(sec(4.0), 0);
    size_t aiffStart = sCaptured;
    if (okAiff) { sample_play(&aiff, engine); }
    run_until_frame(sec(4.1), 0);
    if (okAiff) { copies[0] = sample_play(&aiff, engine); }
    run_until_frame(sec(4.2), 0);
    if (okAiff) { copies[1] = sample_play(&aiff, engine); }
    run_until_frame(sec(5.6), 0);

    if (okOgg) {
        size_t on = onset(oggStart, sec(1.0), 1000);
        check(on != (size_t)-1 && on - oggStart < sec(0.1), "ogg: audible %.1f ms after start (latency)",
              on == (size_t)-1 ? -1.0 : (on - oggStart) * 1000.0 / RATE);
        check_tone("ogg", sec(0.2), sec(1.4), 440);
        double level = rms(sec(0.2), sec(1.4), 0);
        check(level > 9000 && level < 13500, "ogg: level %.0f (half-scale sine: 11585)", level);
        check(rms(sec(1.7), sec(2.0), 0) < 50, "ogg: silence after it ends (%.1f)", rms(sec(1.7), sec(2.0), 0));
        check(ma_sound_at_end(&ogg.sound), "ogg: at end");
    }
    if (okMp3) {
        check_tone("mp3", sec(2.2), sec(3.4), 660);
        double level = rms(sec(2.2), sec(3.4), 0);
        check(level > 9000 && level < 13500, "mp3: level %.0f (half-scale sine, mono on both channels: 11585)", level);
        check(rms(sec(3.75), sec(4.0), 0) < 50, "mp3: silence after it ends (%.1f)", rms(sec(3.75), sec(4.0), 0));
        check(ma_sound_at_end(&mp3.sound), "mp3: at end");
        (void)mp3Start;
    }
    if (okAiff) {
        check_tone("aiff, one play", sec(4.07), sec(4.13), 880);
        check_tone("aiff, three plays", sec(4.27), sec(4.5), 880);
        check(rms(sec(4.27), sec(4.5), 0) > 1000, "aiff: three plays audible (%.0f)", rms(sec(4.27), sec(4.5), 0));
        check(rms(sec(5.0), sec(5.6), 0) < 50, "aiff: silence after the last play (%.1f)", rms(sec(5.0), sec(5.6), 0));
        check(copies[0] && copies[1], "aiff: plays two and three are copies (the sample was still playing)");
        for (int i = 0; i < 2; i++) {
            if (!copies[i]) { continue; }
            check(__atomic_load_n(&copies[i]->ended, __ATOMIC_ACQUIRE), "aiff copy %d: end callback called", i + 1);
            check(copies[i]->endThread != 0 && copies[i]->endThread != mainThread,
                  "aiff copy %d: end callback from the reader thread, not the main thread", i + 1);
        }
        (void)aiffStart;
    }

    if (round == 0) {
        FILE *raw = fopen(RAW_FILE, "wb");
        if (raw) { fwrite(sCapture, 4, sCaptured, raw); fclose(raw); }
    }

    for (int i = 0; i < 2; i++) {
        if (!copies[i]) { continue; }
        ma_sound_uninit(&copies[i]->sound);
        ma_decoder_uninit(&copies[i]->decoder);
        free(copies[i]);
    }
    sound_free(&ogg);
    sound_free(&mp3);
    sound_free(&aiff);
}

static void test_muted(ma_engine *engine) {
    printf("-- muted game audio: mod audio keeps its timing\n");
    TestSound ogg;
    if (!sound_load(&ogg, engine, "stream_440.ogg", true)) { return; }
    ma_sound_start(&ogg.sound);
    for (int i = 0; i < 54; i++) { game_audio_tick(0, true); } // 1.8 s
    check(ma_sound_at_end(&ogg.sound), "1.5 s stream ended during 1.8 s of muted audio");
    sCaptured = 0;
    run_until_frame(sec(0.3), 0);
    check(rms(0, sCaptured, 0) < 50, "silence after unmuting (%.1f)", rms(0, sCaptured, 0));
    sound_free(&ogg);
}

// Plays every test sound once, muted, before the checked rounds: the first decode with
// each decoder makes an emulator's JIT translate that code, which stalls the reader thread
// for a moment. Short mixes here are reported, not checked.
static void warm_up(void) {
    printf("== warm-up (not checked)\n");
    static ma_engine engine;
    memset(&engine, 0, sizeof(engine));
    if (switch_mod_audio_engine_init(&engine) != MA_SUCCESS) { return; }
    TestSound s[3];
    bool ok[3];
    ok[0] = sound_load(&s[0], &engine, "stream_440.ogg", true);
    ok[1] = sound_load(&s[1], &engine, "stream_660.mp3", true);
    ok[2] = sound_load(&s[2], &engine, "sample_880.aiff", false);
    for (int i = 0; i < 3; i++) { if (ok[i]) { ma_sound_start(&s[i].sound); } }
    for (int t = 0; t < 54; t++) { game_audio_tick(0, true); }
    printf("warm-up: %u short mixes\n", switch_mod_audio_underruns());
    for (int i = 0; i < 3; i++) { sound_free(&s[i]); }
    switch_mod_audio_engine_uninit(&engine);
}

// Real mod files in sdmc:/modaudiotest/extra/ (gen_files.sh copies the Arena mod's music
// there): each is played as a stream for 3 s, which must be audible with no short mix.
static void test_extra_files(void) {
    DIR *d = opendir(TEST_DIR "extra");
    if (!d) { printf("-- no extra files\n"); return; }
    printf("== real mod files (extra/)\n");
    static ma_engine engine;
    memset(&engine, 0, sizeof(engine));
    if (switch_mod_audio_engine_init(&engine) != MA_SUCCESS) { check(0, "engine for extra files"); closedir(d); return; }
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        size_t n = strlen(e->d_name);
        if (n < 5 || (strcmp(e->d_name + n - 4, ".ogg") && strcmp(e->d_name + n - 4, ".mp3") &&
                      strcmp(e->d_name + n - 5, ".aiff"))) { continue; }
        char name[300];
        snprintf(name, sizeof(name), "extra/%s", e->d_name);
        TestSound s;
        if (!sound_load(&s, &engine, name, true)) { continue; }
        u32 before = switch_mod_audio_underruns();
        sCaptured = 0;
        game_audio_tick(0, false);
        ma_sound_set_looping(&s.sound, MA_TRUE);
        ma_sound_start(&s.sound);
        run_until_frame(sec(3.0), 0);
        double level = rms(sec(0.5), sCaptured, 0);
        u32 shortMixes = switch_mod_audio_underruns() - before;
        check(level > 100, "%s: audible (level %.0f)", name, level);
        check(shortMixes <= 2, "%s: mixes short of decoded audio: %u (at most 2)", name, shortMixes);
        ma_sound_stop(&s.sound);
        sound_free(&s);
    }
    closedir(d);
    switch_mod_audio_engine_uninit(&engine);
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!freopen(OUT_FILE, "w", stdout)) { return 1; }
    setvbuf(stdout, NULL, _IOLBF, 1024);
    printf("modaudiotest: miniaudio %s\n", MA_VERSION_STRING);

    u64 mask = 0;
    svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0);
    int mainCore = (int)svcGetCurrentProcessorNumber();
    printf("process core mask 0x%llx, main thread on core %d\n", (unsigned long long)mask, mainCore);

    // The game's SDL audio device (audio_sdl.c).
    if (SDL_Init(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec want, have;
        SDL_zero(want);
        want.freq = 32000;
        want.format = AUDIO_S16SYS;
        want.channels = 2;
        want.samples = 512;
        sDev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
        if (sDev) { SDL_PauseAudioDevice(sDev, 0); }
        printf("SDL audio: driver %s, device %s (%d Hz, %d channels)\n", SDL_GetCurrentAudioDriver(),
               sDev ? "open" : SDL_GetError(), sDev ? have.freq : 0, sDev ? have.channels : 0);
        // Why miniaudio cannot simply get an SDL device of its own (information only).
        SDL_AudioDeviceID second = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
        printf("SDL audio: a second output device: %s\n", second ? "opened" : SDL_GetError());
        if (second) { SDL_CloseAudioDevice(second); }
    } else {
        printf("SDL audio: %s (mixing is still checked)\n", SDL_GetError());
    }

    int16_t untouched[8] = { 123, 123, 123, 123, 123, 123, 123, 123 };
    switch_mod_audio_mix(untouched, 4);
    check(untouched[0] == 123 && untouched[7] == 123, "mix without an engine leaves the buffer alone");

    warm_up();
    for (int round = 0; round < 3; round++) {
        printf("== round %d\n", round + 1);
        static ma_engine engine;
        memset(&engine, 0, sizeof(engine));
        ma_result r = switch_mod_audio_engine_init(&engine);
        check(r == MA_SUCCESS, "switch_mod_audio_engine_init = %d", r);
        if (r != MA_SUCCESS) { continue; }
        check(ma_engine_get_sample_rate(&engine) == RATE && ma_engine_get_channels(&engine) == 2,
              "engine at %u Hz, %u channels", ma_engine_get_sample_rate(&engine), ma_engine_get_channels(&engine));
        int core = switch_mod_audio_thread_core();
        bool otherCoreAllowed = (mask & 0x6) && !((mask & 0x6) == (1u << mainCore));
        check(core != -1 && (!otherCoreAllowed || core != mainCore), "reader thread on core %d", core);
        if (round == 0) {
            static ma_engine second;
            check(switch_mod_audio_engine_init(&second) != MA_SUCCESS, "a second engine is refused");
            test_exact_mix(&engine);
            test_muted(&engine);
        }
        test_formats_and_samples(&engine, round);
        // On the console this should be 0. In an emulator the reader thread can be held up
        // for a while by the host (shared CPU cores, JIT), so up to 2 per round are allowed.
        u32 underruns = switch_mod_audio_underruns();
        check(underruns <= 2, "mixes short of decoded audio: %u (at most 2; 0 expected on a console)", underruns);
        switch_mod_audio_engine_uninit(&engine);
        check(switch_mod_audio_thread_core() == -1, "reader thread stopped");
    }

    test_extra_files();

    untouched[0] = 123;
    switch_mod_audio_mix(untouched, 4);
    check(untouched[0] == 123, "mix after uninit leaves the buffer alone");

    if (sDev) { SDL_CloseAudioDevice(sDev); }
    SDL_Quit();
    printf("checks: %d, failed: %d\n", sChecks, sFailed);
    printf("RESULT: %s\n", sFailed ? "FAIL" : "PASS");
    fclose(stdout);
    return 0;
}
