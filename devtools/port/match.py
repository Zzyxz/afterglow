#!/usr/bin/env python3
"""match.py: pairs the functions and data of old.pickle and new.pickle. Writes pairs.pickle and prints how the addresses Afterglow uses came out."""
import pickle,struct,re,sys,collections,bisect,math
B=0x140000000
def load(p,exe):
    D=pickle.load(open(p,'rb')); d=open(exe,'rb').read(); S=D['sec']
    def off(r):
        for vs,va,rs,ro in S.values():
            if va<=r<va+rs: return ro+r-va
    def sec(r):
        for n,(vs,va,rs,ro) in S.items():
            if va<=r<va+max(vs,rs): return n
    def ident(r,_c={}):   # what a constant in .rdata/.data is, by its contents
        s=sec(r)
        if s not in('.rdata','.data'): return None
        o=off(r)
        if o is None: return None
        e=d.find(b'\0',o,o+400); t=d[o:e] if e>0 else b''
        if len(t)>=5 and all(32<=c<127 or c in(9,10,13) for c in t): return ('s',t)
        w=d[o:o+800]; 
        if len(w)>8 and w[1]==0 and 32<=w[0]<127:
            u=re.match(rb'(?:[\x20-\x7e]\0){4,}',w)
            if u: return ('w',u[0])
        return None
    def const(r):
        if sec(r)!='.rdata': return None
        o=off(r); return ('c',d[o:o+4]) if o is not None else None
    D.update(off=off,secof=sec,ident=ident,const=const,d=d); return D
import os; E1=os.environ['FALLOUT4_163']; E2=os.environ['FALLOUT4_240']   # the two Fallout4.exe
if __name__=='__main__':
    O=load('old.pickle',E1); N=load('new.pickle',E2); P={}; Q={}; why={}
    def pair(a,b,w):
        if a in P or b in Q: return False
        P[a]=b; Q[b]=a; why[a]=w; return True
    data={}; dataq={}
    def dpair(a,b,w):
        if a in data or b in dataq: return False
        data[a]=b; dataq[b]=a; return True
    def follow(D,a):   # through a jump-only function
        for _ in range(3):
            f=D['fn'].get(a)
            if f and f[0]<=2 and len(f[1])==1: a=f[1][0][1]
            else: break
        return a
    # 1. class tables with the same name and place
    def bykey(D):
        c=collections.defaultdict(list)
        for v,(n,of,s) in D['vt'].items(): c[(re.sub(r'0x[0-9a-f]{8}','',n),of)].append((v,s))
        return c
    ko,kn=bykey(O),bykey(N); votes=collections.defaultdict(collections.Counter); nv=0
    for k,l in ko.items():
        m=kn.get(k)
        if m and len(l)==1 and len(m)==1:
            dpair(l[0][0],m[0][0],'vt'); nv+=1
            if len(l[0][1])==len(m[0][1]):
                for x,y in zip(l[0][1],m[0][1]): votes[x][y]+=1
    # a merged function sits in many tables: only one-to-one answers
    back=collections.defaultdict(set)
    for x,c in votes.items():
        for y in c: back[y].add(x)
    for x,c in votes.items():
        y,k=c.most_common(1)[0]
        if len(c)==1 and len(back[y])==1: pair(x,y,'table')
    print('class tables paired',nv,'functions from them',len(P))
    # 2. unique sets of texts
    def texts(D):
        T={}; 
        for f,v in D['fn'].items():
            s=frozenset(i for i in (D['ident'](r) for _,r in v[2]) if i)
            if s: T[f]=s
        return T
    to,tn=texts(O),texts(N)
    # texts themselves pair data
    def uniq(T):
        c=collections.defaultdict(list)
        for f,s in T.items(): c[s].append(f)
        return {s:l[0] for s,l in c.items() if len(l)==1}
    uo,un=uniq(to),uniq(tn); k0=len(P)
    for s,f in uo.items():
        if s in un and (len(s)>1 or len(next(iter(s))[1])>7): pair(f,un[s],'text')
    def single(T):
        c=collections.defaultdict(set)
        for f,s in T.items():
            for i in s: c[i].add(f)
        return {i:next(iter(l)) for i,l in c.items() if len(l)==1}
    so,sn=single(to),single(tn); vt=collections.defaultdict(collections.Counter)
    for i,f in so.items():
        if i in sn: vt[f][sn[i]]+=len(i[1])
    for f,c in vt.items():
        m=c.most_common(2)
        if len(m)==1 or m[0][1]>3*m[1][1]: pair(f,m[0][0],'text1')
    print('from texts',len(P)-k0)
    # 3. spreading: the order of calls and data references of paired functions, callers, neighbours; scored by likeness
    def feat(D,f):
        v=D['fn'].get(f)
        if not v: return None
        c=collections.Counter()
        for x in v[3]:
            if x>0x3f: c[('i',x)]+=1
        for x in v[4]:
            if x>0x1f: c[('d',x)]+=1
        for _,r in v[2]:
            i=D['ident'](r) or D['const'](r)
            if i: c[i]+=1
        return c
    Fo={},{}
    def fe(k,f):
        t=Fo[k]
        if f not in t: t[f]=feat((O,N)[k],f)
        return t[f]
    def like(a,b):
        x,y=fe(0,a),fe(1,b)
        if x is None or y is None: return 0
        na,nb=O['fn'][a][0],N['fn'][b][0]; r=min(na,nb)/max(na,nb)
        s=sum(x.values())+sum(y.values())
        if s==0: return .35*r
        return .75*2*sum((x&y).values())/s+.25*r
    def callers(D):
        c=collections.defaultdict(list)
        for f,v in D['fn'].items():
            for a,t in v[1]: c[t].append(f)
        return c
    co,cn=callers(O),callers(N)
    def seq(l1,l2,known,ok):   # pairs in the gaps between known pairs, in order
        i=0; L=[]; pos=collections.defaultdict(list)
        for j,y in enumerate(l2): pos[y].append(j)
        last=-1; anchors=[(-1,-1)]
        for i,x in enumerate(l1):
            y=known.get(x)
            if y in pos:
                n=[j for j in pos[y] if j>last]
                if n and n[0]-last<=max(8,2*(i-anchors[-1][0])+6): anchors.append((i,n[0])); last=n[0]
        anchors.append((len(l1),len(l2))); out=[]
        for (a,b),(c,d) in zip(anchors,anchors[1:]):
            g1=[x for x in l1[a+1:c] if x not in known]; g2=[y for y in l2[b+1:d] if y not in ok]
            g1=list(dict.fromkeys(g1)); g2=list(dict.fromkeys(g2)); out.append((g1,g2))
        return out
    for l in open('seeds.txt'):
        if l.strip() and l[0]!='#': x=l.split(); pair(int(x[0],16)-B,int(x[1],16)-B,'seed')
    lo,ln=sorted(O['fn']),sorted(N['fn']); po={f:i for i,f in enumerate(lo)}; pn={f:i for i,f in enumerate(ln)}
    def gaps():   # neighbours in the file: between two pairs close together in both
        g=0; prev=None
        for i,a in enumerate(lo):
            if a not in P: continue
            j=pn.get(P[a])
            if j is None: continue
            if prev and i-prev[0]>1 and 1<j-prev[1]<=14 and i-prev[0]<=14:
                x=lo[prev[0]+1:i]; y=ln[prev[1]+1:j]; T={}
                for p in x:
                    for q in y:
                        l=like(p,q)+(.12 if len(x)==len(y) and x.index(p)==y.index(q) else 0)
                        if l>.62: T[p,q]=l
                for (p,q),l in sorted(T.items(),key=lambda t:-t[1]):
                    r=[v for (u,w),v in T.items() if (u==p)!=(w==q)]
                    if not r or max(r)<l-.08: g+=pair(p,q,'gap')
            prev=(i,j)
        return g
    for rnd in range(16):
        if rnd>1: print('  neighbours +%d'%gaps())
        new=collections.defaultdict(collections.Counter); dn=collections.defaultdict(collections.Counter)
        for a,b in list(P.items()):
            fa,fb=O['fn'].get(a),N['fn'].get(b)
            if not fa or not fb: continue
            for g1,g2 in seq([t for _,t in fa[1]],[t for _,t in fb[1]],P,Q):
                for i,x in enumerate(g1):
                    for j,y in enumerate(g2):
                        if len(g1)*len(g2)>60: break
                        l=like(x,y); same=len(g1)==len(g2) and i==j
                        if l>.45 or (same and l>.25): new[x][y]+=l*(1.6 if same else 1)
            # data in order
            da=[r for _,r in fa[2] if O['secof'](r)=='.data']; db=[r for _,r in fb[2] if N['secof'](r)=='.data']
            for g1,g2 in seq(da,db,data,dataq):
                if len(g1)==len(g2) and len(g1)<=12:
                    for x,y in zip(g1,g2): dn[x][y]+=1/len(g1)
            # lone callers
            ca,cb=[c for c in set(co.get(a,())) if c not in P],[c for c in set(cn.get(b,())) if c not in Q]
            if len(ca)*len(cb)<=60:
                for x in ca:
                    for y in cb:
                        l=like(x,y)
                        if l>.6: new[x][y]+=l
        # a function whose data is known
        got=0; inv=collections.defaultdict(collections.Counter)
        for x,c in new.items():
            for y,s in c.items(): inv[y][x]=s
        for x,c in new.items():
            m=c.most_common(2)
            if m[0][1]<.6 or (len(m)>1 and m[1][1]>.8*m[0][1]): continue
            y=m[0][0]; w=inv[y].most_common(2)
            if w[0][0]!=x or (len(w)>1 and w[1][1]>.8*w[0][1]): continue
            got+=pair(x,y,'r%d'%rnd)
        gd=0; inv=collections.defaultdict(collections.Counter)
        for x,c in dn.items():
            for y,s in c.items(): inv[y][x]=s
        for x,c in dn.items():
            m=c.most_common(2)
            if len(m)>1 and m[1][1]>.6*m[0][1]: continue
            y=m[0][0]; w=inv[y].most_common(2)
            if w[0][0]!=x or (len(w)>1 and w[1][1]>.6*w[0][1]): continue
            gd+=dpair(x,y,'d')
        print('round',rnd,'functions +%d'%got,'data +%d'%gd,flush=True)
        if got<25 and rnd>3: break
    pickle.dump(dict(P=P,data=data,why=why),open('pairs.pickle','wb'))
    fs=sorted(O['fn']); used=[int(l,16)-B for l in open(sys.argv[1])]; miss=[]
    for a in used:
        s=O['secof'](a)
        if s=='.text':
            f=fs[bisect.bisect_right(fs,a)-1]; b=P.get(f)
            if b is None: miss.append('%x in %x (%d ins)'%(B+a,B+f,O['fn'][f][0])); continue
            print('F %x = %x+%x -> %x  like %.2f %s  ins %d/%d'%(B+a,B+f,a-f,B+b,like(f,b),why[f],O['fn'][f][0],N['fn'][b][0]))
        else:
            b=data.get(a); 
            if b is None: miss.append('%x %s'%(B+a,s))
            else: print('D %x -> %x'%(B+a,B+b))
    print('NOT FOUND',len(miss)); print('\n'.join(miss))
