/* [video] wide = 1: the 16:9 gameplay view (426 x 240). Most of it is constants in
   tools/tall_patches.txt (@wide) and the display in chipset.c; this rebuilds the game's tables of
   dirty-tile column masks for 29 columns.

   Sprites mark the map tiles they cover as dirty (sub_003E14): per sprite width a list of masks,
   one per tile column, with the covered columns' bits clear in a 21-bit field. The lists for
   widths 1-4 columns follow each other at $3F8A ($54 bytes each), and the pointer table
   dat_003E84 points at the list for the sprite's width; the next list (+$54) is used when the
   sprite isn't column-aligned. Here: 29-bit fields, $74 bytes a list, in spare RAM. */
#include "m68k.h"

int g_wide;

#define MASKS   0x00344000u
#define NCOL    29

void wide_init(void) {
    if (!g_wide) return;
    u32 field = (1u << NCOL) - 1;
    for (int w = 1; w <= 5; w++)
        for (int i = 0; i < NCOL; i++)
            wr32(MASKS + (u32)(w - 1) * NCOL * 4 + (u32)i * 4, field & ~(((1u << w) - 1) << i));
    for (int k = 0; k < 10; k++) {
        u32 a = 0x00013E84u + (u32)k * 4, p = rd32(a);
        if (p >= 0x13F8Au && p < 0x140DAu && (p - 0x13F8Au) % 0x54 == 0)
            wr32(a, MASKS + (p - 0x13F8Au) / 0x54 * NCOL * 4);
    }
}

/* The dirty-tile marking for a sprite ($3F48, $3F00) writes one long per tile row into a
   17-row table, with no check against the end of it. With the taller views sprites near
   the bottom reach rows 17+, and for the third buffer those writes land on $10EC-$10F4:
   the last drawn camera Y ($10F0) is changed and the playfield ring is then scrolled by
   the wrong amount, which leaves misplaced or mixed-up scenery until the next redraw.
   Clamp the row count to the table. Returns 1 when nothing is left to mark. */
int mask_clip(int kind)
{
    int row0 = (u16)cpu.d[3] >> 2;
    int fine = (rd16(cpu.a[5] + 0xB04) + (u16)cpu.d[7]) & 15;
    if (row0 >= 17) return 1;
    if (kind == 0) {
        int mis = fine != 0, total = (u16)cpu.d[4] + mis;
        if (row0 + total > 17) SETW(cpu.d[4], (u16)(17 - row0 - mis));
    } else {
        if (row0 + 1 + (fine >= (u16)cpu.d[4]) > 17) SETW(cpu.d[4], 0xFFFF);
    }
    return 0;
}
