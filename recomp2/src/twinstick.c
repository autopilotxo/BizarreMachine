/* [input] controls = modern: twin-stick controls. The right stick or the face buttons aim and fire in
   eight directions while the left stick (or d-pad) moves the character on its own.

   In the original a shot goes the way the character faces, each press of fire is one shot, and the
   character stands still for five updates while firing. Here, on top of the game's own routines:
   - control ($1C4, taken over at $2E6 where it would read the joystick): while a direction is aimed the
     character is made to face it. When the weapon is ready ($130 = 0) the routine is given a fresh press
     of fire and nothing else, so the shot, the ammunition, punches at close range and levers are all the
     game's; until then it is kept away and the character is walked from here.
   - before the objects are moved ($20FC): the character gets the left stick's speed, at 2/3 as in the
     Chaos Engine 1 port (no slowing down would make this much stronger than standing to shoot), also
     while the firing script runs.
   - pictures: the walking frames ($9 + 4 per direction) carry the gun the way the character faces, so
     they are used as they are for the aimed direction, backwards when walking away from it. A shot shows
     its firing frame for two updates.
   - climbing a wall: aiming anywhere fires, in the direction the game allows there.
   The computer player and a player on the keyboard are left alone. */
#include "runtime.h"
#include "program.h"
#include "input.h"
#include "hooks.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int g_twin;                                 /* controls = modern */
#define FIRE_LO I(0x10E9E)       /* the firing scripts */
#define FIRE_HI I(0x10FE2)
#define SWING_LO I(0x10C82)      /* without ammunition */
#define SWING_HI I(0x10CFC)

/* the game's direction bits (1 up, 2 down, 4 left, 8 right) -> facing, 0 = up, clockwise; -1 none */
static const s8 FACE[16] = { -1, 0, 4, -1, 6, 7, 5, -1, 2, 1, 3, -1, -1, -1, -1, -1 };
static const s8 DX[8] = { 0, 1, 1, 1, 0, -1, -1, -1 }, DY[8] = { -1, -1, 0, 1, 1, 1, 0, -1 };

typedef struct {
    int active;                             /* aiming, and in charge of the character */
    int face, wait, hold, last, block;      /* reading the buttons; block: until they have been let go */
    int tried, age;                         /* fire was pressed for the game this update; updates since a shot */
    int frame, timer;                       /* walking animation */
    u16 used;                               /* the lever or the like already used by this aim */
    unsigned long control, dry;
} Twin;
static Twin tw[2];
static unsigned long last_control[2] = { (unsigned long)-100, (unsigned long)-100 };

/* for input.c: the pad's buttons are the twin stick's while a player's control routine runs; before that
   (GET READY, the prompts, the menus) they stay classic */
int twin_in_game(int player) { return g_twin && g_frame - last_control[player & 1] < 12; }

typedef struct { u32 d[8], a[8]; } Regs;
static void save(Regs *r) { memcpy(r->d, cpu.d, sizeof r->d); memcpy(r->a, cpu.a, sizeof r->a); }
static void restore(const Regs *r) { memcpy(cpu.d, r->d, sizeof r->d); memcpy(cpu.a, r->a, sizeof r->a); }

static int stick(int p) { return rd16(cpu.a[5] + V(0x3510) + (u32)p * 2) & 15; }

/* aimed direction bits: the stick at once; one button waits an update in case a second follows for a
   diagonal; an aim is kept for two updates after letting go */
static int read_aim(Twin *t, int p) {
    int b, s; input_twin(p, &b, &s);
    if (t->block) { if (b || s) return 0; t->block = 0; }
    if (FACE[b & 15] < 0) b = 0;
    int d = 0;
    if (s && FACE[s & 15] >= 0) { d = s; t->wait = 1; }
    else if (b) { if (!(b & (b - 1)) && !t->wait) t->wait = 1; else { d = b; t->wait = 1; } }
    else t->wait = 0;
    if (d) { t->last = d; t->hold = 2; }
    else if (t->hold) { t->hold--; d = t->last; }
    return d;
}

static void walk_frame(Twin *t, u32 a6, int move) {
    int m = FACE[move], back = DX[t->face] * DX[m] + DY[t->face] * DY[m] < 0;
    t->timer -= rd16(cpu.a[5] + V(0x42));
    if (t->timer <= 0) { t->timer = rd8(a6 + 0x5B) & 0x7F; t->frame = (t->frame + (back ? 3 : 1)) & 3; }
    wr16(a6 + 0x46, 0x8000u | (u32)(9 + t->face * 4 + t->frame));
    /* the script is stopped, the frames are set here (if the game starts it again it is the walking one) */
    static const u16 bits[8] = { 1, 9, 8, 10, 2, 6, 4, 5 };
    wr32(a6 + 0x1E, 0x80000000u | (rd32(I(0x10B24) + rd16(I(0x5B8) + bits[t->face] * 2u)) + 4));
    wr16(a6 + 0x42, 0);
    wr16(a6 + 0x74, (u32)t->face);
}

/* $2E6 (a6 = a player who may act): 1 = done, the game's routine is not needed */
int twin_control(void) {
    if (!g_twin) return 0;
    u32 a6 = cpu.a[6], a5 = cpu.a[5];
    int p = rd8(a6 + 0x1D);
    if (p > 1) return 0;
    if (getenv("CHAOS_TWINLOG") && g_frame - last_control[p] > 50) printf("twin f%lu player %d in control\n", g_frame, p + 1);
    Twin *t = &tw[p];
    if (g_frame - last_control[p] > 12) { memset(t, 0, sizeof *t); t->block = 1; }   /* (the button that ended GET READY or a pause) */
    last_control[p] = g_frame;
    t->tried = 0; t->control = g_frame;
    int aim = read_aim(t, p), move = stick(p);
    if (FACE[move] < 0) move = 0;
    if (!aim || rd8(a6 + 0x180) || (rd8(a6 + 0x7B) & 0x10)) {
        if (t->active) {                    /* back to the game: standing, so that it starts its own animation, */
            t->active = 0; t->used = 0;     /* and facing where it walks, so that it doesn't stop to turn first */
            if (move) wr16(a6 + 0x76, (u32)FACE[move]);
            wr16(a6 + 0x74, 8);
        }
        if (aim && rd8(a6 + 0x180) && !rd16(a6 + 0x130) && (rd16(a5 + V(0x3CC6) + (u32)p * 2) || g_frame >= t->dry)) {
            t->dry = g_frame + 50;          /* climbing: shoots as the game does it there */
            wr8(a6 + 0x86, 0); wr8(a6 + 0x79, rd8(a6 + 0x79) & ~4u);
            wr16(a5 + V(0x3510) + (u32)p * 2, (u32)move | 0x100);
        }
        return 0;
    }
    t->active = 1; t->face = FACE[aim]; if (t->age < 100) t->age++;
    /* let go of anything being pushed (as $4F2) */
    wr8(a6 + 0x16, rd8(a6 + 0x16) & ~8u); wr8(a6 + 0x17, rd8(a6 + 0x17) & ~0x20u);
    if (rd8(a6 + 0x78) & 2) { wr8(a6 + 0x78, rd8(a6 + 0x78) & ~2u); wr8(a6 + 0x60, rd8(a6 + 0x60) + 1); wr8(a6 + 0x1AE, rd8(a6 + 0x1AE) + 1); }
    wr16(a6 + 0x76, (u32)t->face);
    wr8(a6 + 0x190, 0); wr16(a6 + 0x18E, 0);                 /* turning on the spot, idling */
    int special = rd8(a5 + V(0x3D94)) & (5 << p), touch = rd16(a6 + 0x4E) & 0x7FFF;
    if (special) {                          /* the game uses or changes the special; no fire, no walking */
        wr16(a5 + V(0x3510) + (u32)p * 2, 0); wr8(a6 + 0x86, 0); return 0;
    }
    int ammo = rd16(a5 + V(0x3CC6) + (u32)p * 2);
    if (!rd16(a6 + 0x130) && !(rd8(a6 + 0x79) & 0x40) && !(t->used && t->used == touch) && (ammo || g_frame >= t->dry)) {
        if (!ammo) t->dry = g_frame + 50;   /* nothing left: a punch or a click once a second */
        t->used = 0; t->tried = 1 + !ammo;
        wr8(a6 + 0x86, 0); wr8(a6 + 0x79, rd8(a6 + 0x79) & ~4u);         /* a new press of fire */
        wr16(a5 + V(0x3510) + (u32)p * 2, 0x100);
        return 0;
    }
    wr32(a6 + 0x0E, rd32(a6));              /* as $2E6 and $41E/$5CE */
    wr16(a6 + 0x72, rd16(a6 + 0x70)); wr16(a6 + 0x70, (u32)move);
    wr8(a6 + 0x86, 0);
    wr32(a6 + 6, 0);
    if (move) wr16(a6 + 0x132, rd16(a6 + 0x4E));
    else {
        wr16(a6 + 0x4E, rd16(a6 + 0x4E) | 0x8000u);
        wr16(a6 + 0x74, 8);
        wr32(a6 + 0x1E, rd32(I(0x10B24) + rd16(I(0x670) + (u32)t->face * 2)));
        wr16(a6 + 0x42, 0);
    }
    return 1;
}

/* $20FC: the scripts have run, the objects are about to be moved */
void twin_move(void) {
    if (!g_twin) return;
    u32 a5 = cpu.a[5];
    for (int p = 0; p < 2; p++) {
        Twin *t = &tw[p];
        if (!t->active) continue;
        u32 a6 = rd32(a5 + (p ? V(0x2F60) : V(0x2F5C))), scr = rd32(a6 + 0x1E) & 0x7FFFFFFF;
        int firing = scr >= FIRE_LO && scr < FIRE_HI, swing = scr >= SWING_LO && scr < SWING_HI, busy = rd8(a6 + 0x79) & 1;
        if (t->tried) {
            if (firing) t->age = 0;
            else if (t->tried == 1 && !rd16(a6 + 0x130) && (rd8(a6 + 0x79) & 4) && !rd8(a6 + 0x85)) { t->used = rd16(a6 + 0x4E) & 0x7FFF; if (getenv("CHAOS_TWINLOG")) printf("twin f%lu player %d used %X\n", g_frame, p + 1, t->used); }
            t->tried = 0;
        } else if (t->control != g_frame && t->age < 100) t->age++;
        if ((busy && !firing && !swing) || (s16)rd16(a6 + 0x1A) <= 0 || rd8(a6 + 0x180) || g_frame - t->control > 20) { t->active = 0; continue; }
        uint32_t v = input_read_port(p ? 0 : 1);             /* ($3510 may hold the press made above) */
        int move = (v & JPF_JOY_UP ? 1 : 0) | (v & JPF_JOY_DOWN ? 2 : 0) | (v & JPF_JOY_LEFT ? 4 : 0) | (v & JPF_JOY_RIGHT ? 8 : 0);
        if (FACE[move] < 0) continue;
        int speed = (rd8(a6 + 0x60) * 2 + 1) / 3; if (speed < 1) speed = 1;
        Regs r; save(&r);
        cpu.a[6] = a6; cpu.d[0] = cpu.d[2] = (u32)speed; cpu.d[1] = (u32)FACE[move];
        PUSH32(I(0x20FC)); dispatch(I(0x8716));
        restore(&r);
        wr8(a6 + 0x63, 0); wr8(a6 + 0x65, 0);                /* no fractions */
        if (swing) continue;
        if (!firing) walk_frame(t, a6, move);
        else if (t->age >= 2) wr16(a6 + 0x46, 0x8000u | (u32)(9 + t->face * 4 + t->frame));
    }
}
