#include "ui.h"
#include "uiart.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third_party/stb_truetype.h"
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "../third_party/stb_image.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

static SDL_Window *win; static SDL_Renderer *ren; static SDL_Texture *tex;
static Uint32 *px; static int W, H; static float S, X0, Y0;        /* canvas; scale and origin of the page */
static stbtt_fontinfo font[3]; static int ready;
static unsigned char *icon[2]; static int icon_w[2], icon_h[2];

static void init(void) {
    if (ready) return;
    ready = 1;
    stbtt_InitFont(&font[0], font_title, 0); stbtt_InitFont(&font[1], font_text, 0); stbtt_InitFont(&font[2], font_bold, 0);
    int c; icon[0] = stbi_load_from_memory(icon_game, sizeof icon_game, &icon_w[0], &icon_h[0], &c, 4); icon[1] = stbi_load_from_memory(icon_setup, sizeof icon_setup, &icon_w[1], &icon_h[1], &c, 4);
}
int ui_open(SDL_Window *w, SDL_Renderer *r) { init(); win = w; ren = r; W = H = 0; return 0; }
void ui_close(void) { if (tex) SDL_DestroyTexture(tex); tex = NULL; free(px); px = NULL; W = H = 0; }
void ui_begin(float width, float height, Uint32 bg) {
    int w, h; SDL_GetRendererOutputSize(ren, &w, &h); if (w < 16) w = 16; if (h < 16) h = 16;
    if (w != W || h != H) {
        W = w; H = h; free(px); px = malloc((size_t)W * (size_t)H * 4); if (tex) SDL_DestroyTexture(tex);
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0"); tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, W, H);
    }
    S = (float)W / width < (float)H / height ? (float)W / width : (float)H / height;
    X0 = ((float)W - width * S) / 2; Y0 = ((float)H - height * S) / 2;
    for (int i = 0; px && i < W * H; i++) px[i] = bg;
}
void ui_end(void) {
    if (px && tex) { SDL_UpdateTexture(tex, NULL, px, W * 4); SDL_RenderCopy(ren, tex, NULL, NULL); }
    SDL_RenderPresent(ren);
}
int ui_shot(const char *bmp) {
    SDL_Surface *s = px ? SDL_CreateRGBSurfaceWithFormatFrom(px, W, H, 32, W * 4, SDL_PIXELFORMAT_ARGB8888) : NULL;
    if (!s) return -1;
    int r = SDL_SaveBMP(s, bmp); SDL_FreeSurface(s); return r;
}
static void blend(int x, int y, Uint32 c, float a) {
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0) return;
    a *= (float)(c >> 24) / 255; if (a > 1) a = 1;
    Uint32 *d = &px[y * W + x], o = *d, v = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) { float p = (float)(o >> s & 255), q = (float)(c >> s & 255); v |= (Uint32)(p + (q - p) * a + 0.5f) << s; }
    *d = v;
}
static float dist(float x, float y, float w, float h, float r) {    /* to the edge of a rounded box centred on 0, negative inside */
    float dx = fabsf(x) - w / 2 + r, dy = fabsf(y) - h / 2 + r, ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0, in = dx > dy ? dx : dy;
    return sqrtf(ox * ox + oy * oy) + (in < 0 ? in : 0) - r;
}
static void shape(float x, float y, float w, float h, float r, float line, Uint32 c) {
    if (!px) return;
    x = X0 + x * S; y = Y0 + y * S; w *= S; h *= S; r *= S; line *= S; if (r > w / 2) r = w / 2; if (r > h / 2) r = h / 2;
    float cx = x + w / 2, cy = y + h / 2;
    for (int j = (int)floorf(y) - 1; j <= (int)(y + h) + 1; j++) for (int i = (int)floorf(x) - 1; i <= (int)(x + w) + 1; i++) {
        float d = dist((float)i + 0.5f - cx, (float)j + 0.5f - cy, w, h, r), a = 0.5f - d;
        if (line > 0) { float b = d + line + 0.5f; if (b < a) a = b; }
        if (a > 0) blend(i, j, c, a > 1 ? 1 : a);
    }
}
void ui_box(float x, float y, float w, float h, float r, Uint32 c) { shape(x, y, w, h, r, 0, c); }
void ui_frame(float x, float y, float w, float h, float r, float line, Uint32 c) { shape(x, y, w, h, r, line, c); }

static int next_char(const char **s) {                              /* UTF-8 */
    const unsigned char *p = (const unsigned char *)*s; int c = *p++;
    if (c >= 0xC0) { int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1; c &= 0x3F >> n; while (n-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3F); }
    *s = (const char *)p; return c;
}
float ui_width(int f, float size, const char *s) {
    init();
    float k = stbtt_ScaleForMappingEmToPixels(&font[f], size), w = 0; int prev = 0;
    while (*s) { int c = next_char(&s), a, l; stbtt_GetCodepointHMetrics(&font[f], c, &a, &l); if (prev) w += k * (float)stbtt_GetCodepointKernAdvance(&font[f], prev, c); w += k * (float)a; prev = c; }
    return w;
}
float ui_text(int f, float size, float x, float y, int align, Uint32 c, const char *s) {
    float w = ui_width(f, size, s); if (!px) return w;
    if (align == UI_CENTRE) x -= w / 2; else if (align == UI_RIGHT) x -= w;
    float k = stbtt_ScaleForMappingEmToPixels(&font[f], size * S), at = X0 + x * S, base = roundf(Y0 + y * S); int prev = 0;
    while (*s) {
        int ch = next_char(&s), a, l, x0, y0, x1, y1; stbtt_GetCodepointHMetrics(&font[f], ch, &a, &l);
        if (prev) at += k * (float)stbtt_GetCodepointKernAdvance(&font[f], prev, ch);
        prev = ch; float fx = at - floorf(at);
        stbtt_GetCodepointBitmapBoxSubpixel(&font[f], ch, k, k, fx, 0, &x0, &y0, &x1, &y1);
        int gw = x1 - x0, gh = y1 - y0;
        if (gw > 0 && gh > 0) {
            unsigned char *g = malloc((size_t)gw * (size_t)gh);
            if (g) {
                stbtt_MakeCodepointBitmapSubpixel(&font[f], g, gw, gh, gw, k, k, fx, 0, ch);
                for (int j = 0; j < gh; j++) for (int i = 0; i < gw; i++) if (g[j * gw + i]) blend((int)floorf(at) + x0 + i, (int)base + y0 + j, c, (float)g[j * gw + i] / 255);
                free(g);
            }
        }
        at += k * (float)a;
    }
    return w;
}
void ui_icon(int n, float x, float y, float size) {
    if (!px || !icon[n]) return;
    x = X0 + x * S; y = Y0 + y * S; size *= S; int d = (int)(size + 0.5f); float step = (float)icon_w[n] / size;
    for (int j = 0; j < d; j++) for (int i = 0; i < d; i++) {       /* average of the pixels it covers */
        int u0 = (int)((float)i * step), u1 = (int)((float)(i + 1) * step), v0 = (int)((float)j * step), v1 = (int)((float)(j + 1) * step); if (u1 <= u0) u1 = u0 + 1; if (v1 <= v0) v1 = v0 + 1;
        unsigned r = 0, g = 0, b = 0, a = 0, m = 0;
        for (int v = v0; v < v1 && v < icon_h[n]; v++) for (int u = u0; u < u1 && u < icon_w[n]; u++) { const unsigned char *q = icon[n] + 4 * (v * icon_w[n] + u); r += q[0] * q[3]; g += q[1] * q[3]; b += q[2] * q[3]; a += q[3]; m++; }
        if (a) blend((int)x + i, (int)y + j, 0xFF000000u | (r / a) << 16 | (g / a) << 8 | (b / a), (float)a / (float)m / 255);
    }
}
void ui_panel(float x, float y, float w, float h) {
    ui_box(x, y, w, h, 14, UI_BRASS); ui_frame(x, y, w, h, 14, 2, UI_EDGE); ui_box(x + 9, y + 9, w - 18, h - 18, 8, UI_DARK); ui_frame(x + 9, y + 9, w - 18, h - 18, 8, 1.2f, 0xFF4A1C06u);
    for (int i = 0; i < 4; i++) { float a = i & 1 ? x + w - 10.5f : x + 5.5f, b = i & 2 ? y + h - 10.5f : y + 5.5f; ui_box(a, b, 5, 5, 2.5f, 0xFF33131Bu); ui_box(a + 0.4f, b + 0.4f, 2, 2, 1, UI_GOLD); }
}
void ui_lamp(float x, float y, int lit) {                           /* centre */
    if (lit) ui_box(x - 13, y - 13, 26, 26, 13, lit == 1 ? 0x3022D42Au : 0x30F3B43Bu);
    ui_box(x - 9, y - 9, 18, 18, 9, 0xFF5B1700u); ui_frame(x - 9, y - 9, 18, 18, 9, 1.6f, UI_EDGE);
    ui_box(x - 6, y - 6, 12, 12, 6, lit == 1 ? 0xFF00B300u : lit ? 0xFFE59A1Au : 0xFF000000u);
    ui_box(x - 3.4f, y - 3.8f, 3, 3, 1.5f, lit == 1 ? 0xFFF3F3A3u : lit ? 0xFFFFF1C4u : 0xFF93BFB7u);
}
void ui_bar(float x, float y, float w, float h, double part) {
    if (part < 0) part = 0;
    if (part > 1) part = 1;
    ui_box(x, y, w, h, h / 2, 0xFF000000u); if (part > 0) { float f = (float)part * w; ui_box(x, y, f < h ? h : f, h, h / 2, UI_LIT); }
    ui_frame(x, y, w, h, h / 2, 1.5f, UI_EDGE);
}
void ui_window_icon(SDL_Window *w, int n) {
    init(); if (!icon[n]) return;
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(icon[n], icon_w[n], icon_h[n], 32, icon_w[n] * 4, SDL_PIXELFORMAT_RGBA32);
    if (s) { SDL_SetWindowIcon(w, s); SDL_FreeSurface(s); }
}
void ui_mouse(int wx, int wy, float *x, float *y) {
    int w, h; SDL_GetWindowSize(win, &w, &h); float k = w ? (float)W / (float)w : 1;
    *x = S > 0 ? ((float)wx * k - X0) / S : 0; *y = S > 0 ? ((float)wy * k - Y0) / S : 0; (void)h;
}
