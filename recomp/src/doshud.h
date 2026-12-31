#ifndef DOSHUD_H
#define DOSHUD_H
#include <stdint.h>
/* DOS-style HUD drawn over the tall playfield (see doshud.c). */
extern int g_hud_style;                      /* 0 = CD32 status bar, 1 = DOS HUD */
int  doshud_init(const char *dos_dir, const char *base);   /* 0 = graphics loaded */
int  doshud_ready(void);
void doshud_draw(uint32_t *playfield_top, int lines, int alpha);   /* 320-pixel rows; lines = 200 or 240 */
void hud_note_a5(uint32_t a5);
#endif
