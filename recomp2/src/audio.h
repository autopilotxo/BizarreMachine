#ifndef AUDIO_H
#define AUDIO_H
/* SDL audio device + mixer. Sources: CD audio (Ogg tracks) and, later, the emulated Paula. */
int  audio_init(void);          /* 0 ok; failure is not fatal (game runs silent) */
void audio_shutdown(void);
int  audio_rate(void);
int  audio_running(void);
void audio_lock(void);
void audio_unlock(void);
/* Paula mixer hook: add `frames` stereo float frames at audio_rate() into out. */
typedef void (*audio_source_fn)(float *out, int frames);
void audio_set_paula_source(audio_source_fn fn);
#endif
