/* Redraws the playfields of a level from the game's own data: the tile map, the tiles, and the list of
   objects. The game itself is not involved: it runs as always, 25 updates a second, and at each update
   scene_capture() notes what it is about to draw. The picture between two updates is the older one with
   camera and objects on their way to the newer; it can also be wider than the Amiga's.

   At the moment of an update it is pixel for pixel what the game draws (scene_check()). */
#include "scene.h"
#include "runtime.h"
#include "program.h"
#include "video.h"
#include "hooks.h"
#include "config.h"
#include "m68k.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint32_t g_out[SCREEN_OUT_W * SCREEN_VIEW_H];
int g_out_w = SCREEN_FB_W, g_out_h = SCREEN_VIEW_H, g_vsplit;

/* The A500 version: the picture has 16 colours (no palette banks); in the split screen both windows start at the
   same place for the hardware (the second view's first line is known), always 320 pixels from the left; and the
   scores and messages between the views are a strip of picture (lines $A8-$B2), not sprites. */
#define BAR_TOP (0xA8 - 0x16)
#define BAR_ROWS 11
#define MAXPRIM 768
#define TC 48                              /* tiles kept around the view */
#define TR 26
typedef struct { u32 obj, img, pat; s16 x, y, dx, dy; u8 wide, h, attr, behind, flash; } Prim;
typedef struct { u32 img, prio; } Tile;    /* prio: 0 none, 1 all of it, else a 16x16 mask */
typedef struct {
    int midx, midy, miny, maxy;           /* what the camera is centred on, before the room's limits */
    int camx, camy, minx, maxx, n;      /* the room is minx .. maxx */
    int shift, x0, x1;                    /* a room narrower than the view: where the game puts it */
    int col0, row0;
    Prim prim[MAXPRIM];
    Tile tile[TR][TC];
} View;
typedef struct { int valid, single, height; unsigned long frame; u32 level; u8 plane4; View v[2]; } Scene;
static Scene sc[2];                        /* 0 = the update before, 1 = the last one */

static u32 A5;
#define W(o)  rd16(A5 + V(o))
#define L(o)  rd32(A5 + V(o))
#define SW(a) ((s16)rd16(a))

static int is_behind(u32 o) {              /* what $8492 works out for the objects on screen */
    u8 f = rd8(o + 0x19);
    if (f & 0x10) return f >> 1 & 1;
    if (rd8(o + 0x12) & 4) return 0;
    int x = rd16(o), y = rd16(o + 2), x0 = x >> 4, y0 = y >> 4;
    int x1 = ((x + rd16(o + 0x56)) & 0xFFFF) >> 4, y1 = ((y + rd16(o + 0x54)) & 0xFFFF) >> 4;
    u32 rows = L(0x2FB8), map = L(0x2FC0); int mw = (s16)W(0x16AE), z = (s8)rd8(o + 0x3E);
    u32 p = map + (u32)(s32)(s16)(rd16(rows + (u32)y0 * 2) + x0);
    for (int r = 0; r <= y1 - y0; r++, p += (u32)mw)
        for (int c = 0; c <= x1 - x0; c++) { u8 t = rd8(p + (u32)c); if ((t & 0x80) && (s8)(t & 0x70) - z > 0) return 1; }
    return 0;
}

static void add_prim(View *v, u32 o, int frame, int dx, int dy, u32 pat, int fl) {
    frame = (s16)(frame + rd16(o + 0x4A));
    if (frame > (s16)W(0x3084) || frame < 0 || v->n >= MAXPRIM) return;
    u32 e = L(0x2FA8) + (u32)frame * 14;
    Prim *p = &v->prim[v->n++];
    p->obj = o; p->img = rd32(e);
    p->x = SW(o); p->y = SW(o + 2);
    p->dx = (s16)(dx + SW(e + 4)); p->dy = (s16)(dy + SW(e + 6));
    p->wide = rd16(e + 8) != 1; p->h = (u8)rd16(e + 10);
    p->attr = g_a500 ? 0 : rd8(o + 0x3F) & 0x7F; p->behind = (u8)is_behind(o);
    p->flash = (u8)fl; p->pat = pat;
}

/* one object, as $14232 */
static void add_object(View *v, u32 viewer, u32 o) {
    int t = (s8)rd8(o + 0x1D), vt = rd8(viewer + 0x1D), fl = 0; u32 pat = 0;
    if (rd8(o + 0x17) & 0x10) fl = 1;
    if ((rd8(o + 0x13) & 0x80) && !vt) return;
    if ((rd8(o + 0x12) & 1) && vt) return;
    if (t == 4 || t < 2) {
        int dither = 0;
        if (rd8(o + 0x7B) & 1) { fl |= 5; dither = 1; }
        else if (rd8(o + 0x79) & 0x80) {
            if (t == 4) { if (((vt + 1) & 255) == rd8(o + 0x136)) return; }
            else { if (o != viewer) return; fl |= 4; dither = 1; }
        }
        if (dither) { pat = L(0x1B86); if (L(0x41F6) & 2) pat += 8; }
    }
    int f = rd16(o + 0x46);
    if (f & 0x4000) {                      /* made of several pictures */
        u32 a = I(0xE2B2) + (u32)(s32)(s16)((f & 0x3FFF) * 2);
        for (int k = 0; k < 64; k++) {
            int d = SW(a); a += 2;
            if (!d) return;
            if (d < 0) { a += 8; continue; }     /* hit box */
            int dx = (s8)rd8(a), dy = (s8)rd8(a + 1); a += 2;
            add_prim(v, o, d, dx, dy, pat, fl);
        }
        return;
    }
    add_prim(v, o, f & 0x7FFF, 0, 0, pat, fl);
}

/* the objects in drawing order, as $338C sorts them: flat ones, then the players' flat states, then
   by layer and by how far down their feet are */
static void add_objects(View *v, u32 viewer, int x0, int x1, int y0, int y1) {
    static struct { u32 o; int key; } s[1024]; int n = 0, flat = 0;
    for (int k = 0; k < 12; k++) {
        u32 l = A5 + V(0x3530) + (u32)k * 8;
        if (rd8(l + 7) & 1) continue;
        int cnt = rd16(l); u32 p = rd32(l + 2);
        if (cnt > 1024) continue;
        for (; cnt--; p += 4) {
            u32 o = rd32(p) & 0xFFFFFF; int f = rd16(o + 0x18);
            if (!(f & 4)) continue;
            int x = SW(o), y = SW(o + 2), yb = (s16)(y + rd16(o + 0x54)), xr = (s16)(x + rd16(o + 0x56));
            if (x >= x1 || xr < x0 || y >= y1 || yb < y0) continue;
            int t = (s8)rd8(o + 0x1D);
            if (t < 2) {
                if (rd8(o + 0x180) == 0x14) yb -= 11;
                else if (f & 0x4000) { flat |= 1 << (t & 1); continue; }
            } else if (f & 0x4000) { add_object(v, viewer, o); continue; }
            yb += (s8)rd8(o + 0x52);
            int z = rd8(o + 0x3E) >> 4;
            if (z < 8 && n < 1024) { s[n].o = o; s[n].key = z << 20 | ((yb - v->camy + 4096) & 0xFFFF); n++; }
        }
    }
    if (flat & 1) add_object(v, viewer, L(0x2F5C));
    if (flat & 2) add_object(v, viewer, L(0x2F60));
    for (int i = 1; i < n; i++) {          /* stable */
        __typeof__(s[0]) t = s[i]; int j = i;
        while (j > 0 && s[j - 1].key > t.key) { s[j] = s[j - 1]; j--; }
        s[j] = t;
    }
    for (int i = 0; i < n; i++) add_object(v, viewer, s[i].o);
}

static void grab_tiles(View *v, int extra, int y) {
    u32 rows = L(0x2FB8), map = L(0x2FBC), tab = A5 + V(0x16B4), masks = L(0x2F64);
    int hi = (s16)W(0x30D8), pr = (s16)W(0x30D6), mw = (s16)W(0x16AE);
    v->col0 = ((v->camx - extra) >> 4) - 3; v->row0 = (y >> 4) - 3;
    for (int r = 0; r < TR; r++) for (int c = 0; c < TC; c++) {
        int col = v->col0 + c, row = v->row0 + r; Tile *t = &v->tile[r][c];
        t->img = 0; t->prio = 0;
        if (col < 0 || row < 0 || col >= mw || row >= 512) continue;
        u32 p = map + (u32)(s32)(s16)(rd16(rows + (u32)row * 2) + col);
        if (p >= CHIP_SIZE - 0x20000) continue;
        u32 idx = rd8(p) | (rd8(p + (u32)(s32)hi) & 0x10) << 4;
        t->img = rd32(tab + idx * 4) & 0xFFFFFF;
        if (rd8(p + (u32)(s32)pr * 2) & 0x80) t->prio = 1;
        else if (rd8(p + (u32)(s32)pr) & 0x80) t->prio = (masks + idx * 32) & 0xFFFFFF;
        if (t->img >= CHIP_SIZE - 128) t->img = 0;
        if (t->prio >= CHIP_SIZE - 32) t->prio = 0;
    }
}

#define DIVIDER 2
static int half_w(void) { return (g_out_w - DIVIDER) / 2; }
/* side by side (g_vsplit): the top left corner of a w x h view around the player, inside the room */
static void place(const View *v, int mx, int my, int w, int h, int *cx, int *cy) {
    int x = mx - w / 2, y = my - h / 2, lx = v->maxx - w, ly = v->maxy - h;
    *cx = lx < v->minx ? (v->minx + lx) / 2 : x < v->minx ? v->minx : x > lx ? lx : x;
    *cy = ly < v->miny ? (v->miny + ly) / 2 : y < v->miny ? v->miny : y > ly ? ly : y;
}
static int wide_extra(void) { return (SCREEN_OUT_W - SCREEN_FB_W) / 2; }

void scene_capture(void) {
    A5 = cpu.a[5];
    sc[0] = sc[1];
    Scene *s = &sc[1];
    s->valid = 1; s->single = rd8(A5 + V(0x76B)) != 0; s->height = W(0x58); s->frame = g_frame + 1; s->level = W(0x4152);
    s->plane4 = g_a500 ? 0 : (u8)((rd16(L(0x1B8A)) & 1) | (rd16(L(0x1B8A) + 2) & 1) << 1);
    for (int k = 0; k < (s->single ? 1 : 2); k++) {
        View *v = &s->v[k]; u32 p = L(k ? 0x2F60 : 0x2F5C);
        v->n = 0;
        v->camx = SW(p + 0x1BE); v->camy = SW(p + 0x1C0);
        v->minx = SW(p + 0x22C); v->maxx = SW(p + 0x22E) + SCREEN_FB_W;

        v->x0 = (W(k ? 0x1694 : 0xF22) & 0xFF) - 0x80; v->shift = v->x0; v->x1 = (W(k ? 0x1696 : 0xF24) & 0xFF) + 0x80;
        if (g_a500) {                       /* a small room: so many bytes into the picture ($13992) */
            v->x0 = v->shift = 0; v->x1 = s->single ? SCREEN_FB_W : v->x1 - 1;
            if (rd16(p + 0x1C2) < 20) { v->shift = rd16(rd32(p + 0x1CA) + 0x76A) * 8; v->x0 = v->shift - 1; v->x1 = v->x0 + rd16(p + 0x1C2) * 16; }
        }
        if (rd16(p + 0x1C2) < 20) v->maxx = v->minx + rd16(p + 0x1C2) * 16;
        { int rows = rd16(p + 0x1C4) * 16;
          v->miny = SW(p + 0x230); v->maxy = SW(p + 0x232) + (rows < s->height ? rows : s->height); }
        v->midx = SW(p) + SW(p + 0x1D2) + 16;                                        /* as $D28 */
        v->midy = SW(p + 2) - (s16)W(0x5C) + SW(p + 0x1CE) + s->height / 2;
        int y0 = v->camy, y1 = v->camy + s->height, ty, cx;        /* for either layout: it can change while paused */
        place(v, v->midx, v->midy, SCREEN_FB_W, 240, &cx, &ty);
        if (ty - 48 < y0) y0 = ty - 48;
        if (ty + 288 > y1) y1 = ty + 288;
        grab_tiles(v, wide_extra(), ty < v->camy ? ty : v->camy);
        add_objects(v, p, v->camx - wide_extra() * 2, v->camx + 320 + wide_extra() * 2, y0, y1);
    }
    if (sc[0].valid && (sc[0].single != s->single || sc[0].level != s->level)) sc[0].valid = 0;
}
void scene_reset(void) { sc[0].valid = sc[1].valid = 0; }

/* ---- drawing ---- */
static u8 idx[260][SCREEN_OUT_W];
static int win0, win1, winy0, winy1;       /* columns and rows of the view that show the room */
static int edge_quirk;                     /* tests: 16-pixel objects stop at the left edge as in the original */

static void draw_tiles(const View *v, int cx, int cy, int w, int h, int plane4) {
    u8 base = (u8)(plane4 << 4);
    for (int y = 0; y < h; y++) memset(idx[y], base, (size_t)w);
    for (int r = 0; r < TR; r++) for (int c = 0; c < TC; c++) {
        const Tile *t = &v->tile[r][c];
        int sx = (v->col0 + c) * 16 - cx, sy = (v->row0 + r) * 16 - cy;
        if (!t->img || sx <= -16 || sx >= w || sy <= -16 || sy >= h) continue;
        for (int y = 0; y < 16; y++) {
            if (sy + y < 0 || sy + y >= h) continue;
            const u8 *g = mem + t->img + y * 8;
            u32 a = (u32)g[0] << 8 | g[1], b = (u32)g[2] << 8 | g[3], d = (u32)g[4] << 8 | g[5], e = (u32)g[6] << 8 | g[7];
            u32 m = t->prio == 0 ? 0 : t->prio == 1 ? 0xFFFF : (u32)mem[t->prio + (u32)y * 2] << 8 | mem[t->prio + (u32)y * 2 + 1];
            u8 *o = idx[sy + y];
            for (int x = 0; x < 16; x++) {
                int k = 15 - x, px = sx + x;
                if (px < 0 || px >= w) continue;
                o[px] = (u8)(base | (a >> k & 1) | (b >> k & 1) << 1 | (d >> k & 1) << 2 | (e >> k & 1) << 3 | (m >> k & 1) << 6);
            }
        }
    }
}

static void draw_prim(const Prim *p, int x, int y, int w, int h, int level) {
    int n = p->wide ? 4 : 2, wd = n * 8;
    if (x <= -wd || x >= w || y >= h || y + p->h <= 0 || p->img >= CHIP_SIZE - 0x2000) return;
    int fc = p->flash & 2 ? 0 : g_a500 ? 1 : rd16(I(0x140F6) + (u32)(level & 7) * 2) & 63;
    int hidden_top = y < 0 ? -y : 0;       /* the dither pattern starts at the first row drawn */
    for (int r = hidden_top; r < p->h && y + r < h; r++) {
        const u8 *g = mem + p->img + r * n * 4;
        u8 *o = idx[y + r];
        for (int c = 0; c < wd; c++) {
            int px = x + c; if (px < 0 || px >= w) continue;
            int b = c >> 3, k = 7 - (c & 7);
            int v = (g[b] >> k & 1) | (g[n + b] >> k & 1) << 1 | (g[2 * n + b] >> k & 1) << 2 | (g[3 * n + b] >> k & 1) << 3;
            if (!v) continue;
            if (p->behind && (o[px] & 64)) continue;
            if (p->flash & 3) o[px] = (u8)(fc | (o[px] & 64));
            if (p->flash & 1 && !(p->flash & 4)) continue;
            if (p->flash & 4 && !(rd8(p->pat + (u32)(r - hidden_top) * 8 + (u32)b) >> k & 1)) continue;
            o[px] = (u8)(v | (p->attr & 3) << 4 | (o[px] & 64));
        }
    }
}

static int mix(int a, int b, double f) {
    int d = b - a;
    if (d > 40 || d < -40) return f >= 1 ? b : a;
    double r = a + d * f; return (int)(r + 32768.5) - 32768;
}

/* view k of scenes a -> b, fraction f of the way, into idx[] and win0 .. winy1. A finished picture (a = b) is kept:
   after a level the game may load other things over the tiles while the last picture is still on screen. */
static void draw_view_now(const Scene *a, const Scene *b, int k, double f, int w, int h, int around);
static void draw_view(const Scene *a, const Scene *b, int k, double f, int w, int h, int around) {
    static struct { unsigned long frame; int w, h, around, quirk, win[4]; u8 idx[260][SCREEN_OUT_W]; } kept[2];
    __typeof__(kept[0]) *c = &kept[k & 1];
    if (a == b && c->frame == a->frame && c->w == w && c->h == h && c->around == around && c->quirk == edge_quirk) {
        memcpy(idx, c->idx, sizeof idx); win0 = c->win[0]; win1 = c->win[1]; winy0 = c->win[2]; winy1 = c->win[3];
        return;
    }
    draw_view_now(a, b, k, f, w, h, around);
    if (a != b) return;
    c->frame = a->frame; c->w = w; c->h = h; c->around = around; c->quirk = edge_quirk;
    memcpy(c->idx, idx, sizeof idx); c->win[0] = win0; c->win[1] = win1; c->win[2] = winy0; c->win[3] = winy1;
}
static void draw_view_now(const Scene *a, const Scene *b, int k, double f, int w, int h, int around) {
    const View *v = &a->v[k], *u = &b->v[k];
    int cx = v->camx, cy = v->camy, jump = abs(u->camx - cx) > 40 || abs(u->camy - cy) > 40;
    if (a != b && !jump) { cx = mix(cx, u->camx, f); cy = mix(cy, u->camy, f); }
    winy0 = 0; winy1 = h;
    if (around) {                           /* side by side: centred on the player */
        int mx = v->midx, my = v->midy;
        if (a != b && !jump) { mx = mix(mx, u->midx, f); my = mix(my, u->midy, f); }
        place(v, mx, my, w, h, &cx, &cy);
        win0 = v->minx - cx; win1 = v->maxx - cx;
        winy0 = v->miny - cy; winy1 = v->maxy - cy;
    } else if (w > SCREEN_FB_W) {                  /* wide: stay inside the room, and black beside a small one */
        int lo = v->minx, hi = v->maxx - w;
        cx -= (w - SCREEN_FB_W) / 2;
        if (hi < lo) cx = (lo + hi) / 2; else if (cx < lo) cx = lo; else if (cx > hi) cx = hi;
        win0 = v->minx - cx; win1 = v->maxx - cx;
    } else { cx -= v->shift; if (g_a500) cx++; win0 = v->x0; win1 = v->x1; }      /* (the A500 version shows the picture a pixel further left) */
    if (win0 < 0) win0 = 0;
    if (win1 > w) win1 = w;
    draw_tiles(v, cx, cy, w, h, a->plane4);
    for (int i = 0, j = 0; i < v->n; i++) {
        const Prim *p = &v->prim[i];
        int x = p->x, y = p->y;
        if (a != b && !jump) {
            int q = -1;                     /* the same object in the newer list */
            for (int t = 0; t < u->n; t++) { int z = (j + t) % u->n; if (u->prim[z].obj == p->obj) { q = z; break; } }
            if (q >= 0) {
                const Prim *n = &u->prim[q]; j = q;
                if (abs(n->x - x) <= 40 && abs(n->y - y) <= 40) { x = mix(x, n->x, f); y = mix(y, n->y, f); }
            }
        }
        x += p->dx - cx;
        if (edge_quirk && !p->wide && x < -(v->camx & 15) && x > -(v->camx & 15) - 16) x = -(v->camx & 15);
        draw_prim(p, x, y + p->dy - cy, w, h, (int)a->level);
    }
}

static int level_display(void) {           /* the copper list of the split screen or the single view is up */
    A5 = game_a5(); if (!A5) return 0;
    u32 h = L(0x774);
    return h == I(0x12392) || h == I(0x1250A);
}
int scene_live(void) {
    if (!sc[1].valid) return 0;
    if (!level_display()) { scene_reset(); return 0; }
    return sc[0].valid;                    /* the original shows the first update when the second is drawn */
}

static void lines(const Scene *a, const Scene *b, double f, int w, u32 *out, int top, int rows) {
    int ofs = (w - SCREEN_FB_W) / 2, view = -1;
    for (int y = 0; y < rows; y++) {
        const LineInfo *l = &g_line[top + y]; const u32 *pal = g_linepal[l->pal]; u32 *o = out + y * w;
        int k = !a->single && top + y + 0x16 >= 0xA9;
        int r = top + y + 0x16 - (g_a500 && k ? 0xB3 : l->vstart), bar = g_a500 && !a->single && top + y >= BAR_TOP && top + y < BAR_TOP + BAR_ROWS;
        if (l->on && k != view) { draw_view(a, b, k, f, w, a->height, 0); view = k; }
        if (l->on && r >= 0 && r < a->height) { for (int x = 0; x < w; x++) o[x] = x >= win0 && x < win1 ? pal[idx[r][x] & 63] : 0xFF000000u; }
        else for (int x = 0; x < w; x++) o[x] = 0xFF000000u;
        if (bar) memcpy(o + ofs + 48, g_fb + (top + y) * SCREEN_FB_W + 48, (SCREEN_FB_W - 48) * 4);
        const u32 *s = g_sprites + (top + y) * SCREEN_FB_W;
        for (int x = 0; x < SCREEN_FB_W; x++) if (s[x]) o[x < 48 ? x : x + ofs] = s[x];      /* the panel stays at the left edge */
    }
}

static void put(int x, int y, u32 c) { if (c && x >= 0 && x < g_out_w && y >= 0 && y < g_out_h) g_out[y * g_out_w + x] = c; }

/* ---- 240 lines, one above the other: two views of 114 lines, the scores between them ----
   Each view follows its player as the game does, only inside a lower window. The panels are 112 lines high, so
   there is no room left for the radar between them: it is at the right edge. */
#define LOW_VIEW 114
#define LOW_BAR 12
static void stacked_panels(void) {
    int w = g_out_w, ofs = (w - SCREEN_FB_W) / 2, second = LOW_VIEW + LOW_BAR;
    for (int i = LOW_VIEW * w; i < second * w; i++) g_out[i] = 0xFF000000u;
    if (g_a500)
        for (int r = 0; r < BAR_ROWS; r++) for (int x = 48; x < SCREEN_FB_W; x++) {
            u32 c = g_fb[(BAR_TOP + r) * SCREEN_FB_W + x]; if (c & 0xFFFFFF) put(x + ofs, LOW_VIEW + 1 + r, c);
        }
    for (int r = 0; r < SCREEN_FB_H; r++) for (int x = 0; x < SCREEN_FB_W; x++) {
        u32 c = g_sprites[r * SCREEN_FB_W + x];
        if (!c) continue;
        if (x < 48) {
            if (r < 136) put(x, r - 18, c);
            else if (r < 168) put(w - 32 + x, r - 136 + LOW_VIEW + LOW_BAR / 2 - 16, c);
            else put(x, r - 167 + second, c);
        } else if (r >= 146 && r < 157) put(x + ofs, r - 146 + LOW_VIEW + 1, c);
        else if (r < 146) put(x + ofs, r - 18 - (128 - LOW_VIEW) / 2, c);              /* messages */
        else put(x + ofs, r - 146 - (128 - LOW_VIEW) / 2 + second, c);
    }
}
static void stacked(const Scene *a, const Scene *b, double f) {
    int w = g_out_w;
    for (int i = 0; i < w * g_out_h; i++) g_out[i] = 0xFF000000u;
    for (int k = 0; k < 2; k++) {
        const LineInfo *l = &g_line[k ? 230 : 80];
        if (!l->on) continue;
        const u32 *pal = g_linepal[l->pal]; u32 *o = g_out + (k ? LOW_VIEW + LOW_BAR : 0) * w;
        draw_view(a, b, k, f, w, LOW_VIEW, 1);
        for (int y = winy0 < 0 ? 0 : winy0; y < LOW_VIEW && y < winy1; y++)
            for (int x = win0; x < win1; x++) o[y * w + x] = pal[idx[y][x] & 63];
    }
    stacked_panels();
}

/* ---- side by side: 426 x 240, the panels at the outer edges, scores and radar bottom middle ---- */
static void side_panels(int single) {
    int w = g_out_w, h = g_out_h, half = half_w();
    if (single) {                           /* one view: as in the wide mode */
        for (int r = 0; r < SCREEN_FB_H; r++) for (int x = 0; x < SCREEN_FB_W; x++)
            put(x < 48 ? x : x + (w - SCREEN_FB_W) / 2, r - g_view_top, g_sprites[r * SCREEN_FB_W + x]);
        return;
    }
    /* framebuffer rows of the original screen: view 1 from 18, radar 136-167, scores 146-157, view 2 from 157 */
    int x0 = (w - 202) / 2, x1 = (w + 202) / 2;
    if (g_a500)                             /* the strip, as wide as what is in it */
        for (int r = BAR_TOP; r < BAR_TOP + BAR_ROWS; r++) for (int x = 48; x < SCREEN_FB_W; x++)
            if (g_fb[r * SCREEN_FB_W + x] & 0xFFFFFF) { int at = x + w / 2 - 160; if (at - 4 < x0) x0 = at - 4; if (at + 5 > x1) x1 = at + 5; }
    if (x0 < 0) x0 = 0;
    if (x1 > w) x1 = w;
    for (int y = h - 12; y < h; y++) for (int x = x0; x < x1; x++) g_out[y * w + x] = 0xFF000000u;
    if (g_a500)
        for (int r = 0; r < BAR_ROWS; r++) for (int x = 48; x < SCREEN_FB_W; x++) {
            u32 c = g_fb[(BAR_TOP + r) * SCREEN_FB_W + x]; if (c & 0xFFFFFF) put(x + w / 2 - 160, h - 11 + r, c);
        }
    for (int r = 0; r < SCREEN_FB_H; r++) for (int x = 0; x < SCREEN_FB_W; x++) {
        u32 c = g_sprites[r * SCREEN_FB_W + x];
        if (!c) continue;
        if (x < 48) {
            if (r < 136) put(x, r - 18, c);
            else if (r < 168) put(x + w / 2 - 16, r - 136 + h - 12 - 32, c);
            else put(x < 18 ? w - 20 + x : w - 50 + x, r - 167, c);       /* icons outside, energy inside */
        } else if (r >= 146 && r < 157) put(x + w / 2 - 160, r - 146 + h - 11, c);
        else if (r < 146) put(x - 160 + half / 2, r - 18 + (h - 128) / 2, c);          /* messages: above the player */
        else put(x - 160 + w - half / 2, r - 146 + (h - 128) / 2, c);   /* (the game has player 2's 11 rows higher) */
    }
}
static void side_by_side(const Scene *a, const Scene *b, double f) {
    int views = a->single ? 1 : 2, vw = a->single ? g_out_w : half_w();
    for (int i = 0; i < g_out_w * g_out_h; i++) g_out[i] = 0xFF000000u;
    for (int k = 0; k < views; k++) {
        const LineInfo *l = &g_line[a->single ? 130 : k ? 230 : 80];       /* a line of that view: its colours */
        if (!l->on) continue;
        const u32 *pal = g_linepal[l->pal]; int left = k ? g_out_w - vw : 0;
        draw_view(a, b, k, f, vw, g_out_h, 1);
        for (int y = winy0 < 0 ? 0 : winy0; y < g_out_h && y < winy1; y++)
            for (int x = win0; x < win1; x++) g_out[y * g_out_w + left + x] = pal[idx[y][x] & 63];
    }
    side_panels(a->single);
}

static void compose(double vt) {
    int w = g_out_w, ofs = (w - SCREEN_FB_W) / 2;
    if (!scene_live() || !(g_config.smooth || w > SCREEN_FB_W || g_out_h == 240)) {
        if (g_out_h == 240 && !g_interpret && level_display()) {
            for (int i = 0; i < w * g_out_h; i++) g_out[i] = 0xFF000000u;
            int single = L(0x774) == I(0x12392);
            if (g_vsplit || single) side_panels(single); else stacked_panels();
            return;
        }
        int panel = w > SCREEN_FB_W && !g_interpret && level_display();   /* a level about to start: only the panel yet */
        int crop = (SCREEN_VIEW_H - g_out_h) / 2;                         /* (menus are 200 lines high) */
        for (int y = 0; y < g_out_h; y++) {
            u32 *o = g_out + y * w;
            for (int x = 0; x < w; x++) o[x] = 0xFF000000u;
            const u32 *s = g_sprites + (g_view_top + crop + y) * SCREEN_FB_W;
            if (panel) { int r = g_view_top + crop + y;
                if (g_a500 && r >= BAR_TOP && r < BAR_TOP + BAR_ROWS && L(0x774) == I(0x1250A)) memcpy(o + ofs + 48, g_fb + r * SCREEN_FB_W + 48, (SCREEN_FB_W - 48) * 4);
                for (int x = 0; x < SCREEN_FB_W; x++) if (s[x]) o[x < 48 ? x : x + ofs] = s[x]; }
            else memcpy(o + ofs, g_fb + (g_view_top + crop + y) * SCREEN_FB_W, SCREEN_FB_W * 4);
        }
        return;
    }
    const Scene *a = &sc[0], *b = &sc[1]; double f = 1;
    if (a->valid) {
        double span = (double)(b->frame - a->frame);
        if (span < 1) span = 1;
        if (span > 4) span = 4;
        f = (vt - (double)b->frame) / span;
        if (f < 0) f = 0;
        if (!g_config.smooth) f = f >= 1 ? 1 : 0;
    }
    if (f >= 1) a = b;
    if (g_vsplit || (g_out_h == 240 && a->single)) side_by_side(a, b, f);
    else if (g_out_h == 240) stacked(a, b, f);
    else lines(a, b, f, w, g_out, g_view_top, SCREEN_VIEW_H);
}

void scene_compose(double vt) { compose(vt); pause_overlay(); }

void scene_check(void) {
    static u32 t[SCREEN_FB_W * SCREEN_FB_H]; static Scene hist[3]; static unsigned long hf, tot, bad;
    if (g_out_h == 240 || !scene_live()) return;
    if (sc[1].frame != hf) { hist[0] = hist[1]; hist[1] = hist[2]; hist[2] = sc[1]; hf = sc[1].frame; }
    int best = 1 << 30, bk = 0, by = 0, bx = 0;
    edge_quirk = 1;
    for (int k = 2; k >= 0; k--) if (hist[k].valid) {
        lines(&hist[k], &hist[k], 1, SCREEN_FB_W, t, 0, SCREEN_FB_H);
        int n = 0, fy = -1, fx = -1;
        for (int y = 0; y < SCREEN_FB_H; y++) for (int x = 0; x < SCREEN_FB_W; x++)
            if (t[y * SCREEN_FB_W + x] != g_fb[y * SCREEN_FB_W + x]) { if (!n) { fy = y; fx = x; } n++; }
        if (n < best) { best = n; bk = k; by = fy; bx = fx; }
    }
    tot++; edge_quirk = 0;
    if (best && best < 1 << 30) { bad++; printf("scene f%lu: %d pixels differ (scene %d), first at %d,%d; bad %lu of %lu\n", g_frame, best, bk, bx, by, bad, tot);
        const char *d = getenv("CHAOS_SCENEDUMP");
        if (d && (unsigned long)atol(d) == g_frame) { lines(&hist[bk], &hist[bk], 1, SCREEN_FB_W, t, 0, SCREEN_FB_H);
            FILE *f = fopen("/tmp/sd.raw", "wb"); fwrite(t, 1, sizeof t, f); fwrite(g_fb, 1, sizeof t, f); fclose(f); } }
    else if (tot % 1000 == 0) printf("scene f%lu: ok, bad %lu of %lu\n", g_frame, bad, tot);
}
