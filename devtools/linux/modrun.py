#!/usr/bin/env python3
"""modrun.py 163|240 PLUGINS DIR[,DIR...] -- COMMAND...: puts the files of mods (each DIR as a Data folder) into the test copy cs163 / cs240 for one run, with PLUGINS
(comma-separated, in order) enabled and loose files on, and takes everything out again. COMMAND usually is ./pipall.sh NAME "./cst.sh 163"."""
import os, sys, shutil, subprocess
v, plugins, dirs = sys.argv[1], [p for p in sys.argv[2].split(',') if p], [d for d in sys.argv[3].split('|') if d]; cmd = sys.argv[sys.argv.index('--') + 1:]
A = os.path.expanduser('~/.local/share/Afterglow/'); data = A + 'cs%s/Data' % v; user = A + ('protonpfx240' if v == '240' else 'protonpfx') + '/pfx/drive_c/users/steamuser/'
ini = user + 'Documents/My Games/Fallout4/Fallout4Custom.ini'; lst = user + 'AppData/Local/Fallout4/Plugins.txt'
made, aside, kept = [], [], {}
def put(src, rel):
    parts = rel.split('/'); at = data
    for i, part in enumerate(parts):
        have = {x.lower(): x for x in os.listdir(at)}; at = os.path.join(at, have.get(part.lower(), part))
        if i < len(parts) - 1 and not os.path.isdir(at): os.mkdir(at); made.append(at)
    if os.path.lexists(at): os.rename(at, at + '.modrun'); aside.append(at)
    shutil.copyfile(src, at); made.append(at)
try:
    for f in (ini, lst): kept[f] = open(f, 'rb').read() if os.path.exists(f) else None
    for d in dirs:
        for r, _, files in os.walk(d):
            if 'fomod' in r.lower().split('/'): continue
            for f in files: put(os.path.join(r, f), os.path.relpath(os.path.join(r, f), d))
    open(ini, 'ab').write(b'\r\n[Archive]\r\nbInvalidateOlderFiles=1\r\nsResourceDataDirsFinal=\r\n')
    os.makedirs(os.path.dirname(lst), exist_ok=True); open(lst, 'wb').write((kept[lst] or b'') + ''.join('*%s\r\n' % p for p in plugins).encode())
    print('modrun: %d files, plugins %s' % (len(made), plugins), flush=True); subprocess.run(cmd)
finally:
    for f, b in kept.items():
        if b is None: os.path.exists(f) and os.remove(f)
        else: open(f, 'wb').write(b)
    for m in reversed(made):
        if os.path.isdir(m): os.path.isdir(m) and not os.listdir(m) and os.rmdir(m)
        elif os.path.exists(m): os.remove(m)
    for a in aside: os.rename(a + '.modrun', a)
