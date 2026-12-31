"""Checks the instruction lengths capstone reports against a decoder of our own."""
import pickle, struct
img=open('build/CHAOS2.bin','rb').read(); d=pickle.load(open('build/chaos2.pkl','rb'))['code']
W=lambda o:struct.unpack('>H',img[o:o+2])[0]
def ea(m,r,sz,o):
    if m<5: return 0
    if m==5: return 2
    if m==6 or (m==7 and r==3):
        w=W(o); return 2 if not w&0x100 else 2+(0,0,2,4)[w>>4&3]+(0,0,2,4)[w&3]
    return {0:2,1:4,2:2,4:4 if sz==4 else 2}[r]
def ln(a):
    w=W(a);h=w>>12;m=w>>3&7;r=w&7;s=w>>6&3;sz=(1,2,4,0)[s]
    if h==0:
        if w&0x100 or w&0xF00==0x800:
            n=0 if w&0x100 else 2; return 2+n+ea(m,r,1,a+2+n)
        n=4 if sz==4 else 2
        return 2+n if (m,r)==(7,4) else 2+n+ea(m,r,sz,a+2+n)
    if h in(1,2,3):
        z={1:1,2:4,3:2}[h]; n=ea(m,r,z,a+2); return 2+n+ea(w>>6&7,w>>9&7,z,a+2+n)
    if h==4:
        if w in(0x4AFC,0x4E71,0x4E73,0x4E75):return 2
        if w&0xFF8 in(0x840,0x880,0x8C0,0xE58):return 2
        if w&0xFF8==0xE50:return 4
        if w&0xB80==0x880:return 4+ea(m,r,2,a+4)
        return 2+ea(m,r,2 if s==3 else sz,a+2)
    if h==5: return 4 if s==3 and m==1 else 2+ea(m,r,1 if s==3 else sz,a+2)
    if h==6: return {0:4,255:6}.get(w&255,2)
    if h==7: return 2
    if h==14: return 2+ea(m,r,2,a+2) if s==3 else 2
    if s==3: return 2+ea(m,r,(4 if w&0x100 else 2) if h in(9,11,13) else 2,a+2)
    if w&0x100 and m<2: return 2
    return 2+ea(m,r,sz,a+2)
bad=[(hex(a),d[a],ln(a)) for a in d if ln(a)!=d[a][0]]
print(len(d),'instructions,',len(bad),'length mismatches',bad[:20])
