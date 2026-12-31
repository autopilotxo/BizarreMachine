/* CPU/memory runtime for the recompiled ACHAOS: loading, dispatch, interrupts, frame pacing. */
#include "runtime.h"
#include "funcs.h"
#include "files.h"
#include "rnc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

CPU cpu;
u8 *mem;
int g_trace, g_ftrace;
int g_ntsc;
u32 g_cyc_mul = 16;
static long ftrace_frame = -1;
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

static void fatal(const char *fmt, u32 v) {
    fprintf(stderr, "FATAL: "); fprintf(stderr, fmt, v);
    fprintf(stderr, "  (frame %lu, a7=%08X)\n  d:", g_frame, cpu.a[7]);
    for (int i = 0; i < 8; i++) fprintf(stderr, " %08X", cpu.d[i]);
    fprintf(stderr, "\n  a:");
    for (int i = 0; i < 8; i++) fprintf(stderr, " %08X", cpu.a[i]);
    fprintf(stderr, "\n  stack:");
    for (int i = 0; i < 12; i++) { u32 v2 = rd32(cpu.a[7] + 4 * i); fprintf(stderr, " %08X", v2); }
    fprintf(stderr, "\n");
    exit(2);
}

void dispatch(u32 addr) { dispatch_esp(addr, cpu.a[7]); }
void dispatch_esp(u32 addr, u32 esp) {
    addr &= 0xFFFFFF;
    if (addr >= FAKE_OS_START && addr < FAKE_OS_END) { os_call(addr); return; }
    if (addr == IRQ_RETURN_ADDR) return;
    int lo = 0, hi = dispatch_count - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (dispatch_table[m].addr == addr) { dispatch_table[m].fn(esp); return; }
        if (dispatch_table[m].addr < addr) lo = m + 1; else hi = m - 1;
    }
    fatal("dispatch to unknown address %08X (add it to tools/seeds.txt)", addr);
}
void bad_jump(u32 addr) { fatal("jump to %08X outside the translated routine", addr); }
void fell_off(u32 addr) { fatal("execution fell through to non-code at %08X", addr); }
void illegal(u32 pc) { fatal("ILLEGAL instruction at %08X", pc); }
void cpu_trap(const char *what, u32 pc) { fprintf(stderr, "trap: %s at %08X (%s)\n", what, pc, symbol_for(pc)); }
void call_check_fail(u32 sp, u32 ret) {
    fatal("stack is deeper after return than before the call (returning to %08X)", ret);
    (void)sp;
}

/* Interrupt servers (lowlevel VBlank/timer) run on the game's stack with all registers saved. */
void call_irq_handler(u32 routine, u32 data) {
    if (!routine || in_irq) return;
    CPU save = cpu;
    in_irq = 1;
    cpu.a[1] = data;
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
    cpu.cyc -= CYCLES_PER_FRAME;
    if (cpu.cyc > CYCLES_PER_FRAME) cpu.cyc = 0;
    cyc_base += CYCLES_PER_FRAME;
    cpu.next_event = CYCLES_PER_FRAME;
    g_frame++;
    g_ftrace = (long)g_frame == ftrace_frame;
    if (g_ftrace) printf("=== frame %lu ===\n", g_frame);
    if (g_trace > 1 || (g_trace && g_frame % 25 == 0)) { extern float paula_take_peak(void);
        printf("{frame %lu a7=%06X in %s paula_peak=%.3f}\n", g_frame, cpu.a[7], symbol_for(cpu.fn), paula_take_peak()); }
    chipset_render_frame();
    platform_frame();
    os_frame();                             /* VBlank + 50 Hz timer servers */
}

int load_executable(void) {
    size_t n; u8 *exe = files_load("ACHAOS", &n);
    if (!exe) { fprintf(stderr, "ACHAOS not found\n"); return -1; }
    const u8 *h = exe + 0x24 + 572 + 12;          /* hunk 1: [reloc offset][?][RNC data] */
    size_t avail = n - (size_t)(h + 8 - exe);
    size_t u = rnc_unpacked_size(h + 8, avail);
    if (u != 696328) { fprintf(stderr, "unexpected ACHAOS (not the CD32 version?)\n"); free(exe); return -1; }
    u8 *img = mem + IMG_BASE;
    int r = rnc_unpack(h + 8, avail, img);
    if (r) { fprintf(stderr, "ACHAOS: %s\n", rnc_error(r)); free(exe); return -1; }
    u32 relo = (u32)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3];
    /* apply HUNK_RELOC32 table appended to the image, then clear it (as the stub does) */
    u32 p = IMG_BASE + relo, cnt, total = 0;
    if (rd32(p) != 0x3EC) { fprintf(stderr, "ACHAOS: reloc table missing\n"); return -1; }
    wr32(p, 0); p += 4;
    while ((cnt = rd32(p)) != 0) {
        wr32(p, 0); p += 4; wr32(p, 0); p += 4;       /* hunk number (always 0) */
        while (cnt--) { u32 off = rd32(p); wr32(p, 0); p += 4; wr32(IMG_BASE + off, rd32(IMG_BASE + off) + IMG_BASE); total++; }
    }
    wr32(p, 0);
    memset(mem + IMG_BASE + relo, 0, IMG_SIZE - relo);
    free(exe);
    printf("ACHAOS loaded at $%06X (%u relocations)\n", IMG_BASE, total);
    return 0;
}

void runtime_init(void) {
    mem = calloc(1, MEM_SIZE);
    if (!mem) { fprintf(stderr, "out of memory\n"); exit(1); }
    memset(&cpu, 0, sizeof cpu);
    cpu.a[7] = INITIAL_SP;
    cpu.s = 0;
    cpu.next_event = CYCLES_PER_FRAME;
    wr32(4, FAKE_EXEC);                            /* AbsExecBase */
}

void run_game(void) {
    PUSH32(IRQ_RETURN_ADDR);
    f_000000(cpu.a[7]);                            /* cd32_start */
    printf("game exited\n");
}
