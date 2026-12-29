import sys,struct; sys.path.insert(0,'.')
from match import load,E1,E2,B
O,N=load('old.pickle',E1),load('new.pickle',E2)
def q(X,r):
    o=X['off'](r); return struct.unpack_from('<Q',X['d'],o)[0] if o is not None else 0
def st(X,a):
    if not a or X['secof'](a-B) not in('.rdata','.data'): return None
    o=X['off'](a-B); 
    if o is None: return None
    t=X['d'][o:X['d'].find(b'\0',o)]; return t if 4<=len(t)<120 and all(32<=c<127 for c in t) else None
def find(X,t):
    d=X['d']; i=-1; res=[]
    while (i:=d.find(b'\0'+t+b'\0',i+1))>=0:
        for vs,va,rs,ro in X['sec'].values():
            if ro<=i+1<ro+rs: a=struct.pack('<Q',B+va+i+1-ro)
        vs,va,rs,ro=X['sec']['.data']; j=ro-1
        while (j:=d.find(a,j+1,ro+rs))>=0: res.append(va+j-ro)
    return res
for x in sys.argv[1:]:
    r=int(x,16)-B; hit=None
    for at in(0,8,16):
        for back in(0,8,16):
            t=st(O,q(O,r-back+at)) if O['secof'](r-back+at)=='.data' else None
            if t and b':' in t: hit=(t,r-back+at); break
        if hit: break
    if not hit: print(x,O['secof'](r),'no name',O['d'][O['off'](r):O['off'](r)+16].hex() if O['off'](r) else ''); continue
    n=find(N,hit[0]); print(x,hit[0].decode(),'name at %x'%(B+hit[1]),'->',' '.join('%x'%(B+y-(hit[1]-r)) for y in n))
