#!/usr/bin/env python3
"""Turn the disasm.py analysis into an annotated, labelled listing plus a hardware/OS report."""
import struct, sys, re, pickle, collections
BIN, RELOCS, PKL, OUT = sys.argv[1:5]
img=open(BIN,'rb').read(); N=len(img)
relocs=set(int(l,16) for l in open(RELOCS))
d=pickle.load(open(PKL,'rb')); code=d['code']; labels=d['labels']; xref=d['xref']; funcs=set(d['funcs'])
def L(o): return struct.unpack('>I',img[o:o+4])[0]
own={}
for a,(s,m,o) in code.items():
    for b in range(a,a+s): own[b]=a

LVO={
'exec':{30:'Supervisor',120:'Disable',126:'Enable',132:'Forbid',138:'Permit',162:'SetIntVector',168:'AddIntServer',174:'RemIntServer',180:'Cause',198:'AllocMem',204:'AllocAbs',210:'FreeMem',216:'AvailMem',294:'FindTask',300:'SetTaskPri',306:'SetSignal',318:'Wait',324:'Signal',330:'AllocSignal',336:'FreeSignal',354:'AddPort',360:'RemPort',366:'PutMsg',372:'GetMsg',378:'ReplyMsg',384:'WaitPort',408:'OldOpenLibrary',414:'CloseLibrary',420:'SetFunction',444:'OpenDevice',450:'CloseDevice',456:'DoIO',462:'SendIO',468:'CheckIO',474:'WaitIO',480:'AbortIO',498:'OpenResource',534:'TypeOfMem',552:'OpenLibrary',624:'CopyMem',630:'CopyMemQuick',636:'CacheClearU',642:'CacheClearE',648:'CacheControl',654:'CreateIORequest',660:'DeleteIORequest',666:'CreateMsgPort',672:'DeleteMsgPort',684:'AllocVec',690:'FreeVec'},
'dos':{30:'Open',36:'Close',42:'Read',48:'Write',54:'Input',60:'Output',66:'Seek',72:'DeleteFile',84:'Lock',90:'UnLock',102:'Examine',108:'ExNext',126:'CurrentDir',132:'IoErr',150:'LoadSeg',156:'UnLoadSeg',198:'Delay'},
'lowlevel':{30:'ReadJoyPort',36:'GetLanguageSelection',48:'GetKey',54:'QueryKeys',60:'AddKBInt',66:'RemKBInt',72:'SystemControlA',78:'AddTimerInt',84:'RemTimerInt',90:'StopTimerInt',96:'StartTimerInt',102:'ElapsedTime',108:'AddVBlankInt',114:'RemVBlankInt',132:'SetJoyPortAttrsA'},
'graphics':{222:'LoadView',228:'WaitBlit',270:'WaitTOF',456:'OwnBlitter',462:'DisownBlitter',414:'LoadRGB4',882:'LoadRGB32'},
'intuition':{},'freeanim':{},
}
CUSTOM={0x000:'BLTDDAT',0x002:'DMACONR',0x004:'VPOSR',0x006:'VHPOSR',0x00a:'JOY0DAT',0x00c:'JOY1DAT',0x010:'ADKCONR',0x016:'POTGOR',0x018:'SERDATR',0x01c:'INTENAR',0x01e:'INTREQR',
0x02e:'COPCON',0x034:'POTGO',0x036:'JOYTEST',0x040:'BLTCON0',0x042:'BLTCON1',0x044:'BLTAFWM',0x046:'BLTALWM',0x048:'BLTCPTH',0x04a:'BLTCPTL',0x04c:'BLTBPTH',0x04e:'BLTBPTL',0x050:'BLTAPTH',0x052:'BLTAPTL',0x054:'BLTDPTH',0x056:'BLTDPTL',0x058:'BLTSIZE',0x05c:'BLTSIZV',0x05e:'BLTSIZH',0x060:'BLTCMOD',0x062:'BLTBMOD',0x064:'BLTAMOD',0x066:'BLTDMOD',0x070:'BLTCDAT',0x072:'BLTBDAT',0x074:'BLTADAT',
0x07c:'DENISEID',0x080:'COP1LCH',0x082:'COP1LCL',0x084:'COP2LCH',0x086:'COP2LCL',0x088:'COPJMP1',0x08a:'COPJMP2',0x08e:'DIWSTRT',0x090:'DIWSTOP',0x092:'DDFSTRT',0x094:'DDFSTOP',0x096:'DMACON',0x098:'CLXCON',0x09a:'INTENA',0x09c:'INTREQ',0x09e:'ADKCON',
0x100:'BPLCON0',0x102:'BPLCON1',0x104:'BPLCON2',0x106:'BPLCON3',0x108:'BPL1MOD',0x10a:'BPL2MOD',0x10c:'BPLCON4',0x1dc:'BEAMCON0',0x1e4:'DIWHIGH',0x1fc:'FMODE'}
for k in range(4):
    for o,n in ((0,'LCH'),(2,'LCL'),(4,'LEN'),(6,'PER'),(8,'VOL'),(10,'DAT')): CUSTOM[0xa0+16*k+o]='AUD%d%s'%(k,n)
for k in range(8): CUSTOM[0xe0+4*k]='BPL%dPTH'%(k+1); CUSTOM[0xe2+4*k]='BPL%dPTL'%(k+1); CUSTOM[0x120+4*k]='SPR%dPTH'%k; CUSTOM[0x122+4*k]='SPR%dPTL'%k
for k in range(8):
    for o,n in ((0,'POS'),(2,'CTL'),(4,'DATA'),(6,'DATB')): CUSTOM[0x140+8*k+o]='SPR%d%s'%(k,n)
for k in range(32): CUSTOM[0x180+2*k]='COLOR%02d'%k
CIA={0xbfe001:'CIAA_PRA',0xbfe101:'CIAA_PRB',0xbfec01:'CIAA_SDR',0xbfed01:'CIAA_ICR',0xbfee01:'CIAA_CRA',0xbfef01:'CIAA_CRB',0xbfe401:'CIAA_TALO',0xbfe501:'CIAA_TAHI',0xbfe601:'CIAA_TBLO',0xbfe701:'CIAA_TBHI',
     0xbfd000:'CIAB_PRA',0xbfd100:'CIAB_PRB',0xbfdd00:'CIAB_ICR',0xbfde00:'CIAB_CRA',0xbfdf00:'CIAB_CRB',0xbfd400:'CIAB_TALO',0xbfd500:'CIAB_TAHI'}

NAMES={}; NOTES={}
import os
for l in open(os.path.join(os.path.dirname(__file__),'symbols.txt')):
    l=l.split('#')[0].strip()
    if not l: continue
    a,rest=l.split(None,1); nm=rest.split(';')[0].strip().rstrip('?'); NAMES[int(a,16)]=nm
    if ';' in rest: NOTES[int(a,16)]=rest.split(';',1)[1].strip()
def lab(a):
    if a in NAMES: return NAMES[a]
    if a in funcs: return 'sub_%06X'%a
    k=labels.get(a,[])
    if a in code: return 'loc_%06X'%a
    return 'dat_%06X'%a

def cstr(a,maxlen=64):
    s=bytearray()
    while a<N and img[a] and len(s)<maxlen:
        if not (32<=img[a]<127 or img[a] in (9,10,13)): return None
        s.append(img[a]); a+=1
    return s.decode() if len(s)>=3 else None

# --- library base tracking: OpenLibrary/OpenDevice name -> stored variable
libvar={}; devs=[]
addrs=sorted(code)
for idx,a in enumerate(addrs):
    s,m,o=code[a]
    if m=='jsr' and o in ('-$228(a6)','-$198(a6)'):
        name=None
        for b in reversed(addrs[max(0,idx-6):idx]):
            mm,oo=code[b][1],code[b][2]
            if mm.startswith('lea') and oo.endswith('a1') and '(pc)' in oo:
                name=cstr(int(re.match(r'\$([0-9a-f]+)\(pc',oo).group(1),16)); break
        for b in addrs[idx+1:idx+4]:
            mm,oo=code[b][1],code[b][2]
            if mm=='move.l' and oo.startswith('d0, $') and (b+2) in relocs:
                if name: libvar[L(b+2)]=name.replace('.library','')
                break
print('library bases:',{hex(k):v for k,v in libvar.items()})

report=collections.defaultdict(list)
cbase=set()   # address registers currently holding $dff000
def track(a,m,o):
    global cbase
    if a in funcs: cbase=set()
    mo=re.search(r'(?:#\$dff000|\$dff000\.l), (a[0-7])$',o)
    if mo and (m.startswith('lea') or m.startswith('movea')): cbase.add(mo.group(1)); return
    mo=re.search(r', (a[0-7])$',o)
    if mo and mo.group(1) in cbase and not m.startswith(('cmp','tst','btst')): cbase.discard(mo.group(1))
    if m.startswith('movem') and '-(a7)' not in o: cbase.clear()
def annotate(a,m,o):
    notes=[]
    for reg in list(cbase):
        for off in re.findall(r'(?<![\w$])\$?([0-9a-f]+)?\(%s\)'%reg,o):
            r=int(off,16) if off else 0
            nm=CUSTOM.get(r,'custom+$%03x'%r); notes.append(nm); report['custom'].append((a,nm))
    mm=re.search(r'-\$([0-9a-f]+)\(a6\)',o)
    if m=='jsr' and mm:
        off=int(mm.group(1),16)
        # find the a6 load
        base=None
        i=addrs.index(a)
        for b in reversed(addrs[max(0,i-12):i]):
            bm,bo=code[b][1],code[b][2]
            if bo.endswith(', a6') and bm.startswith('movea.l'):
                if bo.startswith('$4.w'): base='exec'
                elif (b+2) in relocs and L(b+2) in libvar: base=libvar[L(b+2)]
                elif (b+2) in relocs: base='lib@%06X'%L(b+2)
                break
        nm=LVO.get(base,{}).get(off,'LVO-%d'%off) if base else 'LVO-%d'%off
        notes.append('%s.%s'%(base or '?',nm)); report['oscall'].append((a,base,nm))
    for h in [x for x in re.findall(r'\$(df[0-9a-f]{4})\.l',o) if x!='dff000']:
        r=int(h,16)-0xdff000; notes.append(CUSTOM.get(r,'custom+$%03x'%r)); report['custom'].append((a,CUSTOM.get(r,hex(r))))
    for h in re.findall(r'\$(bf[de][0-9a-f]{3})\.l',o):
        r=int(h,16); notes.append(CIA.get(r,'CIA $%x'%r)); report['cia'].append((a,CIA.get(r,hex(r))))
    if '#$dff000' in o or '$dff000.l,' in o: notes.append('custom chip base'); report['custombase'].append(a)
    for h in re.findall(r'\$(6[0-9a-c]|7[0-9a-c])\.w',o):
        notes.append('autovector $%s'%h); report['vectors'].append((a,h))
    return notes

def fmt_operands(a,s,m,o):
    # replace relocated absolute longs with labels
    for off in range(a+2,a+s,2):
        if off in relocs:
            v=L(off); o=re.sub(r'(#)?\$%x(\.l)?\b'%v, lambda mo:(mo.group(1) or '')+lab(v), o, count=1)
    o=re.sub(r'\$([0-9a-f]+)\(pc',lambda mo:lab(int(mo.group(1),16))+'(pc',o)
    if m.split('.')[0] in ('bra','bsr','beq','bne','bcc','bcs','bhi','bls','bge','blt','bgt','ble','bpl','bmi','bvc','bvs') or m.startswith('db'):
        o=re.sub(r'\$([0-9a-f]+)$',lambda mo:lab(int(mo.group(1),16)),o)
    return o

out=open(OUT,'w')
out.write('; The Chaos Engine (CD32) - unpacked ACHAOS, auto-generated listing\n; addr  bytes  insn   ; notes\n\n')
a=0
strings_found=[]
while a<N:
    if a in code:
        s,m,o=code[a]
        if a in funcs or a in NAMES:
            xr=xref.get(a,[])
            if a in NOTES: out.write('\n; %s'%NOTES[a])
            out.write('\n; ---------------------------------------------------------------\n')
            out.write('%s:%s\n'%(lab(a),'   ; called from '+', '.join('%06X'%x for x in xr[:6])+(' ...' if len(xr)>6 else '') if xr else ''))
        elif a in labels:
            out.write('%s:\n'%lab(a))
        notes=annotate(a,m,o); track(a,m,o)
        line='    %-8s %s'%(m,fmt_operands(a,s,m,o))
        out.write('%-60s; %06X%s\n'%(line,a,('  '+', '.join(notes)) if notes else ''))
        a+=s
        continue
    # data
    end=a
    while end<N and end not in code and (end==a or (end not in labels and end not in NAMES)): end+=1
    if a in labels or a in NAMES: out.write('%s:%s\n'%(lab(a),('   ; '+NOTES[a]) if a in NOTES else ''))
    p=a
    if end-a>4096 and not any(r for r in range(a,end) if r in relocs):
        out.write('    ds.b %d  ; %06X..%06X raw data (graphics/sound/bss)\n'%(end-a,a,end)); a=end; continue
    while p<end:
        if p in relocs and p+4<=end:
            out.write('    dc.l %-40s; %06X\n'%(lab(L(p)),p)); p+=4; continue
        st=cstr(p,200)
        if st and len(st)>=5:
            ln=len(st); strings_found.append((p,st))
            out.write('    dc.b %-40s; %06X\n'%(repr(st).replace("'",'"')+',0',p)); p+=ln+1; continue
        n=min(16,end-p); nr=[q for q in range(p,p+n) if q in relocs]
        if nr: n=nr[0]-p
        if n<=0: n=1
        out.write('    dc.b %s\n'%','.join('$%02x'%x for x in img[p:p+n])); p+=n
    a=end
out.close()

with open(OUT.replace('.s','_report.txt'),'w') as r:
    r.write('LIBRARY BASES\n'); [r.write('  $%06X  %s\n'%(k,v)) for k,v in libvar.items()]
    r.write('\nOS CALLS (%d)\n'%len(report['oscall']))
    c=collections.Counter((b,n) for _,b,n in report['oscall'])
    for (b,n),k in sorted(c.items(),key=lambda x:str(x)): r.write('  %-30s x%d  at %s\n'%('%s.%s'%(b,n),k,' '.join('%06X'%a for a,bb,nn in report['oscall'] if (bb,nn)==(b,n))[:80]))
    r.write('\nCUSTOM REGISTERS (absolute)\n')
    c=collections.Counter(n for _,n in report['custom'])
    for n,k in c.most_common(): r.write('  %-12s x%d\n'%(n,k))
    r.write('\nCUSTOM BASE LOADS at %s\n'%' '.join('%06X'%a for a in report['custombase']))
    r.write('\nCIA\n'); c=collections.Counter(n for _,n in report['cia'])
    for n,k in c.most_common(): r.write('  %-12s x%d\n'%(n,k))
    r.write('\nVECTOR ACCESS\n'); [r.write('  %06X $%s\n'%v) for v in report['vectors']]
    r.write('\nFILE NAMES\n')
    for p,s in strings_found:
        if re.search(r'\.(bin|pic|ins|sng|ani|fon|cas|txt|sin|mod|sp)\b',s,re.I) or s.lower().startswith('cd0:'): r.write('  %06X %s\n'%(p,s))
print('written',OUT)
