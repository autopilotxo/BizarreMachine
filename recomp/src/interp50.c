/* [video] smooth = 1: gameplay at 50 fps, after the fan-made 50 fps patch for the AGA floppy
   version (found applied to the AGA Disk.1, code appended at $86F10 of its main file).

   The game updates the world once every two VBlanks ($AB9(a5) = 2: the VBlank handler $56BC swaps
   buffers only after two VBlanks). The patch leaves the game logic at 25 Hz but draws an extra
   frame in between: before the main loop draws a frame (jsr $418E at $1D90) it
   - sets $AB9 to 1, so every finished frame is shown for one VBlank;
   - moves the camera ($B02/$B04) and every active object ($3F94(a5), 100 records of $77 bytes,
     bit 7 of $6C = active) halfway back towards where they were drawn last time, unless it moved
     more than 32 pixels (a jump);
   - draws and shows that frame ($418E, $1FF6C, $1204A, $5D7E: the same calls the main loop makes),
     with the effects list at $1D90(a5) (40 x 14 bytes) saved and restored around it and the frame
     counter $AC8 put back;
   - puts the real positions back, remembers them for next time and lets the main loop draw the
     real frame.
   The AGA addresses map one to one onto the CD32 ones (a5 offsets +$24/+$5C, code moved).
   One addition: an object is only moved if it was also active last frame, so a new object in a
   recycled record doesn't appear halfway from the old one.

   At refresh = 60 the same idea gives 60 fps at the PAL game speed (see interp50_frame). */
#include "m68k.h"
#include "funcs.h"
#include <stdio.h>
#include <stdlib.h>

#define OBJS    0x3F94u
#define OBJSZ   0x77u
#define NOBJ    100
#define FXLIST  0x1D90u
#define FXSIZE  560u
#define NEAR    32

int g_interp50;
extern int g_ntsc;

static int have_prev, pending, carry;
static s16 prev_cam[2];
static s16 prev_pos[NOBJ][2];
static u8 prev_on[NOBJ];
static s16 cam[2], pos[NOBJ][2], camdx;

static int call(void (*f)(u32)) {
    u32 sp = cpu.a[7];
    PUSH32(0x00011D96u);
    f(cpu.a[7]);
    if (cpu.a[7] != sp) { if (cpu.a[7] > sp) return 1; call_check_fail(sp, 0x00011D96u); }
    return 0;
}

/* the position shown a fraction num/den of the way from prev to cur (cur if it jumped) */
static int near(s16 cur, s16 prev) { s16 d = (s16)(cur - prev); return d <= NEAR && d >= -NEAR; }
static s16 blend(s16 cur, s16 prev, int num, int den) {
    int d = (s16)(cur - prev), back = d * (den - num);
    int q = back >= 0 ? back / den : -((-back + den - 1) / den);    /* floor, like asr */
    return (s16)(cur - q);
}

/* draw camera and objects num/den of the way from the last update to this one */
static void apply(u32 a5, int num, int den) {
    s16 x = near(cam[0], prev_cam[0]) ? blend(cam[0], prev_cam[0], num, den) : cam[0];
    s16 y = near(cam[1], prev_cam[1]) ? blend(cam[1], prev_cam[1], num, den) : cam[1];
    camdx = (s16)(x - cam[0]);
    wr16(a5 + 0xB02, (u16)x); wr16(a5 + 0xB04, (u16)y);
    if (rd8(a5 + 0x120E)) wr16(a5 + 0x1218, (u16)x);     /* screen shake: its fine scroll */
    for (int i = 0; i < NOBJ; i++) {
        u32 o = a5 + OBJS + i * OBJSZ;
        if (!(rd8(o + 0x6C) & 0x80) || !prev_on[i]) continue;
        if (!near(pos[i][0], prev_pos[i][0]) || !near(pos[i][1], prev_pos[i][1])) continue;
        wr16(o, (u16)blend(pos[i][0], prev_pos[i][0], num, den));
        wr16(o + 2, (u16)blend(pos[i][1], prev_pos[i][1], num, den));
    }
}

static void restore(u32 a5) {
    wr16(a5 + 0xB04, (u16)cam[1]);
    if (rd8(a5 + 0x120E)) wr16(a5 + 0x1218, (u16)cam[0]);
    for (int i = 0; i < NOBJ; i++) {
        u32 o = a5 + OBJS + i * OBJSZ;
        wr16(o, (u16)pos[i][0]); wr16(o + 2, (u16)pos[i][1]);
    }
}

/* At $1D90, before the real frame is drawn; 1 if the stack was unwound (quit to title).
   50 Hz: two frames per update, at 1/2 and 1 (the AGA patch).
   60 Hz: an update lasts 12/5 VBlanks (the game keeps its PAL speed of 25 updates a second), so
   updates get 2 or 3 frames in the pattern 2,2,3,2,3, each drawn where things are at the moment it
   is shown, in twelfths of an update: 5/12 and 10/12, 3/12 and 8/12, 1/12, 6/12 and 11/12, ... The
   last one is drawn by the main loop itself and put back at $1DAA (interp50_after). */
int interp50_frame(void) {
    pending = 0;
    { extern void cheats_frame(void); cheats_frame(); }
    {   /* CHAOS_NODES=FRAME:N (testing): activate N nodes, as if the players had reached them */
        static long f = -2; static int nn; extern unsigned long g_frame;
        if (f == -2) { const char *e = getenv("CHAOS_NODES"); f = -1; if (e) sscanf(e, "%ld:%d", &f, &nn); }
        if (f >= 0 && (long)g_frame >= f) {
            f = -1;
            for (int k = 0; k < nn; k++) {
                u32 sd[8], sa[8]; for (int i = 0; i < 8; i++) { sd[i] = cpu.d[i]; sa[i] = cpu.a[i]; }
                SETW(cpu.d[0], 0xFFFF); SETW(cpu.d[4], 0);
                PUSH32(0x00011D90u); f_012444(cpu.a[7]);
                for (int i = 0; i < 8; i++) { cpu.d[i] = sd[i]; cpu.a[i] = sa[i]; }
            }
            fprintf(stderr, "nodes left %d\n", (s16)rd16(cpu.a[5] + 0xDF8));
        }
    }
    {   /* CHAOS_TELEPORT=FRAME:X:Y (testing): move both players there once */
        static long f = -2; static int tx, ty, th = -1; extern unsigned long g_frame;
        if (f == -2) { const char *e = getenv("CHAOS_TELEPORT"); f = -1; if (e) sscanf(e, "%ld:%d:%d:%d", &f, &tx, &ty, &th); }
        if (f >= 0 && (long)g_frame >= f) {
            for (int k = 0; k < 2; k++) { u32 r = cpu.a[5] + 0x48E0 + k * 0x77; int x = tx + k * 32;
                wr16(r, x); wr16(r + 2, ty); wr16(r + 4, x); wr16(r + 6, ty); if (th >= 0) wr16(r + 8, th); }
            f = -1;
        }
    }
    {   /* CHAOS_CAMSWEEP=STARTFRAME (testing): the camera follows a path over the whole map */
        static long start = -2; extern unsigned long g_frame;
        if (start == -2) { const char *e = getenv("CHAOS_CAMSWEEP"); start = e ? atol(e) : -1; }
        if (start >= 0 && (long)g_frame >= start) {
            u32 a5 = cpu.a[5];
            int w = rd16(a5 + 0xB20) * 16, h = rd16(a5 + 0xB22) * 16;
            extern int g_wide; int vw = g_wide ? 432 : 320, vh = 240;
            int t = (int)((long)g_frame - start) / 2;
            int maxx = w - vw > 0 ? w - vw : 0, maxy = h - vh > 0 ? h - vh : 0;
            /* path: up to the top, right, back down, left, ... at 3 px a tick */
            static int cx = -1, cy, seg, n;
            (void)t;
            if (cx < 0) { cx = rd16(a5 + 0xB02); cy = rd16(a5 + 0xB04); }
            static const int dx[4] = { 0, 3, 0, -3 }, dy[4] = { -3, 0, 3, 0 }, len[4] = { 400, 60, 400, 50 };
            cx += dx[seg]; cy += dy[seg];
            if (++n >= len[seg]) { n = 0; seg = (seg + 1) & 3; }
            if (cx < 0) cx = 0; if (cx > maxx) cx = maxx;
            if (cy < 0) cy = 0; if (cy > maxy) cy = maxy;
            int px = cx, py = maxy - cy;
            wr16(a5 + 0xB02, (u16)px); wr16(a5 + 0xB04, (u16)(maxy - py));
            if (getenv("CHAOS_FULLREDRAW")) wr8(a5 + 0x110D, 1);   /* reference: redraw the whole view */
        }
    }
    {   /* CHAOS_TICKLOG: VBlanks per game update (2 = full speed at 50 Hz) */
        static int on = -1; static unsigned long last, n, sum, worst;
        extern unsigned long g_frame;
        if (on < 0) on = getenv("CHAOS_TICKLOG") != NULL;
        if (on) { unsigned long d = g_frame - last; last = g_frame; if (d < 20) { sum += d; n++; if (d > worst) worst = d; }
                  if (n == 100) { printf("ticks f%lu: %.2f vbl/update, worst %lu\n", g_frame, sum / 100.0, worst); n = sum = worst = 0; } }
    }
    if (!g_interp50 && !g_ntsc) return 0;
    u32 a5 = cpu.a[5];
    int k, den, num[3];
    if (g_ntsc) {
        int c = carry, budget = c + 12;
        k = budget / 5; carry = budget - 5 * k; den = 12;
        for (int j = 0; j < k; j++) num[j] = 5 * (j + 1) - c;
    } else { k = 2; den = 2; num[0] = 1; num[1] = 2; }
    if (!g_interp50) { wr8(a5 + 0xAB9, (u8)k); return 0; }   /* 60 Hz, smooth = 0: hold each update k VBlanks */
    wr8(a5 + 0xAB9, 1);

    cam[0] = (s16)rd16(a5 + 0xB02); cam[1] = (s16)rd16(a5 + 0xB04);
    u8 on[NOBJ];
    for (int i = 0; i < NOBJ; i++) {
        u32 o = a5 + OBJS + i * OBJSZ;
        pos[i][0] = (s16)rd16(o); pos[i][1] = (s16)rd16(o + 2);
        on[i] = rd8(o + 0x6C) & 0x80;
    }
    if (!have_prev) {
        prev_cam[0] = cam[0]; prev_cam[1] = cam[1];
        for (int i = 0; i < NOBJ; i++) { prev_pos[i][0] = pos[i][0]; prev_pos[i][1] = pos[i][1]; prev_on[i] = on[i]; }
        have_prev = 1;
    }
    static u8 fx[FXSIZE];
    for (u32 i = 0; i < FXSIZE; i++) fx[i] = rd8(a5 + FXLIST + i);

    for (int j = 0; j < k - 1; j++) {
        apply(a5, num[j], den);
        if (call(f_00418E) || call(f_01FF6C) || call(f_01204A) || call(f_005D7E)) { have_prev = 0; return 1; }
        a5 = cpu.a[5];
        for (u32 i = 0; i < FXSIZE; i++) wr8(a5 + FXLIST + i, fx[i]);
        wr16(a5 + 0xB02, (u16)cam[0]);
        restore(a5);
        wr16(a5 + 0xAC8, (u16)(rd16(a5 + 0xAC8) - 1));
    }
    if (num[k - 1] < den) {
        /* the main loop's own frame, drawn short of the update too; the camera word it pushed
           before the screen shake ($1D5A) is popped before the buffer swap reads the scroll */
        apply(a5, num[k - 1], den);
        wr16(cpu.a[7], (u16)(rd16(cpu.a[7]) + camdx));
        pending = 1;
    }
    prev_cam[0] = cam[0]; prev_cam[1] = cam[1];
    for (int i = 0; i < NOBJ; i++) { prev_pos[i][0] = pos[i][0]; prev_pos[i][1] = pos[i][1]; prev_on[i] = on[i]; }
    return 0;
}

/* At $1DAA, after the main loop's frame is shown: real camera and positions back for the game */
void interp50_after(void) {
    if (!pending) return;
    u32 a5 = cpu.a[5];
    pending = 0;
    wr16(a5 + 0xB02, (u16)(rd16(a5 + 0xB02) - camdx));
    restore(a5);
}

/* a new level or a return to the title: nothing to blend with */
void interp50_reset(void) { have_prev = 0; pending = 0; carry = 0; }

/* Debug: CHAOS_TILECHECK=1 checks the playfield buffer just drawn by $418E
   against the map, and prints the mismatching words per frame. */
void dbg_mapdump(void);
void tilecheck(void)
{
    dbg_mapdump();
    static int on = -1;
    if (on < 0) { on = getenv("CHAOS_TILECHECK") != NULL; fprintf(stderr, "TC init %d\n", on); }
    if (!on) return;
    extern int g_tall, g_wide; extern unsigned long g_frame;
    u32 a5 = cpu.a[5];
    int rb = g_wide ? 0x40 : 0x30;
    int ring = g_wide ? 0x4000 : g_tall == 2 ? 0x3000 : g_tall == 1 ? 0x2700 : 0x2100;
    int ps = ring + rb;
    int lines = ring / rb - 16, cols = g_wide ? 28 : 21;
    u32 buf = rd32(a5 + 0xA62), map = rd32(a5 + 0xB1C);
    int cx = (s16)rd16(a5 + 0xB02), cy = (s16)rd16(a5 + 0xB04);
    int mw = rd16(a5 + 0xB20), mh = rd16(a5 + 0xB22), mrb = rd16(a5 + 0xB26);
    int off = rd16(a5 + 0x10F8);
    int bad = 0, minL = 9999, maxL = -1, minC = 99, maxC = -1;
    static unsigned char badmap[256][32];
    for (int L = 0; L < lines; L++) {
        int o = off + L * rb; if (o >= ring) o -= ring;
        int wy = cy + L, ty = wy >> 4, yy = wy & 15;
        if (ty >= mh) break;
        for (int c = 0; c < cols; c++) {
            int tx = (cx >> 4) + c; if (tx >= mw) break;
            int idx = rd16(map + ty * mrb + tx * 2) & 0x1FF;
            u32 g = rd32(a5 + 0x7A + idx * 4);
            int m = 0;
            for (int p = 0; p < 4; p++)
                if (rd16(buf + o + 2 * c + p * ps) != rd16(g + yy * 8 + 2 * p)) m = 1;
            badmap[L][c] = m;
            if (m) { bad++; if (L < minL) minL = L; if (L > maxL) maxL = L; if (c < minC) minC = c; if (c > maxC) maxC = c; }
        }
    }
    { const char *d = getenv("CHAOS_TCDUMP"); if (d && (unsigned long)atol(d) == g_frame) {
        FILE *f = fopen("/tmp/tcdump.pgm", "wb"); int W = cols * 16; fprintf(f, "P5 %d %d 255\n", W, lines * 2);
        for (int half = 0; half < 2; half++) for (int L = 0; L < lines; L++) {
            int o = off + L * rb; if (o >= ring) o -= ring;
            int wy = cy + L, ty = wy >> 4, yy = wy & 15;
            for (int c = 0; c < cols; c++) {
                int idx = rd16(map + ty * mrb + ((cx >> 4) + c) * 2) & 0x1FF; u32 g = rd32(a5 + 0x7A + idx * 4);
                for (int x = 0; x < 16; x++) { int v = 0;
                    for (int p = 0; p < 4; p++) { u16 w = half ? rd16(g + yy * 8 + 2 * p) : rd16(buf + o + 2 * c + p * ps); v |= ((w >> (15 - x)) & 1) << p; }
                    fputc(v * 16, f); }
            }
        }
        fclose(f); } }
    if (getenv("CHAOS_TCLOG")) fprintf(stderr, "TL %lu cam %d,%d 10f0 %d off %04X inv %04X\n", g_frame, cx, cy, rd16(a5+0x10F0), off, ((off - cy * rb) % ring + ring) % ring);
    if (getenv("CHAOS_TCLOG")) {   /* which view lines changed since this buffer's previous check */
        static u32 sb[3]; static u16 *snap[3]; int k;
        for (k = 0; k < 3 && sb[k] && sb[k] != buf; k++) ;
        if (k < 3) {
            if (!snap[k]) snap[k] = calloc(0x40000, 1);
            char rowc[64] = {0};
            for (int L = 0; L < lines; L++) { int o = off + L * rb; if (o >= ring) o -= ring;
                int ch = 0; for (int c = 0; c < cols; c++) for (int p = 0; p < 4; p++) { u32 a = o + 2*c + p*ps; u16 v = rd16(buf + a); if (sb[k] && snap[k][a/2] != v) ch++; }
                if (ch) rowc[L/4] = 1; }
            for (int i = 0; i < 0x40000/2; i++) snap[k][i] = rd16(buf + i*2);
            fprintf(stderr, "   buf %06X changed:", buf); for (int i = 0; i < lines/4; i++) fputc(rowc[i] ? '#' : '.', stderr); fputc('\n', stderr);
            sb[k] = buf;
        }
    }
    static int ncall; ncall++; if (bad || ncall % 150 == 1) {
        fprintf(stderr, "TC %lu cam %d,%d off %04X bad %d L%d-%d C%d-%d\n", g_frame, cx, cy, off, bad, minL, maxL, minC, maxC);
        if (getenv("CHAOS_TILECHECK")[0] == '2')
            for (int L = 0; L < lines; L += 4) { fprintf(stderr, "  %3d ", L); for (int c = 0; c < cols; c++) fputc(badmap[L][c] ? '#' : '.', stderr); fputc('\n', stderr); }
    }
}
void dbg_pt(int id)
{
    static int on = -1; static long lo, hi;
    if (on < 0) { const char *e = getenv("CHAOS_DBGPT"); on = e != NULL; if (e) sscanf(e, "%ld:%ld", &lo, &hi); }
    extern unsigned long g_frame;
    if (!on || (long)g_frame < lo || (long)g_frame > hi) return;
    u32 a5 = cpu.a[5];
    fprintf(stderr, "PT%d %lu 10f8 %04X 10f0 %d 10ee %d 10f4 %04X 10f6 %04X d6 %d d7 %d b02 %d b04 %d 110d %d\n", id, g_frame,
        rd16(a5+0x10F8), rd16(a5+0x10F0), rd16(a5+0x10EE), rd16(a5+0x10F4), rd16(a5+0x10F6), (s16)cpu.d[6], (s16)cpu.d[7], rd16(a5+0xB02), rd16(a5+0xB04), rd8(a5+0x110D));
}
/* Debug: CHAOS_LEVEL=N starts the game on level N (0 = 1-1, 3 = 1-4, ...) */
void dbg_level(void)
{
    static int lv = -2;
    if (lv == -2) { const char *e = getenv("CHAOS_LEVEL"); lv = e ? atoi(e) : -1; }
    if (lv >= 0) { wr16(cpu.a[5] + 0xE2C, (u16)lv); SETW(cpu.d[0], (u16)lv); lv = -1; }
}
/* Debug: CHAOS_MAPDUMP=FRAME writes the whole level map (tile planes 0-3) to /tmp/mapdump.pgm */
void dbg_mapdump(void)
{
    static long at = -2; extern unsigned long g_frame;
    if (at == -2) { const char *e = getenv("CHAOS_MAPDUMP"); at = e ? atol(e) : -1; }
    if (at < 0 || (long)g_frame < at) return;
    at = -1;
    u32 a5 = cpu.a[5], map = rd32(a5 + 0xB1C);
    int mw = rd16(a5 + 0xB20), mh = rd16(a5 + 0xB22), mrb = rd16(a5 + 0xB26);
    FILE *f = fopen("/tmp/mapdump.pgm", "wb"); fprintf(f, "P5 %d %d 255\n", mw * 16, mh * 16);
    for (int y = 0; y < mh * 16; y++) for (int x = 0; x < mw * 16; x++) {
        int idx = rd16(map + (y >> 4) * mrb + (x >> 4) * 2) & 0x1FF; u32 g = rd32(a5 + 0x7A + idx * 4);
        int v = 0; for (int p = 0; p < 4; p++) v |= ((rd16(g + (y & 15) * 8 + 2 * p) >> (15 - (x & 15))) & 1) << p;
        fputc(v * 16, f); }
    fclose(f);
    f = fopen("/tmp/mapidx.bin", "wb");
    for (int y = 0; y < mh; y++) for (int x = 0; x < mw; x++) { u16 w = rd16(map + y * mrb + x * 2); fputc(w >> 8, f); fputc(w & 255, f); }
    fclose(f);
    { static const int offs[3] = { 0xF38, 0xF40, 0xF44 };
      for (int l = 0; l < 3; l++) { u32 a = rd32(a5 + offs[l]); int n = rd16(a), st = rd16(a + 2); a += 4;
        fprintf(stderr, "list %X: %d entries stride %d\n", offs[l], n, st);
        for (int i = 0; i < n; i++, a += st) { fprintf(stderr, "  %2d: %3d,%3d ", i, rd16(a), rd16(a + 2)); for (int b = 4; b < st && b < 0x40; b += 2) fprintf(stderr, "%04X ", rd16(a + b)); fputc('\n', stderr); } } }
    { u32 a = rd32(a5 + 0x754); int n = rd16(a5 + 0xAD8);
      fprintf(stderr, "objs %d\n", n);
      for (int i = 0; i < n; i++, a += 0x14) { if (!rd32(a)) continue; int x = rd16(a), y = rd16(a+2);
        if (x > 1200 && x < 1500 && y > 200 && y < 450) { fprintf(stderr, "  obj %d: %d,%d ", i, x, y); for (int b = 4; b < 0x14; b += 2) fprintf(stderr, "%04X ", rd16(a+b)); fputc('\n', stderr); } } }
    fprintf(stderr, "addrs 74c %06X 754 %06X f38 %06X f40 %06X f44 %06X b1c %06X b2c %06X 750 %06X 122a %X\n", rd32(a5+0x74C), rd32(a5+0x754), rd32(a5+0xF38), rd32(a5+0xF40), rd32(a5+0xF44), rd32(a5+0xB1C), rd32(a5+0xB2C), rd32(a5+0x750), rd32(a5+0x122A));
    { u32 lo = rd32(a5+0x74C) - 0x2000, hi = rd32(a5+0x754) + 0x4000;
      for (u32 a = lo; a < hi; a += 2) if (rd16(a) == 84 && rd16(a+2) == 19) fprintf(stderr, "found 84,19 at %06X\n", a); }
    fprintf(stderr, "vars dee %02X df8 %d 120f %d aec %d\n", rd8(a5+0xDEE), (s16)rd16(a5+0xDF8), rd8(a5+0x120F), rd16(a5+0xAEC));
    fprintf(stderr, "mapdump %dx%d cam %d,%d\n", mw, mh, rd16(a5+0xB02), rd16(a5+0xB04));
}
void dbg_bar(void)
{
    if (getenv("CHAOS_STATLOG")) { static int m; if (m++ < 6) { u32 a4 = cpu.a[4], a6 = cpu.a[6];
        fprintf(stderr, "stat a4 %06X (a5+%X) a6 %06X (a5+%X):", a4, a4 - cpu.a[5], a6, a6 - cpu.a[5]);
        for (int i = 0; i < 0x28; i++) fprintf(stderr, " %02X", rd8(a4 + i));
        fprintf(stderr, " | a6 0f=%d 15=%d 48=%d 69=%d\n", rd8(a6 + 0xF), rd8(a6 + 0x15), rd8(a6 + 0x48), rd8(a6 + 0x69)); } }
    static int n; if (!getenv("CHAOS_BARLOG") || n > 40) return;
    if (n == 0) { const char *mf = getenv("CHAOS_BARLOG"); if (mf[0] == '/') { FILE *f = fopen(mf, "wb"); u32 b0 = rd32(cpu.a[5] + 0xA8C) + 0x15A04; for (u32 i = 0; i < 0x800; i++) fputc(rd8(b0 + i), f); fclose(f); } }
    n++; fprintf(stderr, "bar a0 %06X a1 %06X d0 %08X d1 %08X d2 %d a5 %06X a8c %06X\n", cpu.a[0], cpu.a[1], cpu.d[0], cpu.d[1], (s16)cpu.d[2], cpu.a[5], rd32(cpu.a[5] + 0xA8C));
}
