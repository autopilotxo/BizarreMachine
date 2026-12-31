import sys,pickle,re
d=pickle.load(open('build/chaos2.pkl','rb'))
f=d['funcs'];import bisect
for a in sorted(d['code']):
    s,m,o=d['code'][a]
    if re.search(sys.argv[1],m+' '+o):print('%06X [%06X] %s %s'%(a,f[bisect.bisect_right(f,a)-1],m,o))
