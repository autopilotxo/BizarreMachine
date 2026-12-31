#include "audio.h"
#include "cdaudio.h"
#include "config.h"
#include <SDL.h>
#include <string.h>

static SDL_AudioDeviceID dev;
static int rate;
static audio_source_fn paula;
static float tmp[8192];
float g_paula_gain[2] = { 1.f, 1.f };
int g_music_paused;                     /* the in-game pause menu: music held */   /* Paula channels 0-3 (Amiga music) and 4-7 (effects) */

static void callback(void *ud, Uint8 *stream, int len) {
    (void)ud;
    float *out = (float *)stream;
    int frames = len / (int)(2 * sizeof(float));
    memset(out, 0, (size_t)len);
    float master = g_config.master_volume / 100.0f;
    while (frames > 0) {
        int n = frames > 4096 ? 4096 : frames;
        memset(tmp, 0, sizeof(float) * 2 * (size_t)n);
        if (!g_music_paused) cdaudio_mix(tmp, n);
        float mv = g_music_paused ? 0.f : master * g_config.music_volume / 100.0f;
        for (int i = 0; i < 2 * n; i++) out[i] += tmp[i] * mv;
        if (paula) {
            memset(tmp, 0, sizeof(float) * 2 * (size_t)n);
            /* channels 0-3 carry the Amiga music (effects are moved to 4-7, src/sound8.c) */
            g_paula_gain[0] = mv; g_paula_gain[1] = master * g_config.sfx_volume / 100.0f;
            paula(tmp, n);
            for (int i = 0; i < 2 * n; i++) out[i] += tmp[i];
        }
        for (int i = 0; i < 2 * n; i++) { if (out[i] > 1.f) out[i] = 1.f; else if (out[i] < -1.f) out[i] = -1.f; }
        out += 2 * n; frames -= n;
    }
}

int audio_init(void) {
    SDL_AudioSpec want = {0}, have;
    want.freq = g_config.frequency > 8000 ? g_config.frequency : 48000;
    want.format = AUDIO_F32SYS; want.channels = 2; want.samples = 1024; want.callback = callback;
    dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (!dev) { SDL_Log("audio: %s (continuing without sound)", SDL_GetError()); return -1; }
    rate = have.freq;
    SDL_PauseAudioDevice(dev, 0);
    return 0;
}
void audio_shutdown(void) { if (dev) SDL_CloseAudioDevice(dev); dev = 0; }
int  audio_rate(void) { return rate ? rate : 48000; }
void audio_lock(void) { if (dev) SDL_LockAudioDevice(dev); }
void audio_unlock(void) { if (dev) SDL_UnlockAudioDevice(dev); }
void audio_set_paula_source(audio_source_fn fn) { audio_lock(); paula = fn; audio_unlock(); }

int audio_running(void) { return dev != 0; }
