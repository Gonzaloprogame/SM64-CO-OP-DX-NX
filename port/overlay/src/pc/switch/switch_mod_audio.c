// Mod audio (miniaudio) on the Switch. See switch_mod_audio.h.
//
// How it fits together:
//   * The engine is created with noDevice, at the game's output format (32 kHz stereo),
//     so miniaudio resamples each sound to that rate itself.
//   * A reader thread plays the part of a device: it calls ma_engine_read_pcm_frames() and
//     keeps a ring buffer (miniaudio's lock-free single-producer/single-consumer ma_pcm_rb)
//     filled to the decoded-ahead amount (TARGET_FRAMES at first). Decoding (MP3, Ogg
//     Vorbis, AIFF) happens on this thread, as it happens on miniaudio's device thread on a
//     PC, so callbacks such as the end of a sound sample arrive from a non-main thread as
//     the original code expects. The thread runs on another CPU core when the process may
//     use one, so decoding does not take time from the game's main thread.
//   * buffer_audio() (src/pc/pc_main.c, main thread) takes the frames it needs from the
//     ring buffer, adds them to the game's 16-bit samples with clamping and wakes the
//     reader thread to refill. If the ring buffer cannot cover a call (the thread fell
//     behind), the missing part is silence for the mod audio only and the call is counted.
//
// Volume: the original code already applies the master, music and sound effects volume to
// each mod sound (smlua_audio_utils.c), so the samples are added as they come; the game's
// master volume scaling in buffer_audio() happens before the mix, not after.
//
// Latency: the mod audio reaches the game's audio up to the decoded-ahead amount after the
// engine produced it (40 ms), on top of the game's own SDL queue. Each time a mix finds too
// little decoded audio, the amount grows by 8 ms, up to 80 ms, so a thread that keeps
// getting delayed (a busy system, an emulator) does not keep leaving gaps.
#ifdef TARGET_SWITCH

#include <stdio.h>
#include <string.h>

#include <switch.h>

#include "switch_mod_audio.h"

#define RING_FRAMES   4096 // ring buffer capacity: 128 ms
#define TARGET_FRAMES 1280 // decoded ahead: 40 ms, more than one buffer_audio() call (<= 1120)
#define TARGET_STEP   256  // added after a short mix...
#define TARGET_MAX    2560 // ...up to 80 ms (RING_FRAMES must stay above TARGET_MAX + CHUNK_FRAMES)
#define CHUNK_FRAMES  256  // frames read from the engine at a time
#define THREAD_STACK  0x40000 // the MP3 and Vorbis decoders keep large buffers on the stack
#define WAIT_NS       (10 * 1000000ULL) // the thread also wakes up on its own every 10 ms
#define LOG_UNDERRUNS 8

static struct {
    ma_engine *engine;      // set while the engine runs (main thread only)
    bool engineInitialized; // ma_engine_init succeeded
    bool ready;             // ring buffer and thread running: mixing allowed
    ma_pcm_rb ring;
    Thread thread;
    int threadCore;
    volatile bool running;
    LEvent wake;
    volatile uint32_t target; // frames to keep decoded ahead
    uint32_t underruns;
} sModAudio = { .threadCore = -1 };

static void reader_thread(void *arg) {
    (void)arg;
    while (__atomic_load_n(&sModAudio.running, __ATOMIC_ACQUIRE)) {
        ma_uint32 target = __atomic_load_n(&sModAudio.target, __ATOMIC_RELAXED);
        ma_uint32 queued = ma_pcm_rb_available_read(&sModAudio.ring);
        if (queued >= target) {
            leventWait(&sModAudio.wake, WAIT_NS);
            continue;
        }

        ma_uint32 frames = target - queued;
        if (frames > CHUNK_FRAMES) { frames = CHUNK_FRAMES; }
        void *out = NULL;
        if (ma_pcm_rb_acquire_write(&sModAudio.ring, &frames, &out) != MA_SUCCESS || frames == 0) {
            leventWait(&sModAudio.wake, WAIT_NS);
            continue;
        }

        ma_uint64 read = 0;
        if (ma_engine_read_pcm_frames(sModAudio.engine, out, frames, &read) != MA_SUCCESS) { read = 0; }
        if (read < frames) {
            memset((float *)out + read * SWITCH_MOD_AUDIO_CHANNELS, 0,
                   (size_t)(frames - read) * SWITCH_MOD_AUDIO_CHANNELS * sizeof(float));
        }
        ma_pcm_rb_commit_write(&sModAudio.ring, frames);
    }
}

// A core other than the main thread's, if the process may use one (application mode: 0-2).
static int pick_core(void) {
    u64 mask = 0;
    if (R_FAILED(svcGetInfo(&mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0))) { return -2; }
    int current = (int)svcGetCurrentProcessorNumber();
    for (int core = 1; core <= 2; core++) {
        if (core != current && (mask & (1ULL << core))) { return core; }
    }
    return -2; // the process' default core
}

ma_result switch_mod_audio_engine_init(ma_engine *engine) {
    if (sModAudio.engineInitialized) {
        printf("mod audio: engine already running\n");
        return MA_INVALID_OPERATION;
    }

    ma_engine_config config = ma_engine_config_init();
    config.noDevice   = MA_TRUE;
    config.channels   = SWITCH_MOD_AUDIO_CHANNELS;
    config.sampleRate = SWITCH_MOD_AUDIO_SAMPLE_RATE;
    ma_result result = ma_engine_init(&config, engine);
    if (result != MA_SUCCESS) {
        printf("mod audio: ma_engine_init failed: %d\n", result);
        return result;
    }
    sModAudio.engine = engine;
    sModAudio.engineInitialized = true;

    result = ma_pcm_rb_init(ma_format_f32, SWITCH_MOD_AUDIO_CHANNELS, RING_FRAMES, NULL, NULL, &sModAudio.ring);
    if (result != MA_SUCCESS) {
        printf("mod audio: ring buffer failed: %d; mod sounds will be silent\n", result);
        return MA_SUCCESS; // the engine works (sounds load and "play"), only without output
    }

    s32 priority = 0x2C;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    if (priority > 0x18) { priority--; } // a little above the main thread, like an audio thread

    leventInit(&sModAudio.wake, false, true);
    sModAudio.target = TARGET_FRAMES;
    sModAudio.underruns = 0;
    __atomic_store_n(&sModAudio.running, true, __ATOMIC_RELEASE);

    int core = pick_core();
    Result rc = threadCreate(&sModAudio.thread, reader_thread, NULL, NULL, THREAD_STACK, priority, core);
    if (R_FAILED(rc) && core != -2) {
        core = -2;
        rc = threadCreate(&sModAudio.thread, reader_thread, NULL, NULL, THREAD_STACK, priority, core);
    }
    if (R_SUCCEEDED(rc)) {
        rc = threadStart(&sModAudio.thread);
        if (R_FAILED(rc)) { threadClose(&sModAudio.thread); }
    }
    if (R_FAILED(rc)) {
        __atomic_store_n(&sModAudio.running, false, __ATOMIC_RELEASE);
        ma_pcm_rb_uninit(&sModAudio.ring);
        printf("mod audio: reader thread failed: 0x%x; mod sounds will be silent\n", rc);
        return MA_SUCCESS;
    }

    sModAudio.threadCore = core;
    sModAudio.ready = true;
    printf("mod audio: miniaudio %s without a device, mixed into the game audio (%d Hz, reader thread on core %d)\n",
           MA_VERSION_STRING, SWITCH_MOD_AUDIO_SAMPLE_RATE, core);
    return MA_SUCCESS;
}

void switch_mod_audio_engine_uninit(ma_engine *engine) {
    if (sModAudio.ready) {
        sModAudio.ready = false;
        __atomic_store_n(&sModAudio.running, false, __ATOMIC_RELEASE);
        leventSignal(&sModAudio.wake);
        threadWaitForExit(&sModAudio.thread);
        threadClose(&sModAudio.thread);
        ma_pcm_rb_uninit(&sModAudio.ring);
        sModAudio.threadCore = -1;
        if (sModAudio.underruns > 0) {
            printf("mod audio: %u mixes were short of decoded audio (decoding %u ms ahead at the end)\n",
                   sModAudio.underruns, sModAudio.target * 1000 / SWITCH_MOD_AUDIO_SAMPLE_RATE);
        }
    }
    if (sModAudio.engineInitialized && engine == sModAudio.engine) {
        ma_engine_uninit(engine);
        sModAudio.engineInitialized = false;
        sModAudio.engine = NULL;
    }
}

static void mix_into(int16_t *dst, const float *src, uint32_t count) {
    for (uint32_t i = 0; i < count; i++) {
        float v = (float)dst[i] + src[i] * 32767.0f;
        if (v > 32767.0f) { v = 32767.0f; }
        else if (v < -32768.0f) { v = -32768.0f; }
        dst[i] = (int16_t)v;
    }
}

void switch_mod_audio_mix(int16_t *samples, uint32_t frames) {
    if (!sModAudio.ready) { return; }

    uint32_t done = 0;
    while (done < frames) {
        ma_uint32 count = frames - done;
        void *in = NULL;
        if (ma_pcm_rb_acquire_read(&sModAudio.ring, &count, &in) != MA_SUCCESS || count == 0) { break; }
        if (samples) {
            mix_into(samples + (size_t)done * SWITCH_MOD_AUDIO_CHANNELS, (const float *)in,
                     count * SWITCH_MOD_AUDIO_CHANNELS);
        }
        ma_pcm_rb_commit_read(&sModAudio.ring, count);
        done += count;
    }
    leventSignal(&sModAudio.wake);

    if (done < frames) {
        sModAudio.underruns++;
        uint32_t target = __atomic_load_n(&sModAudio.target, __ATOMIC_RELAXED);
        if (target < TARGET_MAX) {
            target += TARGET_STEP;
            __atomic_store_n(&sModAudio.target, target, __ATOMIC_RELAXED);
        }
        if (sModAudio.underruns <= LOG_UNDERRUNS) {
            printf("mod audio: mixed %u of %u frames (decoding fell behind), now decoding %u ms ahead%s\n",
                   done, frames, target * 1000 / SWITCH_MOD_AUDIO_SAMPLE_RATE,
                   sModAudio.underruns == LOG_UNDERRUNS ? "; not logging further" : "");
        }
    }
}

uint32_t switch_mod_audio_underruns(void) {
    return sModAudio.underruns;
}

int switch_mod_audio_thread_core(void) {
    return sModAudio.threadCore;
}

#endif // TARGET_SWITCH
