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
/* hidden: not written to chaos2.ini (not set from the menus); still read if a line is there */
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
    S("video", resolution, "", "window size, and the screen mode in exclusive fullscreen, e.g. 1920x1080; empty = automatic"),
    IH("video", scale, "0"),
    I("video", integer_scaling, "1", "1 = whole-number scaling (sharp, even pixels; may leave a border)"),
    I("video", smooth, "1", "1 = smooth: in-between frames at the screen's own rate (60 fps on a 60 Hz screen), 0 = 25 fps as the original"),
    I("video", wide, "1", "1 = 16:9: the levels show more to the left and right (menus stay 4:3 in the middle), 0 = 4:3 as the original"),
    I("video", lines, "240", "240 = the picture is 240 lines high with square pixels (426 x 240, or 320 x 240 with wide = 0), so it fills a 720p, 1440p or 4K screen exactly | 268 = the original's height, 14 more lines for each player's view (split = vertical is always 240)"),
    S("video", split, "horizontal", "horizontal = the players' views one above the other, as the original | vertical = side by side (always 16:9: wide has no effect)"),
    S("video", filter, "nearest", "nearest | linear (bilinear)"),
    S("video", aspect, "tv", "with lines = 268: tv = the Amiga's PAL pixel shape on a 4:3 screen | square = square pixels"),
    IH("video", vsync, "1"),
    IH("audio", frequency, "48000"),
    I("audio", master_volume, "100", "0..100"),
    I("audio", music_volume, "80", NULL),
    I("audio", sfx_volume, "100", "sound effects (separate from the music with channels = 8)"),
    I("audio", channels, "8", "8 = sound effects have their own channels, so they no longer cut out parts of the music | 4 = music and effects share four channels, as on the Amiga"),
    I("audio", stereo, "70", "stereo width, 0..100: 100 = the Amiga's hard left/right, 0 = mono"),
    S("input", controls, "classic", "classic = the joystick's way: fire shoots where you face | modern = twin stick in the levels: A B X Y or the right stick aim and fire in eight directions while the left stick moves"),
    S("input", twin_up, "y", "controls = modern: shoot up / down / left / right (two together for a diagonal)"),
    S("input", twin_down, "a", NULL), S("input", twin_left, "x", NULL), S("input", twin_right, "b", NULL),
    S("input", twin_fire, "righttrigger", "controls = modern: plain fire, where you face"),
    S("input", twin_special, "rightshoulder", "controls = modern: use the selected special"),
    S("input", twin_cycle, "leftshoulder", "controls = modern: select the next special"),
    S("input", pad_fire, "a", "controller buttons (SDL names: a b x y back guide start leftstick rightstick leftshoulder rightshoulder lefttrigger righttrigger); several can be given, separated by commas"),
    S("input", pad_special, "b,rightshoulder", "use the selected special (the Amiga's Alt keys; holding fire still works too)"),
    S("input", pad_cycle, "x,leftshoulder", "select the next special (the Amiga's Shift keys)"),
    S("input", pad_pause, "start", "the pause menu"),
    SH("input", pad_menu, "back"),
    I("input", deadzone, "10000", "analogue stick dead zone, 0..32767"),
    I("input", swap_players, "0", "1 = the first controller is player 2"),
    S("input", p1_up, "Up", "keyboard, player 1 (SDL key names)"),
    S("input", p1_down, "Down", NULL), S("input", p1_left, "Left", NULL), S("input", p1_right, "Right", NULL),
    S("input", p1_fire, KEY_FIRE1, NULL), S("input", p1_special, "Right Shift", NULL), S("input", p1_cycle, "/", NULL),
    S("input", p2_up, "W", "keyboard, player 2"),
    S("input", p2_down, "S", NULL), S("input", p2_left, "A", NULL), S("input", p2_right, "D", NULL),
    S("input", p2_fire, KEY_FIRE2, NULL), S("input", p2_special, "Left Shift", NULL), S("input", p2_cycle, "Tab", NULL),
    S("game", game_mode, "a1200", "a1200 | a500: which Amiga version to play (a500 needs the folder chaos2_ocs)"),
    I("game", cpu_speed, "4", "1 = an A1200 (the game slows down when busy, as it did) .. 8; 4 keeps the frame rate steady. Game speed is the same"),
    I("game", skip_intro, "0", "1 = go straight to the menu"),
    S("game", data_dir, "", "folder with the game files (seven.bin etc.); empty = find chaos2_aga next to the program"),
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
    fprintf(f, "; The Chaos Engine 2 (Amiga AGA, native port) settings\n");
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
