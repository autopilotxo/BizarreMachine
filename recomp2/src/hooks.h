/* C code inserted into the recompiled game by tools/patches.txt calls these. */
#ifndef HOOKS_H
#define HOOKS_H
void host_original_disk(void);              /* host.c */
extern int g_paula8;                          /* sound8.c: [audio] channels = 8 */
u32  sound8_fx_record(u32 voice);
int  sound8_voice(void);
void sound8_stop(void);
int  sound8_volume(void);
void scene_capture(void);                     /* scene.c */
int  twin_control(void);                      /* twinstick.c */
void twin_move(void);
void menu_names(void);
void menu_text(int sel);                      /* menu.c */
void menu_fire(void);
u32  menu_last(void);                         /* the menu's last row */
void menu_code(unsigned pressed);            /* newly pressed directions, once a frame */
int  menu_password(void);                     /* ENTER PASSWORD is on screen */
int  pause_menu(void);
void pause_overlay(void);
extern int g_pause, g_sound_hold;
void cheats_new_game(void);
void cheats_damage(void);
int  cheats_life(void);
void cheats_frame(void);
#include "savegame.h"
void platform_save_config(void);
void platform_restart(void);
void platform_quit(void);                     /* main.c: as closing the window */
#endif
