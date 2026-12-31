#include "video.h"
#include "config.h"
#include <string.h>
#include <stdio.h>

uint32_t g_fb[CD32_FB_W * CD32_FB_H];
static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;

/* visible part of the framebuffer (row 0 = PAL line $24): the game draws into a 320x200 window
   starting at PAL line $38; tall_view = 2 shows 240 lines (the chipset picks the top row per frame) */
extern int g_view_top;
static int vis_top(void) { return g_config.crop ? g_view_top : 0; }
extern int g_wide;
static int vis_w(void) { return g_wide ? 426 : 320; }   /* wide: 426 of the 432 columns */
static int vis_x(void) { return g_wide ? 3 : 0; }
static int vis_h(void) { return g_config.crop ? (g_config.tall_view == 2 ? 240 : 200) : CD32_FB_H; }

/* width:height of the visible picture on screen.
   tv/4:3 = PAL pixel shape (a full 320x256 PAL frame fills a 4:3 TV), square = 1:1 pixels,
   stretch = fill 4:3 whatever is shown */
static double display_ratio(void) {
    if (g_wide) return 16.0 / 9.0;                                  /* 426 x 240, square pixels */
    if (strcmp(g_config.aspect, "stretch") == 0) return 4.0 / 3.0;
    if (strcmp(g_config.aspect, "16:9") == 0) return 16.0 / 9.0;    /* fill a widescreen (about 4% wider than tv) */
    double par = strcmp(g_config.aspect, "square") == 0 ? 1.0 : (4.0 / 3.0) / (320.0 / 256);
    return (double)vis_w() * par / vis_h();
}

static int parse_res(int *w, int *h) {
    return sscanf(g_config.resolution, "%dx%d", w, h) == 2 && *w >= 320 && *h >= 200;
}
static Uint32 fs_flags(void) {
    return g_config.fullscreen == 2 ? SDL_WINDOW_FULLSCREEN : g_config.fullscreen == 1 ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0;
}
static void make_texture(void) {             /* the filter is read when the texture is made */
    if (tex) SDL_DestroyTexture(tex);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, strcmp(g_config.filter, "linear") == 0 ? "1" : "0");
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, CD32_FB_W, CD32_FB_H);
}
static void set_exclusive_mode(void) {       /* the closest screen mode to [video] resolution */
    SDL_DisplayMode want = {0}, got;
    int w, h, d = SDL_GetWindowDisplayIndex(win);
    if (d < 0) d = 0;
    if (parse_res(&w, &h)) { want.w = w; want.h = h; }
    else SDL_GetDesktopDisplayMode(d, &want);
    want.refresh_rate = 0; want.format = 0;
    if (SDL_GetClosestDisplayMode(d, &want, &got)) SDL_SetWindowDisplayMode(win, &got);
}

int video_init(void) {
    double r = display_ratio();
    int k = g_config.scale, ww, wh;
    if (k <= 0) {                                  /* largest whole multiple that fits the desktop */
        SDL_Rect usable;
        k = 3;
        if (SDL_GetDisplayUsableBounds(0, &usable) == 0) {
            k = 1;
            while ((k + 1) * vis_h() <= usable.h * 0.9 && (int)((k + 1) * vis_h() * r) <= usable.w * 0.95) k++;
        }
    }
    if (!parse_res(&ww, &wh)) { ww = (int)(k * vis_h() * r + 0.5); wh = k * vis_h(); }
    win = SDL_CreateWindow("The Chaos Engine", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh,
                           SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI |
                           (g_config.fullscreen == 1 ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0));
    if (!win) { SDL_Log("window: %s", SDL_GetError()); return -1; }
    if (g_config.fullscreen == 2) { set_exclusive_mode(); SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN); }
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | (g_config.vsync ? SDL_RENDERER_PRESENTVSYNC : 0));
    if (!ren) ren = SDL_CreateRenderer(win, -1, 0);
    if (!ren) { SDL_Log("renderer: %s", SDL_GetError()); return -1; }
    make_texture();
    if (!tex) { SDL_Log("texture: %s", SDL_GetError()); return -1; }
    SDL_ShowCursor(g_config.fullscreen ? SDL_DISABLE : SDL_ENABLE);
    return 0;
}

/* the options screen: fullscreen mode, resolution and filter changed */
void video_apply(int display_changed) {
    if (!win) return;
    if (display_changed) {
        int w, h;
        SDL_SetWindowFullscreen(win, 0);
        if (g_config.fullscreen == 0 && parse_res(&w, &h)) {
            SDL_Rect usable;
            if (SDL_GetDisplayUsableBounds(SDL_GetWindowDisplayIndex(win), &usable) == 0 && (w > usable.w || h > usable.h)) {
                double f = (double)usable.w / w < (double)usable.h / h ? (double)usable.w / w : (double)usable.h / h;
                w = (int)(w * f); h = (int)(h * f);          /* bigger than the desktop: shrink, same shape */
            }
            SDL_SetWindowSize(win, w, h);
            SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        }
        if (g_config.fullscreen == 2) set_exclusive_mode();
        if (g_config.fullscreen) SDL_SetWindowFullscreen(win, fs_flags());
        SDL_ShowCursor(g_config.fullscreen ? SDL_DISABLE : SDL_ENABLE);
    }
    make_texture();
}

void video_desktop_size(int *w, int *h) {
    SDL_DisplayMode m;
    *w = *h = 0;
    if (SDL_GetDesktopDisplayMode(win ? SDL_GetWindowDisplayIndex(win) : 0, &m) == 0) { *w = m.w; *h = m.h; }
}

void video_shutdown(void) {
    if (tex) SDL_DestroyTexture(tex);
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
    tex = NULL; ren = NULL; win = NULL;
}

void video_present(void) {
    int ow, oh, oy = 0;
    SDL_GetRendererOutputSize(ren, &ow, &oh);
    if (oh > 0 && ow * 10 > oh * 159 && ow * 10 < oh * 161) {   /* 16:10: draw in a 16:9 band */
        int bh = ow * 9 / 16;
        oy = (oh - bh) / 2; oh = bh;
    }
    double r = display_ratio();
    int h = oh, w = (int)(h * r + 0.5);
    if (w > ow) { w = ow; h = (int)(w / r + 0.5); }
    if (g_config.integer_scaling && oh >= vis_h()) {
        int s = oh / vis_h();
        while (s > 1 && (int)(s * vis_h() * r + 0.5) > ow) s--;
        h = s * vis_h(); w = (int)(h * r + 0.5);
    }
    SDL_Rect dst = { (ow - w) / 2, oy + (oh - h) / 2, w, h };
    SDL_Rect src = { vis_x(), vis_top(), vis_w(), vis_h() };
    SDL_UpdateTexture(tex, NULL, g_fb, CD32_FB_W * 4);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, &src, &dst);
    SDL_RenderPresent(ren);
}

void video_toggle_fullscreen(void) {           /* Alt+Enter / F11: window <-> borderless */
    int fs = (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0;
    SDL_SetWindowFullscreen(win, fs ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    SDL_ShowCursor(fs ? SDL_ENABLE : SDL_DISABLE);
    g_config.fullscreen = !fs;
}
