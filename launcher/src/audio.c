/*
 * Small cached system-sound player for the Zero launcher.
 *
 * The sound files are the unmodified official Cardputer Zero launcher assets
 * from /usr/share/APPLaunch/share/audio.  Decoding and playback use
 * miniaudio (the same engine family as the official launcher): files are
 * pre-decoded to 48 kHz stereo float once on a worker thread, then each short
 * cue is started from memory with PulseAudio/PipeWire latency kept low.
 */
#include "audio.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#if defined(__GLIBC__)
#include <malloc.h>
#endif

#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_JACK
#define MA_NO_ALSA
#define MA_NO_FLAC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wcast-function-type"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#include "miniaudio.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define AUDIO_CHANNELS 2
#define AUDIO_RATE 48000
#define AUDIO_QUEUE 64
#define AUDIO_VOICES 4

typedef struct {
    char root[512];
    const char *names[SND_COUNT];
    unsigned char *pcm[SND_COUNT];
    ma_uint64 frames[SND_COUNT];
    int decoded[SND_COUNT];
    int owns[SND_COUNT];
    ma_audio_buffer buffer[SND_COUNT][AUDIO_VOICES];
    ma_sound sound[SND_COUNT][AUDIO_VOICES];
    int buffer_ok[SND_COUNT][AUDIO_VOICES];
    int sound_ok[SND_COUNT][AUDIO_VOICES];
    unsigned int next_voice[SND_COUNT];

    ma_context context;
    ma_engine engine;
    int context_ok;
    int engine_ok;

    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t cond;
    int queue[AUDIO_QUEUE];
    int qhead;
    int qtail;
    int quit;
    int started;
    atomic_int enabled;
    atomic_int ready;
    atomic_int suspended;
} AudioState;

static AudioState A = {
    /* Exact sound slots used by the official Cardputer Zero launcher:
     * startup -> Ding2.wav, switch/enter/back -> key_back.wav,
     * lockscreen -> official MP3 cues.  The official APPLaunch binary does
     * not reference switch.wav/enter.wav/key_enter.wav/startup.mp3. */
    .names = {
        "key_back.wav", "key_back.wav", "key_back.wav", "key_back.wav",
        "lock.mp3", "unlock.mp3", "blocked.mp3", "select.mp3", "Ding2.wav"
    },
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .cond = PTHREAD_COND_INITIALIZER,
    .enabled = 1,
    .ready = 0,
    .suspended = 0,
};

static void setup_voices(int i)
{
    if (!A.engine_ok || !A.decoded[i] || A.buffer_ok[i][0]) return;
    for (int v = 0; v < AUDIO_VOICES; v++) {
        ma_audio_buffer_config bcfg = ma_audio_buffer_config_init(
            ma_format_f32, AUDIO_CHANNELS, A.frames[i], A.pcm[i], NULL);
        bcfg.sampleRate = AUDIO_RATE;
        if (ma_audio_buffer_init(&bcfg, &A.buffer[i][v]) != MA_SUCCESS) continue;
        A.buffer_ok[i][v] = 1;
        if (ma_sound_init_from_data_source(&A.engine,
                (ma_data_source *)&A.buffer[i][v],
                MA_SOUND_FLAG_NO_SPATIALIZATION, NULL, &A.sound[i][v]) == MA_SUCCESS) {
            A.sound_ok[i][v] = 1;
        }
    }
}

static int open_engine(void)
{
    if (A.engine_ok) return 1;
    ma_backend backends[] = { ma_backend_pulseaudio };
    if (ma_context_init(backends, 1, NULL, &A.context) != MA_SUCCESS) {
        return 0;
    }
    A.context_ok = 1;
    ma_engine_config cfg = ma_engine_config_init();
    cfg.pContext = &A.context;
    cfg.channels = AUDIO_CHANNELS;
    cfg.sampleRate = AUDIO_RATE;
    cfg.periodSizeInMilliseconds = 20;
    if (ma_engine_init(&cfg, &A.engine) != MA_SUCCESS) {
        ma_context_uninit(&A.context);
        A.context_ok = 0;
        return 0;
    }
    A.engine_ok = 1;
    for (int i = 0; i < SND_COUNT; i++) {
        if (A.decoded[i]) setup_voices(i);
    }
    return 1;
}

static void close_engine(void)
{
    if (!A.engine_ok) return;
    for (int i = 0; i < SND_COUNT; i++) {
        for (int v = 0; v < AUDIO_VOICES; v++) {
            if (A.sound_ok[i][v]) ma_sound_uninit(&A.sound[i][v]);
            A.sound_ok[i][v] = 0;
        }
    }
    ma_engine_uninit(&A.engine);
    A.engine_ok = 0;
    for (int i = 0; i < SND_COUNT; i++) {
        for (int v = 0; v < AUDIO_VOICES; v++) {
            if (A.buffer_ok[i][v]) ma_audio_buffer_uninit(&A.buffer[i][v]);
            A.buffer_ok[i][v] = 0;
        }
    }
    if (A.context_ok) {
        ma_context_uninit(&A.context);
        A.context_ok = 0;
    }
}

static int decode_one(int i)
{
    if (i < 0 || i >= SND_COUNT) return 0;
    if (A.decoded[i]) return 1;
    /* Several slots point at the same official file (key_back.wav x4). */
    for (int j = 0; j < i; j++) {
        if (A.decoded[j] && strcmp(A.names[j], A.names[i]) == 0) {
            A.pcm[i] = A.pcm[j];
            A.frames[i] = A.frames[j];
            A.owns[i] = 0;
            A.decoded[i] = 1;
            return 1;
        }
    }
    char path[768];
    snprintf(path, sizeof(path), "%s/share/audio/%s", A.root, A.names[i]);
    ma_decoder_config dcfg = ma_decoder_config_init(ma_format_f32, AUDIO_CHANNELS, AUDIO_RATE);
    ma_uint64 frames = 0;
    void *data = NULL;
    if (ma_decode_file(path, &dcfg, &frames, &data) != MA_SUCCESS || !data || frames == 0) {
        if (data) ma_free(data, NULL);
        return 0;
    }
    size_t bytes = (size_t)frames * AUDIO_CHANNELS * sizeof(float);
    unsigned char *copy = (unsigned char *)malloc(bytes);
    if (!copy) { ma_free(data, NULL); return 0; }
    memcpy(copy, data, bytes);
    ma_free(data, NULL);
    A.pcm[i] = copy;
    A.frames[i] = frames;
    A.owns[i] = 1;
    A.decoded[i] = 1;
    return 1;
}

static void play_index(int i)
{
    if (i < 0 || i >= SND_COUNT) return;
    if (!A.engine_ok) return;
    /* Keep several voices per cue so rapid navigation never swallows a
     * press just because the previous 0.5 s clip is still ringing. */
    for (int tries = 0; tries < AUDIO_VOICES; tries++) {
        unsigned int v = A.next_voice[i]++ % AUDIO_VOICES;
        if (!A.sound_ok[i][v]) continue;
        if (ma_sound_is_playing(&A.sound[i][v])) continue;
        if (ma_sound_seek_to_pcm_frame(&A.sound[i][v], 0) != MA_SUCCESS) continue;
        ma_sound_start(&A.sound[i][v]);
        return;
    }
    /* All voices are busy: retrigger the oldest slot anyway so every key
     * press produces an immediate cue. */
    for (int tries = 0; tries < AUDIO_VOICES; tries++) {
        unsigned int v = A.next_voice[i]++ % AUDIO_VOICES;
        if (!A.sound_ok[i][v]) continue;
        ma_sound_stop(&A.sound[i][v]);
        if (ma_sound_seek_to_pcm_frame(&A.sound[i][v], 0) == MA_SUCCESS)
            ma_sound_start(&A.sound[i][v]);
        return;
    }
}

static void *audio_worker(void *arg)
{
    (void)arg;
    /* Decode only the startup cue and the tiny key click up front; the
     * remaining cues are decoded lazily the first time they are played. */
    decode_one(SND_STARTUP);
    decode_one(SND_SWITCH);
#if defined(__GLIBC__)
    malloc_trim(0);
#endif
    int have_audio = A.decoded[SND_STARTUP] || A.decoded[SND_SWITCH];
    fprintf(stderr, "[audio] eager decoded %d/%d official sounds from %s (lazy rest)\n",
            A.decoded[SND_STARTUP] + A.decoded[SND_SWITCH], SND_COUNT, A.root);
    if (!have_audio) {
        /* Startup sound missing: try any cue so engine still comes up. */
        for (int i = 0; i < SND_COUNT; i++) if (decode_one(i)) { have_audio = 1; break; }
    }
    if (!have_audio) return NULL;

    /* PipeWire/Pulse may come up a little after the tty1 login shell starts
     * the launcher, so retry opening an output stream rather than giving up. */
    int waited = 0;
    while (!atomic_load(&A.quit)) {
        if (atomic_load(&A.suspended)) {
            pthread_mutex_lock(&A.lock);
            while (!A.quit && atomic_load(&A.suspended)) pthread_cond_wait(&A.cond, &A.lock);
            int quit = A.quit;
            pthread_mutex_unlock(&A.lock);
            if (quit) return NULL;
            continue;
        }
        if (open_engine()) break;
        if (waited == 0) fprintf(stderr, "[audio] waiting for PulseAudio/PipeWire ...\n");
        waited = 1;
        usleep(500000);
    }
    if (atomic_load(&A.quit)) return NULL;
    if (atomic_load(&A.suspended)) {
        close_engine();
    } else {
        fprintf(stderr, "[audio] pulse output ready\n");

        /* Let the freshly opened PulseAudio stream settle before short key cues. */
        usleep(300000);
        if (!atomic_load(&A.quit) && !atomic_load(&A.suspended))
            atomic_store(&A.ready, 1);
    }

    for (;;) {
        /* Screen off: release the PulseAudio stream completely so PipeWire and
         * its idle clients stop waking up.  The launcher stays silent until
         * the panel is woken again. */
        if (atomic_load(&A.suspended)) {
            atomic_store(&A.ready, 0);
            close_engine();
            pthread_mutex_lock(&A.lock);
            while (!A.quit && atomic_load(&A.suspended))
                pthread_cond_wait(&A.cond, &A.lock);
            int quit = A.quit;
            pthread_mutex_unlock(&A.lock);
            if (quit) break;
            while (!atomic_load(&A.quit) && !atomic_load(&A.suspended)) {
                if (open_engine()) {
                    usleep(200000);
                    if (!atomic_load(&A.quit) && !atomic_load(&A.suspended))
                        atomic_store(&A.ready, 1);
                    break;
                }
                usleep(300000);
            }
            continue;
        }
        int id = -1;
        pthread_mutex_lock(&A.lock);
        while (!A.quit && A.qhead == A.qtail && !atomic_load(&A.suspended))
            pthread_cond_wait(&A.cond, &A.lock);
        if (A.quit) {
            pthread_mutex_unlock(&A.lock);
            break;
        }
        if (atomic_load(&A.suspended)) {
            A.qhead = A.qtail;
            pthread_mutex_unlock(&A.lock);
            continue;
        }
        id = A.queue[A.qhead];
        A.qhead = (A.qhead + 1) % AUDIO_QUEUE;
        pthread_mutex_unlock(&A.lock);
        if (atomic_load(&A.enabled) && id >= 0 && id < SND_COUNT) {
            if (!A.decoded[id]) decode_one(id);
            if (A.decoded[id]) {
                setup_voices(id);
                play_index(id);
            }
        }
    }
    return NULL;
}

void audio_init(const char *asset_root)
{
    if (A.started) return;
    if (!asset_root || !*asset_root) return;
    snprintf(A.root, sizeof(A.root), "%s", asset_root);
    A.qhead = A.qtail = 0;
    A.quit = 0;
    atomic_store(&A.enabled, 1);
    atomic_store(&A.ready, 0);
    atomic_store(&A.suspended, 0);
#if defined(__GLIBC__)
    /* Keep decoded PCM in the single main malloc arena instead of leaving
     * a per-thread 64 MB arena reservation behind. */
    mallopt(M_ARENA_MAX, 1);
#endif
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    int rc = pthread_create(&A.thread, &attr, audio_worker, NULL);
    pthread_attr_destroy(&attr);
    if (rc != 0) return;
    A.started = 1;
}

void audio_set_enabled(int enabled)
{
    atomic_store(&A.enabled, enabled ? 1 : 0);
    /* If sound is disabled, wake the worker so queued sounds are discarded
     * immediately rather than played later when it re-enables. */
    if (!enabled && A.started) {
        pthread_mutex_lock(&A.lock);
        A.qhead = A.qtail;
        pthread_mutex_unlock(&A.lock);
    }
}

void audio_set_suspended(int suspended)
{
    if (!A.started) return;
    int s = suspended ? 1 : 0;
    atomic_store(&A.suspended, s);
    if (s) atomic_store(&A.ready, 0);
    pthread_mutex_lock(&A.lock);
    if (s) A.qhead = A.qtail;
    pthread_cond_broadcast(&A.cond);
    pthread_mutex_unlock(&A.lock);
}

void audio_play(int id)
{
    if (!A.started || id < 0 || id >= SND_COUNT) return;
    if (!atomic_load(&A.enabled) || atomic_load(&A.suspended)) return;
    if (id != SND_STARTUP && !atomic_load(&A.ready)) return;
    pthread_mutex_lock(&A.lock);
    if (!A.quit) {
        int next = (A.qtail + 1) % AUDIO_QUEUE;
        if (next != A.qhead) {
            A.queue[A.qtail] = id;
            A.qtail = next;
            pthread_cond_signal(&A.cond);
        }
    }
    pthread_mutex_unlock(&A.lock);
}

void audio_shutdown(void)
{
    if (!A.started) return;
    pthread_mutex_lock(&A.lock);
    A.quit = 1;
    pthread_cond_broadcast(&A.cond);
    pthread_mutex_unlock(&A.lock);
    pthread_join(A.thread, NULL);
    A.started = 0;
    atomic_store(&A.ready, 0);
    atomic_store(&A.suspended, 0);
    close_engine();
    for (int i = 0; i < SND_COUNT; i++) {
        if (A.owns[i]) free(A.pcm[i]);
        A.pcm[i] = NULL;
        A.frames[i] = 0;
        A.decoded[i] = 0;
        A.owns[i] = 0;
    }
}
