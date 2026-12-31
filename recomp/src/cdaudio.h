#ifndef CDAUDIO_H
#define CDAUDIO_H
/* Replacement for the CD32 cd.device audio: plays music/TrackNN.ogg.
   Like cd32_poll in the original, a finished track starts again from the beginning. */
void cdaudio_init(const char *music_dir);
void cdaudio_play(int track);    /* 0 = stop; loops the track (test screen) */
void cdaudio_play_once(int track); /* plays to the end, then cdaudio_finished() (cd.device CD_PLAYTRACK) */
int  cdaudio_finished(void);
int  cdaudio_current(void);
int  cdaudio_track_exists(int track);
void cdaudio_mix(float *out, int frames);   /* called from the audio thread */
void cdaudio_shutdown(void);
/* music = amiga: play this MOD (the floppy title.mod) for CD tracks 2 and 4 */
extern int g_amiga_music;
int  cdaudio_set_title_mod(const char *path);
#endif
