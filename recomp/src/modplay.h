#ifndef MODPLAY_H
#define MODPLAY_H
/* ProTracker MOD player (title.mod of the OCS/ECS floppy version). */
typedef struct ModPlayer ModPlayer;
ModPlayer *mod_load(const char *path, int rate);   /* NULL if missing or not a 4-channel MOD */
void mod_restart(ModPlayer *m);
void mod_mix(ModPlayer *m, float *out, int frames); /* adds stereo frames; loops forever */
void mod_free(ModPlayer *m);
#endif
