#include <stdlib.h>
/* Amiga AGA chipset emulation for the recompiled game: custom registers, blitter, copper,
   bitplane display (rendered per scanline at the end of each frame) and the two CIAs. */
#include "doshud.h"
#include "ocsgfx.h"
#include "runtime.h"
#include "video.h"
#include "input.h"
#include "cd32.h"
#include <stdio.h>
#include <string.h>

static u16 regs[0x100];               /* last value written to each custom register */
static u16 dmacon, intena, intreq, adkcon;
static u32 palette[256];              /* ARGB */
static u16 pal_hi[256], pal_lo[256];  /* 12-bit high / low nibbles as written */
static u32 cop1lc, cop2lc;
static int bzero_flag;
static u32 last_cop;

/* ---------------- registers ---------------- */
#define R(x) regs[(x) >> 1]
enum { BLTCON0 = 0x40, BLTCON1 = 0x42, BLTAFWM = 0x44, BLTALWM = 0x46, BLTCPTH = 0x48, BLTBPTH = 0x4C,
       BLTAPTH = 0x50, BLTDPTH = 0x54, BLTSIZE = 0x58, BLTCON0L = 0x5A, BLTSIZV = 0x5C, BLTSIZH = 0x5E,
       BLTCMOD = 0x60, BLTBMOD = 0x62, BLTAMOD = 0x64, BLTDMOD = 0x66, BLTCDAT = 0x70, BLTBDAT = 0x72, BLTADAT = 0x74,
       DIWSTRT = 0x8E, DIWSTOP = 0x90, DDFSTRT = 0x92, DDFSTOP = 0x94, BPLCON0 = 0x100, BPLCON1 = 0x102,
       BPLCON2 = 0x104, BPLCON3 = 0x106, BPL1MOD = 0x108, BPL2MOD = 0x10A, BPLCON4 = 0x10C, DIWHIGH = 0x1E4, FMODE = 0x1FC };
static u32 ptr(int reg) { return ((u32)R(reg) << 16 | R(reg + 2)) & (CHIP_SIZE - 2); }
static void setptr(int reg, u32 v) { R(reg) = (u16)(v >> 16); R(reg + 2) = (u16)v; }

int chipset_irq_enabled(int bit) { return (intena & 0x4000) && (intena & (1 << bit)); }

static void write_color(int idx, u16 v) {
    int bank = R(BPLCON3) >> 13, loct = (R(BPLCON3) >> 9) & 1;
    int i = (bank * 32 + idx) & 255;
    if (loct) pal_lo[i] = v & 0xFFF;
    else { pal_hi[i] = v & 0xFFF; pal_lo[i] = v & 0xFFF; }
    u32 r = ((pal_hi[i] >> 8) & 15) << 4 | ((pal_lo[i] >> 8) & 15);
    u32 g = ((pal_hi[i] >> 4) & 15) << 4 | ((pal_lo[i] >> 4) & 15);
    u32 b = (pal_hi[i] & 15) << 4 | (pal_lo[i] & 15);
    palette[i] = 0xFF000000u | r << 16 | g << 8 | b;
}

/* ---------------- blitter ---------------- */
static void blit_line(void);
extern unsigned long g_frame;
static void do_blit(int h, int w) {
    u16 con0 = R(BLTCON0), con1 = R(BLTCON1);
    if (con1 & 1) { blit_line(); return; }
    int useA = con0 >> 11 & 1, useB = con0 >> 10 & 1, useC = con0 >> 9 & 1, useD = con0 >> 8 & 1;
    int mint = con0 & 0xFF, ash = con0 >> 12, bsh = con1 >> 12, desc = con1 >> 1 & 1;
    int fill = (con1 >> 3) & 3, fci = (con1 >> 2) & 1;
    u32 apt = ptr(BLTAPTH), bpt = ptr(BLTBPTH), cpt = ptr(BLTCPTH), dpt = ptr(BLTDPTH);
    s32 amod = (s16)R(BLTAMOD), bmod = (s16)R(BLTBMOD), cmod = (s16)R(BLTCMOD), dmod = (s16)R(BLTDMOD);
    int inc = desc ? -2 : 2;
    { static int lg = -1; if (lg < 0) lg = getenv("CHAOS_BLITLOG") != NULL;
      if (lg) printf("blit f%lu %dx%d con0 %04X con1 %04X A %06X/%d B %06X/%d C %06X/%d D %06X/%d\n", (unsigned long)g_frame, w, h, con0, con1, apt, amod, bpt, bmod, cpt, cmod, dpt, dmod); }
    if (desc) { amod = -amod; bmod = -bmod; cmod = -cmod; dmod = -dmod; }
    u16 adat = R(BLTADAT), bdat = R(BLTBDAT), cdat = R(BLTCDAT), aold = 0, bold = 0;
    u16 afwm = R(BLTAFWM), alwm = R(BLTALWM);
    int zero = 1;
    for (int y = 0; y < h; y++) {
        int fc = fci;
        for (int x = 0; x < w; x++) {
            if (useA) { adat = rd16(apt); apt += inc; }
            if (useB) { bdat = rd16(bpt); bpt += inc; }
            if (useC) { cdat = rd16(cpt); cpt += inc; }
            u16 a = adat;
            if (x == 0) a &= afwm;
            if (x == w - 1) a &= alwm;
            u16 as, bs;
            if (!desc) { as = (u16)((((u32)aold << 16) | a) >> ash); bs = (u16)((((u32)bold << 16) | bdat) >> bsh); }
            else { as = (u16)((((u32)a << 16) | aold) >> (16 - ash)); bs = (u16)((((u32)bdat << 16) | bold) >> (16 - bsh)); }
            aold = a; bold = bdat;
            u16 d = 0;
            for (int k = 0; k < 8; k++) if (mint >> k & 1) {
                u16 t = (k & 4 ? as : ~as) & (k & 2 ? bs : ~bs) & (k & 1 ? cdat : ~cdat);
                d |= t;
            }
            if (fill) {                         /* area fill, right to left (descending mode) */
                u16 out = 0;
                for (int bit = 0; bit < 16; bit++) {
                    int in = d >> bit & 1;
                    if (fill & 1) { if (in | fc) out |= (u16)(1 << bit); fc ^= in; }   /* inclusive */
                    else { fc ^= in; if (fc) out |= (u16)(1 << bit); }                  /* exclusive */
                }
                d = out;
            }
            if (d) zero = 0;
            if (useD) { wr16(dpt, d); dpt += inc; }
        }
        if (useA) apt += amod;
        if (useB) bpt += bmod;
        if (useC) cpt += cmod;
        if (useD) dpt += dmod;
    }
#ifdef WATCH
    { extern u32 watch_lo, watch_hi; extern void watch_hit(u32, int); u32 d0 = ptr(BLTDPTH);
      if (useD && d0 >= watch_lo && d0 < watch_hi) watch_hit(d0, w * h * 2); }
#endif
    setptr(BLTAPTH, apt); setptr(BLTBPTH, bpt); setptr(BLTCPTH, cpt); setptr(BLTDPTH, dpt);
    R(BLTADAT) = adat; R(BLTBDAT) = bdat; R(BLTCDAT) = cdat;
    bzero_flag = zero;
    intreq |= 0x40;                            /* BLIT done */
}

/* line mode, as described in the Hardware Reference Manual */
static void blit_line(void) {
    u16 con0 = R(BLTCON0), con1 = R(BLTCON1);
    int len = (R(BLTSIZE) >> 6) & 0x3FF; if (!len) len = 1024;
    int ash = con0 >> 12, mint = con0 & 0xFF, oct = (con1 >> 2) & 7, sing = (con1 >> 1) & 1, sign = (con1 >> 6) & 1;
    u32 cpt = ptr(BLTCPTH), dpt = ptr(BLTDPTH);
    s32 apt = (s32)((u32)R(BLTAPTH) << 16 | R(BLTAPTH + 2));
    s32 amod = (s16)R(BLTAMOD), bmod = (s16)R(BLTBMOD), cmod = (s16)R(BLTCMOD);
    u16 adat = R(BLTADAT), bdat = R(BLTBDAT), afwm = R(BLTAFWM);
    int bsh = con1 >> 12;
    int onedot = 0;
    for (int i = 0; i < len; i++) {
        u16 cdat = rd16(cpt);
        u16 as = (u16)(((adat & afwm) >> ash));
        u16 bpat = (u16)((bdat >> bsh) | (bdat << (16 - bsh)));
        u16 bs = (bpat & 0x8000) ? 0xFFFF : 0;
        u16 d = 0;
        for (int k = 0; k < 8; k++) if (mint >> k & 1)
            d |= (k & 4 ? as : ~as) & (k & 2 ? bs : ~bs) & (k & 1 ? cdat : ~cdat);
        if (!(sing && onedot)) { wr16(dpt, (u16)((cdat & ~as) | (d & as))); onedot = 1; }
        bsh = (bsh + 15) & 15;
        /* step */
        int xstep = 0, ystep = 0;
        int x_major = !(oct & 4) ? 0 : 1;       /* octant decoding (SUD/SUL/AUL bits) */
        int sud = (con1 >> 4) & 1, sul = (con1 >> 3) & 1, aul = (con1 >> 2) & 1;
        (void)x_major;
        if (sud) { ystep = aul ? -1 : 1; if (!sign) xstep = sul ? -1 : 1; }
        else { xstep = aul ? -1 : 1; if (!sign) ystep = sul ? -1 : 1; }
        if (sign) apt += bmod; else apt += amod;
        sign = apt < 0;
        if (xstep) { ash += xstep; if (ash > 15) { ash = 0; cpt += 2; } else if (ash < 0) { ash = 15; cpt -= 2; } onedot = onedot && !sud ? onedot : onedot; }
        if (ystep) { cpt += (u32)(ystep * cmod); onedot = 0; }
        dpt = cpt;
    }
    R(BLTCON0) = (u16)((con0 & 0x0FFF) | (ash << 12));
    R(BLTCON1) = (u16)((con1 & ~0x40) | (sign << 6) | (bsh << 12));
    setptr(BLTCPTH, cpt); setptr(BLTDPTH, dpt);
    R(BLTAPTH) = (u16)((u32)apt >> 16); R(BLTAPTH + 2) = (u16)apt;
    intreq |= 0x40;
}

/* ---------------- custom register access ---------------- */
static u16 beam_vpos(void) { return (u16)(cpu.cyc / (CYCLES_PER_FRAME / LINES_PER_FRAME)); }
static u16 beam_hpos(void) { return (u16)((cpu.cyc % (CYCLES_PER_FRAME / LINES_PER_FRAME)) * 227 / (CYCLES_PER_FRAME / LINES_PER_FRAME)); }

u32 custom_read(u32 reg, int size) {
    if (size == 4) return custom_read(reg, 2) << 16 | custom_read(reg + 2, 2);
    if (size == 1) { u16 w = (u16)custom_read(reg & ~1u, 2); return reg & 1 ? (w & 0xFF) : (w >> 8); }
    switch (reg) {
    case 0x002: return dmacon | (bzero_flag ? 0x2000 : 0);           /* DMACONR, blitter never busy */
    case 0x004: { u16 v = beam_vpos(); return (g_ntsc ? 0x3300 : 0x2300) | (v >> 8 & 1) | 0x8000; }  /* VPOSR: Alice PAL/NTSC, LOF */
    case 0x006: return (u16)((beam_vpos() & 0xFF) << 8 | (beam_hpos() & 0xFF));
    case 0x00A: case 0x00C: return 0;                                  /* JOY0DAT/JOY1DAT */
    case 0x010: return adkcon;
    case 0x016: return 0xFF00;                                         /* POTGOR: buttons up */
    case 0x01C: return intena;
    case 0x01E: return intreq | paula_pending_irq();
    case 0x07C: return 0x00F8;                                         /* DENISEID: Lisa (AGA) */
    case 0x000: return 0;
    }
    return 0xFFFF;
}

static void setclr(u16 *r, u16 v) { if (v & 0x8000) *r |= v & 0x7FFF; else *r &= ~v; }

void custom_write(u32 reg, u32 v, int size) {
    if (size == 4) { custom_write(reg, v >> 16, 2); custom_write(reg + 2, v & 0xFFFF, 2); return; }
    if (size == 1) { v = (v & 0xFF) * 0x101; reg &= ~1u; }
    reg &= 0x1FE; v &= 0xFFFF;
    {   extern int g_paula_redirect; void paula_dmacon_fx(u16 v);
        if (g_paula_redirect) {                     /* an effect on the extra channels (paula.c) */
            if (reg >= 0xA0 && reg < 0xE0) { paula_write(4 + ((int)(reg - 0xA0) >> 4), (int)(reg & 0xF), (u16)v); return; }
            if (reg == 0x096 && (v & 15)) { paula_dmacon_fx((u16)v); return; }
        }
    }
    switch (reg) {
    case 0x096:
        setclr(&dmacon, (u16)v); paula_dmacon(dmacon);
        if (g_trace > 1) printf("[%lu] DMACON %04X -> %04X (%s)\n", g_frame, v, dmacon, symbol_for(cpu.fn));
        return;
    case 0x09A:
        setclr(&intena, (u16)v);
        if (g_trace > 1) printf("[%lu] INTENA %04X -> %04X (%s)\n", g_frame, v, intena, symbol_for(cpu.fn));
        return;
    case 0x09C: setclr(&intreq, (u16)v); if (!(v & 0x8000)) paula_write(-1, 0x9C, (u16)v); return;
    case 0x09E: setclr(&adkcon, (u16)v); return;
    case 0x080: cop1lc = (cop1lc & 0xFFFF) | v << 16; break;
    case 0x082: cop1lc = (cop1lc & 0xFFFF0000u) | (v & 0xFFFE);
        if (g_trace > 1 || (g_trace && cop1lc != last_cop)) { printf("[%lu] COP1LC %06X (%s)\n", g_frame, cop1lc, symbol_for(cpu.fn)); last_cop = cop1lc; } break;
    case 0x084: cop2lc = (cop2lc & 0xFFFF) | v << 16; break;
    case 0x086: cop2lc = (cop2lc & 0xFFFF0000u) | (v & 0xFFFE); break;
    case BLTSIZE: R(reg) = (u16)v; { int h = v >> 6, w = v & 63; do_blit(h ? h : 1024, w ? w : 64); } return;
    case BLTSIZH: R(reg) = (u16)v; { int h = R(BLTSIZV) & 0x7FFF, w = v & 0x7FF; do_blit(h ? h : 32768, w ? w : 2048); } return;
    }
    if (reg >= 0xA0 && reg < 0xE0) { paula_write((int)(reg - 0xA0) >> 4, (int)(reg & 0xF), (u16)v); }
    if (reg >= 0x180 && reg < 0x1C0) write_color((int)(reg - 0x180) >> 1, (u16)v);
    R(reg) = (u16)v;
}

/* ---------------- CIA ---------------- */
static u8 ciaa_pra_out = 0x03;
u32 cia_read(u32 addr) {
    if ((addr & 0xF01) == 0x001) {                 /* CIA-A ($BFE001 + reg*256) */
        int r = (addr >> 8) & 15;
        if (r == 0) {                              /* PRA: /FIR1 bit 7 (port 1), /FIR0 bit 6 (port 0) */
            u8 v = 0xFC | (ciaa_pra_out & 3);
            if (input_read_port(1) & JPF_BUTTON_RED) v &= (u8)~0x80;
            if (input_read_port(0) & JPF_BUTTON_RED) v &= (u8)~0x40;
            return v;
        }
        if (r == 13) return 0;                     /* ICR: nothing pending */
        return 0xFF;
    }
    if ((addr & 0xF01) == 0x000) {                 /* CIA-B: only read for a random seed */
        u64 t = total_cycles() / 20;
        return (u32)(t >> ((addr >> 8) & 3) * 8) & 0xFF;
    }
    return 0xFF;
}
void cia_write(u32 addr, u32 v) {
    if ((addr & 0xF01) == 0x001 && ((addr >> 8) & 15) == 0) ciaa_pra_out = (u8)v;   /* LED / audio filter */
}

/* ---------------- memory-mapped I/O dispatch ---------------- */
u32 io_read(u32 a, int size) {
    if (a >= 0xDFF000 && a < 0xDFF200) return custom_read(a - 0xDFF000, size);
    if (a >= 0xBFD000 && a < 0xBFF000) return size == 1 ? cia_read(a) : (cia_read(a) * (size == 2 ? 0x0101u : 0x01010101u));
    static int warned;
    if (warned++ < 8) fprintf(stderr, "io: read%d from unmapped %06X (in %s)\n", size * 8, a, symbol_for(cpu.fn));
    return 0;
}
void io_write(u32 a, u32 v, int size) {
    if (a >= 0xDFF000 && a < 0xDFF200) { custom_write(a - 0xDFF000, v, size); return; }
    if (a >= 0xBFD000 && a < 0xBFF000) { cia_write(a, v); return; }
    static int warned;
    if (warned++ < 8) fprintf(stderr, "io: write%d %08X to unmapped %06X (in %s)\n", size * 8, v, a, symbol_for(cpu.fn));
}

/* ---------------- copper + display ---------------- */
/* hpos of framebuffer column 0: the standard PAL lowres window, or 56 pixels further left for the
   16:9 view (wide = 1: 432 columns, the 320-pixel screens in the middle) */
extern int g_wide;
int g_fb_w = 320;
#define FB_HSTART (g_wide ? 0x81 - 56 : 0x81)
#define WIDE_EXTRA 56
static int wide_pf;                 /* this line is the wide playfield */
#define FB_VSTART (g_ntsc ? 0x14 : 0x24)   /* line of framebuffer row 0 (NTSC screens start 16 lines higher) */

long g_regdump_frame = -1;
static u32 cop_pc;
static u32 cop_stop_at;
static int panel_running;        /* the status-bar copper context is active */
static int cop_waiting, cop_done;
static u16 cop_wait_v, cop_wait_h, cop_wait_vm, cop_wait_hm;
/* 240-line view (tall_view = 2): the playfield's copper list runs past line 255, where 8-bit WAITs
   wrap round. Its first WAIT is two lines above the playfield (cop_v9_thr); after that, a WAIT for
   a line below it means that line + 256 (the playfield's wrap point). */
static int cop_v9, cop_hi_seen, cop_v9_thr = 0x36;
static int diw_ext;              /* extend the playfield window to the bottom of the 240-line view */

static void copper_start(u32 pc) { cop_pc = pc & (CHIP_SIZE - 2); cop_waiting = 0; cop_done = 0; }
static int cop_wait_v9;          /* cop_wait_v unwrapped to 9 bits (cop_v9 mode) */

/* Runs the copper up to the end of `line`. Positions are compared like the hardware does
   (8-bit vertical position, bit 7 always compared); a wait on the current line counts as reached,
   so changes take effect from the line they are aimed at. */
static int beam_reached(int line, int hp, u16 v, u16 h, u16 vmask, u16 hmask) {
    u32 m = (u32)((vmask & 0x7F) | 0x80) << 8 | (hmask & 0xFE);
    u32 beam = (u32)(line & 0xFF) << 8 | (hp & 0xFE), wait = (u32)v << 8 | (h & 0xFE);
    return (beam & m) >= (wait & m);
}
/* run the copper until beam position (line, hp) */
static void copper_run(int line, int hp) {
    int guard = 0;
    while (!cop_done && guard++ < 8192) {
        if (cop_waiting) {
            if (cop_v9) { if (((u32)line << 8 | (hp & 0xFE)) < ((u32)cop_wait_v9 << 8 | cop_wait_h)) return; }
            else if (!beam_reached(line, hp, cop_wait_v, cop_wait_h, cop_wait_vm, cop_wait_hm)) return;
            cop_waiting = 0;
        }
        if (cop_stop_at && cop_pc == cop_stop_at && !panel_running) { cop_done = 1; return; }
        u16 w1 = rd16(cop_pc), w2 = rd16(cop_pc + 2);
        cop_pc += 4;
        if (!(w1 & 1)) {                                    /* MOVE */
            u32 reg = w1 & 0x1FE;
            if (reg == 0x88) { copper_start(cop1lc); continue; }
            if (reg == 0x8A) { copper_start(cop2lc); continue; }
            if (reg < 0x20) continue;
            if ((long)g_frame == g_regdump_frame) printf("  cop line %3d (run to h=%02X, wait %02X/%02X): MOVE %03X = %04X\n", line, hp, cop_wait_v, cop_wait_h, reg, w2);
            custom_write(reg, w2, 2);
        } else if (!(w2 & 1)) {                             /* WAIT */
            if (w1 == 0xFFFF && w2 == 0xFFFE) { cop_done = 1; return; }
            cop_wait_v = w1 >> 8; cop_wait_h = w1 & 0xFE;
            cop_wait_vm = (w2 >> 8) & 0x7F; cop_wait_hm = w2 & 0xFE;
            cop_wait_v9 = cop_wait_v;
            if (cop_v9) { if (cop_wait_v >= cop_v9_thr) cop_hi_seen = 1; else if (cop_hi_seen) cop_wait_v9 += 0x100; }
            cop_waiting = 1;
        } else {                                            /* SKIP */
            if (beam_reached(line, hp, w1 >> 8, w1 & 0xFE, (w2 >> 8) & 0x7F, w2 & 0xFE)) cop_pc += 4;
        }
    }
}

static int frames_rendered;

/* draws one scanline with the current register state (fetching advances the bitplane pointers).
   opaque (optional) receives 1 for pixels whose colour index is not 0. */
static void render_line(int line, u32 *dst, u8 *opaque, int force_dma) {
    static u8 line_idx[1024];
    u32 bordercol;
    if (opaque) memset(opaque, 0, (size_t)g_fb_w);
        bordercol = (R(BPLCON3) & 0x20) ? 0xFF000000u : palette[0];
        u16 con0 = R(BPLCON0);
        int nplanes = (con0 >> 12) & 7; if (con0 & 0x10) nplanes = 8;
        int hires = con0 >> 15 & 1;
        int vstart = R(DIWSTRT) >> 8, vstop = R(DIWSTOP) >> 8;
        if (!(vstop & 0x80)) vstop |= 0x100;
        if (R(DIWHIGH)) { vstart |= (R(DIWHIGH) & 7) << 8; vstop = (R(DIWSTOP) >> 8) | ((R(DIWHIGH) >> 8) & 7) << 8; }
        if (diw_ext && vstop < (g_ntsc ? 0x28 : 0x38) + 240) vstop = (g_ntsc ? 0x28 : 0x38) + 240;
        int hstart = R(DIWSTRT) & 0xFF, hstop = (R(DIWSTOP) & 0xFF) | 0x100;
        int dma = force_dma || (dmacon & 0x300) == 0x300;
        if (!dma || line < vstart || line >= vstop || nplanes == 0) {
            for (int x = 0; x < g_fb_w; x++) dst[x] = bordercol;
            return;
        }
        /* fetch */
        int ddfstrt = R(DDFSTRT) & 0xFC, ddfstop = R(DDFSTOP) & 0xFC;
        /* AGA: data fetch runs in units of 1/2/2/4 words (FMODE 0/1/2/3); a unit that starts before
           DDFSTOP is completed, so wide fetch modes fetch up to one extra unit (games compensate
           with a negative modulo). Lowres: one 16-bit fetch per 8 colour clocks. */
        int fmode = R(FMODE) & 3, wpf = fmode == 0 ? 1 : fmode == 3 ? 4 : 2;
        int unit_cc = (hires ? 4 : 8) * wpf;
        int span = ddfstop - ddfstrt; if (span < 0) span = 0;
        int words = ((span + unit_cc - 1) / unit_cc + 1) * wpf;
        if (hires && fmode == 0) words = span / 4 + 2;
        if (wide_pf) { words += 8; hstart = FB_HSTART; hstop = FB_HSTART + g_fb_w; }   /* 64-byte rows */
        if (words > 64) words = 64;
        int pixels = words * 16;
        memset(line_idx, 0, sizeof line_idx);
        /* AGA BPLCON1: PF1H2-5 bits 0-3, PF1H6-7 bits 10-11 (lowres pixels; H0-1 are sub-pixel) */
        u16 c1 = R(BPLCON1);
        int delay1 = (c1 & 15) | ((c1 >> 10) & 3) << 4, delay2 = ((c1 >> 4) & 15) | ((c1 >> 14) & 3) << 4;
        if (hires) { delay1 *= 2; delay2 *= 2; }
        for (int p = 0; p < nplanes; p++) {
            u32 pt = ptr(0xE0 + p * 4);
            int dl = (p & 1) ? delay2 : delay1;
            for (int wv = 0; wv < words; wv++) {
                u16 w = rd16(pt + (u32)wv * 2);
                for (int b = 0; b < 16; b++) if (w >> (15 - b) & 1) {
                    int x = wv * 16 + b + dl;
                    if (x < 1024) line_idx[x] |= (u8)(1 << p);
                }
            }
            s32 mod = (s16)((p & 1) ? R(BPL2MOD) : R(BPL1MOD));
            setptr(0xE0 + p * 4, pt + (u32)(words * 2) + (u32)mod);
        }
        /* compose: display starts at hpos ddfstrt*2+17 (lowres) */
        int first_h = ddfstrt * 2 + 17 - (wide_pf ? WIDE_EXTRA : 0);
        int dpf = con0 >> 10 & 1, ham = con0 >> 11 & 1;
        u16 con2 = R(BPLCON2), con3 = R(BPLCON3), con4 = R(BPLCON4);
        int xormask = con4 >> 8;
        int pf2of = (con3 >> 10) & 7; static const int ofs[8] = { 0, 2, 4, 8, 16, 32, 64, 128 };
        int ehb = nplanes == 6 && !ham && !dpf && !(con2 & 0x200);
        u32 hamc = palette[0];
        for (int x = 0; x < g_fb_w; x++) {
            int h = FB_HSTART + x;                          /* lowres hpos */
            if (h < hstart || h >= hstop) { dst[x] = bordercol; continue; }
            if (opaque) opaque[x] = 0;
            int px = hires ? (h - first_h) * 2 : (h - first_h);
            if (px < 0 || px >= pixels + 16) { dst[x] = palette[0]; continue; }
            int idx = line_idx[px];
            if (opaque) opaque[x] = idx != 0;
            u32 c;
            if (dpf) {                                      /* PF1 = odd planes, PF2 = even planes */
                int p1 = (idx & 1) | (idx >> 1 & 2) | (idx >> 2 & 4), p2 = (idx >> 1 & 1) | (idx >> 2 & 2) | (idx >> 3 & 4);
                u32 c1 = palette[p1], c2 = palette[(p2 + ofs[pf2of]) & 255];
                if (con2 & 0x40) c = p2 ? c2 : p1 ? c1 : palette[0];
                else c = p1 ? c1 : p2 ? c2 : palette[0];
            } else if (ham) {
                int ctl = nplanes == 8 ? idx & 3 : (idx >> 4) & 3, val = nplanes == 8 ? idx >> 2 : idx & 15;
                if (ctl == 0) hamc = palette[(nplanes == 8 ? val : val) ^ xormask];
                else {
                    u32 r = hamc >> 16 & 255, g = hamc >> 8 & 255, b = hamc & 255;
                    u32 nv = nplanes == 8 ? (u32)val << 2 | (u32)val >> 4 : (u32)val * 17;
                    if (ctl == 1) b = nv; else if (ctl == 2) r = nv; else g = nv;
                    hamc = 0xFF000000u | r << 16 | g << 8 | b;
                }
                c = hamc;
            } else if (ehb && (idx & 32)) {
                u32 b0 = palette[(idx & 31) ^ xormask];
                c = 0xFF000000u | ((b0 >> 1) & 0x7F7F7F);
            } else c = palette[(idx ^ xormask) & 255];
            dst[x] = c;
        }
}

/* ---- tall playfield: the status bar is drawn over a playfield that continues behind it ---- */
int g_tall;
int g_view_top = 20;              /* framebuffer row shown at the top of the cropped picture */
int g_hud_alpha = 255;            /* status bar opacity in tall mode, 0..255 */
typedef struct {
    u16 regs[0x100]; u32 palette[256]; u16 pal_hi[256], pal_lo[256];
    u32 cop_pc; int cop_waiting, cop_done; u16 wv, wh, wvm, whm; int wv9, hi_seen;
} DispCtx;
static void ctx_save(DispCtx *c) {
    memcpy(c->regs, regs, sizeof regs); memcpy(c->palette, palette, sizeof palette);
    memcpy(c->pal_hi, pal_hi, sizeof pal_hi); memcpy(c->pal_lo, pal_lo, sizeof pal_lo);
    c->cop_pc = cop_pc; c->cop_waiting = cop_waiting; c->cop_done = cop_done;
    c->wv = cop_wait_v; c->wh = cop_wait_h; c->wvm = cop_wait_vm; c->whm = cop_wait_hm;
    c->wv9 = cop_wait_v9; c->hi_seen = cop_hi_seen;
}
static void ctx_load(const DispCtx *c) {
    memcpy(regs, c->regs, sizeof regs); memcpy(palette, c->palette, sizeof palette);
    memcpy(pal_hi, c->pal_hi, sizeof pal_hi); memcpy(pal_lo, c->pal_lo, sizeof pal_lo);
    cop_pc = c->cop_pc; cop_waiting = c->cop_waiting; cop_done = c->cop_done;
    cop_wait_v = c->wv; cop_wait_h = c->wh; cop_wait_vm = c->wvm; cop_wait_hm = c->whm;
    cop_wait_v9 = c->wv9; cop_hi_seen = c->hi_seen;
}
/* the status bar section of the in-game copper list: a WAIT (line >= 128) followed by
   "bitplane DMA off". Returns its address and line, or 0. */
static u32 find_panel(u32 pc, int *line) {
    for (int i = 0; i < 600; i++, pc += 4) {
        u16 w1 = rd16(pc), w2 = rd16(pc + 2);
        if (w1 == 0xFFFF && w2 == 0xFFFE) return 0;
        if ((w1 & 1) && !(w2 & 1) && (w1 >> 8) >= 0x80 && (w1 >> 8) < 0xFF && rd16(pc + 4) == 0x096 && rd16(pc + 6) == 0x0100) {
            /* (menus have the same pattern at line 255, the end of the screen: not a status bar) */
            *line = w1 >> 8; return pc;
        }
    }
    return 0;
}

void chipset_render_frame(void) {
    static DispCtx pf, pn;
    static u32 scratch[CD32_FB_W];
    /* the status bar over the playfield: colour 0 is see-through, except where it is closed in
       by the bar's own pixels (the inside of the character portraits), which stays black */
    enum { BAR_MAX = 96 };
    static u32 bar_over[BAR_MAX][CD32_FB_W], *bar_dst[BAR_MAX];
    static u8 bar_opq[BAR_MAX][CD32_FB_W];
    int bar_n = 0;
    int panel_line = -1;
    u32 bar_pc = find_panel(cop1lc & 0x3FFFFE, &panel_line);    /* status bar present = in game */
    u32 panel_pc = g_tall ? bar_pc : 0;
    /* gameplay: status bar in the copper list and the in-game VBlank handler ($56BC) installed
       (the level-end bonus screen and the shop have a status-bar-like section too) */
    int gameplay = bar_pc && rd32(0x106F4) == 0x156BCu;       /* cd32_vblank_handler */
    int dos_hud = panel_pc && gameplay && g_hud_style == 1 && doshud_ready();
    int ocs_pal = gameplay && g_ocs_graphics;                   /* floppy palette on the playfield */
    static u32 keep[256];
    /* 240-line view: the playfield runs 40 lines further down ($38..$127) and the status bar moves
       down with the bottom of the picture; other screens are shown centred */
    int v240 = gameplay && g_tall == 2;
    int boff = v240 ? 40 : 0;                                   /* status bar offset in lines */
    g_fb_w = g_wide ? CD32_FB_W : 320;
    g_view_top = v240 || g_tall != 2 ? (g_ntsc ? 0x28 : 0x38) - FB_VSTART : (g_ntsc ? 0x14 : 0x24) - FB_VSTART;
    cop_stop_at = panel_pc;
    copper_start(cop1lc);
    cop_v9 = v240; cop_hi_seen = 0; diw_ext = 0; cop_v9_thr = (g_ntsc ? 0x28 : 0x38) - 2;
    int split = 0;
    /* (an NTSC frame has 263 lines: the 240-line view is drawn on past its end) */
    int nlines = v240 && LINES_PER_FRAME < (g_ntsc ? 0x28 : 0x38) + 242 ? (g_ntsc ? 0x28 : 0x38) + 242 : LINES_PER_FRAME;
    for (int line = 0; line < nlines; line++) {
        if (panel_pc && !split && line == panel_line + boff) {  /* bar starts: fork the display state */
            ctx_save(&pf);
            pn = pf; pn.cop_pc = panel_pc; pn.cop_waiting = 0; pn.cop_done = 0;
            split = 1;
        }
        int fy = line - FB_VSTART;
        int visible = fy >= 0 && fy < CD32_FB_H;
        u32 *dst = visible ? g_fb + fy * CD32_FB_W : scratch;
        if (!split) {
            copper_run(line, (R(DDFSTOP) & 0xFC) - 2);   /* writes at/after DDFSTOP miss this line's modulo add */
            if ((long)g_frame == g_regdump_frame) {
                static u16 last[8]; u16 now[8] = { R(BPLCON0), R(BPLCON1), R(DDFSTRT), R(DDFSTOP), R(DIWSTRT), R(DIWSTOP), R(FMODE), R(BPL1MOD) };
                if (memcmp(now, last, sizeof now) || line == 0)
                    printf("line %3d: BPLCON0=%04X CON1=%04X DDF=%02X-%02X DIW=%04X-%04X FMODE=%04X MOD=%04X/%04X CON2=%04X CON3=%04X CON4=%04X DMA=%04X PT1=%06X PT2-8=%06X %06X %06X %06X %06X %06X %06X\n",
                           line, now[0], now[1], now[2], now[3], now[4], now[5], now[6], now[7], R(BPL2MOD), R(BPLCON2), R(BPLCON3), R(BPLCON4), dmacon, ptr(0xE0), ptr(0xE4), ptr(0xE8), ptr(0xEC), ptr(0xF0), ptr(0xF4), ptr(0xF8), ptr(0xFC));
                memcpy(last, now, sizeof now);
            }
            if (visible) {
                if (ocs_pal && line < panel_line + boff) { memcpy(keep, palette, sizeof keep); ocsgfx_palette(palette); }
                diw_ext = v240; wide_pf = g_wide && gameplay && line >= (g_ntsc ? 0x28 : 0x38);
                render_line(line, dst, NULL, 0);
                diw_ext = 0; wide_pf = 0;
                if (ocs_pal && line < panel_line + boff) memcpy(palette, keep, sizeof keep);
            }
            copper_run(line, 0xE2);
        } else {
            /* playfield: its copper list continues up to the bar section; bitplane DMA stays on */
            ctx_load(&pf); panel_running = 0; cop_v9 = v240;
            copper_run(line, (R(DDFSTOP) & 0xFC) - 2);
            if (visible) {
                if (ocs_pal) { memcpy(keep, palette, sizeof keep); ocsgfx_palette(palette); }
                diw_ext = v240; wide_pf = g_wide && gameplay;
                render_line(line, dst, NULL, 1);
                diw_ext = 0; wide_pf = 0;
                if (ocs_pal) memcpy(palette, keep, sizeof keep);
            }
            copper_run(line, 0xE2);
            ctx_save(&pf);
            if (dos_hud) continue;                              /* DOS HUD drawn after the frame */
            /* status bar on top, colour 0 transparent */
            ctx_load(&pn); panel_running = 1; cop_v9 = 0;
            copper_run(line - boff, (R(DDFSTOP) & 0xFC) - 2);
            if (visible && bar_n < BAR_MAX) {                   /* kept: drawn once the bar is complete */
                render_line(line - boff, bar_over[bar_n], bar_opq[bar_n], 0);
                bar_dst[bar_n++] = dst;
            }
            copper_run(line - boff, 0xE2);
            ctx_save(&pn);
        }
    }
    cop_stop_at = 0; panel_running = 0; cop_v9 = 0;
    if (bar_n) {
        /* outside = see-through pixels reachable from the bar's edges (2 = outside) */
        static int stack[BAR_MAX * CD32_FB_W];
        int sp = 0, w = g_fb_w;
        #define BAR_PUSH(yy, xx) do { if (bar_opq[yy][xx] == 0) { bar_opq[yy][xx] = 2; stack[sp++] = (yy) * CD32_FB_W + (xx); } } while (0)
        /* the bar's panels start a few lines down: the lines above them are see-through (the
           first one held a line of stray pixels). The portraits are cut out: colour 0 around the
           head shows the playfield, colour 0 closed in by the face stays black (below) */
        int off = (w - 320) / 2, top = -1;   /* (off: the bar is centred in the wide view) */
        for (int y = 1; y < bar_n && top < 0; y++) if (bar_opq[y][off + 40] == 1) top = y;
        if (top > 0) for (int y = 0; y < top; y++) memset(bar_opq[y], 0, (size_t)w);
        for (int x = 0; x < w; x++) { BAR_PUSH(0, x); BAR_PUSH(bar_n - 1, x); }
        for (int y = 0; y < bar_n; y++) { BAR_PUSH(y, 0); BAR_PUSH(y, w - 1); }
        while (sp) {
            int v = stack[--sp], y = v / CD32_FB_W, x = v % CD32_FB_W;
            if (y > 0) BAR_PUSH(y - 1, x);
            if (y < bar_n - 1) BAR_PUSH(y + 1, x);
            if (x > 0) BAR_PUSH(y, x - 1);
            if (x < w - 1) BAR_PUSH(y, x + 1);
        }
        #undef BAR_PUSH
        if (getenv("CHAOS_BARDUMP") && g_frame == strtoul(getenv("CHAOS_BARDUMP"), NULL, 10)) {
            FILE *f = fopen("/tmp/bar.ppm", "wb");
            fprintf(f, "P6 %d %d 255\n", w, bar_n);
            for (int y = 0; y < bar_n; y++) for (int x = 0; x < w; x++) {
                u32 c = bar_opq[y][x] == 1 ? bar_over[y][x] : bar_opq[y][x] == 2 ? 0xFF00FFu : 0x00FFFFu;
                fputc(c >> 16 & 255, f); fputc(c >> 8 & 255, f); fputc(c & 255, f);
            }
            fclose(f); printf("bar: %d lines, first at fb row %ld\n", bar_n, (long)((bar_dst[0] - g_fb) / CD32_FB_W));
        }
        for (int y = 0; y < bar_n; y++) {
            u32 *dst = bar_dst[y];
            for (int x = 0; x < w; x++) {
                if (bar_opq[y][x] == 2) continue;
                u32 a = bar_opq[y][x] == 1 ? bar_over[y][x] : 0xFF000000u;   /* (closed in: black) */
                if (g_hud_alpha >= 255) { dst[x] = a; continue; }
                u32 b = dst[x], al = (u32)g_hud_alpha, ia = 255 - al;          /* translucent status bar */
                dst[x] = 0xFF000000u | (((a >> 16 & 255) * al + (b >> 16 & 255) * ia) / 255) << 16
                       | (((a >> 8 & 255) * al + (b >> 8 & 255) * ia) / 255) << 8 | ((a & 255) * al + (b & 255) * ia) / 255;
            }
        }
    }
    if (getenv("CHAOS_VBLLOG") && g_frame % 50 == 0) printf("vbl f%lu %06X\n", (unsigned long)g_frame, rd32(0x106F4));
    if (getenv("CHAOS_PALDUMP") && g_frame % 100 == 0) { printf("a8c %06X ", rd32(0x3BF4Au + 0xA8C)); { const char *mf = getenv("CHAOS_MEMDUMP"); if (mf && g_frame == (getenv("CHAOS_MEMDUMPF") ? (unsigned long)atol(getenv("CHAOS_MEMDUMPF")) : 4300ul)) { FILE *f = fopen(mf, "wb"); u32 b0 = rd32(0x3BF4Au + 0xA8C) + 0xFA00; for (u32 i = 0; i < 0x10000; i++) fputc(rd8(b0 + i), f); fclose(f); } } printf("pal f%lu:", (unsigned long)g_frame); for (int i = 0; i < 256; i++) printf(" %06X", palette[i] & 0xFFFFFF); printf("\n"); }
    if (dos_hud) {                    /* in-game frame: DOS-style HUD over the playfield */
        int top = (g_ntsc ? 0x28 : 0x38) - FB_VSTART;   /* first playfield line ($847) */
        doshud_draw(g_fb + top * CD32_FB_W, v240 ? 240 : 200, g_hud_alpha);
    }
    {   /* in-game pause menu */
        extern int g_pause_active; extern void pause_overlay(u32 *, int, int);
        if (g_pause_active && gameplay) {
            int top = (g_ntsc ? 0x28 : 0x38) - FB_VSTART;
            pause_overlay(g_fb + top * CD32_FB_W, g_fb_w, v240 ? 240 : 200);
        }
    }
    frames_rendered++;
}

void chipset_init(void) {
    memset(regs, 0, sizeof regs);
    dmacon = intena = intreq = adkcon = 0;
    for (int i = 0; i < 256; i++) palette[i] = 0xFF000000u;
    R(DIWSTRT) = 0x2C81; R(DIWSTOP) = 0x2CC1; R(DDFSTRT) = 0x38; R(DDFSTOP) = 0xD0;
    R(BPLCON3) = 0x0C00;                       /* AGA reset value: PF2OF = 3 (offset 8) */
}
