#include "input.h"
#include "config.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

extern unsigned long g_frame;

#define MAX_PADS 8
typedef struct { SDL_GameController *gc; SDL_JoystickID id; } Pad;
static Pad pads[MAX_PADS];          /* in connection order; pads[0] = player 1, pads[1] = player 2 */
static int npads;

enum { B_FIRE, B_SPECIAL, B_CYCLE, B_PAUSE, B_MENU, B_N };
static const uint32_t BIT[B_N] = { JPF_FIRE, JPF_SPECIAL, JPF_CYCLE, JPF_PAUSE, JPF_MENU };
static const uint32_t DIR[4] = { JPF_JOY_UP, JPF_JOY_DOWN, JPF_JOY_LEFT, JPF_JOY_RIGHT };

/* a pad control: up to four SDL buttons or triggers, separated by commas in chaos2.ini */
#define PAD_LT (SDL_CONTROLLER_BUTTON_MAX + 0)
#define PAD_RT (SDL_CONTROLLER_BUTTON_MAX + 1)
static int padmap[B_N][4], npadmap[B_N];
enum { T_UP, T_DOWN, T_LEFT, T_RIGHT, T_FIRE, T_SPECIAL, T_CYCLE, T_N };   /* controls = modern */
static int twinmap[T_N][4], ntwinmap[T_N];
static SDL_Scancode keys[2][4 + B_N];   /* up down left right + buttons */

static int pad_down(SDL_GameController *gc, int code) {
    if (code == PAD_LT) return SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000;
    if (code == PAD_RT) return SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000;
    return SDL_GameControllerGetButton(gc, (SDL_GameControllerButton)code);
}
static void bind_to(int *map, int *n, const char *list) {
    char buf[64]; snprintf(buf, sizeof buf, "%s", list);
    *n = 0;
    for (char *t = strtok(buf, ", "); t && *n < 4; t = strtok(NULL, ", ")) {
        int c = !strcmp(t, "lefttrigger") ? PAD_LT : !strcmp(t, "righttrigger") ? PAD_RT : (int)SDL_GameControllerGetButtonFromString(t);
        if (c == SDL_CONTROLLER_BUTTON_INVALID) fprintf(stderr, "chaos2.ini: unknown controller button '%s'\n", t);
        else map[(*n)++] = c;
    }
}
static void bind(int b, const char *list) { bind_to(padmap[b], &npadmap[b], list); }
static int twin_down(SDL_GameController *gc, int t) { for (int i = 0; i < ntwinmap[t]; i++) if (pad_down(gc, twinmap[t][i])) return 1; return 0; }
static SDL_Scancode key(const char *name) {
    SDL_Scancode k = SDL_GetScancodeFromName(name);
    if (k == SDL_SCANCODE_UNKNOWN && *name) fprintf(stderr, "chaos2.ini: unknown key '%s'\n", name);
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

/* the controllers' buttons from g_config: at the start, and after the controls page */
void input_reload_pad(void) {
    const Config *c = &g_config;
    bind(B_FIRE, c->pad_fire); bind(B_SPECIAL, c->pad_special); bind(B_CYCLE, c->pad_cycle);
    bind(B_PAUSE, c->pad_pause); bind(B_MENU, c->pad_menu);
    { const char *t[T_N] = { c->twin_up, c->twin_down, c->twin_left, c->twin_right, c->twin_fire, c->twin_special, c->twin_cycle };
      for (int i = 0; i < T_N; i++) bind_to(twinmap[i], &ntwinmap[i], t[i]); }
    g_twin = !strcmp(c->controls, "modern");
}

/* the controls page: a button or trigger newly pressed on any controller, by its chaos2.ini name; NULL =
   none. Not the d-pad, which moves through the menu. */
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

void input_init(const char *db_dir) {
    const Config *c = &g_config;
    char path[1200];
    if (db_dir) {                                  /* optional community mappings */
        snprintf(path, sizeof path, "%sgamecontrollerdb.txt", db_dir);
        int n = SDL_GameControllerAddMappingsFromFile(path);
        if (n > 0) printf("loaded %d controller mappings\n", n);
    }
    input_reload_pad();
    const char *k1[] = { c->p1_up, c->p1_down, c->p1_left, c->p1_right, c->p1_fire, c->p1_special, c->p1_cycle };
    const char *k2[] = { c->p2_up, c->p2_down, c->p2_left, c->p2_right, c->p2_fire, c->p2_special, c->p2_cycle };
    for (int i = 0; i < 7; i++) { keys[0][i] = key(k1[i]); keys[1][i] = key(k2[i]); }
    for (int i = 0; i < SDL_NumJoysticks(); i++) open_pad(i);
}

void input_shutdown(void) {
    for (int i = 0; i < npads; i++) SDL_GameControllerClose(pads[i].gc);
    npads = 0;
}

/* ---- the Amiga keyboard: letters, digits and a few others by position (the game has a US/UK table) ---- */
static const struct { SDL_Scancode sc; int raw; } KEYS[] = {
    { SDL_SCANCODE_GRAVE, 0x00 }, { SDL_SCANCODE_1, 0x01 }, { SDL_SCANCODE_2, 0x02 }, { SDL_SCANCODE_3, 0x03 }, { SDL_SCANCODE_4, 0x04 },
    { SDL_SCANCODE_5, 0x05 }, { SDL_SCANCODE_6, 0x06 }, { SDL_SCANCODE_7, 0x07 }, { SDL_SCANCODE_8, 0x08 }, { SDL_SCANCODE_9, 0x09 },
    { SDL_SCANCODE_0, 0x0A }, { SDL_SCANCODE_Q, 0x10 }, { SDL_SCANCODE_W, 0x11 }, { SDL_SCANCODE_E, 0x12 }, { SDL_SCANCODE_R, 0x13 },
    { SDL_SCANCODE_T, 0x14 }, { SDL_SCANCODE_Y, 0x15 }, { SDL_SCANCODE_U, 0x16 }, { SDL_SCANCODE_I, 0x17 }, { SDL_SCANCODE_O, 0x18 },
    { SDL_SCANCODE_P, 0x19 }, { SDL_SCANCODE_A, 0x20 }, { SDL_SCANCODE_S, 0x21 }, { SDL_SCANCODE_D, 0x22 }, { SDL_SCANCODE_F, 0x23 },
    { SDL_SCANCODE_G, 0x24 }, { SDL_SCANCODE_H, 0x25 }, { SDL_SCANCODE_J, 0x26 }, { SDL_SCANCODE_K, 0x27 }, { SDL_SCANCODE_L, 0x28 },
    { SDL_SCANCODE_Z, 0x31 }, { SDL_SCANCODE_X, 0x32 }, { SDL_SCANCODE_C, 0x33 }, { SDL_SCANCODE_V, 0x34 }, { SDL_SCANCODE_B, 0x35 },
    { SDL_SCANCODE_N, 0x36 }, { SDL_SCANCODE_M, 0x37 }, { SDL_SCANCODE_SPACE, 0x40 }, { SDL_SCANCODE_BACKSPACE, 0x41 },
    { SDL_SCANCODE_KP_ENTER, 0x43 }, { SDL_SCANCODE_RETURN, 0x44 }, { SDL_SCANCODE_ESCAPE, 0x45 }, { SDL_SCANCODE_DELETE, 0x46 } };
static int queue[32], qhead, qtail;
static void push_key(int raw) { int n = (qtail + 1) & 31; if (n != qhead) { queue[qtail] = raw; qtail = n; } }

void input_handle_event(const SDL_Event *e) {
    if (e->type == SDL_CONTROLLERDEVICEADDED) open_pad(e->cdevice.which);
    else if (e->type == SDL_CONTROLLERDEVICEREMOVED) {
        for (int i = 0; i < npads; i++) if (pads[i].id == e->cdevice.which) {
            printf("controller %d disconnected\n", i + 1);
            SDL_GameControllerClose(pads[i].gc);
            memmove(&pads[i], &pads[i + 1], (size_t)(npads - i - 1) * sizeof(Pad));
            npads--; break;
        }
    } else if ((e->type == SDL_KEYDOWN && !e->key.repeat) || e->type == SDL_KEYUP) {
        if (e->key.keysym.mod & (KMOD_ALT | KMOD_GUI)) return;      /* Alt+Enter, Alt+Tab ... */
        if (e->key.keysym.scancode == SDL_SCANCODE_ESCAPE && (e->key.keysym.mod & KMOD_SHIFT)) return;
        for (size_t i = 0; i < sizeof KEYS / sizeof KEYS[0]; i++)
            if (KEYS[i].sc == e->key.keysym.scancode) push_key(KEYS[i].raw | (e->type == SDL_KEYUP ? 0x80 : 0));
    }
}

/* ---- scripted input ---- */
#define MAX_SCRIPT 256
static struct { unsigned long frame, len; int port; uint32_t bits; } script[MAX_SCRIPT];
static struct { unsigned long frame; int raw; } skeys[MAX_SCRIPT];
static int nscript, nskeys;
void input_script_add(const char *spec) {
    unsigned long f, l; int p; unsigned int b;
    if (nscript < MAX_SCRIPT && sscanf(spec, "%lu:%d:%x:%lu", &f, &p, &b, &l) == 4) {
        script[nscript].frame = f; script[nscript].port = p; script[nscript].bits = b; script[nscript].len = l; nscript++;
    }
}
void input_script_key(const char *spec) {
    unsigned long f; unsigned r;
    if (nskeys < MAX_SCRIPT && sscanf(spec, "%lu:%x", &f, &r) == 2) { skeys[nskeys].frame = f; skeys[nskeys].raw = (int)r; nskeys++; }
}
unsigned g_monkey, g_monkey_from;                /* --monkey SEED:FRAME: random joystick movement (tests) */
static uint32_t monkey(int port) {
    static uint32_t cur[2]; static unsigned long until[2]; static uint32_t rng;
    if (!g_monkey || g_frame < g_monkey_from) return 0;
    if (!rng) rng = g_monkey * 2654435761u | 1;
    if (g_frame >= until[port]) {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        static const uint8_t dirs[8] = { 1, 5, 4, 6, 2, 10, 8, 9 };
        cur[port] = dirs[rng >> 8 & 7] | (rng >> 12 & 3 ? JPF_FIRE : 0) | ((rng >> 16 & 15) == 0 ? JPF_SPECIAL : 0) | ((rng >> 20 & 15) == 0 ? JPF_CYCLE : 0);
        if ((rng >> 24 & 7) == 0) cur[port] = 0;
        if (g_twin) { cur[port] &= ~JPF_FIRE; if (rng >> 12 & 3) cur[port] |= (uint32_t)((dirs[rng >> 4 & 7] & 8 ? 1 : 0) | (dirs[rng >> 4 & 7] & 4 ? 2 : 0) | (dirs[rng >> 4 & 7] & 2 ? 4 : 0) | (dirs[rng >> 4 & 7] & 1 ? 8 : 0)) << JPF_AIM_SHIFT; }
        until[port] = g_frame + 10 + (rng >> 27) * 3;
    }
    return cur[port];
}
unsigned g_tap;                                 /* --tap N: fire is tapped every N frames (tests) */
static uint32_t scripted(int port) {
    uint32_t v = monkey(port);
    if (g_tap && port == 1 && g_frame % g_tap < 5) v |= JPF_FIRE;
    for (int i = 0; i < nscript; i++)
        if (script[i].port == port && g_frame >= script[i].frame && g_frame < script[i].frame + script[i].len) v |= script[i].bits;
    return v;
}

int input_next_key(void) {
    static unsigned long last; static int k;
    if (last != g_frame) { last = g_frame; k = 0; }
    while (k < nskeys) { int i = k++; if (skeys[i].frame == g_frame) return skeys[i].raw; }
    if (qhead == qtail) return -1;
    int r = queue[qhead]; qhead = (qhead + 1) & 31;
    return r;
}

int input_pad_count(void) { return npads; }

void input_twin(int gp, int *buttons, int *stick) {      /* gp = the game's player */
    int player = g_config.swap_players ? gp ^ 1 : gp;
    *buttons = *stick = 0;
    if (player < npads) {
        SDL_GameController *gc = pads[player].gc;
        for (int i = 0; i < 4; i++) if (twin_down(gc, T_UP + i)) *buttons |= 1 << i;
        long x = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTX), y = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_RIGHTY);
        long dz = g_config.deadzone, ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
        if (ax * ax + ay * ay > dz * dz) {
            if (ay * 1000 > ax * 414) *stick |= y < 0 ? 1 : 2;
            if (ax * 1000 > ay * 414) *stick |= x < 0 ? 4 : 8;
        }
    }
    *stick |= scripted(gp ? 0 : 1) >> JPF_AIM_SHIFT & 15;
}

uint32_t input_read_port(int port) {
    int player = port == 1 ? 0 : 1;                 /* player 1 on port 1 (joystick), player 2 on port 0 */
    if (g_config.swap_players) player ^= 1;
    uint32_t v = 0;
    const Uint8 *ks = SDL_GetKeyboardState(NULL);
    const SDL_Scancode *k = keys[player];
    if (!(SDL_GetModState() & (KMOD_ALT | KMOD_GUI))) {
        for (int i = 0; i < 4; i++) if (k[i] && ks[k[i]]) v |= DIR[i];
        for (int i = 0; i < 3; i++) if (k[4 + i] && ks[k[4 + i]]) v |= BIT[i];
    }
    if (player < npads) {
        SDL_GameController *gc = pads[player].gc;
        /* left stick: eight directions, 22.5 degrees either side of each */
        long x = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX), y = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
        long dz = g_config.deadzone, ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
        if (ax * ax + ay * ay > dz * dz) {
            if (ay * 1000 > ax * 414) v |= y < 0 ? JPF_JOY_UP : JPF_JOY_DOWN;
            if (ax * 1000 > ay * 414) v |= x < 0 ? JPF_JOY_LEFT : JPF_JOY_RIGHT;
        }
        for (int i = 0; i < 4; i++)
            if (SDL_GameControllerGetButton(gc, (SDL_GameControllerButton)(SDL_CONTROLLER_BUTTON_DPAD_UP + i))) v |= DIR[i];
        int twin = twin_in_game(port == 1 ? 0 : 1);      /* (then the pad's other buttons are the twin stick's) */
        for (int b = twin ? B_PAUSE : 0; b < B_N; b++) for (int i = 0; i < npadmap[b]; i++) if (pad_down(gc, padmap[b][i])) v |= BIT[b];
        if (twin) for (int b = 0; b < 3; b++) if (twin_down(gc, T_FIRE + b)) v |= BIT[b];
    }
    v |= scripted(port);
    if ((v & (JPF_JOY_UP | JPF_JOY_DOWN)) == (JPF_JOY_UP | JPF_JOY_DOWN)) v &= ~(JPF_JOY_UP | JPF_JOY_DOWN);
    if ((v & (JPF_JOY_LEFT | JPF_JOY_RIGHT)) == (JPF_JOY_LEFT | JPF_JOY_RIGHT)) v &= ~(JPF_JOY_LEFT | JPF_JOY_RIGHT);
    return v;
}
