#ifndef CONFIG_H
#define CONFIG_H
/* Settings kept in chaos.ini next to the executable (same idea as the Deluxe Galaga port). */
typedef struct {
    /* [video] */
    int fullscreen;          /* 0 window, 1 borderless (desktop) fullscreen, 2 exclusive fullscreen */
    char resolution[16];     /* WxH for the window and exclusive fullscreen; empty = automatic */
    int scale;               /* window scale; 0 = auto (largest integer that fits) */
    int integer_scaling;     /* 1 = only whole-number scaling in fullscreen */
    char filter[16];         /* nearest | linear */
    char aspect[16];         /* tv (= 4:3) | square | stretch */
    int crop;                /* 1 = show only the 320x200 game window */
    int refresh;             /* 50 (PAL CD32) or 60 (behave like an NTSC machine) */
    int tall_view;           /* 1 = 200-line playfield with the status bar drawn over it */
    int hud_opacity;         /* tall_view status bar opacity, 0..100 */
    char hud[8];             /* cd32 | dos */
    char dos_data[512];
    char graphics[8];        /* cd32 | ocs */
    char ocs_data[512];      /* extracted OCS/ECS floppy files (title.mod) for music = amiga */      /* folder of the DOS version (CHAOS.DAT) for hud = dos */
    int vsync;
    /* [audio] */
    int frequency;
    int master_volume, music_volume, sfx_volume;   /* 0..100 */
    /* [input] */
    int menu_fps;
    int smooth;
    int cpu_speed;
    int wide;
    int channels;
    char controls[12];       /* classic | modern */
    int swap_players;        /* 1 = first pad drives CD32 port 0 instead of port 1 */
    int deadzone;            /* analogue stick deadzone, 0..32767 */
    char pad_red[24], pad_blue[24], pad_yellow[24], pad_green[24], pad_swap[24];
    char pad_forward[24], pad_reverse[24], pad_play[24];
    char twin_up[24], twin_down[24], twin_left[24], twin_right[24], twin_special[24], twin_modifier[24], twin_swap[24];
    char p1_up[24], p1_down[24], p1_left[24], p1_right[24], p1_red[24], p1_blue[24],
         p1_yellow[24], p1_green[24], p1_forward[24], p1_reverse[24], p1_play[24];
    char p2_up[24], p2_down[24], p2_left[24], p2_right[24], p2_red[24], p2_blue[24],
         p2_yellow[24], p2_green[24], p2_forward[24], p2_reverse[24], p2_play[24];
    /* [game] */
    char data_dir[512];
    char music_dir[512];
    char language[16];       /* english | french | german | italian */
} Config;

extern Config g_config;
void config_defaults(Config *c);
int  config_load(Config *c, const char *path);   /* 0 ok, -1 missing (defaults kept) */
int  config_save(const Config *c, const char *path);
#endif
