#!/usr/bin/env python3
"""Builds rhi/ with clang-cl + dxc inside the f4rt-build container. Shader lists and source lists are read from the
project's own .ps1 scripts. usage: build_linux.py <repo> <toolchain> (run with -I)"""
import sys,re,os,glob,subprocess
from concurrent.futures import ThreadPoolExecutor
R,T=map(os.path.abspath,sys.argv[1:3]); rhi=R+'/rhi'; out=rhi+'/out'
DXC=T+'/dxc_linux/bin/dxc'; ENV=dict(os.environ,LD_LIBRARY_PATH=T+'/dxc_linux/lib')
for d in ('','/rt','/dlss','/cull','/obj'): os.makedirs(out+d,exist_ok=True)
fix=lambda s:s.replace('\\','/')
jobs={}
def sh(src,prof,entry,var,hdr,defs=()): jobs[hdr]=[DXC,'-nologo','-T',prof,'-E',entry,'-O3',*sum((['-D',d] for d in defs),[]),'-Vn',var,'-Fh',hdr,src]
main=open(rhi+'/build.ps1',encoding='utf-8-sig').read()
for prof,e,dd,var,h,src in re.findall(r"-T (\w+) -E (\w+) -O3 ((?:-D\w+ )*)-Vn (\w+) -Fh \(Join-Path \$(?:out|dlssOut) '([^']+)'\) \(Join-Path \$here '([^']+)'\)",main):
    sh(f'{rhi}/{fix(src)}',prof,e,var,f"{out}/{'dlss/' if 'dlss' in src else ''}{h}",[x[2:] for x in dd.split()])
for src,var,h,d in re.findall(r"@\('(cull_\w+\.hlsl)', '(\w+)', '([\w.]+)', '(\w+)'\)",main): sh(f'{rhi}/cull/{src}','cs_6_0','main',var,f'{out}/cull/{h}',[d])
for f in ('build.ps1','rt/test/build.ps1','rt/test/build_refl.ps1'):
    for src,e,var,h,p in re.findall(r"@\('((?:test\\)?\w+\.hlsl)', '(\w+)', '(k\w+)', '([\w.]+\.h)'(?:, '(\w+)')?\)",open(f'{rhi}/{f}',encoding='utf-8-sig').read()):
        if src.startswith(('nrd_mock','cull_')): continue
        sh(f'{rhi}/rt/{fix(src)}',p or 'cs_6_5',e,var,f'{out}/rt/{h}')
inc=''
for v in range(8):
    d=['DF_MODEL=0','DF_POINT']+(['DF_SPOT'] if v&1 else [])+(['DF_SPECULAR'] if v>>1 else [])+(['DF_IGNORE_ROUGHNESS'] if v>>1==2 else [])+(['DF_IGNORE_RIM'] if v>>1==3 else [])
    sh(rhi+'/lighting/df_light.hlsl','ps_6_0','main',f'kDfGame{v}',f'{out}/rt/lights_test_game_ps_{v}.h',d); inc+=f'#include "lights_test_game_ps_{v}.h"\n'
open(out+'/rt/lights_test_game_ps.h','w').write(inc)
g=open(rhi+'/rt/rt_godrays.hlsli',newline='').read(); open(out+'/godrays_hlsli.h','w',newline='').write('static const char kGodraysHlsli[] = R"f4rhi(\n'+g+')f4rhi";\n')
g=open(rhi+'/sky/clouds.hlsli',newline='').read(); open(out+'/clouds_hlsli.h','w',newline='').write('static const char kCloudsHlsli[] = R"f4rhi(\n'+g+')f4rhi";\n')
def run(name,cmd):
    p=subprocess.run(cmd,env=ENV,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,errors='replace'); return name,p.returncode,p.stdout
bad=0
def batch(items,label,n):
    global bad; items=list(items); f=0
    with ThreadPoolExecutor(n) as ex:
        for name,rc,o in ex.map(lambda i:run(*i),items):
            if rc: f+=1; print(f'FAILED {label} {name}\n'+'\n'.join([l for l in o.splitlines() if 'error' in l.lower()][:8] or o.splitlines()[-8:]))
            open(f'{out}/obj/{os.path.basename(name)}.log','w').write(o)
    print(f'{label}: {len(items)-f} of {len(items)} ok',flush=True); bad+=f
# the shaders that trace share one ray query (rt_common.hlsli, RT_QUERY)
for h,c in jobs.items():
    if re.search(r'/rt_(gi_trace|gi_packed|shadow|lights_trace|refl_trace|refl_water|restir_sample|restir_sample_packed|restir_spatial|cache_update|cache_update_list)_cs\.h$',h): c[1:1]=['-D','RT_ONE_QUERY']
batch(((h,c) for h,c in jobs.items()),'shaders',12)
S=T+'/sdk'; I=[f'/imsvc{S}/{x}' for x in ('crt/include','sdk/include/ucrt','sdk/include/um','sdk/include/shared','sdk/include/winrt')]
L=[f'/libpath:{S}/{x}' for x in ('crt/lib/x86_64','sdk/lib/um/x86_64','sdk/lib/ucrt/x86_64')]
CF=['--target=x86_64-pc-windows-msvc','/nologo','/c','/std:c++17','/O2','/MT','/EHsc','/D_CRT_SECURE_NO_WARNINGS','-msse4.1','/clang:-ftrivial-auto-var-init=zero','-Wno-everything','-ferror-limit=30','-fms-compatibility-version=19.40',*I,f'/I{out}',f'/I{out}/rt',f'/I{out}/cull',f'/I{out}/dlss',f'/I{R}/.local/ggx/table']
dll=[fix(x).lstrip('/') for x in re.findall(r"\$here \+ '(\\[\w\\]+\.cpp)\"",main[main.index('$dll = '):main.index('cmd /c $dll')])]
rt=['rt/rt_passes.cpp','rt/rt_nrd.cpp']
T_={'f4rhi.dll':(dll,['d3d11','d3d12','dxgi','user32','advapi32','d3dcompiler'],['/dll']),
 'rt/rt_test.exe':(['rt/test/rt_test.cpp','rt/rt_restir_gi.cpp','rt/rt_cache.cpp']+rt,['d3d12','dxgi'],[]),
 'rt/lights_test.exe':(['rt/test/lights_test.cpp']+rt,['d3d12','dxgi','d3dcompiler'],[]),
 'rt/refl_test.exe':(['rt/test/refl_test.cpp','rt/rt_reflect.cpp']+rt,['d3d12','dxgi'],[]),
 'native_test.exe':(['native_test.cpp'],['d3d12','dxgi','d3d11','d3dcompiler','dbghelp','user32'],[]),
 'f4rhi_test.exe':(['test_harness.cpp'],['d3d11','dxgi','user32','gdi32'],[])}
FX=T+'/fsrsdk/Kits/FidelityFX'
# NVIDIA's DLSS SDK (its include folder, nvsdk_ngx_s.lib in lib): built in when it is there, else F4DLSS_OFF. Its licence: LICENSE.txt beside them
NV=T+'/dlsssdk'; HAVE_NV=os.path.exists(NV+'/lib/nvsdk_ngx_s.lib') and os.environ.get('F4DLSS')!='0'
# NVIDIA's NvAPI (nvapi.h, amd64/nvapi64.lib; MIT, License.txt beside them): Reflex is built in when it is there. F4NVAPI=0 leaves it out; F4NVAPI=fake (tests on other cards, never to be given out) puts rhi/fg/test/nvapi_fake.cpp in the library's place
NA=T+'/nvapi'; HAVE_NA=os.path.exists(NA+'/amd64/nvapi64.lib') and os.environ.get('F4NVAPI')!='0'; RX=lambda s:['/DF4REFLEX_NVAPI',f'/I{NA}'] if HAVE_NA and s in ('fg/f4reflex.cpp','fg/test/nvapi_fake.cpp') else []
FAKE=os.environ.get('F4NVAPI')=='fake'
if FAKE: T_['f4rhi.dll'][0].append('fg/test/nvapi_fake.cpp')
# Intel's XeSS SDK (its inc folder, only the headers): built in when it is there, else F4XESS_OFF
XE=next((x for x in (T+'/xesssdk/x',T+'/xesssdk') if os.path.exists(x+'/inc/xess/xess_d3d12.h')),None)
D=lambda t:[*([f'/I{XE}/inc'] if XE else ['/DF4XESS_OFF']),*([f'/I{NV}/include'] if HAVE_NV else ['/DF4DLSS_OFF','/DF4RR_OFF']),f'/I{FX}/api/include',f'/I{FX}/upscalers/include',f'/I{FX}/denoisers/include',f'/I{FX}/framegeneration/include',f'/I{FX}/framegeneration/fsr3/dx12'] if t=='f4rhi.dll' else []
# clang drops a __try around plain memory reads unless /EHa is given: a bad read of game memory then ends the game instead of being caught
EH=lambda s:['/EHa'] if '__try' in open(f'{rhi}/{s}',errors='replace').read() else []
obj=lambda t,s:f"{out}/obj/{t.replace('/','_')}__{s.replace('/','_')}.obj"
batch(((obj(t,s),['clang-cl',*CF,*EH(s),*D(t),*RX(s),f'/Fo{obj(t,s)}','--',f'{rhi}/{s}']) for t,(ss,_,_) in T_.items() for s in ss),'C++ files',12)
# the plugin: the module's objects, its hooks into the game and F4SE's entry points
batch([(f'{out}/obj/plugin_{f}.obj',['clang-cl',*CF,f'/Fo{out}/obj/plugin_{f}.obj','--',f'{R}/plugin/{f}.cpp']) for f in ('main','hooks','patches','sysdll')],'plugin files',3)
batch(((t,['lld-link','/nologo',*x,*L,f'/out:{out}/{t}',*[obj('f4rhi.dll' if t=='Afterglow.dll' else t,s) for s in ss],*([f'{out}/obj/plugin_{f}.obj' for f in ('main','hooks','patches','sysdll')] if t=='Afterglow.dll' else []),*([NV+'/lib/nvsdk_ngx_s.lib','shell32.lib','ole32.lib','version.lib','setupapi.lib','cfgmgr32.lib','crypt32.lib','wintrust.lib'] if HAVE_NV and t in ('f4rhi.dll','Afterglow.dll') else []),*([NA+'/amd64/nvapi64.lib'] if HAVE_NA and not FAKE and t in ('f4rhi.dll','Afterglow.dll') else []),*[l+'.lib' for l in ls]]) for t,(ss,ls,x) in list(T_.items())+[('Afterglow.dll',(T_['f4rhi.dll'][0],[l for l in T_['f4rhi.dll'][1] if l not in ('d3d11','d3d12','dxgi')]+['gdi32'],['/dll','/errorlimit:60','/map:'+out+'/Afterglow.map']))]),'links',6)
# a pointer to the start of the module among its constants is an import that was never filled in: the call through it would crash
import struct
p=out+'/Afterglow.dll'
if os.path.exists(p):
    d=open(p,'rb').read(); h=struct.unpack_from('<I',d,60)[0]; o=h+24+struct.unpack_from('<H',d,h+20)[0]
    for i in range(struct.unpack_from('<H',d,h+6)[0]):
        if d[o+i*40:o+i*40+6]==b'.rdata':
            va,n,at=struct.unpack_from('<3I',d,o+i*40+12); e=[hex(va+k) for k in range(0,n-7,8) if struct.unpack_from('<Q',d,at+k)[0]==0x180000000]; print('empty pointers in the plugin:',e or 'none'); bad+=bool(e)
sys.exit(bad>0)
