/* [input] controls = modern: twin-stick controls, after Scott Chegg's twin stick mod (1.4) for the
   floppy version's WHDLoad slave (ChaosEngine.Slave, CUSTOM2 = 3, "CD32 pads: buttons aim").

   The face buttons aim and fire in eight directions (two buttons for a diagonal) while the stick
   moves the character on its own. How the mod does it, and how it is done here on the CD32 game:
   - control ($19C40, the player's control routine; from the CD32 pad path $1AB88 too, which is
     sent to $19C40 while aiming): while a direction is aimed the routine is given that direction
     with fire held (bit 7, and bit 6 on the first frame), the "fire held" flag (bit 2 of $6C) is
     cleared so it never charges a special, and the character is moved by the stick at 2/3 of its
     speed ($1D170, $1D1EA) - so it walks while it keeps its firing pose;
   - the same move in the frames the routine isn't called (after the object step at $12F40, while
     the character shows a firing animation, $17-$1E);
   - drawing ($2B6E, 32x32 sprites): a character that walks while aiming is drawn in two parts, the
     upper body from its standing or firing frame for the aim and the legs from its walking
     animation for that direction (played backwards when it walks away from where it aims). The
     Gentleman and the Preacher are split: at a row and offset per direction, the legs being the
     game's own walking frames with the hands and weapons taken off (clean_legs). The others carry
     their weapon well enough in the whole walking frame. All positions here were measured on the
     game's own frames; nothing of the mod's file is used or needed;
   - shots ($15750, a new bullet's position) are moved to where the gun is in the walking frame.
   The face-button reading is the mod's: one button is taken after two frames (in case a second
   follows for a diagonal) and an aim is kept four frames after the buttons are let go.

   Other buttons (here rather than in the mod): RB fires the special (the mod's shoulder special,
   $15760 as at $19D5A), LB + up/down cycles the player's own special and LB + left/right the
   CPU partner's ($1636E's lists $D92/$D96, current $1176/$119E). Menus keep the classic buttons.

   Swapping specials with the CPU partner (both control schemes) is the pad_swap button (Select)
   alone, specials_frame below; the CD32 game's green + yellow combination is switched off. */
#include "m68k.h"
#include "funcs.h"
#include "input.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CTRL_ROUTINE 0x00029892u      /* $2A(a6) of a player under pad control */
#define DESC_BASE    0x0003118Cu      /* the six character descriptors ($54(a6)), $20 apart */
#define LEGS_BASE    0x00340000u      /* the legs being drawn (spare RAM): eight frames for each player in turn, as smooth motion draws them again later */

int g_twin;                           /* controls = modern */
extern unsigned long g_frame;
static unsigned long last_control = (unsigned long)-100;   /* frame a player's control routine last ran */

/* per character (Brigand, Mercenary, Gentleman, Navvie, Thug, Preacher) and direction (up, then clockwise) */
enum { GENTLEMAN = 2, PREACHER = 5 };
static const s8 gun_off[6][8][2] = {  /* the gun in the walking frames, from where it is in the firing one: dx, dy */
    { { 6, 2 }, { 0, 7 }, { -1, 6 }, { 0, 5 }, { -7, 4 }, { -3, 2 }, { -2, -4 }, { 0, 0 } },
    { { 8, 2 }, { 4, 1 }, { 4, 5 }, { -1, 3 }, { -7, -1 }, { -5, -2 }, { -4, -6 }, { 0, 0 } },
    { { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 } },
    { { -8, 3 }, { 0, 0 }, { 4, -5 }, { 5, -3 }, { 9, -1 }, { 1, 1 }, { -4, 4 }, { 0, 4 } },
    { { 7, 2 }, { 1, 5 }, { 1, 3 }, { -2, 2 }, { -9, -1 }, { -4, -2 }, { -1, -6 }, { 0, 0 } },
    { { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 }, { 0, 0 } } };
static const s8 split_at[2][8][3] = { /* first row of the legs; the walking frame's dy, dx */
    { { 21, 0, -1 }, { 20, 0, -2 }, { 20, 0, -2 }, { 21, 1, -3 }, { 21, 0, 1 }, { 21, 1, 3 }, { 20, 0, 2 }, { 20, 0, 2 } },
    { { 22, 0, -1 }, { 20, 0, -3 }, { 21, 0, -3 }, { 23, 3, -3 }, { 22, 0, 1 }, { 23, 3, 3 }, { 21, 0, 3 }, { 20, 0, 4 } } };
static const u32 desc_off[6] = { 0x40, 0x80, 0x60, 0x00, 0xA0, 0x20 };  /* the characters' descriptors */

static const u8 aim8[16] = { 0, 0, 4, 0, 6, 7, 5, 0, 2, 1, 3, 0, 0, 0, 0, 0 };   /* $E9C */
static const s8 dirx[16] = { 0, 0, 0, 0, -1, -1, -1, 0, 1, 1, 1, 0, 0, 0, 0, 0 };
static const s8 diry[16] = { 0, -1, 1, 0, 0, -1, 1, 0, 0, -1, 1, 0, 0, 0, 0, 0 };
static const u8 walk_anim[16] = { 0, 7, 11, 0, 13, 14, 12, 0, 9, 8, 10, 0, 0, 0, 0, 0 };  /* $F8E */

typedef struct {
    u16 aim;            /* +0: aimed direction this call (0 = not aiming) */
    u32 moved;          /* +4: the object that walked this frame */
    u16 dir;            /* +8: direction the legs face */
    u16 legidx;         /* +A */
    u8  back;           /* +C: walking away from the aim */
    u16 leg1;           /* +E: legs frame + 1 to draw */
    u32 obj;            /* +16: the character */
    s16 nleg;           /* +1A: frames in the walk animation, -1 = to be read */
    u16 legs[16];       /* +1C */
    u16 last, hold;     /* +3C, +3E */
    u16 deb;            /* +42 */
    u32 padbyte;        /* the pad byte its control routine reads ($811/$812) */
    int port;
    ModernPad prev;
} Twin;
static Twin tw[2];

/* ---- the legs ---- */
enum { SHADOW = 10, CLOTH = 15 };
typedef u8 Pic[32][32];
static int solid(const Pic a, int y, int x) { return a[y][x] && a[y][x] != SHADOW; }

/* rows `top` on of a walking frame (4 planes; per line and plane the left word, then the right) without
   hands, sleeves and weapon, written to `to` */
static void clean_legs(int c, u32 src, int top, u32 to) {
    static Pic a, w, mark; int st[1024], n, cnt, big = 0;
    const u32 skin = c == GENTLEMAN ? 0x007E : 0x03FE;    /* the colours of hands, sleeves and weapon */
    static const s8 n4[4][2] = { { 0, 1 }, { 1, 0 }, { 0, -1 }, { -1, 0 } };
    memset(a, 0, sizeof a); memset(w, 0, sizeof w); memset(mark, 0, sizeof mark);
    for (int y = top; y < 32; y++) for (int pl = 0; pl < 4; pl++) {
        u32 v = rd32(src + (u32)(y * 16 + pl * 4));
        for (int x = 0; x < 32; x++) w[y][x] |= (u8)((v >> (31 - x) & 1) << pl);
    }
    memcpy(a, w, sizeof a);
    /* patches of those colours: gone where they stick out, cloth where they are in front of the legs */
#define IS(y, x) (skin >> w[y][x] & 1)
    for (int y = top; y < 32; y++) for (int x = 0; x < 32; x++) if (IS(y, x) && !mark[y][x]) {
        int edge = 0; n = cnt = 0; st[cnt++] = y << 5 | x; mark[y][x] = 1;
        for (; n < cnt; n++) for (int d = 0; d < 4; d++) {
            int v = (st[n] >> 5) + n4[d][0], u = (st[n] & 31) + n4[d][1];
            if (v < top || v > 31 || u < 0 || u > 31) continue;
            if (IS(v, u)) { if (!mark[v][u]) { mark[v][u] = 1; st[cnt++] = v << 5 | u; } }
            else if (!solid(a, v, u)) edge++;
        }
        int lim = cnt / 3 > 2 ? cnt / 3 : 2;
        for (n = 0; n < cnt; n++) a[st[n] >> 5][st[n] & 31] = edge >= lim ? 0 : CLOTH;
    }
#undef IS
    /* bits that hang loose now */
    for (int pass = 0; pass < 2; pass++) {
        memset(mark, 0, sizeof mark);
        for (int y = top; y < 32; y++) for (int x = 0; x < 32; x++) if (solid(a, y, x) && !mark[y][x]) {
            n = cnt = 0; st[cnt++] = y << 5 | x; mark[y][x] = 1;
            for (; n < cnt; n++) for (int v = (st[n] >> 5) - 1; v <= (st[n] >> 5) + 1; v++) for (int u = (st[n] & 31) - 1; u <= (st[n] & 31) + 1; u++)
                if (v >= top && v < 32 && u >= 0 && u < 32 && solid(a, v, u) && !mark[v][u]) { mark[v][u] = 1; st[cnt++] = v << 5 | u; }
            if (!pass) { if (cnt > big) big = cnt; }
            else if (cnt < 14 && cnt < big) for (n = 0; n < cnt; n++) a[st[n] >> 5][st[n] & 31] = 0;
        }
    }
    /* the outlines of what is gone */
    for (int pass = 0; pass < 2; pass++) {
        cnt = 0;
        for (int y = top; y < 32; y++) for (int x = 0; x < 32; x++) if (solid(a, y, x)) {
            int k = 0;
            for (int v = y - 1; v <= y + 1; v++) for (int u = x - 1; u <= x + 1; u++)
                if ((v != y || u != x) && v < 32 && u >= 0 && u < 32 && (v < top || solid(a, v, u))) k++;
            if (k <= 2) st[cnt++] = y << 5 | x;
        }
        for (n = 0; n < cnt; n++) a[st[n] >> 5][st[n] & 31] = 0;
    }
    /* and the shadow behind it */
    for (int y = top; y < 32; y++) for (int x = 1; x < 31; x++) if (!a[y][x] && w[y][x]) {
        int k = 0;
        for (int d = 0; d < 4; d++) { int v = y + n4[d][0]; if (v >= top && v < 32 && a[v][x + n4[d][1]] == SHADOW) k++; }
        if (k >= 2) a[y][x] = SHADOW;
    }
    for (int y = top; y < 32; y++) for (int pl = 0; pl < 4; pl++) {
        u32 v = 0; for (int x = 0; x < 32; x++) v |= (u32)(a[y][x] >> pl & 1) << (31 - x);
        wr32(to + (u32)(y * 16 + pl * 4), v);
    }
}

void twin_init(void) {
    memset(tw, 0, sizeof tw);
    tw[0].nleg = tw[1].nleg = -1;
}

/* ---- calling the game ---- */
static int call(void (*f)(u32)) {
    u32 sp = cpu.a[7];
    PUSH32(0x00029C40u);
    f(cpu.a[7]);
    if (cpu.a[7] != sp) { if (cpu.a[7] > sp) return 1; call_check_fail(sp, 0x00029C40u); }
    return 0;
}
typedef struct { u32 d[8], a[8]; } Regs;
static void save(Regs *r) { memcpy(r->d, cpu.d, sizeof r->d); memcpy(r->a, cpu.a, sizeof r->a); }
static void restore(const Regs *r) { memcpy(cpu.d, r->d, sizeof r->d); memcpy(cpu.a, r->a, sizeof r->a); }

static int player_of(u32 a6) {
    u32 a5 = 0x3BF4Au;
    if (a6 == a5 + 0x48E0) return 0;
    if (a6 == a5 + 0x4957) return 1;
    return -1;
}
static int human(u32 a6) {
    u16 t = rd16(a6 + 0x2E);
    return t >= 1 && t <= 5 && rd32(a6 + 0x2A) == CTRL_ROUTINE;
}
static int port_of_byte(u32 a4) {
    u32 a5 = 0x3BF4Au;
    return a4 == a5 + 0x811 ? 0 : a4 == a5 + 0x812 ? 1 : -1;
}

/* face buttons -> aim, the mod's $F9E/$1088 */
static const u8 combo[16] = { 0, 1, 2, 0, 4, 5, 6, 0, 8, 9, 10, 0, 0, 0, 0, 0 };
static u16 read_aim(Twin *t) {
    ModernPad m; input_modern(t->port, &m);
    u16 d2 = combo[m.aim & 15];
    if (m.stick_aim) { d2 = m.stick_aim; t->deb = 2; }           /* right stick: no waiting */
    else if (d2) {
        if (!(d2 & (d2 - 1)) && t->deb < 2) { t->deb++; d2 = 0; }  /* one button: wait for a second */
        else t->deb = 2;
    } else t->deb = 0;
    if (d2) { t->last = d2; t->hold = 4; }
    else if (t->hold) { t->hold--; d2 = t->last; }
    return d2;
}

/* walk while aiming: the mod's $916 */
static int walk(Twin *t, u32 a6, u16 aim, u16 move) {
    if (!move) return 0;
    t->moved = a6;
    if (t->dir != aim) { t->dir = aim; t->nleg = -1; }
    t->back = dirx[aim] * dirx[move] + diry[aim] * diry[move] < 0;
    u16 spd = rd16(a6 + 0x0E);
    if (rd8(a6 + 0x45) & 0x10) spd = rd16(0x3BF4Au + 0xE06);
    cpu.d[0] = spd;
    if (call(f_01D170)) return 1;
    cpu.d[1] = move;
    if (call(f_01D1EA)) return 1;
    s16 x = (s16)(rd16(a6) + (u16)cpu.d[0]), y = (s16)(rd16(a6 + 2) + (u16)cpu.d[1]);
    wr16(a6, x < 0 ? 0 : (u16)x); wr16(a6 + 2, y < 0 ? 0 : (u16)y);
    return 0;
}

/* $1AB88 (the CD32 pad's control path): aiming goes the joystick way instead ($19C40) */
int twin_redirect(void) {
    if (!g_twin) return 0;
    last_control = g_frame; if (getenv("CHAOS_TWINLOG")) printf("ctl f%lu\n", g_frame);
    int p = player_of(cpu.a[6]), port = port_of_byte(cpu.a[4]);
    if (p < 0 || port < 0 || !human(cpu.a[6])) return 0;
    tw[p].obj = cpu.a[6]; tw[p].port = port; tw[p].padbyte = cpu.a[4];
    ModernPad m; input_modern(port, &m);
    return combo[m.aim & 15] || m.stick_aim || tw[p].hold || tw[p].aim;
}

/* $19C40 (control routine, d0 = the pad byte): 1 if the stack was unwound */
int twin_control(void) {
    if (!g_twin) return 0;
    last_control = g_frame; if (getenv("CHAOS_TWINLOG")) printf("ctl f%lu\n", g_frame);
    u32 a6 = cpu.a[6];
    int p = player_of(a6), port = port_of_byte(cpu.a[4]);
    if (p < 0 || port < 0 || !human(a6)) return 0;
    Twin *t = &tw[p];
    t->obj = a6; t->port = port; t->padbyte = cpu.a[4];
    t->moved = 0;
    u16 aim = read_aim(t);
    if (!aim) { t->aim = 0; return 0; }
    u16 move = rd8(cpu.a[4]) & 15;
    u32 d0 = aim | 0x80 | (t->aim ? 0 : 0x40);
    t->aim = aim;
    wr8(a6 + 0x6C, rd8(a6 + 0x6C) & ~4);          /* never "held": no charging */
    Regs r; save(&r);
    if (walk(t, a6, aim, move)) return 1;
    restore(&r);
    cpu.d[0] = (cpu.d[0] & 0xFFFFFF00u) | d0;
    return 0;
}

/* after the object step ($12F40, d0 = its result): keep walking in a firing animation */
int twin_step(void) {
    if (!g_twin) return 0;
    u32 a6 = cpu.a[6];
    int p = player_of(a6);
    if (p < 0 || tw[p].obj != a6 || !human(a6)) return 0;
    u16 anim = rd16(a6 + 0x1E);
    if (anim < 0x17 || anim > 0x1E || !tw[p].padbyte) return 0;
    Twin *t = &tw[p];
    u16 aim = read_aim(t);
    if (!aim) return 0;
    Regs r; save(&r);
    if (walk(t, a6, aim, rd8(t->padbyte) & 15)) return 1;
    restore(&r);
    return 0;
}

/* the legs' walking frames: the mod's $EF4 (read the walk animation) and $EAC (next frame) */
static void legs_read(Twin *t, u32 a6) {
    t->nleg = 0; t->legidx = 0;
    u32 a1 = rd32(a6 + 0x26);
    u16 an = walk_anim[t->dir & 15];
    if (!a1 || !an) return;
    a1 += (u32)(s16)rd16(a1 + an * 2);
    for (int i = 0; i < 41; i++) {
        u16 w = rd16(a1);
        if (!(w & 0x8000)) { t->legs[t->nleg++] = w; a1 += 6; }
        else {
            if (w == 0xFFFF) return;
            u8 hi = (u8)(w >> 8);
            if (hi == 0xFF) return;
            if (hi == 0xFD || hi == 0xEB) { a1 += 2; continue; }
            if (hi == 0xEE) { t->legs[t->nleg++] = rd16(a1 + 2); a1 += 4; }
            else { t->nleg = 0; return; }
        }
        if (t->nleg == 16) return;
    }
}
static int legs_next(Twin *t, u32 a6) {
    if (t->nleg < 0) legs_read(t, a6);
    if (!t->nleg) return -1;
    u16 i = t->legidx < (u16)t->nleg ? t->legidx : 0;
    int f = t->legs[i];
    if (!t->back) i = (u16)(i + 1 < t->nleg ? i + 1 : 0);
    else i = (u16)(i ? i - 1 : t->nleg - 1);
    t->legidx = i;
    return f;
}

/* special lists: forward = rol (as $1636E), back = ror */
static void cycle(int who, int back) {
    u32 a5 = 0x3BF4Au;
    u32 list = a5 + (who ? 0xD96 : 0xD92);
    u32 v = rd32(list);
    if (!v) return;
    for (int i = 0; i < 4; i++) {
        v = back ? (v >> 8 | v << 24) : (v << 8 | v >> 24);
        if (v & 0x0F000000u) break;
    }
    wr32(list, v);
    wr16(a5 + (who ? 0x119E : 0x1176), (u16)((v & 0xFF) << 8 | v >> 24));   /* move.w after rol.l #8 */
    u32 f = a5 + (who ? 0x4957 : 0x48E0) + 0x49;
    wr8(f, rd8(f) | 8);
}

/* end of an object's turn in the object loop ($12F54): legs frame, RB special, LB cycling */
int twin_obj_end(void) {
    if (!g_twin) return 0;
    u32 a6 = cpu.a[6];
    int p = player_of(a6);
    if (p < 0 || tw[p].obj != a6) return 0;
    Twin *t = &tw[p];
    t->leg1 = 0;
    if (t->moved == a6) {
        t->moved = 0;
        int f = legs_next(t, a6);
        if (f >= 0) t->leg1 = (u16)(f + 1);
    }
    if (!human(a6)) return 0;
    ModernPad m; input_modern(t->port, &m);
    ModernPad o = t->prev; t->prev = m;
    if (m.lb) {
        if (m.up && !o.up) cycle(p, 0);
        if (m.down && !o.down) cycle(p, 1);
        u32 partner = 0x3BF4Au + (p ? 0x48E0 : 0x4957);
        if ((rd8(partner + 0x6C) & 0x80) && (rd8(partner + 0x45) & 0x20)) {   /* a CPU partner */
            if (m.right && !o.right) cycle(!p, 0);
            if (m.left && !o.left) cycle(!p, 1);
        }
    }
    if (m.rb && !o.rb && (rd8(a6 + 0x6C) & 0x80) && !(rd8(a6 + 0x45) & 0x20) && rd8(a6 + 0x58)) {
        /* as the control routine at $19D5A */
        wr8(a6 + 0x45, rd8(a6 + 0x45) & ~4);
        wr8(a6 + 0x49, (rd8(a6 + 0x49) & ~0x10) | 8);
        Regs r; save(&r);
        if (call(f_015760)) return 1;
        restore(&r);
        wr8(a6 + 0x58, rd8(a6 + 0x58) - 1);
        wr8(a6 + 0x49, rd8(a6 + 0x49) | 2);
        wr8(a6 + 0x59, 0xFF);
    }
    return 0;
}

static int char_of(u32 a6) {
    u32 v = rd32(a6 + 0x54) - DESC_BASE;
    for (int i = 0; i < 6; i++) if (v == desc_off[i]) return i;
    return -1;
}

/* 32x32 sprite draw ($2B6E; d0 frame, a2 bank, d6/d7 position, a6 the object): 1 = drawn here */
int twin_draw(void) {
    if (!g_twin) return 0;
    u32 a6 = cpu.a[6];
    int p = player_of(a6);
    if (p < 0 || tw[p].obj != a6 || !tw[p].leg1) return 0;
    Twin *t = &tw[p];
    u16 legf = t->leg1 - 1, fr = (u16)cpu.d[0];
    u16 body = aim8[t->dir & 15];
    if (fr >= 0x28 && fr <= 0x2F) body += 0x28;
    else if (fr > 7) return 0;
    int c = char_of(a6);
    if (c != GENTLEMAN && c != PREACHER) { cpu.d[0] = (cpu.d[0] & 0xFFFF0000u) | legf; return 0; }
    const s8 *sp = split_at[c == PREACHER][body & 7];
    int split = sp[0], ldy = sp[1], ldx = sp[2];
    Regs r; save(&r);
    u32 bank = cpu.a[2], a5 = cpu.a[5];
    /* upper body */
    cpu.a[2] = bank + (u32)body * 512; cpu.d[0] = 0; cpu.d[1] = (u32)split;
    wr16(a5 + 0x1106, 4);
    if (call(f_002B82)) return 1;
    u32 res = cpu.d[0];
    /* legs */
    int start = split - ldy;
    int rows = 32 - split; if (32 - start < rows) rows = 32 - start;
    restore(&r);
    if (rows > 0) {
        static u8 slot[2]; u32 legs = LEGS_BASE + (u32)(p * 8 + (slot[p]++ & 7)) * 512;
        clean_legs(c, bank + (u32)legf * 512, start, legs);
        cpu.a[2] = legs + (u32)(start * 16); cpu.d[0] = 0; cpu.d[1] = (u32)rows;
        cpu.d[6] = (cpu.d[6] & 0xFFFF0000u) | (u16)((s16)cpu.d[6] + ldx);
        cpu.d[7] = (cpu.d[7] & 0xFFFF0000u) | (u16)((s16)cpu.d[7] + split);
        wr16(a5 + 0x1106, 4);
        if (call(f_002B82)) return 1;
        res &= cpu.d[0];
    }
    restore(&r);
    cpu.d[0] = res;
    return 2;
}

/* a new bullet ($15750: a4 the bullet, a6 the shooter): from where the gun is when walking */
void twin_bullet(void) {
    if (!g_twin) return;
    u32 a6 = cpu.a[6];
    int p = player_of(a6);
    if (p < 0 || tw[p].obj != a6 || !tw[p].leg1) return;
    int c = char_of(a6);
    if (c < 0) return;
    int k = aim8[tw[p].dir & 15];
    u32 a4 = cpu.a[4];
    wr16(a4, (u16)(rd16(a4) + gun_off[c][k][0]));
    wr16(a4 + 2, (u16)(rd16(a4 + 2) + gun_off[c][k][1]));
}

/* the game's specials routine ($1636E, every gameplay frame): pad_swap swaps the two characters'
   specials when player 2 is the CPU partner, as $16378-$16424 does for green + yellow */
void specials_frame(void) {
    static int was[2];
    u32 a5 = 0x3BF4Au;
    int press = 0;
    for (int port = 0; port < 2; port++) {
        int h = input_swap_held(port);
        if (h && !was[port]) press = 1;
        was[port] = h;
    }
    if (!press || rd16(a5 + 0xC8A) != 0) return;
    u32 p1 = a5 + 0x48E0, p2 = a5 + 0x4957;
    if (!(rd8(p1 + 0x6C) & 0x80) || !(rd8(p2 + 0x6C) & 0x80) || !(rd8(p2 + 0x45) & 0x20)) return;
    u16 c1 = rd16(a5 + 0x1176), c2 = rd16(a5 + 0x119E);
    int i;
    for (i = 0; i < 4 && rd8(a5 + 0xD92 + i) != (u8)c1; i++) ;
    if (i == 4) return;
    wr8(a5 + 0xD92 + i, (u8)c2); wr16(a5 + 0x1176, c2);
    for (i = 0; i < 4 && rd8(a5 + 0xD96 + i) != (u8)c2; i++) ;
    if (i == 4) return;
    wr8(a5 + 0xD96 + i, (u8)c1); wr16(a5 + 0x119E, c1);
    wr8(p1 + 0x49, rd8(p1 + 0x49) | 8); wr8(p2 + 0x49, rd8(p2 + 0x49) | 8);
}

/* for input.c: in gameplay (VBlank handler $56BC) with a player's control routine running in the
   last few frames. Before that (the GET READY wait, which wants fire) the pad's buttons stay classic. */
int twin_in_game(void) { return g_twin && rd32(0x106F4) == 0x156BCu && g_frame - last_control < 10; }
