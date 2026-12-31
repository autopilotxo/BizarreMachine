/* Platform test screen, used until the translated game code replaces it.
   Shows both CD32 ports as the game will see them and lets you audition the CD tracks.
   Keys: - / = previous / next CD track, 0 stop, Esc quit, Alt+Enter or F11 fullscreen. */
#include "game.h"
#include "video.h"
#include "input.h"
#include "cdaudio.h"
#include "cd32.h"
#include <string.h>

static uint32_t port_word[2], frames;
static int sel_track = 2;

static void rect(int x, int y, int w, int h, uint32_t c) {
    for (int j = y; j < y + h; j++) if (j >= 0 && j < CD32_FB_H)
        for (int i = x; i < x + w; i++) if (i >= 0 && i < CD32_FB_W) g_fb[j * CD32_FB_W + i] = c;
}
static void frame_rect(int x, int y, int w, int h, uint32_t c) {
    rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c); rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c);
}
/* 3x5 digits */
static const uint16_t digits[10] = { 0x7B6F, 0x2492, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF };
static void digit(int x, int y, int d, int s, uint32_t c) {
    for (int r = 0; r < 5; r++) for (int k = 0; k < 3; k++)
        if (digits[d] >> (14 - (r * 3 + k)) & 1) rect(x + k * s, y + r * s, s, s, c);
}
static void number(int x, int y, unsigned v, int s, uint32_t c) {
    char buf[12]; int n = 0;
    do { buf[n++] = (char)(v % 10); v /= 10; } while (v);
    while (n--) { digit(x, y, buf[n], s, c); x += 4 * s; }
}

static void draw_pad(int x, int y, uint32_t w, int connected, int player) {
    const uint32_t off = 0xFF303848, frame = connected ? 0xFF60C060 : 0xFF707070;
    frame_rect(x, y, 140, 100, frame);
    number(x + 6, y + 6, (unsigned)player, 2, 0xFFE0E0E0);
    if (connected) rect(x + 124, y + 6, 10, 10, 0xFF60C060);           /* real controller attached */
    int cx = x + 34, cy = y + 56;                                         /* d-pad */
    rect(cx - 8, cy - 26, 16, 16, w & JPF_JOY_UP ? 0xFFFFFFFF : off);
    rect(cx - 8, cy + 10, 16, 16, w & JPF_JOY_DOWN ? 0xFFFFFFFF : off);
    rect(cx - 26, cy - 8, 16, 16, w & JPF_JOY_LEFT ? 0xFFFFFFFF : off);
    rect(cx + 10, cy - 8, 16, 16, w & JPF_JOY_RIGHT ? 0xFFFFFFFF : off);
    int bx = x + 104, by = y + 56;                                        /* CD32 button diamond */
    rect(bx - 8, by + 10, 16, 16, w & JPF_BUTTON_RED ? 0xFFFF3030 : 0xFF602020);
    rect(bx + 10, by - 8, 16, 16, w & JPF_BUTTON_BLUE ? 0xFF4070FF : 0xFF202860);
    rect(bx - 26, by - 8, 16, 16, w & JPF_BUTTON_GREEN ? 0xFF30E040 : 0xFF205020);
    rect(bx - 8, by - 26, 16, 16, w & JPF_BUTTON_YELLOW ? 0xFFFFE030 : 0xFF605020);
    rect(x + 10, y + 22, 40, 6, w & JPF_BUTTON_REVERSE ? 0xFFFFFFFF : off);  /* shoulders */
    rect(x + 90, y + 22, 40, 6, w & JPF_BUTTON_FORWARD ? 0xFFFFFFFF : off);
    rect(x + 62, y + 84, 16, 8, w & JPF_BUTTON_PLAY ? 0xFFFFFFFF : off);     /* play/pause */
}

void game_init(void) {}

void game_frame(uint32_t f) {
    frames = f;
    port_word[0] = input_read_port(0);
    port_word[1] = input_read_port(1);
}

void game_key(SDL_Keycode k) {
    if (k == SDLK_EQUALS || k == SDLK_MINUS) {
        int t = cdaudio_current() ? cdaudio_current() : sel_track;
        for (int tries = 0; tries < 16; tries++) {
            t += k == SDLK_EQUALS ? 1 : -1;
            if (t > 14) t = 2;
            if (t < 2) t = 14;
            if (cdaudio_track_exists(t)) break;
        }
        sel_track = t; cdaudio_play(t);
    } else if (k == SDLK_0) cdaudio_play(0);
}

void game_render(void) {
    for (int y = 0; y < CD32_FB_H; y++)                        /* dark gradient */
        rect(0, y, CD32_FB_W, 1, 0xFF000000 | (uint32_t)(10 + y / 12) << 16 | (uint32_t)(12 + y / 10) << 8 | (uint32_t)(20 + y / 6));
    rect((int)(frames % 50) * (CD32_FB_W / 50), 4, CD32_FB_W / 50, 4, 0xFFFFC040);   /* 50 Hz tick */
    number(8, 14, frames / 50, 2, 0xFFA0A0A0);                                        /* seconds */
    draw_pad(14, 40, port_word[1], input_pad_name(0) != NULL, 1);   /* player 1 = CD32 port 1 */
    draw_pad(166, 40, port_word[0], input_pad_name(1) != NULL, 2);  /* player 2 = CD32 port 0 */
    for (int t = 2; t <= 14; t++) {                                  /* CD tracks */
        int x = 14 + (t - 2) * 23, y = 170;
        uint32_t c = !cdaudio_track_exists(t) ? 0xFF402020 : t == cdaudio_current() ? 0xFFFFC040 : 0xFF405070;
        rect(x, y, 20, 20, c);
        number(x + (t < 10 ? 8 : 4), y + 5, (unsigned)t, 2 / 2, 0xFF000000);
    }
    if (cdaudio_current()) sel_track = cdaudio_current();
    frame_rect(13 + (sel_track - 2) * 23, 169, 22, 22, 0xFFFFFFFF);
}
