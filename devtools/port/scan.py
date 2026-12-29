#!/usr/bin/env python3
"""scan.py EXE OUT.pickle: every function of a game program with what it refers to, for pairing two versions. Reads the player's own file; the output is a private work file."""
import sys,struct,re,subprocess,pickle,bisect,os
from concurrent.futures import ProcessPoolExecutor
exe,out=sys.argv[1:3]; d=open(exe,'rb').read(); B=0x140000000
pe=struct.unpack_from('<I',d,0x3c)[0]; n=struct.unpack_from('<H',d,pe+6)[0]; o=pe+24+struct.unpack_from('<H',d,pe+20)[0]; S={}
for k in range(n):
    s=d[o+40*k:o+40*k+40]; S[s[:8].rstrip(b'\0').decode()]=struct.unpack_from('<IIII',s,8)
def off(rva):
    for vs,va,rs,ro in S.values():
        if va<=rva<va+rs: return ro+rva-va
    return None
def sec(rva):
    for nme,(vs,va,rs,ro) in S.items():
        if va<=rva<va+max(vs,rs): return nme
vs,va,rs,ro=S['.pdata']; F=[]
for i in range(0,vs-11,12):
    a,b,u=struct.unpack_from('<III',d,ro+i)
    if not a: continue
    q=off(u&~1); 
    if q is None or (u&1) or (d[q]>>3)&4: continue
    F.append((a,b))
F=sorted(set(F)); starts=[a for a,b in F]
tv,ta,tr,to=S['.text']; te=ta+tv
R=re.compile(r'^\s*([0-9a-f]+):\s+(\S+)\s*(.*)$')
def work(r):
    lo,hi=r; p=subprocess.Popen(['objdump','-d','-M','intel','--no-show-raw-insn',f'--start-address={B+lo:#x}',f'--stop-address={B+hi:#x}',exe],stdout=subprocess.PIPE,text=True,bufsize=1<<20); res={}; cur=None
    for l in p.stdout:
        m=R.match(l)
        if not m: continue
        a=int(m[1],16)-B; i=bisect.bisect_right(starts,a)-1
        f=starts[i] if i>=0 else 0
        if f<lo and i>=0 and a==lo and f!=lo: pass
        g=res.get(f)
        if g is None: g=res[f]=[0,[],[],[],[]]   # instructions, calls, data refs, immediates, displacements
        g[0]+=1; op=m[2]; ar=m[3]
        if op in('call','jmp') and ar.startswith('0x'):
            t=int(ar.split()[0],16)-B
            if op=='call' or not(f<=t<f+0x4000 and t in range(f,F[i][1])): g[1].append((a,t))
            continue
        if '# 0x' in ar: g[2].append((a,int(ar.rsplit('# 0x',1)[1].split()[0],16)-B)); ar=ar.split('#')[0]
        for x in re.findall(r'\[r[^\]]*\+0x([0-9a-f]+)\]',ar): g[4].append(int(x,16)) if not re.search(r'\[r[sb]p',ar) else None
        x=re.search(r',0x([0-9a-f]+)\s*$',ar)
        if x: g[3].append(int(x[1],16))
    return res
if __name__=='__main__':
    N=48; cut=[ta]; step=tv//N
    for k in range(1,N): cut.append(starts[bisect.bisect_left(starts,ta+k*step)])
    cut.append(te); fn={}
    with ProcessPoolExecutor(12) as ex:
        for r in ex.map(work,zip(cut,cut[1:])):
            for k,v in r.items():
                if k in fn:
                    for i in range(1,5): fn[k][i]+=v[i]
                    fn[k][0]+=v[0]
                else: fn[k]=v
    # class tables by their run-time type names
    V={}; rv,ra,rr,rro=S['.rdata']; img=d[rro:rro+rr]
    q=struct.unpack(f'<{rr//8}Q',img[:rr//8*8])
    for i in range(len(q)-1):
        c=q[i]-B
        if not(ra<=c<ra+rr) or not(ta<=q[i+1]-B<te): continue
        co=off(c)
        if co is None: continue
        sig,of,cd,td,ch,me=struct.unpack_from('<6I',d,co)
        if sig!=1 or me!=c: continue
        to_=off(td); nm=d[to_+16:d.index(b'\0',to_+16)].decode('latin1'); sl=[]; j=i+1
        while j<len(q) and ta<=q[j]-B<te and (j==i+1 or not(ra<=q[j]-B<ra+rr)): sl.append(q[j]-B); j+=1
        V[ra+8*(i+1)]=(nm,of,sl)
    pickle.dump(dict(fn=fn,end=dict(F),vt=V,sec=S),open(out,'wb'),protocol=4); print(os.path.basename(out),len(fn),'functions',len(V),'class tables')
