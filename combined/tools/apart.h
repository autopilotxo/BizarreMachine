/* Mac build: in front of every file of a game. There is no way there to join a game into one object and hide its names, so
   the names get a prefix (src/names_N.h, written by the Linux build) and the variables sections of their own, which
   shell.c puts back to their first state before the game is started again. */
#if GAME == 1
#include "../src/names_1.h"
#pragma clang section bss="__DATA,__ce1_bss,zerofill" data="__DATA,__ce1_data"
#else
#include "../src/names_2.h"
#pragma clang section bss="__DATA,__ce2_bss,zerofill" data="__DATA,__ce2_data"
#endif
