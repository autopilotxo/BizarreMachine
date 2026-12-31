/* Display constants shared by the chipset and the platform layer. */
#ifndef SCREEN_H
#define SCREEN_H
#include <stdint.h>

/* Display framebuffer (PAL lowres, overscan trimmed) */
#define SCREEN_FB_W         320
#define SCREEN_FB_H         290   /* PAL lines $16..$137 */
#define SCREEN_VIEW_H       268   /* lines shown: the split screen's 267 */
#define SCREEN_OUT_W        512   /* widest picture (scene.c) */
extern int g_view_top;            /* first of them (chipset.c) */

/* What the chipset noted while drawing the last frame, for scene.c: for each framebuffer row whether
   it shows the playfield, which row of its window that is, and the colours in force; and the sprites
   (0 = none) on their own. */
typedef struct { short on, vstart; short pal; } LineInfo;
extern LineInfo g_line[SCREEN_FB_H];
extern uint32_t g_linepal[16][256];
extern uint32_t g_sprites[SCREEN_FB_W * SCREEN_FB_H];

#endif
