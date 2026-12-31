/* The two programs: seven.bin of chaos2_aga (A1200) and of chaos2_ocs (A500). They are the same source built twice,
   so nearly every routine and variable of the one is in the other, a little further on. The port's own code
   names them by their place in the A1200 program: I(address in the program), V(variable, from A5). */
#ifndef PROGRAM_H
#define PROGRAM_H
#include "m68k.h"
#include "../gen_ocs/addrmap.h"         /* tools/addrmap.py: a500_address() for every I(..) in src/ */
#define IMG_BASE 0x00200000u
extern int g_a500;                      /* which one is running */
static inline u32 I(u32 a) { return IMG_BASE + (g_a500 ? a500_address(a) : a); }
static inline u32 V(u32 v) { return g_a500 ? v + (v >= 0x4550 ? 14 : v >= 0x40B0 ? 10 : v >= 0x774 ? 8 : 0) : v; }
static inline u32 img_size(void) { return g_a500 ? 0x346CCu : 0x34EF4u; }
#endif
