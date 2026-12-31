/* The Chaos Engine (CD32) native port - platform layer entry point.
   Replaces the CD32 system layer at $0000-$06CC of ACHAOS: window/video, 50 Hz timing,
   two controllers on the two CD32 ports, file loading and CD audio. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "doshud.h"
#include "ocsgfx.h"
#include "files.h"
#include "input.h"
#include "audio.h"
#include "cdaudio.h"
#include "video.h"
#include "game.h"
#include "cd32.h"
#include "runtime.h"
#include "m68k.h"

static char ini_path[1024];
static long max_frames = -1;
static const char *shot;
static Uint64 next_deadline, perf_freq;
static int test_screen;
static long shot_every;
static const char *shot_dir = ".";

static void save_shot(void) {
    if (!shot) return;
    extern int g_fb_w;
    SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormatFrom(g_fb, g_fb_w, CD32_FB_H, 32, CD32_FB_W * 4, SDL_PIXELFORMAT_ARGB8888);
    if (sf) { SDL_SaveBMP(sf, shot); SDL_FreeSurface(sf); }
}
static void shutdown_all(void) {
    config_save(&g_config, ini_path);
    cdaudio_shutdown(); audio_shutdown(); input_shutdown(); video_shutdown(); SDL_Quit();
}

#ifdef COMBINED
void cheats_session(int save);
void platform_restart(void) { cheats_session(1); shutdown_all(); shell_restart_game(); }   /* GAME MODE, HUD or WIDESCREEN changed */
void platform_change_game(void) { cheats_session(1); shutdown_all(); shell_change_game(); }   /* the menu's CHANGE GAME */
#endif
void platform_quit(void) { shutdown_all(); exit(0); }   /* the front end's QUIT */
void platform_save_config(void) { config_save(&g_config, ini_path); }   /* the options screen */
void platform_save_path(char *buf, size_t n, int two) {          /* saved games, next to chaos.ini */
    const char *slash = strrchr(ini_path, '/'), *bs = strrchr(ini_path, '\\');
    if (bs && (!slash || bs > slash)) slash = bs;
    int dir = slash ? (int)(slash - ini_path) + 1 : 0;
    snprintf(buf, n, "%.*s%s", dir, ini_path, two ? "save_2p.dat" : "save_1p.dat");
}

/* Called by the runtime at every emulated vertical blank: present the frame the chipset
   just rendered, handle window/controller events and keep to 50 frames per second. */
/* --poke FRAME:ADDR:BYTE (debug): ADDR is relative to the game's A5 when it starts with '+' */
static struct { unsigned long frame; long addr; int rel; unsigned val; } pokes[32]; static int npokes;
/* front-end frame rate: see tools/tall_patches.txt ($5970/$5976) */
static int menu_abb, menu_held;
void menu_vbl_keep(u32 a5) { menu_abb = rd8(a5 + 0xABB); }
void menu_vbl_hold(u32 a5) {
    if (getenv("CHAOS_MENULOG")) { static unsigned long n, set; n++; if (menu_abb) set++; if (n % 100 == 0) printf("menuvbl f%lu %lu/%lu set\n", g_frame, set, n); }
    if (g_config.menu_fps != 25 || !menu_abb) return;
    /* each finished frame is held for 2 VBlanks (at refresh = 60 the front end gets 50 a second, see os_frame) */
    if (++menu_held < 2) wr8(a5 + 0xABB, (u8)menu_abb);   /* keep waiting */
    else menu_held = 0;
}

void platform_frame(void) {
    SDL_Event e;
    { static int on = -1; if (on < 0) on = getenv("CHAOS_PAULALOG") != NULL; if (on && g_frame % 10 == 0) { void paula_log(unsigned long); paula_log(g_frame); } }
    for (int i = 0; i < npokes; i++) if (pokes[i].frame == g_frame) {
        extern u32 doshud_a5(void);
        u32 a = (u32)pokes[i].addr + (pokes[i].rel ? doshud_a5() : 0);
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
    {   /* restarted from the options: through the intro as fast as it goes, the screen black and silent */
        extern int g_skip_intro, g_music_paused; static int was;
        if (g_skip_intro && !was) { was = 1; g_music_paused = 1; memset(g_fb, 0, sizeof(Uint32) * CD32_FB_W * CD32_FB_H); video_present(); }
        if (g_skip_intro) goto quick;
        if (was) { was = 0; g_music_paused = 0; next_deadline = 0; }
    }
    video_present();
quick:
    { static int on = -1; static Uint64 t0; if (on < 0) on = getenv("CHAOS_FPSLOG") != NULL;
      if (on && g_frame % 100 == 0) { Uint64 t = SDL_GetPerformanceCounter(); if (t0) printf("fps f%lu %.1f\n", g_frame, 100.0 * perf_freq / (double)(t - t0)); t0 = t; } }
    if (shot_every > 0 && g_frame % (unsigned long)shot_every == 0 && (!getenv("CHAOS_SHOTFROM") || g_frame >= strtoul(getenv("CHAOS_SHOTFROM"), NULL, 10))) {
        char fn[1200]; snprintf(fn, sizeof fn, "%s/frame_%06lu.bmp", shot_dir, g_frame);
        const char *keep = shot; shot = fn; save_shot(); shot = keep;
    }
    if (max_frames >= 0 && (long)g_frame >= max_frames) {
        if (getenv("CHAOS_MEMDUMP")) { FILE *f = fopen(getenv("CHAOS_MEMDUMP"), "wb"); if (f) { fwrite(mem, 1, CHIP_SIZE, f); fclose(f); } printf("a5=%08X\n", cpu.a[5]); }
#ifdef WATCH
        { extern void watch_report(void); watch_report(); }
#endif
        save_shot(); printf("ran %lu frames\n", g_frame); shutdown_all(); exit(0);
    }
    { extern int g_skip_intro; if (g_skip_intro) return; }
    Uint64 tick = perf_freq / FRAME_HZ, now = SDL_GetPerformanceCounter();
    if (!next_deadline || now > next_deadline + tick * 5) next_deadline = now;
    next_deadline += tick;
    while ((now = SDL_GetPerformanceCounter()) < next_deadline) {
        Uint64 left_ms = (next_deadline - now) * 1000 / perf_freq;
        if (left_ms > 1) SDL_Delay((Uint32)(left_ms - 1));
    }
}

static void usage(void) {
    printf("usage: chaos [--data DIR] [--ini FILE] [--frames N] [--shot FILE.bmp] [--trace] [--test [--track N]]\n");
}

int main(int argc, char **argv) {
    int start_track = 0;
    const char *data_override = NULL, *ini_override = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--data") && i + 1 < argc) data_override = argv[++i];
        else if (!strcmp(argv[i], "--ini") && i + 1 < argc) ini_override = argv[++i];
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) max_frames = atol(argv[++i]);
        else if (!strcmp(argv[i], "--track") && i + 1 < argc) start_track = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i];
        else if (!strcmp(argv[i], "--test")) test_screen = 1;
        else if (!strcmp(argv[i], "--shot-every") && i + 2 < argc) { shot_every = atol(argv[++i]); shot_dir = argv[++i]; }
        else if (!strcmp(argv[i], "--trace")) g_trace++;
        else if (!strcmp(argv[i], "--press") && i + 1 < argc) input_script_add(argv[++i]);
        else if (!strcmp(argv[i], "--poke") && i + 1 < argc && npokes < 32) {
            const char *a = argv[++i]; char *e2; pokes[npokes].frame = strtoul(a, &e2, 10);
            if (*e2 == ':') e2++;
            pokes[npokes].rel = *e2 == '+'; if (*e2 == '+') e2++;
            pokes[npokes].addr = strtol(e2, &e2, 16); if (*e2 == ':') e2++;
            pokes[npokes].val = (unsigned)strtoul(e2, NULL, 16); npokes++;
        }
#ifdef WATCH
        else if (!strcmp(argv[i], "--watch") && i + 2 < argc) { extern u32 watch_lo, watch_hi; watch_lo = (u32)strtoul(argv[++i], 0, 16); watch_hi = (u32)strtoul(argv[++i], 0, 16); }
#endif
        else if (!strcmp(argv[i], "--regdump") && i + 1 < argc) { extern long g_regdump_frame; g_regdump_frame = atol(argv[++i]); }
        else if (!strcmp(argv[i], "--ftrace") && i + 1 < argc) { extern void set_ftrace_frame(long); set_ftrace_frame(atol(argv[++i])); }
        else { usage(); return 1; }
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1;
    }
    char *base = SDL_GetBasePath();

    config_defaults(&g_config);
    if (ini_override) snprintf(ini_path, sizeof ini_path, "%s", ini_override);
    else snprintf(ini_path, sizeof ini_path, "%schaos.ini", base ? base : "");
#ifdef COMBINED
    snprintf(ini_path, sizeof ini_path, "%s", shell_ini_path());
#endif
    if (config_load(&g_config, ini_path) != 0) {
        if (config_save(&g_config, ini_path) == 0) printf("created %s\n", ini_path);
    }
    if (data_override) snprintf(g_config.data_dir, sizeof g_config.data_dir, "%s", data_override);

    if (files_init(g_config.data_dir, base) != 0) {
        char msg[1400];
        snprintf(msg, sizeof msg, "Could not find the CD32 game files (ACHAOS).\n\n"
                 "Copy the files from The Chaos Engine CD32 disc next to the program (or into a folder beside it).%s", "");
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Chaos Engine", msg, NULL);
        fprintf(stderr, "%s\n", msg);
        SDL_Quit(); return 1;
    }
    printf("data: %s\n", files_data_dir());

    char music[1100], found[1100];
    if (g_config.music_dir[0] == '/' || (g_config.music_dir[0] && g_config.music_dir[1] == ':'))
        snprintf(music, sizeof music, "%s", g_config.music_dir);
    else {
        /* music/ inside the data folder, or next to it (data in chaos_cd32/, music/ beside it) */
        char probe[1100]; snprintf(probe, sizeof probe, "%s/%s", g_config.music_dir, "Track02.ogg");
        if (files_find_dir(files_data_dir(), probe, found, sizeof found) == 0) snprintf(music, sizeof music, "%s/%s", found, g_config.music_dir);
        else if (base && files_find_dir(base, probe, found, sizeof found) == 0) snprintf(music, sizeof music, "%s/%s", found, g_config.music_dir);
        else snprintf(music, sizeof music, "%s/%s", files_data_dir(), g_config.music_dir);
    }
    printf("music: %s\n", music);

    input_init(base);
    audio_init();
    cdaudio_init(music);
    {   /* the floppy version's extracted files: ocs_data, or a chaos_ocs folder near the game */
        char probe[1200] = "";
        if (g_config.ocs_data[0]) snprintf(probe, sizeof probe, "%s", g_config.ocs_data);
        else if (files_find_dir(files_data_dir(), "chaos_ocs/brigand.bin", found, sizeof found) == 0 ||
                 (base && files_find_dir(base, "chaos_ocs/brigand.bin", found, sizeof found) == 0))
            snprintf(probe, sizeof probe, "%s/chaos_ocs", found);
        if (!strcmp(g_config.graphics, "ocs")) {
            if (probe[0] && ocsgfx_init(probe) == 0) printf("graphics: ocs (%s)\n", probe);
            else printf("graphics: floppy files not found (set ocs_data) - using the CD32 graphics\n");
        }
    }
    /* graphics = ocs is the floppy version throughout: its Amiga music, and no CD audio */
    if (g_ocs_graphics) {
        extern int g_no_cd_audio; g_no_cd_audio = 1;
        /* the title tune exists only on the floppy version: title.mod in ocs_data or chaos_ocs/ */
        char mod[1200] = "";
        if (g_config.ocs_data[0]) files_resolve_in(g_config.ocs_data, "title.mod", mod, sizeof mod);
        else if (files_find_dir(files_data_dir(), "chaos_ocs/title.mod", found, sizeof found) == 0 ||
                 (base && files_find_dir(base, "chaos_ocs/title.mod", found, sizeof found) == 0)) {
            char dir[1200]; snprintf(dir, sizeof dir, "%s/chaos_ocs", found);
            files_resolve_in(dir, "title.mod", mod, sizeof mod);
        }
        g_amiga_music = 1;                     /* the shop tune comes from the CD32 data itself */
        if (mod[0] && cdaudio_set_title_mod(mod) == 0) printf("music: amiga (title: %s), no CD audio\n", mod);
        else printf("music: amiga shop tune, no CD audio; title.mod not found\n");
    }
    { extern int g_wide; g_wide = g_config.wide != 0; if (g_wide) g_config.tall_view = 2; }
    if (video_init() != 0) { SDL_Quit(); return 1; }
    perf_freq = SDL_GetPerformanceFrequency();

    g_ntsc = g_config.refresh == 60;
    { extern int g_paula8; g_paula8 = 1; g_config.channels = 8; }   /* always the extended channels */
    { extern int g_interp50; g_interp50 = g_config.smooth != 0; }
    { int k = g_config.cpu_speed < 1 ? 1 : g_config.cpu_speed > 8 ? 8 : g_config.cpu_speed; g_cyc_mul = 16u / (u32)k; }
    {   /* controls = modern: the twin stick (src/twinstick.c) */
        extern int g_twin; extern void twin_init(void);
        g_twin = !strcmp(g_config.controls, "modern");
        twin_init();
    }
    { extern int g_tall, g_hud_alpha; g_tall = g_config.tall_view;
      g_hud_alpha = (g_config.hud_opacity < 0 ? 0 : g_config.hud_opacity > 100 ? 100 : g_config.hud_opacity) * 255 / 100; }
    if (!strcmp(g_config.hud, "dos")) {
        if (!g_config.tall_view) printf("hud: hud = dos needs tall_view = 1\n");
        else if (doshud_init(g_config.dos_data, base) == 0) g_hud_style = 1;
    }
    if (!test_screen) {                              /* run the recompiled game */
        runtime_init();
        chipset_init();
        paula_init();
        os_init();
        if (load_executable() != 0) { shutdown_all(); return 1; }
        if (g_ocs_graphics) ocsgfx_read_bases(mem + 0x10000, 0xAA008);   /* ACHAOS image (IMG_BASE/IMG_SIZE) */
        { extern void ocsmenu_init(void); ocsmenu_init(); }
        { extern void wide_init(void); wide_init(); }
#ifdef COMBINED
        { extern int g_skip_intro; g_skip_intro = shell_restarted(); cheats_session(0); }
#endif
        run_game();
        shutdown_all();
        return 0;
    }

    game_init();
    if (start_track) cdaudio_play(start_track);

    /* Fixed 50 Hz game tick (the original runs from a 20 ms lowlevel timer interrupt);
       rendering follows the display refresh. */
    const Uint64 freq = SDL_GetPerformanceFrequency();
    const Uint64 tick = freq / CD32_FRAME_HZ;
    Uint64 last = SDL_GetPerformanceCounter(), acc = 0;
    uint32_t frame = 0;
    int running = 1;
    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            input_handle_event(&e);
            if (e.type == SDL_QUIT) running = 0;
            else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                SDL_Keycode k = e.key.keysym.sym;
                if (k == SDLK_ESCAPE) running = 0;
                else if (k == SDLK_F11 || (k == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT))) video_toggle_fullscreen();
                else game_key(k);
            }
        }
        Uint64 now = SDL_GetPerformanceCounter();
        acc += now - last; last = now;
        if (acc > tick * 5) acc = tick * 5;          /* don't spiral after a stall */
        while (acc >= tick) {
            game_frame(frame++);
            acc -= tick;
            if (max_frames >= 0 && frame >= (uint32_t)max_frames) running = 0;
        }
        game_render();
        Uint64 p0 = SDL_GetPerformanceCounter();
        video_present();
        /* if presenting didn't wait for the display (vsync off or unsupported), yield the CPU */
        if (SDL_GetPerformanceCounter() - p0 < freq / 1000) SDL_Delay(1);
    }

    save_shot();
    printf("ran %u frames\n", frame);
    SDL_free(base);
    shutdown_all();
    return 0;
}
