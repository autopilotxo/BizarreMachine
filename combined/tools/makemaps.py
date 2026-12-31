#!/usr/bin/env python3
"""translate/maps/*.map from the analysis of the three programs (tools/disasm.py and align.py of each port):
  H GAME PREFIX LOADADDRESS CRC   C ADDR SIZES (instructions from ADDR, their sizes in words)   F routine entries
  N ADDR NAME   P ADDR KIND [OLD] TEXT  the port's changes: b/a = C code before/after, c = constant, w = constant if wide"""
import os, pickle, re, sys
here = os.path.dirname(os.path.abspath(__file__)) + '/../'
def crc16(d):
    t = []
    for i in range(256):
        c = i
        for _ in range(8): c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
        t.append(c)
    c = 0
    for x in d: c = t[(c ^ x) & 255] ^ (c >> 8)
    return c
def make(out, game, prefix, load, binf, pkl, syms, patches, mapf=None):
    img = open(here + binf, 'rb').read(); an = pickle.load(open(here + pkl, 'rb')); code = an['code']
    o = ['H %s %s %X %X' % (game, prefix, load, crc16(img))]
    cur = None; run = ''; start = 0
    for a in sorted(code):
        if a != cur or len(run) >= 100:
            if run: o.append('C %X %s' % (start, run))
            start = a; run = ''
        run += str(code[a][0] // 2); cur = a + code[a][0]
    o.append('C %X %s' % (start, run))
    fs = sorted(an['funcs'])
    for k in range(0, len(fs), 20): o.append('F ' + ' '.join('%X' % x for x in fs[k:k + 20]))
    for l in open(here + syms):
        l = l.split('#')[0].strip()
        if l: a, rest = l.split(None, 1); o.append('N %X %s' % (int(a, 16), re.sub(r'\W', '_', rest.split(';')[0].strip().rstrip('?'))))
    m = pickle.load(open(here + mapf, 'rb'))['code'] if mapf else None
    at = (lambda a: m[a]) if m else (lambda a: a)
    tr = (lambda s: re.sub(r'f_([0-9A-F]{6})', lambda x: prefix + '%06X' % m[int(x.group(1), 16)], s)) if m else (lambda s: s)
    for l in open(here + patches):
        l = l.split('#')[0].strip()
        if not l: continue
        if ' +C ' not in l and ' -C ' not in l: l = l.split(';')[0].strip()
        f = l.split(None, 2); a = at(int(f[0], 16))
        if f[1] in ('+C', '-C'): o.append('P %X %s %s' % (a, 'a' if f[1] == '+C' else 'b', tr(f[2])))
        else:
            v = f[2].split()
            if v[-1] == '@wide': o.append('P %X w %X %s' % (a, int(f[1], 16), v[0]))
            else: o.append('P %X c %X %s' % (a, int(f[1], 16), f[2]))
    open(here + 'translate/maps/' + out + '.map', 'w').write('\n'.join(o) + '\n')
    print(out, len(code), 'instructions', len(fs), 'routines', os.path.getsize(here + 'translate/maps/' + out + '.map'), 'bytes')
make('ce1', 'ce1', 'f_', 0x10000, '../recomp/build/ACHAOS.bin', '../recomp/build/achaos.pkl', '../recomp/tools/symbols.txt', '../recomp/tools/tall_patches.txt')
make('ce2', 'ce2', 'f_', 0x200000, '../recomp2/build/CHAOS2.bin', '../recomp2/build/chaos2.pkl', '../recomp2/tools/symbols.txt', '../recomp2/tools/patches.txt')
make('ce2_a500', 'ce2', 'o_', 0x200000, '../recomp2/build_ocs/CHAOS2.bin', '../recomp2/build_ocs/chaos2.pkl', '../recomp2/tools/symbols.txt', '../recomp2/tools/patches.txt', '../recomp2/build_ocs/map.pkl')
