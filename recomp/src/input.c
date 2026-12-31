#include "input.h"
#include "config.h"
#include "cd32.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define MAX_PADS 8
typedef struct { SDL_GameController *gc; SDL_JoystickID id; } Pad;
static Pad pads[MAX_PADS];          /* in connection order; pads[0] = player 1, pads[1] = player 2 */
static int npads;

enum { B_RED, B_BLUE, B_YELLOW, B_GREEN, B_FWD, B_REV, B_PLAY, B_N };
/* a pad control: an SDL button, or PAD_LT / PAD_RT for the triggers; PAD_NONE = unbound */
#define PAD_LT   (SDL_CONTROLLER_BUTTON_MAX + 0)
#define PAD_RT   (SDL_CONTROLLER_BUTTON_MAX + 1)
#define PAD_NONE (-1)
static int padmap[B_N];
static int padswap;                       /* pad_swap: swap specials (src/twinstick.c, specials_frame) */
enum { T_UP, T_DOWN, T_LEFT, T_RIGHT, T_SPECIAL, T_MODIFIER, T_SWAP, T_N };
static int twinmap[T_N];                  /* controls = modern */
static int pad_down(SDL_GameController *gc, int code) {
    if (code == PAD_LT) return SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000;
    if (code == PAD_RT) return SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000;
    return code >= 0 && SDL_GameControllerGetButton(gc, (SDL_GameControllerButton)code);
}
static SDL_Scancode keys[2][4 + B_N];   /* up down left right + buttons */

uint32_t input_compose(const PadState *s) {
    if (!s->present) return JP_TYPE_NOTAVAIL;
    uint32_t v = JP_TYPE_GAMECTLR;
    if (s->up && !s->down)    v |= JPF_JOY_UP;
    if (s->down && !s->up)    v |= JPF_JOY_DOWN;
    if (s->left && !s->right) v |= JPF_JOY_LEFT;
    if (s->right && !s->left) v |= JPF_JOY_RIGHT;
    if (s->red)    v |= JPF_BUTTON_RED;
    if (s->blue)   v |= JPF_BUTTON_BLUE;
    if (s->yellow) v |= JPF_BUTTON_YELLOW;
    if (s->green)  v |= JPF_BUTTON_GREEN;
    if (s->fwd)    v |= JPF_BUTTON_FORWARD;
    if (s->rev)    v |= JPF_BUTTON_REVERSE;
    if (s->play)   v |= JPF_BUTTON_PLAY;
    return v;
}

static int btn(const char *name, int fallback) {
    if (!name[0]) return PAD_NONE;
    if (!strcmp(name, "lefttrigger")) return PAD_LT;
    if (!strcmp(name, "righttrigger")) return PAD_RT;
    SDL_GameControllerButton b = SDL_GameControllerGetButtonFromString(name);
    if (b == SDL_CONTROLLER_BUTTON_INVALID) { fprintf(stderr, "chaos.ini: unknown controller button '%s'\n", name); return fallback; }
    return b;
}
static SDL_Scancode key(const char *name) {
    SDL_Scancode k = SDL_GetScancodeFromName(name);
    if (k == SDL_SCANCODE_UNKNOWN && *name) fprintf(stderr, "chaos.ini: unknown key '%s'\n", name);
    return k;
}

static void open_pad(int index) {
    if (npads >= MAX_PADS || !SDL_IsGameController(index)) return;
    SDL_GameController *gc = SDL_GameControllerOpen(index);
    if (!gc) return;
    SDL_JoystickID id = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(gc));
    for (int i = 0; i < npads; i++) if (pads[i].id == id) { SDL_GameControllerClose(gc); return; }
    pads[npads].gc = gc; pads[npads].id = id; npads++;
    printf("controller %d: %s\n", npads, SDL_GameControllerName(gc));
}

/* the pad bindings from g_config (start-up, and after the controls screen) */
void input_reload_pad(void) {
    const Config *c = &g_config;
    padmap[B_RED] = btn(c->pad_red, SDL_CONTROLLER_BUTTON_A);
    padmap[B_BLUE] = btn(c->pad_blue, SDL_CONTROLLER_BUTTON_B);
    padmap[B_YELLOW] = btn(c->pad_yellow, SDL_CONTROLLER_BUTTON_Y);
    padmap[B_GREEN] = btn(c->pad_green, SDL_CONTROLLER_BUTTON_X);
    padswap = btn(c->pad_swap, SDL_CONTROLLER_BUTTON_BACK);
    padmap[B_FWD] = btn(c->pad_forward, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
    padmap[B_REV] = btn(c->pad_reverse, SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
    padmap[B_PLAY] = btn(c->pad_play, SDL_CONTROLLER_BUTTON_START);
    twinmap[T_UP] = btn(c->twin_up, SDL_CONTROLLER_BUTTON_Y);
    twinmap[T_DOWN] = btn(c->twin_down, SDL_CONTROLLER_BUTTON_A);
    twinmap[T_LEFT] = btn(c->twin_left, SDL_CONTROLLER_BUTTON_X);
    twinmap[T_RIGHT] = btn(c->twin_right, SDL_CONTROLLER_BUTTON_B);
    twinmap[T_SPECIAL] = btn(c->twin_special, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
    twinmap[T_MODIFIER] = btn(c->twin_modifier, SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
    twinmap[T_SWAP] = btn(c->twin_swap, SDL_CONTROLLER_BUTTON_BACK);
}

/* the controls screen: a pad button (or trigger) newly pressed on any pad, as its chaos.ini name;
   NULL if none. The d-pad is left out (it moves through the menu). */
const char *input_capture(void) {
    static Uint8 was[MAX_PADS][SDL_CONTROLLER_BUTTON_MAX + 2];
    const char *got = NULL;
    for (int i = 0; i < npads; i++)
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX + 2; b++) {
            if (b >= SDL_CONTROLLER_BUTTON_DPAD_UP && b <= SDL_CONTROLLER_BUTTON_DPAD_RIGHT) continue;
            Uint8 d = (Uint8)pad_down(pads[i].gc, b);
            if (d && !was[i][b] && !got)
                got = b == PAD_LT ? "lefttrigger" : b == PAD_RT ? "righttrigger" : SDL_GameControllerGetStringForButton((SDL_GameControllerButton)b);
            was[i][b] = d;
        }
    return got;
}
void input_capture_reset(void) { while (input_capture()) { } }

void input_init(const char *db_dir) {
    const Config *c = &g_config;
    char path[1024];
    if (db_dir) {                                  /* optional community mappings */
        snprintf(path, sizeof path, "%s/gamecontrollerdb.txt", db_dir);
        int n = SDL_GameControllerAddMappingsFromFile(path);
        if (n > 0) printf("loaded %d controller mappings\n", n);
    }
    input_reload_pad();
    const char *k1[] = { c->p1_up, c->p1_down, c->p1_left, c->p1_right, c->p1_red, c->p1_blue, c->p1_yellow, c->p1_green, c->p1_forward, c->p1_reverse, c->p1_play };
    const char *k2[] = { c->p2_up, c->p2_down, c->p2_left, c->p2_right, c->p2_red, c->p2_blue, c->p2_yellow, c->p2_green, c->p2_forward, c->p2_reverse, c->p2_play };
    for (int i = 0; i < 4 + B_N; i++) { keys[0][i] = key(k1[i]); keys[1][i] = key(k2[i]); }
    for (int i = 0; i < SDL_NumJoysticks(); i++) open_pad(i);
}

void input_shutdown(void) {
    for (int i = 0; i < npads; i++) SDL_GameControllerClose(pads[i].gc);
    npads = 0;
}

void input_handle_event(const SDL_Event *e) {
    if (e->type == SDL_CONTROLLERDEVICEADDED) open_pad(e->cdevice.which);
    else if (e->type == SDL_CONTROLLERDEVICEREMOVED) {
        for (int i = 0; i < npads; i++) if (pads[i].id == e->cdevice.which) {
            printf("controller %d disconnected\n", i + 1);
            SDL_GameControllerClose(pads[i].gc);
            memmove(&pads[i], &pads[i + 1], (size_t)(npads - i - 1) * sizeof(Pad));
            npads--; break;
        }
    }
}

extern unsigned long g_frame;
int input_pad_count(void) { return npads; }

/* pad_swap held on the controller of CD32 port `port` */
int input_swap_held(int port) {
    int player = (port == 1) ? 0 : 1;
    if (g_config.swap_players) player ^= 1;
    { static const char *t; static int init; if (!init) { init = 1; t = getenv("CHAOS_SWAPAT"); }   /* testing */
      if (t && port == 1 && g_frame >= strtoul(t, NULL, 10) && g_frame < strtoul(t, NULL, 10) + 3) return 1; }
    int code = !strcmp(g_config.controls, "modern") ? twinmap[T_SWAP] : padswap;
    if (player >= npads || code == PAD_NONE) return 0;
    return pad_down(pads[player].gc, code);
}
const char *input_pad_name(int player) { return player < npads ? SDL_GameControllerName(pads[player].gc) : NULL; }

static void read_player(int player, PadState *s, int pad_buttons) {
    memset(s, 0, sizeof *s);
    const Uint8 *ks = SDL_GetKeyboardState(NULL);
    const SDL_Scancode *k = keys[player];
    int *dst[] = { &s->up, &s->down, &s->left, &s->right, &s->red, &s->blue, &s->yellow, &s->green, &s->fwd, &s->rev, &s->play };
    for (int i = 0; i < 4 + B_N; i++) if (k[i] != SDL_SCANCODE_UNKNOWN && ks[k[i]]) *dst[i] = 1;
    s->present = 1;                       /* keyboard always counts as a connected CD32 pad */
    if (player < npads) {
        SDL_GameController *gc = pads[player].gc;
        int dz = g_config.deadzone;
        int ax = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
        int ay = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
        s->up    |= SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP) || ay < -dz;
        s->down  |= SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ay > dz;
        s->left  |= SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || ax < -dz;
        s->right |= SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || ax > dz;
        for (int i = 0; i < B_N; i++) if ((pad_buttons || i == B_PLAY) && pad_down(gc, padmap[i])) *dst[4 + i] = 1;
    }
}

/* scripted input for headless testing: --press FRAME:PORT:HEXBITS:FRAMES */
#define MAX_SCRIPT 64
static struct { unsigned long frame, len; int port; uint32_t bits; } script[MAX_SCRIPT];
static int nscript;
extern unsigned long g_frame;
void input_script_add(const char *spec) {
    unsigned long f, l; int p; unsigned int b;
    if (nscript < MAX_SCRIPT && sscanf(spec, "%lu:%d:%x:%lu", &f, &p, &b, &l) == 4) {
        script[nscript].frame = f; script[nscript].port = p; script[nscript].bits = b; script[nscript].len = l; nscript++;
    }
}
static uint32_t scripted(int port) {
    uint32_t v = 0;
    for (int i = 0; i < nscript; i++)
        if (script[i].port == port && g_frame >= script[i].frame && g_frame < script[i].frame + script[i].len) v |= script[i].bits;
    return v;
}

static int player_of_port(int port) {
    /* default: player 1 on port 1 (joystick port), player 2 on port 0 (mouse port) */
    int player = (port == 1) ? 0 : 1;
    if (g_config.swap_players) player ^= 1;
    return player;
}

/* controls = modern: in gameplay the face buttons and shoulders are read by src/twinstick.c,
   Select presses green + yellow (swap specials) and LB held stops the stick moving */
int twin_in_game(void);
void input_modern(int port, ModernPad *m) {
    memset(m, 0, sizeof *m);
    int player = player_of_port(port);
    const Uint8 *ks = SDL_GetKeyboardState(NULL);
    const SDL_Scancode *k = keys[player];
    int dirs[4] = { 0 };
    for (int i = 0; i < 4; i++) if (k[i] != SDL_SCANCODE_UNKNOWN && ks[k[i]]) dirs[i] = 1;
    if (player < npads) {
        SDL_GameController *gc = pads[player].gc;
        int dz = g_config.deadzone;
        int ax = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
        int ay = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
        dirs[0] |= SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP) || ay < -dz;
        dirs[1] |= SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ay > dz;
        dirs[2] |= SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || ax < -dz;
        dirs[3] |= SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || ax > dz;
        if (pad_down(gc, twinmap[T_UP])) m->aim |= 1;
        if (pad_down(gc, twinmap[T_DOWN])) m->aim |= 2;
        if (pad_down(gc, twinmap[T_LEFT])) m->aim |= 4;
        if (pad_down(gc, twinmap[T_RIGHT])) m->aim |= 8;
        /* right stick: 8 directions, 22.5 degrees either side */
        int rx = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTX);
        int ry = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTY);
        int rdz = dz > 12000 ? dz : 12000;
        if ((long)rx * rx + (long)ry * ry > (long)rdz * rdz) {
            long ax2 = rx < 0 ? -rx : rx, ay2 = ry < 0 ? -ry : ry;   /* tan 22.5 = 0.414 */
            if (ay2 * 1000 > ax2 * 414) m->stick_aim |= ry < 0 ? 1 : 2;
            if (ax2 * 1000 > ay2 * 414) m->stick_aim |= rx < 0 ? 4 : 8;
        }
        m->lb = pad_down(gc, twinmap[T_MODIFIER]);
        m->rb = pad_down(gc, twinmap[T_SPECIAL]);
        m->sel = pad_down(gc, twinmap[T_SWAP]);
    }
    {   /* testing: CHAOS_TWINAIM=FRAME:AIM[:RB[:LB[:DIRS]]],... (player 1's pad from FRAME on) */
        static const char *spec; static int init;
        if (!init) { init = 1; spec = getenv("CHAOS_TWINAIM"); }
        if (spec && player == 0) {
            const char *q = spec; unsigned long f; int a, rb, lb, dm;
            while (*q) {
                rb = lb = dm = 0;
                if (sscanf(q, "%lu:%x:%d:%d:%x", &f, (unsigned *)&a, &rb, &lb, (unsigned *)&dm) < 2) break;
                if (g_frame >= f) { m->aim = a; m->rb = rb; m->lb = lb; if (dm) { for (int i = 0; i < 4; i++) dirs[i] = dm >> i & 1; } }
                q = strchr(q, ','); if (!q) break; q++;
            }
        }
    }
    m->up = dirs[0] && !dirs[1]; m->down = dirs[1] && !dirs[0];
    m->left = dirs[2] && !dirs[3]; m->right = dirs[3] && !dirs[2];
}

/* menus drawn by the port (pause, controls): both players, classic button layout, whatever the controls */
uint32_t input_read_menu(void) {
    uint32_t v = 0;
    for (int port = 0; port < 2; port++) {
        PadState s;
        read_player(player_of_port(port), &s, 1);
        v |= input_compose(&s) | scripted(port);
    }
    return v;
}

uint32_t input_read_port(int port) {
    extern int g_skip_intro;
    if (g_skip_intro) return JP_TYPE_GAMECTLR | (port == 1 && (g_frame & 7) < 4 ? JPF_BUTTON_RED : 0);   /* fire tapped through the intro */
    int player = player_of_port(port);
    PadState s;
    int twin = twin_in_game() && player < npads;
    read_player(player, &s, !twin);
    if (twin) {
        /* the pad's face buttons and shoulders are the twin stick's (the keyboard keeps its own) */
        ModernPad m; input_modern(port, &m);
        if (m.lb) s.up = s.down = s.left = s.right = 0;
    }
    uint32_t v = input_compose(&s) | scripted(port);
    return v;
}
