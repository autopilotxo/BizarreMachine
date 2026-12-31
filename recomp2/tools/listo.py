#!/usr/bin/env python3
"""list.py START END (hex): the instructions build_ocs/chaos2.pkl has in that range. list.py /REGEX: search the operands."""
import pickle,sys,re
code=pickle.load(open('build_ocs/chaos2.pkl','rb'))['code']
if sys.argv[1][0]=='/':
    r=re.compile(sys.argv[1][1:])
    for a in sorted(code):
        t=code[a][1]+' '+code[a][2]
        if r.search(t): print('%06X %s'%(a,t))
else:
    s,e=int(sys.argv[1],16),int(sys.argv[2],16)
    for a in sorted(code):
        if s<=a<e: print('%06X %s %s'%(a,code[a][1],code[a][2]))
