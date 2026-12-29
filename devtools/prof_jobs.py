# prof_jobs.py: reads the recordings of F4RHI_GAME_JOBLOG=1 with F4RHI_PROFILE=1 and F4RHI_PROFILE_RAW=1 (docs\port\hitches.md 11.6). Run with python -I.
#   prof_jobs.py wait FOLDER LAST_SECONDS MS                        which job runs while the main thread waits at the end of a frame, in frames of MS or more and in ordinary ones
#   prof_jobs.py tree FOLDER LAST_SECONDS JOB LEAST_MS PERCENT MAP  what job number JOB (f4rhi_jobs.txt) does in its runs of LEAST_MS or more; MAP: the DLL's .map
# Names of the executable's functions: the cache prof_raw.py makes.
import sys
mode=sys.argv.pop(1)
WAIT=r'''
import struct,sys,os,collections,bisect
d,last,mn=sys.argv[1],float(sys.argv[2]),float(sys.argv[3])
def rd(p):
    b=open(p,'rb').read(); S=[];o=0
    while o+20<=len(b):
        ms,pr,n=struct.unpack_from('<dQI',b,o); o+=20
        if o+12*n>len(b): break
        S.append((ms,pr,[struct.unpack_from('<3I',b,o+12*i) for i in range(n)])); o+=12*n
    return S
S=rd(d+'/f4rhi_prof.bin'); J=[]; b=open(d+'/f4rhi_jobs.bin','rb').read()
for o in range(0,len(b)-31,32): J.append(struct.unpack_from('<ddQII',b,o))
jn={}
for l in open(d+'/f4rhi_jobs.txt'): k,f,n=l.split(None,2); jn[int(k)]='%02d %s'%(int(k),n.strip())
end=S[-1][0]; F=collections.OrderedDict()
for s in S: F.setdefault(s[1],[]).append(s)
K=list(F); L={K[i]:F[K[i+1]][0][0]-F[K[i]][0][0] for i in range(len(K)-1)}
def waits(f): return any(m==0 and fn==0xd38e60 and f[i-1][0]>1 for i,(m,fn,_) in enumerate(f) if i) and not any(m==0 and fn==0xd38700 for m,fn,_ in f)
J.sort(); T=[j[0] for j in J]
def running(t):
    i=bisect.bisect_right(T,t); r=[]
    for j in J[max(0,i-60):i]:
        if j[1]>t: r.append(j)
    return r
for nm,sel in (('LONG',lambda k:L[k]>=mn),('ordinary',lambda k:L[k]<9)):
    ks=[k for k in L if F[k][0][0]>end-last*1000 and sel(k)]; c=collections.Counter(); n=0; lat=collections.Counter()
    for k in ks:
        for s in F[k]:
            n+=1
            if waits(s[2]):
                r=running(s[0]); c[' + '.join(jn[x[3]] for x in r) or '(no table job running: CellAttach/Dynamic list or between)']+=1
    ms=sum(L[k] for k in ks)/len(ks); print(nm,len(ks),'frames %.2f ms; waits:'%ms)
    for q,v in c.most_common(12): print('   %.3f ms  %s'%(v*ms/n,q))
    # mean duration of each job in those frames
    P=set(ks); du=collections.defaultdict(list)
    for j in J:
        if j[2] in P: du[j[3]].append(j[1]-j[0])
    for q,v in sorted(du.items(),key=lambda x:-sum(x[1]))[:12]: print('      %-45s %.3f ms a frame, longest %.1f'%(jn[q],sum(v)/len(ks),max(v)))
'''
TREE=r'''
import struct,sys,os,re,collections,bisect
d,last,job,mind,lim=sys.argv[1],float(sys.argv[2]),int(sys.argv[3]),float(sys.argv[4]),float(sys.argv[5]); mapf=sys.argv[6]
names={}
for l in open(os.path.join(os.environ['TEMP'],'f4_prof_names.txt')): k,n=l.split(None,1); names[int(k,16)-0x140000000]=n.strip()
mods={0:'exe',1:'f4rhi'}
for l in open(d+'/f4rhi_prof.txt'): k,n=l.split(None,1); mods[int(k)]=os.path.basename(n.strip())
syms=[]
for l in open(mapf,errors='replace'):
    m=re.match(r'\s*[0-9a-f]{4}:[0-9a-f]+\s+(\S+)\s+([0-9a-f]{16})\s',l)
    if m: syms.append((int(m[2],16)-0x180000000,m[1]))
syms.sort(); sa=[x[0] for x in syms]
def nm(f):
    m,fn,_=f
    if m==0: return 'exe+%07x %s'%(fn,names.get(fn,'')[:44])
    if m==1: return 'dll %s'%re.sub(r'^\?+|@@.*','',syms[bisect.bisect_right(sa,fn)-1][1])[:60]
    return mods.get(m,'?')
b=open(d+'/f4rhi_jobs.bin','rb').read(); J=[struct.unpack_from('<ddQII',b,o) for o in range(0,len(b)-31,32)]
end=max(j[1] for j in J); J=sorted(j for j in J if j[3]==job and j[1]-j[0]>=mind and j[0]>end-last*1000); T=[j[0] for j in J]
print(len(J),'runs of job',job,'of',mind,'ms or more, total ms',round(sum(j[1]-j[0] for j in J),1))
b=open(d+'/f4rhi_prof_job.bin','rb').read(); root=[0,{}]; o=0; tot=0; leaf=collections.Counter()
while o+20<=len(b):
    ms,pr,n=struct.unpack_from('<dQI',b,o); o+=20
    if o+12*n>len(b): break
    f=[struct.unpack_from('<3I',b,o+12*i) for i in range(n)]; o+=12*n
    if pr>>32!=job: continue
    i=bisect.bisect_right(T,ms)-1
    if i<0 or J[i][1]<ms: continue
    tot+=1; t=root; prev=None; k=0
    while k<len(f) and f[k][0]>0: k+=1
    leaf[(nm(f[k]) if k<len(f) else '?')+('' if k==0 else ' -> '+nm(f[0]))]+=1
    for x in reversed(f):
        q=nm(x)
        if q==prev: continue
        prev=q; t=t[1].setdefault(q,[0,{}]); t[0]+=1
print(tot,'samples')
def show(t,dp):
    for k,v in sorted(t[1].items(),key=lambda q:-q[1][0]):
        if 100*v[0]/tot>=lim: print('%5.1f%% %s%s'%(100*v[0]/tot,' '*dp,k)); show(v,dp+1)
show(root,0); print('--- innermost game function')
for k,v in leaf.most_common(18): print('%5.1f%% %s'%(100*v/tot,k))

'''
exec(WAIT if mode=='wait' else TREE)
