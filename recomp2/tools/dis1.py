#!/usr/bin/env python3
import sys
from capstone import *
img=open('build/CHAOS2.bin','rb').read()
rel=set(int(l,16) for l in open('build/CHAOS2.relocs.txt'))
md=Cs(CS_ARCH_M68K,CS_MODE_BIG_ENDIAN|CS_MODE_M68K_020)
a=int(sys.argv[1],16);n=int(sys.argv[2]) if len(sys.argv)>2 else 60
while n:
    n-=1
    try:i=next(md.disasm(img[a:a+12],a,1))
    except StopIteration:print('%06X dc.w %02x%02x'%(a,img[a],img[a+1]));a+=2;continue
    r='R' if any(o in rel for o in range(a,a+i.size)) else ' '
    print('%06X %-20s %s %s %s'%(a,img[a:a+i.size].hex(),r,i.mnemonic,i.op_str));a+=i.size
