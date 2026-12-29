import sys
want=[int(x,16) for x in sys.argv[1:]]; sys.argv=['x']
from align import *
C={}
for ad in want:
    r=ad-B; i=bisect.bisect_right(fs,r)-1; f=fs[i]
    while f not in P and i>0 and r-f<0x800: i-=1; f=fs[i]
    g=P.get(f)
    if g is None: print('%x: no pair near'%ad); continue
    # old range: from f to the next paired function after r; new range alike
    j=bisect.bisect_right(fs,r)
    while fs[j] not in P: j+=1
    h=P[fs[j]]; hi=h if 0<h-g<0x3000 else None
    if f not in C:
        a=[];b=[]
        import subprocess
        def D2(e,x,y): 
            t=subprocess.run(['objdump','-d','-M','intel','--no-show-raw-insn',f'--start-address={B+x:#x}',f'--stop-address={B+y:#x}',e],stdout=subprocess.PIPE,text=True).stdout
            return [(int(m[1],16)-B,re.sub(r'\s+',' ',m[2]).strip()) for m in re.finditer(r'^\s*([0-9a-f]+):\s+(.*)$',t,re.M)]
        a=D2(E1,f,fs[j]); b=D2(E2,g,hi or ns[min(len(ns)-1,bisect.bisect_right(ns,g))])
        m=difflib.SequenceMatcher(None,[tok(O,1,*x) for x in a],[tok(N,0,*x) for x in b],autojunk=False); mp={}
        for x,y,n in m.get_matching_blocks():
            for k in range(n): mp[x+k]=y+k
        C[f]=a,b,mp
    a,b,mp=C[f]; k=next((k for k,x in enumerate(a) if x[0]==r),None)
    if k is None: print('%x: no instruction'%ad); continue
    q=mp.get(k); n=sum(1 for z in range(k,k+8) if mp.get(z)==(q or 0)+z-k and q is not None)
    print('%x -> %s run %d/8 | %s | %s'%(ad,'%x'%(B+b[q][0]) if q is not None else '?',n,a[k][1][:46],b[q][1][:46] if q is not None else ''))
