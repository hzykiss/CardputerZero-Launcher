#ifndef ZERO_AUDIO_H
#define ZERO_AUDIO_H

/* Uses the Cardputer Zero official launcher audio assets unchanged. */
enum {
    SND_SWITCH = 0, /* key_back.wav - official switch sound */
    SND_ENTER,      /* key_back.wav - official enter sound */
    SND_BACK,       /* key_back.wav - back / cancel */
    SND_KEY_ENTER,  /* key_back.wav - short key click / text input */
    SND_LOCK,       /* lock.mp3 */
    SND_UNLOCK,     /* unlock.mp3 */
    SND_BLOCKED,    /* blocked.mp3 */
    SND_SELECT,     /* select.mp3 */
    SND_STARTUP,    /* Ding2.wav - official startup sound */
    SND_COUNT
};

void audio_init(const char *asset_root);
void audio_shutdown(void);
void audio_set_enabled(int enabled);
void audio_set_suspended(int suspended);
void audio_play(int id);

#endif
