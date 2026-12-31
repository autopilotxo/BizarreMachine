import pickle,sys
d=pickle.load(open('build/chaos2.pkl','rb'));img=open('build/CHAOS2.bin','rb').read()
own=bytearray(0x31200)
for a,(s,m,o) in d['code'].items():
    for b in range(a,a+s):own[b]=1
a=0
while a<0x3117c:
    if not own[a]:
        b=a
        while b<0x3117c and not own[b]:b+=1
        h=[x for x in range(a,b,2) if img[x:x+2] in(b'\x4e\x75',b'\x4e\xf9',b'\x4e\xb9')]
        if h:print('%06X-%06X %d: %s'%(a,b,b-a,' '.join('%X'%x for x in h[:12])), img[a:a+24].hex())
        a=b
    else:a+=1
