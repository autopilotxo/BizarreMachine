/* Amiga AGA chipset emulation for the recompiled game: custom registers, blitter, copper,
   bitplane display (rendered per scanline at the end of each frame) and the two CIAs. */
#include "runtime.h"
#include "video.h"
#include "input.h"
#include "screen.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static u16 regs[0x100];               /* last value written to each custom register */
static u16 dmacon, intena, intreq, adkcon;
static u32 palette[256];              /* ARGB */
static u16 pal_hi[256], pal_lo[256];  /* 12-bit high / low nibbles as written */
static u32 cop1lc, cop2lc;
static int bzero_flag;
static int in_copper;                 /* register writes come from the copper, not the CPU */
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

/* a digital joystick as JOYxDAT shows it: right = bit 1, left = bit 9, down = bit 0 ^ bit 1, up = bit 8 ^ bit 9 */
static u16 joydat(int port) {
    u32 j = input_read_port(port);
    int r = j & JPF_JOY_RIGHT ? 1 : 0, l = j & JPF_JOY_LEFT ? 1 : 0, d = j & JPF_JOY_DOWN ? 1 : 0, u = j & JPF_JOY_UP ? 1 : 0;
    return (u16)(r << 1 | (r ^ d) | l << 9 | (l ^ u) << 8);
}

u32 custom_read(u32 reg, int size) {
    if (size == 4) return custom_read(reg, 2) << 16 | custom_read(reg + 2, 2);
    if (size == 1) { u16 w = (u16)custom_read(reg & ~1u, 2); return reg & 1 ? (w & 0xFF) : (w >> 8); }
    switch (reg) {
    case 0x002: return dmacon | (bzero_flag ? 0x2000 : 0);           /* DMACONR, blitter never busy */
    case 0x004: { u16 v = beam_vpos(); if (g_a500) return (v >> 8 & 1) | 0x8000; return (g_ntsc ? 0x3300 : 0x2300) | (v >> 8 & 1) | 0x8000; }  /* VPOSR: Alice PAL/NTSC, LOF */
    case 0x006: return (u16)((beam_vpos() & 0xFF) << 8 | (beam_hpos() & 0xFF));
    case 0x00A: return joydat(0);                                      /* JOY0DAT/JOY1DAT: port 0 = player 2 */
    case 0x00C: return joydat(1);
    case 0x010: return adkcon;
    case 0x016: return 0xFF00;                                         /* POTGOR: buttons up */
    case 0x01C: return intena;
    case 0x01E: return intreq | paula_pending_irq();
    case 0x07C: return g_a500 ? 0xFFFF : 0x00F8;                       /* DENISEID: none / Lisa (AGA) */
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
    case 0x09C: setclr(&intreq, (u16)v);
        /* the CPU raises the copper's interrupt itself after changing screens: taken at once */
        if (!in_copper && (v & 0x8010) == 0x8010 && chipset_irq_enabled(4)) host_copper_irq();
        if (!(v & 0x8000)) paula_write(-1, 0x9C, (u16)v);
        return;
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
            if ((input_read_port(1) & JPF_FIRE) || host_skip_fire()) v &= (u8)~0x80;
            if (input_read_port(0) & JPF_FIRE) v &= (u8)~0x40;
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
    if (g_trace && warned++ < 8) fprintf(stderr, "io: read%d from unmapped %06X (in %s)\n", size * 8, a, symbol_for(cpu.fn));
    return 0;
}
void io_write(u32 a, u32 v, int size) {
    if (a >= 0xDFF000 && a < 0xDFF200) { custom_write(a - 0xDFF000, v, size); return; }
    if (a >= 0xBFD000 && a < 0xBFF000) { cia_write(a, v); return; }
    static int warned;
    if (g_trace && warned++ < 8) fprintf(stderr, "io: write%d %08X to unmapped %06X (in %s)\n", size * 8, v, a, symbol_for(cpu.fn));
}

/* ---------------- copper + display ---------------- */
#define FB_HSTART 0x81
#define FB_VSTART 0x16                /* line of framebuffer row 0 */
long g_regdump_frame = -1;
static u32 cop_pc;
int g_view_top;                          /* framebuffer row at the top of the window */
static int cop_waiting, cop_done;
static int cop_hold;                    /* stopped at the end of line 255 */
static u16 cop_wait_v, cop_wait_h, cop_wait_vm, cop_wait_hm;
static void copper_start(u32 pc) { cop_pc = pc & (CHIP_SIZE - 2); cop_waiting = 0; cop_done = 0; cop_hold = 0; }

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
    if (cop_hold) { if (line == 255) return; cop_hold = 0; }
    while (!cop_done && guard++ < 8192) {
        if (cop_waiting) {
            if (!beam_reached(line, hp, cop_wait_v, cop_wait_h, cop_wait_vm, cop_wait_hm)) return;
            cop_waiting = 0;
            /* a WAIT for the end of line 255 ($FFDF, $FFE1): by the time the copper gets going again the
               8-bit line counter has wrapped, so what follows counts from line 256 */
            if (cop_wait_v == 0xFF && cop_wait_h >= 0xDC && line == 255) { cop_hold = 1; return; }
        }
        u16 w1 = rd16(cop_pc), w2 = rd16(cop_pc + 2);
        cop_pc += 4;
        if (!(w1 & 1)) {                                    /* MOVE */
            u32 reg = w1 & 0x1FE;
            if (reg == 0x88) { copper_start(cop1lc); continue; }
            if (reg == 0x8A) { copper_start(cop2lc); continue; }
            if (reg < 0x20) continue;
            if ((long)g_frame == g_regdump_frame) printf("  cop line %3d (run to h=%02X, wait %02X/%02X): MOVE %03X = %04X\n", line, hp, cop_wait_v, cop_wait_h, reg, w2);
            in_copper = 1; custom_write(reg, w2, 2); in_copper = 0;
        } else if (!(w2 & 1)) {                             /* WAIT */
            if (w1 == 0xFFFF && w2 == 0xFFFE) { cop_done = 1; return; }
            cop_wait_v = w1 >> 8; cop_wait_h = w1 & 0xFE;
            cop_wait_vm = (w2 >> 8) & 0x7F; cop_wait_hm = w2 & 0xFE;
            cop_waiting = 1;
        } else {                                            /* SKIP */
            if (beam_reached(line, hp, w1 >> 8, w1 & 0xFE, (w2 >> 8) & 0x7F, w2 & 0xFE)) cop_pc += 4;
        }
    }
}


/* draws one scanline with the current register state (fetching advances the bitplane pointers).
   opaque (optional) receives 1 for pixels whose colour index is not 0. */
static void render_line(int line, u32 *dst, u8 *opaque, int unused) {
    static u8 line_idx[1024];
    u32 bordercol;
    if (opaque) memset(opaque, 0, (size_t)SCREEN_FB_W);
        bordercol = (R(BPLCON3) & 0x20) ? 0xFF000000u : palette[0];
        u16 con0 = R(BPLCON0);
        int nplanes = (con0 >> 12) & 7; if (con0 & 0x10) nplanes = 8;
        int hires = con0 >> 15 & 1;
        int vstart = R(DIWSTRT) >> 8, vstop = R(DIWSTOP) >> 8;
        if (!(vstop & 0x80)) vstop |= 0x100;
        if (R(DIWHIGH)) { vstart |= (R(DIWHIGH) & 7) << 8; vstop = (R(DIWSTOP) >> 8) | ((R(DIWHIGH) >> 8) & 7) << 8; }
        int hstart = R(DIWSTRT) & 0xFF, hstop = (R(DIWSTOP) & 0xFF) | 0x100;
        int dma = (dmacon & 0x300) == 0x300;
        if (!dma || line < vstart || line >= vstop || nplanes == 0) {
            for (int x = 0; x < SCREEN_FB_W; x++) dst[x] = bordercol;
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
        int first_h = ddfstrt * 2 + 17;
        int dpf = con0 >> 10 & 1, ham = con0 >> 11 & 1;
        u16 con2 = R(BPLCON2), con3 = R(BPLCON3), con4 = R(BPLCON4);
        int xormask = con4 >> 8;
        int pf2of = (con3 >> 10) & 7; static const int ofs[8] = { 0, 2, 4, 8, 16, 32, 64, 128 };
        int ehb = nplanes == 6 && !ham && !dpf && !(con2 & 0x200);
        u32 hamc = palette[0];
        for (int x = 0; x < SCREEN_FB_W; x++) {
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


/* ---- hardware sprites (DMA), including AGA 32/64-pixel fetches, attached pairs and colour banks ---- */
static struct { int on, vstart, vstop, h, att; u8 row[64]; int width; } spr[8];
static void sprite_ctl(int n) {
    int step = (R(FMODE) >> 2 & 3) == 0 ? 2 : (R(FMODE) >> 2 & 3) == 3 ? 8 : 4;
    u32 p = ptr(0x120 + n * 4);
    u16 pos = rd16(p), ctl = rd16(p + (u32)step);
    setptr(0x120 + n * 4, p + (u32)step * 2);
    spr[n].vstart = pos >> 8 | (ctl & 4) << 6; spr[n].vstop = ctl >> 8 | (ctl & 2) << 7;
    spr[n].h = (pos & 0xFF) << 1 | (ctl & 1); spr[n].att = ctl >> 7 & 1; spr[n].on = 0;
}
static void sprites_line(int line, u32 *dst, const u8 *opaque, u32 *over) {
    if (line < 25) { for (int n = 0; n < 8; n++) spr[n].on = 0; return; }
    if ((dmacon & 0x220) != 0x220) return;
    if (line == 25) { for (int n = 0; n < 8; n++) sprite_ctl(n); return; }
    int step = (R(FMODE) >> 2 & 3) == 0 ? 2 : (R(FMODE) >> 2 & 3) == 3 ? 8 : 4, any = 0;
    for (int n = 0; n < 8; n++) {
        if (line == spr[n].vstop) { sprite_ctl(n); continue; }
        if (line == spr[n].vstart) spr[n].on = 1;
        if (!spr[n].on) continue;
        u32 p = ptr(0x120 + n * 4);
        for (int x = 0; x < step * 8; x++) {
            int a = mem[p + (u32)(x >> 3)] >> (7 - (x & 7)) & 1, b = mem[p + (u32)step + (u32)(x >> 3)] >> (7 - (x & 7)) & 1;
            spr[n].row[x] = (u8)(a | b << 1);
        }
        spr[n].width = step * 8; any = 1;
        setptr(0x120 + n * 4, p + (u32)step * 2);
    }
    if (!any) return;
    int border = (R(BPLCON3) & 2) && (R(BPLCON0) & 1), pri = R(BPLCON2) >> 3 & 7;
    int x0 = border ? 0 : (R(DIWSTRT) & 0xFF) - FB_HSTART, x1 = border ? SCREEN_FB_W : ((R(DIWSTOP) & 0xFF) | 0x100) - FB_HSTART;
    if (!border && (line < R(DIWSTRT) >> 8 || line >= ((R(DIWSTOP) >> 8) | (R(DIWSTOP) & 0x8000 ? 0 : 0x100)))) return;
    if (x0 < 0) x0 = 0;
    if (x1 > SCREEN_FB_W) x1 = SCREEN_FB_W;
    int even = (R(BPLCON4) >> 4 & 15) << 4, odd = (R(BPLCON4) & 15) << 4;
    for (int n = 7; n >= 0; n--) {                       /* sprite 0 in front */
        if (!spr[n].on) continue;
        if (!(n & 1) && spr[n + 1].on && spr[n + 1].att) continue;    /* drawn with its odd partner */
        int lo = n & 1 && spr[n].att && spr[n - 1].on ? n - 1 : -1;
        for (int x = 0; x < spr[n].width; x++) {
            int sx = spr[n].h - 0x80 + x, v = spr[n].row[x];
            if (n & 1 && spr[n].att) { int k = lo < 0 ? -1 : sx - (spr[lo].h - 0x80); v = v << 2 | (k >= 0 && k < spr[lo].width ? spr[lo].row[k] : 0); }
            if (!v || sx < x0 || sx >= x1) continue;
            if (n / 2 >= pri && opaque[sx]) continue;
            u32 c = palette[n & 1 && spr[n].att ? odd + v : (n & 1 ? odd : even) + (n / 2) * 4 + v];
            dst[sx] = c; if (over) over[sx] = c;
        }
    }
}

LineInfo g_line[SCREEN_FB_H];
u32 g_linepal[16][256];
u32 g_sprites[SCREEN_FB_W * SCREEN_FB_H];
static void note_line(int fy, int line) {
    static int np;
    if (fy == 0) np = 0;
    if (!np || memcmp(g_linepal[np - 1], palette, sizeof palette)) { if (np < 16) np++; memcpy(g_linepal[np - 1], palette, sizeof palette); }
    int v0 = R(DIWSTRT) >> 8, v1 = R(DIWSTOP) >> 8 | (R(DIWSTOP) & 0x8000 ? 0 : 0x100);
    g_line[fy].pal = (short)(np - 1);
    g_line[fy].on = (dmacon & 0x300) == 0x300 && (R(BPLCON0) & 0x7010) && line >= v0 && line < v1;
    g_line[fy].vstart = (short)v0;
}
void chipset_render_frame(void) {
    memset(g_sprites, 0, sizeof g_sprites);
    static u32 scratch[SCREEN_FB_W];
    static u8 opaque[SCREEN_FB_W];
    int first = -1, last = 0;                               /* lines with a picture */
    copper_start(cop1lc);
    if ((dmacon & 0x280) != 0x280) cop_done = 1;            /* copper DMA off */
    for (int line = 0; line < LINES_PER_FRAME; line++) {
        int fy = line - FB_VSTART;
        int visible = fy >= 0 && fy < SCREEN_FB_H;
        u32 *dst = visible ? g_fb + fy * SCREEN_FB_W : scratch;
        copper_run(line, (R(DDFSTOP) & 0xFC) - 2);          /* writes at/after DDFSTOP miss this line's modulo add */
        if ((long)g_frame == g_regdump_frame) {
            static u16 last[9]; u16 now[9] = { R(BPLCON0), R(BPLCON1), R(DDFSTRT), R(DDFSTOP), R(DIWSTRT), R(DIWSTOP), R(FMODE), R(BPL1MOD), dmacon };
            if (memcmp(now, last, sizeof now) || line == 0)
                printf("line %3d: BPLCON0=%04X CON1=%04X DDF=%02X-%02X DIW=%04X-%04X FMODE=%04X MOD=%04X/%04X CON2=%04X CON3=%04X CON4=%04X DMA=%04X PT1=%06X %06X %06X %06X %06X %06X %06X %06X\n",
                       line, now[0], now[1], now[2], now[3], now[4], now[5], now[6], now[7], R(BPL2MOD), R(BPLCON2), R(BPLCON3), R(BPLCON4), dmacon, ptr(0xE0), ptr(0xE4), ptr(0xE8), ptr(0xEC), ptr(0xF0), ptr(0xF4), ptr(0xF8), ptr(0xFC));
            memcpy(last, now, sizeof now);
        }
        if ((dmacon & 0x300) == 0x300 && (R(BPLCON0) & 0x7010) && line >= R(DIWSTRT) >> 8 && line < (R(DIWSTOP) >> 8 | (R(DIWSTOP) & 0x8000 ? 0 : 0x100))) { if (first < 0) first = line; last = line; }
        render_line(line, dst, opaque, 0);                  /* (also off screen: fetching advances the pointers) */
        if (visible) note_line(fy, line);
        sprites_line(line, dst, opaque, visible ? g_sprites + fy * SCREEN_FB_W : NULL);
        copper_run(line, 0xE2);
    }
    /* the visible part: the split screen is 267 lines high, the menus and pictures 200: centred */
    if (first >= 0 && last - first >= 150) {
        int top = (first + last + 1 - SCREEN_VIEW_H + 1) / 2 - FB_VSTART;
        g_view_top = top < 0 ? 0 : top > SCREEN_FB_H - SCREEN_VIEW_H ? SCREEN_FB_H - SCREEN_VIEW_H : top;
    }
}

/* interrupts raised by the copper: returns and clears nothing, the handlers acknowledge them */
u16 chipset_pending(void) { return intreq; }
void chipset_raise(u16 bits) { intreq |= bits; }
u32 chipset_cop1lc(void) { return cop1lc; }
void chipset_set_cop(u32 a) { cop1lc = cop2lc = a; }

void chipset_init(void) {
    memset(regs, 0, sizeof regs);
    dmacon = intena = intreq = adkcon = 0;
    for (int i = 0; i < 256; i++) palette[i] = 0xFF000000u;
    R(DIWSTRT) = 0x2C81; R(DIWSTOP) = 0x2CC1; R(DDFSTRT) = 0x38; R(DDFSTOP) = 0xD0;
    R(BPLCON3) = 0x0C00;                       /* AGA reset values: PF2OF = 3 (offset 8), */
    R(BPLCON4) = 0x0011;                       /* sprite colours from 16 */
    R(BPLCON2) = 0x0024;                       /* as the system leaves it: sprites in front (the A500 version counts on it) */
    cop1lc = cop2lc = 0; g_view_top = 0;
    memset(g_line, 0, sizeof g_line); memset(g_sprites, 0, sizeof g_sprites);
}
