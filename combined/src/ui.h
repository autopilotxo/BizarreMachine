/* Drawing for the setup program and the building screen: shapes and text with smooth edges, in units that scale with the window */
#ifndef UI_H
#define UI_H
#include <SDL.h>
enum { UI_TITLE, UI_TEXT, UI_BOLD };                /* fonts */
enum { UI_LEFT, UI_CENTRE, UI_RIGHT };
#define UI_GREEN  0xFF00392Bu                       /* the colours of the games' own panels */
#define UI_DARK   0xFF062A22u
#define UI_BRASS  0xFF9B3F00u
#define UI_EDGE   0xFFDF7F00u
#define UI_GOLD   0xFFF3C95Bu
#define UI_PALE   0xFFE9E4D4u
#define UI_DIM    0xFF8FA89Eu
#define UI_LIT    0xFF22D42Au
#define UI_RED    0xFFFF8A6Bu
int   ui_open(SDL_Window *w, SDL_Renderer *r);
void  ui_close(void);
void  ui_begin(float width, float height, Uint32 background);      /* the page, centred in the window */
void  ui_end(void);
void  ui_box(float x, float y, float w, float h, float radius, Uint32 colour);
void  ui_frame(float x, float y, float w, float h, float radius, float line, Uint32 colour);
float ui_width(int font, float size, const char *s);
float ui_text(int font, float size, float x, float y, int align, Uint32 colour, const char *s);     /* y: the baseline; returns the width */
void  ui_icon(int setup, float x, float y, float size);
void  ui_panel(float x, float y, float w, float h);                /* a riveted plate */
void  ui_lamp(float x, float y, int lit);                          /* 0 off, 1 green, 2 amber */
void  ui_bar(float x, float y, float w, float h, double part);
void  ui_window_icon(SDL_Window *w, int setup);
void  ui_mouse(int wx, int wy, float *x, float *y);                /* window position -> page position */
int   ui_shot(const char *bmp);                                    /* (tests) */
#endif
