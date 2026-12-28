"""rhi/lighting/make_table.ps1 (the default set) for Linux: fxc under Wine, same pack layout. usage: ggx_table.py <repo> <toolchain> (run with -I)"""
import sys,os,struct,subprocess
from concurrent.futures import ThreadPoolExecutor
R,T=map(os.path.abspath,sys.argv[1:3]); L=R+'/rhi/lighting'; O=R+'/.local/ggx/table'; D=O+'/default'; os.makedirs(D,exist_ok=True)
# Wine's folder is made once, by one process: the compilers below run side by side. (A headless first start can sit waiting after its work is done.)
os.environ.setdefault('WINEPREFIX',T+'/prefix'); os.environ.update(WINEDEBUG='-all',WINEDLLOVERRIDES='d3dcompiler_47=n;mscoree,mshtml=d;winemenubuilder.exe=d'); os.environ.setdefault('XDG_RUNTIME_DIR','/tmp')
if not os.path.exists(os.environ['WINEPREFIX']+'/system.reg'):
    os.makedirs(os.environ['WINEPREFIX'],exist_ok=True)
    try: subprocess.run(['wine','wineboot','-i'],timeout=45,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    except subprocess.TimeoutExpired: subprocess.run(['wineserver','-k'])
rows=lambda f:[l.rstrip('\r\n').split('\t') for l in open(f'{L}/{f}',encoding='utf-8-sig') if l.strip() and l[0]!='#']
orig={f[0]:f for f in rows('ggx_originals.tsv')}; V=[f+['']*(6-len(f)) for x in ('variants.tsv','composite_variants.tsv') for f in rows(x)]
z=lambda p:'Z:'+p.replace('/','\\')
def one(v):
    d=['/DDF_MODEL=1']+['/D'+(x if '=' in x else x+'=1') for x in v[5].split(';') if x]; cso=f'{D}/{v[0]}.cso'
    if os.path.exists(cso): os.remove(cso)
    p=subprocess.run(['wine',T+'/fxc/fxc.exe','/nologo','/T',v[1]+'_5_0','/E','main','/O3',*d,'/Fo',z(cso),z(f'{L}/{v[4]}')],stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    if p.returncode or not os.path.exists(cso): return v[0]+': '+p.stdout.decode('utf-8','replace')[-400:]
with ThreadPoolExecutor(12) as e: bad=[x for x in e.map(one,V) if x]
if bad: print(len(bad),'failed\n','\n'.join(bad[:5])); sys.exit(1)
head=12+64*len(V); blob=b''; t=b''
for v in V:
    b=open(f'{D}/{v[0]}.cso','rb').read(); o=orig[v[0]]; t+=struct.pack('<QIIII40s',int(o[4],16),int(o[5]),v[1]=='cs',len(blob)+head,len(b),v[0].encode()[:39]); blob+=b
p=b'GGXPACK1'+struct.pack('<I',len(V))+t+blob; open(O+'/ggx_default.pack','wb').write(p)
open(O+'/ggx_table.h','w').write('#pragma once\nstatic const unsigned char kGgxEmbeddedPack[] = {\n'+''.join(','.join(f'0x{x:02X}' for x in p[i:i+4096])+',\n' for i in range(0,len(p),4096))+'};\n'); print(len(V),'shaders,',len(p),'bytes')
