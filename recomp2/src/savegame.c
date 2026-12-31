/* Saved games: chaos2_1p.dat (one player & CPU) and chaos2_2p.dat (two players), next to chaos2.ini.
   The game is saved by itself after each completed level, when the next one is about to start; loading
   starts that level again with everything as it was at that moment.

   Between levels the game keeps the characters in four records of 68 bytes ($2F8A2: speed, health and its
   maximum, level, lives, score, weapon and so on; both players and the computer player play one of them) and
   rebuilds the players from them ($227D8). With those, who plays whom, and where the game has got to, the
   level starts exactly as it would have. */
#include "runtime.h"
#include "program.h"
#include "savegame.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static const struct { u32 off; u16 len, image; } regions[] = {
    { 0x2F858, 14, 1 },     /* the characters chosen */
    { 0x2F8A2, 272, 2 },    /* the four characters' records */
    { 0x4150, 4, 0 },       /* level (0-19), world */
    { 0x41E6, 4, 0 },       /* the players' experience levels */
    { 0x4202, 64, 0 },      /* two players: the list of levels */
    { 0x423E, 2, 0 },       /*   and the place in it */
    { 0x40DE, 4, 0 },       /*   levels left in this world, levels for each world */
    { 0x41B0, 1, 0 },       /* two players? */
    { 0x76B, 2, 0 },        /* single view? */
    { 0x40B0, 4, 0 },       /* score for the next extra life */
    { 0x41B4, 2, 0 }, { 0x4250, 2, 0 },   /* the computer player's fire rate, as adjusted */
    { 0x41B1, 1, 0 }, { 0x40AC, 1, 0 }, { 0x41BA, 28, 0 },    /* the last password, offered by ENTER PASSWORD */
    { 0x30A6, 2, 0 },       /* how the last level ended */
};
#define NREG (sizeof regions / sizeof regions[0])
#define SAVE_MAGIC "CHAOS2S1"
#define CARRY I(0xE28C)       /* set: two longs at ($2F34) go to the players' $11E ($2CB8, $2CD6) */

typedef struct { u8 magic[8], level, two, carry, pad, thresholds[8], data[488], sum[4]; } SaveFile;   /* 512 bytes */
static SaveFile pending;
static int loading, level_done;

extern void platform_save_path(char *buf, size_t n, int two);

static u32 checksum(const SaveFile *s) {
    const u8 *p = (const u8 *)s; u32 h = 2166136261u;
    for (size_t i = 0; i < offsetof(SaveFile, sum); i++) h = (h ^ p[i]) * 16777619u;
    return h;
}
static int read_save(int two, SaveFile *s) {
    char path[1200];
    platform_save_path(path, sizeof path, two);
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    size_t n = fread(s, 1, sizeof *s, f);
    fclose(f);
    if (n != sizeof *s || memcmp(s->magic, SAVE_MAGIC, 8) || s->level > 19 || s->two != two) return -1;
    u32 h = checksum(s);
    return s->sum[0] == (u8)(h >> 24) && s->sum[1] == (u8)(h >> 16) && s->sum[2] == (u8)(h >> 8) && s->sum[3] == (u8)h ? 0 : -1;
}

int save_info(int two, int *world, int *level) {
    SaveFile s;
    if (read_save(two, &s)) return -1;
    *world = s.level / 5 + 1; *level = s.level % 5 + 1;
    return 0;
}

static u32 where(size_t i) { return regions[i].image == 1 ? I(0x2F858) : regions[i].image == 2 ? I(0x2F8A2) : cpu.a[5] + V(regions[i].off); }

static void autosave(void) {
    u32 a5 = cpu.a[5]; SaveFile s;
    memset(&s, 0, sizeof s);
    memcpy(s.magic, SAVE_MAGIC, 8);
    s.level = (u8)rd16(a5 + V(0x4150)); s.two = rd8(a5 + V(0x41B0)) != 0; s.carry = rd16(CARRY) != 0;
    for (u32 i = 0; i < 8; i++) s.thresholds[i] = rd8(rd32(a5 + V(0x2F34)) + i);
    u8 *p = s.data;
    for (size_t i = 0; i < NREG; i++) for (u32 k = 0; k < regions[i].len; k++) *p++ = rd8(where(i) + k);
    u32 h = checksum(&s);
    s.sum[0] = (u8)(h >> 24); s.sum[1] = (u8)(h >> 16); s.sum[2] = (u8)(h >> 8); s.sum[3] = (u8)h;
    char path[1200];
    platform_save_path(path, sizeof path, s.two);
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "can't write %s\n", path); return; }
    size_t n = fwrite(&s, 1, sizeof s, f);
    if (fclose(f) || n != sizeof s) fprintf(stderr, "can't write %s\n", path);
    else printf("[%lu] saved %s (world %d level %d)\n", g_frame, path, s.level / 5 + 1, s.level % 5 + 1);
}

/* The menu goes the way of ENTER PASSWORD, and the password's checks answer that all is well: no character
   selection, and the new game goes straight to its level. There (save_level_start) the state is put back. */
int save_begin_load(int two) {
    if (read_save(two, &pending)) return -1;
    loading = 1;
    return 0;
}
int save_loading(void) { return loading; }

/* $16FE: a level has ended and the game goes on. $4156 = 0: the same level once more */
void save_level_done(void) { level_done = rd16(cpu.a[5] + V(0x4156)) != 0; }

/* $172A: the level in $4150 is about to start */
void save_level_start(void) {
    u32 a5 = cpu.a[5];
    if (loading) {
        const u8 *p = pending.data;
        for (size_t i = 0; i < NREG; i++) for (u32 k = 0; k < regions[i].len; k++) wr8(where(i) + k, *p++);
        for (u32 i = 0; i < 8; i++) wr8(rd32(a5 + V(0x2F34)) + i, pending.thresholds[i]);
        wr16(CARRY, pending.carry);
        wr16(a5 + V(0x41C6), 0);                /* (no password to look at after all) */
        printf("[%lu] loaded world %d level %d\n", g_frame, pending.level / 5 + 1, pending.level % 5 + 1);
        loading = 0;
    } else if (level_done) autosave();
    level_done = 0;
}
