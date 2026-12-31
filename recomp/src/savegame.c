/* Saved games, in place of passwords (one file for one player & CPU, one for two players, next to
   chaos.ini). The game is saved after each completed level, once the shop is left and before the
   next level starts; loading starts that level again with the characters, stats, lives, score,
   money and equipment they had when it began.
   Also here: the level title card waits for a button ("PRESS BUTTON") before the level starts. */
#include "m68k.h"
#include "funcs.h"
#include "savegame.h"
#include <stdio.h>
#include <string.h>

/* game variables kept in a save (a5 offsets) */
static const struct { u16 off, len; } regions[] = {
    { 0x0048, 0x0C },     /* scores (2 longs), lives (2 words) */
    { 0x0E0A, 0x04 },     /* money */
    { 0x0E0E, 0x04 },     /* characters */
    { 0x0E2A, 0x04 },     /* entry point, level number */
    { 0x115E, 0x50 },     /* the two slot records: money, levels, stats, specials, equipment */
    { 0x1224, 0x02 },     /* player 2's control type */
    { 0x48E0, 0xEE },     /* the two player records: health, power, specials, skill, speed */
};
#define NREG (sizeof regions / sizeof regions[0])
#define SAVE_MAGIC "CHAOSSV1"

typedef struct { char magic[8]; u16 level, chr1, chr2, pad; u8 data[0x200]; } SaveFile;

static SaveFile pending;
static int pending_load;

extern void platform_save_path(char *buf, size_t n, int two);
static int two_players(u32 a5) { return rd16(a5 + 0x4957 + 0x2E) == 1; }

static int read_save(int two, SaveFile *s) {
    char path[1200];
    platform_save_path(path, sizeof path, two);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t n = fread(s, 1, sizeof *s, f);
    fclose(f);
    return n == sizeof *s && !memcmp(s->magic, SAVE_MAGIC, 8) ? 0 : -1;
}

int save_info(int two, int *world, int *level) {
    SaveFile s;
    if (read_save(two, &s)) return -1;
    *world = s.level / 4 + 1; *level = s.level % 4 + 1;
    return 0;
}

/* $207A: the next level is about to start (after the bonus screen and the shop) */
void save_autosave(void) {
    u32 a5 = cpu.a[5];
    SaveFile s;
    memset(&s, 0, sizeof s);
    memcpy(s.magic, SAVE_MAGIC, 8);
    s.level = rd16(a5 + 0xE2C); s.chr1 = rd16(a5 + 0xE0E); s.chr2 = rd16(a5 + 0xE10);
    u8 *p = s.data;
    for (size_t i = 0; i < NREG; i++)
        for (int k = 0; k < regions[i].len; k++) *p++ = rd8(a5 + regions[i].off + (u32)k);
    char path[1200];
    platform_save_path(path, sizeof path, two_players(a5));
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(&s, 1, sizeof s, f); fclose(f); printf("saved %s (level %d-%d)\n", path, s.level / 4 + 1, s.level % 4 + 1); }
}

/* the front end chose LOAD SAVED GAME: characters set up now, the rest at level_start */
int save_begin_load(int two) {
    u32 a5 = cpu.a[5];
    if (read_save(two, &pending)) return -1;
    wr16(a5 + 0xE0E, pending.chr1); wr16(a5 + 0xE10, pending.chr2);
    wr16(a5 + 0xE2C, pending.level);
    pending_load = 1;
    return 0;
}

/* $19CA: level_start, before the level number is read */
void save_level_start(void) {
    if (!pending_load) return;
    pending_load = 0;
    u32 a5 = cpu.a[5];
    const u8 *p = pending.data;
    for (size_t i = 0; i < NREG; i++)
        for (int k = 0; k < regions[i].len; k++, p++) {
            u32 at = regions[i].off + (u32)k;
            if (at >= 0x48E0 && at < 0x48E0 + 0xEE) {         /* player records: keep the pointers */
                int f = (int)((at - 0x48E0) % 0x77);           /* set up for this session ($129B6) */
                if ((f >= 0x22 && f < 0x2E) || (f >= 0x54 && f < 0x58) || (f >= 0x62 && f < 0x66)) continue;
            }
            wr8(a5 + at, *p);
        }
    wr16(a5 + 0x760, 0xFFFF);                     /* the level is loaded afresh */
}

/* ---- level title card ---- */
static int card_up;
#define CARD_TEXT 0x317000u                     /* spare RAM */

/* $F63C: the card's "LOADING" line (y, x in bytes, text) */
u32 card_text_record(void) {
    static const char txt[] = "PRESS BUTTON";
    wr8(CARD_TEXT, 0xB2); wr8(CARD_TEXT + 1, (u8)((40 - (int)strlen(txt)) / 2));
    for (int i = 0; txt[i]; i++) wr8(CARD_TEXT + 2 + (u32)i, (u8)txt[i]);
    wr8(CARD_TEXT + 2 + strlen(txt), 0);
    card_up = 1;
    return CARD_TEXT;
}

static int call(void (*f)(u32)) {
    u32 d[8], a[8], sp = cpu.a[7];
    memcpy(d, cpu.d, sizeof d); memcpy(a, cpu.a, sizeof a);
    PUSH32(0x00011D90u);
    f(cpu.a[7]);
    int unwound = cpu.a[7] != sp;
    memcpy(cpu.d, d, sizeof d); memcpy(cpu.a, a, sizeof a);
    return unwound;
}

/* $5FF2: a fade-out starts; the first one after the card waits for a button */
void card_wait(void) {
    if (!card_up) return;
    card_up = 0;
    u32 a5 = cpu.a[5];
    int released = 0;
    for (int n = 0; n < 100000; n++) {
        if (call(f_00047E) || call(f_016FFA)) return;      /* cd32_poll, next frame */
        if (rd16(a5 + 0xA58)) continue;                     /* still fading in */
        u8 k = rd8(a5 + 0x712);
        if (!(k & 0x80)) released = 1;
        else if (released) break;
    }
}
