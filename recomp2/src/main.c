/* The Chaos Engine 2 (Amiga AGA) native port - platform layer entry point: window and video,
   50 Hz timing, controllers and keyboard, settings, start-up. */
#include <SDL.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "files.h"
#include "input.h"
#include "audio.h"
#include "video.h"
#include "screen.h"
#include "scene.h"
#include "runtime.h"
#include "m68k.h"

static char ini_path[1024];
static long max_frames = -1;
static const char *wav;           /* --wav FILE: raw 48 kHz stereo float of what Paula plays (tests) */
static int fast;                  /* --fast: no frame pacing (tests) */
static const char *shot;
static Uint64 next_deadline, perf_freq;
static long shot_every;
static const char *shot_dir = ".";

static void save_shot(void) {                 /* the visible part */
    if (!shot) return;
    SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormatFrom(g_out, g_out_w, g_out_h, 32, g_out_w * 4, SDL_PIXELFORMAT_ARGB8888);
    if (sf) { SDL_SaveBMP(sf, shot); SDL_FreeSurface(sf); }
}
static void shutdown_all(void) {
    config_save(&g_config, ini_path);
    audio_shutdown(); input_shutdown(); video_shutdown(); SDL_Quit();
}

void platform_error(const char *msg) {
    save_shot();
    SDL_SetWindowFullscreen(SDL_GetWindowFromID(1), 0);
    if (!getenv("CHAOS_NOBOX")) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Chaos Engine 2", msg, NULL);
    shutdown_all();
}

/* smooth = 1: pictures at the screen's own rate until the next emulated frame is due, each drawn for
   the moment it is shown. `shown` follows the screen's steady beat rather than the clock at the time
   of drawing, so that motion stays even when an emulated frame takes a little longer. */
static void present_until(Uint64 tick) {
    static double shown; static unsigned long n; static Uint64 last;
    static int hz, blocks; static unsigned long hz_at;
    if (!hz || g_frame - hz_at > 500) { int h = video_refresh(); hz_at = g_frame; if (h != hz) { hz = h; blocks = g_config.vsync ? 30 : 0; } }
    double period = (double)perf_freq / hz;
    int log = getenv("CHAOS_FPSLOG") != NULL;
    for (;;) {
        Uint64 now = SDL_GetPerformanceCounter();
        if (now >= next_deadline) return;
        /* the screen sets the pace if presenting waits for it; if it doesn't (vsync = 0, or turned
           off in the graphics driver) the clock does */
        Uint64 due = last + (Uint64)(blocks > 0 ? period * 0.3 : period);
        if (now < due) {
            if (due >= next_deadline) due = next_deadline;
            Uint64 ms = (due - now) * 1000 / perf_freq;
            if (ms > 1) SDL_Delay((Uint32)(ms - 1));
            while (SDL_GetPerformanceCounter() < due) { }
            continue;
        }
        double t = (double)now, steps = (t - shown) / period;
        if (steps > 8 || steps < 0.5) shown = t;                /* first time, or after a stop */
        else { shown += period * (int)(steps + 0.5); shown += (t - shown) * 0.05; }
        scene_compose((double)g_frame + 1 - ((double)next_deadline - shown) / (double)tick);
        last = blocks > 0 || now - last > (Uint64)(2 * period) ? now : last + (Uint64)period;
        Uint64 p0 = SDL_GetPerformanceCounter();
        video_present();
        if (SDL_GetPerformanceCounter() - p0 > (Uint64)(period * 0.2)) blocks = 30; else if (blocks > 0) blocks--;
        if (log) { static Uint64 t0; if (++n % 120 == 0) { Uint64 t1 = SDL_GetPerformanceCounter(); if (t0) printf("pictures f%lu %.1f per second\n", g_frame, 120.0 * (double)perf_freq / (double)(t1 - t0)); t0 = t1; } }
    }
}

/* Called by the runtime at every emulated vertical blank: present the frame the chipset
   just rendered, handle window/controller events and keep to 50 frames per second. */
/* --poke FRAME:ADDR:BYTE (debug): ADDR is relative to the game's A5 when it starts with '+' */
static struct { unsigned long frame; long addr; int rel; unsigned val; } pokes[32]; static int npokes;
void platform_frame(void) {
    SDL_Event e;
    { static int on = -1; if (on < 0) on = getenv("CHAOS_PAULALOG") != NULL; if (on && g_frame % 10 == 0) { void paula_log(unsigned long); paula_log(g_frame); } }
    for (int i = 0; i < npokes; i++) if (pokes[i].frame == g_frame) {
        u32 a = (u32)pokes[i].addr + (pokes[i].rel ? game_a5() : 0);
        if (a < CHIP_SIZE) mem[a] = (u8)pokes[i].val;
    }
    while (SDL_PollEvent(&e)) {
        input_handle_event(&e);
        if (e.type == SDL_QUIT) { shutdown_all(); exit(0); }
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            SDL_Keycode k = e.key.keysym.sym;
            if (k == SDLK_F11 || (k == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT))) video_toggle_fullscreen();
            else if (k == SDLK_ESCAPE && (e.key.keysym.mod & KMOD_SHIFT)) { shutdown_all(); exit(0); }
        }
    }
    if (wav) { static FILE *f; if (!f) f = fopen(wav, "wb"); static float b[960 * 2]; memset(b, 0, sizeof b); paula_mix(b, 960); if (f) { fwrite(b, 1, sizeof b, f); fflush(f); } }
    { static int on = -1; if (on < 0) on = getenv("CHAOS_SCENECHECK") != NULL; if (on) scene_check(); }
    int smooth = g_config.smooth && !fast;
    { static int from = -1, to; static int n; static double t;         /* CHAOS_SUBDUMP=FROM:TO (tests): the pictures of a 60 Hz screen */
      if (from < 0) { from = 0; const char *e2 = getenv("CHAOS_SUBDUMP"); if (e2) sscanf(e2, "%d:%d", &from, &to); }
      if (to && (int)g_frame >= from && (int)g_frame < to) {
          if (t < (double)g_frame) t = (double)g_frame;
          for (; t < (double)g_frame + 1; t += 50.0 / 60) { char fn[1200]; snprintf(fn, sizeof fn, "%s/frame_%06d.bmp", shot_dir, ++n); scene_compose(t); const char *keep = shot; shot = fn; save_shot(); shot = keep; }
      } }
    if (!smooth) { scene_compose((double)g_frame); video_present(); }
    { static int on = -1; static Uint64 t0; if (on < 0) on = getenv("CHAOS_FPSLOG") != NULL;
      if (on && g_frame % 100 == 0) { Uint64 t = SDL_GetPerformanceCounter(); if (t0) printf("fps f%lu %.1f\n", g_frame, 100.0 * perf_freq / (double)(t - t0)); t0 = t; } }
    if (shot_every > 0 && g_frame % (unsigned long)shot_every == 0 && (!getenv("CHAOS_SHOTFROM") || g_frame >= strtoul(getenv("CHAOS_SHOTFROM"), NULL, 10))) {
        char fn[1200]; snprintf(fn, sizeof fn, "%s/frame_%06lu.bmp", shot_dir, g_frame);
        const char *keep = shot; shot = fn; save_shot(); shot = keep;
    }
    if (max_frames >= 0 && (long)g_frame >= max_frames) {
        if (getenv("CHAOS_MEMDUMP")) { FILE *f = fopen(getenv("CHAOS_MEMDUMP"), "wb"); if (f) { fwrite(mem, 1, CHIP_SIZE, f); fwrite(&cpu, 1, sizeof cpu, f); fclose(f); } printf("a5=%08X\n", cpu.a[5]); }
        save_shot(); printf("ran %lu frames\n", g_frame); shutdown_all(); exit(0);
    }
    if (fast) return;
    Uint64 tick = perf_freq / FRAME_HZ, now = SDL_GetPerformanceCounter();
    if (!next_deadline || now > next_deadline + tick * 5) next_deadline = now;
    next_deadline += tick;
    if (smooth) { present_until(tick); return; }
    while ((now = SDL_GetPerformanceCounter()) < next_deadline) {
        Uint64 left_ms = (next_deadline - now) * 1000 / perf_freq;
        if (left_ms > 1) SDL_Delay((Uint32)(left_ms - 1));
    }
}

void platform_save_config(void) { config_save(&g_config, ini_path); }    /* the options page */
void platform_save_path(char *buf, size_t n, int two) {                 /* saved games, next to chaos2.ini */
    int dir = 0;
    for (int i = 0; ini_path[i]; i++) if (ini_path[i] == '/' || ini_path[i] == '\\') dir = i + 1;
    snprintf(buf, n, "%.*s%s", dir, ini_path, two ? "chaos2_2p.dat" : "chaos2_1p.dat");
}
#ifdef COMBINED                              /* as in ../../combined/src/shell.c */
#undef setjmp
#undef longjmp
#define setjmp shell_setjmp
#define longjmp(b, v) shell_longjmp(b)
static shell_jmp_buf again;
#else
static jmp_buf again;
#endif
void platform_restart(void) { g_no_intro = 1; longjmp(again, 1); }       /* [game] game_mode changed: the other program */
#ifdef COMBINED
void cheats_session(int save);
void platform_change_game(void) { cheats_session(1); shutdown_all(); shell_change_game(); }   /* the menu's CHANGE GAME */
#endif
void platform_quit(void) { shutdown_all(); exit(0); }          /* the menu's QUIT */

static void usage(void) {
    printf("usage: chaos2 [--data DIR] [--ini FILE] [--frames N] [--shot FILE.bmp] [--trace]\n");
}

int main(int argc, char **argv) {
    const char *data_override = NULL, *ini_override = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--data") && i + 1 < argc) data_override = argv[++i];
        else if (!strcmp(argv[i], "--ini") && i + 1 < argc) ini_override = argv[++i];
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) max_frames = atol(argv[++i]);
        else if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "--shot-every") && i + 2 < argc) { shot_every = atol(argv[++i]); shot_dir = argv[++i]; }
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav = argv[++i];
        else if (!strcmp(argv[i], "--fast")) fast = 1;
        else if (!strcmp(argv[i], "--monkey") && i + 1 < argc) { extern unsigned g_monkey, g_monkey_from; sscanf(argv[++i], "%u:%u", &g_monkey, &g_monkey_from); }
        else if (!strcmp(argv[i], "--tap") && i + 1 < argc) { extern unsigned g_tap; g_tap = (unsigned)atoi(argv[++i]); }
        else if (!strcmp(argv[i], "--win-after") && i + 1 < argc) { extern unsigned g_win_after; g_win_after = (unsigned)atoi(argv[++i]); }
        else if (!strcmp(argv[i], "--interpret")) g_interpret = 1;
        else if (!strcmp(argv[i], "--trace")) g_trace++;
        else if (!strcmp(argv[i], "--press") && i + 1 < argc) input_script_add(argv[++i]);
        else if (!strcmp(argv[i], "--key") && i + 1 < argc) input_script_key(argv[++i]);
        else if (!strcmp(argv[i], "--poke") && i + 1 < argc && npokes < 32) {
            const char *a = argv[++i]; char *e2; pokes[npokes].frame = strtoul(a, &e2, 10);
            if (*e2 == ':') e2++;
            pokes[npokes].rel = *e2 == '+'; if (*e2 == '+') e2++;
            pokes[npokes].addr = strtol(e2, &e2, 16); if (*e2 == ':') e2++;
            pokes[npokes].val = (unsigned)strtoul(e2, NULL, 16); npokes++;
        }
        else if (!strcmp(argv[i], "--regdump") && i + 1 < argc) { extern long g_regdump_frame; g_regdump_frame = atol(argv[++i]); }
        else if (!strcmp(argv[i], "--ftrace") && i + 1 < argc) { extern void set_ftrace_frame(long); set_ftrace_frame(atol(argv[++i])); extern long g_ftrace_n; const char *c = strchr(argv[i], 43); if (c) g_ftrace_n = atol(c + 1); }
        else { usage(); return 1; }
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1;
    }
    char *base = SDL_GetBasePath();

    config_defaults(&g_config);
    if (ini_override) snprintf(ini_path, sizeof ini_path, "%s", ini_override);
    else snprintf(ini_path, sizeof ini_path, "%schaos2.ini", base ? base : "");
#ifdef COMBINED
    snprintf(ini_path, sizeof ini_path, "%s", shell_ini_path());
#endif
    if (config_load(&g_config, ini_path) != 0) {
        if (config_save(&g_config, ini_path) == 0) printf("created %s\n", ini_path);
    }
    if (data_override) snprintf(g_config.data_dir, sizeof g_config.data_dir, "%s", data_override);

    if (files_init(g_config.data_dir, base) != 0) {
        char msg[1400];
        snprintf(msg, sizeof msg, "Could not find the game files (seven.bin).\n\n"
                 "Put the extracted game files (chaos2_aga) in a folder next to the program.%s", "");
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Chaos Engine 2", msg, NULL);
        fprintf(stderr, "%s\n", msg);
        SDL_Quit(); return 1;
    }
    printf("data: %s\n", files_data_dir());

#ifdef COMBINED
    cheats_session(0);
#endif
    if (setjmp(again)) audio_set_paula_source(NULL);          /* (the sound thread reads the memory that is cleared below) */
    g_a500 = !strcmp(g_config.game_mode, "a500") && files_have_a500();
    files_use_a500(g_a500);
    if (host_init() != 0) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Chaos Engine 2", "Some of the game files are missing from the data folder.", NULL);
        SDL_Quit(); return 1;
    }

    static int up;
    if (!up) {
        up = 1;
        input_init(base);
        audio_init();
        if (video_init() != 0) { SDL_Quit(); return 1; }
        perf_freq = SDL_GetPerformanceFrequency();
    }

    { int k = g_config.cpu_speed < 1 ? 1 : g_config.cpu_speed > 8 ? 8 : g_config.cpu_speed; g_cyc_mul = 16u / (u32)k; }
    { extern int g_paula8; g_paula8 = g_config.channels == 8 && !g_interpret; }
    runtime_init();
    chipset_init();
    paula_init();
    if (load_executable() != 0) { shutdown_all(); return 1; }
    scene_reset();
    run_game();
    shutdown_all();
    return 0;
}
