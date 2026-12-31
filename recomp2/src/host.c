/* What the game's hard-disk loader provides: the "SCHD" parameter block it is started with, a disk
   read routine, and the interrupts (the game leaves its handlers in the block).

   The three floppies are rebuilt in memory from the extracted files (chaos2_aga): each one is a
   directory at sector 24 ("SJC>": offset, length, 24-character name per file) and the files behind
   it. disk_2.dir and disk_3.dir on disk 1 are copies of the other disks' directories. */
#include "runtime.h"
#include "files.h"
#include "program.h"
#include "input.h"
#include "config.h"
#include "hooks.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIR_AT 0x3000u                      /* sector 24 */
#define HOST_SKIP 0x1A00u                   /* the game leaves the boot area out of its offsets */
typedef struct { u8 *data; size_t size; } Disk;
static Disk disk[3];
static int past_intro;
int g_no_intro;                             /* the game mode was changed: straight back to the menu */

static const char *const disk1_files[] = {
    "seven.bin", "disk_2.dir", "disk_3.dir", "am2title.bin", "am_bdrop.bin", "am_brig.spr", "am_extra.spr",
    "am_first.bin", "am_gent.spr", "am_gfont.bin", "am_manag.bin", "am_manag.dat", "am_merc.spr", "am_nav.spr",
    "am_secnd.bin", "am_statu.bin", "am_ancil.spr", "menu.ins", "menu.sng", "bonus.ins", "bonus.sng",
    "buil_id.inc", "sounds.inc", "outro.bin", "outro.pal", "setfree.ins", "setfree.sng", NULL };
static const char *const disk1_a500[] = {
    "seven.bin", "disk_2.dir", "disk_3.dir", "am_bdrop.bin", "am_gfont.bin", "am_first.bin", "am_secnd.bin",
    "am2title.bin", "am_statu.bin", "menu.ins", "menu.sng", "am_manag.bin", "am_manag.dat", "select.bin",
    "bonus.bin", "bonus.ins", "bonus.sng", "outro.bin", "outro.pal", "setfree.ins", "setfree.sng", "buil_id.inc",
    "intro.bin", "award.bin", "am_brig.spr", "am_gent.spr", "am_merc.spr", "am_nav.spr", "futbull.spr",
    "futovl.spr", "robot1.spr", "police1.spr", "futovl2.spr", "am_extra.spr", "alien1.spr", "futextra.spr",
    "arm1.spr", "hover1.spr", "mercury1.spr", "eolfutx1.spr", "eol_fut.spr", "fut_a5.blk", "fut_a5.msk",
    "futurer.ins", "future.sng", "l006.map", "l006_a5.pal", "l006_a5.xlt", "l006_int.int", "l006_rts.bin",
    "l006_txt.txt", "l006zmpl.bin", "l006zoom.bin", "l007.map", "l007_a5.pal", "l007_a5.xlt", "l007_int.int",
    "l007_rts.bin", "l007_txt.txt", "l007zmpl.bin", "l007zoom.bin", "l008.map", "l008_a5.pal", "l008_a5.xlt",
    "l008_int.int", "l008_rts.bin", "l008_txt.txt", "l008zmpl.bin", "l008zoom.bin", "l009.map", "l009_a5.pal",
    "l009_a5.xlt", "l009_int.int", "l009_rts.bin", "l009_txt.txt", "l009zmpl.bin", "l009zoom.bin", "l00a.map",
    "l00a_a5.pal", "l00a_a5.xlt", "l00a_int.int", "l00a_rts.bin", "l00a_txt.txt", "incldup1.int", NULL };

static void put32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static void put16(u8 *p, u32 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }

static u8 *load_any(const char *name, size_t *n) {   /* as stored on the disk if we have it, else unpacked */
    char p[64]; snprintf(p, sizeof p, "packed/%s", name);
    u8 *d = files_load(p, n);
    return d ? d : files_load(name, n);
}

/* builds one disk from a list of names; d2dir/d3dir replace the directory files of disk 1 */
static int build(int k, char (*names)[25], int count) {
    size_t cap = DIR_AT + 16 + 32 * (size_t)count + 2000000, pos = 16 + 32 * (size_t)count;
    u8 *b = calloc(1, cap);
    if (!b) return -1;
    u8 *dir = b + DIR_AT;
    for (int i = 0; i < count; i++) {
        size_t n = 0; u8 *f = NULL; int own = 1;
        if (k == 0 && (!strcmp(names[i], "disk_2.dir") || !strcmp(names[i], "disk_3.dir"))) {
            const Disk *o = &disk[names[i][5] - '1'];
            f = o->data + DIR_AT; own = 0;
            n = 16 + 32 * (size_t)(f[8] << 8 | f[9]);
        } else f = load_any(names[i], &n);
        if (!f) { fprintf(stderr, "missing game file: %s\n", names[i]); free(b); return -1; }
        if (DIR_AT + pos + n + 512 > cap) {
            u8 *g = realloc(b, cap + n + 1000000);
            if (!g) { free(b); return -1; }
            memset(g + cap, 0, n + 1000000); cap += n + 1000000; b = g; dir = b + DIR_AT;
        }
        memcpy(dir + pos, f, n);
        u8 *e = dir + 16 + 32 * i;
        put32(e, (u32)pos); put32(e + 4, (u32)n); memcpy(e + 8, names[i], strlen(names[i]));
        if (own) free(f);
        pos = (pos + n + 1) & ~(size_t)1;
    }
    put32(dir, (u32)pos); put16(dir + 8, (u32)count); put16(dir + 10, (u32)('1' + k)); memcpy(dir + 12, "SJC>", 4);
    disk[k].data = b; disk[k].size = cap;
    return 0;
}

int host_init(void) {
    static char names[256][25];
    for (int k = 0; k < 3; k++) { free(disk[k].data); disk[k].data = NULL; }
    past_intro = 0;
    const char *const *disk1 = g_a500 ? disk1_a500 : disk1_files;
    for (int k = 1; k < 3; k++) {
        char fn[16]; snprintf(fn, sizeof fn, "disk_%d.dir", k + 1);
        size_t n; u8 *d = files_load(fn, &n);
        if (!d || n < 16 || memcmp(d + 12, "SJC>", 4)) { fprintf(stderr, "%s is missing or damaged\n", fn); free(d); return -1; }
        int count = d[8] << 8 | d[9];
        if (count > 256 || 16 + 32 * (size_t)count > n) { free(d); return -1; }
        for (int i = 0; i < count; i++) { memcpy(names[i], d + 16 + 32 * i + 8, 24); names[i][24] = 0; }
        free(d);
        if (build(k, names, count)) return -1;
    }
    int c = 0;
    for (; disk1[c]; c++) snprintf(names[c], 25, "%s", disk1[c]);
    return build(0, names, c);
}

/* name of the file at an offset (for the trace) */
static const char *file_at(int k, u32 off) {
    static char nm[25];
    const u8 *dir = disk[k].data + DIR_AT;
    int count = dir[8] << 8 | dir[9];
    for (int i = 0; i < count; i++) {
        const u8 *e = dir + 16 + 32 * i;
        u32 o = DIR_AT + ((u32)e[0] << 24 | e[1] << 16 | e[2] << 8 | e[3]), l = (u32)e[4] << 24 | e[5] << 16 | e[6] << 8 | e[7];
        if (off >= o && off < o + l) { memcpy(nm, e + 8, 24); return nm; }
    }
    return "(directory)";
}

/* [game] skip_intro: fire is tapped until the menu's graphics load */
int host_skip_fire(void) { return (g_config.skip_intro || g_no_intro) && !past_intro && (g_frame & 7) < 4; }

void host_read(void) {
    u32 dst = cpu.a[0] & 0xFFFFFF, len = cpu.d[0], k = cpu.d[1] & 0xFFFF, off = cpu.d[2] + HOST_SKIP;
    if (k > 2 || dst + len > CHIP_SIZE || off + len > disk[k].size) {
        fprintf(stderr, "disk read out of range: disk %u offset %X length %X to %06X\n", k + 1, off, len, dst);
        cpu.d[0] = 0xFFFFFFFFu; return;
    }
    if (g_trace) printf("[%lu] read disk %u %-14s %6X bytes to %06X\n", g_frame, k + 1, file_at((int)k, off), len, dst);
    if (!strcmp(file_at((int)k, off), "am_manag.bin")) past_intro = 1;
    memcpy(mem + dst, disk[k].data + off, len);
    cpu.d[0] = 0;
}

void host_setup_block(void) {
    u32 b = HOST_BLOCK;
    wr32(b, CHIP_START); wr32(b + 4, CHIP_END - CHIP_START);
    wr32(b + 8, FAST_START); wr32(b + 12, FAST_END - FAST_START);
    wr32(b + 16, 0x53434844u);              /* "SCHD" */
    wr32(b + 20, HOST_READ);
    cpu.a[1] = b;
}

void host_copper_irq(void) { u32 h = rd32(HOST_BLOCK + 0x1C); if (h) call_irq_handler(h); }

/* ---- keyboard and the pads' extra buttons: what the floppy version's keyboard interrupt ($15720) does ---- */
#define KEYTAB   I(0x157AE)          /* Amiga key code -> the character the game looks at */
#define CHEATPTR I(0x157A4)          /* progress through the game's hidden word ($157A8) */
static void type_char(u32 a5, u8 c) { wr8(a5 + V(0x303B), c); }
static void key_event(u32 a5, int raw) {
    wr8(a5 + V(0x303A), 0);
    if (raw & 0x80) return;
    wr8(a5 + V(0x303A), (u8)raw);
    u32 p = rd32(CHEATPTR);
    if (rd8(p) == raw) p++; else p = I(0x157A8);
    wr32(CHEATPTR, p);
    if (!rd8(p)) { wr8(a5 + V(0x303E), 0xFF); wr32(CHEATPTR, I(0x157A8)); }
    if (raw < 0x68) type_char(a5, rd8(KEYTAB + (u32)raw));
}

int host_in_level(void) { u32 a5 = game_a5(); return a5 && rd16(a5 + V(0x30A6)) == 1; }

static void host_input(void) {
    static u32 was[2];
    u32 a5 = game_a5();
    for (int k; (k = input_next_key()) >= 0;) key_event(a5, k);
    for (int p = 0; p < 2; p++) {
        u32 now = input_read_port(p ? 0 : 1), hit = now & ~was[p];
        was[p] = now;
        menu_code((hit & JPF_JOY_UP ? 1 : 0) | (hit & JPF_JOY_DOWN ? 2 : 0) | (hit & JPF_JOY_LEFT ? 4 : 0) | (hit & JPF_JOY_RIGHT ? 8 : 0));
        if (!host_in_level()) {                         /* ENTER PASSWORD and the like: Back (also B for a password) leaves, as Esc */
            if ((hit & JPF_MENU) || ((hit & JPF_SPECIAL) && menu_password())) type_char(a5, 0x1B);
            continue;
        }
        if (g_pause) continue;                          /* (menu.c) */
        /* $3D94: bit 0/1 = player 1/2 selects the next special (Shift), 2/3 = uses it (Alt) */
        if (hit & JPF_CYCLE) wr8(a5 + V(0x3D94), rd8(a5 + V(0x3D94)) | (u32)(1 << p));
        if (hit & JPF_SPECIAL) wr8(a5 + V(0x3D94), rd8(a5 + V(0x3D94)) | (u32)(4 << p));
        if (hit & JPF_PAUSE) type_char(a5, 'P');
    }
}

unsigned g_win_after;                            /* --win-after N: player 1 completes each level after N frames (tests) */
void host_frame(void) {
    u32 vbl = rd32(HOST_BLOCK + 0x18), cop = rd32(HOST_BLOCK + 0x1C), tim = rd32(HOST_BLOCK + 0x20);
    if (!vbl || !game_a5()) return;
    if (!chipset_cop1lc()) {                /* the floppy version's start-up points the copper at the game's idle list */
        u32 lists = rd32(game_a5() + V(0x1B82));
        if (lists) chipset_set_cop(lists + 0xA24);
    }
    host_input();
    { static const char *dump; static int init, was; if (!init) { init = 1; dump = getenv("CHAOS_STARTDUMP"); }     /* tests: the memory as each level begins */
      if (dump) { int now = host_in_level(); if (now && !was) { char fn[1200]; snprintf(fn, sizeof fn, "%s_%02u.bin", dump, rd16(game_a5() + V(0x4150))); FILE *f = fopen(fn, "wb"); if (f) { fwrite(mem, 1, CHIP_SIZE, f); fclose(f); } } was = now; } }
    if (g_win_after) {
        static unsigned n; u32 a5 = game_a5();
        if (!host_in_level()) n = 0;
        else if (++n == g_win_after) { printf("[%lu] level %u: completed\n", g_frame, rd16(a5 + V(0x4150))); if (rd16(a5 + V(0x4150)) % 5 == 4) wr16(a5 + V(0x306E), 1); else { u32 p = rd32(a5 + V(0x2F5C)); wr16(p + 0x178, 0x1500); } wr16(a5 + V(0x30A6), 3); }
    }
    /* the frame just drawn raised the copper's interrupt; the next one starts with the VBlank */
    if ((chipset_pending() & 0x10) && chipset_irq_enabled(4)) call_irq_handler(cop);
    chipset_raise(0x20);
    if (chipset_irq_enabled(5)) call_irq_handler(vbl);
    if (chipset_irq_enabled(3) && !g_sound_hold) call_irq_handler(tim);    /* CIA-A timer B, 49.92 Hz: music, sound, clocks */
}

/* stands in for the floppy check at $188BC (tools/patches.txt): the value it leaves for the original disk */
void host_original_disk(void) {
    wr32(cpu.a[5] + V(0x455C), 0xCFD1EFE7u);
    /* From here on play as the floppy version. The game's own hard-disk mode has a bug the floppy
       path doesn't: its loader for the enemies' and the computer player's behaviour ($1EA72 instead of
       $1E7FE) loses its object list, so nobody but player 1 would move. ($1C stays set: that is what
       sends disk reads to host_read.) */
    wr16(cpu.a[5] + V(0x451C), 0);
}
