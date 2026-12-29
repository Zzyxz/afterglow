#!/usr/bin/env python3
"""The game functions Afterglow replaces, compiled into the plugin (run with -I inside the build container).
usage: game_code.py <repo> <sdk> <out dir>; leaves *.obj and game_table.obj in the out dir.

plugin/functions.txt names them. Each is taken out of its file under src/ (every function there has a namespace of its own), compiled with
clang to LLVM's text form, and everything it refers to in the game becomes an import: the plugin holds one pointer for every game function
or variable, filled in when it is loaded (game_table: offsets from the executable's base, turned into addresses by plugin/main.cpp).
build/units/*.json gives the address of every name. Nothing of the game's own file is changed or needed for the build."""
import json,glob,os,re,subprocess,sys
from concurrent.futures import ThreadPoolExecutor
R,S,O=map(os.path.abspath,sys.argv[1:4]); os.makedirs(O,exist_ok=True); BASE=0x140000000
want={}; check={}
for l in open(R+'/plugin/functions.txt'):
    if l.strip() and l[0]!='#': a,n,c,f=l.split(); want.setdefault('src/'+f,[]).append(int(a,16)); check[int(a,16)]=(n,c)
units={}
for p in glob.glob(R+'/build/units/*.json'):
    for u in json.load(open(p))['units']:
        if u['source'] in want: units.setdefault(u['source'],[]).append(u)
# the same name anywhere in the source stands for one address, whatever function's namespace it is in
plainname=lambda s: re.sub(r'\?A0x[0-9A-Fa-f]*@','?A@',re.sub(r'f4m_[0-9a-f]+@@','@',re.sub(r'@f4m_[0-9a-f]+@','@',s)))
every={}
for p in glob.glob(R+'/build/units/*.json'):
    for u in json.load(open(p))['units']:
        for k,v in list(u['symbols'].items())+[(f['symbol'],f['address']) for f in u['functions']]:
            if isinstance(v,str): every.setdefault(plainname(k),set()).add(int(v,16))
def pieces(t):
    out=[]; k=0; L=t.split('\n')
    while k<len(L):
        m=re.match(r'namespace f4m_([0-9a-f]+)\b',L[k])
        if not m: out.append((0,L[k])); k+=1; continue
        d=0; s=k; seen=False
        while k<len(L):
            l=re.sub(r'//.*|"(\\.|[^"\\])*"|\'(\\.|[^\'\\])+\'','',L[k]); d+=l.count('{')-l.count('}'); seen|='{' in l; k+=1
            if seen and d<=0: break
        out.append((int(m.group(1),16),'\n'.join(L[s:k])))
    return out
GAMES=('D3D11CreateDeviceAndSwapChain',)
OWN=re.compile(r'^(memcpy|memset|memmove|memcmp|_fltused|__chkstk|_CxxThrowException|__CxxFrameHandler\d?|__C_specific_handler|_purecall|__security_\w+|__GSHandlerCheck\w*|atexit)$')   # the plugin's own runtime
I=[f'/imsvc{S}/{x}' for x in ('crt/include','sdk/include/ucrt','sdk/include/um','sdk/include/shared')]
KIND=dict(f32='float',f64='double',i8='char',i16='short',i32='int',i64='__int64',u8='unsigned char',u16='unsigned short',u32='unsigned int',u64='unsigned __int64')
VEC=lambda t: re.sub(r'\b((?:\w+(?:\.|->))*\w+(?:\[\w+\])?)\.m128[di]?_([fiu]\d+)\b',lambda m:'(('+KIND[m.group(2)]+'*)&'+m.group(1)+')',t)
def ours(body):
    """Windows' functions stay Windows' own, but the game's code asks for "f4rhi.dll": that is this plugin (plugin/main.cpp). For the source files and the headers they include."""
    body=re.sub(r'(?m)^\s*extern "C" __declspec\(dllimport\).*__stdcall (?:GetModuleHandleA|GetProcAddress)\(.*\);.*$','',body); body=re.sub(r'\b(GetModuleHandleA|GetProcAddress|LoadLibraryA)\(',r'F4P_\1(',body).replace('__imp_GetModuleHandleA','F4P_GetModuleHandleA').replace('__imp_GetProcAddress','F4P_GetProcAddress')
    body=re.sub(r'(HMODULE \w+ = )(F4P_)',r'\1(HMODULE)\2',body)
    body=re.sub(r'(?m)^.*\(__stdcall\s*\* ?F4P_\w+\).*$','',body)
    return body
H=O+'/include'; os.makedirs(H,exist_ok=True)
for h in glob.glob(R+'/include/*.h'):
    t=open(h,errors='replace').read(); n=ours(VEC(t)).replace('~(-1 << (FLIPPED_PLANE_BIT + 1))','(int)~(~0u << (FLIPPED_PLANE_BIT + 1))')
    if n!=t: open(H+'/'+os.path.basename(h),'w').write(n)
def run(c): p=subprocess.run(c,capture_output=True,text=True,errors='replace'); return p.returncode,p.stderr+p.stdout
def layouts(cpp,CC,name):
    """The game's compiler (2012) puts the first member of a class behind its table pointer at 8 even when a member needs 16; clang at 16.
    A base class holding only the pointer gives the game's layout. Found from clang's own layouts, until none is left."""
    done=set()
    for _ in range(6):
        rc,o=run(CC[:-2]+['-Xclang','-fdump-record-layouts-complete','/clang:-fsyntax-only','--',cpp]); bad=[]
        for b in o.split('*** Dumping AST Record Layout')[1:]:
            m=re.match(r'\s*0 \| (?:class|struct) ([\w:<>, *`\'()-]+?)\n\s*0 \|\s+\((?:class|struct)?.*?vftable pointer\)\n\s*(\d+)(?::[\d-]+)? \|',b)
            if m and int(m.group(2))>=16: bad.append(m.group(1).split('::')[-1].split('<')[0])
        bad=[x for x in dict.fromkeys(bad) if x not in done]
        if not bad: break
        t=open(cpp).read()
        for x in bad:
            done.add(x); m=re.search(r'(?m)^([ \t]*)(class|struct)((?: __declspec\([^)]*\)+)*) '+x+r'\s*(\{|:(?!:)[^{;]*\{)',t)
            if not m: print(f'{name}: {x} is laid out differently and was not found in the file'); continue
            v=re.search(r'virtual [^;{]*',t[m.end():]).group(0); v=v.replace('~'+x,'~F4VB_'+x)
            t=t[:m.start()]+f'{m.group(1)}struct F4VB_{x} {{ {re.sub("= *0","",v)}; }}; {m.group(2)}{m.group(3)} {x} : public F4VB_{x}{" {" if m.group(4)=="{" else ", "+m.group(4)[1:]}'+t[m.end():]
        open(cpp,'w').write(t)
    if done: print(f'{name}: layout corrected for',*sorted(done))
def one(job):
    src,addr=job; us=units.get(src,[]); name=f'{addr:x}'; cpp=f'{O}/{name}.cpp'; P=pieces(open(f'{R}/{src}',errors='replace').read().replace('\r\n','\n'))
    body='\n'.join(t for a,t in P if a in (0,addr)); body=VEC(body)
    body=ours(body)
    if addr==0x141244610: body=body.replace('DAT_145aa4388->sitState.GetSitSleepState()','Virtual(&DAT_145aa4388->sitState)->GetSitSleepState()')   # clang would call the declared class's, the game goes through the table
    if addr==0x1428529b0: body=re.sub(r'(?m)^namespace\s*\{',r'inline namespace F4Anon {',body)   # the game's variables of a nameless namespace's types
    open(cpp,'w').write(f'#include "{R}/plugin/clang_compat.h"\n'+body)
    flags=[x for x in us[0]['flags'] if x in('/fp:fast','/GR','/GR-','/EHsc','/O2','/O1')]; ll=f'{O}/{name}.ll'
    CC=['clang-cl','--target=x86_64-pc-windows-msvc','/nologo','/c','/std:c++14','/Zc:threadSafeInit-','/Zc:sizedDealloc-','/GS-','/MT','-w','-Wno-c++11-narrowing','/Zc:tlsGuards-','-fpermissive','-fms-compatibility-version=19.40','-D_ALLOW_COMPILER_AND_STL_VERSION_MISMATCH','-D_CRT_SECURE_NO_WARNINGS','-ferror-limit=8','-mssse3','/clang:-fno-strict-aliasing','/clang:-fno-delete-null-pointer-checks',*flags,*I,f'/I{H}',f'/I{R}/include',f'/I{R}/{os.path.dirname(src)}','--',cpp]
    layouts(cpp,CC,name)
    rc,log=run(CC[:-2]+['-Xclang','-disable-llvm-passes','/clang:-S','/clang:-emit-llvm',f'/clang:-o{ll}','--',cpp])
    if rc: return job,'compile: '+'\n   '.join([l for l in log.splitlines() if 'error' in l][:6]),{},None
    sym={}; own={}
    for u in us:
        for k,v in u['symbols'].items(): sym[k]=int(v if isinstance(v,str) else v[0],16)
        for f in u['functions']: own[f['symbol']]=int(f['address'],16)
    t=open(ll).read(); used={}; lost=[]; notes=[]
    nm=r'@("(?:[^"\\]|\\.)*"|[\w.$?@]+)'
    plain=lambda s: re.sub(r'\\([0-9A-F]{2})',lambda m:chr(int(m.group(1),16)),s.strip('"')).lstrip('\x01')
    def place(s):
        if OWN.match(s) or s.startswith('llvm.'): return None
        if s in sym or s in own: return sym.get(s,own.get(s))
        m=re.match(r'\?(?:DAT|FUN|PTR|LAB)_([0-9a-f]{9})@',s)
        if m: return int(m.group(1),16)
        e=every.get(plainname(s),()); return next(iter(e)) if len(e)==1 else None
    # the game's thread-local variables: their place in the game's block of this thread
    t=re.sub(r'(?m)^(.*)call .*@llvm\.threadlocal\.address\.p0\(ptr (?:[a-z]+ (?:\d+ )?)*@"\?DAT_([0-9a-f]{9})@[^"]*"\)',lambda m: f'{m.group(1)}call ptr @F4P_Tls(i32 {int(m.group(2),16)-0x146a8c000})',t)
    if '@F4P_Tls(' in t: t+='\ndeclare ptr @F4P_Tls(i32) #9999\nattributes #9999 = { nounwind willreturn memory(none) }\n'
    # a class whose table of virtual functions is the game's: use that one
    for m in re.findall(r'(?m)^@("\?\?_7[^"]*") = .*alias .*$',t):
        a=place(plain(m))
        if a is None: notes.append('own vtable '+m); continue
        t=re.sub(r'(?m)^@'+re.escape(m)+r' = .*alias .*$',lambda _:f'@{m} = external constant ptr',t)
    for n in GAMES:   # the game's own way to a Windows function that the module links as well
        if n in sym: sym['F4G_'+n]=sym[n]; t=re.sub(r'@'+n+r'\b','@F4G_'+n,t)
    # a function of the game that the source file has a second time, unchanged: the game's own is called (another plugin may have hooked it)
    def second(m):
        s=plain(m.group(2)); a=sym.get(s,own.get(s))
        if a is None or a==addr or OWN.match(s): return m.group(0)
        d=0
        for i,c in enumerate(m.group(3)):
            d+=(c=='(')-(c==')')
            if d==0: break
        head=re.sub(r'\b(linkonce_odr|weak_odr|internal|dso_local|hidden|local_unnamed_addr|unnamed_addr)\b ','',m.group(1)); return f'declare {head}@{m.group(2)}{m.group(3)[:i+1]}'
    t=re.sub(r'(?ms)^define ([^\n]*?)'+nm+r'(\([^\n]*)\n.*?^\}$',second,t)
    t=re.sub(r'(?m)^declare dllimport (.*@F4P_)',r'declare \1',t)   # ours, whatever Windows' header says about the original
    out=[]
    for l in t.split('\n'):
        m=re.match(nm+r' = external (?:dso_local )?((?:local_unnamed_addr |unnamed_addr )?(?:global|constant) .*)$',l)
        if m:
            s=plain(m.group(1)); a=place(s)
            if s.startswith('F4P_') or s=='__ImageBase': out.append(l); continue
            if a is None: lost.append(s)
            else: used[s]=a; l=f'@{m.group(1)} = external dllimport {m.group(2)}'
        elif l.startswith('declare '):
            m=re.search(nm+r'\(',l); s=plain(m.group(1)); a=place(s)
            if a is not None: used[s]=a; l='declare dllimport '+l[8:].replace('dso_local ','',1)
            elif not s.startswith(('llvm.','F4P_')) and not OWN.match(s) and 'dllimport' not in l: lost.append(s)
        else:
            m=re.match(r'(?:'+nm+r' = |define )',l)
            if m:
                s=plain(m.group(1) or re.search(nm+r'\(',l).group(1)); a=sym.get(s)
                if a is not None and not OWN.match(s) and not s.startswith(('??_C@','??_7')): notes.append(('fn ' if l[0]=='d' else 'data ')+s+' '+hex(a))
        out.append(l)
    me=[s for s,a in own.items() if a==addr]
    if re.search(r'c"f4rhi\.dll\\00"',t) and re.search(r'@"?(?:__imp_)?GetModuleHandleA\b',t): return job,'asks Windows for f4rhi.dll instead of the plugin',{},None
    open(ll,'w').write('\n'.join(out)); rc,log=run(['clang','--target=x86_64-pc-windows-msvc','-O2','-Wno-everything','-c',ll,'-o',f'{O}/{name}.obj'])
    if rc: return job,'code: '+log[:600],{},None
    note='';
    if 0: note+=f'no address for: {lost[:8]} '
    if notes: note+=f'defined here although the game has it: {notes[:6]}'
    return job,note,used,(me[0] if me else None)
jobs=[(s,a) for s,v in want.items() for a in v]; ok=0; table={}; entry={}
with ThreadPoolExecutor(12) as ex:
    for (s,a),note,used,me in ex.map(one,jobs):
        if note: print(f'{a:#x} {os.path.basename(s)}: {note}')
        if me: ok+=1; entry[a]=me
        for k,v in used.items():
            if table.setdefault(k,v)!=v: print('two addresses for',k,hex(v),hex(table[k])); 
q=lambda s:'"'+s.replace('\\','\\\\').replace('"','\\"')+'"'
t='.data\n.p2align 3\n.globl g_gameTable\ng_gameTable:\n'
for k,v in sorted(table.items(),key=lambda x:x[1]): t+=f'.globl {q("__imp_"+k)}\n{q("__imp_"+k)}: .quad {v-BASE:#x}\n'
t+='.globl g_gameTableEnd\ng_gameTableEnd:\n.section .rdata,"dr"\n.p2align 3\n.globl g_gameEntries\ng_gameEntries:\n'
for a,s in sorted(entry.items()): t+=f'.quad {a-BASE:#x}, {q(s)}\n.long {check[a][0]}, 0x{check[a][1]}\n'
t+='.quad 0, 0, 0\n'; open(O+'/game_table.s','w').write(t)
rc,log=run(['clang','--target=x86_64-pc-windows-msvc','-c',O+'/game_table.s','-o',O+'/game_table.obj']); print(log[:500])
print(f'game functions: {ok} of {len(jobs)} ok, {len(table)} names of the game'); sys.exit(ok!=len(jobs) or rc)
