#ifndef VIDEO_H
#define VIDEO_H
#include <stdint.h>
#include <SDL.h>
#include "cd32.h"
/* 320x256 ARGB framebuffer presented with aspect correction and (optionally) whole-number scaling.
   The chipset renderer (bitplanes, sprites, copper) will write into g_fb. */
extern uint32_t g_fb[CD32_FB_W * CD32_FB_H];
int  video_init(void);
void video_shutdown(void);
void video_present(void);
void video_toggle_fullscreen(void);
void video_apply(int display_changed);
void video_desktop_size(int *w, int *h);   /* after the options screen changed [video] settings */
#endif
