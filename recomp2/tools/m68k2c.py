#!/usr/bin/env python3
"""Static recompiler: 68020 machine code of the unpacked seven.bin (Chaos Engine 2 AGA) -> C.

Each routine becomes `void f_XXXXXX(void)` working on the CPU state in `cpu` and on emulated
memory through rd8/rd16/rd32/wr8/wr16/wr32 (which route custom-chip and CIA addresses to the
chipset layer). Calls push the real 68k return address on the emulated stack, so code that
inspects or adjusts the stack still sees what it expects. Indirect jumps go through
dispatch(), which also routes calls into the fake OS library jump tables.

usage: m68k2c.py ACHAOS.bin ACHAOS.relocs.txt achaos.pkl symbols.txt OUTDIR
"""
import struct, sys, os, re, collections, pickle
from capstone import *
from capstone.m68k import *

BIN, RELOCS, PKL, SYMS, OUT = sys.argv[1:6]
img = open(BIN, 'rb').read()
relocs = set(int(l, 16) for l in open(RELOCS))
an = pickle.load(open(PKL, 'rb'))
code_addrs = set(an['code'])
funcs = set(an['funcs'])
names = {}
for l in open(SYMS):
    l = l.split('#')[0].strip()
    if l:
        a, rest = l.split(None, 1)
        names[int(a, 16)] = re.sub(r'\W', '_', rest.split(';')[0].strip().rstrip('?'))

PREFIX = os.environ.get('PREFIX', 'f_')   # the A500 program: PREFIX=o_ MAP=build_ocs/map.pkl
IMG = 0x00200000                      # load address of the code hunk in emulated chip RAM

# optional patches: changed constants, and C code added before or after an instruction
PATCH = {}      # (addr, oldvalue) -> newvalue
EXTRA_C = {}    # addr -> list of C statements run after the instruction
PRE_C = {}      # addr -> list of C statements run before the instruction (-C)
_pp = os.path.join(os.path.dirname(SYMS), 'patches.txt')
if os.path.exists(_pp):
    for l in open(_pp):
        l = l.split('#')[0].strip()
        if not l: continue
        if ' +C ' not in l and ' -C ' not in l: l = l.split(';')[0].strip()
        f = l.split(None, 2)
        if f[1] == '+C': EXTRA_C.setdefault(int(f[0], 16), []).append(f[2])
        elif f[1] == '-C': PRE_C.setdefault(int(f[0], 16), []).append(f[2])
        else:
            PATCH[(int(f[0], 16), int(f[1], 16))] = int(f[2], 16)
if os.environ.get('MAP'):             # tools/patches.txt is written for the A1200 program (tools/align.py)
    _m = pickle.load(open(os.environ['MAP'], 'rb'))['code']
    def _at(a):
        if a not in _m: sys.exit('patches.txt: %06X has no counterpart in the A500 program' % a)
        return _m[a]
    def _tr(l): return [re.sub(r'f_([0-9A-F]{6})', lambda m: PREFIX + '%06X' % _at(int(m.group(1), 16)), s) for s in l]
    PATCH = {(_at(a), v): n for (a, v), n in PATCH.items()}
    EXTRA_C = {_at(a): _tr(l) for a, l in EXTRA_C.items()}; PRE_C = {_at(a): _tr(l) for a, l in PRE_C.items()}
_used = set()
def pv(addr, v, fmt):
    """C text for constant v of the instruction at addr, switched if it is patched"""
    key = (addr, v & 0xFFFFFFFF)
    if key in PATCH: _used.add(key); return fmt(PATCH[key])
    return fmt(v)
md = Cs(CS_ARCH_M68K, CS_MODE_BIG_ENDIAN | CS_MODE_M68K_020); md.detail = True
def L(o): return struct.unpack('>I', img[o:o+4])[0]
_cache = {}
def dis(a):
    if a not in _cache:
        b = img[a:a+12]; w = struct.unpack('>H', b[:2])[0]
        if w & 0xF1F0 == 0x8100: b = struct.pack('>H', w | 0x4000)      # sbcd: see disasm.py
        _cache[a] = next(md.disasm(b, a, 1))
    return _cache[a]

COND = {'t': '1', 'f': '0', 'hi': '(!cpu.c && !cpu.z)', 'ls': '(cpu.c || cpu.z)', 'cc': '(!cpu.c)',
        'cs': '(cpu.c)', 'ne': '(!cpu.z)', 'eq': '(cpu.z)', 'vc': '(!cpu.v)', 'vs': '(cpu.v)',
        'pl': '(!cpu.n)', 'mi': '(cpu.n)', 'ge': '(cpu.n == cpu.v)', 'lt': '(cpu.n != cpu.v)',
        'gt': '(!cpu.z && cpu.n == cpu.v)', 'le': '(cpu.z || cpu.n != cpu.v)', 'ra': '1'}
T = {'b': 'u8', 'w': 'u16', 'l': 'u32'}
BITS = {'b': 8, 'w': 16, 'l': 32}
NB = {'b': 1, 'w': 2, 'l': 4}

class GenError(Exception): pass

def fname(a): return PREFIX + '%06X' % a

def reg(r):
    if M68K_REG_D0 <= r <= M68K_REG_D7: return 'cpu.d[%d]' % (r - M68K_REG_D0)
    if M68K_REG_A0 <= r <= M68K_REG_A7: return 'cpu.a[%d]' % (r - M68K_REG_A0)
    raise GenError('register %d' % r)
def isA(r): return M68K_REG_A0 <= r <= M68K_REG_A7

FMT = (M68K_AM_AREGI_INDEX_8_BIT_DISP, M68K_AM_AREGI_INDEX_BASE_DISP, M68K_AM_MEMI_POST_INDEX, M68K_AM_MEMI_PRE_INDEX,
       M68K_AM_PCI_INDEX_8_BIT_DISP, M68K_AM_PCI_INDEX_BASE_DISP, M68K_AM_PC_MEMI_POST_INDEX, M68K_AM_PC_MEMI_PRE_INDEX)
def extword_len(o):
    """length of the (brief or 68020 full format) extension word group at o"""
    w = struct.unpack('>H', img[o:o+2])[0]
    if not w & 0x100: return 2
    return 2 + (0, 0, 2, 4)[(w >> 4) & 3] + (0, 0, 2, 4)[w & 3]

def ext_len(op, sz, o):
    if op.type == M68K_OP_IMM: return 4 if sz == 'l' else 2
    if op.type != M68K_OP_MEM: return 0
    m = op.address_mode
    if m in FMT: return extword_len(o)
    if m in (M68K_AM_REGI_ADDR_DISP, M68K_AM_PCI_DISP, M68K_AM_ABSOLUTE_DATA_SHORT): return 2
    if m == M68K_AM_ABSOLUTE_DATA_LONG: return 4
    return 0

def basereg(op):
    if op.address_mode in (M68K_AM_REGI_ADDR, M68K_AM_REGI_ADDR_POST_INC, M68K_AM_REGI_ADDR_PRE_DEC): return op.reg
    return op.mem.base_reg

class Ctx:
    """per-instruction code builder"""
    def __init__(s, i):
        s.i = i; s.a = i.address; s.lines = []; s.tmp = 0
        mn = i.mnemonic
        s.base = mn.split('.')[0]
        s.sz = mn.split('.')[1] if '.' in mn else None
        s.rvals = {}
        for o in range(s.a + 2, s.a + i.size, 2):
            if o in relocs: s.rvals[L(o)] = o
        # extension word offsets per operand (for pc-relative targets)
        s.extoff = []
        off = s.a + 2
        if s.base == 'movem': off += 2
        imm_in_opcode = s.base in ('moveq', 'addq', 'subq') or (s.base in ('asl', 'asr', 'lsl', 'lsr', 'rol', 'ror', 'roxl', 'roxr'))
        for k, op in enumerate(i.operands):
            s.extoff.append(off)
            if op.type == M68K_OP_IMM and imm_in_opcode: continue
            if op.type == M68K_OP_IMM and s.base in ('btst', 'bset', 'bclr', 'bchg'): off += 2; continue
            off += ext_len(op, s.sz if s.sz else 'w', off)
    def t(s):
        s.tmp += 1; return 't%d' % s.tmp
    def emit(s, x): s.lines.append(x)
    def const(s, v):
        v &= 0xFFFFFFFF
        if v in s.rvals: return '0x%08Xu' % ((v + IMG) & 0xFFFFFFFF)
        return pv(s.a, v, lambda x: '0x%Xu' % x)
    def pcbase(s, k): return s.extoff[k]

    def addr(s, op, k, sz):
        """C expression (stored in a temp) for the operand's effective address; applies side effects"""
        m = op.address_mode; mm = op.mem
        step = NB[sz] if sz else 4
        if m == M68K_AM_REGI_ADDR: return reg(op.reg)
        if m == M68K_AM_REGI_ADDR_POST_INC:
            r = reg(op.reg)
            if op.reg == M68K_REG_A7 and step == 1: step = 2
            t = s.t(); s.emit('u32 %s = %s; %s += %d;' % (t, r, r, step)); return t
        if m == M68K_AM_REGI_ADDR_PRE_DEC:
            r = reg(op.reg)
            if op.reg == M68K_REG_A7 and step == 1: step = 2
            t = s.t(); s.emit('%s -= %d; u32 %s = %s;' % (r, step, t, r)); return t
        if m == M68K_AM_REGI_ADDR_DISP:
            return '(u32)(%s + %s)' % (reg(mm.base_reg), pv(s.a, mm.disp, lambda x: '(%d)' % x))
        if m in FMT: return s.indexed(op, k)
        if m == M68K_AM_PCI_DISP:
            tgt = s.pcbase(k) + mm.disp
            return '0x%08Xu' % (tgt + IMG)
        if m == M68K_AM_ABSOLUTE_DATA_SHORT: return '0x%Xu' % (struct.unpack('>h', img[s.extoff[k]:s.extoff[k]+2])[0] & 0xFFFFFFFF)
        if m == M68K_AM_ABSOLUTE_DATA_LONG: return s.const(L(s.extoff[k]))
        raise GenError('address mode %d' % m)

    def indexed(s, op, k):
        """modes 6 and 7.3, decoded from the extension words (brief, and the 68020 full format with
        scaled index, base displacement and memory indirection)"""
        o = s.extoff[k]
        w = struct.unpack('>H', img[o:o+2])[0]
        pc = op.address_mode in (M68K_AM_PCI_INDEX_8_BIT_DISP, M68K_AM_PCI_INDEX_BASE_DISP, M68K_AM_PC_MEMI_POST_INDEX, M68K_AM_PC_MEMI_PRE_INDEX)
        ix = 'cpu.%s[%d]' % ('a' if w >> 15 else 'd', (w >> 12) & 7)
        if not w >> 11 & 1: ix = '(u32)(s16)' + ix
        sc = 1 << ((w >> 9) & 3)
        if sc > 1: ix = '(%s) * %d' % (ix, sc)
        # base register number: from the instruction's effective address field
        opw = struct.unpack('>H', img[s.a:s.a+2])[0]
        dst = k == 1 and s.base in ('move',)
        if s.i.operands[0].type != M68K_OP_MEM or k == 0: dst = s.base == 'move' and k == 1
        ra = (opw >> 9) & 7 if dst else opw & 7
        mode = (opw >> 6) & 7 if dst else (opw >> 3) & 7
        assert (mode == 6) or (mode == 7 and ra == 3), hex(s.a)
        pc = mode == 7
        base = '0x%08Xu' % (o + IMG) if pc else 'cpu.a[%d]' % ra
        if not w & 0x100:
            d = ((w & 0xFF) ^ 0x80) - 0x80
            if pc: return '(u32)(0x%08Xu + %s)' % (o + d + IMG, ix)
            return '(u32)(%s + %s + (%d))' % (base, ix, d)
        def disp(o, n):
            if n < 2: return '0u', 0
            if n == 2: return '(u32)(%d)' % struct.unpack('>h', img[o:o+2])[0], 2
            v = L(o) + (IMG if o in relocs else 0)
            return '0x%08Xu' % (v & 0xFFFFFFFF), 4
        bd, n = disp(o + 2, (w >> 4) & 3)
        od, _ = disp(o + 2 + n, w & 3)
        if w & 0x80: base = '0u'
        if w & 0x40: ix = '0u'
        iis = w & 7
        if iis == 0: return '(u32)(%s + %s + %s)' % (base, bd, ix)
        if iis & 4: return '(u32)(rd32((u32)(%s + %s)) + %s + %s)' % (base, bd, ix, od)
        return '(u32)(rd32((u32)(%s + %s + %s)) + %s)' % (base, bd, ix, od)

    def operand(s, k, sz):
        """returns (read_expr, write_fn) ; read/write are evaluated once each"""
        op = s.i.operands[k]
        if op.type == M68K_OP_REG:
            r = op.reg
            if r in (M68K_REG_SR, M68K_REG_CCR):
                return ('get_sr()', lambda v: 'set_sr(%s);' % v) if r == M68K_REG_SR else ('get_ccr()', lambda v: 'set_ccr(%s);' % v)
            R = reg(r)
            rd = '(%s)%s' % (T[sz], R)
            if isA(r):
                return rd, (lambda v: '%s = %s;' % (R, v))
            if sz == 'l': return R, (lambda v: '%s = %s;' % (R, v))
            if sz == 'w': return rd, (lambda v: 'SETW(%s, %s);' % (R, v))
            return rd, (lambda v: 'SETB(%s, %s);' % (R, v))
        if op.type == M68K_OP_IMM:
            v = L(s.extoff[k]) if sz == 'l' and s.base not in ('moveq', 'addq', 'subq') else op.imm
            if sz == 'l': return s.const(v), None
            return pv(s.a, v & ((1 << BITS[sz]) - 1), lambda x: '(%s)0x%X' % (T[sz], x)), None
        if op.type == M68K_OP_MEM:
            ea = s.addr(op, k, sz)
            if not re.fullmatch(r't\d+|0x[0-9A-F]+u|cpu\.a\[\d\]', ea):
                t = s.t(); s.emit('u32 %s = %s;' % (t, ea)); ea = t
            return 'rd%d(%s)' % (BITS[sz], ea), (lambda v: 'wr%d(%s, %s);' % (BITS[sz], ea, v))
        raise GenError('operand type %d' % op.type)

    def ea_only(s, k):
        op = s.i.operands[k]
        if op.type != M68K_OP_MEM: raise GenError('need memory operand')
        return s.addr(op, k, None)

def cycles(i):
    """rough 68EC020 timing with caches off, running from chip RAM"""
    b = i.mnemonic.split('.')[0]
    n = 4
    if b in ('abcd', 'sbcd'): return n
    for op in i.operands:
        if op.type == M68K_OP_MEM: n += 4
        if op.type == M68K_OP_IMM and i.mnemonic.endswith('.l'): n += 2
    if b in ('mulu', 'muls'): n += 24
    if b in ('divu', 'divs'): n += 40
    if b == 'movem':
        bits = i.operands[0].register_bits if i.operands[0].type == M68K_OP_REG_BITS else i.operands[1].register_bits
        n += 4 * bin(bits).count('1')
    if b in ('bsr', 'jsr', 'rts'): n += 6
    return n

class Func:
    def __init__(s, entry):
        s.entry = entry
        s.body = []           # instruction addresses in order of discovery (emitted sorted)
        s.targets = set()     # internal labels
        s.calls = set()

def build_body(entry):
    f = Func(entry)
    seen = set(); stack = [entry]
    while stack:
        a = stack.pop()
        while a not in seen:
            if a != entry and a in funcs:        # falling or branching into another routine: tail call
                break
            if a not in code_addrs: break
            seen.add(a)
            i = dis(a); b = i.mnemonic.split('.')[0]
            t = branch_target(i)
            if t is not None and b not in ('bsr', 'jsr'):
                if not (t in funcs and t != entry):
                    f.targets.add(t); stack.append(t)
            if is_pc_index_jmp(i):
                ot = offset_table(i)
                ents = [ot[0] + v for v in ot[1]] if ot else branch_table(a + 2 + i.operands[0].mem.disp)
                for e in ents:
                    if not (e in funcs and e != entry): f.targets.add(e); stack.append(e)
            if b in ('rts', 'rte', 'jmp', 'bra'): break
            a += i.size
    f.body = sorted(seen)
    return f

def branch_table(base):
    ents = []; a = base
    while len(ents) < 128 and a in code_addrs:
        i = dis(a)
        if i.mnemonic not in ('bra.b', 'bra.w'): break
        ents.append(a); a += i.size
    return ents

def prev_insn(a):
    for k in (2, 4, 6, 8):
        if a - k in code_addrs and dis(a - k).size == k: return dis(a - k)
    return None

def offset_table(i_jmp):
    i_prev = prev_insn(i_jmp.address)
    if i_prev is None or i_prev.mnemonic != 'move.w': return None
    op0, op1 = i_prev.operands; jo = i_jmp.operands[0]
    if not (op0.type == M68K_OP_MEM and op0.address_mode == M68K_AM_PCI_INDEX_8_BIT_DISP and op1.type == M68K_OP_REG
            and op1.reg == jo.mem.index_reg): return None
    T = i_prev.address + 2 + op0.mem.disp; B = i_jmp.address + 2 + jo.mem.disp
    o = max(T, B); end = None; out = []
    while end is None or o < end:
        v = struct.unpack('>h', img[o:o+2])[0]; t = B + v
        if t <= o or t & 1 or t not in code_addrs: break
        out.append(v); end = t if end is None else min(end, t); o += 2
    return B, sorted(set(out))

def is_pc_index_jmp(i):
    return i.mnemonic == 'jmp' and i.operands[0].type == M68K_OP_MEM and i.operands[0].address_mode == M68K_AM_PCI_INDEX_8_BIT_DISP

def branch_target(i):
    b = i.mnemonic.split('.')[0]
    if b not in ('bra', 'bsr', 'jmp', 'jsr') and b[0] != 'b' and not b.startswith('db'): return None
    for k, op in enumerate(i.operands):
        if op.type == M68K_OP_BR_DISP: return i.address + 2 + op.br_disp.disp
        if op.type == M68K_OP_MEM:
            if op.address_mode == M68K_AM_ABSOLUTE_DATA_LONG and (i.address + 2) in relocs: return L(i.address + 2)
            if op.address_mode == M68K_AM_PCI_DISP: return i.address + 2 + op.mem.disp
    return None

def jump_to(t, f, cond=None):
    """C for a jump to image offset t from within function f"""
    if t in funcs and t != f.entry:
        s = '{ %s(esp_); return; }' % fname(t)
    elif t in f.body or t == f.entry:
        s = 'goto L_%06X;' % t
    else:
        s = '{ bad_jump(0x%Xu, esp_); return; }' % (t + IMG)
    return s

ALU = {'add', 'sub', 'and', 'or', 'eor', 'cmp', 'addi', 'subi', 'andi', 'ori', 'eori', 'cmpi', 'addq', 'subq'}

def gen_insn(i, f):
    c = Ctx(i); b = c.base; sz = c.sz; a = i.address
    nxt = a + i.size
    ops = i.operands
    c.emit('CYC(%d);' % cycles(i))
    def flags_logic(v, s_=None): c.emit('FLOG%d(%s);' % (BITS[s_ or sz], v))

    if b in ('move', 'movea') and not (ops[0].type == M68K_OP_REG and ops[0].reg in (M68K_REG_SR, M68K_REG_CCR)) and not (ops[1].type == M68K_OP_REG and ops[1].reg in (M68K_REG_SR, M68K_REG_CCR)):
        src, _ = c.operand(0, sz)
        t = c.t(); c.emit('%s %s = %s;' % (T[sz], t, src))
        if b == 'movea':
            c.emit('%s = %s;' % (reg(ops[1].reg), t if sz == 'l' else '(u32)(s16)' + t))
        else:
            _, w = c.operand(1, sz); c.emit(w(t)); flags_logic(t)
    elif b == 'move':       # sr/ccr moves
        src, _ = c.operand(0, 'w'); _, w = c.operand(1, 'w')
        t = c.t(); c.emit('u16 %s = %s;' % (t, src)); c.emit(w(t))
    elif b == 'moveq':
        v = ((ops[0].imm & 0xFF) ^ 0x80) - 0x80
        c.emit('%s = %s; FLOG32(%s);' % (reg(ops[1].reg), pv(a, v & 0xFFFFFFFF, lambda x: '0x%Xu' % x), reg(ops[1].reg)))
    elif b == 'lea':
        e = c.ea_only(0); c.emit('%s = %s;' % (reg(ops[1].reg), e))
    elif b == 'pea':
        e = c.ea_only(0); t = c.t(); c.emit('u32 %s = %s; cpu.a[7] -= 4; wr32(cpu.a[7], %s);' % (t, e, t))
    elif b == 'clr':
        _, w = c.operand(0, sz); c.emit(w('0')); c.emit('cpu.n = 0; cpu.z = 1; cpu.v = cpu.c = 0;')
    elif b == 'tst':
        src, _ = c.operand(0, sz); flags_logic(src)
    elif b in ('not', 'neg', 'negx'):
        src, w = c.operand(0, sz); t = c.t(); c.emit('%s %s = %s;' % (T[sz], t, src))
        if b == 'not': c.emit('%s = ~%s;' % (t, t)); flags_logic(t)
        else: c.emit('%s = SUB%d(%s, 0);' % (t, BITS[sz], t))
        c.emit(w(t))
    elif b == 'cmpm':            # (capstone shows its operands as plain registers)
        w0 = struct.unpack('>H', img[a:a+2])[0]; n = NB[sz]
        c.emit('{ u32 s_ = cpu.a[%d]; cpu.a[%d] += %d; %s sv_ = rd%d(s_); u32 d_ = cpu.a[%d]; cpu.a[%d] += %d; CMP%d(sv_, rd%d(d_)); }'
               % (w0 & 7, w0 & 7, n, T[sz], BITS[sz], w0 >> 9 & 7, w0 >> 9 & 7, n, BITS[sz], BITS[sz]))
    elif b in ALU:
        op0 = ops[0]
        if b in ('addq', 'subq') and ops[1].type == M68K_OP_REG and isA(ops[1].reg):
            c.emit('%s %s= %d;' % (reg(ops[1].reg), '+' if b == 'addq' else '-', op0.imm or 8)); return c
        if b in ('addq', 'subq'): s0 = '(%s)%d' % (T[sz], op0.imm or 8)
        else: s0, _ = c.operand(0, sz)
        ts = c.t(); c.emit('%s %s = %s;' % (T[sz], ts, s0))
        d0, w = c.operand(1, sz)
        if b in ('and', 'andi', 'or', 'ori', 'eor', 'eori') and ops[1].type == M68K_OP_REG and ops[1].reg in (M68K_REG_SR, M68K_REG_CCR):
            opc = {'and': '&', 'or': '|', 'eor': '^'}[b.rstrip('i')]
            reg_ = 'sr' if ops[1].reg == M68K_REG_SR else 'ccr'
            c.emit('set_%s(get_%s() %s %s);' % (reg_, reg_, opc, ts)); return c
        td = c.t(); c.emit('%s %s = %s;' % (T[sz], td, d0))
        bb = b.rstrip('iq') if b not in ('ori', 'andi', 'eori') else b[:-1]
        if b == 'addq': bb = 'add'
        if b == 'subq': bb = 'sub'
        if bb in ('cmp',): c.emit('CMP%d(%s, %s);' % (BITS[sz], ts, td)); return c
        if bb == 'add': c.emit('%s = ADD%d(%s, %s);' % (td, BITS[sz], ts, td))
        elif bb == 'sub': c.emit('%s = SUB%d(%s, %s);' % (td, BITS[sz], ts, td))
        else:
            c.emit('%s %s= %s;' % (td, {'and': '&', 'or': '|', 'eor': '^'}[bb], ts)); flags_logic(td)
        c.emit(w(td))
    elif b in ('adda', 'suba', 'cmpa'):
        s0, _ = c.operand(0, sz)
        v = s0 if sz == 'l' else '(u32)(s16)(%s)' % s0
        R = reg(ops[1].reg)
        if b == 'cmpa': c.emit('CMP32(%s, %s);' % (v, R))
        else: c.emit('%s %s= %s;' % (R, '+' if b == 'adda' else '-', v))
    elif b in ('addx', 'subx'):
        if img[a+1] & 8: raise GenError('memory addx/subx')
        s0, _ = c.operand(0, sz); ts = c.t(); c.emit('%s %s = %s;' % (T[sz], ts, s0))
        d0, w = c.operand(1, sz); td = c.t(); c.emit('%s %s = %s;' % (T[sz], td, d0))
        c.emit('%s = %s%d(%s, %s);' % (td, b.upper(), BITS[sz], ts, td)); c.emit(w(td))
    elif b in ('abcd', 'sbcd'):
        w0 = struct.unpack('>H', img[a:a+2])[0]; ry, rx = w0 & 7, w0 >> 9 & 7
        b = 'sbcd' if w0 >> 12 == 8 else 'abcd'
        if w0 & 8:
            c.emit('{ cpu.a[%d] -= %d; u8 s_ = rd8(cpu.a[%d]); cpu.a[%d] -= %d; u32 d_ = cpu.a[%d]; u8 v_ = %s8(s_, rd8(d_)); wr8(d_, v_); }'
                   % (ry, 2 if ry == 7 else 1, ry, rx, 2 if rx == 7 else 1, rx, b.upper()))
        else: c.emit('{ u8 v_ = %s8((u8)cpu.d[%d], (u8)cpu.d[%d]); SETB(cpu.d[%d], v_); }' % (b.upper(), ry, rx, rx))
    elif b in ('mulu', 'muls'):
        s0, _ = c.operand(0, 'w'); R = reg(ops[1].reg)
        if b == 'mulu': c.emit('%s = (u32)(u16)(%s) * (u32)(u16)%s;' % (R, s0, R))
        else: c.emit('%s = (u32)((s32)(s16)(%s) * (s32)(s16)%s);' % (R, s0, R))
        c.emit('FLOG32(%s);' % R)
    elif b in ('divu', 'divs'):
        if sz != 'w': raise GenError('long divide')
        s0, _ = c.operand(0, 'w'); R = reg(ops[1].reg)
        c.emit('%s(&%s, %s, 0x%Xu);' % ('DIVU' if b == 'divu' else 'DIVS', R, s0, a + IMG))
    elif b in ('asl', 'asr', 'lsl', 'lsr', 'rol', 'ror', 'roxl', 'roxr'):
        if len(ops) == 1:       # memory, count 1
            src, w = c.operand(0, 'w'); t = c.t()
            c.emit('u16 %s = (u16)SHIFT_%s(16, %s, 1);' % (t, b.upper(), src)); c.emit(w(t))
        else:
            if ops[0].type == M68K_OP_IMM: cnt = str(ops[0].imm or 8)
            else: cnt = '(%s & 63)' % reg(ops[0].reg)
            src, w = c.operand(1, sz); t = c.t()
            c.emit('%s %s = (%s)SHIFT_%s(%d, %s, %s);' % (T[sz], t, T[sz], b.upper(), BITS[sz], src, cnt)); c.emit(w(t))
    elif b in ('btst', 'bset', 'bclr', 'bchg'):
        if ops[0].type == M68K_OP_IMM: bit = str(ops[0].imm)
        else: bit = reg(ops[0].reg)
        if ops[1].type == M68K_OP_REG:
            R = reg(ops[1].reg); m = '(1u << ((%s) & 31))' % bit
            c.emit('cpu.z = !(%s & %s);' % (R, m))
            if b != 'btst': c.emit('%s %s;' % (R, {'bset': '|= ' + m, 'bclr': '&= ~' + m, 'bchg': '^= ' + m}[b]))
        else:
            src, w = c.operand(1, 'b'); t = c.t(); m = '(u8)(1u << ((%s) & 7))' % bit
            c.emit('u8 %s = %s; cpu.z = !(%s & %s);' % (t, src, t, m))
            if b != 'btst':
                c.emit('%s %s;' % (t, {'bset': '|= ' + m, 'bclr': '&= (u8)~' + m, 'bchg': '^= ' + m}[b])); c.emit(w(t))
    elif b in ('st', 'sf') or (b.startswith('s') and b[1:] in COND and b not in ('sub', 'subi', 'subq', 'subx', 'swap', 'suba')):
        _, w = c.operand(0, 'b'); c.emit(w('(%s) ? 0xFF : 0' % COND[b[1:]]))
    elif b == 'swap':
        R = reg(ops[0].reg); c.emit('%s = (%s >> 16) | (%s << 16); FLOG32(%s);' % (R, R, R, R))
    elif b == 'ext':
        R = reg(ops[0].reg)
        if sz == 'w': c.emit('SETW(%s, (u16)(s16)(s8)%s); FLOG16((u16)%s);' % (R, R, R))
        else: c.emit('%s = (u32)(s32)(s16)%s; FLOG32(%s);' % (R, R, R))
    elif b == 'exg':
        A_, B_ = reg(ops[0].reg), reg(ops[1].reg); c.emit('{ u32 x_ = %s; %s = %s; %s = x_; }' % (A_, A_, B_, B_))
    elif b == 'movem':
        if ops[0].type == M68K_OP_REG_BITS:   # registers -> memory
            bits = ops[0].register_bits; op = ops[1]; store = True
        else:
            bits = ops[1].register_bits; op = ops[0]; store = False
        regs = [k for k in range(16) if bits >> k & 1]
        n = NB[sz]
        R = lambda k: 'cpu.d[%d]' % k if k < 8 else 'cpu.a[%d]' % (k - 8)
        if op.address_mode == M68K_AM_REGI_ADDR_PRE_DEC:
            An = reg(basereg(op))
            for k in reversed(regs):
                c.emit('%s -= %d; wr%d(%s, (%s)%s);' % (An, n, BITS[sz], An, T[sz], R(k)))
        elif op.address_mode == M68K_AM_REGI_ADDR_POST_INC:
            An = reg(basereg(op))
            for k in regs:
                v = 'rd32(%s)' % An if sz == 'l' else '(u32)(s16)rd16(%s)' % An
                c.emit('{ u32 v_ = %s; %s += %d; %s = v_; }' % (v, An, n, R(k)))
        else:
            e = c.addr(op, 1 if ops[0].type == M68K_OP_REG_BITS else 0, sz)
            t = c.t(); c.emit('u32 %s = %s;' % (t, e))
            for k in regs:
                if store: c.emit('wr%d(%s, (%s)%s); %s += %d;' % (BITS[sz], t, T[sz], R(k), t, n))
                else:
                    v = 'rd32(%s)' % t if sz == 'l' else '(u32)(s16)rd16(%s)' % t
                    c.emit('%s = %s; %s += %d;' % (R(k), v, t, n))
    elif b == 'link':
        R = reg(ops[0].reg)
        c.emit('cpu.a[7] -= 4; wr32(cpu.a[7], %s); %s = cpu.a[7]; cpu.a[7] += (u32)(s32)(%d);' % (R, R, struct.unpack('>h', img[a+2:a+4])[0]))
    elif b == 'unlk':
        R = reg(ops[0].reg)
        c.emit('cpu.a[7] = %s; %s = rd32(cpu.a[7]); cpu.a[7] += 4;' % (R, R))
    elif b == 'nop':
        pass
    elif b in ('bsr', 'jsr'):
        t = branch_target(i)
        c.emit('u32 sp_ = cpu.a[7]; PUSH32(0x%08Xu);' % (nxt + IMG))
        if t is not None and b == 'bsr' or (t is not None and ops[0].type == M68K_OP_MEM and ops[0].address_mode in (M68K_AM_ABSOLUTE_DATA_LONG, M68K_AM_PCI_DISP)):
            if t in funcs: c.emit('%s(cpu.a[7]);' % fname(t)); f.calls.add(t)
            else: c.emit('dispatch(0x%08Xu);' % (t + IMG))
        else:
            e = c.ea_only(0); c.emit('dispatch(%s);' % e)
        c.emit('CALL_CHECK(sp_, 0x%08Xu);' % (nxt + IMG))
    elif b == 'jmp' and is_pc_index_jmp(i):
        mm = ops[0].mem; base = a + 2 + mm.disp
        w_ = struct.unpack('>H', img[a+2:a+4])[0]           # (capstone leaves out the 68020's index scale)
        assert not w_ & 0x100, hex(a)
        ix = reg(mm.index_reg); ixe = ix if w_ & 0x800 else '(u32)(s16)%s' % ix
        ixe = '((%s) * %d)' % (ixe, 1 << (w_ >> 9 & 3))
        c.emit('switch ((s32)(%s)) {' % ixe)
        ot = offset_table(i)
        if ot:
            for v in ot[1]: c.emit('case %d: %s' % (v, jump_to(base + v, f)))
        else:
            for e in branch_table(base):
                c.emit('case %d: %s' % (e - base, jump_to(e, f)))
        c.emit('default: bad_jump(0x%08Xu + %s, esp_); return; }' % (base + IMG, ixe))
    elif b == 'jmp':
        t = branch_target(i)
        if t is not None and ops[0].address_mode in (M68K_AM_ABSOLUTE_DATA_LONG, M68K_AM_PCI_DISP):
            c.emit(jump_to(t, f))
        else:
            e = c.ea_only(0); c.emit('{ dispatch_esp(%s, esp_); return; }' % e)
    elif b == 'bra':
        t = branch_target(i)
        if t <= a: c.emit('TICK();')
        c.emit(jump_to(t, f))
    elif b.startswith('db'):
        cc = b[2:]; cc = 'f' if cc == 'ra' else cc
        R = reg(ops[0].reg); t = branch_target(i)
        c.emit('if (!%s) { u16 n_ = (u16)%s - 1; SETW(%s, n_); if (n_ != 0xFFFF) { TICK(); %s } }' % (COND[cc], R, R, jump_to(t, f)))
    elif b[0] == 'b' and b[1:] in COND:
        t = branch_target(i)
        c.emit('if %s { %s%s }' % (COND[b[1:]], 'TICK(); ' if t <= a else '', jump_to(t, f)))
    elif b == 'rts':
        c.emit('RTS();')
    elif b == 'rte':
        c.emit('cpu.a[7] += 6; return;')
    elif b == 'illegal':
        c.emit('game_assert(0x%08Xu);' % (a + IMG))      # debug assertion: report it and go on
    else:
        raise GenError('unhandled %s %s' % (i.mnemonic, i.op_str))
    return c

def gen_func(f):
    out = []
    nm = names.get(f.entry)
    out.append('/* %s */' % (nm or ''))
    out.append('void %s(u32 esp_) {' % fname(f.entry))
    out.append('    FENTER(0x%08Xu);' % (f.entry + IMG))
    if f.body and f.body[0] != f.entry:          # shared code below the entry point
        out.append('    goto L_%06X;' % f.entry); f.targets.add(f.entry)
    prev_end = None
    for a in f.body:
        i = dis(a)
        if prev_end is not None and a != prev_end:
            # previous instruction fell through to a non-body address: tail call or error
            pass
        if a in f.targets or a == f.entry and f.entry in f.targets:
            out.append('L_%06X: ;' % a)
        for x in PRE_C.get(a, []): out.append('    { %s } /* before %06X */' % (x, a))
        c = gen_insn(i, f)
        for x in EXTRA_C.get(a, []): c.emit(x)
        txt = ' '.join(c.lines)
        out.append('    { %s } /* %06X %s %s */' % (txt, a, i.mnemonic, i.op_str))
        b = i.mnemonic.split('.')[0]
        nxt = a + i.size
        if b not in ('rts', 'rte', 'jmp', 'bra'):
            if nxt not in f.body or (nxt in funcs and nxt != f.entry):
                # fall through out of this body
                if nxt in funcs: out.append('    %s(esp_); return;' % fname(nxt))
                else: out.append('    fell_off(0x%08Xu, esp_); return;' % (nxt + IMG))
            elif f.body[f.body.index(a) + 1] != nxt:
                out.append('    goto L_%06X;' % nxt); f.targets.add(nxt)
        prev_end = nxt
    out.append('}')
    # labels may have been added late (goto for fallthrough) - re-emit
    return out

def main():
    os.makedirs(OUT, exist_ok=True)
    order = sorted(funcs)
    bodies = {}
    errors = []
    for e in order:
        if e not in code_addrs: continue
        bodies[e] = build_body(e)
    # second pass: generate (labels for fallthrough gotos are discovered during generation, so run twice)
    texts = {}
    for e, f in bodies.items():
        try:
            gen_func(f); texts[e] = gen_func(f)
        except GenError as ex:
            errors.append('%06X: %s' % (e, ex))
    if errors:
        print('\n'.join(errors[:40])); print(len(errors), 'errors'); sys.exit(1)
    # strip unused labels
    for e, lines in texts.items():
        used = set(re.findall(r'goto (L_[0-9A-F]{6})', '\n'.join(lines)))
        texts[e] = [l for l in lines if not (l.startswith('L_') and l.split(':')[0] not in used)]
    hdr = ['/* generated by tools/m68k2c.py - do not edit */', '#pragma once', '#define %sSIZE 0x%Xu' % (PREFIX, len(img))]
    hdr += ['void %s(u32 esp_);' % fname(e) for e in texts]
    open(os.path.join(OUT, 'funcs.h'), 'w').write('\n'.join(hdr) + '\n')
    keys = list(texts); per = 60; nfiles = 0
    for k in range(0, len(keys), per):
        with open(os.path.join(OUT, 'code_%02d.c' % nfiles), 'w') as fo:
            fo.write('/* generated by tools/m68k2c.py - do not edit */\n#include "../src/m68k.h"\n#include "funcs.h"\n#include "../src/hooks.h"\n\n')
            for e in keys[k:k + per]: fo.write('\n'.join(texts[e]) + '\n\n')
        nfiles += 1
    with open(os.path.join(OUT, 'dispatch_table.c'), 'w') as fo:
        fo.write('/* generated */\n#include "../src/m68k.h"\n#include "funcs.h"\n')
        fo.write('const DispatchEntry %stable[] = {\n' % PREFIX)
        for e in sorted(texts): fo.write('  { 0x%08Xu, %s, "%s" },\n' % (e + IMG, fname(e), names.get(e, '')))
        fo.write('};\nconst int %scount = %d;\n' % (PREFIX, len(texts)))
    missing = set(PATCH) - _used
    if missing: print('WARNING: patches not applied:', ', '.join('%06X/%X' % k for k in sorted(missing)))
    n_insn = sum(len(f.body) for f in bodies.values())
    print('functions %d, emitted instructions %d (unique %d), files %d' % (len(texts), n_insn, len(code_addrs), nfiles))

main()
