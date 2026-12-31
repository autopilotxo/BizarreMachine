/* Glue between the recompiled game, the emulated Amiga and the SDL platform layer. */
#ifndef RUNTIME_H
#define RUNTIME_H
#include "m68k.h"
#include "program.h"

/* Memory map. The game is started the way its hard-disk loader starts it (entry $000000 with a1 ->
   a "SCHD" parameter block), on an A1200 with 2 MB chip and 2 MB fast RAM. */
#define HOST_BLOCK       0x00000100u   /* the "SCHD" parameter block */
#define BOOT_SP          0x00001000u   /* stack until the game sets its own */
#define CHIP_START       0x00001000u   /* chip RAM given to the game */
#define CHIP_END         0x00200000u
#define FAST_START       0x00200000u   /* fast RAM: the program image (IMG_BASE), its variables, stack */
#define FAST_END         0x00400000u
#define HOST_READ        0x00F10000u   /* the disk read callback the game calls (host.c) */
#define IRQ_RETURN_ADDR  0x00FFFFF0u
#define A5_VAR           I(0x11C6E)   /* the game keeps its A5 here */

#define CYCLES_PER_FRAME 283750u       /* 68EC020 at 14.19 MHz, PAL */
#define LINES_PER_FRAME  313
#define FRAME_HZ         50
#define g_ntsc 0

extern u64 total_cycles(void);
extern int g_trace;                     /* debug tracing level */
extern unsigned long g_frame;

/* runtime.c */
void runtime_init(void);
int  load_executable(void);             /* unpack seven.bin into memory at IMG_BASE with relocations */
void run_game(void);                    /* never returns while the game runs */
void call_irq_handler(u32 routine);
const char *symbol_for(u32 addr);
void fatal(const char *fmt, u32 v);
u32  game_a5(void);                     /* 0 before the game has set up its variables */

/* host.c: what the hard-disk loader provides */
int  host_init(void);                   /* builds the three disks from the extracted files; 0 = ok */
void host_setup_block(void);
void host_read(void);                   /* HOST_READ: a0 dest, d0 length, d1 disk (0-2), d2 offset - $1A00 */
void host_frame(void);                  /* after each video frame: copper, VBlank and timer interrupts */

int  host_in_level(void);               /* a level is being played */
int  host_skip_fire(void);
extern int g_no_intro;
void host_copper_irq(void);

/* chipset.c */
void chipset_init(void);
u32  custom_read(u32 reg, int size);
void custom_write(u32 reg, u32 v, int size);
u32  cia_read(u32 addr);
void cia_write(u32 addr, u32 v);
void chipset_render_frame(void);        /* copper + bitplanes -> g_fb */
int  chipset_irq_enabled(int bit);
u16  chipset_pending(void);
void chipset_raise(u16 bits);
u32  chipset_cop1lc(void);
void chipset_set_cop(u32 a);

/* paula.c */
void paula_init(void);
void paula_write(int ch, int reg, u16 v);
void paula_dmacon(u16 dmacon);
void paula_mix(float *out, int frames);
u16  paula_pending_irq(void);
#endif
