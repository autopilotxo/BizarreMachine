/* A small 68020 interpreter, for two jobs:
   - code the static recompiler didn't find (routines reached only through level scripts or data):
     dispatch() runs it from here instead of stopping the game;
   - checking the recompiler: with --interpret the whole game runs through this file, which decodes
     the instruction words itself, and must give the same result as the generated C.
   Calling convention as for the generated routines: esp = stack pointer on entry (at the return
   address); the C function returns when that address has been popped. */
#include "runtime.h"
#include "hooks.h"
#include "program.h"
#include <stdio.h>

int g_interpret;                       /* --interpret: never use the generated code */
int dispatch_known(u32 addr);

static u32 pc;                         /* only valid inside one call of interp68k: saved around calls */
static inline u16 fetch16(void) { u16 v = rd16(pc); pc += 2; return v; }
static inline u32 fetch32(void) { u32 v = rd32(pc); pc += 4; return v; }

typedef struct { int kind; u32 v; } EA;      /* 0 = Dn, 1 = An, 2 = memory address, 3 = immediate */
static int ncyc;                              /* same estimate as tools/m68k2c.py cycles() */

static u32 index_ea(u32 base) {
    u16 w = fetch16();
    u32 ix = w >> 15 ? cpu.a[(w >> 12) & 7] : cpu.d[(w >> 12) & 7];
    if (!(w & 0x800)) ix = (u32)(s16)ix;
    ix <<= (w >> 9) & 3;
    if (!(w & 0x100)) return base + ix + (u32)(s8)w;
    u32 bd = 0, od = 0;
    if (((w >> 4) & 3) == 2) bd = (u32)(s16)fetch16(); else if (((w >> 4) & 3) == 3) bd = fetch32();
    if (w & 0x80) base = 0;
    if (w & 0x40) ix = 0;
    int iis = w & 7;
    if (!iis) return base + bd + ix;
    if ((iis & 3) == 2) od = (u32)(s16)fetch16(); else if ((iis & 3) == 3) od = fetch32();
    return iis & 4 ? rd32(base + bd) + ix + od : rd32(base + bd + ix) + od;
}

/* sz: 1, 2, 4 (step of (An)+ and -(An), size of an immediate) */
static EA ea(int mode, int r, int sz) {
    EA e = { 2, 0 };
    int step = sz == 1 && r == 7 ? 2 : sz;
    switch (mode) {
    case 0: e.kind = 0; e.v = (u32)r; return e;
    case 1: e.kind = 1; e.v = (u32)r; return e;
    case 2: e.v = cpu.a[r]; break;
    case 3: e.v = cpu.a[r]; cpu.a[r] += (u32)step; break;
    case 4: cpu.a[r] -= (u32)step; e.v = cpu.a[r]; break;
    case 5: e.v = cpu.a[r] + (u32)(s16)fetch16(); break;
    case 6: e.v = index_ea(cpu.a[r]); break;
    default:
        switch (r) {
        case 0: e.v = (u32)(s16)fetch16(); break;
        case 1: e.v = fetch32(); break;
        case 2: { u32 b = pc; e.v = b + (u32)(s16)fetch16(); break; }
        case 3: { u32 b = pc; e.v = index_ea(b); break; }
        case 4: e.kind = 3; e.v = sz == 4 ? fetch32() : sz == 2 ? fetch16() : (u32)(fetch16() & 0xFF); if (sz == 4) ncyc += 2; return e;
        default: fatal("interpreter: bad address mode at %06X", pc - 2);
        }
    }
    ncyc += 4;
    return e;
}
static u32 get(EA e, int sz) {
    u32 v = e.kind == 0 ? cpu.d[e.v] : e.kind == 1 ? cpu.a[e.v] : e.kind == 3 ? e.v : sz == 1 ? rd8(e.v) : sz == 2 ? rd16(e.v) : rd32(e.v);
    return sz == 1 ? v & 0xFF : sz == 2 ? v & 0xFFFF : v;
}
static void put(EA e, int sz, u32 v) {
    if (e.kind == 0) { if (sz == 1) SETB(cpu.d[e.v], v); else if (sz == 2) SETW(cpu.d[e.v], v); else cpu.d[e.v] = v; }
    else if (e.kind == 1) cpu.a[e.v] = v;
    else if (sz == 1) wr8(e.v, v); else if (sz == 2) wr16(e.v, v); else wr32(e.v, v);
}
static void flog(u32 v, int sz) { if (sz == 1) FLOG8(v); else if (sz == 2) FLOG16(v); else FLOG32(v); }
static u32 add(u32 s, u32 d, int sz) { return sz == 1 ? ADD8((u8)s, (u8)d) : sz == 2 ? ADD16((u16)s, (u16)d) : ADD32(s, d); }
static u32 sub(u32 s, u32 d, int sz) { return sz == 1 ? SUB8((u8)s, (u8)d) : sz == 2 ? SUB16((u16)s, (u16)d) : SUB32(s, d); }
static void cmp(u32 s, u32 d, int sz) { if (sz == 1) CMP8((u8)s, (u8)d); else if (sz == 2) CMP16((u16)s, (u16)d); else CMP32(s, d); }
static int cond(int c) {
    switch (c) {
    case 0: return 1; case 1: return 0;
    case 2: return !cpu.c && !cpu.z; case 3: return cpu.c || cpu.z;
    case 4: return !cpu.c; case 5: return cpu.c; case 6: return !cpu.z; case 7: return cpu.z;
    case 8: return !cpu.v; case 9: return cpu.v; case 10: return !cpu.n; case 11: return cpu.n;
    case 12: return cpu.n == cpu.v; case 13: return cpu.n != cpu.v;
    case 14: return !cpu.z && cpu.n == cpu.v; default: return cpu.z || cpu.n != cpu.v;
    }
}
static u32 shift(int type, int left, int bits, u32 v, int n) {
    switch (type << 1 | left) {
    case 0: return SHIFT_ASR(bits, v, n); case 1: return SHIFT_ASL(bits, v, n);
    case 2: return SHIFT_LSR(bits, v, n); case 3: return SHIFT_LSL(bits, v, n);
    case 4: return SHIFT_ROXR(bits, v, n); case 5: return SHIFT_ROXL(bits, v, n);
    case 6: return SHIFT_ROR(bits, v, n); default: return SHIFT_ROL(bits, v, n);
    }
}
static int popcount(u32 v) { int n = 0; for (; v; v >>= 1) n += v & 1; return n; }

static void bad(u32 a) { fatal("interpreter: unknown instruction at %06X", a); }

/* a call: runs the routine and returns 1 if it came back to `ret` normally */
static int call(u32 target, u32 ret) {
    u32 keep = pc, sp = cpu.a[7];
    PUSH32(ret);
    dispatch(target);
    pc = keep;
    if (cpu.a[7] == sp) return 1;
    if (cpu.a[7] < sp) call_check_fail(sp, ret);
    return 0;                                   /* unwound past us */
}
#define CYCLES() (cpu.cyc += ((u32)ncyc * g_cyc_mul) >> 4)
static void tick(void) { u32 keep = pc; TICK(); pc = keep; }

static void run(u32 addr, u32 esp) {
    static const u8 SZ[4] = { 1, 2, 4, 0 };
    u32 pfn = cpu.fn; cpu.fn = addr;
    pc = addr;
    for (;;) {
        u32 a = pc;
        if (a == I(0x188BC)) { host_original_disk(); pc = I(0x191A4); continue; }   /* tools/patches.txt */
        u16 op = fetch16();
        int m = (op >> 3) & 7, r = op & 7, x = (op >> 9) & 7, s2 = (op >> 6) & 3, sz = SZ[s2];
        ncyc = 4;
        switch (op >> 12) {
        case 0x0:
            if ((op & 0x138) == 0x108) bad(a);                      /* movep */
            if (op & 0x100 || (op & 0xF00) == 0x800) {              /* bit operations */
                int stat = !(op & 0x100);
                u32 bit = stat ? fetch16() : cpu.d[x];
                EA e = ea(m, r, 1);
                if (m == 0) { u32 k = 1u << (bit & 31); cpu.z = !(cpu.d[r] & k);
                    if (s2 == 1) cpu.d[r] ^= k; else if (s2 == 2) cpu.d[r] &= ~k; else if (s2 == 3) cpu.d[r] |= k; }
                else { u8 k = (u8)(1u << (bit & 7)), v = (u8)get(e, 1); cpu.z = !(v & k);
                    if (s2 == 1) v ^= k; else if (s2 == 2) v &= (u8)~k; else if (s2 == 3) v |= k;
                    if (s2) put(e, 1, v); }
                CYCLES(); break;
            }
            if (sz == 0) bad(a);
            {   u32 im = sz == 4 ? fetch32() : sz == 2 ? fetch16() : (u32)(fetch16() & 0xFF);
                if (sz == 4) ncyc += 2;
                if (m == 7 && r == 4) {                             /* to CCR / SR */
                    u16 v = sz == 1 ? get_ccr() : get_sr();
                    v = (u16)(x == 0 ? v | im : x == 1 ? v & im : v ^ im);
                    if (sz == 1) set_ccr(v); else set_sr(v);
                    CYCLES(); break;
                }
                EA e = ea(m, r, sz); u32 d = get(e, sz);
                switch (x) {
                case 0: d |= im; flog(d, sz); put(e, sz, d); break;
                case 1: d &= im; flog(d, sz); put(e, sz, d); break;
                case 2: d = sub(im, d, sz); put(e, sz, d); break;
                case 3: d = add(im, d, sz); put(e, sz, d); break;
                case 5: d ^= im; flog(d, sz); put(e, sz, d); break;
                case 6: cmp(im, d, sz); break;
                default: bad(a);
                }
            }
            CYCLES(); break;
        case 0x1: case 0x2: case 0x3: {                              /* move */
            sz = (op >> 12) == 1 ? 1 : (op >> 12) == 3 ? 2 : 4;
            u32 v = get(ea(m, r, sz), sz);
            int dm = (op >> 6) & 7;
            if (dm == 1) { cpu.a[x] = sz == 2 ? (u32)(s16)v : v; CYCLES(); break; }
            EA d = ea(dm, x, sz);
            put(d, sz, v); flog(v, sz); CYCLES(); break; }
        case 0x4:
            if ((op & 0x1C0) == 0x1C0) {                             /* lea */
                cpu.a[x] = ea(m, r, 4).v; CYCLES(); break; }
            if ((op & 0xFF8) == 0x840) { u32 v = cpu.d[r]; v = v >> 16 | v << 16; cpu.d[r] = v; FLOG32(v); CYCLES(); break; }
            if ((op & 0xFC0) == 0x840) { u32 v = ea(m, r, 4).v; PUSH32(v); CYCLES(); break; }
            if ((op & 0xFF8) == 0x880) { SETW(cpu.d[r], (u16)(s16)(s8)cpu.d[r]); FLOG16(cpu.d[r]); CYCLES(); break; }
            if ((op & 0xFF8) == 0x8C0) { cpu.d[r] = (u32)(s32)(s16)cpu.d[r]; FLOG32(cpu.d[r]); CYCLES(); break; }
            if ((op & 0xB80) == 0x880) {                             /* movem */
                u16 bits = fetch16(); int l = op & 0x40 ? 4 : 2, load = op & 0x400;
                ncyc += 4 * popcount(bits);
                if (m == 4) {
                    ncyc += 4;
                    for (int k = 0; k < 16; k++) if (bits >> k & 1) {    /* bit 0 = a7 ... bit 15 = d0 */
                        u32 v = k < 8 ? cpu.a[7 - k] : cpu.d[15 - k];
                        cpu.a[r] -= (u32)l; if (l == 4) wr32(cpu.a[r], v); else wr16(cpu.a[r], v);
                    }
                    CYCLES(); break;
                }
                u32 p = m == 3 ? cpu.a[r] : ea(m, r, l).v;
                if (m == 3) ncyc += 4;
                for (int k = 0; k < 16; k++) if (bits >> k & 1) {
                    u32 *g = k < 8 ? &cpu.d[k] : &cpu.a[k - 8];
                    if (load) { u32 v = l == 4 ? rd32(p) : (u32)(s16)rd16(p); p += (u32)l; if (m == 3) cpu.a[r] = p; *g = v; }
                    else { if (l == 4) wr32(p, *g); else wr16(p, *g); p += (u32)l; }
                }
                CYCLES(); break;
            }
            switch (op) {
            case 0x4AFC: CYCLES(); game_assert(a); continue;
            case 0x4E71: CYCLES(); continue;
            case 0x4E73: CYCLES(); cpu.a[7] += 6; cpu.fn = pfn; return;
            case 0x4E75: {
                ncyc += 6; CYCLES();
                u32 t = rd32(cpu.a[7]); cpu.a[7] += 4;
                if (cpu.a[7] > esp) { cpu.fn = pfn; return; }
                if (!g_interpret && dispatch_known(t)) { cpu.fn = pfn; dispatch_esp(t, esp); return; }
                pc = t; continue; }
            }
            if ((op & 0xFF8) == 0xE50) { s16 d = (s16)fetch16(); cpu.a[7] -= 4; wr32(cpu.a[7], cpu.a[r]); cpu.a[r] = cpu.a[7]; cpu.a[7] += (u32)(s32)d; CYCLES(); break; }
            if ((op & 0xFF8) == 0xE58) { cpu.a[7] = cpu.a[r]; cpu.a[r] = rd32(cpu.a[7]); cpu.a[7] += 4; CYCLES(); break; }
            if ((op & 0xF80) == 0xE80) {                             /* jsr / jmp */
                u32 t = ea(m, r, 4).v;
                if (!(op & 0x40)) { ncyc += 6; CYCLES(); if (!call(t, pc)) { cpu.fn = pfn; return; } break; }
                CYCLES();
                if (!g_interpret && dispatch_known(t)) { cpu.fn = pfn; dispatch_esp(t, esp); return; }
                pc = t; break;
            }
            if ((op & 0xFC0) == 0x0C0) { EA e = ea(m, r, 2); put(e, 2, get_sr()); CYCLES(); break; }
            if ((op & 0xFC0) == 0x4C0) { set_ccr(get(ea(m, r, 2), 2)); CYCLES(); break; }
            if ((op & 0xFC0) == 0x6C0) { set_sr(get(ea(m, r, 2), 2)); CYCLES(); break; }
            if (sz == 0) bad(a);
            {   EA e = ea(m, r, sz);
                switch (op >> 8 & 15) {
                case 0x2: put(e, sz, 0); cpu.n = 0; cpu.z = 1; cpu.v = cpu.c = 0; break;
                case 0x4: put(e, sz, sub(get(e, sz), 0, sz)); break;
                case 0x6: { u32 v = ~get(e, sz); flog(v, sz); put(e, sz, v); break; }
                case 0xA: flog(get(e, sz), sz); break;
                default: bad(a);
                }
            }
            CYCLES(); break;
        case 0x5:
            if (sz == 0) {
                int c = (op >> 8) & 15;
                if (m == 1) {                                        /* dbcc */
                    u32 b = pc; s16 d = (s16)fetch16(); CYCLES();
                    if (!cond(c)) { u16 n = (u16)(cpu.d[r] - 1); SETW(cpu.d[r], n); if (n != 0xFFFF) { tick(); pc = b + (u32)(s32)d; } }
                    break;
                }
                EA e = ea(m, r, 1); put(e, 1, cond(c) ? 0xFF : 0); CYCLES(); break;
            } else {
                u32 q = x ? (u32)x : 8;
                if (sz == 4) ncyc += 2;
                if (m == 1) { if (op & 0x100) cpu.a[r] -= q; else cpu.a[r] += q; CYCLES(); break; }
                EA e = ea(m, r, sz); u32 d = get(e, sz);
                put(e, sz, op & 0x100 ? sub(q, d, sz) : add(q, d, sz)); CYCLES(); break;
            }
        case 0x6: {                                                  /* bra / bsr / bcc */
            u32 b = pc; s32 d = (s8)op; int c = (op >> 8) & 15;
            if (d == 0) d = (s16)fetch16(); else if (d == -1) d = (s32)fetch32();
            u32 t = b + (u32)d;
            if (c == 1) { ncyc += 6; CYCLES(); if (!call(t, pc)) { cpu.fn = pfn; return; } break; }
            CYCLES();
            if (c == 0 || cond(c)) { if (t <= a) tick(); pc = t; }
            break; }
        case 0x7: cpu.d[x] = (u32)(s32)(s8)op; FLOG32(cpu.d[x]); CYCLES(); break;
        case 0x8: case 0xC:
            if (s2 == 3) {                                           /* div / mul */
                u16 v = (u16)get(ea(m, r, 2), 2);
                if (op >> 12 == 8) { ncyc += 40; CYCLES(); if (op & 0x100) DIVS(&cpu.d[x], v, a); else DIVU(&cpu.d[x], v, a); }
                else { ncyc += 24; CYCLES(); cpu.d[x] = op & 0x100 ? (u32)((s32)(s16)v * (s32)(s16)cpu.d[x]) : (u32)v * (u32)(u16)cpu.d[x]; FLOG32(cpu.d[x]); }
                break;
            }
            if (op >> 12 == 0xC && (op & 0x130) == 0x100 && (op & 0xF8) != 0) {
                int k = op & 0xF8; u32 t;                            /* exg */
                if (k == 0x40) { t = cpu.d[x]; cpu.d[x] = cpu.d[r]; cpu.d[r] = t; CYCLES(); break; }
                if (k == 0x48) { t = cpu.a[x]; cpu.a[x] = cpu.a[r]; cpu.a[r] = t; CYCLES(); break; }
                if (k == 0x88) { t = cpu.d[x]; cpu.d[x] = cpu.a[r]; cpu.a[r] = t; CYCLES(); break; }
            }
            if ((op & 0x1F0) == 0x100) {                             /* abcd / sbcd */
                EA s = ea(m == 1 ? 4 : 0, r, 1), d = ea(m == 1 ? 4 : 0, x, 1); ncyc = 4;
                u8 v = (u8)get(s, 1), w = (u8)get(d, 1);
                put(d, 1, op >> 12 == 0xC ? ABCD8(v, w) : SBCD8(v, w)); CYCLES(); break; }
            if ((op & 0x130) == 0x100 && m < 2) bad(a);              /* pack / unpk */
            {   EA e = ea(m, r, sz); u32 v = get(e, sz), d = cpu.d[x];
                v = op >> 12 == 8 ? v | d : v & d; flog(v, sz);
                if (op & 0x100) put(e, sz, v); else { EA q = { 0, (u32)x }; put(q, sz, v); } }
            CYCLES(); break;
        case 0x9: case 0xD: {
            int isadd = op >> 12 == 0xD;
            if (s2 == 3) {                                           /* adda / suba */
                int l = op & 0x100 ? 4 : 2; u32 v = get(ea(m, r, l), l); if (l == 2) v = (u32)(s16)v;
                if (isadd) cpu.a[x] += v; else cpu.a[x] -= v; CYCLES(); break; }
            if ((op & 0x130) == 0x100) {                             /* addx / subx */
                if (m == 1) bad(a);
                u32 v = cpu.d[r], d = cpu.d[x], q;
                if (isadd) q = sz == 1 ? ADDX8((u8)v, (u8)d) : sz == 2 ? ADDX16((u16)v, (u16)d) : ADDX32(v, d);
                else q = sz == 1 ? SUBX8((u8)v, (u8)d) : sz == 2 ? SUBX16((u16)v, (u16)d) : SUBX32(v, d);
                EA e = { 0, (u32)x }; put(e, sz, q); CYCLES(); break; }
            EA e = ea(m, r, sz); u32 v = get(e, sz), d = cpu.d[x];
            if (op & 0x100) put(e, sz, isadd ? add(d, v, sz) : sub(d, v, sz));
            else { EA q = { 0, (u32)x }; put(q, sz, isadd ? add(v, d, sz) : sub(v, d, sz)); }
            CYCLES(); break; }
        case 0xB:
            if (s2 == 3) { int l = op & 0x100 ? 4 : 2; u32 v = get(ea(m, r, l), l); if (l == 2) v = (u32)(s16)v; CMP32(v, cpu.a[x]); CYCLES(); break; }
            if ((op & 0x138) == 0x108) {                             /* cmpm */
                u32 v = get(ea(3, r, sz), sz), d = get(ea(3, x, sz), sz); ncyc = 4; cmp(v, d, sz); CYCLES(); break; }
            {   EA e = ea(m, r, sz); u32 v = get(e, sz);
                if (op & 0x100) { v ^= cpu.d[x]; flog(v, sz); put(e, sz, v); } else cmp(v, cpu.d[x], sz); }
            CYCLES(); break;
        case 0xE:
            if (s2 == 3) {
                if (op & 0x800) bad(a);                              /* bit fields */
                EA e = ea(m, r, 2); put(e, 2, shift(x & 3, op >> 8 & 1, 16, get(e, 2), 1)); CYCLES(); break; }
            {   int n = op & 0x20 ? (int)(cpu.d[x] & 63) : x ? x : 8;
                if (!(op & 0x20) && sz == 4) ncyc += 2;
                EA e = { 0, (u32)r }; put(e, sz, shift(m & 3, op >> 8 & 1, sz * 8, get(e, sz), n)); }
            CYCLES(); break;
        default: bad(a);
        }
    }
}

void interp68k(u32 addr, u32 esp) {              /* may be entered from an interrupt inside another run */
    u32 p = pc; int n = ncyc;
    run(addr, esp);
    pc = p; ncyc = n;
}
