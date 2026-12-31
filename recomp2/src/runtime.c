/* CPU/memory runtime for the recompiled game: loading, dispatch, interrupts, frame pacing. */
#include "runtime.h"
extern const DispatchEntry f_table[], o_table[]; extern const int f_count, o_count;    /* gen, gen_ocs */
int g_a500;
const DispatchEntry *dispatch_table = f_table; int dispatch_count;
#include "files.h"
#include "rnc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

CPU cpu;
u8 *mem;
int g_trace, g_ftrace;
u32 g_cyc_mul = 16;
static long ftrace_frame = -1; long g_ftrace_n = 6;
void trace_enter(u32 a) { printf("   > %s a7=%06X\n", symbol_for(a), cpu.a[7]); }
void set_ftrace_frame(long f) { ftrace_frame = f; }
unsigned long g_frame;
static u64 cyc_base;
static int in_irq;

#ifdef WATCH
u32 watch_lo = 0xFFFFFFFF, watch_hi = 0;
static unsigned long whits[4096]; static u32 wfn[4096];
void watch_hit(u32 a, int size) {
    u32 f = cpu.fn; int k = (int)(f % 4096);
    while (wfn[k] && wfn[k] != f) k = (k + 1) % 4096;
    wfn[k] = f; whits[k] += size;
    if (getenv("CHAOS_WATCHLOG")) printf("whit f%lu %s %06X\n", g_frame, symbol_for(f), a);
}
void watch_report(void) {
    for (int k = 0; k < 4096; k++) if (wfn[k]) printf("watch: %-24s %lu bytes\n", symbol_for(wfn[k]), whits[k]);
}
#endif
u64 total_cycles(void) { return cyc_base + cpu.cyc; }

const char *symbol_for(u32 addr) {
    int lo = 0, hi = dispatch_count - 1, best = -1;
    while (lo <= hi) { int m = (lo + hi) / 2; if (dispatch_table[m].addr <= addr) { best = m; lo = m + 1; } else hi = m - 1; }
    static char buf[64];
    if (best < 0) return "?";
    snprintf(buf, sizeof buf, "%s%s+%X", dispatch_table[best].name[0] ? dispatch_table[best].name : "f_",
             dispatch_table[best].name[0] ? "" : "", addr - dispatch_table[best].addr);
    if (!dispatch_table[best].name[0]) snprintf(buf, sizeof buf, "f_%06X+%X", dispatch_table[best].addr - IMG_BASE, addr - dispatch_table[best].addr);
    return buf;
}

u32 game_a5(void) { return rd32(A5_VAR) < CHIP_SIZE ? rd32(A5_VAR) : 0; }

void platform_error(const char *msg);
void fatal(const char *fmt, u32 v) {
    char msg[400]; int n = snprintf(msg, sizeof msg, fmt, v);
    snprintf(msg + n, sizeof msg - (size_t)n, "\n\nin %s, frame %lu", symbol_for(cpu.fn), g_frame);
    fprintf(stderr, "FATAL: "); fprintf(stderr, fmt, v);
    fprintf(stderr, "  (frame %lu, a7=%08X)\n  d:", g_frame, cpu.a[7]);
    for (int i = 0; i < 8; i++) fprintf(stderr, " %08X", cpu.d[i]);
    fprintf(stderr, "\n  a:");
    for (int i = 0; i < 8; i++) fprintf(stderr, " %08X", cpu.a[i]);
    fprintf(stderr, "\n  stack:");
    for (int i = 0; i < 12; i++) { u32 v2 = rd32(cpu.a[7] + 4 * i); fprintf(stderr, " %08X", v2); }
    fprintf(stderr, "\n");
    platform_error(msg);
    exit(2);
}

unsigned a500_unknown(unsigned a) { fatal("no A500 address for %06X (tools/addrmap.py)", a); return 0; }

static int find_routine(u32 addr) {
    int lo = 0, hi = dispatch_count - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (dispatch_table[m].addr == addr) return m;
        if (dispatch_table[m].addr < addr) lo = m + 1; else hi = m - 1;
    }
    return -1;
}
int dispatch_known(u32 addr) { return addr == HOST_READ || addr == IRQ_RETURN_ADDR || find_routine(addr) >= 0; }

/* code the recompiler didn't find runs in the interpreter; listed once each, for tools/seeds.txt */
static void note_untranslated(u32 addr) {
    static u32 seen[256]; static int n;
    for (int i = 0; i < n; i++) if (seen[i] == addr) return;
    if (n < 256) seen[n++] = addr;
    fprintf(stderr, "untranslated code at %06X (frame %lu), interpreting it\n", addr - IMG_BASE, g_frame);
}

void dispatch(u32 addr) { dispatch_esp(addr, cpu.a[7]); }
void dispatch_esp(u32 addr, u32 esp) {
    addr &= 0xFFFFFF;
    if (addr == HOST_READ) { host_read(); cpu.a[7] += 4; return; }
    if (addr == IRQ_RETURN_ADDR) return;
    int k = g_interpret ? -1 : find_routine(addr);
    if (k >= 0) { dispatch_table[k].fn(esp); return; }
    if (addr < CHIP_START || addr >= CHIP_SIZE || (addr & 1)) fatal("jump to %08X, which is not code", addr);
    /* (each level loads the behaviour of its enemies as compiled code: lNNN_int.int) */
    if (!g_interpret && addr >= IMG_BASE && addr < IMG_BASE + img_size()) note_untranslated(addr);
    interp68k(addr, esp);
}
void bad_jump(u32 addr, u32 esp) { note_untranslated(addr); interp68k(addr, esp); }
void fell_off(u32 addr, u32 esp) { note_untranslated(addr); interp68k(addr, esp); }
void game_assert(u32 pc) {
    /* ILLEGAL ; BRA.B over a message: the game's own debug checks. A real Amiga would crash here. */
    static u32 seen[16]; static int n;
    for (int i = 0; i < n; i++) if (seen[i] == pc) return;
    if (n < 16) seen[n++] = pc;
    fprintf(stderr, "game assertion at %06X (frame %lu): ", pc - IMG_BASE, g_frame);
    if (rd8(pc + 2) == 0x60) for (u32 a = pc + 4; rd8(a) >= 32 && rd8(a) < 127; a++) fputc(rd8(a), stderr);
    fputc('\n', stderr);
}
void cpu_trap(const char *what, u32 pc) { fprintf(stderr, "trap: %s at %08X (%s)\n", what, pc, symbol_for(pc)); }
void call_check_fail(u32 sp, u32 ret) {
    fatal("stack is deeper after return than before the call (returning to %08X)", ret);
    (void)sp;
}

/* Interrupt handlers run on the game's stack with all registers saved. The hard-disk version's
   handlers end in rts, called by the host's own interrupt code. */
void call_irq_handler(u32 routine) {
    if (!routine || in_irq) return;
    CPU save = cpu;
    in_irq = 1;
    cpu.a[7] -= 64;                         /* keep clear of anything just below the stack pointer */
    u32 sp0 = cpu.a[7];
    PUSH32(IRQ_RETURN_ADDR);
    dispatch(routine);
    if (cpu.a[7] != sp0 && g_trace) printf("irq handler %06X left the stack unbalanced\n", routine);
    u32 cyc = cpu.cyc, nev = cpu.next_event;
    cpu = save;
    cpu.cyc = cyc; cpu.next_event = nev;
    in_irq = 0;
}

void platform_frame(void);  /* main.c: present, events, pacing */

void hw_event(void) {
    if (cpu.cyc < CYCLES_PER_FRAME) { cpu.next_event = CYCLES_PER_FRAME; return; }
    if (in_irq) { cpu.next_event = cpu.cyc + 1000; return; }   /* finish the handler first */
    { static int on = -1; if (on < 0) on = getenv("CHAOS_SYNC") != NULL; if (on) { u32 h = 0; for (int i = 0; i < 16; i++) h = h * 31 + (i < 8 ? cpu.d[i] : cpu.a[i - 8]); printf("S %lu %u %08X\n", g_frame, cpu.cyc, h); } }
    cpu.cyc -= CYCLES_PER_FRAME;
    if (cpu.cyc > CYCLES_PER_FRAME) cpu.cyc = 0;
    cyc_base += CYCLES_PER_FRAME;
    cpu.next_event = CYCLES_PER_FRAME;
    g_frame++;
    g_ftrace = (long)g_frame >= ftrace_frame && (long)g_frame < ftrace_frame + g_ftrace_n && ftrace_frame >= 0;
    if (g_ftrace) printf("=== frame %lu ===\n", g_frame);
    if (g_trace > 1 || (g_trace && g_frame % 25 == 0)) { extern float paula_take_peak(void);
        printf("{frame %lu a7=%06X in %s paula_peak=%.3f}\n", g_frame, cpu.a[7], symbol_for(cpu.fn), paula_take_peak()); }
    chipset_render_frame();
    platform_frame();
    host_frame();                           /* copper, VBlank and 50 Hz timer interrupts */
}

int load_executable(void) {
    size_t n; u8 *exe = files_load("seven.bin", &n);
    if (!exe) { fprintf(stderr, "seven.bin not found\n"); return -1; }
    /* hunk 1 follows the 572-byte decruncher: [reloc table offset][?][RNC data] */
    const u8 *h = exe + 0x24 + 572 + 12;
    if (n < 2000 || memcmp(h + 8, "RNC\1", 4)) { fprintf(stderr, "seven.bin: not the expected file\n"); free(exe); return -1; }
    size_t avail = n - (size_t)(h + 8 - exe);
    size_t u = rnc_unpacked_size(h + 8, avail);
    if (u != img_size()) { fprintf(stderr, "unexpected seven.bin (not the %s version?)\n", g_a500 ? "A500" : "A1200"); free(exe); return -1; }
    int r = rnc_unpack(h + 8, avail, mem + IMG_BASE);
    if (r) { fprintf(stderr, "seven.bin: %s\n", rnc_error(r)); free(exe); return -1; }
    u32 relo = (u32)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3];
    /* apply the HUNK_RELOC32 table appended to the image, then clear it (as the decruncher does) */
    u32 p = IMG_BASE + relo, cnt, total = 0;
    if (rd32(p) != 0x3EC) { fprintf(stderr, "seven.bin: reloc table missing\n"); return -1; }
    p += 4;
    while ((cnt = rd32(p)) != 0) {
        p += 8;                                       /* count, hunk number (always 0) */
        while (cnt--) { u32 off = rd32(p); p += 4; wr32(IMG_BASE + off, rd32(IMG_BASE + off) + IMG_BASE); total++; }
    }
    memset(mem + IMG_BASE + relo, 0, img_size() - relo);
    free(exe);
    printf("seven.bin loaded at $%06X (%u relocations)\n", IMG_BASE, total);
    return 0;
}

void runtime_init(void) {
    dispatch_table = g_a500 ? o_table : f_table; dispatch_count = g_a500 ? o_count : f_count;
    if (mem) memset(mem, 0, MEM_SIZE); else mem = calloc(1, MEM_SIZE);
    if (!mem) { fprintf(stderr, "out of memory\n"); exit(1); }
    memset(&cpu, 0, sizeof cpu); in_irq = 0;
    cpu.a[7] = BOOT_SP;
    cpu.s = 1;
    cpu.next_event = CYCLES_PER_FRAME;
}

void run_game(void) {
    host_setup_block();
    PUSH32(IRQ_RETURN_ADDR);
    dispatch(IMG_BASE);
    printf("game exited\n");
}
