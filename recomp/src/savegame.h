#ifndef SAVEGAME_H
#define SAVEGAME_H
int  save_info(int two, int *world, int *level);   /* 0 = a save exists */
int  save_begin_load(int two);
void save_autosave(void);
void save_level_start(void);
u32  card_text_record(void);
void card_wait(void);
#endif
