/* Cheats, set from the front end's CHEATS screen (ocsmenu.c):
   - start on any world and level (1-4 each)
   - full stats: the character at its top level, with health, skill and speed at its caps and a
     full set of specials and special power charges (given at the start of each level)
   - infinite health
   The last two are per player (P1, P2/CPU). They last for the session. */
#include "m68k.h"
#include "funcs.h"
#include <stdio.h>
#include <stdlib.h>

int g_cheat_world = 1, g_cheat_level = 1, g_cheat_stats[2], g_cheat_health[2];
static int stats_done_level = -1;             /* $E2C the full stats were last given for */

/* the front end's players menu was left for a new game: start on the picked level ($E2C, the
   level number, is read by the level title card and level_start; a password sets its own) */
void cheats_new_game(u32 a5) {
    wr16(a5 + 0xE2C, (u16)((g_cheat_world - 1) * 4 + (g_cheat_level - 1)));
    stats_done_level = -1;
}

static void call_routine(void (*f)(u32)) {    /* call a translated routine, all registers kept */
    u32 d[8], a[8];
    for (int i = 0; i < 8; i++) { d[i] = cpu.d[i]; a[i] = cpu.a[i]; }
    PUSH32(0x00011D90u);
    f(cpu.a[7]);
    for (int i = 0; i < 8; i++) { cpu.d[i] = d[i]; cpu.a[i] = a[i]; }
}

/* each game update (from interp50_frame, in play) */
void cheats_frame(void) {
    u32 a5 = cpu.a[5];
    static const u32 slot[2] = { 0x115E, 0x1186 }, rec[2] = { 0x48E0, 0x4957 }, chr[2] = { 0xE0E, 0xE10 };
    int lv = rd16(a5 + 0xE2C);
    if ((g_cheat_stats[0] || g_cheat_stats[1]) && lv != stats_done_level) {
        stats_done_level = lv;
        /* slot record: +$14 level bought, +$12 level reached (the shop sells up to it), stats
           recomputed from the level table by $CE2E: +$04 health, +$08 skill, +$0C speed, +$22
           specials; the player record holds the values in use: $48 health, $68 skill, $0E speed,
           $52 specials */
        for (int p = 0; p < 2; p++)
            if (g_cheat_stats[p] && rd16(a5 + chr[p])) { wr16(a5 + slot[p] + 0x14, 9); wr16(a5 + slot[p] + 0x12, 9); }
        call_routine(f_00CE2E);
        for (int p = 0; p < 2; p++) {
            u32 s = a5 + slot[p], r = a5 + rec[p];
            if (!g_cheat_stats[p] || !rd16(a5 + chr[p])) continue;
            /* past the top level's limits, up to the character's caps (+$06 health, +$0A skill,
               +$0E speed: the blue part of the shop's bars) */
            wr16(s + 0x04, rd16(s + 0x06)); wr16(s + 0x08, rd16(s + 0x0A)); wr16(s + 0x0C, rd16(s + 0x0E));
            wr16(r + 0x68, rd16(s + 0x08));
            wr16(r + 0x0E, rd16(s + 0x0C));
            wr16(r + 0x52, rd16(s + 0x22));
            wr8(r + 0x58, 6);                                   /* special power charges (shop max) */
            u8 h = rd8(r + 0x48);
            if (h != 0 && h != 0xFF) wr8(r + 0x48, rd8(s + 0x05));
        }
    }
    if (getenv("CHAOS_CHEATLOG")) { static int n; if (n++ % 50 == 0) for (int p = 0; p < 2; p++) { u32 s = a5 + slot[p], r = a5 + rec[p];
        fprintf(stderr, "cheat P%d charges %d id %d lvl %d/%d hp %d/%d skill %d/%d speed %d/%d spec %d/%d\n", p + 1, rd8(r + 0x58), rd16(a5 + ((rd8(r + 0x40) & 1) ? 0x1186 : 0x115E) + 0x18), rd16(s + 0x14), rd16(s + 0x12), rd8(r + 0x48), rd8(s + 5), rd16(r + 0x68), rd16(s + 8), rd16(r + 0xE), rd16(s + 0xC), rd16(r + 0x52), rd16(s + 0x22)); } }
    for (int p = 0; p < 2; p++) {
        if (!g_cheat_health[p]) continue;
        u32 r = a5 + rec[p];
        u8 h = rd8(r + 0x48), max = rd8(a5 + slot[p] + 0x05);
        if (h != 0 && h != 0xFF && h < max) wr8(r + 0x48, max);    /* alive: keep it full */
    }
}
