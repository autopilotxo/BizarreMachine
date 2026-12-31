/* graphics = ocs: the floppy version's front end, built from the CD32 game's own routines.
   - palettes: the floppy colours for the front-end screens replace the CD32 tables (the getter
     sub_0222C4 reads pointers from the table at image $222D8)
   - players menu: the floppy screen (gears background, "SELECT PLAYERS", two options) in place
     of the CD32 one over the group picture (sub_00F88A); it runs like the CD32 "select game"
     screen (sub_00F722) with the floppy's text records (floppy executable $B06C..$B0F0) */
#include "m68k.h"
#include "ocsgfx.h"
#include "funcs.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "files.h"
#include "config.h"
#include "cd32.h"
#include "input.h"
#include "video.h"

extern const char *ocsgfx_dir(void);

#define IMG       0x10000u
#define PAL_TAB   (IMG + 0x222D8u)       /* palette number -> table (u16 count, count x RGB) */
#define SPARE     0x310000u              /* free RAM above the tall playfield buffers */
#define REC_BASE  (SPARE + 0x1000u)

/* floppy palettes (12-bit, from the floppy executable's table at $1C9A0 + n * 32) */
static const u16 floppy_pal_0b[32] = {        /* gears screens */
    0x000,0xCFF,0x9EC,0x7BB,0x59A,0x479,0x467,0x146,0xFFA,0xEC8,0xDA5,0xC84,0xB61,0x863,0x356,0x632,
    0xFFF,0xEEE,0xDDD,0xCCC,0xBBB,0xAAA,0x752,0x340,0x043,0x446,0x355,0x044,0x345,0x233,0x111,0x070 };

static const u16 floppy_pal_13[32] = {        /* character select, shop, dead-character screens */
    0x000,0xFC0,0xEA0,0xC80,0xB70,0xA60,0x950,0x730,0x522,0xBBB,0xAAA,0x999,0x888,0x666,0x040,0x322,
    0xFFA,0xD90,0x675,0x564,0x777,0x555,0xCDC,0x354,0x840,0x052,0x08B,0xFB8,0xE96,0xC74,0xA64,0x0B0 };

/* item tables (x.w y.w routine.l offset.w param.w, ended by x < 0) that draw from the icon bank
   (sngarc member 6): their offsets become the floppy bank's (paired with the floppy executable's
   tables $88CC $765E $762E $7500 $7584 $8A7E $8ABC $8AF4 $91F0 $9ADC) */
static const u32 item_tables[] = { 0xDAC8, 0xC710, 0xC6E0, 0xC5B2, 0xC636, 0xDCC0, 0xDCFE, 0xDD36, 0xE44E, 0xEDD8 };
static const u16 bank_offsets[][2] = {       /* CD32 bank offset -> floppy bank offset */
    {0x0E60,0x0F00},{0x0EB0,0x0F50},{0x0F50,0x0FF0},{0x118A,0x122A},{0x17C4,0x1964},{0x2F04,0x3674},
    {0x3D54,0x4524},{0x4254,0x4A24},{0x4754,0x4F24},{0x4C54,0x5424},{0x6004,0x67D4},{0x7184,0x7DB4},
    {0x9104,0xA514},{0x9F04,0xB694},{0xA184,0xB914},{0xA364,0xBAF4},{0xA544,0xBCD4},{0xA724,0xBEB4},
    {0xA904,0xC094},{0xAAE4,0xC274},{0xADB4,0xC544},{0xB624,0xCDB4} };

/* stat and percentage bars (character select, equip, bonus screens): the floppy bank's bar
   graphics are laid out differently from what the CD32 code reads, so the bars are drawn from the
   CD32 icon bank's own images (CD32 bank offsets $13C4 + $100/$200/$300: 8-line tubes; $6004 +
   $180/$300/$480: 12-line tubes; colours 192-207, kept from the CD32 palettes). That bank (sngarc
   member 6) is loaded once at CD32_BANK, next to the floppy one the game uses. */
#define CD32_BANK 0x380000u
static int cd32_bank_loaded, loading_cd32_bank;
void ocs_bar_source(int kind) {               /* -C at $E0DE (kind 0) and $DFD2 (kind 1): a0 = image */
    if (!g_ocs_graphics || !cd32_bank_loaded) return;
    cpu.a[0] = CD32_BANK + (kind ? 0x6004u : 0x13C4u) + (cpu.d[7] & 0xFFFF);
}

/* the equip screen's special power (charges) bar ($D376) and weapon power bar ($D508) copy their
   images out of the icon bank as CD32 data (4 planes, 6 bytes each, rows of $18): read the CD32 bank */
void ocs_bank_copy(u32 cd32_off) {            /* +C at $D3BE and $D536: a1 = the source */
    if (g_ocs_graphics && cd32_bank_loaded) cpu.a[1] = CD32_BANK + cd32_off;
}

static u32 rec_players_title;

static u32 put_bytes(u32 *at, const u8 *b, size_t n) {
    u32 a = *at;
    for (size_t i = 0; i < n; i++) wr8(a + (u32)i, b[i]);
    *at = (a + (u32)n + 1) & ~1u;
    return a;
}

static void put_palette(int number, const u16 *rgb12, int n, u32 *at) {
    u32 t = *at, old = rd32(PAL_TAB + 4u * (u32)number);
    int total = n, oldn = rd16(old);
    if (oldn > total) total = oldn;            /* keep the CD32 colours past the floppy's 32 ... */
    if (total > 256) total = 256;
    wr16(t, (u16)total);
    for (int i = n; i < total; i++)            /* ... (the stat bars use 192-207) */
        for (int k = 0; k < 3; k++) wr8(t + 2 + 3 * i + k, rd8(old + 2 + 3 * i + k));
    for (int i = 0; i < n; i++) {
        u16 c = rgb12[i];
        wr8(t + 2 + 3 * i, (u8)(((c >> 8) & 15) * 17));
        wr8(t + 3 + 3 * i, (u8)(((c >> 4) & 15) * 17));
        wr8(t + 4 + 3 * i, (u8)((c & 15) * 17));
    }
    wr32(PAL_TAB + 4u * (u32)number, t);
    *at = (t + 2 + 3 * (u32)total + 3) & ~3u;
}

void ocsmenu_init(void) {
    if (!g_ocs_graphics) return;
    u32 at = SPARE;
    put_palette(0x0B, floppy_pal_0b, 32, &at);
    put_palette(0x13, floppy_pal_13, 32, &at);
    put_palette(0x2B, floppy_pal_13, 32, &at);   /* the CD32 recoloured the shop and dead screens; */
    put_palette(0x2D, floppy_pal_13, 32, &at);   /* the floppy uses $13 (their CD32 colours past 32 stay) */
    for (size_t t = 0; t < sizeof item_tables / sizeof item_tables[0]; t++) {
        for (u32 e = IMG + item_tables[t]; (s16)rd16(e) >= 0; e += 12) {
            u16 off = rd16(e + 8);
            for (size_t k = 0; k < sizeof bank_offsets / sizeof bank_offsets[0]; k++)
                if (bank_offsets[k][0] == off) { wr16(e + 8, bank_offsets[k][1]); break; }
        }
    }
    /* text records (writer $1023E): at an even address, x.w y.w, characters (option font: white
       A = $14, 0 = $2F, space = $2E, & = $39, pointers $3B/$3D, gold A = $3F, 0 = $5A; the title
       font has word pieces), $FF then a pad to the next even address starts the next item, $00
       ends the list */
    static const u8 title[] = { 0x00,0x50, 0x00,0x08, 0x14,0x15,0x16,0x17,0x18, 0x00 };
    at = REC_BASE;
    rec_players_title = put_bytes(&at, title, sizeof title);
}

/* call a translated routine; nonzero if it unwound the stack (quit to title) */
#define RET_ADDR 0x0001F88Au
static int call(void (*f)(u32)) {
    u32 sp = cpu.a[7];
    PUSH32(RET_ADDR);
    f(cpu.a[7]);
    if (cpu.a[7] != sp) { if (cpu.a[7] > sp) return 1; call_check_fail(sp, RET_ADDR); }
    return 0;
}
#define CALL(f) do { if (call(f)) return 1; } while (0)
/* ocs_players_menu() result: 0 = done (rts), 1 = the game unwound the stack, 2 = quit to the title */

static int fade_out(u32 a5) {                 /* the game's fade-out sequence (e.g. $F812..$F82E) */
    wr16(a5 + 0xCDA, 0); wr8(a5 + 0x78, 0);
    u8 f = rd8(a5 + 0x1207); wr8(a5 + 0x1207, f | 1);
    if (!(f & 1)) CALL(f_005FF2);
    while (rd16(a5 + 0xA54)) CALL(f_016FFA);
    wr8(a5 + 0x78, 0);
    return 0;
}

static int fade_in(u32 a5, int pal) {         /* $F76C..$F782 */
    cpu.d[0] = (cpu.d[0] & 0xFFFF0000u) | (u32)pal;
    wr16(a5 + 0xCDA, 0); wr8(a5 + 0x78, 0); wr8(a5 + 0x1116, 0xFF);
    wr8(a5 + 0x1207, rd8(a5 + 0x1207) & ~1);
    CALL(f_005FB2);
    return 0;
}

/* ---- text records built at run time (main menu, cheats) ---- */
#define TXT_BASE  (SPARE + 0x2000u)            /* up to $C00 bytes */
static u8 txt[0x400]; static int txt_n;
static void txt_begin(void) { txt_n = 0; }
static u8 glyph(char c, int gold) {             /* option font: white A = $14, gold A = $3F */
    if (c >= 'A' && c <= 'Z') return (u8)((gold ? 0x3F : 0x14) + (c - 'A'));
    if (c >= '0' && c <= '9') return (u8)((gold ? 0x5A : 0x2F) + (c - '0'));
    switch (c) {
    case '&': return 0x39;  case '<': return 0x3B;  case '>': return 0x3D;  case '.': return 0x3E;
    default:  return (u8)(gold ? 0x59 : 0x2E);  /* space */
    }
}
static void txt_add(int x, int y, const char *str, int gold) {   /* x, y: panel pixels */
    if (txt_n) { txt[txt_n++] = 0xFF; if (txt_n & 1) txt[txt_n++] = 0; }
    txt[txt_n++] = (u8)(x >> 8); txt[txt_n++] = (u8)x; txt[txt_n++] = (u8)(y >> 8); txt[txt_n++] = (u8)y;
    for (const char *c = str; *c; c++) txt[txt_n++] = glyph(*c, gold);
}
static u32 txt_end(void) {
    txt[txt_n++] = 0; if (txt_n & 1) txt[txt_n++] = 0;
    txt[txt_n++] = 0; txt[txt_n++] = 0;
    u32 at = TXT_BASE;
    return put_bytes(&at, txt, (size_t)txt_n);
}
static int centre_x(const char *str) { return (320 - 16 * (int)strlen(str)) / 2; }

/* ---- main menu ---- */
#ifdef COMBINED                              /* both games in one program: back to the game selection */
extern void platform_change_game(void);
extern void platform_restart(void);
enum { M_ONE, M_TWO, M_OPTIONS, M_CHANGE, M_QUIT, M_CHEATS, M_COUNT };
static const char *const main_items[M_COUNT] = { "ONE PLAYER & CPU", "TWO PLAYER", "OPTIONS", "CHANGE GAME", "QUIT", "CHEATS" };
static const int main_y[M_COUNT] = { 0x38, 0x4E, 0x64, 0x7A, 0x90, 0xB0 };
#else
enum { M_ONE, M_TWO, M_OPTIONS, M_QUIT, M_CHEATS, M_COUNT };
static const char *const main_items[M_COUNT] = { "ONE PLAYER & CPU", "TWO PLAYER", "OPTIONS", "QUIT", "CHEATS" };
static const int main_y[M_COUNT] = { 0x40, 0x5A, 0x74, 0x8E, 0xB0 };
#endif
/* CHEATS is hidden until up, up, down, down, left, right, left, right on the main menu */
static int cheats_unlocked;
extern int g_cheat_world, g_cheat_level, g_cheat_stats[2], g_cheat_health[2];
#ifdef COMBINED                              /* what setup didn't install is shown dimmed and passed over */
#define AVAILABLE(what) shell_has(what)
#else
#define AVAILABLE(what) 1
#endif
int g_skip_intro;                               /* restarted from the options: straight to the main menu (input.c, main.c) */
#ifdef COMBINED
void cheats_session(int save) {                 /* kept over a restart and while the other game is played */
    int *s = shell_session(GAME), *v[] = { &cheats_unlocked, &g_cheat_world, &g_cheat_level, &g_cheat_stats[0], &g_cheat_stats[1], &g_cheat_health[0], &g_cheat_health[1] };
    for (int i = 0; i < 7; i++) { if (save) s[i + 1] = *v[i]; else if (s[0]) *v[i] = s[i + 1]; }
    if (save) s[0] = 1;
}
#endif
static int menu_count(int n) { return cheats_unlocked ? n : n - 1; }   /* CHEATS is the last item */
static int konami(u8 k) {                       /* 1 = the code was just finished */
    static u8 last, seq[8];
    static const u8 code[8] = { 1, 1, 2, 2, 3, 4, 3, 4 };
    u8 e = k & ~last & 0x0F;
    last = k;
    int d = e & 1 ? 1 : e & 2 ? 2 : e & 4 ? 3 : e & 8 ? 4 : 0;
    if (!d || cheats_unlocked) return 0;
    memmove(seq, seq + 1, 7); seq[7] = (u8)d;
    if (memcmp(seq, code, 8)) return 0;
    cheats_unlocked = 1;
    return 1;
}
static int main_sel;

/* Draws `draw` with every other pixel of it left out */
static void dimmed(u32 a5, void (*draw)(u32)) {
    static u8 was[64000];
    if (draw == f_01020E) {                               /* over the players' art: the font itself is thinned out meanwhile (each line of a letter: 5 planes of 16 pixels) */
        u32 font = rd32(a5 + 0xDB8); const u32 n = 0x6B80;
        if (font + n > CHIP_SIZE) { call(draw); return; }
        memcpy(was, mem + font, n);
        for (u32 i = 0; i < n; i++) mem[font + i] &= (i / 10) & 1 ? 0x55 : 0xAA;
        call(draw);
        memcpy(mem + font, was, n); return;
    }
    u32 at = rd32(a5 + 0xA86);                            /* the hidden picture, its planes of 8000 bytes one after the other */
    if (at + sizeof was > CHIP_SIZE) { call(draw); return; }
    memcpy(was, mem + at, sizeof was);
    call(draw);
    for (u32 i = 0; i < sizeof was; i++) { u8 m = (i / 40) & 1 ? 0x55 : 0xAA; mem[at + i] = (u8)((mem[at + i] & m) | (was[i] & ~m)); }
}
#ifdef COMBINED
static int main_off(int i) { return i == M_CHANGE && !shell_has(HAS_CE2); }      /* CHANGE GAME without the other game */
#else
static int main_off(int i) { (void)i; return 0; }
#endif
static int main_step(int sel, int d, int n) { do sel = (sel + d + n) % n; while (main_off(sel)); return sel; }
/* the dimmed rows of a main menu, before the others */
static void main_dimmed(u32 a5, const char *const *items, const int *ys, int n, void (*draw)(u32)) {
    for (int i = 0; i < n; i++) if (main_off(i)) { txt_begin(); txt_add(centre_x(items[i]), ys[i], items[i], 0); cpu.a[0] = txt_end(); dimmed(a5, draw); }
}

static int draw_players(u32 a5) {
    CALL(f_01067A);                                       /* gears background */
    cpu.a[0] = rec_players_title; CALL(f_0101F8);
    main_dimmed(a5, main_items, main_y, menu_count(M_COUNT), f_01021C);
    txt_begin();
    for (int i = 0; i < menu_count(M_COUNT); i++) if (!main_off(i)) txt_add(centre_x(main_items[i]), main_y[i], main_items[i], 0);
    int x = centre_x(main_items[main_sel]), w = 16 * (int)strlen(main_items[main_sel]);
    txt_add(x - 16, main_y[main_sel], ">", 0);            /* the pointers either side */
    txt_add(x + w, main_y[main_sel], "<", 0);
    cpu.a[0] = txt_end(); CALL(f_01021C);
    CALL(f_0055D4);                                       /* show it */
    CALL(f_010ECA);                                       /* wait for the controls to be released */
    return 0;
}

/* ---- cheats (see cheats.c) ---- */
extern int g_cheat_world, g_cheat_level, g_cheat_stats[2], g_cheat_health[2];
enum { C_WORLD, C_LEVEL, C_STATS, C_HEALTH, C_BACK, C_COUNT };
static int cheat_row, cheat_col;

static int draw_cheats(u32 a5) {
    (void)a5;
    char v[8];
    CALL(f_01067A);
    txt_begin();
    txt_add(centre_x("CHEATS"), 0x0C, "CHEATS", 1);
    snprintf(v, sizeof v, "<%d>", g_cheat_world);
    txt_add(48, 0x30, "WORLD", cheat_row == C_WORLD); txt_add(224, 0x30, v, cheat_row == C_WORLD);
    snprintf(v, sizeof v, "<%d>", g_cheat_level);
    txt_add(48, 0x48, "LEVEL", cheat_row == C_LEVEL); txt_add(224, 0x48, v, cheat_row == C_LEVEL);
    txt_add(200, 0x66, "P1", 0); txt_add(264, 0x66, "P2", 0);
    static const char *const label[2] = { "FULL STATS", "INF HEALTH" };
    for (int r = 0; r < 2; r++) {
        int row = C_STATS + r, y = 0x7E + 0x18 * r;
        int *on = r ? g_cheat_health : g_cheat_stats;
        txt_add(16, y, label[r], cheat_row == row);
        for (int p = 0; p < 2; p++) txt_add(192 + 64 * p, y, on[p] ? " ON" : "OFF", cheat_row == row && cheat_col == p);
    }
    txt_add(centre_x("BACK"), 0xB0, "BACK", cheat_row == C_BACK);
    cpu.a[0] = txt_end(); CALL(f_01021C);
    CALL(f_0055D4);
    CALL(f_010ECA);
    return 0;
}

/* ---- options ---- */
enum { O_DISPLAY, O_SCREEN, O_WIDE, O_SCALING, O_FPS, O_GFX, O_HUD, O_MASTER, O_MUSIC, O_SOUND, O_CONTROLS, O_REDEFINE, O_BACK, O_COUNT };
static const char *const display_names[3] = { "WINDOWED", "BORDERLESS", "EXCLUSIVE" };
static const char *const res_names[] = { "640X480", "800X600", "1024X768", "1280X720", "1280X800", "1280X960",
    "1366X768", "1400X1050", "1440X900", "1600X900", "1600X1200", "1680X1050", "1920X1080", "1920X1200",
    "2560X1440", "2560X1600", "3840X2160" };
#define RES_COUNT ((int)(sizeof res_names / sizeof res_names[0]))
static const char *const scaling_names[3] = { "INTEGER", "NEAREST", "BILINEAR" };
static struct { int display, res, wide, scaling, fps60, ocs, doshud, master, music, sound, twin; } opt;
static int opt_row;
static int opt_off(int r) { return (r == O_GFX && !AVAILABLE(HAS_CE1_OCS)) || (r == O_HUD && !AVAILABLE(HAS_DOS_HUD)); }

static int res_index(int w, int h) {
    char want[16];
    snprintf(want, sizeof want, "%dX%d", w, h);
    for (int i = 0; i < RES_COUNT; i++) if (!strcmp(res_names[i], want)) return i;
    return -1;
}
/* settings that only take effect when the game is started again, as they were at start */
static int boot_known, boot_wide, boot_ocs, boot_doshud;

static void options_from_config(void) {
    int w = 0, h = 0, i = -1;
    opt.display = g_config.fullscreen;                    /* 0 windowed, 1 borderless, 2 exclusive */
    if (opt.display < 0 || opt.display > 2) opt.display = 1;
    if (sscanf(g_config.resolution, "%dx%d", &w, &h) == 2) i = res_index(w, h);
    if (i < 0) { video_desktop_size(&w, &h); i = res_index(w, h); }
    opt.res = i >= 0 ? i : 12;                            /* else 1920x1080 */
    opt.wide = g_config.wide != 0;
    opt.scaling = strcmp(g_config.filter, "linear") == 0 ? 2 : g_config.integer_scaling ? 0 : 1;
    opt.fps60 = g_config.smooth != 0;
    opt.ocs = strcmp(g_config.graphics, "ocs") == 0 && AVAILABLE(HAS_CE1_OCS);
    opt.doshud = strcmp(g_config.hud, "dos") == 0 && AVAILABLE(HAS_DOS_HUD);
    opt.master = g_config.master_volume; opt.music = g_config.music_volume; opt.sound = g_config.sfx_volume;
    opt.twin = strcmp(g_config.controls, "modern") == 0;
    if (!boot_known) { boot_known = 1; boot_wide = opt.wide; boot_ocs = opt.ocs; boot_doshud = opt.doshud; }
}
#ifdef COMBINED
#define RESTART_NOTE "* APPLIED WHEN YOU GO BACK"
#else
#define RESTART_NOTE "* RESTART THE GAME TO APPLY"
#endif
static int restart_needed(void) { return opt.wide != boot_wide || opt.ocs != boot_ocs || opt.doshud != boot_doshud; }

/* write the choices into g_config; sound, frame rate and controls take effect straight away */
static void options_to_config(void) {
    extern int g_interp50, g_twin;
    g_config.fullscreen = opt.display;
    { int w = 0, h = 0; sscanf(res_names[opt.res], "%dX%d", &w, &h); snprintf(g_config.resolution, sizeof g_config.resolution, "%dx%d", w, h); }
    g_config.wide = opt.wide;
    g_config.integer_scaling = opt.scaling == 0;
    snprintf(g_config.filter, sizeof g_config.filter, "%s", opt.scaling == 2 ? "linear" : "nearest");
    g_config.smooth = opt.fps60;
    if (opt.fps60) g_config.refresh = 60;                 /* (a 50 Hz setting changes on the next start) */
    g_interp50 = opt.fps60;
    snprintf(g_config.graphics, sizeof g_config.graphics, "%s", opt.ocs ? "ocs" : "cd32");
    snprintf(g_config.hud, sizeof g_config.hud, "%s", opt.doshud ? "dos" : "cd32");
    g_config.master_volume = opt.master; g_config.music_volume = opt.music; g_config.sfx_volume = opt.sound;
    snprintf(g_config.controls, sizeof g_config.controls, "%s", opt.twin ? "modern" : "classic");
    g_twin = opt.twin;
}

/* 8x7 menu font: the shop font's letters (and 1, 2) plus matching digits; bit 7 = left */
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

/* The glyphs are built once into chip RAM in the menu font's own format (16 px wide, 5 planes,
   rows interleaved) and coloured from the big menu font that is loaded, so they match the
   palette in both OCS and CD32 modes. Set 0 is white, set 1 gold. */
#define SMALL_BANK  (SPARE + 0x4000u)
#define SMALL_GLYPH 0x50u
static int small_built;
static int big_colour(u32 a5, int code, int row0, int row1) {   /* commonest body colour in rows */
    int hist[32] = {0}, best = 1;
    u32 g = rd32(a5 + 0xDB8) + (u32)code * 0xA0u;
    for (int r = row0; r <= row1; r++)
        for (int x = 0; x < 16; x++) {
            int v = 0;
            for (int pl = 0; pl < 5; pl++) v |= ((rd16(g + (u32)(r * 5 + pl) * 2) >> (15 - x)) & 1) << pl;
            if (v && v < 29) hist[v]++;
        }
    for (int i = 1; i < 29; i++) if (hist[i] > hist[best]) best = i;
    return best;
}
static void build_small_font(u32 a5) {
    int shadow = 30;
    for (int set = 0; set < 2; set++) {
        int ramp[7], code = set ? 0x3F - 0x14 : 0;          /* big 'A', white or gold */
        for (int r = 0; r < 7; r++) ramp[r] = big_colour(a5, code + 14 /* 'O' */, 2 * r + 1, 2 * r + 2);
        for (int c = 0; c < (int)sizeof small_font / 7; c++) {
            u8 px[8][16] = {{0}};
            for (int r = 0; r < 7; r++)                       /* dark edge right of and below */
                for (int x = 0; x < 8; x++)
                    if (small_font[c][r] & (0x80 >> x))         /* dark outline, heavier right/below */
                        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++)
                            if (r + dy >= 0 && x + dx >= 0) px[r + dy][x + dx] = 1;
            for (int r = 0; r < 8; r++) for (int x = 0; x < 16; x++) px[r][x] = px[r][x] ? (u8)shadow : 0;
            for (int r = 0; r < 7; r++)
                for (int x = 0; x < 8; x++)
                    if (small_font[c][r] & (0x80 >> x)) px[r][x] = (u8)ramp[r];
            u32 g = SMALL_BANK + (u32)(set * (int)sizeof small_font / 7 + c) * SMALL_GLYPH;
            for (int r = 0; r < 8; r++)
                for (int pl = 0; pl < 5; pl++) {
                    u16 w = 0;
                    for (int x = 0; x < 16; x++) if ((px[r][x] >> pl) & 1) w |= (u16)(0x8000 >> x);
                    wr16(g + (u32)(r * 5 + pl) * 2, w);
                }
        }
    }
    small_built = 1;
}
static void small_text(u32 a5, int x, int y, const char *str, int gold) {
    if (!small_built) build_small_font(a5);
    u32 sd[8], sa[8];
    memcpy(sd, cpu.d, sizeof sd); memcpy(sa, cpu.a, sizeof sa);
    for (const char *c = str; *c; c++, x += 8) {
        const char *at = strchr(small_chars, *c);
        int idx = at && *c ? (int)(at - small_chars) : 0;
        if (!idx) continue;
        cpu.d[0] = (u32)x; cpu.d[1] = (u32)y; cpu.d[7] = 8;
        cpu.a[1] = SMALL_BANK + (u32)((gold ? (int)sizeof small_font / 7 : 0) + idx) * SMALL_GLYPH;
        if (call(f_01058C) || call(f_010530)) break;
    }
    memcpy(cpu.d, sd, sizeof sd); memcpy(cpu.a, sa, sizeof sa);
}
static int small_w(const char *s) { return 8 * (int)strlen(s); }

static const char *opt_text(int r, char *v, size_t vn, const char **label);
static const char *dim_label, *dim_value; static int dim_y;
static void dim_row(u32 esp_) { (void)esp_; small_text(cpu.a[5], 32, dim_y, dim_label, 0); small_text(cpu.a[5], 288 - small_w(dim_value), dim_y, dim_value, 0); cpu.a[7] += 4; }   /* (called like a routine of the game's) */
static int draw_options(u32 a5) {
    char v[16];
    CALL(f_01067A);
    txt_begin();
    txt_add(centre_x("OPTIONS"), 0x06, "OPTIONS", 1);
    cpu.a[0] = txt_end(); CALL(f_01021C);
    if (restart_needed()) small_text(a5, (320 - small_w(RESTART_NOTE)) / 2, 0x18, RESTART_NOTE, 0);
    for (int r = 0; r < O_COUNT; r++) {
        int y = r < O_MASTER ? 0x26 + 11 * r : r < O_BACK ? 0x77 + 11 * (r - O_MASTER) : 0xB4;
        int on = opt_row == r;
        const char *label, *val = opt_text(r, v, sizeof v, &label);
        if (r == O_BACK) {
            small_text(a5, (320 - small_w("BACK")) / 2, y, "BACK", on);
            continue;
        }
        if (opt_off(r)) { dim_label = label; dim_value = val; dim_y = y; dimmed(a5, dim_row); continue; }
        small_text(a5, 32, y, label, on);
        small_text(a5, 288 - small_w(val), y, val, on);
    }
    CALL(f_0055D4);
    CALL(f_010ECA);
    return 0;
}

static void opt_change(int dx) {
    int *vol = opt_row == O_MASTER ? &opt.master : opt_row == O_MUSIC ? &opt.music : opt_row == O_SOUND ? &opt.sound : NULL;
    if (vol) { *vol += 5 * dx; if (*vol < 0) *vol = 0; if (*vol > 100) *vol = 100; }
    else switch (opt_row) {
    case O_DISPLAY:  opt.display = (opt.display + 3 + dx) % 3; break;
    case O_SCREEN:   opt.res = (opt.res + RES_COUNT + dx) % RES_COUNT; break;
    case O_WIDE:     opt.wide ^= 1; break;
    case O_SCALING:  opt.scaling = (opt.scaling + 3 + dx) % 3; break;
    case O_FPS:      opt.fps60 ^= 1; break;
    case O_GFX:      opt.ocs ^= 1; break;
    case O_HUD:      opt.doshud ^= 1; break;
    case O_CONTROLS: opt.twin ^= 1; break;
    }
    options_to_config();                          /* sound etc. heard / felt at once */
}
static void options_leave(int display0, int res0, int scaling0) {
    extern void platform_save_config(void);
    options_to_config();
    int disp = opt.display != display0 || (opt.res != res0 && opt.display != 1);
    if (disp || opt.scaling != scaling0) video_apply(disp);
    platform_save_config();
}
/* one row's label and value */
static const char *opt_text(int r, char *v, size_t vn, const char **label) {
    const char *val = v; v[0] = 0; *label = "";
    switch (r) {
    case O_DISPLAY:  *label = "FULLSCREEN";   val = display_names[opt.display]; break;
    case O_SCREEN:   *label = "RESOLUTION";   val = opt.display == 1 ? "DESKTOP" : res_names[opt.res]; break;
    case O_WIDE:     *label = opt.wide != boot_wide ? "WIDESCREEN *" : "WIDESCREEN"; val = opt.wide ? "ON" : "OFF"; break;
    case O_SCALING:  *label = "SCALING";      val = scaling_names[opt.scaling]; break;
    case O_FPS:      *label = "FRAME RATE";   val = opt.fps60 ? "60" : "25"; break;
    case O_GFX:      *label = opt.ocs != boot_ocs ? "GAME MODE *" : "GAME MODE"; val = opt.ocs ? "A500" : "CD32"; break;
    case O_HUD:      *label = opt.doshud != boot_doshud ? "HUD *" : "HUD"; val = opt.doshud ? "DOS" : "AMIGA"; break;
    case O_MASTER:   *label = "MASTER VOLUME"; snprintf(v, vn, "%d", opt.master); break;
    case O_MUSIC:    *label = "MUSIC VOLUME";  snprintf(v, vn, "%d", opt.music); break;
    case O_SOUND:    *label = "SOUND VOLUME";  snprintf(v, vn, "%d", opt.sound); break;
    case O_CONTROLS: *label = "CONTROL LAYOUT"; val = opt.twin ? "TWIN STICK" : "CLASSIC"; break;
    case O_REDEFINE: *label = "REDEFINE CONTROLS"; break;
    case O_BACK:     *label = "BACK"; break;
    }
    return val;
}


/* ---- redefine the pad's controls (both layouts): Options > REDEFINE CONTROLS ---- */
typedef struct { const char *label; char *cfg; const char *def; } Bind;
static Bind twin_binds[] = {
    { "SHOOT UP", g_config.twin_up, "y" }, { "SHOOT DOWN", g_config.twin_down, "a" },
    { "SHOOT LEFT", g_config.twin_left, "x" }, { "SHOOT RIGHT", g_config.twin_right, "b" },
    { "USE SPECIAL", g_config.twin_special, "rightshoulder" },
    { "SPECIALS MODIFIER", g_config.twin_modifier, "leftshoulder" },
    { "SWAP P1/CPU SPECIALS", g_config.twin_swap, "back" }, { "PAUSE", g_config.pad_play, "start" },
};
static Bind classic_binds[] = {
    { "FIRE", g_config.pad_red, "a" }, { "USE SPECIAL", g_config.pad_blue, "b" },
    { "CHANGE P1 SPECIAL", g_config.pad_green, "x" }, { "CHANGE CPU SPECIAL", g_config.pad_yellow, "y" },
    { "SWAP P1/CPU SPECIALS", g_config.pad_swap, "back" },
    { "TURN RIGHT", g_config.pad_forward, "rightshoulder" }, { "TURN LEFT", g_config.pad_reverse, "leftshoulder" },
    { "PAUSE", g_config.pad_play, "start" },
};
#define NBIND 8
enum { K_RESET = NBIND, K_BACK, K_COUNT };
static int ctl_row, ctl_wait, ctl_wait_frames;
static Bind *binds(void) { return opt.twin ? twin_binds : classic_binds; }

static const char *button_name(const char *n) {
    static const struct { const char *sdl, *show; } names[] = {
        { "a", "A" }, { "b", "B" }, { "x", "X" }, { "y", "Y" }, { "back", "SELECT" }, { "start", "START" },
        { "guide", "GUIDE" }, { "leftstick", "L3" }, { "rightstick", "R3" }, { "leftshoulder", "LB" },
        { "rightshoulder", "RB" }, { "lefttrigger", "LT" }, { "righttrigger", "RT" }, { "misc1", "SHARE" },
        { "paddle1", "PADDLE 1" }, { "paddle2", "PADDLE 2" }, { "paddle3", "PADDLE 3" }, { "paddle4", "PADDLE 4" },
        { "touchpad", "TOUCHPAD" }, { "", "-" },
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) if (!strcmp(names[i].sdl, n)) return names[i].show;
    return "?";
}
static const char *ctl_value(int r) { return ctl_wait && ctl_row == r ? "PRESS A BUTTON" : button_name(binds()[r].cfg); }

static void ctl_assign(const char *name) {        /* a button already used here swaps over */
    Bind *b = binds();
    for (int i = 0; i < NBIND; i++)
        if (i != ctl_row && !strcmp(b[i].cfg, name)) snprintf(b[i].cfg, 24, "%s", b[ctl_row].cfg);
    snprintf(b[ctl_row].cfg, 24, "%s", name);
    input_reload_pad();
}
static void ctl_reset(void) {
    Bind *b = binds();
    for (int i = 0; i < NBIND; i++) snprintf(b[i].cfg, 24, "%s", b[i].def);
    input_reload_pad();
}
/* one frame of the controls screen. e: newly pressed menu buttons. 1 = leave */
static int ctl_step(u32 e) {
    if (ctl_wait) {
        const char *n = input_capture();
        if (n) { ctl_assign(n); ctl_wait = 0; }
        else if (++ctl_wait_frames > 50 * 6) ctl_wait = 0;    /* nothing pressed: leave it as it was */
        return 0;
    }
    if (e & JPF_JOY_UP) ctl_row = (ctl_row + K_COUNT - 1) % K_COUNT;
    else if (e & JPF_JOY_DOWN) ctl_row = (ctl_row + 1) % K_COUNT;
    else if (e & JPF_BUTTON_BLUE) return 1;
    else if (e & JPF_BUTTON_RED) {
        if (ctl_row == K_BACK) return 1;
        if (ctl_row == K_RESET) ctl_reset();
        else { input_capture_reset(); ctl_wait = 1; ctl_wait_frames = 0; }
    }
    return 0;
}
static const char *ctl_title(void) { return opt.twin ? "TWIN STICK" : "CLASSIC"; }

#define TWIN_HINT1 "MODIFIER + UP/DOWN: YOUR SPECIAL"
#define TWIN_HINT2 "MODIFIER + LEFT/RIGHT: CPU SPECIAL"
static int draw_controls(u32 a5) {
    CALL(f_01067A);
    txt_begin();
    txt_add(centre_x("CONTROLS"), 0x06, "CONTROLS", 1);
    cpu.a[0] = txt_end(); CALL(f_01021C);
    small_text(a5, (320 - small_w(ctl_title())) / 2, 0x18, ctl_title(), 0);
    for (int r = 0; r < K_COUNT; r++) {
        int y = r < NBIND ? 0x2A + 12 * r : 0x2E + 12 * r, on = ctl_row == r;
        if (r == K_RESET) { small_text(a5, (320 - small_w("RESET TO DEFAULTS")) / 2, y, "RESET TO DEFAULTS", on); continue; }
        if (r == K_BACK) { small_text(a5, (320 - small_w("BACK")) / 2, y, "BACK", on); continue; }
        small_text(a5, 32, y, binds()[r].label, on);
        small_text(a5, 288 - small_w(ctl_value(r)), y, ctl_value(r), on);
    }
    if (opt.twin) {
        small_text(a5, (320 - small_w(TWIN_HINT1)) / 2, 0xAE, TWIN_HINT1, 0);
        small_text(a5, (320 - small_w(TWIN_HINT2)) / 2, 0xBA, TWIN_HINT2, 0);
    }
    CALL(f_0055D4);
    CALL(f_010ECA);
    return 0;
}

static int controls_menu(u32 a5) {
    u32 last = ~0u;
    ctl_row = 0; ctl_wait = 0;
    if (draw_controls(a5)) return 1;
    for (;;) {
        CALL(f_00047E);
        CALL(f_016FFA);
        u32 j = input_read_menu(), e = j & ~last;
        int was_waiting = ctl_wait, row = ctl_row;
        last = j;
        if (ctl_step(was_waiting ? 0 : e)) { cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80); return 0; }
        if (ctl_wait != was_waiting || ctl_row != row || (e & JPF_BUTTON_RED))
            if (draw_controls(a5)) return 1;
    }
}

static int options_menu(u32 a5) {
    options_from_config();
    int display0 = opt.display, res0 = opt.res, scaling0 = opt.scaling;
    opt_row = O_DISPLAY;
    if (draw_options(a5)) return 1;
    for (;;) {
        CALL(f_00047E);
        CALL(f_016FFA);
        u8 k = rd8(a5 + 0x712);
        if (!(k & 0x8F)) continue;
        int fire = (k & 0x80) != 0, dx = (k & 8) ? 1 : (k & 4) ? -1 : fire ? 1 : 0;
        if (k & 3) do opt_row = (opt_row + (k & 1 ? O_COUNT - 1 : 1)) % O_COUNT; while (opt_off(opt_row));
        else if (opt_row == O_BACK) {
            if (fire) {
                options_leave(display0, res0, scaling0);
                cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80);
#ifdef COMBINED
                if (restart_needed()) { if (fade_out(a5)) return 1; platform_restart(); }
#endif
                return 0;
            }
        }
        else if (opt_row == O_REDEFINE) { if (fire && controls_menu(a5)) return 1; }
        else if (dx) opt_change(dx);
        if (draw_options(a5)) return 1;
    }
}

static int cheats_menu(u32 a5) {
    cheat_row = C_WORLD; cheat_col = 0;
    if (draw_cheats(a5)) return 1;
    for (;;) {
        CALL(f_00047E);
        CALL(f_016FFA);
        u8 k = rd8(a5 + 0x712);
        if (!(k & 0x8F)) continue;
        int fire = (k & 0x80) != 0, dx = (k & 8) ? 1 : (k & 4) ? -1 : 0;
        if (k & 1) cheat_row = (cheat_row + C_COUNT - 1) % C_COUNT;
        else if (k & 2) cheat_row = (cheat_row + 1) % C_COUNT;
        else if (cheat_row == C_WORLD || cheat_row == C_LEVEL) {
            int *val = cheat_row == C_WORLD ? &g_cheat_world : &g_cheat_level;
            *val = (*val - 1 + (dx ? dx : 1) + 4) % 4 + 1;
        } else if (cheat_row == C_STATS || cheat_row == C_HEALTH) {
            if (dx) cheat_col = dx > 0;
            else { int *on = cheat_row == C_STATS ? g_cheat_stats : g_cheat_health; on[cheat_col] ^= 1; }
        } else if (fire) {                                /* BACK */
            cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80);
            return 0;
        }
        if (fire) { cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80); }
        if (draw_cheats(a5)) return 1;
    }
}

/* quit to the title ($BFDC): done by the caller (the patch jumps to its own copy of that code) */
#define QUIT 2
static int quit_to_title(u32 a5) { (void)a5; return QUIT; }

/* no choice made for a while ($FB72..$FC94): the title logo, then a demo game */
static int idle_demo(u32 a5) {
    if (fade_out(a5)) return 1;
    wr8(a5 + 0x7F2, 0);
    CALL(f_00993E);
    wr16(a5 + 0xB02, 0); wr16(a5 + 0xB04, 0);
    CALL(f_0054DE);
    cpu.d[0] = 0x91C; cpu.a[0] = rd32(a5 + 0xA86); cpu.d[1] = 0x9C40; CALL(f_017AFE);   /* logo (sngarc 28) */
    CALL(f_0055D4);
    if (fade_in(a5, 0x11)) return 1;
    for (int i = 0; i <= 0xC8; i++) {
        CALL(f_016FFA);
        if (rd8(a5 + 0x827) == 0x1B || (rd8(a5 + 0x712) & 0x80)) return quit_to_title(a5);
    }
    wr16(a5 + 0xC8A, 2);                                  /* demo mode */
    u32 d0;
    for (;;) {                                            /* pick a demo not shown yet */
        if (rd8(a5 + 0x804) == 0xFF) wr8(a5 + 0x804, 0x83);
        d0 = rd32(a5 + 0x83E) & 7;
        u8 m = rd8(a5 + 0x804);
        wr8(a5 + 0x804, m | (u8)(1 << d0));
        if (!(m & (1 << d0))) break;
        CALL(f_016FFA);                                   /* $83E counts frames: let one pass */
    }
    cpu.d[0] = d0 | 0x700; cpu.d[1] = 0x900; cpu.a[0] = a5 + 0x1490; CALL(f_017AFE);
    u16 w0 = rd16(a5 + 0x1490), w1 = rd16(a5 + 0x1492);
    wr16(a5 + 0xE0E, w0); wr16(a5 + 0xE12, w0); wr16(a5 + 0xE10, w1); wr16(a5 + 0xE14, w1);
    wr16(a5 + 0x762, 0xFFFF);
    if (fade_out(a5)) return 1;
    wr16(a5 + 0x48E0 + 0x2E, 2); wr16(a5 + 0x4957 + 0x2E, 6);
    wr8(a5 + 0x713, 0);
    cpu.d[0] = 0;
    return 0;
}



/* ---- "are you sure?": 1 = yes, 0 = no, -1 = unwound. art: on the CD32 players screen ---- */
static int confirm_sel;
static int draw_confirm(u32 a5, int art, const char *q, const char *note) {
    static const char *const yn[2] = { "NO", "YES" };
    int y0 = art ? 0x7A : 0x80;
    if (art) CALL(f_0106A2); else CALL(f_01067A);
    txt_begin();
    txt_add(centre_x(q), art ? 0x52 : 0x40, q, !art);
    for (int i = 0; i < 2; i++) txt_add(centre_x(yn[i]), y0 + 0x18 * i, yn[i], !art && confirm_sel == i);
    int x = centre_x(yn[confirm_sel]), w = 16 * (int)strlen(yn[confirm_sel]);
    txt_add(x - 16, y0 + 0x18 * confirm_sel, ">", 0);
    txt_add(x + w, y0 + 0x18 * confirm_sel, "<", 0);
    cpu.a[0] = txt_end();
    if (art) CALL(f_01020E); else CALL(f_01021C);
    if (!art) {
        if (note) small_text(a5, (320 - small_w(note)) / 2, 0x56, note, 0);
        small_text(a5, (320 - small_w("ARE YOU SURE?")) / 2, note ? 0x64 : 0x5A, "ARE YOU SURE?", 0);
    }
    if (art) CALL(f_00560C); else CALL(f_0055D4);
    CALL(f_010ECA);
    return 0;
}
static int confirm(u32 a5, int art, const char *q, const char *note) {
    confirm_sel = 0;
    if (draw_confirm(a5, art, q, note)) return -1;
    for (;;) {
        if (call(f_00047E) || call(f_016FFA)) return -1;
        u8 k = rd8(a5 + 0x712);
        if (k & 3) { confirm_sel ^= 1; if (draw_confirm(a5, art, q, note)) return -1; continue; }
        if (!(k & 0x80)) continue;
        cpu.d[0] = 3; cpu.d[1] = 0x25; if (call(f_004C80)) return -1;
        return confirm_sel;
    }
}

/* ---- one player / two player: new game, saved game or password (instead of the
   START NEW GAME / ENTER PASSWORD screen, $F722) ---- */
#include "savegame.h"
enum { G_NEW, G_LOAD, G_PASS, G_BACK, G_COUNT };
static int game_sel, game_two, game_choice = -1;

static int draw_game_menu(u32 a5) {
    int w, l, have = save_info(game_two, &w, &l) == 0;
    char info[32];
    const char *title = game_two ? "TWO PLAYER" : "ONE PLAYER & CPU";
    static const char *const items[G_COUNT] = { "START NEW GAME", "LOAD SAVED GAME", "ENTER PASSWORD", "BACK" };
    static const int ys[G_COUNT] = { 0x40, 0x62, 0x94, 0xB4 };
    CALL(f_01067A);
    txt_begin();
    txt_add(centre_x(title), 0x0C, title, 1);
    for (int i = 0; i < G_COUNT; i++) txt_add(centre_x(items[i]), ys[i], items[i], game_sel == i);
    cpu.a[0] = txt_end(); CALL(f_01021C);
    if (have) snprintf(info, sizeof info, "WORLD %d  LEVEL %d", w, l); else snprintf(info, sizeof info, "NO SAVED GAME");
    small_text(a5, (320 - small_w(info)) / 2, 0x76, info, 0);
    CALL(f_0055D4);
    CALL(f_010ECA);
    return 0;
}

/* returns G_NEW / G_LOAD / G_PASS, G_BACK, or -1 when the game unwound the stack */
static int game_menu(u32 a5) {
    game_sel = G_NEW;
    if (draw_game_menu(a5)) return -1;
    for (;;) {
        if (call(f_00047E) || call(f_016FFA)) return -1;
        u8 k = rd8(a5 + 0x712);
        if (!(k & 0x83)) continue;
        if (k & 1) game_sel = (game_sel + G_COUNT - 1) % G_COUNT;
        else if (k & 2) game_sel = (game_sel + 1) % G_COUNT;
        else {
            int w, l;
            if (game_sel == G_LOAD && save_info(game_two, &w, &l)) continue;   /* nothing to load */
            cpu.d[0] = 3; cpu.d[1] = 0x25; if (call(f_004C80)) return -1;
            if (game_sel == G_NEW && save_info(game_two, &w, &l) == 0) {      /* a save would be replaced */
                int r = confirm(a5, 0, "START NEW GAME", "YOUR SAVED GAME WILL BE OVERWRITTEN");
                if (r < 0) return -1;
                if (!r) { if (draw_game_menu(a5)) return -1; continue; }
            }
            return game_sel;
        }
        if (draw_game_menu(a5)) return -1;
    }
}

/* $10650 (OCS front end): act on the choice. 1 = new game (character select), 2 = the game is set
   up (saved game or password: straight to the level), -1 = the stack was unwound */
int ocs_game_start(void) {
    u32 a5 = cpu.a[5];
    for (;;) {
        int c = game_choice;
        game_choice = -1;
        if (c == G_LOAD) {
            if (save_begin_load(game_two)) return 1;
            CALL(f_00CD50);                                   /* as after a password ($FD3C..$FD46) */
            wr8(a5 + 0x1206, rd8(a5 + 0x1206) & ~1);
            CALL(f_0129B6);
            return 2;
        }
        if (c != G_PASS) return 1;
        CALL(f_00FD84);                                       /* password entry */
        if ((s32)cpu.d[0] >= 0) { CALL(f_00FD2C); return 2; }
        if ((cpu.d[0] & 0xFF) == 0xFF) CALL(f_010D14); else CALL(f_010D0C);   /* wrong password */
        CALL(f_0054DE);
        if (fade_out(a5)) return -1;
        CALL(f_01067A); CALL(f_0055D4);
        game_sel = G_PASS;
        if (draw_game_menu(a5)) return -1;
        if (fade_in(a5, 0x0B)) return -1;
        for (;;) {
            int r = game_menu(a5);
            if (r < 0) return -1;
            if (r != G_BACK) { game_choice = r; break; }
        }
    }
}

int ocs_players_menu(void) {
    u32 a5 = cpu.a[5];
    wr8(a5 + 0xDAB, 0); wr16(a5 + 0xE2C, 0); wr16(a5 + 0xE2A, 0); wr16(a5 + 0xC8A, 0); wr8(a5 + 0xDA9, 0);
    if (fade_out(a5)) return 1;
    wr8(a5 + 0x1206, rd8(a5 + 0x1206) & ~1); wr8(a5 + 0x1115, 0);
    CALL(f_0106CA);
    wr8(a5 + 0x1116, 0); wr8(a5 + 0xFA5, 0xFF);
    wr32(a5 + 0xDB8, a5 + 0x5842Au);                      /* menu font */
    static int font_loaded;                               /* the CD32 intro loads it ($8358) */
    if (!font_loaded) {
        cpu.a[0] = a5 + 0x5842Au; cpu.d[0] = 0x50B; cpu.d[1] = 0x6B80; CALL(f_017AFE);
        font_loaded = 1;
    }
    if (!cd32_bank_loaded) {                              /* the CD32 bars (see ocs_bar_source) */
        loading_cd32_bank = 1;
        cpu.a[0] = CD32_BANK; cpu.d[0] = 0x906; cpu.d[1] = 0x10000; CALL(f_017AFE);
        loading_cd32_bank = 0;
        cd32_bank_loaded = rd32(CD32_BANK + 0x13C4 + 0x300) != 0 || rd32(CD32_BANK + 0x13C4 + 0x308) != 0;
    }
    wr16(a5 + 0xA8A, 0); wr16(a5 + 0xB02, 0); wr16(a5 + 0xB04, 0);
    main_sel = M_ONE;
    CALL(f_0054DE);
    CALL(f_01067A); CALL(f_0055D4); CALL(f_01067A); CALL(f_0055D4);
    CALL(f_016FFA); CALL(f_016FFA);
    g_skip_intro = 0;
    if (fade_in(a5, 0x0B)) return 1;
    if (draw_players(a5)) return 1;
    int idle = 0x7D0;                                     /* $FA98: about 40 seconds */
    for (;;) {
        CALL(f_00047E);                                   /* cd32_poll */
        CALL(f_016FFA);                                   /* next frame (the C loop has no beam ticks) */
        if (--idle == 0) return idle_demo(a5);
        u8 k = rd8(a5 + 0x712);
        if (k & 0x8F) idle = 0x7D0;
        if (konami(k)) { cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80); if (draw_players(a5)) return 1; continue; }
        if (k & 1) { main_sel = main_step(main_sel, -1, menu_count(M_COUNT)); if (draw_players(a5)) return 1; continue; }
        if (k & 2) { main_sel = main_step(main_sel, 1, menu_count(M_COUNT)); if (draw_players(a5)) return 1; continue; }
        if (!(k & 0x80)) continue;
        if (main_sel == M_ONE || main_sel == M_TWO) {
            cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80);
            game_two = main_sel == M_TWO;
            int r = game_menu(a5);
            if (r < 0) return 1;
            if (r != G_BACK) { game_choice = r; break; }
            if (draw_players(a5)) return 1;
            continue;
        }
        if (main_sel == M_OPTIONS) {
            cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80);
            if (options_menu(a5)) return 1;
            if (draw_players(a5)) return 1;
            continue;
        }
#ifdef COMBINED
        if (main_sel == M_CHANGE) {
            cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80);
            if (fade_out(a5)) return 1;
            platform_change_game();
        }
#endif
        if (main_sel == M_QUIT) {
            extern void platform_quit(void);
            cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80);
            int r = confirm(a5, 0, "QUIT THE GAME", NULL);
            if (r < 0) return 1;
            if (r) platform_quit();
            if (draw_players(a5)) return 1;
            continue;
        }
        cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80);    /* CHEATS */
        if (cheats_menu(a5)) return 1;
        if (draw_players(a5)) return 1;
    }
    wr16(a5 + 0xA8A, main_sel == M_TWO ? 4 : 0);
    { extern void cheats_new_game(u32); cheats_new_game(a5); }
    wr16(a5 + 0x762, 0xFFFF);
    if (fade_out(a5)) return 1;
    wr8(a5 + 0x7F2, 0);
    CALL(f_00993E);
    /* $FB2A..$FB66: control types (2 = pad, 6 = CPU, 1 = second pad) */
    int two = rd16(a5 + 0xA8A) != 0;
    wr16(a5 + 0x48E0 + 0x2E, 2);
    u16 p2 = two ? 1 : 6;
    wr16(a5 + 0x4957 + 0x2E, p2);
    if (rd16(a5 + 0x1224) != p2) wr8(a5 + 0x1115, 0);
    wr16(a5 + 0x1224, p2);
    wr8(a5 + 0x713, two ? 0xFF : 0);
    cpu.d[0] = 0;
    return 0;
}

/* archive members (resource $9nn, sngarc.bin) the floppy version draws differently: served from
   chaos_ocs/sngarc/NN.bin. Returns the length, or 0 to let the game load its own. */
static const int ocs_members[] = { 6, 23, 24, 25, 26, 27, 28 };   /* 6 = icon bank, 23-26 = world sprites, 27 = character select, 28 = title logo */
unsigned ocsmenu_member(unsigned id, u32 dst, u32 max) {
    if (!g_ocs_graphics || (id & 0x7F00) != 0x900 || loading_cd32_bank) return 0;
    int n = (int)(id & 0xFF), ok = 0;
    for (size_t i = 0; i < sizeof ocs_members / sizeof ocs_members[0]; i++) if (ocs_members[i] == n) ok = 1;
    if (!ok) return 0;
    char name[32], path[1200];
    snprintf(name, sizeof name, "sngarc/%02d.bin", n);
    if (files_resolve_in(ocsgfx_dir(), name, path, sizeof path) != 0) return 0;
    FILE *f = fopen(path, "rb"); if (!f) return 0;
    unsigned len = 0; int c;
    while ((c = fgetc(f)) != EOF && len < max) wr8(dst + len++, (u8)c);
    fclose(f);
    return len;
}


/* ---- in-game pause menu (CONTINUE / OPTIONS / QUIT), drawn over the frame by chipset.c ---- */
int g_pause_active;                       /* 1 = pause menu, 2 = options */
static int pause_sel, quit_sel;
enum { P_CONTINUE, P_OPTIONS, P_QUIT, P_COUNT };
static const char *const pause_items[P_COUNT] = { "CONTINUE", "OPTIONS", "QUIT" };

static int pause_key(u32 a5) { return (rd8(a5 + 0x823) & 2) || (rd8(a5 + 0x824) & 2) || rd8(a5 + 0x827) == 0x50; }

/* $1E66: the game has drawn PAUSED. 0 = carry on, 1 = quit to the title, -1 = unwound */
int pause_menu(void) {
    extern int g_music_paused;
    extern uint32_t input_read_port(int port);
    u32 a5 = cpu.a[5];
    int result = 0, display0 = 0, res0 = 0, scaling0 = 0, lastpk = 1;
    u32 last = ~0u;                               /* nothing counts until it is let go */
    g_pause_active = 1; pause_sel = P_CONTINUE; g_music_paused = 1;
    for (;;) {
        if (call(f_00047E) || call(f_016FFA)) { result = -1; break; }
        u32 j = input_read_menu(), e = j & ~last;
        int pk = pause_key(a5), pe = pk && !lastpk;
        last = j; lastpk = pk;
        if (g_pause_active == 3) {                /* controls */
            if (ctl_step(e)) g_pause_active = 2;
            continue;
        }
        if (g_pause_active == 4) {                /* quit: are you sure? */
            if (e & (JPF_JOY_UP | JPF_JOY_DOWN)) quit_sel ^= 1;
            else if (e & JPF_BUTTON_BLUE) g_pause_active = 1;
            else if (e & JPF_BUTTON_RED) { if (quit_sel) { result = 1; break; } g_pause_active = 1; }
            continue;
        }
        if ((e & JPF_BUTTON_PLAY) || pe) {        /* pause again: back to the game */
            if (g_pause_active == 2) options_leave(display0, res0, scaling0);
            break;
        }
        int up = (e & JPF_JOY_UP) != 0, down = (e & JPF_JOY_DOWN) != 0, fire = (e & JPF_BUTTON_RED) != 0;
        int dx = (e & JPF_JOY_RIGHT) ? 1 : (e & JPF_JOY_LEFT) ? -1 : 0;
        if (g_pause_active == 1) {
            if (up) pause_sel = (pause_sel + P_COUNT - 1) % P_COUNT;
            else if (down) pause_sel = (pause_sel + 1) % P_COUNT;
            else if (fire) {
                if (pause_sel == P_CONTINUE) break;
                if (pause_sel == P_QUIT) { quit_sel = 0; g_pause_active = 4; continue; }
                options_from_config();
                display0 = opt.display; res0 = opt.res; scaling0 = opt.scaling;
                opt_row = O_DISPLAY; g_pause_active = 2;
            }
        } else {
            if (fire && !dx) dx = 1;
            if (up || down)                       /* WIDESCREEN, GAME MODE and HUD can't change during a game */
                do opt_row = (opt_row + (up ? O_COUNT - 1 : 1)) % O_COUNT; while (opt_row == O_WIDE || opt_row == O_GFX || opt_row == O_HUD);
            else if (opt_row == O_BACK) { if (fire) { options_leave(display0, res0, scaling0); g_pause_active = 1; } }
            else if (opt_row == O_REDEFINE) { if (fire) { ctl_row = 0; ctl_wait = 0; g_pause_active = 3; } }
            else if (dx) opt_change(dx);
            if ((e & JPF_BUTTON_BLUE) && opt_row != O_BACK) { options_leave(display0, res0, scaling0); g_pause_active = 1; }
        }
    }
    for (int n = 0; n < 100 && result == 0 && ((input_read_menu() & (JPF_BUTTON_RED | JPF_BUTTON_PLAY)) || pause_key(a5)); n++)
        if (call(f_00047E) || call(f_016FFA)) { result = -1; break; }   /* let go of fire / pause first */
    g_pause_active = 0; g_music_paused = 0;
    return result;
}

/* RGB drawing over the finished frame */
static u32 *ov_fb; static int ov_w, ov_h;
static void ov_glyph(int x, int y, char ch, u32 col) {
    const char *at = strchr(small_chars, ch);
    if (!at || !ch) return;
    const u8 *g = small_font[at - small_chars];
    for (int pass = 0; pass < 2; pass++)
        for (int r = 0; r < 7; r++)
            for (int b = 0; b < 8; b++) {
                if (!(g[r] & (0x80 >> b))) continue;
                for (int dy = pass ? 0 : -1; dy <= (pass ? 0 : 1); dy++)
                    for (int dx = pass ? 0 : -1; dx <= (pass ? 0 : 1); dx++) {
                        int X = x + b + dx, Y = y + r + dy;
                        if (X >= 0 && Y >= 0 && X < ov_w && Y < ov_h) ov_fb[Y * CD32_FB_W + X] = pass ? col : 0xFF000000u;
                    }
            }
}
static void ov_text(int x, int y, const char *s, u32 col) { for (; *s; s++, x += 8) ov_glyph(x, y, *s, col); }
static void ov_centre(int y, const char *s, u32 col) { ov_text((ov_w - 8 * (int)strlen(s)) / 2, y, s, col); }
#define OV_WHITE 0xFFE6E6F0u
#define OV_GOLD  0xFFF8C850u
#define OV_GREY  0xFF9090A0u

/* the last frame before PAUSED was drawn: the pause screen darkens what is unchanged from it, so
   the PAUSED message (the only change) stays bright */
static u32 pause_snap[CD32_FB_W * CD32_FB_H];
void pause_snapshot(void) { memcpy(pause_snap, g_fb, sizeof pause_snap); }

void pause_overlay(u32 *playfield_top, int width, int lines) {
    if (!g_pause_active) return;
    ov_fb = playfield_top; ov_w = width; ov_h = lines;
    const u32 *snap = pause_snap + (playfield_top - g_fb);
    int items = lines / 2 - 2;                                    /* the menu, in the middle */
    for (int y = 0; y < lines; y++)
        for (int x = 0; x < width; x++) {
            u32 *d = &ov_fb[y * CD32_FB_W + x], c = *d;
            int in_msg = y < items + 6 && x > width / 2 - 72 && x < width / 2 + 72 && c != snap[y * CD32_FB_W + x];
            if (in_msg) { if (g_pause_active == 1) continue; c = snap[y * CD32_FB_W + x]; }   /* options: no PAUSED */
            *d = 0xFF000000u | ((c >> 17 & 127) << 16) | ((c >> 9 & 127) << 8) | (c >> 1 & 127);
        }
    if (g_pause_active == 1) {
        for (int i = 0; i < P_COUNT; i++) ov_centre(items + 12 * i, pause_items[i], i == pause_sel ? OV_GOLD : OV_WHITE);
        return;
    }
    if (g_pause_active == 4) {
        ov_centre(lines / 2 - 20, "QUIT TO THE MAIN MENU?", OV_GOLD);
        ov_centre(lines / 2, "NO", quit_sel == 0 ? OV_GOLD : OV_WHITE);
        ov_centre(lines / 2 + 12, "YES", quit_sel == 1 ? OV_GOLD : OV_WHITE);
        return;
    }
    if (g_pause_active == 3) {
        int h = K_COUNT * 12 + 56, top = (lines - h) / 2 + 10, x0 = ov_w / 2 - 136, x1 = ov_w / 2 + 136;
        if (top + h > lines) top = lines - h;
        ov_centre(top, "CONTROLS", OV_GOLD);
        ov_centre(top + 11, ctl_title(), OV_GREY);
        for (int r = 0; r < K_COUNT; r++) {
            int y = top + 26 + 12 * r + (r >= NBIND ? 4 : 0);
            u32 col = ctl_row == r ? OV_GOLD : OV_WHITE;
            if (r == K_RESET) { ov_centre(y, "RESET TO DEFAULTS", col); continue; }
            if (r == K_BACK) { ov_centre(y, "BACK", col); continue; }
            ov_text(x0, y, binds()[r].label, col);
            ov_text(x1 - 8 * (int)strlen(ctl_value(r)), y, ctl_value(r), col);
        }
        if (opt.twin) { ov_centre(top + 26 + 12 * K_COUNT + 8, TWIN_HINT1, OV_GREY); ov_centre(top + 26 + 12 * K_COUNT + 19, TWIN_HINT2, OV_GREY); }
        return;
    }
    int h = O_COUNT * 11 + 30, top = (lines - h) / 2 + 12, x0 = ov_w / 2 - 136, x1 = ov_w / 2 + 136;
    if (top + h > lines) top = lines - h;
    ov_centre(top, "OPTIONS", OV_GOLD);
    char v[16];
    for (int r = 0; r < O_COUNT; r++) {
        int y = top + 16 + 11 * r + (r >= O_MASTER ? 4 : 0) + (r == O_BACK ? 4 : 0);
        const char *label, *val = opt_text(r, v, sizeof v, &label);
        u32 col = opt_row == r ? OV_GOLD : (r == O_WIDE || r == O_GFX || r == O_HUD) ? OV_GREY : OV_WHITE;
        if (r == O_BACK) {
            ov_centre(y, "BACK", col);
            if (restart_needed()) ov_centre(y + 12, RESTART_NOTE, OV_GREY);
            continue;
        }
        ov_text(x0, y, label, col);
        ov_text(x1 - 8 * (int)strlen(val), y, val, col);
    }
}


/* ---- graphics = cd32: the same menus, on the CD32 front end. The players screen keeps the CD32
   character art ($F88A sets it up and plays its intro); its text and input are replaced here, and
   the other screens (game, options, controls, cheats) use the CD32's own panel ($F722's). Coming
   back from one of those, $F88A is run again to put the art back, without its intro. ---- */
int cd32_menu_return;
#ifdef COMBINED
enum { X_ONE, X_TWO, X_OPTIONS, X_CHANGE, X_QUIT, X_CHEATS, X_COUNT };
static const char *const cd32_items[X_COUNT] = { "ONE PLAYER & CPU", "TWO PLAYER", "OPTIONS", "CHANGE GAME", "QUIT", "CHEATS" };
static const int cd32_y[X_COUNT] = { 0x3E, 0x53, 0x68, 0x7D, 0x92, 0xAC };
#else
enum { X_ONE, X_TWO, X_OPTIONS, X_QUIT, X_CHEATS, X_COUNT };
static const char *const cd32_items[X_COUNT] = { "ONE PLAYER & CPU", "TWO PLAYER", "OPTIONS", "QUIT", "CHEATS" };
static const int cd32_y[X_COUNT] = { 0x46, 0x5E, 0x76, 0x8E, 0xAA };
#endif
static int cd32_sel;

/* $F9E4: the text of the players screen (the art is in place) */
void cd32_main_text(void) {
    main_dimmed(cpu.a[5], cd32_items, cd32_y, menu_count(X_COUNT), f_01020E);          /* (its rows are in the same order) */
    txt_begin();
    for (int i = 0; i < menu_count(X_COUNT); i++) if (!main_off(i)) txt_add(centre_x(cd32_items[i]), cd32_y[i], cd32_items[i], 0);
    int x = centre_x(cd32_items[cd32_sel]), w = 16 * (int)strlen(cd32_items[cd32_sel]);
    txt_add(x - 16, cd32_y[cd32_sel], ">", 0);
    txt_add(x + w, cd32_y[cd32_sel], "<", 0);
    cpu.a[0] = txt_end();
    call(f_01020E);
}
static int cd32_redraw(void) {
    CALL(f_0106A2);                                       /* the art */
    cd32_main_text();
    CALL(f_00560C);
    return 0;
}
/* from the art to the panel screens */
static int enter_panel(u32 a5) {
    cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80);
    if (fade_out(a5)) return 1;
    wr8(a5 + 0x7F2, 0);
    CALL(f_00993E);                                       /* (the art's sprites off) */
    wr16(a5 + 0xB02, 0); wr16(a5 + 0xB04, 0);
    CALL(f_0054DE);
    CALL(f_01067A); CALL(f_0055D4); CALL(f_01067A); CALL(f_0055D4);
    CALL(f_016FFA); CALL(f_016FFA);
    return fade_in(a5, 0x0B);
}
static int leave_to_game(u32 a5, int two) {               /* as $FAF2..$FB66 */
    wr16(a5 + 0xA8A, two ? 4 : 0);
    { extern void cheats_new_game(u32); cheats_new_game(a5); }
    wr16(a5 + 0x762, 0xFFFF);
    if (fade_out(a5)) return 1;
    wr8(a5 + 0x7F2, 0);
    CALL(f_00993E);
    wr16(a5 + 0x48E0 + 0x2E, 2);
    u16 p2 = two ? 1 : 6;
    wr16(a5 + 0x4957 + 0x2E, p2);
    if (rd16(a5 + 0x1224) != p2) wr8(a5 + 0x1115, 0);
    wr16(a5 + 0x1224, p2);
    wr8(a5 + 0x713, two ? 0xFF : 0);
    cpu.d[0] = 0;
    return 0;
}

/* $FA94: the players screen's input. 0 = return d0 to $F88A's caller, 3 = attract mode ($FB72),
   4 = run $F88A again (back from another screen), -1 = unwound */
int cd32_main_menu(void) {
    u32 a5 = cpu.a[5];
    cd32_menu_return = 0;
    g_skip_intro = 0;
    CALL(f_010ECA);
    int idle = 0x7D0;
    for (;;) {
        CALL(f_00047E);
        CALL(f_016FFA);
        if (--idle == 0) return 3;
        u8 k = rd8(a5 + 0x712);
        if (k & 0x8F) idle = 0x7D0;
        if (konami(k)) { cpu.d[0] = 3; cpu.d[1] = 0x25; CALL(f_004C80); if (cd32_redraw()) return -1; CALL(f_010ECA); continue; }
        if (k & 3) {
            cd32_sel = main_step(cd32_sel, k & 1 ? -1 : 1, menu_count(X_COUNT));
            if (cd32_redraw()) return -1;
            CALL(f_010ECA);
            continue;
        }
        if (!(k & 0x80)) continue;
        switch (cd32_sel) {
        case X_ONE: case X_TWO: {
            game_two = cd32_sel == X_TWO;
            if (enter_panel(a5)) return -1;
            int r = game_menu(a5);
            if (r < 0) return -1;
            if (r != G_BACK) { game_choice = r; return leave_to_game(a5, game_two) ? -1 : 0; }
            break;
        }
        case X_OPTIONS:
            if (enter_panel(a5) || options_menu(a5)) return -1;
            break;
#ifdef COMBINED
        case X_CHANGE:
            cpu.d[0] = 3; cpu.d[1] = 0x25; if (call(f_004C80)) return -1;
            if (fade_out(a5)) return -1;
            platform_change_game();
            break;
#endif
        case X_QUIT: {
            extern void platform_quit(void);
            int r = confirm(a5, 1, "QUIT THE GAME", NULL);
            if (r < 0) return -1;
            if (r) platform_quit();
            if (cd32_redraw()) return -1;
            CALL(f_010ECA);
            continue;
        }
        default:
            if (enter_panel(a5) || cheats_menu(a5)) return -1;
            break;
        }
        cd32_menu_return = 1;                             /* back to the art, without its intro */
        return 4;
    }
}
