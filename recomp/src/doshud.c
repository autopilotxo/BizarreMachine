/* DOS-style HUD (hud = dos in chaos.ini, needs tall_view = 1).

   The PC (DOS) version of The Chaos Engine replaced the Amiga status bar with small pieces
   drawn straight over the 320x200 playfield, much like the Mega Drive version. This module
   draws the same pieces, in the same places, from the DOS game's own graphics (STATUS.GFX,
   unpacked from CHAOS.DAT and kept next to the game; CHAOS.DAT itself works too), using the values the CD32 game keeps for its own
   status bar.

   Layout and piece coordinates come from the DOS executable's HUD routines (segment 2107 of
   the unpacked CHAOS.EXE); see docs/dos-hud.md. All positions are playfield pixels. */
#include "doshud.h"
#include "lzhuf.h"
#include "files.h"
#include "m68k.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ctype.h>
#include "cd32.h"
extern int g_fb_w;
static int strcasecmp_portable(const char *a, const char *b) {
    for (; *a && *b; a++, b++) { int d = tolower((unsigned char)*a) - tolower((unsigned char)*b); if (d) return d; }
    return (unsigned char)*a - (unsigned char)*b;
}

#define SHEET_W 320
#define SHEET_H 48

static u8  sheet[SHEET_W * SHEET_H];          /* STATUS.GFX, 8-bit chunky, colours 32..79 */
static u32 pal[256];                           /* ARGB */
static int ready;
static u32 g_a5;                               /* the game's A5 (global data base) */
int g_hud_style;                               /* 0 = CD32 status bar, 1 = DOS HUD */

void hud_note_a5(u32 a5) { g_a5 = a5; }
u32  doshud_a5(void) { return g_a5; }
int  doshud_ready(void) { return ready; }

/* ---- loading ------------------------------------------------------------------------ */

static u8 *read_file(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long len = ftell(f); fseek(f, 0, SEEK_SET);
    u8 *b = len > 0 ? malloc((size_t)len) : NULL;
    if (b && fread(b, 1, (size_t)len, f) != (size_t)len) { free(b); b = NULL; }
    fclose(f); if (b) *n = (size_t)len; return b;
}

/* CHAOS.DAT: u32 directory size, then entries { u8 len; char name[len]; u32 offset; u32 size } */
static u8 *dat_extract(const u8 *dat, size_t n, const char *want, size_t *outn) {
    if (n < 4) return NULL;
    size_t dir = dat[0] | dat[1] << 8 | dat[2] << 16 | (size_t)dat[3] << 24, p = 4;
    if (dir > n) return NULL;
    while (p < dir) {
        size_t len = dat[p]; if (p + 1 + len + 8 > dir) break;
        char name[64]; size_t l = len < 63 ? len : 63; memcpy(name, dat + p + 1, l); name[l] = 0;
        const u8 *q = dat + p + 1 + len;
        size_t off = q[0] | q[1] << 8 | q[2] << 16 | (size_t)q[3] << 24;
        size_t sz  = q[4] | q[5] << 8 | q[6] << 16 | (size_t)q[7] << 24;
        p += 1 + len + 8;
        if (strcasecmp_portable(name, want) == 0 && off + sz <= n) {
            u8 *raw = NULL; long un = lzhuf_decode(dat + off, sz, &raw);
            if (un < 0) { free(raw); return NULL; }
            *outn = (size_t)un; return raw;
        }
    }
    return NULL;
}

static int use_status(const u8 *g, size_t n) {
    if (n < 0x39E0 + 144 || n < SHEET_W * SHEET_H) return -1;
    memcpy(sheet, g, SHEET_W * SHEET_H);
    for (int i = 0; i < 256; i++) pal[i] = 0xFF000000u;
    for (int i = 0; i < 48; i++) {               /* the HUD's own palette: colours 32..79 */
        const u8 *c = g + 0x39E0 + i * 3;
        u32 r = (c[0] & 63) * 255 / 63, gg = (c[1] & 63) * 255 / 63, b = (c[2] & 63) * 255 / 63;
        pal[32 + i] = 0xFF000000u | r << 16 | gg << 8 | b;
    }
    return 0;
}

static int try_dir(const char *dir) {
    char path[1200]; size_t n = 0;
    if (files_resolve_in(dir, "STATUS.GFX", path, sizeof path) == 0) {      /* already extracted */
        u8 *raw = read_file(path, &n);
        if (raw) {
            u8 *g = NULL; long un = (n >= 4 && raw[0] | raw[1]) ? lzhuf_decode(raw, n, &g) : -1;
            int ok = un > 0 ? use_status(g, (size_t)un) : use_status(raw, n);   /* packed or not */
            free(g); free(raw);
            if (ok == 0) { printf("hud: %s\n", path); return 0; }
        }
    }
    if (files_resolve_in(dir, "CHAOS.DAT", path, sizeof path) == 0) {
        u8 *dat = read_file(path, &n);
        if (dat) {
            size_t gn = 0; u8 *g = dat_extract(dat, n, "STATUS.GFX", &gn);
            int ok = g ? use_status(g, gn) : -1;
            free(g); free(dat);
            if (ok == 0) { printf("hud: STATUS.GFX from %s\n", path); return 0; }
        }
    }
    return -1;
}

int doshud_init(const char *dos_dir, const char *base) {
    ready = 0;
    if (dos_dir && dos_dir[0] && try_dir(dos_dir) == 0) return ready = 1, 0;
    /* otherwise look in the usual places: a "dos" folder beside the game, or the data folders */
    const char *dirs[4] = { base, files_data_dir(), NULL, NULL };
    char sub[1100];
    for (int i = 0; i < 2; i++) {
        if (!dirs[i]) continue;
        snprintf(sub, sizeof sub, "%s/dos", dirs[i]);
        if (try_dir(sub) == 0 || try_dir(dirs[i]) == 0) return ready = 1, 0;
    }
    printf("hud: STATUS.GFX (the DOS HUD graphics) not found next to the game - using the CD32 status bar\n");
    return -1;
}

/* ---- drawing ------------------------------------------------------------------------ */

/* The DOS game builds each piece in a scratch buffer, then copies it to the screen with
   colour 0 transparent. Opaque copies into the scratch buffer can therefore clear pixels. */
#define TW 64
static u8 tmp[TW * 32];
static void t_clear(void) { memset(tmp, 0, sizeof tmp); }
static void t_put(int sx, int sy, int w, int h, int dx, int dy, int masked) {
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        int X = dx + x, Y = dy + y; if (X < 0 || Y < 0 || X >= TW || Y >= 32) continue;
        u8 c = sheet[(sy + y) * SHEET_W + sx + x];
        if (!masked || c) tmp[Y * TW + X] = c;
    }
}
static u32 *g_dst; static int g_alpha, g_lines = 200, g_bright = 256;   /* g_bright: the game's fade ($848, 0-256) */
static int g_xoff;                  /* wide = 1: player 2's corners move right, the counters stay centred */
static void t_show(int w, int h, int x0, int y0) {
    for (int y = 0; y < h; y++) {
        int Y = y0 + y; if (Y < 0 || Y >= g_lines) continue;
        for (int x = 0; x < w; x++) {
            int X = x0 + g_xoff + x; if (X < 0 || X >= g_fb_w) continue;
            u8 c = tmp[y * TW + x]; if (!c) continue;
            u32 *d = g_dst + Y * CD32_FB_W + X, a = pal[c];
            if (g_bright < 256) {
                u32 br = (u32)g_bright;
                a = 0xFF000000u | ((a >> 16 & 255) * br >> 8) << 16 | ((a >> 8 & 255) * br >> 8) << 8 | ((a & 255) * br >> 8);
            }
            if (g_alpha >= 255) *d = a;
            else {
                u32 b = *d, al = (u32)g_alpha, ia = 255 - al;
                *d = 0xFF000000u | (((a >> 16 & 255) * al + (b >> 16 & 255) * ia) / 255) << 16
                   | (((a >> 8 & 255) * al + (b >> 8 & 255) * ia) / 255) << 8 | ((a & 255) * al + (b & 255) * ia) / 255;
            }
        }
    }
}

static void small_digit(int d, int x) { t_put(140 + 8 * (d % 10), 2, 8, 8, x, 0, 0); }

/* health bar width table from the DOS game (indexed by health 0..100) */
static const u8 bar_tbl[101] = {
    1,1,2,2,2,2,3,3,3,3,4,4,4,6,6,6,7,7,7,7,8,8,8,10,10,10,11,11,11,11,12,12,12,14,14,14,15,15,15,15,
    16,16,16,18,18,18,19,19,19,19,20,20,20,22,22,22,23,23,23,23,24,24,24,26,26,26,26,27,27,27,28,28,28,
    30,30,30,30,31,31,31,32,32,32,34,34,34,34,35,35,35,36,36,36,38,38,38,38,39,39,39,40 };

static void draw_bar(int health, int maxh, int x0, int y0) {
    health = health < 0 ? 0 : health > 100 ? 100 : health;
    maxh = maxh < 0 ? 0 : maxh > 100 ? 100 : maxh;
    t_clear();
    t_put(251, 2, 42, 8, 0, 0, 0);                                   /* empty bar */
    int t = bar_tbl[maxh], w = t & ~3;                                /* yellow layer */
    if (t & 2) t_put(251, 18, 4, 8, w, 0, 1);
    if (w) t_put(251, 18, w, 8, 0, 0, 0);
    t = bar_tbl[health]; w = t & ~3;                                  /* red layer, orange half step */
    if (t & 2) t_put(223, 2, 4, 8, w + 1, 1, 1);
    if (w) t_put(251, 10, w, 8, 0, 0, 0);
    t_show(44, 8, x0, y0);
}

typedef struct { int present, chr, lives, score, health, maxh, special, count; } PlayerVals;

static void read_player(int i, PlayerVals *p) {
    u32 a5 = g_a5, P = a5 + (i ? 0x4957 : 0x48E0);
    u32 slot = a5 + ((rd8(P + 0x40) & 1) ? 0x1186 : 0x115E);
    p->chr = rd16(a5 + (i ? 0xE10 : 0xE0E));
    p->present = p->chr >= 1 && p->chr <= 6;
    int lives = rd16(a5 + 0x50 + 2 * i) & 0x7FFF;
    p->lives = lives ? lives - 1 : 0;
    p->score = (int)(rd32(a5 + 0x48 + 4 * i) & 0x7FFFFFFF);
    p->health = rd8(P + 0x48);
    p->maxh = rd16(slot + 4);
    int sp = rd16(slot + 0x18) & 0xFF;
    if ((int16_t)rd16(a5 + 0xD6E) >= 0) sp = 9;          /* same overrides as the CD32 status bar */
    if ((int16_t)rd16(a5 + 0xD80) >= 0) sp = 8;
    p->special = sp;
    p->count = rd8(P + 0x58);
}

static void draw_player(int i, const PlayerVals *p) {
    g_xoff = i ? g_fb_w - 320 : 0;
    /* portrait 16x25 (skull when the slot is empty or the player is out) */
    int dead = !p->present || (p->lives == 0 && p->health == 0 && (rd16(g_a5 + 0x50 + 2 * i) & 0x7FFF) == 0);
    t_clear();
    if (dead) t_put(230, 2, 16, 25, 0, 0, 0); else t_put((p->chr - 1) * 16, 3, 16, 25, 0, 0, 0);
    t_show(16, 25, i ? 243 : 8, 4);
    if (!p->present) return;
    /* score: five digits (six once it passes 99999, growing towards the portrait) */
    int s = p->score, nd = s > 99999 ? 6 : 5;
    t_clear(); for (int k = nd - 1, v = s; k >= 0; k--, v /= 10) small_digit(v % 10, k * 8);
    t_show(nd * 8, 8, (i ? 269 : 34) - (nd - 5) * 8, 4);
    /* lives */
    t_clear(); small_digit(p->lives / 10, 0); small_digit(p->lives % 10, 8);
    t_show(16, 8, i ? 244 : 9, 29);
    /* health */
    draw_bar(p->health, p->maxh, i ? 267 : 32, 20);
    /* special weapon box: frame, icon, charges */
    t_clear();
    t_put(96, 2, 32, 32, 0, 0, 0);
    if (p->special >= 1 && p->special <= 14) t_put((p->special - 1) * 16, 31, 16, 15, 3, 7, 0);
    for (int k = 0; k < p->count && k < 6; k++) t_put(226, 43, 16, 3, 19, 22 - 4 * k, 0);
    t_show(32, 28, i ? 280 : 8, g_lines - 30);              /* bottom corners */
}

void doshud_draw(u32 *playfield_top, int lines, int alpha) {
    if (!ready || !g_a5) return;
    g_dst = playfield_top; g_alpha = alpha; g_lines = lines;
    g_bright = (int16_t)rd16(g_a5 + 0x848);              /* follow the playfield's fade in / out */
    if (g_bright <= 0) return;
    if (g_bright > 256) g_bright = 256;
    for (int i = 0; i < 2; i++) { PlayerVals p; read_player(i, &p); draw_player(i, &p); }
    g_xoff = (g_fb_w - 320) / 2;
    if (rd8(g_a5 + 0xE7A)) return;                       /* the game hides the centre counters */
    /* nodes left: pawn + two large digits */
    u8 dee = rd8(g_a5 + 0xDEE); int v;
    if (!(dee & 0x10)) v = rd16(g_a5 + 0xAEC);
    else if (dee & 4) { v = (int16_t)rd16(g_a5 + 0xDF8); if (v < 0) v = 0; }
    else { v = rd8(g_a5 + 0x120F); if (v > 9) v = 0; v += 90; }
    v %= 100;
    t_clear(); t_put(128, 18, 8, 13, 0, 0, 0);
    t_put(140 + 8 * (v / 10), 10, 8, 16, 9, 0, 0); t_put(140 + 8 * (v % 10), 10, 8, 16, 18, 0, 0);
    t_show(26, 16, 146, 4);
    /* money: coin + four digits */
    int m = (int16_t)(rd32(g_a5 + 0xE0A) & 0xFFFF); if (m < 0) m = 0; m %= 10000;
    t_clear(); t_put(128, 10, 8, 8, 0, 0, 0);
    for (int k = 3, q = m; k >= 0; k--, q /= 10) small_digit(q % 10, 8 + k * 8);
    t_show(40, 8, 137, 28);
}
