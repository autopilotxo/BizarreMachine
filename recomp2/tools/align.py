#!/usr/bin/env python3
"""Lines up the A500 program with the A1200 one, instruction by instruction: which address and which game
variable of the one is which of the other. align.py [-v] writes build_ocs/map.pkl: {code, a5}."""
import pickle,re,sys,collections,difflib
A=pickle.load(open('build/chaos2.pkl','rb'))['code']; O=pickle.load(open('build_ocs/chaos2.pkl','rb'))['code']
ka,ko=sorted(A),sorted(O)
def tok(c,strict):
    m,o=c[1],c[2]
    o=re.sub(r'\$[0-9a-f]+\.l','ABS',o); o=re.sub(r'\$[0-9a-f]+\(pc','PC(pc',o)
    if m.startswith('b') and not m.startswith(('bt','bs','bc')) or m.split('.')[0] in ('bsr','bcc','bcs') or m.startswith('db'): o=re.sub(r'\$[0-9a-f]+','T',o)
    o=re.sub(r'-?\$[0-9a-f]+\(a5\)','V(a5)',o)
    if not strict: o=re.sub(r'-?\$[0-9a-f]+','N',o); m=m.split('.')[0] if m[0]=='b' else m
    return m+' '+o
ta=[tok(A[a],1) for a in ka]; to=[tok(O[a],1) for a in ko]
def anchors(x,y,k):
    def idx(t):
        d=collections.defaultdict(list)
        for i in range(len(t)-k+1): d[tuple(t[i:i+k])].append(i)
        return {g:v[0] for g,v in d.items() if len(v)==1}
    dx,dy=idx(x),idx(y); p=sorted((i,dy[g]) for g,i in dx.items() if g in dy)
    import bisect                                   # longest increasing run
    tails=[];prev=[None]*len(p);ti=[]
    for n,(i,j) in enumerate(p):
        q=bisect.bisect_left(tails,j)
        if q==len(tails): tails.append(j);ti.append(n)
        else: tails[q]=j;ti[q]=n
        prev[n]=ti[q-1] if q else None
    out=[];n=ti[-1] if ti else None
    while n is not None: out.append(p[n]);n=prev[n]
    return out[::-1]
pairs={}
for i,j in anchors(ta,to,10):
    for d in range(10): pairs[i+d]=j+d
# gaps
la,lo=[tok(A[a],0) for a in ka],[tok(O[a],0) for a in ko]
ps=sorted(pairs.items()); ps=[(-1,-1)]+ps+[(len(ka),len(ko))]; un_a=[];un_o=[]
for (i,j),(i2,j2) in zip(ps,ps[1:]):
    if i2-i<=1 and j2-j<=1: continue
    if (i2-i)*(j2-j)<4e6:
        s=difflib.SequenceMatcher(None,la[i+1:i2],lo[j+1:j2],autojunk=False)
        for x,y,n in s.get_matching_blocks():
            for d in range(n): pairs[i+1+x+d]=j+1+y+d
inv={v:k for k,v in pairs.items()}
print('matched',len(pairs),'A1200',len(ka),'A500',len(ko))
v5=collections.defaultdict(collections.Counter)
R=re.compile(r'(-?\$[0-9a-f]+)\(a5\)')
for i,j in pairs.items():
    x,y=R.findall(A[ka[i]][2]),R.findall(O[ko[j]][2])
    if len(x)==len(y):
        for p,q in zip(x,y): v5[int(p.replace('$',''),16)][int(q.replace('$',''),16)]+=1
a5={p:c.most_common(1)[0][0] for p,c in v5.items()}
pickle.dump(dict(code={ka[i]:ko[j] for i,j in pairs.items()},a5=a5,a5all={k:dict(v) for k,v in v5.items()}),open('build_ocs/map.pkl','wb'))
if '-v' in sys.argv:
    # a5 shifts
    last=None
    for p in sorted(a5):
        d=a5[p]-p
        if d!=last: print('var %X -> %X (%+d) %s'%(p,a5[p],d,dict(v5[p]) if len(v5[p])>1 else ''))
        last=d
    i=0; tot=0
    miss=[i for i in range(len(ka)) if i not in pairs]; mo=[j for j in range(len(ko)) if j not in inv]
    def groups(l):
        g=[]
        for x in l:
            if g and x-g[-1][-1]<=3: g[-1].append(x)
            else: g.append([x])
        return g
    print('only A1200:',[(hex(ka[g[0]]),len(g)) for g in groups(miss)])
    print('only A500:',[(hex(ko[g[0]]),len(g)) for g in groups(mo)])
