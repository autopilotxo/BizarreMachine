#!/usr/bin/env python3
"""Call-graph / query helper over the disasm pickle.
  cg.py range START END        print listing lines for address range
  cg.py callees ADDR [depth]   functions called (transitively) from routine at ADDR
  cg.py callers ADDR           who calls ADDR
  cg.py backedges START END    branches inside range that jump backwards (loops)"""
import pickle,sys,re
d=pickle.load(open('build/achaos.pkl','rb')); code=d['code']; xref=d['xref']; funcs=set(d['funcs'])
addrs=sorted(code)
lines={}
for l in open('build/achaos.s'):
    m=re.search(r'; ([0-9A-F]{6})',l)
    if m: lines[int(m.group(1),16)]=l.rstrip()[:118]
def tgt(a):
    s,m,o=code[a]; mm=re.search(r'\$([0-9a-f]+)$',o)
    if m.split('.')[0] in('bsr','jsr','bra','jmp') or m.startswith('b') or m.startswith('db'):
        if mm and '(' not in o: return int(mm.group(1),16)
        mm=re.search(r'\$([0-9a-f]+)\.l$',o)
        if mm: return int(mm.group(1),16)
def body(f):
    """addresses reachable from f without following calls"""
    seen=set(); st=[f]
    while st:
        a=st.pop()
        while a in code and a not in seen:
            seen.add(a); s,m,o=code[a]; mn=m.split('.')[0]; t=tgt(a)
            if t is not None and mn not in('bsr','jsr'): st.append(t)
            if mn in('rts','rte','jmp','bra'): break
            a+=s
    return seen
def callees(f):
    r=[]
    for a in sorted(body(f)):
        s,m,o=code[a]
        if m.split('.')[0] in('bsr','jsr'):
            t=tgt(a); r.append((a,t,o))
    return r
cmd=sys.argv[1]
if cmd=='range':
    s,e=int(sys.argv[2],16),int(sys.argv[3],16)
    for a in addrs:
        if s<=a<e: print(lines.get(a,''))
elif cmd=='callees':
    f=int(sys.argv[2],16); dep=int(sys.argv[3]) if len(sys.argv)>3 else 1
    def rec(f,lv,seen):
        for a,t,o in callees(f):
            print('  '*lv+'%06X -> %s  (%d insns)'%(a,('%06X'%t) if t is not None else o, len(body(t)) if t is not None else 0))
            if t is not None and lv+1<dep and t not in seen: seen.add(t); rec(t,lv+1,seen)
    rec(f,0,{f})
elif cmd=='callers':
    f=int(sys.argv[2],16); print(' '.join('%06X'%x for x in xref.get(f,[])))
elif cmd=='backedges':
    s,e=int(sys.argv[2],16),int(sys.argv[3],16)
    for a in addrs:
        if s<=a<e:
            t=tgt(a)
            if t is not None and t<=a and code[a][1].split('.')[0] not in ('bsr','jsr'): print('%06X -> %06X  %s'%(a,t,lines.get(a,'').strip()))
