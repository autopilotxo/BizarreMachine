#ifndef CONFIG_H
#define CONFIG_H
/* Settings kept in chaos2.ini next to the executable. */
typedef struct {
    /* [video] */
    int fullscreen;          /* 0 window, 1 borderless (desktop) fullscreen, 2 exclusive fullscreen */
    char resolution[16];     /* WxH for the window and exclusive fullscreen; empty = automatic */
    int scale;               /* window scale; 0 = auto (largest integer that fits) */
    int integer_scaling;     /* 1 = only whole-number scaling */
    char filter[16];         /* nearest | linear */
    char aspect[16];         /* tv | square */
    int vsync;
    int smooth;              /* in-between frames (scene.c) */
    int wide;                /* 16:9 levels */
    char split[16];          /* horizontal | vertical */
    /* [audio] */
    int frequency;
    int master_volume, music_volume, sfx_volume;   /* 0..100 */
    int channels;            /* 4 = as the Amiga, 8 = sound effects on their own channels */
    int stereo;              /* 0..100: left/right separation */
    /* [input] */
    int swap_players;
    char controls[16];       /* classic | modern (twin stick) */
    char twin_up[48], twin_down[48], twin_left[48], twin_right[48], twin_fire[48], twin_special[48], twin_cycle[48];
    int deadzone;            /* analogue stick deadzone, 0..32767 */
    char pad_fire[48], pad_special[48], pad_cycle[48], pad_pause[48], pad_menu[48];
    char p1_up[24], p1_down[24], p1_left[24], p1_right[24], p1_fire[24], p1_special[24], p1_cycle[24];
    char p2_up[24], p2_down[24], p2_left[24], p2_right[24], p2_fire[24], p2_special[24], p2_cycle[24];
    /* [game] */
    int lines;               /* 240 | 268 */
    char game_mode[16];      /* a1200 | a500 */
    int cpu_speed;           /* 1 = A1200, up to 8 times faster */
    int skip_intro;
    char data_dir[512];
} Config;

extern Config g_config;
void config_defaults(Config *c);
int  config_load(Config *c, const char *path);   /* 0 ok, -1 missing (defaults kept) */
int  config_save(const Config *c, const char *path);
#endif
