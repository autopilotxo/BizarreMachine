#!/usr/bin/env python3
"""Unpack the RNC ProPack (method 1) crunched Amiga executable seven.bin (Chaos Engine 2 AGA).
Mirrors the decruncher stub in hunk 0: each following hunk holds
  [long reloc_off][long ?]['RNC'\x01 header + packed data] ... [HUNK_RELOC32-style table at reloc_off]
Outputs: a clean single-hunk Amiga executable, a flat binary and a reloc list."""
import struct, sys, os

def L(b,o): return struct.unpack('>I',b[o:o+4])[0]

def crc16(data):
    tab=[]
    for i in range(256):
        c=i
        for _ in range(8): c=(c>>1)^0xA001 if c&1 else c>>1
        tab.append(c)
    c=0
    for x in data: c=tab[(c^x)&0xff]^(c>>8)
    return c

class Bits:
    def __init__(s,buf,pos):
        s.b=buf; s.p=pos; s.cnt=0
        s.buf=s.b[s.p+1]<<8|s.b[s.p]
    def _refill(s,n):
        s.cnt+=n
        s.buf>>=s.cnt
        s.buf=(s.buf&0xffff)|((s.b[s.p+3]<<8|s.b[s.p+2])<<16)
        s.p+=2
        n-=s.cnt; s.cnt=16-n
        return n
    def get(s,n):
        v=s.buf&((1<<n)-1)
        s.cnt-=n
        if s.cnt<0: n=s._refill(n)
        s.buf>>=n
        return v
    def realign(s):  # after raw literal bytes were consumed from s.p
        v=s.b[s.p+2]<<16|s.b[s.p+1]<<8|s.b[s.p]
        s.buf=((s.buf&((1<<s.cnt)-1))|(v<<s.cnt))&0xffffffff

def read_table(bb):
    n=bb.get(5)
    lens=[bb.get(4) for _ in range(n)]
    tab=[]; code=0; inc=0x80000000
    for bl in range(1,17):
        for sym,l in enumerate(lens):
            if l==bl:
                rev=int(format(code>>(32-bl),'0%db'%bl)[::-1],2)
                tab.append(((1<<bl)-1,rev,bl,sym))
                code+=inc
        inc>>=1
    return tab

def decode(bb,tab):
    for mask,c,bl,sym in tab:
        if bb.buf&mask==c:
            bb.get(bl)
            if sym<2: return sym
            return bb.get(sym-1)|(1<<(sym-1))
    raise ValueError('bad huffman code')

def rnc1(buf,hdr):
    assert buf[hdr:hdr+4]==b'RNC\x01'
    usize,psize=L(buf,hdr+4),L(buf,hdr+8)
    ucrc,pcrc=struct.unpack('>HH',buf[hdr+12:hdr+16])
    chunks=buf[hdr+17]
    data=hdr+18
    assert crc16(buf[data:data+psize])==pcrc,'packed CRC mismatch'
    bb=Bits(buf,data); bb.get(2)
    out=bytearray()
    while len(out)<usize:
        raw,dist,ln=read_table(bb),read_table(bb),read_table(bb)
        sub=bb.get(16)
        for i in range(sub):
            n=decode(bb,raw)
            if n:
                out+=buf[bb.p:bb.p+n]; bb.p+=n; bb.realign()
            if i<sub-1:
                off=decode(bb,dist)+1; cnt=decode(bb,ln)+2
                for _ in range(cnt): out.append(out[-off])
    out=bytes(out[:usize])
    assert crc16(out)==ucrc,'unpacked CRC mismatch'
    return out,chunks

def main(src,outdir):
    d=open(src,'rb').read()
    assert L(d,0)==0x3f3
    n=L(d,8); sizes=[L(d,20+4*k)&0x3fffffff for k in range(n)]
    o=20+4*n; hunks=[]
    while o<len(d):
        t=L(d,o)&0x3fffffff; o+=4
        if t==0x3e9: s=L(d,o)*4; hunks.append(d[o+4:o+4+s]); o+=4+s
        elif t==0x3f2: pass
        else: raise ValueError(hex(t))
    for hi in range(1,n):
        h=hunks[hi]
        relo=L(h,0)
        img,chunks=rnc1(h,8)
        # the reloc table is appended to the unpacked image; the stub clears it after use
        relocs=[]; p=relo
        assert L(img,p)==0x3ec; p+=4
        while True:
            c=L(img,p); p+=4
            if c==0: break
            tgt=L(img,p); p+=4
            for _ in range(c): relocs.append((tgt,L(img,p))); p+=4
        img=img[:relo]+bytes(len(img)-relo)
        assert all(t==0 for t,_ in relocs),'multi-hunk relocs not handled'
        base=os.path.join(outdir,os.environ.get('OUT_NAME','CHAOS2'))
        open(base+'.bin','wb').write(img)
        with open(base+'.relocs.txt','w') as f:
            for _,off in sorted(relocs): f.write('%06X\n'%off)
        memsize=sizes[hi]*4
        exe=struct.pack('>IIIII',0x3f3,0,1,0,0)+struct.pack('>I',memsize//4)
        pad=img+b'\0'*((-len(img))%4)
        exe+=struct.pack('>II',0x3e9,len(pad)//4)+pad
        exe+=struct.pack('>III',0x3ec,len(relocs),0)+b''.join(struct.pack('>I',x) for _,x in sorted(relocs))+struct.pack('>I',0)
        exe+=struct.pack('>I',0x3f2)
        open(base+'.unpacked','wb').write(exe)
        print(f'hunk {hi}: unpacked {len(img)} bytes (mem {memsize}), {chunks} chunks, {len(relocs)} relocs, CRCs OK')

if __name__=='__main__':
    main(sys.argv[1],sys.argv[2])
