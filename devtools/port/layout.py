import sys,re,collections,difflib
from concurrent.futures import ProcessPoolExecutor
from align import *
M=re.compile(r'\[(r[a-z0-9]+)(?:\+r[a-z0-9]+\*\d)?\+0x([0-9a-f]+)\]')
def gen(s): return M.sub(lambda m:'[%s+N]'%('S' if m[1] in('rsp','rbp') else 'R'),SZ.sub('R',s) if 0 else s)
def one(f):
    g=P[f]; a,b=dis(E1,O,f),dis(E2,N,g); c=collections.Counter()
    ta=[tok(O,1,*x) for x in a]; tb=[tok(N,0,*x) for x in b]
    st=lambda t: re.sub(r'\+0x[0-9a-f]+\]','+N]',t) if isinstance(t,str) else t
    m=difflib.SequenceMatcher(None,[st(t) for t in ta],[st(t) for t in tb],autojunk=False)
    for i,j,n in m.get_matching_blocks():
        if n<3: continue
        for k in range(n):
            x,y=M.search(a[i+k][1]),M.search(b[j+k][1])
            if x and y and x[1] not in('rsp','rbp') and y[1] not in('rsp','rbp'): c[int(x[2],16),int(y[2],16)]+=1
    return f,c
def main():
    L=[f for f in P if (0x1427a0000-B<=f<0x1428f0000-B or 0x141ce0000-B<=f<0x141d60000-B) and 25<O['fn'].get(f,[0])[0]<3000 and P[f] in N['fn'] and .6<O['fn'][f][0]/N['fn'][P[f]][0]<1.6]
    T=collections.Counter(); W=collections.defaultdict(list)
    with ProcessPoolExecutor(14) as ex:
        for f,c in ex.map(one,L,chunksize=8):
            for k,v in c.items():
                T[k]+=v
                if k[0]!=k[1]: W[k].append(f)
    same=sum(v for (x,y),v in T.items() if x==y and x>=0x20); diff=sum(v for (x,y),v in T.items() if x!=y and x>=0x20); print(len(L),'functions; same place',same,'moved',diff)
    for (x,y),v in sorted(((k,v) for k,v in T.items() if k[0]!=k[1] and k[0]>=0x20),key=lambda t:-t[1])[:70]:
        s=T[x,x]; print('%x->%x x%d (same %d) in %d: %s'%(x,y,v,s,len(W[x,y]),' '.join('%x'%(B+f) for f in W[x,y][:3])))
