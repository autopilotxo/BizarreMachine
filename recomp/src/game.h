#ifndef GAME_H
#define GAME_H
#include <stdint.h>
#include <SDL.h>
/* Entry points the translated game code will provide. For now: a platform test screen. */
void game_init(void);
void game_frame(uint32_t frame);      /* one 50 Hz tick: what timer_int_50hz + main_loop do */
void game_render(void);               /* draw into g_fb */
void game_key(SDL_Keycode k);
#endif
