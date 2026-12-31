/* Glue between the recompiled game, the emulated chipset and the SDL platform layer. */
#ifndef RUNTIME_H
#define RUNTIME_H
#include "m68k.h"

/* memory map (emulated chip RAM) */
#define SYS_POOL_START   0x00004000u   /* exec/device structures handed out by the fake OS */
#define SYS_POOL_END     0x00007F00u
#define INITIAL_SP       0x00008000u
#define CHIP_POOL_START  0x000C0000u   /* AllocMem pool (above the loaded executable) */
#define CHIP_POOL_END    0x001F0000u
#define FAKE_EXEC        0x00F10000u   /* library bases: jsr -LVO(a6) lands just below these */
#define FAKE_LOWLEVEL    0x00F20000u
#define FAKE_DOS         0x00F30000u
#define FAKE_GRAPHICS    0x00F40000u
#define FAKE_DEV_CD      0x00F50000u
#define FAKE_DEV_INPUT   0x00F60000u
#define FAKE_TASK        0x00F70000u
#define FAKE_OS_START    0x00F00000u
#define FAKE_OS_END      0x00F80000u
#define IRQ_RETURN_ADDR  0x00FFFFF0u

/* video standard: PAL 50 Hz (default) or NTSC 60 Hz (refresh = 60 in chaos.ini) */
extern int g_ntsc;
#define CYCLES_PER_FRAME (g_ntsc ? 238636u : 283750u)   /* 68EC020 at 14.32 / 14.19 MHz */
#define LINES_PER_FRAME  (g_ntsc ? 263 : 313)
#define FRAME_HZ         (g_ntsc ? 60 : 50)

extern u64 total_cycles(void);
extern int g_trace;                     /* debug tracing level */
extern unsigned long g_frame;

/* runtime.c */
void runtime_init(void);
int  load_executable(void);             /* unpack ACHAOS into memory at IMG_BASE with relocations */
void run_game(void);                    /* never returns while the game runs */
void call_irq_handler(u32 routine, u32 data);
const char *symbol_for(u32 addr);

/* os.c (exec, lowlevel, dos, graphics, cd.device, input.device) */
void os_init(void);
void os_call(u32 addr);                 /* addr = library base - LVO */
void os_frame(void);                    /* per-frame: timer/VBlank servers, CD completion */

/* chipset.c */
void chipset_init(void);
u32  custom_read(u32 reg, int size);
void custom_write(u32 reg, u32 v, int size);
u32  cia_read(u32 addr);
void cia_write(u32 addr, u32 v);
void chipset_render_frame(void);       /* copper + bitplanes -> g_fb */
int  chipset_irq_enabled(int bit);

/* paula.c */
void paula_init(void);
void paula_write(int ch, int reg, u16 v);
void paula_dmacon(u16 dmacon);
void paula_mix(float *out, int frames);
u16  paula_pending_irq(void);
#endif
