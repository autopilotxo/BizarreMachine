/* Static recompiler: a 68k program -> C. See translate.h.

   Which bytes are instructions and where routines start was worked out beforehand (tools/makemaps.py); the map files
   hold only that, the names of known routines and the port's own changes ("P" lines). The instructions themselves are
   read from the player's copy of the game. Each routine becomes a C function working on the CPU state `cpu` and on
   emulated memory; calls push the real return address, indirect jumps go through dispatch(). */
#include "translate.h"
#include "rnc.h"
#include <capstone/capstone.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int16_t s16;

/* ---- state of one run ---- */
static jmp_buf fail; static char *errbuf; static size_t errsize;
static u8 *img; static size_t img_n;
static u8 *is_reloc, *is_code, *is_func, *in_body, *is_target;      /* per address */
static cs_insn **insn;                                              /* per address, on demand */
static csh cs;
static u32 IMG; static char prefix[4]; static int ce1;
typedef struct { u32 a; char *s; int kind; u32 old; int used; } Patch;   /* kind: 'b' before, 'a' after, 'c' constant, 'w' constant if wide */
static Patch *patches; static int npatches;
typedef struct { u32 a; char *s; } Name;
static Name *names; static int nnames;

static void die(const char *fmt, ...) { va_list v; va_start(v, fmt); vsnprintf(errbuf, errsize, fmt, v); va_end(v); longjmp(fail, 1); }

/* strings live until the end of the run */
typedef struct Pool { struct Pool *next; size_t used; char data[1 << 20]; } Pool;
static Pool *pool;
static void *grab(size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (!pool || pool->used + n > sizeof pool->data) { Pool *p = malloc(sizeof *p); if (!p) die("out of memory"); p->next = pool; p->used = 0; pool = p; }
    char *r = pool->data + pool->used; pool->used += n; return r;
}
static const char *F(const char *fmt, ...) {
    va_list v; va_start(v, fmt); char b[8192]; int n = vsnprintf(b, sizeof b, fmt, v); va_end(v);
    if (n >= (int)sizeof b) die("line too long");
    return memcpy(grab((size_t)n + 1), b, (size_t)n + 1);
}

static u32 W(u32 o) { return (u32)img[o] << 8 | img[o + 1]; }
static u32 L(u32 o) { return W(o) << 16 | W(o + 2); }
static int SW(u32 o) { return (s16)W(o); }

/* ---- instructions ---- */
static cs_insn *dis(u32 a) {
    if (insn[a]) return insn[a];
    u8 b[12] = { 0 }; for (int i = 0; i < 12 && a + (u32)i < img_n; i++) b[i] = img[a + (u32)i];
    if ((W(a) & 0xF1F0) == 0x8100) b[0] |= 0x40;                    /* sbcd: capstone gets its length wrong; abcd stands in */
    cs_insn *i = NULL;
    if (cs_disasm(cs, b, 12, a, 1, &i) != 1) die("%06X: not an instruction", a);
    return insn[a] = i;
}
#define M(i) (&(i)->detail->m68k)
#define OP(i, k) (&(i)->detail->m68k.operands[k])
static const char *base_of(const cs_insn *i) {
    char b[32]; snprintf(b, sizeof b, "%s", i->mnemonic); char *d = strchr(b, '.'); if (d) *d = 0;
    return F("%s", b);
}
static int is(const char *b, const char *list) {                    /* b is one of the words of list */
    size_t n = strlen(b);
    for (const char *p = list; (p = strstr(p, b)); p += n) if ((p == list || p[-1] == ' ') && (p[n] == ' ' || !p[n])) return 1;
    return 0;
}
static const char *cond(const char *c) {
    static const char *const t[][2] = { { "t", "1" }, { "f", "0" }, { "hi", "(!cpu.c && !cpu.z)" }, { "ls", "(cpu.c || cpu.z)" }, { "cc", "(!cpu.c)" },
        { "cs", "(cpu.c)" }, { "ne", "(!cpu.z)" }, { "eq", "(cpu.z)" }, { "vc", "(!cpu.v)" }, { "vs", "(cpu.v)" }, { "pl", "(!cpu.n)" }, { "mi", "(cpu.n)" },
        { "ge", "(cpu.n == cpu.v)" }, { "lt", "(cpu.n != cpu.v)" }, { "gt", "(!cpu.z && cpu.n == cpu.v)" }, { "le", "(cpu.z || cpu.n != cpu.v)" }, { "ra", "1" } };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (!strcmp(t[i][0], c)) return t[i][1];
    return NULL;
}
static const char *TY(char sz) { return sz == 'b' ? "u8" : sz == 'w' ? "u16" : "u32"; }
static int BI(char sz) { return sz == 'b' ? 8 : sz == 'w' ? 16 : 32; }
static int NB(char sz) { return sz == 'b' ? 1 : sz == 'w' ? 2 : 4; }
static int isA(int r) { return r >= M68K_REG_A0 && r <= M68K_REG_A7; }
static const char *reg(int r) {
    if (r >= M68K_REG_D0 && r <= M68K_REG_D7) return F("cpu.d[%d]", r - M68K_REG_D0);
    if (isA(r)) return F("cpu.a[%d]", r - M68K_REG_A0);
    die("register %d", r); return NULL;
}
static const char *fname(u32 a) { return F("%s%06X", prefix, a); }

/* constant v of the instruction at a, changed if the port says so. fmt: 0 = 0xNu, 1 = (N) signed, else a C type */
static const char *fmtv(int64_t v, const char *fmt) {
    if (!strcmp(fmt, "u")) return F("0x%Xu", (u32)v);
    if (!strcmp(fmt, "d")) return F("(%d)", (int)v);
    return F("(%s)0x%X", fmt, (u32)v);
}
static const char *pv(u32 a, int64_t v, const char *fmt) {
    Patch *w = NULL, *c = NULL;
    for (int i = 0; i < npatches; i++) if (patches[i].a == a && patches[i].old == (u32)v) { if (patches[i].kind == 'w') w = &patches[i]; if (patches[i].kind == 'c') c = &patches[i]; }
    const char *base = fmtv(v, fmt);
    if (c) {
        c->used = 1;
        char tag[16] = ""; unsigned n1 = 0, n2 = 0; int k = sscanf(c->s, "%x %15s", &n1, tag);
        if (!strcmp(tag, "@ocs")) base = F("(g_ocs_graphics ? %s : %s)", fmtv(n1, fmt), base);
        else {
            n2 = n1; if (k > 1) n2 = (unsigned)strtoul(tag, NULL, 16);
            if (!ce1) base = fmtv(n1, fmt);
            else if (n1 == n2) base = F("(g_tall ? %s : %s)", fmtv(n1, fmt), base);
            else base = F("(g_tall == 2 ? %s : g_tall ? %s : %s)", fmtv(n2, fmt), fmtv(n1, fmt), base);
        }
    }
    if (w) {
        w->used = 1;
        const char *x = w->s[0] == '{' ? F("%.*s", (int)strlen(w->s) - 2, w->s + 1) : fmtv((int64_t)strtoul(w->s, NULL, 16), fmt);
        base = F("(g_wide ? %s : %s)", x, base);
    }
    return base;
}

static int fmt_mode(int m) {                                        /* modes with an extension word */
    return m == M68K_AM_AREGI_INDEX_8_BIT_DISP || m == M68K_AM_AREGI_INDEX_BASE_DISP || m == M68K_AM_MEMI_POST_INDEX || m == M68K_AM_MEMI_PRE_INDEX ||
           m == M68K_AM_PCI_INDEX_8_BIT_DISP || m == M68K_AM_PCI_INDEX_BASE_DISP || m == M68K_AM_PC_MEMI_POST_INDEX || m == M68K_AM_PC_MEMI_PRE_INDEX;
}
static u32 ext_len(const cs_m68k_op *op, char sz, u32 o) {
    static const u8 n[4] = { 0, 0, 2, 4 };
    if (op->type == M68K_OP_IMM) return sz == 'l' ? 4 : 2;
    if (op->type != M68K_OP_MEM) return 0;
    int m = op->address_mode;
    if (fmt_mode(m)) { u32 w = W(o); return w & 0x100 ? 2u + n[w >> 4 & 3] + n[w & 3] : 2; }
    if (m == M68K_AM_REGI_ADDR_DISP || m == M68K_AM_PCI_DISP || m == M68K_AM_ABSOLUTE_DATA_SHORT) return 2;
    return m == M68K_AM_ABSOLUTE_DATA_LONG ? 4 : 0;
}
static int basereg(const cs_m68k_op *op) {
    int m = op->address_mode;
    return m == M68K_AM_REGI_ADDR || m == M68K_AM_REGI_ADDR_POST_INC || m == M68K_AM_REGI_ADDR_PRE_DEC ? (int)op->reg : (int)op->mem.base_reg;
}

/* ---- code for one instruction ---- */
static struct { cs_insn *i; u32 a; const char *b; char sz; int nops, tmp; u32 ext[4]; char *line; size_t n, cap; } c;
static void emit(const char *fmt, ...) {
    va_list v; va_start(v, fmt); char b[8192]; int n = vsnprintf(b, sizeof b, fmt, v); va_end(v);
    if (n >= (int)sizeof b) die("line too long");
    if (c.n + (size_t)n + 2 > c.cap) { c.cap = (c.cap + (size_t)n) * 2 + 4096; c.line = realloc(c.line, c.cap); if (!c.line) die("out of memory"); }
    if (c.n) c.line[c.n++] = ' ';
    memcpy(c.line + c.n, b, (size_t)n + 1); c.n += (size_t)n;
}
static const char *T(void) { return F("t%d", ++c.tmp); }
static void begin(cs_insn *i) {
    c.i = i; c.a = (u32)i->address; c.n = 0; c.tmp = 0; c.b = base_of(i); c.nops = M(i)->op_count;
    const char *d = strchr(i->mnemonic, '.'); c.sz = d ? d[1] : 0;
    u32 off = c.a + 2; if (!strcmp(c.b, "movem")) off += 2;
    int inop = is(c.b, "moveq addq subq asl asr lsl lsr rol ror roxl roxr");
    for (int k = 0; k < c.nops && k < 4; k++) {
        const cs_m68k_op *op = OP(i, k); c.ext[k] = off;
        if (op->type == M68K_OP_IMM && inop) continue;
        if (op->type == M68K_OP_IMM && is(c.b, "btst bset bclr bchg")) { off += 2; continue; }
        off += ext_len(op, c.sz ? c.sz : 'w', off);
    }
}
static const char *constant(u32 v) {
    for (u32 o = c.a + 2; o < c.a + c.i->size; o += 2) if (is_reloc[o] && L(o) == v) return F("0x%08Xu", v + IMG);
    return pv(c.a, v, "u");
}
static const char *bdisp(u32 o, u32 kind, u32 *used) {
    if (kind < 2) { *used = 0; return "0u"; }
    if (kind == 2) { *used = 2; return F("(u32)(%d)", SW(o)); }
    *used = 4; return F("0x%08Xu", L(o) + (is_reloc[o] ? IMG : 0));
}
/* modes 6 and 7.3: the brief extension word, and the 68020's full format */
static const char *indexed(int k) {
    u32 o = c.ext[k], w = W(o), opw = W(c.a), n;
    const char *ix = F("cpu.%c[%d]", w >> 15 ? 'a' : 'd', (int)(w >> 12 & 7));
    if (!(w >> 11 & 1)) ix = F("(u32)(s16)%s", ix);
    int sc = 1 << (w >> 9 & 3); if (sc > 1) ix = F("(%s) * %d", ix, sc);
    int dst = !strcmp(c.b, "move") && k == 1;
    u32 ra = dst ? opw >> 9 & 7 : opw & 7, mode = dst ? opw >> 6 & 7 : opw >> 3 & 7;
    if (mode != 6 && !(mode == 7 && ra == 3)) die("%06X: address mode", c.a);
    int pc = mode == 7;
    const char *base = pc ? F("0x%08Xu", o + IMG) : F("cpu.a[%d]", (int)ra);
    if (!(w & 0x100)) {
        int d = (int8_t)w;
        return pc ? F("(u32)(0x%08Xu + %s)", o + (u32)d + IMG, ix) : F("(u32)(%s + %s + (%d))", base, ix, d);
    }
    const char *bd = bdisp(o + 2, w >> 4 & 3, &n); u32 n2; const char *od = bdisp(o + 2 + n, w & 3, &n2);
    if (w & 0x80) base = "0u";
    if (w & 0x40) ix = "0u";
    if (!(w & 7)) return F("(u32)(%s + %s + %s)", base, bd, ix);
    if (w & 4) return F("(u32)(rd32((u32)(%s + %s)) + %s + %s)", base, bd, ix, od);
    return F("(u32)(rd32((u32)(%s + %s + %s)) + %s)", base, bd, ix, od);
}
/* C expression for an operand's address; applies its side effects */
static const char *address(int k, char sz) {
    const cs_m68k_op *op = OP(c.i, k); int m = op->address_mode, step = sz ? NB(sz) : 4;
    if (m == M68K_AM_REGI_ADDR) return reg(op->reg);
    if (m == M68K_AM_REGI_ADDR_POST_INC || m == M68K_AM_REGI_ADDR_PRE_DEC) {
        const char *r = reg(op->reg), *t = T();
        if (op->reg == M68K_REG_A7 && step == 1) step = 2;
        if (m == M68K_AM_REGI_ADDR_POST_INC) emit("u32 %s = %s; %s += %d;", t, r, r, step);
        else emit("%s -= %d; u32 %s = %s;", r, step, t, r);
        return t;
    }
    if (m == M68K_AM_REGI_ADDR_DISP) return F("(u32)(%s + %s)", reg(op->mem.base_reg), pv(c.a, op->mem.disp, "d"));
    if (fmt_mode(m)) return indexed(k);
    if (m == M68K_AM_PCI_DISP) return F("0x%08Xu", c.ext[k] + (u32)op->mem.disp + IMG);
    if (m == M68K_AM_ABSOLUTE_DATA_SHORT) return F("0x%Xu", (u32)SW(c.ext[k]));
    if (m == M68K_AM_ABSOLUTE_DATA_LONG) return constant(L(c.ext[k]));
    die("%06X: address mode %d", c.a, m); return NULL;
}
typedef struct { const char *rd, *w1, *w2; } Opd;                   /* reading; writing: w1 value w2 */
static Opd operand(int k, char sz) {
    const cs_m68k_op *op = OP(c.i, k); Opd o = { 0, 0, 0 };
    if (op->type == M68K_OP_REG) {
        int r = op->reg;
        if (r == M68K_REG_SR) { o.rd = "get_sr()"; o.w1 = "set_sr("; o.w2 = ");"; return o; }
        if (r == M68K_REG_CCR) { o.rd = "get_ccr()"; o.w1 = "set_ccr("; o.w2 = ");"; return o; }
        const char *R = reg(r);
        o.rd = F("(%s)%s", TY(sz), R); o.w1 = F("%s = ", R); o.w2 = ";";
        if (isA(r)) return o;
        if (sz == 'l') o.rd = R;
        else { o.w1 = F(sz == 'w' ? "SETW(%s, " : "SETB(%s, ", R); o.w2 = ");"; }
        return o;
    }
    if (op->type == M68K_OP_IMM) {
        u32 v = sz == 'l' && !is(c.b, "moveq addq subq") ? L(c.ext[k]) : (u32)op->imm;
        o.rd = sz == 'l' ? constant(v) : pv(c.a, v & ((1u << BI(sz)) - 1), TY(sz));
        return o;
    }
    if (op->type == M68K_OP_MEM) {
        const char *ea = address(k, sz);
        int simple = 0;
        if (ea[0] == 't') simple = 1;
        else if (!strncmp(ea, "0x", 2)) { size_t n = strspn(ea + 2, "0123456789ABCDEF"); simple = n && !strcmp(ea + 2 + n, "u"); }
        else if (!strncmp(ea, "cpu.a[", 6)) simple = strlen(ea) == 8;
        if (!simple) { const char *t = T(); emit("u32 %s = %s;", t, ea); ea = t; }
        o.rd = F("rd%d(%s)", BI(sz), ea); o.w1 = F("wr%d(%s, ", BI(sz), ea); o.w2 = ");";
        return o;
    }
    die("%06X: operand type %d", c.a, op->type); return o;
}
static void put(Opd o, const char *v) { if (!o.w1) die("%06X: write to a constant", c.a); emit("%s%s%s", o.w1, v, o.w2); }
static const char *ea_only(int k) { if (OP(c.i, k)->type != M68K_OP_MEM) die("%06X: need a memory operand", c.a); return address(k, 0); }
static int is_sr(int k) { const cs_m68k_op *op = OP(c.i, k); return op->type == M68K_OP_REG && (op->reg == M68K_REG_SR || op->reg == M68K_REG_CCR); }

/* rough 68EC020 timing with caches off, running from chip RAM */
static int cycles(void) {
    int n = 4; size_t ml = strlen(c.i->mnemonic);
    if (is(c.b, "abcd sbcd")) return n;
    for (int k = 0; k < c.nops; k++) {
        if (OP(c.i, k)->type == M68K_OP_MEM) n += 4;
        if (OP(c.i, k)->type == M68K_OP_IMM && ml > 2 && !strcmp(c.i->mnemonic + ml - 2, ".l")) n += 2;
    }
    if (is(c.b, "mulu muls")) n += 24;
    if (is(c.b, "divu divs")) n += 40;
    if (!strcmp(c.b, "movem")) { u32 bits = OP(c.i, OP(c.i, 0)->type == M68K_OP_REG_BITS ? 0 : 1)->register_bits; for (; bits; bits &= bits - 1) n += 4; }
    if (is(c.b, "bsr jsr rts")) n += 6;
    return n;
}

/* ---- control flow ---- */
static u32 entry;                                                   /* of the routine being translated */
static u32 *body; static int nbody, body_cap;
#define NONE 0xFFFFFFFFu
static u32 branch_target(cs_insn *i) {
    const char *b = base_of(i);
    if (!is(b, "bra bsr jmp jsr") && b[0] != 'b' && strncmp(b, "db", 2)) return NONE;
    for (int k = 0; k < M(i)->op_count; k++) {
        const cs_m68k_op *op = OP(i, k); u32 a = (u32)i->address;
        if (op->type == M68K_OP_BR_DISP) return a + 2 + (u32)op->br_disp.disp;
        if (op->type == M68K_OP_MEM) {
            if (op->address_mode == M68K_AM_ABSOLUTE_DATA_LONG && is_reloc[a + 2]) return L(a + 2);
            if (op->address_mode == M68K_AM_PCI_DISP) return a + 2 + (u32)op->mem.disp;
        }
    }
    return NONE;
}
static int is_pc_index_jmp(cs_insn *i) { return !strcmp(i->mnemonic, "jmp") && OP(i, 0)->type == M68K_OP_MEM && OP(i, 0)->address_mode == M68K_AM_PCI_INDEX_8_BIT_DISP; }
static int branch_table(u32 a, u32 *out) {
    int n = 0;
    while (n < 128 && a < img_n && is_code[a]) {
        cs_insn *i = dis(a); if (strcmp(i->mnemonic, "bra.b") && strcmp(i->mnemonic, "bra.w")) break;
        out[n++] = a; a += i->size;
    }
    return n;
}
static int cmp_int(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return x < y ? -1 : x > y; }
/* move.w T(pc,dX),dN ; jmp B(pc,dN.w): the word table's entries, or -1 */
static int offset_table(cs_insn *j, u32 *Bout, int *out) {
    cs_insn *p = NULL; u32 a = (u32)j->address;
    for (u32 k = 2; k <= 8 && !p; k += 2) if (a >= k && is_code[a - k] && dis(a - k)->size == k) p = dis(a - k);
    if (!p || strcmp(p->mnemonic, "move.w")) return -1;
    const cs_m68k_op *x = OP(p, 0), *y = OP(p, 1), *jo = OP(j, 0);
    if (!(x->type == M68K_OP_MEM && x->address_mode == M68K_AM_PCI_INDEX_8_BIT_DISP && y->type == M68K_OP_REG && y->reg == jo->mem.index_reg)) return -1;
    u32 t0 = (u32)p->address + 2 + (u32)x->mem.disp, B = a + 2 + (u32)jo->mem.disp, o = t0 > B ? t0 : B, end = NONE; int n = 0;
    while (o < end) {
        int v = SW(o); u32 t = B + (u32)v;
        if ((int)t <= (int)o || t & 1 || t >= img_n || !is_code[t] || n >= 1024) break;
        out[n++] = v; if (t < end) end = t;
        o += 2;
    }
    qsort(out, (size_t)n, sizeof *out, cmp_int);
    int m = 0; for (int i = 0; i < n; i++) if (!m || out[m - 1] != out[i]) out[m++] = out[i];
    *Bout = B; return m;
}
static int cmp_u32(const void *a, const void *b) { u32 x = *(const u32 *)a, y = *(const u32 *)b; return x < y ? -1 : x > y; }
static u32 *targets; static int ntargets, targets_cap;
static void target(u32 t) {
    if (t >= img_n || is_target[t]) return;
    if (ntargets == targets_cap) { targets_cap = targets_cap * 2 + 256; targets = realloc(targets, sizeof *targets * (size_t)targets_cap); if (!targets) die("out of memory"); }
    is_target[t] = 1; targets[ntargets++] = t;
}
static void build_body(u32 e) {
    static u32 stack[65536]; int sp = 0; u32 ents[128]; static int offs[1024]; u32 B;
    entry = e; nbody = 0; stack[sp++] = e;
    while (sp) {
        u32 a = stack[--sp];
        while (a < img_n && !in_body[a]) {
            if ((a != e && is_func[a]) || !is_code[a]) break;
            in_body[a] = 1;
            if (nbody == body_cap) { body_cap = body_cap * 2 + 1024; body = realloc(body, sizeof *body * (size_t)body_cap); if (!body) die("out of memory"); }
            body[nbody++] = a;
            cs_insn *i = dis(a); const char *b = base_of(i); u32 t = branch_target(i);
            if (sp > 65000) die("%06X: routine too large", e);
            if (t != NONE && !is(b, "bsr jsr") && !(t < img_n && is_func[t] && t != e)) { target(t); stack[sp++] = t; }
            if (is_pc_index_jmp(i)) {
                int n = offset_table(i, &B, offs), tab = n >= 0;
                if (!tab) n = branch_table(a + 2 + (u32)OP(i, 0)->mem.disp, ents);
                for (int k = 0; k < n; k++) { u32 x = tab ? B + (u32)offs[k] : ents[k]; if (!(is_func[x] && x != e)) { target(x); stack[sp++] = x; } }
            }
            if (is(b, "rts rte jmp bra") || (ce1 && !strcmp(b, "illegal"))) break;
            a += i->size;
        }
    }
    qsort(body, (size_t)nbody, sizeof *body, cmp_u32);
}
static u8 *label_used;                                              /* goto to it was written */
static const char *jump_to(u32 t) {
    if (t < img_n && is_func[t] && t != entry) return F("{ %s(esp_); return; }", fname(t));
    if ((t < img_n && in_body[t]) || t == entry) { label_used[t] = 1; return F("goto L_%06X;", t); }
    return ce1 ? F("{ bad_jump(0x%Xu); return; }", t + IMG) : F("{ bad_jump(0x%Xu, esp_); return; }", t + IMG);
}
static const char *upper(const char *s) { char b[16]; int i = 0; for (; s[i] && i < 15; i++) b[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]); b[i] = 0; return F("%s", b); }

static void gen_insn(cs_insn *i) {
    begin(i);
    const char *b = c.b, *t; char sz = c.sz; u32 a = c.a, nxt = a + i->size, w0 = W(a); Opd s, d;
    const cs_m68k_op *o0 = OP(i, 0), *o1 = OP(i, 1);
    int bits = sz ? BI(sz) : 0; const char *ty = sz ? TY(sz) : "";
    emit("CYC(%d);", cycles());
    if (is(b, "move movea") && !is_sr(0) && !is_sr(1)) {
        s = operand(0, sz); t = T(); emit("%s %s = %s;", ty, t, s.rd);
        if (b[4]) emit("%s = %s%s;", reg(o1->reg), sz == 'l' ? "" : "(u32)(s16)", t);
        else { d = operand(1, sz); put(d, t); emit("FLOG%d(%s);", bits, t); }
    } else if (!strcmp(b, "move")) {
        s = operand(0, 'w'); d = operand(1, 'w'); t = T(); emit("u16 %s = %s;", t, s.rd); put(d, t);
    } else if (!strcmp(b, "moveq")) {
        const char *R = reg(o1->reg); emit("%s = %s; FLOG32(%s);", R, pv(a, (u32)(int8_t)o0->imm, "u"), R);
    } else if (!strcmp(b, "lea")) { t = ea_only(0); emit("%s = %s;", reg(o1->reg), t); }
    else if (!strcmp(b, "pea")) { const char *e = ea_only(0); t = T(); emit("u32 %s = %s; cpu.a[7] -= 4; wr32(cpu.a[7], %s);", t, e, t); }
    else if (!strcmp(b, "clr")) { d = operand(0, sz); put(d, "0"); emit("cpu.n = 0; cpu.z = 1; cpu.v = cpu.c = 0;"); }
    else if (!strcmp(b, "tst")) { s = operand(0, sz); emit("FLOG%d(%s);", bits, s.rd); }
    else if (is(b, "not neg negx")) {
        s = operand(0, sz); t = T(); emit("%s %s = %s;", ty, t, s.rd);
        if (!strcmp(b, "not")) { emit("%s = ~%s;", t, t); emit("FLOG%d(%s);", bits, t); }
        else emit("%s = SUB%d(%s, 0);", t, bits, t);
        put(s, t);
    } else if (!strcmp(b, "cmpm")) {
        int n = NB(sz), y = w0 & 7, x = w0 >> 9 & 7;
        emit("{ u32 s_ = cpu.a[%d]; cpu.a[%d] += %d; %s sv_ = rd%d(s_); u32 d_ = cpu.a[%d]; cpu.a[%d] += %d; CMP%d(sv_, rd%d(d_)); }", y, y, n, ty, bits, x, x, n, bits, bits);
    } else if (is(b, "add sub and or eor cmp addi subi andi ori eori cmpi addq subq")) {
        int q = is(b, "addq subq"), imm = (int)o0->imm ? (int)o0->imm : 8;
        if (q && o1->type == M68K_OP_REG && isA(o1->reg)) { emit("%s %c= %d;", reg(o1->reg), b[0] == 'a' ? '+' : '-', imm); return; }
        const char *s0 = q ? F("(%s)%d", ty, imm) : operand(0, sz).rd, *ts = T();
        emit("%s %s = %s;", ty, ts, s0);
        d = operand(1, sz);
        const char *lo = is(b, "and andi") ? "&" : is(b, "or ori") ? "|" : is(b, "eor eori") ? "^" : NULL;
        if (lo && is_sr(1)) { const char *r = o1->reg == M68K_REG_SR ? "sr" : "ccr"; emit("set_%s(get_%s() %s %s);", r, r, lo, ts); return; }
        t = T(); emit("%s %s = %s;", ty, t, d.rd);
        if (!strncmp(b, "cmp", 3)) { emit("CMP%d(%s, %s);", bits, ts, t); return; }
        if (lo) { emit("%s %s= %s;", t, lo, ts); emit("FLOG%d(%s);", bits, t); }
        else emit("%s = %s%d(%s, %s);", t, b[0] == 'a' ? "ADD" : "SUB", bits, ts, t);
        put(d, t);
    } else if (is(b, "adda suba cmpa")) {
        s = operand(0, sz); const char *v = sz == 'l' ? s.rd : F("(u32)(s16)(%s)", s.rd), *R = reg(o1->reg);
        if (b[0] == 'c') emit("CMP32(%s, %s);", v, R); else emit("%s %c= %s;", R, b[0] == 'a' ? '+' : '-', v);
    } else if (is(b, "addx subx")) {
        if (img[a + 1] & 8 && !ce1) die("%06X: memory addx/subx", a);
        s = operand(0, sz); const char *ts = T(); emit("%s %s = %s;", ty, ts, s.rd);
        d = operand(1, sz); t = T(); emit("%s %s = %s;", ty, t, d.rd);
        emit("%s = %s%d(%s, %s);", t, upper(b), bits, ts, t); put(d, t);
    } else if (is(b, "abcd sbcd")) {
        int ry = w0 & 7, rx = w0 >> 9 & 7; const char *B = w0 >> 12 == 8 ? "SBCD" : "ABCD";
        if (w0 & 8) emit("{ cpu.a[%d] -= %d; u8 s_ = rd8(cpu.a[%d]); cpu.a[%d] -= %d; u32 d_ = cpu.a[%d]; u8 v_ = %s8(s_, rd8(d_)); wr8(d_, v_); }", ry, ry == 7 ? 2 : 1, ry, rx, rx == 7 ? 2 : 1, rx, B);
        else emit("{ u8 v_ = %s8((u8)cpu.d[%d], (u8)cpu.d[%d]); SETB(cpu.d[%d], v_); }", B, ry, rx, rx);
    } else if (is(b, "mulu muls")) {
        s = operand(0, 'w'); const char *R = reg(o1->reg);
        if (b[3] == 'u') emit("%s = (u32)(u16)(%s) * (u32)(u16)%s;", R, s.rd, R);
        else emit("%s = (u32)((s32)(s16)(%s) * (s32)(s16)%s);", R, s.rd, R);
        emit("FLOG32(%s);", R);
    } else if (is(b, "divu divs")) {
        if (sz != 'w') die("%06X: long divide", a);
        s = operand(0, 'w'); emit("%s(&%s, %s, 0x%Xu);", upper(b), reg(o1->reg), s.rd, a + IMG);
    } else if (is(b, "asl asr lsl lsr rol ror roxl roxr")) {
        if (c.nops == 1) { s = operand(0, 'w'); t = T(); emit("u16 %s = (u16)SHIFT_%s(16, %s, 1);", t, upper(b), s.rd); put(s, t); }
        else {
            const char *cnt = o0->type == M68K_OP_IMM ? F("%d", (int)o0->imm ? (int)o0->imm : 8) : F("(%s & 63)", reg(o0->reg));
            s = operand(1, sz); t = T(); emit("%s %s = (%s)SHIFT_%s(%d, %s, %s);", ty, t, ty, upper(b), bits, s.rd, cnt); put(s, t);
        }
    } else if (is(b, "btst bset bclr bchg")) {
        const char *bit = o0->type == M68K_OP_IMM ? F("%d", (int)o0->imm) : reg(o0->reg), *how = b[1] == 's' ? "|= " : b[2] == 'l' ? "&= " : "^= ", *inv = b[2] == 'l' ? "~" : "";
        int test = !strcmp(b, "btst");
        if (o1->type == M68K_OP_REG) {
            const char *R = reg(o1->reg), *m = F("(1u << ((%s) & 31))", bit);
            emit("cpu.z = !(%s & %s);", R, m); if (!test) emit("%s %s%s%s;", R, how, inv, m);
        } else {
            s = operand(1, 'b'); t = T(); const char *m = F("(u8)(1u << ((%s) & 7))", bit);
            emit("u8 %s = %s; cpu.z = !(%s & %s);", t, s.rd, t, m);
            if (!test) { emit("%s %s%s%s%s;", t, how, inv[0] ? "(u8)" : "", inv, m); put(s, t); }
        }
    } else if (b[0] == 's' && !is(b, "swap") && cond(b + 1)) { d = operand(0, 'b'); put(d, F("(%s) ? 0xFF : 0", cond(b + 1))); }
    else if (!strcmp(b, "swap")) { const char *R = reg(o0->reg); emit("%s = (%s >> 16) | (%s << 16); FLOG32(%s);", R, R, R, R); }
    else if (!strcmp(b, "ext")) {
        const char *R = reg(o0->reg);
        if (sz == 'w') emit("SETW(%s, (u16)(s16)(s8)%s); FLOG16((u16)%s);", R, R, R); else emit("%s = (u32)(s32)(s16)%s; FLOG32(%s);", R, R, R);
    } else if (!strcmp(b, "exg")) { const char *A = reg(o0->reg), *B = reg(o1->reg); emit("{ u32 x_ = %s; %s = %s; %s = x_; }", A, A, B, B); }
    else if (!strcmp(b, "movem")) {
        int store = o0->type == M68K_OP_REG_BITS, mk = store ? 1 : 0, n = NB(sz); u32 rb = (store ? o0 : o1)->register_bits; const cs_m68k_op *op = OP(i, mk);
        #define R_(k) ((k) < 8 ? F("cpu.d[%d]", k) : F("cpu.a[%d]", (k) - 8))
        if (op->address_mode == M68K_AM_REGI_ADDR_PRE_DEC) {
            const char *An = reg(basereg(op));
            for (int k = 15; k >= 0; k--) if (rb >> k & 1) emit("%s -= %d; wr%d(%s, (%s)%s);", An, n, bits, An, ty, R_(k));
        } else if (op->address_mode == M68K_AM_REGI_ADDR_POST_INC) {
            const char *An = reg(basereg(op)), *v = sz == 'l' ? F("rd32(%s)", An) : F("(u32)(s16)rd16(%s)", An);
            for (int k = 0; k < 16; k++) if (rb >> k & 1) emit("{ u32 v_ = %s; %s += %d; %s = v_; }", v, An, n, R_(k));
        } else {
            const char *e = address(mk, sz); t = T(); emit("u32 %s = %s;", t, e);
            const char *v = sz == 'l' ? F("rd32(%s)", t) : F("(u32)(s16)rd16(%s)", t);
            for (int k = 0; k < 16; k++) if (rb >> k & 1) { if (store) emit("wr%d(%s, (%s)%s); %s += %d;", bits, t, ty, R_(k), t, n); else emit("%s = %s; %s += %d;", R_(k), v, t, n); }
        }
    } else if (!strcmp(b, "link")) { const char *R = reg(o0->reg); emit("cpu.a[7] -= 4; wr32(cpu.a[7], %s); %s = cpu.a[7]; cpu.a[7] += (u32)(s32)(%d);", R, R, SW(a + 2)); }
    else if (!strcmp(b, "unlk")) { const char *R = reg(o0->reg); emit("cpu.a[7] = %s; %s = rd32(cpu.a[7]); cpu.a[7] += 4;", R, R); }
    else if (!strcmp(b, "nop")) { }
    else if (is(b, "bsr jsr")) {
        u32 x = branch_target(i);
        emit("u32 sp_ = cpu.a[7]; PUSH32(0x%08Xu);", nxt + IMG);
        if (x != NONE) { if (x < img_n && is_func[x]) emit("%s(cpu.a[7]);", fname(x)); else emit("dispatch(0x%08Xu);", x + IMG); }
        else { const char *e = ea_only(0); emit("dispatch(%s);", e); }
        emit("CALL_CHECK(sp_, 0x%08Xu);", nxt + IMG);
    } else if (is_pc_index_jmp(i)) {
        u32 base = a + 2 + (u32)o0->mem.disp, w = W(a + 2), B, ents[128]; static int offs[1024];
        if (w & 0x100) die("%06X: jump table", a);
        const char *ix = F("%s%s", w & 0x800 ? "" : "(u32)(s16)", reg(o0->mem.index_reg));
        if (!ce1) ix = F("((%s) * %d)", ix, 1 << (w >> 9 & 3));
        emit("switch ((s32)(%s)) {", ix);
        int n = offset_table(i, &B, offs);
        if (n > 0) for (int k = 0; k < n; k++) emit("case %d: %s", offs[k], jump_to(base + (u32)offs[k]));
        else if (n < 0) { n = branch_table(base, ents); for (int k = 0; k < n; k++) emit("case %d: %s", (int)(ents[k] - base), jump_to(ents[k])); }
        emit(ce1 ? "default: bad_jump(0x%08Xu + %s); return; }" : "default: bad_jump(0x%08Xu + %s, esp_); return; }", base + IMG, ix);
    } else if (!strcmp(b, "jmp")) {
        u32 x = branch_target(i);
        if (x != NONE) emit("%s", jump_to(x)); else { const char *e = ea_only(0); emit("{ dispatch_esp(%s, esp_); return; }", e); }
    } else if (!strcmp(b, "bra")) { u32 x = branch_target(i); if (x <= a) emit("TICK();"); emit("%s", jump_to(x)); }
    else if (!strncmp(b, "db", 2)) {
        const char *cc = !strcmp(b + 2, "ra") ? "f" : b + 2, *R = reg(o0->reg);
        if (!cond(cc)) die("%06X: %s", a, b);
        emit("if (!%s) { u16 n_ = (u16)%s - 1; SETW(%s, n_); if (n_ != 0xFFFF) { TICK(); %s } }", cond(cc), R, R, jump_to(branch_target(i)));
    } else if (b[0] == 'b' && cond(b + 1)) { u32 x = branch_target(i); emit("if %s { %s%s }", cond(b + 1), x <= a ? "TICK(); " : "", jump_to(x)); }
    else if (!strcmp(b, "rts")) emit("RTS();");
    else if (!strcmp(b, "rte")) emit("cpu.a[7] += 6; return;");
    else if (!strcmp(b, "illegal")) emit(ce1 ? "illegal(0x%08Xu); return;" : "game_assert(0x%08Xu);", a + IMG);
    else die("%06X: %s %s", a, i->mnemonic, i->op_str);
}

/* ---- a routine ---- */
static char *text; static size_t text_n, text_cap;
static void line(const char *fmt, ...) {
    va_list v; va_start(v, fmt); va_list v2; va_copy(v2, v); int n = vsnprintf(NULL, 0, fmt, v); va_end(v);
    if (text_n + (size_t)n + 2 > text_cap) { text_cap = (text_cap + (size_t)n) * 2 + 65536; text = realloc(text, text_cap); if (!text) die("out of memory"); }
    vsnprintf(text + text_n, (size_t)n + 1, fmt, v2); va_end(v2); text_n += (size_t)n; text[text_n++] = '\n'; text[text_n] = 0;
}
static void gen_body(void) {
    const char *nm = "";
    for (int k = 0; k < nnames; k++) if (names[k].a == entry) nm = names[k].s;
    text_n = 0;
    line("/* %s */", nm); line("void %s(u32 esp_) {", fname(entry)); line("    FENTER(0x%08Xu);", entry + IMG);
    if (nbody && body[0] != entry) { label_used[entry] = 1; line("    goto L_%06X;", entry); target(entry); }
    for (int k = 0; k < nbody; k++) {
        u32 a = body[k]; cs_insn *i = dis(a);
        if (is_target[a]) line("L_%06X: ;", a);
        for (int p = 0; p < npatches; p++) if (patches[p].a == a && patches[p].kind == 'b') line("    { %s } /* before %06X */", patches[p].s, a);
        gen_insn(i);
        for (int p = 0; p < npatches; p++) if (patches[p].a == a && patches[p].kind == 'a') emit("%s", patches[p].s);
        line("    { %s } /* %06X %s %s */", c.line, a, i->mnemonic, i->op_str);
        if (is(c.b, "rts rte jmp bra") || (ce1 && !strcmp(c.b, "illegal"))) continue;
        u32 nxt = a + i->size;
        if (nxt >= img_n || !in_body[nxt] || (is_func[nxt] && nxt != entry)) {
            if (nxt < img_n && is_func[nxt]) line("    %s(esp_); return;", fname(nxt));
            else line(ce1 ? "    fell_off(0x%08Xu); return;" : "    fell_off(0x%08Xu, esp_); return;", nxt + IMG);
        } else if (k + 1 < nbody && body[k + 1] != nxt) { label_used[nxt] = 1; line("    goto L_%06X;", nxt); target(nxt); }
    }
    line("}");
}
static void write_text(FILE *f) {                                   /* without the labels nothing jumps to */
    for (char *p = text; *p; ) {
        char *e = strchr(p, '\n'); unsigned a;
        if (!(p[0] == 'L' && p[1] == '_' && sscanf(p, "L_%6X", &a) == 1 && !label_used[a])) fwrite(p, 1, (size_t)(e - p) + 1, f);
        p = e + 1;
    }
    fputc('\n', f);
}

/* ---- input ---- */
static void load_program(const u8 *d, size_t n) {
    #define D32(o) ((o) + 4 <= n ? (u32)d[o] << 24 | (u32)d[(o) + 1] << 16 | (u32)d[(o) + 2] << 8 | d[(o) + 3] : (die("the program file is cut short"), 0u))
    if (D32(0) != 0x3F3) die("not an Amiga program");
    u32 hunks = D32(8); size_t o = 20 + 4 * (size_t)hunks; int k = 0;
    while (o + 8 <= n) {
        u32 t = D32(o) & 0x3FFFFFFF; o += 4;
        if (t == 0x3F2) continue;
        if (t != 0x3E9) die("unexpected contents");
        size_t len = (size_t)(D32(o) & 0x3FFFFFFF) * 4; o += 4;
        if (o + len > n) die("the program file is cut short");
        if (k++ == 1) {
            u32 relo = D32(o); size_t un = rnc_unpacked_size(d + o + 8, len - 8);
            if (!un || un > (4u << 20)) die("not the expected program");
            img = calloc(1, un + 32); if (!img) die("out of memory");
            int r = rnc_unpack(d + o + 8, len - 8, img); if (r) die("the program file is damaged (%s)", rnc_error(r));
            img_n = un;
            is_reloc = calloc(6, un + 16); if (!is_reloc) die("out of memory");
            is_code = is_reloc + un + 16; is_func = is_code + un + 16; in_body = is_func + un + 16; is_target = in_body + un + 16; label_used = is_target + un + 16;
            insn = calloc(un + 1, sizeof *insn); if (!insn) die("out of memory");
            u32 p = relo; if (p + 8 > un || L(p) != 0x3EC) die("not the expected program");
            for (p += 4;;) { u32 cnt = L(p); p += 4; if (!cnt) break; p += 4; while (cnt--) { if (p + 4 > un || L(p) >= un) die("not the expected program"); is_reloc[L(p)] = 1; p += 4; } }
            memset(img + relo, 0, un - relo);
            return;
        }
        o += len;
    }
    die("not the expected program");
}
static void load_map(const char *path) {
    static char l[65536]; FILE *f = fopen(path, "r"); if (!f) die("%s is missing", path);
    u32 a = 0, crc = 0;
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0; char *s = l + 2, *e;
        if (l[0] == 'H') { char g[16]; unsigned im, cr; if (sscanf(s, "%15s %3s %x %x", g, prefix, &im, &cr) != 4) die("%s is damaged", path); ce1 = !strcmp(g, "ce1"); IMG = im; crc = cr; }
        else if (l[0] == 'C') { a = (u32)strtoul(s, &e, 16); while (*e == ' ') e++; for (; *e; e++) { if (a >= img_n || *e < '1' || *e > '9') { fclose(f); die("%s is damaged", path); } is_code[a] = 1; a += 2u * (u32)(*e - '0'); } }
        else if (l[0] == 'F') { for (;;) { a = (u32)strtoul(s, &e, 16); if (e == s) break; if (a < img_n) is_func[a] = 1; s = e; } }
        else if (l[0] == 'N') { a = (u32)strtoul(s, &e, 16); names = realloc(names, sizeof *names * (size_t)(nnames + 1)); names[nnames].a = a; names[nnames++].s = (char *)F("%s", e + 1); }
        else if (l[0] == 'P') {                                     /* P ADDR KIND [OLD] TEXT */
            Patch p = { 0 }; p.a = (u32)strtoul(s, &e, 16); p.kind = e[1]; s = e + 3;
            if (p.kind == 'c' || p.kind == 'w') { p.old = (u32)strtoul(s, &e, 16); s = e + 1; }
            p.s = (char *)F("%s", s); patches = realloc(patches, sizeof *patches * (size_t)(npatches + 1)); patches[npatches++] = p;
        }
    }
    fclose(f);
    if (rnc_crc16(img, img_n) != crc) die("this is another version of the game than the one this program is made for");
}

static FILE *out(const char *dir, const char *name) {
    char p[2048]; snprintf(p, sizeof p, "%s/%s", dir, name); FILE *f = fopen(p, "wb"); if (!f) die("can't write %s", p); return f;
}
static const char CE1_HEAD[] = "extern int g_tall;\nextern int g_wide;\nextern int g_amiga_music;\nvoid hud_note_a5(u32 a5); void menu_vbl_keep(u32 a5); void menu_vbl_hold(u32 a5); extern int g_ocs_intro; extern int g_ocs_graphics; int ocs_players_menu(void); unsigned ocsmenu_member(unsigned id, u32 dst, u32 max); extern int g_paula8; u32 sound8_fx_record(u32 voice); int sound8_voice(void); void sound8_stop(void); int interp50_frame(void); void interp50_reset(void); void interp50_after(void); int twin_control(void); int twin_redirect(void); int twin_step(void); int twin_obj_end(void); int twin_draw(void); void twin_bullet(void); void specials_frame(void); void tilecheck(void); void dbg_pt(int id); int mask_clip(int kind); void dbg_level(void); void dbg_bar(void); void ocs_bar_source(int kind); void ocs_bank_copy(u32 off); void save_autosave(void); void save_level_start(void); u32 card_text_record(void); void card_wait(void); int ocs_game_start(void); int pause_menu(void); void pause_snapshot(void); void cd32_main_text(void); int cd32_main_menu(void); extern int cd32_menu_return;\n\n";
#define GENERATED "/* generated from the game's program - do not edit */\n"

int translate(const unsigned char *program, size_t n, const char *map, const char *outdir, char *err, size_t errn) {
    static FILE *f, *h, *t; volatile int count = 0, r = 1;
    errbuf = err; errsize = errn; f = h = t = NULL; img = NULL; is_reloc = NULL; insn = NULL; cs = 0; npatches = nnames = 0; patches = NULL; names = NULL; err[0] = 0;
    if (!setjmp(fail)) {
        load_program(program, n); load_map(map);
        if (cs_open(CS_ARCH_M68K, (cs_mode)(CS_MODE_BIG_ENDIAN | CS_MODE_M68K_020), &cs) != CS_ERR_OK) die("disassembler");
        cs_option(cs, CS_OPT_DETAIL, CS_OPT_ON);
        h = out(outdir, "funcs.h"); t = out(outdir, "dispatch_table.c");
        if (ce1) fprintf(h, GENERATED "#pragma once\nextern int g_tall;\nextern int g_wide;\n#define IMG_BASE 0x%08Xu\n#define IMG_SIZE 0x%Xu\n", IMG, (u32)img_n);
        else fprintf(h, GENERATED "#pragma once\n#define %sSIZE 0x%Xu\n", prefix, (u32)img_n);
        fprintf(t, GENERATED "#include \"m68k.h\"\n#include \"funcs.h\"\nconst DispatchEntry %s[] = {\n", ce1 ? "dispatch_table" : F("%stable", prefix));
        for (u32 e = 0; e < img_n; e += 2) {
            if (!is_func[e] || !is_code[e]) continue;
            if (count % 60 == 0) {
                if (f) fclose(f);
                f = out(outdir, F("code_%02d.c", count / 60));
                fprintf(f, GENERATED "#include \"m68k.h\"\n#include \"funcs.h\"\n%s", ce1 ? CE1_HEAD : "#include \"hooks.h\"\n\n");
            }
            build_body(e); gen_body(); gen_body(); write_text(f);   /* twice: the first pass finds more labels */
            fprintf(h, "void %s(u32 esp_);\n", fname(e)); { const char *nm = ""; for (int k = 0; k < nnames; k++) if (names[k].a == e) nm = names[k].s; fprintf(t, "  { 0x%08Xu, %s, \"%s\" },\n", e + IMG, fname(e), nm); } count++;
            for (int k = 0; k < nbody; k++) in_body[body[k]] = label_used[body[k]] = 0;
            for (int k = 0; k < ntargets; k++) is_target[targets[k]] = label_used[targets[k]] = 0;
            ntargets = 0; label_used[e] = 0;
            if (pool && pool->next && pool->next->next) { Pool *p = pool; pool = p->next; free(p); }        /* (the oldest has the names) */
        }
        fprintf(t, "};\nconst int %scount = %d;\n", ce1 ? "dispatch_" : prefix, count);
        for (int k = 0; k < npatches; k++) if ((patches[k].kind == 'c' || patches[k].kind == 'w') && !patches[k].used) die("%06X: constant %X not found", patches[k].a, patches[k].old);
        int bad = ferror(h) | ferror(t) | ferror(f); if (bad) die("can't write the files (disk full?)");
        r = 0;
    }
    if (f) fclose(f);
    if (h) fclose(h);
    if (t) fclose(t);
    if (insn) { for (size_t k = 0; k <= img_n; k++) if (insn[k]) cs_free(insn[k], 1); free(insn); }
    if (cs) cs_close(&cs);
    free(img); free(is_reloc); free(patches); free(names); free(text); text = NULL; text_cap = 0; free(body); body = NULL; body_cap = 0;
    free(targets); targets = NULL; targets_cap = ntargets = 0; free(c.line); c.line = NULL; c.cap = 0;
    while (pool) { Pool *p = pool; pool = p->next; free(p); }
    return r;
}
