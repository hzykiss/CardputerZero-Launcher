#ifndef ZERO_AUDIO_H
#define ZERO_AUDIO_H

/* Uses the Cardputer Zero official launcher audio assets unchanged. */
enum {
    SND_SWITCH = 0, /* switch.wav - moving between items */
    SND_ENTER,      /* enter.wav  - opening / launching / confirm */
    SND_BACK,       /* key_back.wav - back / cancel */
    SND_KEY_ENTER,  /* key_enter.wav - short key click / text input */
    SND_LOCK,       /* lock.mp3 */
    SND_UNLOCK,     /* unlock.mp3 */
    SND_BLOCKED,    /* blocked.mp3 */
    SND_SELECT,     /* select.mp3 */
    SND_STARTUP,    /* startup.mp3 */
    SND_COUNT
};

void audio_init(const char *asset_root);
void audio_shutdown(void);
void audio_set_enabled(int enabled);
void audio_play(int id);

#endif
