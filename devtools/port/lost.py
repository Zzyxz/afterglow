import pickle,sys,collections,bisect
from match import load,E1,E2,B
O=load('old.pickle',E1); N=load('new.pickle',E2); R=pickle.load(open('pairs.pickle','rb')); P=R['P']; D=R['data']; Q={v:k for k,v in P.items()}
fs=sorted(O['fn']); used=[int(l,16)-B for l in open(sys.argv[1])]
def rev(X,i):
    c=collections.defaultdict(set)
    for f,v in X['fn'].items():
        for a,t in v[i]: c[t].add(f)
    return c
co,cn=rev(O,1),rev(N,1); do,dn=rev(O,2),rev(N,2); vo=collections.defaultdict(list)
for v,(n,of,s) in O['vt'].items():
    for i,x in enumerate(s): vo[x].append('%s[%d]'%(n[:40],i))
done=set()
for a in used:
    if O['secof'](a)!='.text': continue
    f=fs[bisect.bisect_right(fs,a)-1]
    if f in P or f in done: continue
    done.add(f); v=O['fn'][f]; sc=collections.Counter(); w=0
    for _,t in set((0,t) for _,t in v[1]):
        r=1/(1+len(co[t]))**.5; w+=r
        if t in P:
            for g in cn.get(P[t],()): sc[g]+=r
    for r in set(r for _,r in v[2]):
        k=1/(1+len(do[r]))**.5; w+=k; i=O['ident'](r)
        if r in D:
            for g in dn.get(D[r],()): sc[g]+=k
    cs=[c for c in co.get(f,())]
    print('%x ins %d weight %.1f  callers %s %s'%(B+f,v[0],w,[('%x->%x'%(B+c,B+P[c]) if c in P else '%x?'%(B+c)) for c in cs[:4]],vo[f][:1]))
    for g,s in sc.most_common(3): print('     %x score %.2f ins %d %s %s'%(B+g,s,N['fn'][g][0],'= old %x'%(B+Q[g]) if g in Q else 'free','CALLER' if g in {P.get(c) for c in cs} else ''))
