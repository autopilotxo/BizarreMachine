/* The Chaos Engine 1 and 2 in one program: the window, the settings file, the game selection and the
   change from one game to the other.

   Each game is a whole program of its own (../recomp, ../recomp2). tools/build.sh links each into one
   object in which only ceN_main and the marks at the ends of its variables are visible from outside, so
   the two never meet. Entering a game first puts its variables back to what they were when the program
   was started: every start is a fresh one, as if its own exe had been opened. */
#include "combined.h"
#include <ctype.h>
#include "art.h"
#include "paths.h"
#ifdef GAME_LIBS
#include "build.h"
#endif

#ifndef GAME_LIBS
int ce1_main(int, char **); int ce2_main(int, char **);
#ifdef __APPLE__                                    /* each game's variables are in sections of their own (tools/apart.h) */
#define MARK(name, at, sec) extern char name[] __asm("section$" at "$__DATA$" sec)
MARK(ce1_data_a, "start", "__ce1_data"); MARK(ce1_data_z, "end", "__ce1_data"); MARK(ce1_bss_a, "start", "__ce1_bss"); MARK(ce1_bss_z, "end", "__ce1_bss");
MARK(ce2_data_a, "start", "__ce2_data"); MARK(ce2_data_z, "end", "__ce2_data"); MARK(ce2_bss_a, "start", "__ce2_bss"); MARK(ce2_bss_z, "end", "__ce2_bss");
#else
extern char ce1_data_a[], ce1_data_z[], ce1_bss_a[], ce1_bss_z[];
extern char ce2_data_a[], ce2_data_z[], ce2_bss_a[], ce2_bss_z[];
#endif
#endif

/* ---- memory ---- */
typedef struct Block { struct Block *prev, *next; size_t n; size_t pad; } Block;      /* 32 bytes: data stays 16-aligned */
static Block blocks = { &blocks, &blocks, 0, 0 };
static SDL_SpinLock block_lock;                     /* (the sound thread decodes music) */
void *shell_malloc(size_t n) {
    Block *b = malloc(sizeof(Block) + n);
    if (!b) return NULL;
    SDL_AtomicLock(&block_lock);
    b->n = n; b->next = blocks.next; b->prev = &blocks; blocks.next->prev = b; blocks.next = b;
    SDL_AtomicUnlock(&block_lock);
    return b + 1;
}
void *shell_calloc(size_t n, size_t m) { void *p = shell_malloc(n * m); if (p) memset(p, 0, n * m); return p; }
void shell_free(void *p) {
    if (!p) return;
    Block *b = (Block *)p - 1;
    SDL_AtomicLock(&block_lock); b->prev->next = b->next; b->next->prev = b->prev; SDL_AtomicUnlock(&block_lock);
    free(b);
}
void *shell_realloc(void *p, size_t n) {
    if (!p) return shell_malloc(n);
    void *q = shell_malloc(n);
    if (!q) return NULL;
    size_t o = ((Block *)p - 1)->n;
    memcpy(q, p, o < n ? o : n); shell_free(p);
    return q;
}
static void free_all(void) { while (blocks.next != &blocks) shell_free(blocks.next + 1); }

/* ---- settings ---- */
typedef struct { char *sec, *key, *val, *com; } Entry;
static Entry *ini; static int nini;
static char ini_path[1200];
static const char *const game_sec[3] = { "", "chaos engine 1", "chaos engine 2" };
static char *dup(const char *s) { char *d = malloc(strlen(s) + 1); return strcpy(d, s); }
static Entry *ini_find(const char *sec, const char *key) {
    for (int i = 0; i < nini; i++) if (!strcmp(ini[i].sec, sec) && !strcmp(ini[i].key, key)) return &ini[i];
    return NULL;
}
static void ini_put(const char *sec, const char *key, const char *val, const char *com) {
    Entry *e = ini_find(sec, key);
    if (!e) {
        ini = realloc(ini, sizeof *ini * (size_t)(nini + 1)); e = &ini[nini++];
        e->sec = dup(sec); e->key = dup(key); e->val = NULL; e->com = NULL;
    }
    if (e->val != val) { free(e->val); e->val = dup(val); }
    if (com && (!e->com || strcmp(e->com, com))) { free(e->com); e->com = dup(com); }
}
static int is_shared(const char *key) {
    static const char *const shared[] = { "fullscreen", "resolution", "integer_scaling", "filter", "smooth", "master_volume", "music_volume", "sfx_volume" };
    for (size_t i = 0; i < sizeof shared / sizeof *shared; i++) if (!strcmp(key, shared[i])) return 1;
    return 0;
}
static const char *section_for(int game, const char *section, const char *key) {
    return is_shared(key) ? section : game_sec[game];           /* (a key is in one section only, so these are flat) */
}
/* what the options screens can change, without the shared ones */
static int editable(const char *sec, const char *key) {
    static const char *const keys[2][24] = {
        { "wide", "graphics", "hud", "controls", "pad_red", "pad_blue", "pad_yellow", "pad_green", "pad_swap", "pad_forward", "pad_reverse",
          "pad_play", "twin_up", "twin_down", "twin_left", "twin_right", "twin_special", "twin_modifier", "twin_swap" },
        { "wide", "split", "game_mode", "controls", "pad_fire", "pad_special", "pad_cycle", "pad_pause",
          "twin_up", "twin_down", "twin_left", "twin_right", "twin_fire", "twin_special", "twin_cycle" } };
    int g = !strcmp(sec, game_sec[1]) ? 0 : !strcmp(sec, game_sec[2]) ? 1 : -1;
    if (g < 0) return !strcmp(sec, "video") || !strcmp(sec, "audio") ? is_shared(key) : 0;
    for (int i = 0; i < 24 && keys[g][i]; i++) if (!strcmp(key, keys[g][i])) return 1;
    return 0;
}
const char *shell_ini_path(void) { return ini_path; }
const char *shell_ini_get(int game, const char *section, const char *key) {
    Entry *e = ini_find(section_for(game, section, key), key);
    return e ? e->val : NULL;
}
void shell_ini_set(int game, const char *section, const char *key, const char *value, const char *comment) {
    const char *sec = section_for(game, section, key);
    if (editable(sec, key)) ini_put(sec, key, value, comment);
}
int shell_ini_write(void) {
    static const char *const order[] = { "video", "audio", "chaos engine 1", "chaos engine 2" };
    FILE *f = fopen(ini_path, "w");
    if (!f) return -1;
    fprintf(f, "; The Chaos Engine 1 & 2 settings: [video] and [audio] are for both games\n");
    for (int s = 0; s < 4; s++) {
        fprintf(f, "\n[%s]\n", order[s]);
        for (int i = 0; i < nini; i++) if (!strcmp(ini[i].sec, order[s])) {
            if (ini[i].com) fprintf(f, "; %s\n", ini[i].com);
            fprintf(f, "%s = %s\n", ini[i].key, ini[i].val);
        }
    }
    fclose(f);
    return 0;
}
static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}
/* game 0: ChaosEngine.ini; 1, 2: the settings of chaos.exe / chaos2.exe, for what isn't set yet */
static int ini_read(const char *path, int game) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[2048], sec[64] = "";
    while (fgets(line, sizeof line, f)) {
        char *s = trim(line);
        if (!*s || *s == ';' || *s == '#') continue;
        if (*s == '[') { char *e = strchr(s, ']'); if (e) *e = 0; snprintf(sec, sizeof sec, "%s", trim(s + 1)); continue; }
        char *eq = strchr(s, '='); if (!eq) continue;
        *eq = 0;
        char *k = trim(s), *v = trim(eq + 1);
        const char *to = game ? section_for(game, sec, k) : sec;
        if (editable(to, k) && (!game || !ini_find(to, k))) ini_put(to, k, v, NULL);
    }
    fclose(f);
    return 0;
}
static void ini_open(const char *base) {
    char p[1300]; int dir = 0;
    if (!ini_path[0]) snprintf(ini_path, sizeof ini_path, "%sChaosEngine.ini", base ? base : "");
    if (ini_read(ini_path, 0) == 0) return;
    for (int i = 0; ini_path[i]; i++) if (ini_path[i] == '/' || ini_path[i] == '\\') dir = i + 1;
    snprintf(p, sizeof p, "%.*schaos2.ini", dir, ini_path); if (ini_read(p, 2) == 0) printf("settings taken from chaos2.ini\n");
    snprintf(p, sizeof p, "%.*schaos.ini", dir, ini_path);  if (ini_read(p, 1) == 0) printf("settings taken from chaos.ini\n");
}
static int ini_int(const char *sec, const char *key, int def) { Entry *e = ini_find(sec, key); return e && *e->val ? atoi(e->val) : def; }
static const char *ini_str(const char *sec, const char *key) { Entry *e = ini_find(sec, key); return e ? e->val : ""; }

/* ---- the window ---- */
static SDL_Window *win; static SDL_Renderer *ren;
SDL_Window *shell_create_window(const char *title, int x, int y, int w, int h, Uint32 flags) {
    if (win) SDL_SetWindowTitle(win, title);
    else win = SDL_CreateWindow(title, x, y, w, h, flags);
    return win;
}
SDL_Renderer *shell_create_renderer(SDL_Window *w, int index, Uint32 flags) {
    if (!ren) ren = SDL_CreateRenderer(w, index, flags);
    return ren;
}
void shell_exit(int code) {
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
    SDL_Quit();
    exit(code);
}

/* ---- the game selection ---- */
#define VIEW_W 426                                  /* the picture has the size of the games' menus: 320 x 200 of 426 x 240 */
#define VIEW_H 240
static int open_window(void) {                      /* as the games' video_init() */
    int fs = ini_int("video", "fullscreen", 1), w, h, k = 1;
    if (!win) {
        SDL_Rect u;
        if (sscanf(ini_str("video", "resolution"), "%dx%d", &w, &h) != 2 || w < 320 || h < 200) {
            if (SDL_GetDisplayUsableBounds(0, &u) == 0) while ((k + 1) * VIEW_H <= u.h * 0.9 && (k + 1) * VIEW_W <= u.w * 0.95) k++;
            w = k * VIEW_W; h = k * VIEW_H;
        }
        shell_create_window("The Chaos Engine", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, w, h,
                            SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (fs == 1 ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
        if (!win) return -1;
        if (fs == 2) {
            SDL_DisplayMode want = {0}, got;
            int d = SDL_GetWindowDisplayIndex(win); if (d < 0) d = 0;
            if (sscanf(ini_str("video", "resolution"), "%dx%d", &want.w, &want.h) != 2) { SDL_GetDesktopDisplayMode(d, &want); want.refresh_rate = 0; want.format = 0; }
            if (SDL_GetClosestDisplayMode(d, &want, &got)) SDL_SetWindowDisplayMode(win, &got);
            SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN);
        }
    }
    SDL_SetWindowTitle(win, "The Chaos Engine");
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, 0);
    SDL_ShowCursor(fs ? SDL_DISABLE : SDL_ENABLE);
    return ren ? 0 : -1;
}

/* The light: that of the first game's EXIT button when it is selected, here in the round window above the
   button of the selected game. '.' = as in the picture. The left one is the right one mirrored. */
static const char *const lamp[7] = { ".rrrrr.", "rgGGGgr", "rGGhGGr", "rGGGGGr", "rGGGGGr", "rgGGGg.", ".rrrr.." };
static void draw(Uint32 *px, int sel) {
    for (int i = 0; i < 64000; i++) px[i] = 0xFF000000u | art_pal[art_px[i]];
    for (int r = 0; r < 7; r++) for (int c = 0; c < 7; c++) {
        char l = lamp[r][c];
        Uint32 v = l == 'r' ? 0x7F2B00 : l == 'g' ? 0x3B6357 : l == 'G' ? 0x00B300 : l == 'h' ? 0xF3F3A3 : 0;
        if (v) px[(169 + r) * 320 + (sel == 1 ? 13 - c : 306 + c)] = 0xFF000000u | v;
    }
}

/* the first game's menu sound, from the player's own copy: 2,028 samples in SHOP.INS, played at 18.8 kHz with a falling volume */
#define CLICK_AT 78140
#define CLICK_N 2028
static signed char click[CLICK_N]; static int click_n;
static float volume; static double snd_at = -1;
static void load_click(void) {
    char p[1300]; path_in(p, sizeof p, "chaos1_cd32/SHOP.INS"); SDL_RWops *f = SDL_RWFromFile(p, "rb"); click_n = 0;
    if (!f) return;
    if (SDL_RWsize(f) == 94742 && SDL_RWseek(f, CLICK_AT, RW_SEEK_SET) == CLICK_AT) click_n = (int)SDL_RWread(f, click, 1, CLICK_N);
    SDL_RWclose(f);
}
static void sound(void *ud, Uint8 *stream, int len) {
    (void)ud; short *o = (short *)stream;
    for (int i = 0; i < len / 2; i++) {
        o[i] = 0;
        if (snd_at < 0 || snd_at >= click_n - 1) continue;
        int k = (int)snd_at; double x = click[k] + (click[k + 1] - click[k]) * (snd_at - k), vol = 29 - 7 * snd_at / CLICK_N;
        o[i] = (short)(x / 128 * vol / 64 * 0.5 * 32767 * volume); snd_at += 18840.0 / 24000;
    }
}

#ifdef __APPLE__
#define FULLSCREEN_KEY KMOD_GUI
#else
#define FULLSCREEN_KEY KMOD_ALT
#endif
enum { IN_LEFT = 1, IN_RIGHT = 2, IN_FIRE = 4 };
static unsigned held(SDL_GameController **pads, int n) {
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    unsigned v = 0;
    if (k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_A]) v |= IN_LEFT;
    if (k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_D]) v |= IN_RIGHT;
#ifdef __APPLE__
    int alt = k[SDL_SCANCODE_LGUI] || k[SDL_SCANCODE_RGUI];
    if (k[SDL_SCANCODE_LALT] || k[SDL_SCANCODE_RALT]) v |= IN_FIRE;       /* the games' fire keys */
#else
    int alt = k[SDL_SCANCODE_LALT] || k[SDL_SCANCODE_RALT];
#endif
    if ((k[SDL_SCANCODE_RETURN] && !alt) || k[SDL_SCANCODE_KP_ENTER] || k[SDL_SCANCODE_SPACE] || k[SDL_SCANCODE_LCTRL] || k[SDL_SCANCODE_RCTRL]) v |= IN_FIRE;
    for (int i = 0; i < n; i++) {
        if (!pads[i]) continue;
        int x = SDL_GameControllerGetAxis(pads[i], SDL_CONTROLLER_AXIS_LEFTX);
        if (x < -16000 || SDL_GameControllerGetButton(pads[i], SDL_CONTROLLER_BUTTON_DPAD_LEFT)) v |= IN_LEFT;
        if (x > 16000 || SDL_GameControllerGetButton(pads[i], SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) v |= IN_RIGHT;
        if (SDL_GameControllerGetButton(pads[i], SDL_CONTROLLER_BUTTON_A) || SDL_GameControllerGetButton(pads[i], SDL_CONTROLLER_BUTTON_START)) v |= IN_FIRE;
    }
    return v;
}
static const char *shot_dir;                        /* --selshots DIR (tests) */
static void present(SDL_Texture *tex, const Uint32 *px, double light) {
    int ow, oh, oy = 0;
    SDL_GetRendererOutputSize(ren, &ow, &oh);
    if (ow * 10 > oh * 159 && ow * 10 < oh * 161) { int bh = ow * 9 / 16; oy = (oh - bh) / 2; oh = bh; }        /* 16:10, as in the games */
    double s = (double)oh / VIEW_H; if (s * VIEW_W > ow) s = (double)ow / VIEW_W;
    if (ini_int("video", "integer_scaling", 1) && s >= 1) s = (int)s;
    int w = (int)(320 * s + 0.5), h = (int)(200 * s + 0.5);
    SDL_Rect dst = { (ow - w) / 2, oy + (oh - h) / 2, w, h };
    Uint8 m = (Uint8)(light * 255 + 0.5);
    SDL_UpdateTexture(tex, NULL, px, 320 * 4);
    SDL_SetTextureColorMod(tex, m, m, m);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, &dst);
    if (shot_dir) {
        static int n; char fn[1200]; SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormat(0, ow, oh + 2 * oy, 32, SDL_PIXELFORMAT_ARGB8888);
        if (sf && SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_ARGB8888, sf->pixels, sf->pitch) == 0) { snprintf(fn, sizeof fn, "%s/sel_%04d.bmp", shot_dir, n++); SDL_SaveBMP(sf, fn); }
        SDL_FreeSurface(sf);
    }
    SDL_RenderPresent(ren);
}
#define PADS 8
static void open_pads(SDL_GameController **pads, int *n) {
    for (int i = 0; i < *n; i++) if (pads[i]) SDL_GameControllerClose(pads[i]);
    *n = 0;
    for (int i = 0; i < SDL_NumJoysticks() && *n < PADS; i++) if (SDL_IsGameController(i) && (pads[*n] = SDL_GameControllerOpen(i))) ++*n;
}

/* 1 or 2, 0 = close the program. `script` (tests): L, R, F(ire), Q, . (nothing), a tenth of a second each */
static int select_game(int sel, const char **script) {
    static Uint32 px[64000];
    SDL_GameController *pads[PADS]; int npads = 0, chosen = -1;
    if (open_window() != 0) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Chaos Engine", SDL_GetError(), NULL); return 0; }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, strcmp(ini_str("video", "filter"), "linear") == 0 ? "1" : "0");
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 320, 200);
    SDL_AudioSpec want = {0}; want.freq = 24000; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 512; want.callback = sound;
    load_click(); snd_at = -1; volume = ini_int("audio", "master_volume", 100) / 100.f * ini_int("audio", "sfx_volume", 100) / 100.f;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    if (dev) SDL_PauseAudioDevice(dev, 0);
    open_pads(pads, &npads);
    unsigned last = ~0u;                            /* what is held on the way in doesn't count until it is let go */
    double light = 0; Uint64 freq = SDL_GetPerformanceFrequency(), t0 = SDL_GetPerformanceCounter(), next = t0;
    double clock = 0; int scripted = -1;
    while (chosen < 0 || light > 0) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) chosen = 0;
            else if (e.type == SDL_CONTROLLERDEVICEADDED || e.type == SDL_CONTROLLERDEVICEREMOVED) open_pads(pads, &npads);
            else if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                SDL_Keycode k = e.key.keysym.sym;
                if (k == SDLK_F11 || (k == SDLK_RETURN && (e.key.keysym.mod & FULLSCREEN_KEY))) {
                    int fs = (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0;
                    SDL_SetWindowFullscreen(win, fs ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP); SDL_ShowCursor(fs ? SDL_ENABLE : SDL_DISABLE);
                    ini_put("video", "fullscreen", fs ? "0" : "1", NULL);
                } else if (k == SDLK_ESCAPE && chosen < 0) chosen = 0;
            }
        }
        unsigned in = held(pads, npads);
        if (*script && chosen < 0) {
            if (scripted < 0) scripted = 0;
            if (clock >= 0.1 * (scripted + 1)) { char c = **script; if (c) ++*script; else { chosen = 0; } scripted++;
                in = c == 'L' ? IN_LEFT : c == 'R' ? IN_RIGHT : c == 'F' ? IN_FIRE : 0; last = 0; if (c == 'Q') chosen = 0; }
        }
        unsigned edge = in & ~last; last = in;
        if (chosen < 0) {
            if (edge & IN_LEFT) sel = 1;
            if (edge & IN_RIGHT) sel = 2;
            if (edge & IN_FIRE) { chosen = sel; if (dev) { SDL_LockAudioDevice(dev); snd_at = 0; SDL_UnlockAudioDevice(dev); } }
        }
        Uint64 now = SDL_GetPerformanceCounter(); double dt = (double)(now - t0) / (double)freq; t0 = now; clock += dt;
        if (dt > 0.05) dt = 0.05;
        light += chosen < 0 ? dt * 4 : -dt * 3;     /* in within a quarter, out within a third of a second */
        if (light > 1) light = 1;
        if (light < 0) light = 0;
        draw(px, sel);
        present(tex, px, light);
        next += freq / 60; now = SDL_GetPerformanceCounter();      /* (when presenting doesn't wait for the screen) */
        if (next < now) next = now; else if (next - now > freq / 500) SDL_Delay((Uint32)((next - now) * 1000 / freq));
    }
    if (dev) SDL_CloseAudioDevice(dev);
    for (int i = 0; i < npads; i++) SDL_GameControllerClose(pads[i]);
    if (tex) SDL_DestroyTexture(tex);
    return chosen;
}

/* ---- the games ---- */
static shell_jmp_buf back;
#ifdef GAME_LIBS
static void *loaded;                                 /* the library of the game that is running */
#endif
static int again, restarted, session[3][16];
static int came_back;
void shell_change_game(void) { came_back = 1; shell_longjmp(back); }
void shell_restart_game(void) { again = came_back = 1; shell_longjmp(back); }
int  shell_restarted(void) { return restarted; }
int *shell_session(int game) { return session[game]; }
#define VISITS 8                                    /* (tests) --ce1 or --ce2 again: arguments for the next time it is started */
static char *args[3][VISITS][256]; static int nargs[3][VISITS], visits[3], visit[3];

#ifdef GAME_LIBS
static const ShellApi api = { shell_has, shell_malloc, shell_calloc, shell_realloc, shell_free, shell_create_window, shell_create_renderer, shell_base_path,
    shell_exit, shell_change_game, shell_restart_game, shell_restarted, shell_session, shell_ini_path, shell_ini_get, shell_ini_set, shell_ini_write };
/* A library that is loaded again starts afresh. (Should the system have kept it in memory, it says so, and a copy of the file is loaded.) */
static void run_game(int g, int argc, char **argv) {
    static void *lib; char p[1300];                 /* static: play() comes back here from the middle of the game */
    if (!win && open_window()) return;
    if (!build_game(g, win, ren, p, sizeof p)) return;
    for (int again_ = 0; again_ < 2; again_++) {
        lib = SDL_LoadObject(p);
        int (*start)(const ShellApi *, int, char **) = lib ? (int (*)(const ShellApi *, int, char **))SDL_LoadFunction(lib, "game_start") : NULL;
        if (!start) {
            char m[1000]; snprintf(m, sizeof m, "The game's library can't be loaded.\n\n%s\n\nIt will be made again at the next start.", SDL_GetError());
            build_forget(g); SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The Chaos Engine", m, win); return;
        }
        loaded = lib;
        if (start(&api, argc, argv) != GAME_USED) return;
        SDL_UnloadObject(lib); loaded = NULL;
        if (!build_copy(g, p, sizeof p)) return;
    }
}
static void leave_game(int g) { (void)g; if (loaded) SDL_UnloadObject(loaded); loaded = NULL; }
static void enter_game(int g) { (void)g; }
#else
static struct { int (*run)(int, char **); char *da, *dz, *ba, *bz; char *keep; } games[3] = {
    { 0 }, { ce1_main, ce1_data_a, ce1_data_z, ce1_bss_a, ce1_bss_z, NULL }, { ce2_main, ce2_data_a, ce2_data_z, ce2_bss_a, ce2_bss_z, NULL } };
static void enter_game(int g) {
    size_t n = (size_t)(games[g].dz - games[g].da);
    if (!games[g].keep) { games[g].keep = malloc(n); memcpy(games[g].keep, games[g].da, n); }          /* first time */
    else { memcpy(games[g].da, games[g].keep, n); memset(games[g].ba, 0, (size_t)(games[g].bz - games[g].ba)); }
}
static void run_game(int g, int argc, char **argv) { games[g].run(argc, argv); }
static void leave_game(int g) { (void)g; }
#endif
static void play(int g) {
    int v = visit[g]; if (visit[g] < visits[g] - 1) visit[g]++;
    enter_game(g);
    if (!shell_setjmp(back)) run_game(g, nargs[g][v], args[g][v]);       /* returns if it can't start (it has said why) */
    leave_game(g);
    free_all();
    SDL_FlushEvents(SDL_KEYDOWN, SDL_KEYUP);
}

int main(int argc, char **argv) {
    int to = 0; const char *script = NULL; static int start;
    for (int g = 1; g < 3; g++) for (int v = 0; v < VISITS; v++) { args[g][v][0] = argv[0]; nargs[g][v] = 1; }
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--ce1")) { to = 1; if (visits[1] < VISITS) visits[1]++; if (!start) start = 1; }           /* start this game at once; what follows is for it */
        else if (!strcmp(argv[i], "--ce2")) { to = 2; if (visits[2] < VISITS) visits[2]++; if (!start) start = 2; }
        else if (!strcmp(argv[i], "--select") && i + 1 < argc) { script = argv[++i]; start = -1; }
        else if (!strcmp(argv[i], "--selshots") && i + 1 < argc) shot_dir = argv[++i];
        else if (!strcmp(argv[i], "--ini") && i + 1 < argc) snprintf(ini_path, sizeof ini_path, "%s", argv[++i]);
        else if (to && nargs[to][visits[to] - 1] < 255) { int v = visits[to] - 1; args[to][v][nargs[to][v]++] = argv[i]; }
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER) != 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    char *base = shell_base_path();
    if (base) { char p[1200]; snprintf(p, sizeof p, "%sgamecontrollerdb.txt", base); SDL_GameControllerAddMappingsFromFile(p); }
    ini_open(base);
    int have1 = shell_has(HAS_CE1), have2 = shell_has(HAS_CE2);
    if (!have1 && !have2) {                         /* nothing to play yet */
        static const SDL_MessageBoxButtonData b[] = { { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Open Setup" }, { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Close" } };
        SDL_MessageBoxData m = { SDL_MESSAGEBOX_INFORMATION, NULL, "The Chaos Engine", "The game files aren't here yet.\n\nThe setup program takes them from your own copies of the games.", 2, b, NULL };
        int hit = 0; if (!getenv("CHAOS_NOBOX") && SDL_ShowMessageBox(&m, &hit) == 0 && hit == 1) path_launch("ChaosEngineSetup");
        fprintf(stderr, "no game files in %s\n", base ? base : "."); SDL_Quit(); return 1;
    }
    for (;;) {
        static int last = 1;                        /* the light is on the game that was left */
        if (!have1 || !have2) start = have1 ? 1 : 2;            /* only one game: no selection */
        int g = start > 0 ? start : select_game(last, &script);
        if (!g) break;
        last = g; start = 0;
        shell_ini_write();
        restarted = 0;
        do { again = 0; came_back = 0; play(last); restarted = 1; } while (again);
        if (!came_back && (!have1 || !have2)) break;            /* it couldn't start, and there is no other */
    }
    shell_ini_write();
    shell_exit(0);
    return 0;
}
