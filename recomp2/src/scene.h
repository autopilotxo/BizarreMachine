/* Native redraw of the levels' playfields (scene.c): smooth in-between frames and the wide view. */
#ifndef SCENE_H
#define SCENE_H
#include <stdint.h>
#include "screen.h"
void scene_capture(void);                 /* hook: the game is about to draw its objects ($208C) */
void scene_reset(void);
void scene_check(void);                   /* tests: compares with the emulated picture (CHAOS_SCENECHECK) */
int  scene_live(void);                    /* a level is on screen and can be redrawn */
/* The picture at `vt` (emulated frames, with a fraction) as g_out: g_out_w x g_out_h. */
void scene_compose(double vt);
extern uint32_t g_out[SCREEN_OUT_W * SCREEN_VIEW_H];
extern int g_out_w, g_out_h;
extern int g_vsplit;                       /* [video] split = vertical */
#endif
