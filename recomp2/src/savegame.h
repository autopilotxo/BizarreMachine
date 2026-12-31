#ifndef SAVEGAME_H
#define SAVEGAME_H
int  save_info(int two, int *world, int *level);   /* 0 = a saved game exists */
int  save_begin_load(int two);                      /* LOAD SAVED GAME was chosen: 0 = ok */
int  save_loading(void);                            /* hook: on the way to the saved level */
void save_level_done(void);                         /* hook: $16FE */
void save_level_start(void);                        /* hook: $172A */
#endif
