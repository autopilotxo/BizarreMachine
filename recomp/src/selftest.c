/* Headless checks for the platform layer: RNC unpacking of every packed game file,
   the ACHAOS executable against the reference unpack, Ogg tracks, INI round trip, joyport bits. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rnc.h"
#include "files.h"
#include "config.h"
#include "input.h"
#include "cd32.h"
#include "cdaudio.h"
#include <math.h>
#define STB_VORBIS_HEADER_ONLY
#include "../third_party/stb_vorbis.c"
#ifndef _MSC_VER
#include <dirent.h>
#endif

static int fails, checks;
unsigned long g_frame;
int twin_in_game(void) { return 0; }   /* src/twinstick.c, not linked here */
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static void test_rnc_buffer(const char *what, const uint8_t *p, size_t n, size_t *count) {
    size_t u = rnc_unpacked_size(p, n);
    uint8_t *out = malloc(u ? u : 1);
    int r = rnc_unpack(p, n, out);
    CHECK(r == 0, "%s: %s", what, rnc_error(r));
    (*count)++;
    free(out);
}

int main(int argc, char **argv) {
    const char *data = argc > 1 ? argv[1] : ".";
    const char *ref = argc > 2 ? argv[2] : NULL;   /* build/ACHAOS.bin from unpack_achaos.py */
    if (files_init(data, NULL) != 0) { printf("ACHAOS not found in %s\n", data); return 1; }

    /* 1. every RNC file and every RNC block embedded in a file */
    size_t nfiles = 0, nblocks = 0;
#ifndef _MSC_VER
    DIR *d = opendir(files_data_dir()); struct dirent *e;
    while (d && (e = readdir(d))) {
        size_t n; uint8_t *p = files_load(e->d_name, &n);
        if (!p) continue;
        if (rnc_unpacked_size(p, n) && p[3] == 1) { test_rnc_buffer(e->d_name, p, n, &nfiles); }
        else for (size_t o = 0; o + 18 < n; o += 2)
            if (!memcmp(p + o, "RNC\1", 4) && rnc_packed_size(p + o, n - o) <= n - o) {
                char what[300]; snprintf(what, sizeof what, "%s@%zx", e->d_name, o);
                test_rnc_buffer(what, p + o, n - o, &nblocks);
            }
        free(p);
    }
    if (d) closedir(d);
#endif
    printf("rnc: %zu packed files, %zu embedded blocks\n", nfiles, nblocks);

    /* 2. ACHAOS hunk 1 vs the Python reference unpack */
    size_t n; uint8_t *exe = files_load("ACHAOS", &n);
    CHECK(exe != NULL, "ACHAOS missing");
    if (exe) {
        const uint8_t *h = exe + 0x24 + 572 + 12;    /* hunk 1 data */
        size_t u = rnc_unpacked_size(h + 8, n - (size_t)(h + 8 - exe));
        uint8_t *img = malloc(u);
        int r = rnc_unpack(h + 8, n - (size_t)(h + 8 - exe), img);
        CHECK(r == 0 && u == 696328, "ACHAOS unpack: %s, %zu bytes", rnc_error(r), u);
        if (ref && r == 0) {
            FILE *f = fopen(ref, "rb");
            if (f) {
                uint8_t *rb = malloc(u); size_t got = fread(rb, 1, u, f); fclose(f);
                size_t relo = (size_t)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3];
                CHECK(got == u && memcmp(rb, img, relo) == 0, "ACHAOS differs from reference");
                printf("achaos: matches reference image (%zu code/data bytes)\n", relo);
                free(rb);
            }
        }
        free(img); free(exe);
    }

    /* 3. CD audio tracks */
    int tracks = 0;
    for (int t = 2; t <= 14; t++) {
        char name[64], path[1100]; snprintf(name, sizeof name, "music/Track%02d.ogg", t);
        if (files_resolve(name, path, sizeof path) != 0) continue;
        int err; stb_vorbis *v = stb_vorbis_open_filename(path, &err, NULL);
        CHECK(v != NULL, "%s: vorbis error %d", name, err);
        if (v) {
            stb_vorbis_info in = stb_vorbis_get_info(v);
            float sec = stb_vorbis_stream_length_in_seconds(v);
            float buf[4096]; int got = stb_vorbis_get_samples_float_interleaved(v, 2, buf, 4096);
            CHECK(got > 0, "%s: no samples", name);
            printf("  Track%02d  %u Hz  %d ch  %d:%02d\n", t, in.sample_rate, in.channels, (int)sec / 60, (int)sec % 60);
            stb_vorbis_close(v); tracks++;
        }
    }
    printf("cdaudio: %d tracks decode\n", tracks);

    /* 4. INI round trip */
    Config a, b; config_defaults(&a);
    a.fullscreen = 2; a.music_volume = 35; strcpy(a.pad_red, "x"); strcpy(a.twin_modifier, "lefttrigger");   /* (only the written settings) */
    CHECK(config_save(&a, "selftest.ini") == 0, "ini save");
    config_defaults(&b); config_load(&b, "selftest.ini");
    CHECK(memcmp(&a, &b, sizeof a) == 0, "ini round trip differs");
    remove("selftest.ini");

    /* 5. joyport words */
    PadState s = {0};
    CHECK(input_compose(&s) == JP_TYPE_NOTAVAIL, "absent pad");
    s.present = 1; s.up = 1; s.red = 1;
    CHECK(input_compose(&s) == (JP_TYPE_GAMECTLR | JPF_JOY_UP | JPF_BUTTON_RED), "up+red");
    s.down = 1; CHECK((input_compose(&s) & 0xF) == 0, "opposite directions cancel");
    s.up = s.down = 0; s.left = 1; s.blue = s.play = 1; s.red = 0;
    CHECK(input_compose(&s) == (JP_TYPE_GAMECTLR | JPF_JOY_LEFT | JPF_BUTTON_BLUE | JPF_BUTTON_PLAY), "left+blue+play");
    /* the game's test for a game controller: top byte == $10 (cmpi.b #$10 at $0504) */
    CHECK((input_compose(&s) >> 24) == 0x10, "type byte");

    /* 6. CD audio mixer: plays, resamples 44.1 -> 48 kHz, and loops at the end like cd32_poll */
    {
        char mdir[1100]; snprintf(mdir, sizeof mdir, "%s/music", files_data_dir());
        cdaudio_init(mdir);
        cdaudio_play(2);
        CHECK(cdaudio_current() == 2, "track 2 did not start");
        static float buf[2 * 4800];
        double e_start = 0, e_after = 0; long frames = 0;
        long total = 48000L * 75;                       /* 75 s: past the end of the 69 s track */
        while (frames < total) {
            memset(buf, 0, sizeof buf);
            cdaudio_mix(buf, 4800);
            double e = 0; for (int i = 0; i < 2 * 4800; i++) e += buf[i] * buf[i];
            if (frames >= 48000L * 5 && frames < 48000L * 10) e_start += e;
            if (frames >= 48000L * 70) e_after += e;
            frames += 4800;
        }
        CHECK(e_start > 1.0, "no signal from track 2");
        CHECK(e_after > 1.0, "track 2 did not loop");
        CHECK(cdaudio_current() == 2, "track stopped after looping");
        printf("cdaudio: mixed 75 s of Track02 (69 s long), rms %.3f / %.3f after loop\n",
               sqrt(e_start / (48000.0 * 5 * 2)), sqrt(e_after / (48000.0 * 5 * 2)));
        cdaudio_play(0);
        CHECK(cdaudio_current() == 0, "stop");
    }

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
