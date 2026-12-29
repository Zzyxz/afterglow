#!/usr/bin/env python3
"""table.py: collects every RVA(0x...) of the source, finds each place in 1.11.240 and writes rhi/game_table.inc. known.txt goes before what is found."""
import re,os,sys,subprocess
S='../../'; B=0x140000000; used={}
for r in('rhi','plugin'):
    for d,_,fs in os.walk(S+r):
        if '/out' in d or '/test' in d: continue
        for f in fs:
            if f.endswith(('.cpp','.h','.inl')) and f!='game_table.inc':
                s=open(d+'/'+f,encoding='utf8',errors='replace').read(); s=re.sub(r'//[^\n]*','',s)
                for m in re.finditer(r'(?:RVA|AT)\(0x([0-9a-f]+)\)',s): used.setdefault(int(m[1],16)%B,f)
kn={int(a,16)-B:int(b,16)-B for a,b in (l.split()[:2] for l in open('known.txt') if l.strip() and l[0]!='#')}
if os.path.exists('cache.txt'): kn={**{int(a,16):int(b,16) for a,b in (l.split() for l in open('cache.txt'))},**kn}
todo=[r for r in used if r not in kn]; got={}
if todo:
    c=[r for r in todo if r<0x2c10000]; d=[r for r in todo if r>=0x2c10000]
    if c:
        for l in subprocess.run(['./map.sh']+['%x'%(B+r) for r in c],stdout=subprocess.PIPE,text=True).stdout.split('\n'):
            m=re.match(r'(\w+) -> (\w+) run (\d)',l)
            if m and (int(m[3])>=5): got[int(m[1],16)-B]=int(m[2],16)-B
            elif l: print('CODE?',l)
    if d:
        o=subprocess.run(['python3','-I','-c',"import sys;sys.path.insert(0,'.');sys.argv[0]='x';import datamap;datamap.main()"]+['0x%x'%(B+r) for r in d],stdout=subprocess.PIPE,text=True).stdout
        for l in o.split('\n'):
            m=re.match(r'(\w+) -> (\S+)(.*)\(table (\S+),',l)
            if not m: continue
            v=re.findall(r'(\w+)\*(\d+)',m[2]+m[3])
            if v and (int(v[0][1])>=2 or v[0][0]==m[4]) and (m[4] in('-',v[0][0]) or int(v[0][1])>=3): got[int(m[1],16)-B]=int(v[0][0],16)-B
            else: print('DATA?',l,used[int(m[1],16)-B])
    kn.update(got); open('cache.txt','a').write(''.join('%x %x\n'%t for t in got.items()))
miss=[r for r in used if r not in kn]
print(len(used),'used,',len(miss),'missing:',' '.join('%x(%s)'%(B+r,used[r]) for r in sorted(miss)))
open(S+'rhi/game_table.inc','w',newline='\n').write('// Written by devtools/port/table.py: a place in 1.10.163, the same place in 1.11.240 (from the start of the program)\n'+'\n'.join('{0x%x,0x%x},'%(r,kn[r]) for r in sorted(used) if r in kn)+'\n')
