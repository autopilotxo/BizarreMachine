#include "cdaudio.h"
#include "audio.h"
#include "files.h"
#include <SDL.h>
#include <stdio.h>
#include "modplay.h"
#define STB_VORBIS_HEADER_ONLY
#include "../third_party/stb_vorbis.c"

static char dir[1024];
static stb_vorbis *vf;
static SDL_AudioStream *stream;
static int track, loop = 1, finished;
int g_amiga_music;                 /* graphics = ocs: title.mod / Amiga shop tune instead of CD tracks */
int g_no_cd_audio;                 /* graphics = ocs: no CD tracks at all (the floppy version has none) */
static ModPlayer *title_mod;
static int mod_on;

int cdaudio_set_title_mod(const char *path) {
    ModPlayer *m = mod_load(path, audio_rate());
    audio_lock(); mod_free(title_mod); title_mod = m; mod_on = 0; audio_unlock();
    return m ? 0 : -1;
}

void cdaudio_init(const char *music_dir) { snprintf(dir, sizeof dir, "%s", music_dir); }

static int track_path(int t, char *out, size_t n) {
    char name[32]; snprintf(name, sizeof name, "Track%02d.ogg", t);
    return files_resolve_in(dir, name, out, n);
}
int cdaudio_track_exists(int t) { char p[1024]; return t > 0 && track_path(t, p, sizeof p) == 0; }

static void close_locked(void) {
    if (vf) stb_vorbis_close(vf);
    if (stream) SDL_FreeAudioStream(stream);
    vf = NULL; stream = NULL; track = 0;
}

static void play(int t);
void cdaudio_play(int t) { loop = 1; play(t); }
void cdaudio_play_once(int t) { loop = 0; play(t); }
int  cdaudio_finished(void) { return finished; }
static void play(int t) {
    char path[1024];
    if (g_amiga_music && title_mod && t == 2) {   /* intro + first menu: the floppy intro tune */
        audio_lock();
        if (!mod_on) { close_locked(); mod_restart(title_mod); mod_on = 1; }
        track = t; finished = 0;
        audio_unlock();
        return;
    }
    if (g_no_cd_audio) {                          /* silent: the track "plays" and ends at once */
        audio_lock(); close_locked(); mod_on = 0; track = 0; finished = 1; audio_unlock();
        return;
    }
    stb_vorbis *nv = NULL; SDL_AudioStream *ns = NULL;
    if (t > 0 && track_path(t, path, sizeof path) == 0) {
        int err = 0;
        nv = stb_vorbis_open_filename(path, &err, NULL);
        if (nv) {
            stb_vorbis_info in = stb_vorbis_get_info(nv);
            ns = SDL_NewAudioStream(AUDIO_F32SYS, 2, (int)in.sample_rate, AUDIO_F32SYS, 2, audio_rate());
            if (!ns) { stb_vorbis_close(nv); nv = NULL; }
        } else fprintf(stderr, "cdaudio: cannot decode %s (error %d)\n", path, err);
    } else if (t > 0) fprintf(stderr, "cdaudio: Track%02d.ogg not found in %s\n", t, dir);
    audio_lock();
    close_locked(); mod_on = 0;
    vf = nv; stream = ns; track = nv ? t : 0; finished = !nv;
    audio_unlock();
}

int cdaudio_current(void) { return track; }

void cdaudio_mix(float *out, int frames) {
    static float dec[2 * 2048];
    if (mod_on) { mod_mix(title_mod, out, frames); return; }
    if (!vf) return;
    int need = frames * 2 * (int)sizeof(float);
    while (SDL_AudioStreamAvailable(stream) < need) {
        int n = stb_vorbis_get_samples_float_interleaved(vf, 2, dec, 2 * 2048);
        if (n <= 0) {                                   /* end of track */
            if (!loop) { finished = 1; break; }
            if (!stb_vorbis_seek_start(vf)) return;
            n = stb_vorbis_get_samples_float_interleaved(vf, 2, dec, 2 * 2048);
            if (n <= 0) return;
        }
        SDL_AudioStreamPut(stream, dec, n * 2 * (int)sizeof(float));
    }
    static float got[2 * 4096];
    int bytes = SDL_AudioStreamGet(stream, got, need);
    for (int i = 0; i < bytes / (int)sizeof(float); i++) out[i] += got[i];
}

void cdaudio_shutdown(void) { audio_lock(); close_locked(); audio_unlock(); }
