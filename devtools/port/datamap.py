# each data address of the plugin: where do paired functions, aligned instruction by instruction, use its counterpart?
import sys; L=sys.argv[1:]; sys.argv=['x']
from align import *
from concurrent.futures import ProcessPoolExecutor
import multiprocessing as mp_
def votes(j):
    f,want=j; a,b,mp=pairup(f,P[f]); out=[]
    for i,(ad,s) in enumerate(a):
        if '# 0x14' not in s: continue
        r=int(s.rsplit('# 0x',1)[1].split()[0],16)-B
        if r in want and i in mp or r in want and (i-1 in mp and i+1 in mp and mp[i+1]-mp[i-1]==2):
            k=mp.get(i,mp.get(i-1,-2)+1); t=b[k][1]
            if '# 0x14' in t: out.append((r,int(t.rsplit('# 0x',1)[1].split()[0],16)-B))
    return out
def main():
    want={int(x,16)-B for x in L}; users=collections.defaultdict(list)
    for f,v in O['fn'].items():
        if f in P and P[f] in N['fn']:
            for _,r in v[2]:
                if r in want: users[r].append(f)
    jobs=set()
    for r in want:
        for f in sorted(users[r],key=lambda f:O['fn'][f][0])[:14]: jobs.add(f)
    T=collections.defaultdict(collections.Counter)
    with ProcessPoolExecutor(12,mp_context=mp_.get_context('fork')) as ex:
        for o in ex.map(votes,[(f,want) for f in jobs]):
            for r,y in o: T[r][y]+=1
    for r in sorted(want):
        c=T[r].most_common(3); print('%x -> %s   (table %s, users %d)'%(B+r,' '.join('%x*%d'%(B+y,n) for y,n in c) or '?','%x'%(B+D[r]) if r in D else '-',len(users[r])))
