#ifndef VIDEO_H
#define VIDEO_H
#include <stdint.h>
#include <SDL.h>
#include "screen.h"
/* 320x256 ARGB framebuffer presented with aspect correction and (optionally) whole-number scaling.
   The chipset renderer (bitplanes, sprites, copper) will write into g_fb. */
extern uint32_t g_fb[SCREEN_FB_W * SCREEN_FB_H];
int  video_init(void);
void video_shutdown(void);
void video_present(void);
int  video_refresh(void);
void video_toggle_fullscreen(void);
void video_layout(void);
void video_apply(int display_changed);
void video_desktop_size(int *w, int *h);   /* after the options screen changed [video] settings */
#endif
