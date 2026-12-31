/* The main menu (ONE PLAYER & CPU, TWO PLAYER, OPTIONS, QUIT, CHEATS) with its pages, and the cheats.

   The menu is the game's own ($D696) with other text and two more rows: menu_text() replaces the text
   record it is about to draw, menu_fire() handles fire on the rows the game doesn't have. The original's
   third row, ENTER PASSWORD, is on the pages of the first two; choosing it is answered as that row.

   Pages: new game / saved game / password, OPTIONS, REDEFINE CONTROLS, CHEATS, QUIT. The settings are
   those of chaos2.ini, written there when OPTIONS is left.

   Cheats: the world and level a new game starts on, and endless lives, health and ammunition for each player
   (player 2 includes the computer player). They last until the program is closed. */
#include "runtime.h"
#include "program.h"
#include "hooks.h"
#include "input.h"
#include "config.h"
#include "files.h"
#include "video.h"
#include "scene.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int g_cheat_world = 1, g_cheat_level = 1, g_cheat_lives[2], g_cheat_health[2], g_cheat_ammo[2];

#ifdef COMBINED                             /* both games in one program: back to the game selection */
extern void platform_change_game(void);
enum { M_ONE, M_TWO, M_OPTIONS, M_CHANGE, M_QUIT, M_CHEATS, M_COUNT };
static int main_off(int i) { return i == M_CHANGE && !shell_has(HAS_CE1); }        /* CHANGE GAME without the other game: dimmed and passed over */
static const char *const items[M_COUNT] = { "ONE PLAYER & CPU", "TWO PLAYER", "OPTIONS", "CHANGE GAME", "QUIT", "CHEATS" };
#define ROW(i) (66 + 21 * (i))
#else
enum { M_ONE, M_TWO, M_OPTIONS, M_QUIT, M_CHEATS, M_COUNT };       /* 0 and 1 as in the game */
static const char *const items[M_COUNT] = { "ONE PLAYER & CPU", "TWO PLAYER", "OPTIONS", "QUIT", "CHEATS" };
#define ROW(i) (72 + 24 * (i))
static int main_off(int i) { (void)i; return 0; }
#endif

/* Text records: x, y, characters, $FF = another record, 0 = end. Blue letters, the second set is gold.
   They are built where the original menu's own texts were ($18068-$18112, no longer used). */
#define REC I(0x18068)
#define REC_MAX 0xAA
static u32 at;
static void rec_begin(void) { at = REC; }
static void rec_add(int x, int y, const char *s, int gold) {
    if (at + 5 + strlen(s) + 2 > REC + REC_MAX) return;
    if (at != REC) { wr8(at++, 0xFF); if (at & 1) wr8(at++, 0); }
    wr16(at, (u32)x); wr16(at + 2, (u32)y); at += 4;
    for (; *s; s++) {
        int c = *s >= 'A' && *s <= 'Z' ? *s - 'A' : *s >= '0' && *s <= '9' ? *s - '0' + 27 : *s == '&' ? 37 : *s == '<' ? 39 : *s == '>' ? 41 : 26;
        wr8(at++, 0x14u + (u32)c + (gold ? 0x2B : 0));
    }
    wr8(at, 0);
}
static int centre(const char *s) { return (320 - 16 * (int)strlen(s)) / 2; }

#define call(f, a0, a1) call_at(I(f), a0, a1)
static void call_at(u32 fn, u32 a0, u32 a1) {                       /* a routine of the game's; registers kept */
    u32 d[8], a[8]; memcpy(d, cpu.d, sizeof d); memcpy(a, cpu.a, sizeof a);
    cpu.a[0] = a0; cpu.a[1] = a1;
    PUSH32(I(0xD760)); dispatch(fn);
    memcpy(cpu.d, d, sizeof d); memcpy(cpu.a, a, sizeof a);
}
static void text(int x, int y, const char *s, int gold) { rec_begin(); rec_add(x, y, s, gold); call(0x17148, REC, 0); }

/* $D738, about to put the rows' names into the background: none, they are drawn with the pointers */
void menu_names(void) { rec_begin(); wr32(at, 0); wr8(at + 4, 0); cpu.a[0] = REC; }

/* CHEATS is hidden until up, up, down, down, left, right, left, right on the main menu, as in the first
   game's port; then it stays until the program is closed. The code is watched frame by frame (menu_code), since
   the menu itself doesn't look while a direction is held. */
static int cheats_shown, code_done, menu_up;
#ifdef COMBINED
void cheats_session(int save) {                                     /* kept while the other game is played */
    int *s = shell_session(GAME), *v[] = { &cheats_shown, &g_cheat_world, &g_cheat_level, &g_cheat_lives[0], &g_cheat_lives[1], &g_cheat_health[0], &g_cheat_health[1], &g_cheat_ammo[0], &g_cheat_ammo[1] };
    for (int i = 0; i < 9; i++) { if (save) s[i + 1] = *v[i]; else if (s[0]) *v[i] = s[i + 1]; }
    if (save) s[0] = 1;
}
#endif
u32 menu_last(void) { return cheats_shown ? M_CHEATS : M_QUIT; }
void menu_code(unsigned pressed) {
    static const u8 code[8] = { 1, 1, 2, 2, 4, 8, 4, 8 };
    static u8 seq[8];
    if (!menu_up || cheats_shown) { seq[7] = 0; return; }
    for (unsigned d = 1; d <= 8; d <<= 1) if (pressed & d) { memmove(seq, seq + 1, 7); seq[7] = (u8)d; }
    if (!memcmp(seq, code, 8)) cheats_shown = code_done = 1;
}
static void click(int fire);
static u32 scr(void);
static int main_was;

/* $D77E, about to draw the rows with the pointers at row `sel` */
void menu_text(int sel) {
    char v[24];
    menu_up = 1;
    if (code_done) { code_done = 0; click(1); }
    main_was = sel;
    for (int i = 0; i <= (int)menu_last(); i++) if (main_off(i)) {  /* with every other pixel left out */
        static u8 was[64000]; u32 at_ = scr();
        if (at_ + sizeof was > CHIP_SIZE) continue;
        memcpy(was, mem + at_, sizeof was);
        text(centre(items[i]), ROW(i), items[i], 0);
        for (u32 k = 0; k < sizeof was; k++) { u8 m = (k / 40) & 1 ? 0x55 : 0xAA; mem[at_ + k] = (u8)((mem[at_ + k] & m) | (was[k] & ~m)); }
    }
    rec_begin();
    for (int i = 0; i <= (int)menu_last(); i++) {
        int y = ROW(i);
        if (main_off(i)) continue;
        if (i == sel) { snprintf(v, sizeof v, "> %s <", items[i]); rec_add(centre(v), y, v, 0); }
        else rec_add(centre(items[i]), y, items[i], 0);
    }
    cpu.a[0] = REC;
}

static u32 scr(void) { return rd32(cpu.a[5] + V(0x77C)); }              /* the hidden picture */
static u32 back(void) { return rd32(cpu.a[5] + V(0x784)); }             /* the background behind the text */
static u8 menu_back[64000];
static u32 planes(void) { return g_a500 ? 5 : 8; }                  /* the menus' pictures: 320 x 200, 32 or 256 colours */
static void enter_page(void) {                                      /* the plain background, without SELECT GAME */
    memcpy(menu_back, mem + back(), planes() * 8000);
    call(0x15308, scr(), 0); call(0x154E0, 0, scr());
    call(0x154B2, scr(), back());
}
static void leave_page(void) { memcpy(mem + back(), menu_back, planes() * 8000); }
static void show(void) { call(0x11FD0, 0, 0); }

static int held(void) {                                             /* 1 up, 2 down, 4 left, 8 right, $100 fire, $200 special (either player) */
    int v = (rd16(cpu.a[5] + V(0x3510)) | rd16(cpu.a[5] + V(0x3512))) & 0x10F;
    return (input_read_port(0) | input_read_port(1)) & JPF_SPECIAL ? v | 0x200 : v;
}
static int newly(int *last) {                                       /* wait a frame; what has been pressed since the last */
    static unsigned long again;
    show();
    int h = held(), e = h & ~*last;
    if (e) again = g_frame + 20;
    else if ((h & 15) && h == *last && g_frame >= again) { e = h & 15; again = g_frame + 5; }     /* a direction held */
    *last = h;
    return e;
}
static void click(int fire) {                                       /* the menu's own sounds */
    u32 d1 = cpu.d[1]; cpu.d[1] = fire ? 0x6C : 0x6E;
    u32 d[8], a[8]; memcpy(d, cpu.d, sizeof d); memcpy(a, cpu.a, sizeof a);
    PUSH32(I(0xD830)); dispatch(I(0x16C94));
    memcpy(cpu.d, d, sizeof d); memcpy(cpu.a, a, sizeof a); cpu.d[1] = d1;
}

/* ---- CHEATS ---- */
enum { C_WORLD, C_LEVEL, C_LIVES, C_HEALTH, C_AMMO, C_BACK, C_COUNT };
static int *const toggles[3] = { g_cheat_lives, g_cheat_health, g_cheat_ammo };      /* rows C_LIVES .. C_AMMO */
static void draw_cheats(int row, int col) {
    char v[8];
    call(0x154B2, back(), scr());
    text(centre("CHEATS"), 16, "CHEATS", 1);
    snprintf(v, sizeof v, row == C_WORLD ? "<%d>" : " %d ", g_cheat_world);
    text(48, 42, "WORLD", row == C_WORLD); text(224, 42, v, row == C_WORLD);
    snprintf(v, sizeof v, row == C_LEVEL ? "<%d>" : " %d ", g_cheat_level);
    text(48, 62, "LEVEL", row == C_LEVEL); text(224, 62, v, row == C_LEVEL);
    text(192, 86, "P1", 0); text(264, 86, "P2", 0);
    static const char *const label[3] = { "INF LIVES", "INF HEALTH", "INF AMMO" };
    for (int r = C_LIVES; r <= C_AMMO; r++) {
        const int *on = toggles[r - C_LIVES]; int y = 106 + 20 * (r - C_LIVES);
        text(8, y, label[r - C_LIVES], row == r);
        for (int p = 0; p < 2; p++) text(p ? 256 : 184, y, on[p] ? " ON" : "OFF", row == r && col == p);
    }
    const char *b = row == C_BACK ? "> BACK <" : "BACK";
    text(centre(b), 176, b, row == C_BACK);
}
static void cheats_page(void) {
    int row = C_WORLD, col = 0, last = -1, e;
    enter_page();
    for (;;) {
        draw_cheats(row, col);
        e = newly(&last);
        if (!e) continue;
        int dx = e & 8 ? 1 : e & 4 ? -1 : 0, fire = e & 0x100;
        if (e & 0x200) break;                                       /* the special button goes back */
        if (e & 1) row = (row + C_COUNT - 1) % C_COUNT;
        else if (e & 2) row = (row + 1) % C_COUNT;
        else if (row == C_WORLD) g_cheat_world = (g_cheat_world - 1 + 4 + (fire ? 1 : dx)) % 4 + 1;
        else if (row == C_LEVEL) g_cheat_level = (g_cheat_level - 1 + 5 + (fire ? 1 : dx)) % 5 + 1;
        else if (row == C_BACK) { if (fire) break; continue; }
        else if (fire) toggles[row - C_LIVES][col] ^= 1;
        else if (dx) col = dx > 0;
        click(fire);
    }
    click(1);
    leave_page();
}

/* 8x7 letters, as in the Chaos Engine 1 port's menus; bit 7 = left */
static const char small_chars[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/&*+:?";
static const u8 small_font[44][7] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },  /*   */
    { 0x78, 0x48, 0x48, 0x48, 0x78, 0x48, 0xCC },  /* A */
    { 0xF8, 0x48, 0x48, 0x70, 0x48, 0x48, 0xF0 },  /* B */
    { 0x78, 0x48, 0x40, 0x40, 0x40, 0x48, 0x30 },  /* C */
    { 0xF8, 0x48, 0x48, 0x48, 0x48, 0x48, 0xF0 },  /* D */
    { 0xF8, 0x48, 0x40, 0x70, 0x40, 0x40, 0xF8 },  /* E */
    { 0xF8, 0x48, 0x40, 0x70, 0x40, 0x40, 0xE0 },  /* F */
    { 0x78, 0x48, 0x40, 0x40, 0x4C, 0x48, 0x30 },  /* G */
    { 0xCC, 0x48, 0x48, 0x78, 0x48, 0x48, 0xCC },  /* H */
    { 0x38, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38 },  /* I */
    { 0x3C, 0x08, 0x08, 0x08, 0x08, 0x48, 0x30 },  /* J */
    { 0xE6, 0x44, 0x48, 0x70, 0x48, 0x44, 0xE6 },  /* K */
    { 0x70, 0x20, 0x20, 0x20, 0x20, 0x24, 0x7C },  /* L */
    { 0x83, 0xC6, 0xC6, 0xAA, 0xAA, 0x92, 0xC3 },  /* M */
    { 0xC6, 0x64, 0x54, 0x54, 0x4C, 0x44, 0xC6 },  /* N */
    { 0x78, 0x48, 0x48, 0x48, 0x48, 0x48, 0x70 },  /* O */
    { 0xF8, 0x48, 0x48, 0x48, 0x70, 0x40, 0xE0 },  /* P */
    { 0x78, 0x48, 0x48, 0x48, 0x58, 0x48, 0x74 },  /* Q */
    { 0xF0, 0x48, 0x48, 0x70, 0x48, 0x48, 0xE4 },  /* R */
    { 0x78, 0x48, 0x40, 0x70, 0x08, 0x48, 0x30 },  /* S */
    { 0x7C, 0x54, 0x10, 0x10, 0x10, 0x10, 0x38 },  /* T */
    { 0xCC, 0x48, 0x48, 0x48, 0x48, 0x48, 0x70 },  /* U */
    { 0xC6, 0x44, 0x44, 0x6C, 0x28, 0x28, 0x10 },  /* V */
    { 0x83, 0x82, 0xBA, 0xAA, 0xEE, 0xC6, 0x86 },  /* W */
    { 0xC6, 0x44, 0x28, 0x10, 0x10, 0x28, 0xC6 },  /* X */
    { 0xC6, 0x44, 0x28, 0x10, 0x10, 0x10, 0x38 },  /* Y */
    { 0x7C, 0x44, 0x08, 0x10, 0x20, 0x44, 0x7C },  /* Z */
    { 0x78, 0x48, 0x48, 0x48, 0x48, 0x48, 0x78 },  /* 0 */
    { 0x30, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38 },  /* 1 */
    { 0x78, 0x48, 0x08, 0x30, 0x40, 0x40, 0x78 },  /* 2 */
    { 0x78, 0x48, 0x08, 0x38, 0x08, 0x48, 0x78 },  /* 3 */
    { 0x18, 0x28, 0x48, 0x48, 0x7C, 0x08, 0x1C },  /* 4 */
    { 0x7C, 0x40, 0x78, 0x08, 0x08, 0x48, 0x78 },  /* 5 */
    { 0x78, 0x40, 0x40, 0x78, 0x48, 0x48, 0x78 },  /* 6 */
    { 0x7C, 0x44, 0x08, 0x10, 0x10, 0x10, 0x38 },  /* 7 */
    { 0x78, 0x48, 0x48, 0x78, 0x48, 0x48, 0x78 },  /* 8 */
    { 0x78, 0x48, 0x48, 0x78, 0x08, 0x08, 0x78 },  /* 9 */
    { 0x00, 0x00, 0x00, 0x78, 0x00, 0x00, 0x00 },  /* - */
    { 0x04, 0x08, 0x08, 0x10, 0x20, 0x20, 0x40 },  /* / */
    { 0x30, 0x48, 0x30, 0x6A, 0x4C, 0x48, 0x36 },  /* & */
    { 0x00, 0x10, 0x54, 0x38, 0x54, 0x10, 0x00 },  /* * */
    { 0x00, 0x10, 0x10, 0x7C, 0x10, 0x10, 0x00 },  /* + */
    { 0x00, 0x30, 0x30, 0x00, 0x30, 0x30, 0x00 },  /* : */
    { 0x78, 0x48, 0x08, 0x30, 0x20, 0x00, 0x20 },  /* ? */
};

/* The small letters go straight into the picture (its bitplanes one after the other), in the colours of the
   big ones: the upper, brighter rows of the big letter O give the 7 rows of the small letters. */
static u8 ramp[3][7], shadow;                                       /* blue, gold, and dark for what can't be chosen */
static int pixel(int x, int y) {
    int v = 0; u32 a = scr() + (u32)(y * 40 + (x >> 3));
    for (u32 p = 0; p < planes(); p++) v |= (rd8(a + p * 8000) >> (7 - (x & 7)) & 1) << p;
    return v;
}
static void plot(int x, int y, int c) {
    if (x < 0 || y < 0 || x > 319 || y > 199) return;
    u32 a = scr() + (u32)(y * 40 + (x >> 3)); u8 m = (u8)(0x80 >> (x & 7));
    for (u32 p = 0; p < planes(); p++) wr8(a + p * 8000, c >> p & 1 ? rd8(a + p * 8000) | m : rd8(a + p * 8000) & ~m);
}
static int brightness(int c) { u32 v = g_linepal[g_line[130].pal][c & 255]; return (int)(v >> 16 & 255) * 3 + (int)(v >> 8 & 255) * 6 + (int)(v & 255); }
static int nearest(int r, int g, int b) {                           /* the closest colour of the page's palette */
    int best = 0; long d0 = 1L << 30;
    for (int c = 0; c < 1 << planes(); c++) {
        u32 v = g_linepal[g_line[130].pal][c]; long x = (long)(v >> 16 & 255) - r, y = (long)(v >> 8 & 255) - g, z = (long)(v & 255) - b, d = x * x + y * y + z * z;
        if (d < d0) { d0 = d; best = c; }
    }
    return best;
}
static void small_colours(void) {                                   /* (the page has not been drawn yet) */
    for (int set = 0; set < 2; set++) {
        call(0x15308, scr(), 0);                                   /* a letter on an empty picture */
        text(16, 16, "O", set);
        for (int r = 0; r < 7; r++) {                               /* the commonest colour there, not the dark edge */
            int n[256] = { 0 }, best = 0;
            for (int y = r + r / 3 + 1; y <= r + r / 3 + 2; y++) for (int x = 0; x < 16; x++) n[pixel(16 + x, 16 + y)]++;
            for (int c = 1; c < 256; c++) if (n[c] && brightness(c) > 300 && (!best || n[c] > n[best])) best = c;
            ramp[set][r] = (u8)(best ? best : r ? ramp[set][r - 1] : 1);
        }
    }
    for (int r = 0; r < 7; r++) ramp[2][r] = (u8)nearest(100, 104, 88);
    shadow = 0;
    for (int c = 1; c < 1 << planes(); c++) if (brightness(c) < brightness(shadow)) shadow = (u8)c;
}
/* The same pages while a level is paused: over the finished picture (g_out), 320 x 200 in its middle. */
static int over;
static void over_dot(int x, int y, u32 c) {
    x += (g_out_w - 320) / 2; y += (g_out_h - 200) / 2;
    if (x >= 0 && y >= 0 && x < g_out_w && y < g_out_h) g_out[y * g_out_w + x] = c;
}
static void over_text(int x, int y, const char *s, int kind, int size) {        /* kind: 0 blue, 1 gold, 2 grey */
    static const u32 col[3][7] = {
        { 0xFFA8F0F0, 0xFF80E0E8, 0xFF60D0E0, 0xFF48B8D0, 0xFF38A0C0, 0xFF3090B0, 0xFF2880A0 },
        { 0xFFFFE070, 0xFFFFD050, 0xFFFFB830, 0xFFF8A020, 0xFFF08818, 0xFFE07010, 0xFFC85808 },
        { 0xFF909090, 0xFF888888, 0xFF808080, 0xFF787878, 0xFF707070, 0xFF686868, 0xFF606060 } };
    for (; *s; s++, x += 8 * size) {
        const char *p = strchr(small_chars, *s);
        if (!p || *s == ' ') continue;
        const u8 *g = small_font[p - small_chars];
        for (int pass = 0; pass < 2; pass++) for (int r = 0; r < 7 * size; r++) for (int b = 0; b < 8 * size; b++) {
            if (!(g[r / size] & (0x80 >> b / size))) continue;
            if (pass) over_dot(x + b, y + r, col[kind][r / size]);
            else for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) over_dot(x + b + dx, y + r + dy, 0xFF000000u);
        }
    }
}
static void small_text(int x, int y, const char *s, int gold) {
    if (over) { over_text(x, y, s, gold, 1); return; }
    for (; *s; s++, x += 8) {
        const char *p = strchr(small_chars, *s);
        if (!p || *s == ' ') continue;
        const u8 *g = small_font[p - small_chars];
        for (int pass = 0; pass < 2; pass++) for (int r = 0; r < 7; r++) for (int b = 0; b < 8; b++) {
            if (!(g[r] & (0x80 >> b))) continue;
            if (pass) plot(x + b, y + r, ramp[gold][r]);
            else for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) plot(x + b + dx, y + r + dy, shadow);
        }
    }
}
static int small_w(const char *s) { return 8 * (int)strlen(s); }
static void small_centre(int y, const char *s, int gold) { small_text((320 - small_w(s)) / 2, y, s, gold); }
static void small_row(int y, const char *label, const char *value, int gold) { small_text(32, y, label, gold); small_text(288 - small_w(value), y, value, gold); }
static void clear_page(const char *title, int y) {
    if (over) { over_text((320 - 16 * (int)strlen(title)) / 2, y, title, 1, 2); return; }
    call(0x154B2, back(), scr()); text(centre(title), y, title, 1);
}

/* ---- REDEFINE CONTROLS: the controller's buttons, for the layout in use ---- */
typedef struct { const char *label; char *cfg; const char *def; } Bind;      /* cfg: char[48], names separated by commas */
static const Bind twin_binds[] = {
    { "SHOOT UP", g_config.twin_up, "y" }, { "SHOOT DOWN", g_config.twin_down, "a" },
    { "SHOOT LEFT", g_config.twin_left, "x" }, { "SHOOT RIGHT", g_config.twin_right, "b" },
    { "SHOOT AHEAD", g_config.twin_fire, "righttrigger" },
    { "USE SPECIAL", g_config.twin_special, "rightshoulder" }, { "NEXT SPECIAL", g_config.twin_cycle, "leftshoulder" },
    { "PAUSE", g_config.pad_pause, "start" },
};
static const Bind classic_binds[] = {
    { "FIRE", g_config.pad_fire, "a" }, { "USE SPECIAL", g_config.pad_special, "b,rightshoulder" },
    { "NEXT SPECIAL", g_config.pad_cycle, "x,leftshoulder" }, { "PAUSE", g_config.pad_pause, "start" },
};
static int twin(void) { return !strcmp(g_config.controls, "modern"); }
static const Bind *binds(int *n) { *n = twin() ? 8 : 4; return twin() ? twin_binds : classic_binds; }
static const char *button_name(const char *n) {
    static const struct { const char *sdl, *show; } names[] = {
        { "a", "A" }, { "b", "B" }, { "x", "X" }, { "y", "Y" }, { "back", "SELECT" }, { "start", "START" },
        { "guide", "GUIDE" }, { "leftstick", "L3" }, { "rightstick", "R3" }, { "leftshoulder", "LB" },
        { "rightshoulder", "RB" }, { "lefttrigger", "LT" }, { "righttrigger", "RT" }, { "misc1", "SHARE" },
        { "paddle1", "PADDLE 1" }, { "paddle2", "PADDLE 2" }, { "paddle3", "PADDLE 3" }, { "paddle4", "PADDLE 4" },
        { "touchpad", "TOUCHPAD" },
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) if (!strcmp(names[i].sdl, n)) return names[i].show;
    return "?";
}
/* the list `cfg` without the button `drop` (NULL: all of it), as shown (show = 1) or as chaos2.ini has it */
static void button_list(const char *cfg, const char *drop, int show, char *out, size_t n) {
    char buf[64]; size_t at = 0;
    snprintf(buf, sizeof buf, "%s", cfg); out[0] = 0;
    for (char *t = strtok(buf, ", "); t; t = strtok(NULL, ", ")) {
        if (drop && !strcmp(t, drop)) continue;
        at += (size_t)snprintf(out + at, n - at, "%s%s", at ? show ? " / " : "," : "", show ? button_name(t) : t);
        if (at >= n) break;
    }
    if (show && !at) snprintf(out, n, "-");
}
static void assign(int row, const char *name) {                     /* a button another row has goes to this one; the row left without gets this one's */
    int n; const Bind *b = binds(&n); char was[48], left[48];
    snprintf(was, sizeof was, "%s", b[row].cfg);
    for (int i = 0; i < n; i++) if (i != row) {
        button_list(b[i].cfg, name, 0, left, sizeof left);
        if (b[i].cfg[0] && !left[0]) button_list(was, name, 0, left, sizeof left);
        snprintf(b[i].cfg, 48, "%s", left);
    }
    snprintf(b[row].cfg, 48, "%s", name);
    input_reload_pad();
}
static int ctl_row, ctl_wait; static unsigned long ctl_until;
static void draw_controls(void) {
    int n; const Bind *b = binds(&n); char v[64];
    int step = 13, y0 = twin() ? 46 : 60, y1 = y0 + n * step + (twin() ? 10 : 16);
    clear_page("CONTROLS", 6);
    small_centre(26, twin() ? "TWIN STICK" : "CLASSIC", 0);
    for (int i = 0; i < n; i++) {
        button_list(b[i].cfg, NULL, 1, v, sizeof v);
        small_row(y0 + step * i, b[i].label, ctl_wait && ctl_row == i ? "PRESS A BUTTON" : v, ctl_row == i);
    }
    small_centre(y1, "RESET TO DEFAULTS", ctl_row == n);
    small_centre(y1 + step, "BACK", ctl_row == n + 1);
}
/* The steps of the pages: e = what has been pressed (1 up, 2 down, 4 left, 8 right, $100 fire, $200 special).
   They return what happened: 0 nothing, or S_MOVE a sound for moving, S_FIRE for fire, S_BACK leave the page,
   S_CONTROLS on to REDEFINE CONTROLS; + S_HELD: buttons count again only after they have been let go. */
enum { S_MOVE = 1, S_FIRE = 2, S_BACK = 4, S_CONTROLS = 8, S_HELD = 16 };
static int controls_step(int e) {
    int n; const Bind *b = binds(&n);
    if (ctl_wait) {
        const char *name = input_capture();
        if (name) assign(ctl_row, name);
        if (!name && g_frame <= ctl_until) return 0;                /* nothing pressed for six seconds: as it was */
        ctl_wait = 0;
        return S_HELD | (name ? S_FIRE : 0);
    }
    if (e & 0x200) return S_BACK;
    if (e & 1) ctl_row = (ctl_row + n + 1) % (n + 2);
    else if (e & 2) ctl_row = (ctl_row + 1) % (n + 2);
    else if (!(e & 0x100)) return 0;
    else if (ctl_row == n + 1) return S_BACK;
    else if (ctl_row == n) { for (int i = 0; i < n; i++) snprintf(b[i].cfg, 48, "%s", b[i].def); input_reload_pad(); }
    else { while (input_capture()) { } ctl_wait = 1; ctl_until = g_frame + 300; }
    return e & 0x100 ? S_FIRE : S_MOVE;
}
static void controls_page(void) {
    int last = -1, r;
    ctl_row = ctl_wait = 0;
    do {
        draw_controls();
        r = controls_step(newly(&last));
        if (r & (S_MOVE | S_FIRE)) click(r & S_FIRE);
        if (r & S_HELD) last = -1;
    } while (!(r & S_BACK));
    click(1);
}

/* ---- OPTIONS ---- */
enum { O_DISPLAY, O_SCREEN, O_WIDE, O_SCALING, O_FPS, O_MODE, O_SPLIT, O_MASTER, O_MUSIC, O_SOUND, O_CONTROLS, O_REDEFINE, O_BACK, O_COUNT };
static const char *const res_names[] = { "640X480", "800X600", "1024X768", "1280X720", "1280X800", "1280X960",
    "1366X768", "1400X1050", "1440X900", "1600X900", "1600X1200", "1680X1050", "1920X1080", "1920X1200",
    "2560X1440", "2560X1600", "3840X2160" };
#define RES_COUNT ((int)(sizeof res_names / sizeof res_names[0]))
static int opt_res;
static int res_index(int w, int h) {
    char want[24]; snprintf(want, sizeof want, "%dX%d", w, h);
    for (int i = 0; i < RES_COUNT; i++) if (!strcmp(res_names[i], want)) return i;
    return -1;
}
static int vertical(void) { return !strcmp(g_config.split, "vertical"); }
static int scaling(void) { return !strcmp(g_config.filter, "linear") ? 2 : g_config.integer_scaling ? 0 : 1; }
static const char *option(int r, char *v, size_t n, const char **label) {
    static const char *const display[3] = { "WINDOWED", "BORDERLESS", "EXCLUSIVE" }, *const scale[3] = { "INTEGER", "NEAREST", "BILINEAR" };
    v[0] = 0; *label = "";
    switch (r) {
    case O_DISPLAY:  *label = "FULLSCREEN"; return display[g_config.fullscreen % 3];
    case O_SCREEN:   *label = "RESOLUTION"; return g_config.fullscreen == 1 ? "DESKTOP" : res_names[opt_res];
    case O_WIDE:     *label = "WIDESCREEN"; return g_config.wide || vertical() ? "ON" : "OFF";       /* (side by side is always wide) */
    case O_SCALING:  *label = "SCALING"; return scale[scaling()];
    case O_FPS:      *label = "FRAME RATE"; return g_config.smooth ? "60" : "25";
    case O_MODE:     *label = "GAME MODE"; return !strcmp(g_config.game_mode, "a500") && files_have_a500() ? "A500" : "A1200";
    case O_SPLIT:    *label = "SPLIT SCREEN VIEW"; return vertical() ? "VERTICAL" : "HORIZONTAL";
    case O_MASTER:   *label = "MASTER VOLUME"; snprintf(v, n, "%d", g_config.master_volume); break;
    case O_MUSIC:    *label = "MUSIC VOLUME"; snprintf(v, n, "%d", g_config.music_volume); break;
    case O_SOUND:    *label = "SOUND VOLUME"; snprintf(v, n, "%d", g_config.sfx_volume); break;
    case O_CONTROLS: *label = "CONTROL LAYOUT"; return twin() ? "TWIN STICK" : "CLASSIC";
    case O_REDEFINE: *label = "REDEFINE CONTROLS"; break;
    }
    return v;
}
static int opt_row;
static void draw_options(void) {
    char v[16]; const char *label; int row = opt_row;
    clear_page("OPTIONS", 6);
    for (int r = 0; r < O_BACK; r++) {
        const char *val = option(r, v, sizeof v, &label);
        small_row(r < O_MASTER ? 38 + 11 * r : 119 + 11 * (r - O_MASTER), label, val, r == row ? 1 : r == O_MODE && (over || !files_have_a500()) ? 2 : 0);      /* (the version can't change in a game) */
    }
    small_centre(180, "BACK", row == O_BACK);
}
static void set(char *cfg, size_t n, const char *v) { snprintf(cfg, n, "%s", v); }
#define SET(field, v) set(g_config.field, sizeof g_config.field, v)
static int change(int row, int dx) {                                /* 1 = changed. Sound, frame rate and controls at once, the picture when the page is left */
    int *vol = row == O_MASTER ? &g_config.master_volume : row == O_MUSIC ? &g_config.music_volume : row == O_SOUND ? &g_config.sfx_volume : NULL;
    if (vol) { int was = *vol, now = was + 5 * dx; *vol = now < 0 ? 0 : now > 100 ? 100 : now; return *vol != was; }
    switch (row) {
    case O_DISPLAY:  g_config.fullscreen = (g_config.fullscreen + 3 + dx) % 3; return 1;
    case O_SCREEN: {
        int w = 0, h = 0;
        if (g_config.fullscreen == 1) return 0;                     /* borderless is always the desktop's */
        opt_res = (opt_res + RES_COUNT + dx) % RES_COUNT;
        sscanf(res_names[opt_res], "%dX%d", &w, &h);
        snprintf(g_config.resolution, sizeof g_config.resolution, "%dx%d", w, h);
        return 1; }
    case O_WIDE:     if (vertical()) return 0; g_config.wide = !g_config.wide; return 1;
    case O_SCALING: { int s = (scaling() + 3 + dx) % 3; g_config.integer_scaling = s == 0; SET(filter, s == 2 ? "linear" : "nearest"); return 1; }
    case O_FPS:      g_config.smooth = !g_config.smooth; return 1;
    case O_MODE:     if (!files_have_a500()) return 0; SET(game_mode, !strcmp(g_config.game_mode, "a500") ? "a1200" : "a500"); return 1;
    case O_SPLIT:    SET(split, vertical() ? "horizontal" : "vertical"); return 1;
    case O_CONTROLS: SET(controls, twin() ? "classic" : "modern"); input_reload_pad(); return 1;
    }
    return 0;
}
static Config opt_was;
static void options_enter(void) {
    int w = 0, h = 0;
    int i = sscanf(g_config.resolution, "%dx%d", &w, &h) == 2 ? res_index(w, h) : -1;
    if (i < 0) { video_desktop_size(&w, &h); i = res_index(w, h); }
    opt_res = i < 0 ? 12 : i;                                       /* else 1920x1080 */
    if (g_config.fullscreen < 0 || g_config.fullscreen > 2) g_config.fullscreen = 1;
    opt_was = g_config; opt_row = O_DISPLAY;
}
static void options_leave(void) {
    int display = g_config.fullscreen != opt_was.fullscreen || (g_config.fullscreen != 1 && strcmp(g_config.resolution, opt_was.resolution));
    if (g_config.wide != opt_was.wide || strcmp(g_config.split, opt_was.split)) video_layout();
    if (display || strcmp(g_config.filter, opt_was.filter)) video_apply(display);
    platform_save_config();
}
static int options_step(int e) {
    int fire = e & 0x100, dx = e & 8 ? 1 : e & 4 ? -1 : fire ? 1 : 0;
    if (e & 0x200) return S_BACK;
    if (e & 3) do opt_row = (opt_row + (e & 1 ? O_COUNT - 1 : 1)) % O_COUNT; while (opt_row == O_MODE && (over || !files_have_a500()));
    else if (opt_row == O_BACK) return fire ? S_BACK : 0;
    else if (opt_row == O_REDEFINE) return fire ? S_CONTROLS : 0;
    else if (!dx || !change(opt_row, dx)) return 0;
    return fire ? S_FIRE : S_MOVE;
}
static void options_page(void) {
    int last = -1, r;
    options_enter();
    enter_page(); small_colours();
    do {
        draw_options();
        r = options_step(newly(&last));
        if (r & (S_MOVE | S_FIRE)) click(r & S_FIRE);
        if (r & S_CONTROLS) { click(1); controls_page(); last = -1; }
    } while (!(r & S_BACK));
    click(1);
    leave_page();
    options_leave();
    if ((strcmp(g_config.game_mode, "a500") == 0) != g_a500 && files_have_a500()) platform_restart();     /* the other program, from its menu */
}

/* ---- the pause menu (instead of the game's PAUSED and its R RETRY / Q QUIT prompt) ----
   $1D9CA looks at the last key: P and Esc come here. The level's picture stays up, darkened, and scene.c calls
   pause_overlay() on it. Music and sound are held, but not on the options page, where the volumes are set. */
enum { P_PAUSED = 1, P_OPTIONS, P_CONTROLS, P_RETRY, P_QUIT };
int g_pause, g_sound_hold;
static int pause_row, pause_yes;
static const char *const pause_rows[4] = { "CONTINUE", "OPTIONS", "RETRY", "QUIT" };
static int two_players(void) { return rd8(cpu.a[5] + V(0x41B0)) != 0; }
static int pause_skip(int row) { return row == 2 && two_players(); }       /* the game has no retry with two players */

void pause_overlay(void) {
    if (!g_pause) return;
    for (int i = 0; i < g_out_w * g_out_h; i++) { u32 c = g_out[i]; g_out[i] = 0xFF000000u | ((c >> 2 & 0x3F3F3F) + (g_pause == P_PAUSED ? c >> 3 & 0x1F1F1F : 0)); }
    over = 1;
    if (g_pause == P_OPTIONS) draw_options();
    else if (g_pause == P_CONTROLS) draw_controls();
    else if (g_pause == P_PAUSED) {
        clear_page("PAUSED", 58);
        for (int i = 0, y = 88; i < 4; i++) if (!pause_skip(i)) { small_centre(y, pause_rows[i], i == pause_row); y += 14; }
    } else {
        clear_page(g_pause == P_RETRY ? "RETRY" : "QUIT", 58);
        small_centre(84, g_pause == P_RETRY ? "START THIS LEVEL AGAIN?" : "QUIT TO THE MAIN MENU?", 0);
        if (g_pause == P_RETRY && !g_cheat_lives[0]) small_centre(96, "THIS COSTS A LIFE", 0);
        small_centre(114, "NO", !pause_yes); small_centre(128, "YES", pause_yes);
    }
    over = 0;
}
static void next_frame(void) { for (unsigned long f = g_frame; g_frame == f;) { cpu.cyc = cpu.next_event; hw_event(); } }
static int pause_buttons(void) {
    uint32_t v = input_read_port(0) | input_read_port(1);
    return (v & JPF_JOY_UP ? 1 : 0) | (v & JPF_JOY_DOWN ? 2 : 0) | (v & JPF_JOY_LEFT ? 4 : 0) | (v & JPF_JOY_RIGHT ? 8 : 0) |
           (v & JPF_FIRE ? 0x100 : 0) | (v & JPF_SPECIAL ? 0x200 : 0) | (v & JPF_PAUSE ? 0x400 : 0);
}
/* $1D9CA: 1 = the key has been dealt with */
int pause_menu(void) {
    u32 a5 = cpu.a[5]; int key = rd8(a5 + V(0x303B)), last = -1, result = 0; unsigned long again = 0;
    if (key != 'P' && key != 0x1B) return 0;
    wr8(a5 + V(0x303B), 0); wr8(a5 + V(0x303C), 1);
    pause_row = 0; g_pause = P_PAUSED;
    while (!result) {
        g_sound_hold = g_pause != P_OPTIONS && g_pause != P_CONTROLS;
        next_frame();
        int h = pause_buttons(), e = h & ~last;
        if (e) again = g_frame + 20;
        else if ((h & 15) && h == last && g_frame >= again) { e = h & 15; again = g_frame + 5; }      /* a direction held */
        last = h;
        key = rd8(a5 + V(0x303B)); wr8(a5 + V(0x303B), 0);
        if (g_pause == P_CONTROLS) {
            int r = controls_step(key == 0x1B && !ctl_wait ? 0x200 : e);
            if (r & S_HELD) last = -1;
            if (r & S_BACK) g_pause = P_OPTIONS;
            continue;
        }
        if (g_pause == P_OPTIONS) {
            int r = options_step(key == 0x1B ? 0x200 : e);
            if (r & (S_MOVE | S_FIRE)) video_layout();               /* seen at once behind the page */
            if (r & S_CONTROLS) { g_pause = P_CONTROLS; ctl_row = ctl_wait = 0; }
            if ((r & S_BACK) || (e & 0x400) || key == 'P') { options_leave(); g_pause = P_PAUSED; }
            if ((e & 0x400) || key == 'P') break;
            continue;
        }
        if ((e & 0x400) || key == 'P') break;                       /* pause again: on with the game */
        if (g_pause == P_PAUSED) {
            if (key == 0x1B || (e & 0x200)) break;
            if (e & 3) do pause_row = (pause_row + (e & 1 ? 3 : 1)) & 3; while (pause_skip(pause_row));
            else if (e & 0x100) {
                if (pause_row == 0) break;
                if (pause_row == 1) { options_enter(); g_pause = P_OPTIONS; }
                else { pause_yes = 0; g_pause = pause_row == 2 ? P_RETRY : P_QUIT; }
            }
        }
        else if (key == 0x1B || (e & 0x200)) g_pause = P_PAUSED;
        else if (e & 3) pause_yes ^= 1;
        else if (e & 0x100) { if (pause_yes) result = g_pause; else g_pause = P_PAUSED; }
    }
    if (!result) for (int n = 0; n < 100 && pause_buttons() & 0x700; n++) next_frame();       /* until the button is let go */
    g_pause = 0; g_sound_hold = 0;
    wr8(a5 + V(0x303B), 0); wr8(a5 + V(0x3D94), 0);
    if (result) {                                                   /* as $1DA7C: Q, and R with $3D95 */
        if (result == P_RETRY) wr8(a5 + V(0x3D95), 1);
        wr16(a5 + V(0x30A6), 6);
    } else {                                                        /* as $1DAF0: the time didn't pass */
        wr32(a5 + V(0x36), rd32(a5 + V(0x32)));
        wr16(a5 + V(0x1BC0), 0); wr16(a5 + V(0x1BBE), 0); wr32(a5 + V(0x3C), 0);
    }
    return 1;
}

/* ---- QUIT ---- */
static int confirm(const char *question, const char *note) {        /* 1 = yes */
    int yes = 0, last = -1, e;
    for (;;) {
        clear_page(question, note ? 40 : 50);
        if (note) small_centre(68, note, 0);
        small_centre(note ? 84 : 76, "ARE YOU SURE?", 0);
        text(centre(yes ? "NO" : "> NO <"), 112, yes ? "NO" : "> NO <", !yes);
        text(centre(yes ? "> YES <" : "YES"), 136, yes ? "> YES <" : "YES", yes);
        e = newly(&last);
        if (e & 3) { yes ^= 1; click(0); }
        else if (e & 0x200) { click(1); return 0; }
        else if (e & 0x100) { click(1); return yes; }
    }
}

/* ---- ONE PLAYER & CPU, TWO PLAYER ---- */
enum { G_NEW, G_LOAD, G_PASS, G_BACK, G_COUNT };
static int from_password;                                           /* 1, 2: that page's ENTER PASSWORD was chosen */
int menu_password(void) { return from_password != 0; }
static int game_page(int two, int sel) {
    static const char *const rows[G_COUNT] = { "START NEW GAME", "LOAD SAVED GAME", "ENTER PASSWORD", "BACK" };
    static const int ys[G_COUNT] = { 64, 98, 148, 180 };
    int last = -1, w, l, have = save_info(two, &w, &l) == 0; char info[32];
    if (have) snprintf(info, sizeof info, "WORLD %d  LEVEL %d", w, l); else snprintf(info, sizeof info, "NO SAVED GAME");
    enter_page(); small_colours();
    for (;;) {
        clear_page(items[two], 12);
        for (int i = 0; i < G_COUNT; i++) text(centre(rows[i]), ys[i], rows[i], sel == i);
        small_centre(120, info, 0);
        int e = newly(&last);
        if (e & 0x200) { sel = G_BACK; break; }
        if (e & 1) sel = (sel + G_COUNT - 1) % G_COUNT;
        else if (e & 2) sel = (sel + 1) % G_COUNT;
        else if (!(e & 0x100)) continue;
        else if (sel == G_LOAD && !have) continue;
        else if (sel != G_NEW || !have) break;
        else {
            click(1);
            if (confirm(rows[G_NEW], "YOUR SAVED GAME WILL BE OVERWRITTEN")) break;
            last = -1; continue;
        }
        click(0);
    }
    if (sel == G_BACK) click(1);
    leave_page();
    return sel;
}

/* $D86A, a button was read (d0). Fire is dealt with here; the menu goes on unless a game is to be started
   (d0 = fire is left, and the row: 0 one player, 1 two players, 2 password). */
void menu_fire(void) {
    int sel = rd16(cpu.a[7]), back_in = from_password;
    if (main_off(sel)) wr16(cpu.a[7], (u32)(sel += sel > main_was ? 1 : -1));       /* (it is never the first or last row) */
    from_password = 0;
    if (back_in) wr16(cpu.a[7], (u32)(sel = back_in - 1));          /* no password after all: the page it was chosen on */
    else if (!(cpu.d[0] & 0x100)) return;
    else click(1);
    menu_up = 0;
    cpu.d[0] = 0;
    if (sel <= M_TWO) {
        int c = game_page(sel, back_in ? G_PASS : G_NEW);
        if (c == G_LOAD && save_begin_load(sel)) c = G_BACK;
        if (c != G_BACK) {
            if (c == G_PASS) from_password = sel + 1;
            if (c != G_NEW) wr16(cpu.a[7], 2);
            cpu.d[0] = 0x100;
            return;
        }
    }
    else if (sel == M_OPTIONS) options_page();
    else if (sel == M_CHEATS) cheats_page();
#ifdef COMBINED
    else if (sel == M_CHANGE) {
        extern int g_video_light;
        for (int i = 1; i <= 12; i++) { g_video_light = 255 - 255 * i / 12; show(); }      /* (and the sound) */
        platform_change_game();
    }
#endif
    else {
        enter_page(); small_colours();
        int yes = confirm("QUIT THE GAME", NULL);
        leave_page();
        if (yes) platform_quit();
    }
    while (held()) show();                                          /* until the button is let go */
    wr16(cpu.a[5] + V(0x3516), 0); wr16(cpu.a[5] + V(0x3518), 0);
}

/* ---- in the game ---- */
/* $16FC, a game has been started and its first level is about to be set up. Two players play a list of
   levels ($4202, numbers from 1: $40E0 of each world in turn; $423E = where they are, from 1): it starts
   at the chosen world, with the chosen level first. */
void cheats_new_game(void) {
    u32 a5 = cpu.a[5];
    from_password = 0;
    int first = (g_cheat_world - 1) * 5 + g_cheat_level - 1;
    if (!first || rd16(a5 + V(0x41C6))) return;
    wr16(a5 + V(0x4150), (u32)first);
    if (rd16(a5 + V(0x423E))) {
        int n = rd16(a5 + V(0x40E0)), at = 1 + (g_cheat_world - 1) * n;
        u32 list = a5 + V(0x4200), was = rd16(list + (u32)at * 2);
        for (int i = at; i < at + n; i++) if (rd16(list + (u32)i * 2) == (u32)first + 1) wr16(list + (u32)i * 2, was);
        wr16(list + (u32)at * 2, (u32)first + 1);
        wr16(a5 + V(0x423E), (u32)at);
    }
}
static int cheat_player(u32 o) {                                    /* a player's record: 0 or 1, else -1 */
    return o == rd32(cpu.a[5] + V(0x2F5C)) ? 0 : o == rd32(cpu.a[5] + V(0x2F60)) ? 1 : -1;
}
/* $890, d1 = damage to the object in a0: hurt, but not harmed */
void cheats_damage(void) {
    if (!g_cheat_health[0] && !g_cheat_health[1]) return;
    int p = cheat_player(cpu.a[0]);
    if (p >= 0 && g_cheat_health[p] && (s16)rd16(cpu.a[0] + 0x1A) > 0) cpu.d[1] = 0;
}
/* $B52, the player in a0 is about to lose a life: 1 = no */
int cheats_life(void) { int p = cheat_player(cpu.a[0]); return p >= 0 && g_cheat_lives[p]; }
/* once for each update of the game */
void cheats_frame(void) {
    for (int p = 0; p < 2; p++) {
        u32 r = rd32(cpu.a[5] + (p ? V(0x2F60) : V(0x2F5C))), ammo = cpu.a[5] + V(0x3CC6) + (u32)p * 2;
        s16 h = (s16)rd16(r + 0x1A), max = (s16)rd16(r + 0x16E);
        if (g_cheat_health[p] && h > 0 && h < max) wr16(r + 0x1A, (u32)max);
        if (g_cheat_ammo[p] && rd16(ammo) < 6) wr16(ammo, 6);       /* a full clip */
    }
}
