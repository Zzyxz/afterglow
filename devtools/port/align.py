import sys,re,subprocess,pickle,difflib,bisect,collections
from match import load,E1,E2,B
O=load('old.pickle',E1); N=load('new.pickle',E2); R=pickle.load(open('pairs.pickle','rb')); P,D=R['P'],R['data']; fs=sorted(O['fn']); ns=sorted(N['fn'])
def dis(e,X,f):
    # the function with its split-off pieces is taken as one range up to its end
    L=fs if X is O else ns; q=bisect.bisect_right(L,f); en=L[q] if q<len(L) else X["end"][f]; t=subprocess.run(['objdump','-d','-M','intel','--no-show-raw-insn',f'--start-address={B+f:#x}',f'--stop-address={B+en:#x}',e],stdout=subprocess.PIPE,text=True).stdout
    return [(int(m[1],16)-B,re.sub(r'\s+',' ',m[2]).strip()) for m in re.finditer(r'^\s*([0-9a-f]+):\s+(.*)$',t,re.M)]
SZ=re.compile(r'\b(r[a-ds][xip]|r[sd]i|r[bs]p|r\d+[dwb]?|e[a-ds][xip]|e[sd]i|e[bs]p|[a-d][xlh]|[sd]il?|[bs]pl?|xmm\d+)\b')
def tok(X,old,a,s):
    op=s.split(' ')[0]; ref=None
    if '# 0x' in s: ref=int(s.rsplit('# 0x',1)[1].split()[0],16)-B
    elif op in('call','jmp') and ' 0x' in s: ref=int(s.split(' 0x')[1].split()[0],16)-B
    elif op[0]=='j': return op.replace('jae','jb').replace('ja','jb')
    if ref is not None:
        if X['secof'](ref)=='.text': r=P.get(ref,'?%x'%ref) if old else ref; return ('call',r)
        i=X['ident'](ref) or X['const'](ref)
        if i: return (op[:4],i)
        return (op[:3],D.get(ref,'?') if old else ref)
    u=re.sub(r'\[r[sb]p[^\]]*\]','[S]',s); u=SZ.sub('R',u); return u
def pairup(f,g):
    a,b=dis(E1,O,f),dis(E2,N,g); ta=[tok(O,1,*x) for x in a]; tb=[tok(N,0,*x) for x in b]
    m=difflib.SequenceMatcher(None,ta,tb,autojunk=False); mp={}
    for i,j,n in m.get_matching_blocks():
        for k in range(n): mp[i+k]=j+k
    return a,b,mp
def main():
    want=sys.argv[1:]; cache={}
    for l in open('../../plugin/sites.txt'):
        w=l.split('#')[0].split()
        if len(w)<4 or (want and w[1] not in want and w[3] not in want): continue
        ad=int(w[2],16)-B; f=fs[bisect.bisect_right(fs,ad)-1]; g=P.get(f)
        if g is None: print('--',w[1],w[3],'no counterpart of %x'%(B+f)); continue
        if f not in cache: cache[f]=pairup(f,g)
        a,b,mp=cache[f]; i=next((k for k,x in enumerate(a) if x[0]==ad),None)
        if i is None: print('--',w[1],'not at an instruction'); continue
        n=sum(1 for k in range(i-6,i+7) if k in mp); q=mp.get(i)
        if not want:
            print('%-6s %-18s %-11s %x -> %s  exact %d near %d/13'%(w[0],w[1],w[3],B+ad,'%x'%(B+b[q][0]) if q is not None else '?',q is not None,n)); continue
        print('== %s %s %s  %x in %x -> %x'%(w[0],w[1],w[3],B+ad,B+f,B+g)); K=int(__import__('os').environ.get('K',7))
        if q is None:
            c=[k for k in range(i,-1,-1) if k in mp][:1]; q=mp[c[0]]+i-c[0] if c else 0
        for k in range(-K,K+1):
            x=a[i+k] if 0<=i+k<len(a) else None; y=b[q+k] if 0<=q+k<len(b) else None
            print('%s%-62s | %s'%('>' if k==0 else ' ',('%x %s'%(B+x[0],x[1]))[:62] if x else '',('%x %s'%(B+y[0],y[1]))[:72] if y else ''),'=' if i+k in mp and mp[i+k]==q+k else '')
if __name__=='__main__': main()
