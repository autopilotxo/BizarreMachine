#!/usr/bin/env python3
"""Recursive-descent 68020 disassembler for the unpacked Chaos Engine 2 AGA executable (seven.bin).
Control flow is followed from the entry point and from extra seeds (tools/seeds.txt).
Pointer-derived guesses (relocated longs, lea/move #label) are traced speculatively and
only accepted when everything they reach decodes as plausible code."""
import struct, sys, os, re, json, collections, pickle
from capstone import *
from capstone.m68k import *

BIN, RELOCS, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
img = open(BIN,'rb').read()
relocs = set(int(l,16) for l in open(RELOCS))
N = int(os.environ.get('CODE_END','3117C'),16)   # end of code+data (reloc table offset); BSS after. The A500 version: CODE_END=30940
CODE_END = N
def L(o): return struct.unpack('>I', img[o:o+4])[0]
def W(o): return struct.unpack('>H', img[o:o+2])[0]

md = Cs(CS_ARCH_M68K, CS_MODE_BIG_ENDIAN | CS_MODE_M68K_020); md.detail = True
COND = {'bhi','bls','bcc','bcs','bne','beq','bvc','bvs','bpl','bmi','bge','blt','bgt','ble'}
BAD_MN = {'illegal','chk','movep','moves','stop','reset','trap','trapv','rtd','rtr','cas','cas2',
          'callm','rtm','bkpt','pack','unpk','cmp2','chk2','movec','tas','nbcd'}
cache = {}
def dis(a):
    if a in cache: return cache[a]
    i=None
    if 0 <= a < N and not a & 1:
        b=img[a:a+12]
        if W(a) & 0xF1F0 == 0x8100: b=struct.pack('>H', W(a) | 0x4000)   # sbcd: capstone gets its length wrong; abcd stands in
        try: i = next(md.disasm(b, a, 1))
        except StopIteration: i=None
    cache[a]=i
    return i

def target_of(i):
    for op in i.operands:
        if op.type == M68K_OP_BR_DISP: return i.address + 2 + op.br_disp.disp
        if op.type == M68K_OP_MEM:
            if op.address_mode == M68K_AM_ABSOLUTE_DATA_LONG and (i.address+2) in relocs: return L(i.address+2)
            if op.address_mode == M68K_AM_PCI_DISP: return i.address + 2 + op.mem.disp
    return None

def pointers_in(i):
    res=[]
    for o in range(i.address+2, i.address+i.size, 2):
        if o in relocs: res.append(L(o))
    for op in i.operands:
        if op.type == M68K_OP_MEM and op.address_mode == M68K_AM_PCI_DISP: res.append(i.address+2+op.mem.disp)
    return res

def fullext(o):
    """68020 full-format extension word at o: (length, valid)"""
    w=W(o)
    if not w & 0x100: return 2, True
    bd=(w>>4)&3; iis=w&7
    n=2+{0:0,1:0,2:2,3:4}[bd]+{0:0,1:0,2:2,3:4}[iis&3]
    return n, not (w&8) and bd!=0 and iis!=4 and not (w&0x40 and iis>3)

IDX=(M68K_AM_AREGI_INDEX_8_BIT_DISP, M68K_AM_AREGI_INDEX_BASE_DISP, M68K_AM_MEMI_POST_INDEX, M68K_AM_MEMI_PRE_INDEX,
     M68K_AM_PCI_INDEX_8_BIT_DISP, M68K_AM_PCI_INDEX_BASE_DISP, M68K_AM_PC_MEMI_POST_INDEX, M68K_AM_PC_MEMI_PRE_INDEX)
def plausible(i, a, strict=True):
    if i is None or i.id == 0: return False
    if a in relocs or (a-2) in relocs: return False       # a relocated long is data
    for o in range(a+2, a+i.size):                        # reloc must sit on an extension word boundary
        if o in relocs and (o-a) % 2: return False
    m=i.mnemonic.split('.')[0]
    if W(a) == 0x4AFC and (img[a+2] == 0x60 or W(a+2) == 0x4E75): return True   # debug assert: illegal ; bra.b over a message
    if m in BAD_MN: return False
    for k,op in enumerate(i.operands):                     # 020 full-format extension words must be well formed
        if op.type == M68K_OP_MEM and op.address_mode in IDX and k == 0 and i.operands[0].type == M68K_OP_MEM:
            if not fullext(a+2+(2 if m=='movem' else 0))[1]: return False
    if strict and (m[0] == 'f' or m.startswith('p') and m not in ('pea',)): return False   # FPU/MMU: not used by this game
    if W(a) == 0 : return False                           # ori.b #x,d0 = zero words: data
    if strict and m in ('ori','andi','eori') and any(op.type==M68K_OP_REG and op.reg in (M68K_REG_SR,M68K_REG_CCR) for op in i.operands): return False
    return True

def datafree(p, new):
    """extra checks for speculative entries: small-number tables decode as ori/btst runs"""
    i=new.get(p)
    if i is None: return False
    if i.mnemonic.split('.')[0] in ('ori','andi','eori','btst','bset','bclr','bchg') and img[p]==0: return False
    run=0; prev=None
    for a in sorted(new):
        w=W(a)
        if w>>8==0 and w==prev: run+=1
        else: run=0
        if run>=2: return False
        prev=w
    return True

def branch_table(base):
    """entries of a table of bra instructions (jmp table(pc,dn) targets)"""
    ents=[]; a=base
    while len(ents) < 128:
        i=dis(a)
        if i is None or i.mnemonic not in ('bra.b','bra.w'): break
        ents.append(a); a+=i.size
    return ents

def offset_table(i_prev, i_jmp):
    """move.w T(pc,dX),dN ; jmp B(pc,dN.w)  ->  targets B + word[T...] (table runs up to the first target)"""
    if i_prev is None or i_prev.mnemonic != 'move.w': return []
    op0, op1 = i_prev.operands
    jo = i_jmp.operands[0]
    if not (op0.type == M68K_OP_MEM and op0.address_mode == M68K_AM_PCI_INDEX_8_BIT_DISP and op1.type == M68K_OP_REG
            and op1.reg == jo.mem.index_reg): return []
    T = i_prev.address + 2 + op0.mem.disp; B = i_jmp.address + 2 + jo.mem.disp
    o = max(T, B); end = None; out = []
    while end is None or o < end:
        v = struct.unpack('>h', img[o:o+2])[0]; t = B + v
        if t <= o or t >= N or t & 1: break
        out.append(t); end = t if end is None else min(end, t); o += 2
        if len(out) > 256: break
    return out

def self_offset_table(a_jmp, new):
    """lea T(pc),aN ; adda.w (aN,dX.w),aN ; jsr/jmp (aN)  ->  targets T + word[T...]"""
    i_j = dis(a_jmp); jo = i_j.operands[0]
    if jo.type != M68K_OP_MEM or jo.address_mode != M68K_AM_REGI_ADDR: return []
    an = jo.reg
    i_add = None; i_lea = None
    for k in (2, 4):
        p = new.get(a_jmp - k) or code.get(a_jmp - k)
        if p is not None and p.address + p.size == a_jmp: i_add = p; break
    if i_add is None or i_add.mnemonic != 'adda.w' or i_add.operands[1].reg != an: return []
    for k in (4, 6):
        p = new.get(i_add.address - k) or code.get(i_add.address - k)
        if p is not None and p.address + p.size == i_add.address: i_lea = p; break
    if i_lea is None or not i_lea.mnemonic.startswith('lea') or i_lea.operands[1].reg != an: return []
    if i_lea.operands[0].address_mode != M68K_AM_PCI_DISP: return []
    T = i_lea.address + 2 + i_lea.operands[0].mem.disp
    o = T; end = None; out = []
    while end is None or o < end:
        v = struct.unpack('>h', img[o:o+2])[0]; t = T + v
        if t <= o or t >= N or t & 1: break
        out.append(t); end = t if end is None else min(end, t); o += 2
        if len(out) > 256: break
    return out

def trace(starts, code, strict):
    """Trace from starts. strict=True: return None on any implausible instruction."""
    new={}; stack=list(starts); calls=set()
    while stack:
        a=stack.pop()
        while True:
            if a in code or a in new: break
            i=dis(a)
            if not plausible(i,a,strict):
                if strict: return None
                break
            prev_i = new.get(a - 4) or new.get(a - 2) or new.get(a - 6)
            if prev_i is not None and prev_i.address + prev_i.size != a: prev_i = None
            new[a]=i
            m=i.mnemonic.split('.')[0]
            t = target_of(i) if (m in ('bra','bsr','jmp','jsr','dbra','dbf','dbeq','dbne') or m in COND) else None
            if t is not None:
                if not (0 <= t < N):
                    if strict: return None
                else:
                    stack.append(t)
                    if m in ('bsr','jsr'): calls.add(t)
            if m == 'jmp' and i.operands[0].type == M68K_OP_MEM and i.operands[0].address_mode == M68K_AM_PCI_INDEX_8_BIT_DISP:
                stack.extend(branch_table(a + 2 + i.operands[0].mem.disp))
                stack.extend(offset_table(prev_i, i))
            if m == 'jsr' and i.operands[0].type == M68K_OP_MEM and i.operands[0].address_mode == M68K_AM_PCI_INDEX_8_BIT_DISP:
                b0 = a + 2 + i.operands[0].mem.disp           # (some tables start at entry 1)
                for t2 in branch_table(b0) + (branch_table(b0 + 4) if not branch_table(b0) else []):
                    stack.append(t2); calls.add(t2)
            if m in ('jsr','jmp'):
                for t2 in self_offset_table(a, new):
                    stack.append(t2); calls.add(t2)
            if m in ('rts','rte','jmp','bra'): break
            a += i.size
    # overlapping instructions => reject in strict mode
    if strict:
        own={}
        for a,i in list(code.items())+list(new.items()):
            for b in range(a, a+i.size):
                if b in own and own[b]!=a: return None
                own[b]=a
    return new, calls

code={}; funcs=set([0]); seeds_used=[]
extra=[]
sp=os.environ.get('SEEDS') or os.path.join(os.path.dirname(__file__),'seeds.txt')
if os.path.exists(sp):
    for l in open(sp):
        l=l.split('#')[0].strip()
        if l: extra.append(int(l.split()[0],16))
r=trace([0]+extra, code, False); code.update(r[0]); funcs|=r[1]|set(extra)

# speculative pointer seeds, repeated until nothing new is accepted
rejected=set()
for rnd in range(30):
    cand=set()
    for a,i in code.items():
        for p in pointers_in(i):
            if p in code and p not in funcs and i.mnemonic.split('.')[0] in ('lea','pea','move','movea'):
                funcs.add(p); seeds_used.append(p)          # pointer to a known instruction: alternate entry
            if p not in code and 0<=p<N and not p&1: cand.add(p)
    owned=set()
    for a,i in code.items(): owned.update(range(a,a+i.size))
    for rr in relocs:                                      # pointer tables in data
        if rr not in owned and rr < N:
            p=L(rr)
            if p in code and p not in funcs: funcs.add(p); seeds_used.append(p)
            if 0<=p<CODE_END and not p&1 and p not in code: cand.add(p)
    cand-=rejected
    acc=0
    for p in sorted(cand):
        if p in code: continue
        r=trace([p], code, True)
        if r is None or not r[0] or not datafree(p, r[0]): rejected.add(p); continue
        code.update(r[0]); funcs.add(p); funcs|=r[1]; acc+=1; seeds_used.append(p)
    if not acc: break

# self-relative offset tables anywhere: lea T(pc),aN ; adda.w (aN,dX.w),aN  (the jump may come later)
def table_targets(T):
    o = T; end = None; out = []
    while end is None or o < end:
        v = struct.unpack('>h', img[o:o+2])[0]; t = T + v
        if t <= o or t >= N or t & 1: break
        out.append(t); end = t if end is None else min(end, t); o += 2
        if len(out) > 256: break
    return out
for rnd in range(5):
    added = 0
    for a, i in sorted(code.items()):
        if not i.mnemonic.startswith('lea') or i.operands[0].type != M68K_OP_MEM or i.operands[0].address_mode != M68K_AM_PCI_DISP: continue
        nx = code.get(a + i.size)
        an = i.operands[1].reg
        if nx is None or nx.mnemonic != 'adda.w' or nx.operands[1].reg != an: continue
        op = nx.operands[0]
        if op.type != M68K_OP_MEM or op.address_mode not in (7, 8) or op.mem.base_reg != an: continue
        for t in table_targets(a + 2 + i.operands[0].mem.disp):
            if t not in funcs:
                if t in code: funcs.add(t); added += 1; continue
                r = trace([t], code, True)
                if r is None or not r[0] or not datafree(t, r[0]): continue      # a table of data offsets
                code.update(r[0]); funcs.add(t); funcs |= r[1]; added += 1
    if not added: break
    print('offset tables: %d targets' % added)

# gap sweep: routines only referenced from level/object data (code offsets computed at run time)
gap_found = []
owned=set()
for a,i in code.items(): owned.update(range(a,a+i.size))
a = 0
while a < CODE_END:
    if a in owned: a += 2; continue
    r = trace([a], code, True)
    ok = False
    if r is not None and r[0] and datafree(a, r[0]):
        ins = sorted(r[0].items())
        last = ins[-1][1]
        # must look like a routine: >= 3 instructions, contiguous from the start, ends in rts/jmp/bra
        contiguous = all(ins[k][0] + ins[k][1].size == ins[k+1][0] for k in range(min(2, len(ins)-1)))
        ends = any(i.mnemonic in ('rts',) for _, i in ins)
        if len(ins) >= 3 and contiguous and ends and not any(i.mnemonic.startswith(('ori','andi','eori')) and img[b]==0 for b, i in ins[:3]):
            code.update(r[0]); funcs.add(a); funcs |= r[1]; gap_found.append(a); ok = True
            for b, i in r[0].items(): owned.update(range(b, b + i.size))
    a += 2
print('gap sweep: %d extra routines' % len(gap_found))

labels=collections.defaultdict(set); xref=collections.defaultdict(set)
for a,i in code.items():
    m=i.mnemonic.split('.')[0]
    t = target_of(i) if (m in ('bra','bsr','jmp','jsr') or m.startswith('db') or m in COND) else None
    if t is not None: labels[t].add('loc'); xref[t].add(a)
    for p in pointers_in(i):
        if p!=t: labels[p].add('ref'); xref[p].add(a)
own=set()
for a,i in code.items(): own.update(range(a,a+i.size))
c=collections.Counter(i.mnemonic for i in code.values())
print('instructions',len(code),'code bytes',len(own),'functions',len(funcs),'pointer seeds accepted',len(seeds_used),'rejected',len(rejected))
print('suspicious:',{k:c[k] for k in ('ori.b','chk.l','movep.w','illegal','rte') if c[k]})
pickle.dump({'code':{a:(i.size,i.mnemonic,i.op_str) for a,i in code.items()},
             'labels':{k:sorted(v) for k,v in labels.items()},
             'xref':{k:sorted(v) for k,v in xref.items()},'funcs':sorted(funcs),'ptrseeds':sorted(seeds_used)}, open(OUT+'.pkl','wb'))
