#!/usr/bin/env python3
"""Measures the places plugin/sites.txt names in the user's own Fallout4.exe and writes plugin/sites.inc (1.10.163) or, from
sites_240.txt, sites_240.inc (1.11.240); the program's size says which: for each the bytes a
hook covers (whole instructions, five or more), their checksum and where a distance has to be corrected when they are moved. None of the
game's bytes are written. usage: sites.py <Fallout4.exe> (needs objdump). Only needed after a change of sites.txt.

sites.txt: kind name address group [size old new]. kinds: wrap (a function's start), call (a call instruction), mid (any instruction), imm (a constant)"""
import sys,re,os,struct,subprocess
exe=sys.argv[1]; here=os.path.dirname(os.path.abspath(__file__)); B=0x140000000
d=open(exe,'rb').read(); h=struct.unpack_from('<I',d,60)[0]; name240='_240' if struct.unpack_from('<I',d,h+80)[0]==0x425a000 else ''; o=h+24+struct.unpack_from('<H',d,h+20)[0]
secs=[struct.unpack_from('<4I',d,o+i*40+8) for i in range(struct.unpack_from('<H',d,h+6)[0])]
def at(a,n):
    for vs,va,rs,rp in secs:
        if va<=a-B<va+rs: return d[a-B-va+rp:a-B-va+rp+n]
    sys.exit('no such address %x'%a)
pd=struct.unpack_from('<2I',d,h+24+112+3*8); raw=at(B+pd[0],pd[1]); starts=sorted(struct.unpack_from('<I',raw,i)[0]+B for i in range(0,len(raw)-11,12))
def crc(b):
    c=0xffffffff
    for x in b:
        c^=x
        for _ in range(8): c=c>>1^(0xedb88320 if c&1 else 0)
    return c
import bisect
cache={}
def dis(a):   # the function piece with address a, and its neighbours: [(address, length, text)]
    i=bisect.bisect_right(starts,a)-1; lo=starts[max(0,i-3)]; hi=starts[min(len(starts)-1,i+4)]
    if lo not in cache:
        t=subprocess.run(['objdump','-d','-w','-M','intel',f'--start-address={lo:#x}',f'--stop-address={hi:#x}',exe],stdout=subprocess.PIPE,text=True).stdout
        cache[lo]=[(int(m[1],16),len(m[2].split()),m[3].strip()) for m in re.finditer(r'^\s+([0-9a-f]+):\t([0-9a-f ]+?)\s*\t(.*)$',t,re.M)]
    return cache[lo]
out=[]; bad=0; names=set()
def fail(m):
    global bad; bad+=1; print('FAILED',m)
for line in open(here+f'/sites{name240}.txt'):
    w=line.split('#')[0].split()
    if not w: continue
    kind,name,a,group=w[:4]; a=int(a,16); rva=a-B
    if name in names: fail(name+': twice')
    names.add(name)
    if kind=='imm':
        n,old,new=int(w[4]),int(w[5],0),int(w[6],0)
        if at(a,n)!=old.to_bytes(n,'little'): fail(f'{name}: {at(a,n).hex()} there')
        out.append(f'IMM({name}, "{group}", {rva:#x}, {n}, {old:#x}, {new:#x})'); continue
    L=dis(a); k=next((i for i,x in enumerate(L) if x[0]==a),None)
    if k is None: fail(f'{name}: {a:x} is not the start of an instruction'); continue
    if kind=='wrap' and a not in starts and L[k-1][2][:3] not in('int','ret','nop','jmp'): fail(f'{name}: {a:x} is not the start of a function')
    if kind=='call':
        if not at(a,2)[0]==0xe8 and not at(a,2)==b'\xff\x15': fail(f'{name}: no call: {L[k][2]}')
        out.append(f'CALLSITE({name}, "{group}", {rva:#x})'); continue
    n=0; parts=[]
    while n<5:
        x,l,t=L[k]; k+=1; b=at(x,l); r=re.search(r'\[rip\+(0x[0-9a-f]+)\]',t); f=0; op=t.split()[0]
        if r:
            v=struct.pack('<I',int(r[1],16)&0xffffffff); f=b.find(v,1)
            if f<0 or b.find(v,f+1)>=0: fail(f'{name}: distance not found in {t}')
        elif op[0]=='j' or op=='call':
            if b[0] in(0xe8,0xe9): f=1
            elif b[0]==0x0f and 0x80<=b[1]<0x90: f=2
            elif l==2 and (b[0]==0xeb or 0x70<=b[0]<0x80): f=255
        if op.startswith(('ret','int3')) and n+l<5: fail(f'{name}: the function ends within the hook')
        parts+=[l,f]; n+=l
    for x,l,t in L:
        m=re.match(r'j\w+\s+0x([0-9a-f]+)',t)
        if m and a<int(m[1],16)<a+n: fail(f'{name}: {x:x} jumps into it ({m[1]})')
    out.append(f'{"WRAPSITE" if kind=="wrap" else "MIDSITE"}({name}, "{group}", {rva:#x}, {n}, {crc(at(a,n)):#x}, {", ".join(map(str,parts))})')
if bad: sys.exit(1)
open(here+f'/sites{name240}.inc','w',newline='\n').write('// Written by plugin/sites.py from sites'+name240+'.txt: places, lengths and checksums; none of the game\'s code\n'+'\n'.join(out)+'\n')
print(len(out),'sites')
