# prof_raw.py FOLDER [-long MS] [-last S] [-skip S] [-top N] [-callers RVA] : reads f4rhi_prof.bin (F4RHI_PROFILE=1, F4RHI_PROFILE_RAW=1): where the game's main thread was, about 1000 samples a second.
#   own      : the innermost function of the executable or the DLL (what it calls in the driver, Direct3D or the system is listed apart, by that function)
#   with all : anywhere on the stack
#   -long    : only frames longer than MS milliseconds (a frame: the samples of one present index)
#   -callers : who called this function of the executable, two levels up, and what is right below it
# Names: the comments of the sources ("Class::Function 0x14...."), .local/names.txt when there (address name).
import struct,sys,os,re,collections
a=sys.argv[1:]; opt=lambda n,d: type(d)(a[a.index(n)+1]) if n in a else d
d=a[0]; long_=opt('-long',0.0); top=opt('-top',45); callers=int(opt('-callers','0'),16)
b=open(os.path.join(d,'f4rhi_prof.bin'),'rb').read(); mods={0:'exe',1:'f4rhi'}
for l in open(os.path.join(d,'f4rhi_prof.txt')): k,n=l.split(None,1); mods[int(k)]=n.strip()
root=os.path.dirname(os.path.dirname(os.path.abspath(__file__))); names={}
cache=os.path.join(os.environ.get('TEMP','.'),'f4_prof_names.txt')
if not os.path.exists(cache):
    r=re.compile(r'((?:[A-Za-z_]\w*::)*[A-Za-z_~]\w*)\s*(?:\(\))?\s*[\(,]?\s*0x(14[0-9a-f]{7})\b'); found=collections.defaultdict(collections.Counter)
    for base,_,fs in os.walk(root):
        if any(x in base for x in ('.git','out','third_party','.local')): continue
        for f in fs:
            if f.endswith(('.cpp','.h','.inl','.md')):
                for m in r.finditer(open(os.path.join(base,f),encoding='utf-8',errors='replace').read()):
                    if len(m[1])>3 and m[1] not in ('from','and','hands','the','with','function'): found[m[2]][m[1]]+=1
    open(cache,'w').write('\n'.join('%s %s'%(k,sorted(v.items(),key=lambda q:(-('::' in q[0]),-q[1]))[0][0]) for k,v in found.items()))
for l in open(cache):
    k,n=l.split(None,1); names[int(k,16)-0x140000000]=n.strip()
dll={}
for mp in (opt('-map',''),):
    if mp and os.path.exists(mp):
        for l in open(mp,errors='replace'):
            m=re.match(r'\s*[0-9a-f]{4}:[0-9a-f]+\s+(\S+)\s+([0-9a-f]{16})\s',l)
            if m: dll[int(m[2],16)-0x180000000]=m[1]
def name(m,fn):
    if m==0: return 'exe+%07x %s'%(fn,names.get(fn,''))
    if m==1: return 'f4rhi+%06x %s'%(fn,dll.get(fn,'')[:60])
    return mods.get(m,'?')
S=[];o=0
while o+20<=len(b):
    ms,pr,n=struct.unpack_from('<dQI',b,o); o+=20
    if o+12*n>len(b): break
    S.append((ms,pr,[struct.unpack_from('<3I',b,o+12*i) for i in range(n)])); o+=12*n
last,skip=opt('-last',0.0),opt('-skip',0.0)   # only the last so many seconds, less the last -skip ones
if last or skip: end=S[-1][0]-skip*1000; S=[s for s in S if (not last or s[0]>=end-last*1000) and s[0]<=end]
F=collections.OrderedDict()
for s in S: F.setdefault(s[1],[]).append(s)
K=list(F); L={}
for i,k in enumerate(K[:-1]): L[k]=F[K[i+1]][0][0]-F[k][0][0]
fr=[k for k in L if L[k]>=long_]; use=[s for k in fr for s in F[k]]; T=len(use); ms=sum(L[k] for k in fr)
print('%d samples, %d frames, %.2f ms a frame%s'%(T,len(fr),ms/max(1,len(fr)),' (frames of %.0f ms or more, of %d)'%(long_,len(L)) if long_ else ''))
own=collections.Counter(); below=collections.Counter(); inc=collections.Counter(); up=collections.Counter(); down=collections.Counter()
for _,_,f in use:
    k=0
    while k<len(f) and f[k][0]>1: k+=1
    if k<len(f): (own if k==0 else below)[(f[k][0],f[k][1],'' if k==0 else mods.get(f[0][0],'?'))]+=1
    else: below[(f[0][0] if f else 9,0,'')]+=1
    for q in {(m,fn) for m,fn,_ in f if m<2}: inc[q]+=1
    if callers:
        for i,(m,fn,_) in enumerate(f):
            if m==0 and fn==callers: up[' < '.join(name(*x[:2]) for x in f[i+1:i+4])]+=1; down[name(*f[i-1][:2]) if i else '(itself)']+=1; break
per=ms/max(1,len(fr))
def show(t,c,g):
    print(t)
    for k,v in c.most_common(top): print('  %5.1f %%  %6.3f ms  %s'%(100*v/T,per*v/T,g(k)))
if callers: show('called by',up,str); show('right below',down,str); sys.exit()
g=collections.Counter()
for k,v in own.items(): g['game code' if k[0]==0 else 'our DLL']+=v
for k,v in below.items(): g['system, driver: from '+('game code' if k[0]==0 else 'our DLL' if k[0]==1 else 'elsewhere')]+=v
show('whose time',g,str); show('own',own,lambda k:name(*k[:2])); show('in the system or driver, called from',below,lambda k:name(*k[:2])+'  -> '+k[2]); show('with all it calls',inc,lambda k:name(*k))
