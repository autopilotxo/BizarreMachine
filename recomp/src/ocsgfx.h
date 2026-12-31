#ifndef OCSGFX_H
#define OCSGFX_H
#include <stddef.h>
/* graphics = ocs: floppy (OCS/ECS) sprites, level graphics and palettes. See ocsgfx.c */
extern int g_ocs_graphics;
extern int g_ocs_intro;
int  ocsgfx_init(const char *ocs_dir);                      /* 0 = floppy files found */
void ocsgfx_read_bases(const unsigned char *image, unsigned image_len);  /* CD32 program image */
void ocsgfx_set_world_palette(int world, const int *pal16);
unsigned char *ocsgfx_load(const char *name, size_t *n);   /* NULL = use the CD32 file */
void ocsgfx_palette(unsigned *palette);                    /* in-game playfield palette */
#endif
