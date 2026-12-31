/* Runtime for the statically recompiled 68020 code (see tools/m68k2c.py). */
#ifndef M68K_H
#define M68K_H
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32;
typedef uint64_t u64; typedef int64_t s64;

typedef struct {
    u32 d[8], a[8];
    u8 x, n, z, v, c;
    u8 s, ipl;              /* supervisor bit and interrupt mask from SR */
    u32 cyc;                /* cycles since start of the current frame */
    u32 next_event;         /* cycle count at which hw_event() must run */
    u32 fn;                 /* entry address of the routine running now (diagnostics) */
} CPU;
extern CPU cpu;

/* ---------- memory ---------- */
#define CHIP_SIZE  0x400000u          /* 2 MB chip RAM at $000000 + 2 MB fast RAM at $200000 */
#define MEM_SIZE   0x1000000u         /* 24-bit address space */
extern u8 *mem;                        /* MEM_SIZE bytes, big-endian like the Amiga */
u32  io_read(u32 addr, int size);
void io_write(u32 addr, u32 v, int size);
void mem_watch_write(u32 addr, int size);

static inline int is_ram(u32 a) { return (a & 0xFFFFFFu) < CHIP_SIZE; }
static inline u8  rd8(u32 a)  { a &= 0xFFFFFF; if (a < CHIP_SIZE) return mem[a]; return (u8)io_read(a, 1); }
static inline u16 rd16(u32 a) { a &= 0xFFFFFF; if (a < CHIP_SIZE - 1) return (u16)(mem[a] << 8 | mem[a + 1]); return (u16)io_read(a, 2); }
static inline u32 rd32(u32 a) { a &= 0xFFFFFF; if (a < CHIP_SIZE - 3) return (u32)mem[a] << 24 | mem[a + 1] << 16 | mem[a + 2] << 8 | mem[a + 3]; return io_read(a, 4); }
#ifdef WATCH
void watch_hit(u32 a, int size);
extern u32 watch_lo, watch_hi;
#define WCHK(a, s) do { if ((a) >= watch_lo && (a) < watch_hi) watch_hit(a, s); } while (0)
#else
#define WCHK(a, s) ((void)0)
#endif
static inline void wr8(u32 a, u32 v)  { a &= 0xFFFFFF; WCHK(a, 1); if (a < CHIP_SIZE) { mem[a] = (u8)v; return; } io_write(a, v & 0xFF, 1); }
static inline void wr16(u32 a, u32 v) { a &= 0xFFFFFF; WCHK(a, 2); if (a < CHIP_SIZE - 1) { mem[a] = (u8)(v >> 8); mem[a + 1] = (u8)v; return; } io_write(a, v & 0xFFFF, 2); }
static inline void wr32(u32 a, u32 v) { a &= 0xFFFFFF; WCHK(a, 4); if (a < CHIP_SIZE - 3) { mem[a] = (u8)(v >> 24); mem[a + 1] = (u8)(v >> 16); mem[a + 2] = (u8)(v >> 8); mem[a + 3] = (u8)v; return; } io_write(a, v, 4); }
#define PUSH32(v) do { cpu.a[7] -= 4; wr32(cpu.a[7], (v)); } while (0)

/* ---------- registers ---------- */
#define SETB(r, v) ((r) = ((r) & 0xFFFFFF00u) | ((u32)(v) & 0xFFu))
#define SETW(r, v) ((r) = ((r) & 0xFFFF0000u) | ((u32)(v) & 0xFFFFu))

/* ---------- flags ---------- */
#define FLOG8(r)  do { u8  r_ = (u8)(r);  cpu.n = r_ >> 7;  cpu.z = r_ == 0; cpu.v = cpu.c = 0; } while (0)
#define FLOG16(r) do { u16 r_ = (u16)(r); cpu.n = r_ >> 15; cpu.z = r_ == 0; cpu.v = cpu.c = 0; } while (0)
#define FLOG32(r) do { u32 r_ = (u32)(r); cpu.n = r_ >> 31; cpu.z = r_ == 0; cpu.v = cpu.c = 0; } while (0)

#define DEF_ARITH(B, TY)                                                                     \
static inline TY ADD##B(TY s, TY d) { TY r = (TY)(d + s);                                    \
    cpu.c = cpu.x = (u8)((((s & d) | (~r & (s | d))) >> (B - 1)) & 1);                       \
    cpu.v = (u8)((((s ^ r) & (d ^ r)) >> (B - 1)) & 1); cpu.z = r == 0; cpu.n = r >> (B - 1); return r; } \
static inline TY SUB##B(TY s, TY d) { TY r = (TY)(d - s);                                    \
    cpu.c = cpu.x = (u8)((((s & ~d) | (r & ~d) | (s & r)) >> (B - 1)) & 1);                  \
    cpu.v = (u8)((((s ^ d) & (r ^ d)) >> (B - 1)) & 1); cpu.z = r == 0; cpu.n = r >> (B - 1); return r; } \
static inline void CMP##B(TY s, TY d) { TY r = (TY)(d - s);                                  \
    cpu.c = (u8)((((s & ~d) | (r & ~d) | (s & r)) >> (B - 1)) & 1);                          \
    cpu.v = (u8)((((s ^ d) & (r ^ d)) >> (B - 1)) & 1); cpu.z = r == 0; cpu.n = r >> (B - 1); } \
static inline TY ADDX##B(TY s, TY d) { TY r = (TY)(d + s + cpu.x);                           \
    cpu.c = cpu.x = (u8)((((s & d) | (~r & (s | d))) >> (B - 1)) & 1);                       \
    cpu.v = (u8)((((s ^ r) & (d ^ r)) >> (B - 1)) & 1); if (r) cpu.z = 0; cpu.n = r >> (B - 1); return r; } \
static inline TY SUBX##B(TY s, TY d) { TY r = (TY)(d - s - cpu.x);                           \
    cpu.c = cpu.x = (u8)((((s & ~d) | (r & ~d) | (s & r)) >> (B - 1)) & 1);                  \
    cpu.v = (u8)((((s ^ d) & (r ^ d)) >> (B - 1)) & 1); if (r) cpu.z = 0; cpu.n = r >> (B - 1); return r; }
DEF_ARITH(8, u8)
DEF_ARITH(16, u16)
DEF_ARITH(32, u32)

/* packed BCD, as the 68000 does it (N and V, officially undefined, are left as computed) */
static inline u8 ABCD8(u8 s, u8 d) {
    u32 lo = (s & 15u) + (d & 15u) + cpu.x, r = (s & 0xF0u) + (d & 0xF0u) + lo;
    if (lo > 9) r += 6;
    cpu.c = cpu.x = r > 0x9F;
    if (cpu.c) r += 0x60;
    if (r & 0xFF) cpu.z = 0;
    cpu.n = (r >> 7) & 1; return (u8)r; }
static inline u8 SBCD8(u8 s, u8 d) {
    s32 lo = (s32)(d & 15) - (s & 15) - cpu.x, r = (s32)(d & 0xF0) - (s & 0xF0) + lo;
    if (lo < 0) r -= 6;
    cpu.c = cpu.x = (s32)d - (s32)s - (s32)cpu.x < 0;
    if (cpu.c) r -= 0x60;
    if (r & 0xFF) cpu.z = 0;
    cpu.n = (r >> 7) & 1; return (u8)r; }

static inline u16 get_ccr(void) { return (u16)(cpu.x << 4 | cpu.n << 3 | cpu.z << 2 | cpu.v << 1 | cpu.c); }
static inline void set_ccr(u32 v) { cpu.x = (v >> 4) & 1; cpu.n = (v >> 3) & 1; cpu.z = (v >> 2) & 1; cpu.v = (v >> 1) & 1; cpu.c = v & 1; }
static inline u16 get_sr(void) { return (u16)(get_ccr() | cpu.s << 13 | cpu.ipl << 8); }
static inline void set_sr(u32 v) { set_ccr(v); cpu.s = (v >> 13) & 1; cpu.ipl = (v >> 8) & 7; }

/* shifts: value in the low `bits` bits, count 0..63; sets X N Z V C like the 68000 */
static inline u32 msk(int bits) { return bits == 32 ? 0xFFFFFFFFu : (1u << bits) - 1; }
static inline void fnz(int bits, u32 r) { cpu.n = (r >> (bits - 1)) & 1; cpu.z = (r & msk(bits)) == 0; }
static inline u32 SHIFT_LSL(int bits, u32 v, int n) { v &= msk(bits); cpu.v = 0;
    if (!n) { cpu.c = 0; fnz(bits, v); return v; }
    u64 r = (u64)v << n; cpu.c = cpu.x = n <= bits ? (u8)((r >> bits) & 1) : 0; r &= msk(bits); fnz(bits, (u32)r); return (u32)r; }
static inline u32 SHIFT_ASL(int bits, u32 v, int n) { v &= msk(bits);
    if (!n) { cpu.c = cpu.v = 0; fnz(bits, v); return v; }
    u64 r = (u64)v << n; cpu.c = cpu.x = n <= bits ? (u8)((r >> bits) & 1) : 0;
    /* V set if the sign bit changed at any time during the shift */
    int k = n < bits ? n : bits; u32 top = (u32)(((u64)v >> (bits - 1 - k)) & msk(k + 1));
    cpu.v = !(top == 0 || top == msk(k + 1)) || (n >= bits && v != 0);
    r &= msk(bits); fnz(bits, (u32)r); return (u32)r; }
static inline u32 SHIFT_LSR(int bits, u32 v, int n) { v &= msk(bits); cpu.v = 0;
    if (!n) { cpu.c = 0; fnz(bits, v); return v; }
    cpu.c = cpu.x = n <= bits ? (u8)((v >> (n - 1)) & 1) : 0; u32 r = n >= bits ? 0 : v >> n; fnz(bits, r); return r; }
static inline u32 SHIFT_ASR(int bits, u32 v, int n) { v &= msk(bits); cpu.v = 0;
    s64 sv = (s64)(v << (32 - bits) >> 0); sv = (s32)(v << (32 - bits)); sv >>= (32 - bits);
    if (!n) { cpu.c = 0; fnz(bits, v); return v; }
    int k = n > 63 ? 63 : n; cpu.c = cpu.x = (u8)((sv >> (k - 1 < bits ? k - 1 : bits - 1)) & 1);
    u32 r = (u32)(sv >> (k < bits ? k : bits - 1 + 1 > 63 ? 63 : k)) & msk(bits); if (k >= bits) r = sv < 0 ? msk(bits) : 0;
    fnz(bits, r); return r; }
static inline u32 SHIFT_ROL(int bits, u32 v, int n) { v &= msk(bits); cpu.v = 0;
    if (!n) { cpu.c = 0; fnz(bits, v); return v; }
    int k = n % bits; u32 r = k ? ((v << k) | (v >> (bits - k))) & msk(bits) : v; cpu.c = r & 1; fnz(bits, r); return r; }
static inline u32 SHIFT_ROR(int bits, u32 v, int n) { v &= msk(bits); cpu.v = 0;
    if (!n) { cpu.c = 0; fnz(bits, v); return v; }
    int k = n % bits; u32 r = k ? ((v >> k) | (v << (bits - k))) & msk(bits) : v; cpu.c = (r >> (bits - 1)) & 1; fnz(bits, r); return r; }
static inline u32 SHIFT_ROXL(int bits, u32 v, int n) { v &= msk(bits); cpu.v = 0;
    for (int i = 0; i < n; i++) { u8 out = (v >> (bits - 1)) & 1; v = ((v << 1) | cpu.x) & msk(bits); cpu.x = out; }
    cpu.c = cpu.x; fnz(bits, v); return v; }
static inline u32 SHIFT_ROXR(int bits, u32 v, int n) { v &= msk(bits); cpu.v = 0;
    for (int i = 0; i < n; i++) { u8 out = v & 1; v = (v >> 1) | ((u32)cpu.x << (bits - 1)); cpu.x = out; }
    cpu.c = cpu.x; fnz(bits, v); return v; }

void cpu_trap(const char *what, u32 pc);
static inline void DIVU(u32 *dn, u16 s, u32 pc) {
    if (!s) { cpu_trap("divide by zero", pc); return; }
    u32 q = *dn / s, r = *dn % s;
    if (q > 0xFFFF) { cpu.v = 1; cpu.c = 0; return; }
    *dn = (r << 16) | q; cpu.n = (q >> 15) & 1; cpu.z = q == 0; cpu.v = cpu.c = 0; }
static inline void DIVS(u32 *dn, u16 s, u32 pc) {
    if (!s) { cpu_trap("divide by zero", pc); return; }
    s32 d = (s32)*dn, sv = (s16)s; s32 q = d / sv, r = d % sv;
    if (q > 32767 || q < -32768) { cpu.v = 1; cpu.c = 0; return; }
    *dn = ((u32)(u16)r << 16) | (u16)q; cpu.n = (q >> 15) & 1; cpu.z = (u16)q == 0; cpu.v = cpu.c = 0; }

/* ---------- control flow ---------- */
typedef void (*Fn)(u32 esp);
typedef struct { u32 addr; Fn fn; const char *name; } DispatchEntry;
extern const DispatchEntry *dispatch_table;     /* of the program that is running */
extern int dispatch_count;
void dispatch(u32 addr);                 /* call routine at a 68k address (expects return addr pushed) */
void dispatch_esp(u32 addr, u32 esp);    /* jump: routine returns through the return address at esp */
void bad_jump(u32 addr, u32 esp);         /* jumps to code that wasn't translated: interpreted */
void fell_off(u32 addr, u32 esp);
void interp68k(u32 addr, u32 esp);
extern int g_interpret;
void game_assert(u32 pc);               /* the game's debug assertions (ILLEGAL + message) */
void hw_event(void);                     /* frame boundary: interrupts, display, input, pacing */
void call_check_fail(u32 sp_before, u32 ret);
extern u32 g_cyc_mul;              /* [game] cpu_speed: 16 = an A1200's 68EC020, 8 = twice as fast ... */
#define CYC(n) (cpu.cyc += ((u32)(n) * g_cyc_mul) >> 4)
extern int g_ftrace; void trace_enter(u32 a);
#define FENTER(a) u32 pfn_ = cpu.fn; do { cpu.fn = (a); if (g_ftrace) trace_enter(a); } while (0)
/* rts: if the popped address was pushed below this routine's own return address
   ("move.l #target,-(a7) / rts"), it is a computed jump; otherwise a return (possibly an
   unwinding one, which the callers' CALL_CHECK handles). */
#define RTS() do { u32 r_ = rd32(cpu.a[7]); cpu.a[7] += 4; (void)esp_; cpu.fn = pfn_; \
                   if (cpu.a[7] <= esp_) { dispatch_esp(r_, esp_); } return; } while (0)
#define TICK() do { if (cpu.cyc >= cpu.next_event) hw_event(); } while (0)
/* After a call the stack must be back where it was. If it is higher, the callee returned
   past this frame (the game reset its stack and returned to an outer level): unwind. */
#define CALL_CHECK(sp, ret) do { if (cpu.a[7] != (sp)) { if (cpu.a[7] > (sp)) return; call_check_fail((sp), (ret)); } } while (0)
#endif
