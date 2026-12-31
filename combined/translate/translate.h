/* The game's 68k program -> C source (what tools/m68k2c.py of each port does, without Python). */
#ifndef TRANSLATE_H
#define TRANSLATE_H
#include <stddef.h>
/* `program`: the game's crunched program file; `map`: translate/maps/NAME.map; writes code_NN.c, funcs.h and
   dispatch_table.c into `outdir`. 0 = done; otherwise `err` says what is wrong. */
int translate(const unsigned char *program, size_t n, const char *map, const char *outdir, char *err, size_t errn);
#endif
