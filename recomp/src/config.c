#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stddef.h>

Config g_config;

typedef enum { T_INT, T_STR } kind_t;
typedef struct { const char *section, *key; kind_t kind; size_t off, size; const char *def; const char *comment; int hidden; } field_t;
#define I(sec, k, def, cm) { sec, #k, T_INT, offsetof(Config, k), 0, def, cm, 0 }
#define S(sec, k, def, cm) { sec, #k, T_STR, offsetof(Config, k), sizeof(((Config *)0)->k), def, cm, 0 }
/* hidden: not written to chaos.ini (not set from the menus); still read if a line is there */
#define IH(sec, k, def) { sec, #k, T_INT, offsetof(Config, k), 0, def, NULL, 1 }
#define SH(sec, k, def) { sec, #k, T_STR, offsetof(Config, k), sizeof(((Config *)0)->k), def, NULL, 1 }
#include <stddef.h>

#ifdef __APPLE__                              /* MacBooks have no right Ctrl, and Ctrl + arrows belongs to macOS: Option */
#define KEY_FIRE1 "Right Alt"
#define KEY_FIRE2 "Left Alt"
#else
#define KEY_FIRE1 "Right Ctrl"
#define KEY_FIRE2 "Left Ctrl"
#endif
static const field_t fields[] = {
    I("video", fullscreen, "1", "0 = window, 1 = borderless fullscreen at the desktop's resolution, 2 = exclusive fullscreen at the resolution below (Alt+Enter / F11 toggles window / borderless)"),
    S("video", resolution, "", "window size, and the screen mode in exclusive fullscreen, e.g. 1920x1080; 16:10 sizes show the picture in a 16:9 band; empty = automatic"),
    IH("video", scale, "0"),
    I("video", integer_scaling, "1", "1 = whole-number scaling (sharp, even pixels; may leave a border)"),
    S("video", filter, "nearest", "nearest | linear (bilinear)"),
    IH("video", menu_fps, "25"),
    I("video", smooth, "1", "frame rate: 1 = 60 fps (smooth: in-between frames), 0 = 25 fps as the original"),
    IH("video", refresh, "60"),
    IH("video", tall_view, "2"),
    I("video", wide, "1", "1 = 16:9: the gameplay view is 426 x 240 (menus stay 4:3 in the middle); 0 = 4:3"),
    IH("video", hud_opacity, "100"),
    S("video", graphics, "cd32", "which version to play: cd32 = the CD32 game with its CD music | ocs = the original Amiga floppy version: its intro, menus, sprites, level graphics, palettes and Amiga music, with no CD audio (needs the extracted floppy files, chaos_ocs)"),
    S("video", hud, "cd32", "cd32 = the CD32 status bar over the bottom | dos = the PC version's HUD (corners, like the Mega Drive)"),
    SH("video", dos_data, ""),
    IH("video", crop, "1"),
    SH("video", aspect, "4:3"),
    IH("video", vsync, "1"),
    IH("audio", channels, "8"),
    IH("audio", frequency, "48000"),
    I("audio", master_volume, "100", "0..100"),
    I("audio", music_volume, "80", "music: CD audio tracks and the Amiga music"),
    I("audio", sfx_volume, "100", "sound effects"),
    SH("audio", ocs_data, ""),
    S("input", controls, "classic", "classic = the CD32 pad's buttons | modern = twin stick in gameplay: A B X Y (or the right stick) aim and fire in eight directions while the left stick moves, RB = special, Select = swap specials with the CPU, LB + up/down = cycle your special, LB + left/right = cycle the CPU's"),
    IH("input", swap_players, "0"),
    IH("input", deadzone, "8000"),
    S("input", pad_red, "a", "controls = classic: controller buttons (SDL names: a b x y back guide start leftstick rightstick leftshoulder rightshoulder lefttrigger righttrigger ...)"),
    S("input", pad_blue, "b", NULL),
    S("input", pad_yellow, "y", "yellow: cycles player 2's special (the CPU partner's, from player 1's pad)"),
    S("input", pad_green, "x", "green: cycles player 1's special"),
    S("input", pad_swap, "back", "swaps specials between player 1 and the CPU partner (the CD32 green + yellow combination is off; empty = none)"),
    S("input", pad_forward, "rightshoulder", NULL),
    S("input", pad_reverse, "leftshoulder", NULL),
    S("input", pad_play, "start", "pause (both layouts); triggers: lefttrigger righttrigger"),
    S("input", twin_up, "y", "controls = modern (twin stick): shoot up / down / left / right (two together for a diagonal)"),
    S("input", twin_down, "a", NULL),
    S("input", twin_left, "x", NULL),
    S("input", twin_right, "b", NULL),
    S("input", twin_special, "rightshoulder", "use player 1's special"),
    S("input", twin_modifier, "leftshoulder", "held: the d-pad changes specials (up/down player 1's, left/right the CPU partner's)"),
    S("input", twin_swap, "back", "swap specials between player 1 and the CPU partner"),
    SH("input", p1_up, "Up"),
    SH("input", p1_down, "Down"), SH("input", p1_left, "Left"), SH("input", p1_right, "Right"),
    SH("input", p1_red, KEY_FIRE1), SH("input", p1_blue, "Right Shift"),
    SH("input", p1_yellow, "/"), SH("input", p1_green, "."),
    SH("input", p1_forward, "PageDown"), SH("input", p1_reverse, "PageUp"), SH("input", p1_play, "Return"),
    SH("input", p2_up, "W"),
    SH("input", p2_down, "S"), SH("input", p2_left, "A"), SH("input", p2_right, "D"),
    SH("input", p2_red, KEY_FIRE2), SH("input", p2_blue, "Left Shift"),
    SH("input", p2_yellow, "Q"), SH("input", p2_green, "E"),
    SH("input", p2_forward, "R"), SH("input", p2_reverse, "F"), SH("input", p2_play, "Tab"),
    IH("game", cpu_speed, "4"),
    SH("game", data_dir, ""),
    SH("game", music_dir, "music"),
    SH("game", language, "english"),
};
#define NFIELDS (sizeof fields / sizeof fields[0])

static void set_field(Config *c, const field_t *f, const char *v) {
    char *p = (char *)c + f->off;
    if (f->kind == T_INT) *(int *)p = atoi(v);
    else { strncpy(p, v, f->size - 1); p[f->size - 1] = 0; }
}

void config_defaults(Config *c) {
    memset(c, 0, sizeof *c);
    for (size_t i = 0; i < NFIELDS; i++) set_field(c, &fields[i], fields[i].def);
}

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

#ifdef COMBINED                                  /* both games in one program: ../../combined/src/shell.c has the file */
int config_load(Config *c, const char *path) {
    (void)path;
    for (size_t i = 0; i < NFIELDS; i++) {
        const char *v = shell_ini_get(GAME, fields[i].section, fields[i].key);
        if (v) set_field(c, &fields[i], v);
    }
    return 0;
}
int config_save(const Config *c, const char *path) {
    (void)path; (void)trim;
    for (size_t i = 0; i < NFIELDS; i++) {
        const field_t *fd = &fields[i];
        const char *p = (const char *)c + fd->off; char num[16];
        if (fd->hidden) continue;
        if (fd->kind == T_INT) { snprintf(num, sizeof num, "%d", *(const int *)p); p = num; }
        shell_ini_set(GAME, fd->section, fd->key, p, fd->comment);
    }
    return shell_ini_write();
}
#else
int config_load(Config *c, const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[1024], section[64] = "";
    while (fgets(line, sizeof line, f)) {
        char *s = trim(line);
        if (!*s || *s == ';' || *s == '#') continue;
        if (*s == '[') {
            char *e = strchr(s, ']'); if (e) *e = 0;
            snprintf(section, sizeof section, "%s", trim(s + 1)); continue;
        }
        char *eq = strchr(s, '='); if (!eq) continue;
        *eq = 0;
        char *k = trim(s), *v = trim(eq + 1);
        for (size_t i = 0; i < NFIELDS; i++)
            if (!strcmp(fields[i].section, section) && !strcmp(fields[i].key, k)) set_field(c, &fields[i], v);
    }
    fclose(f);
    return 0;
}

int config_save(const Config *c, const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fprintf(f, "; The Chaos Engine (CD32 native port) settings\n");
    const char *sec = "";
    for (size_t i = 0; i < NFIELDS; i++) {
        const field_t *fd = &fields[i];
        if (fd->hidden) continue;
        if (strcmp(sec, fd->section)) { fprintf(f, "\n[%s]\n", fd->section); sec = fd->section; }
        if (fd->comment) fprintf(f, "; %s\n", fd->comment);
        const char *p = (const char *)c + fd->off;
        if (fd->kind == T_INT) fprintf(f, "%s = %d\n", fd->key, *(const int *)p);
        else fprintf(f, "%s = %s\n", fd->key, p);
    }
    fclose(f);
    return 0;
}
#endif
