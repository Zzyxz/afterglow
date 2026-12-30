"""seen <out: seen.tsv> <Data folder> [--exe <file>] [--add <f4rhi_shaders.bin> <f4rhi.dll> <cache file or .miss file>]...

For the developer: writes devtools\\psoscan\\seen.tsv, the pipelines that recorded play has really used, out of cache
files (f4rhi_pipelines.bin*) and miss files (<cache>.plan.miss). plan.py puts them into every plan, first in its order: a
scan of meshes and materials cannot foresee what the engine puts together by itself (menus, some effects and shadow
passes), and on a slow processor what is used for certain is compiled before what is only possible.

The table names a shader by the FNV-1a hash of its bytecode and describes the fixed state (blend, raster, depth, vertex
layout, targets). There is no bytecode in it and nothing else of the game. --exe: the shaders inside the game's program
(the menus') count as the game's as well; only their hashes are taken. Shaders of the renderer itself are left out,
except its lighting replacements (the pack inside f4rhi.dll), which are written under the name of the shader they replace."""
import json
import os
import struct
import sys

from . import cachefile as cf

TABLE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "seen.tsv")
FIELDS = ("layout", "sample_mask", "strip", "topology", "targets", "dsv", "samples", "quality", "rtv", "a2c", "independent", "blend", "raster", "depth")


def tuples(x):
    return tuple(tuples(i) for i in x) if isinstance(x, list) else x


def read(path=TABLE):
    """[(five fnv, state bytes with the shaders left empty)], in the order of the table; [] without one."""
    if not os.path.exists(path):
        return []
    states, out = [], []
    with open(path, encoding="utf-8") as f:
        for line in f:
            p = line.rstrip("\n").split("\t")
            if p[0] == "state":
                d = dict(zip(FIELDS, tuples(json.loads(p[1]))))
                d["shaders"] = [(0, 0)] * 5
                states.append(cf.pack_desc(d))
            elif p[0] == "draw":
                out.append((tuple(int(x, 16) for x in p[2:7]), states[int(p[1])]))
    return out


def standard_fnv(blob):
    h = 0xcbf29ce484222325
    for b in blob:
        h = ((h ^ b) * 0x100000001b3) & cf.M
    return h


def containers(data):
    at = data.find(b"DXBC")
    while at >= 0:
        n = struct.unpack_from("<I", data, at + 24)[0] if at + 28 <= len(data) else 0
        if 32 < n < 4000000 and at + n <= len(data):
            yield data[at:at + n]
        at = data.find(b"DXBC", at + 4)


def replacements(dll):
    """{key of our bytecode: standard hash of the original} of the lighting pack inside f4rhi.dll."""
    data, out = open(dll, "rb").read(), {}
    at = data.find(b"GGXPACK1")
    while at >= 0:
        count = struct.unpack_from("<I", data, at + 8)[0]
        if 0 < count < 4096:
            for i in range(count):
                original, _size, _compute, offset, size = struct.unpack_from("<QIIII", data, at + 12 + 64 * i)
                out[cf.shader_key(data[at + offset:at + offset + size])[0]] = original
        at = data.find(b"GGXPACK1", at + 8)
    return out


def main(argv):
    from . import shaderpkg
    if len(argv) < 3:
        print(__doc__)
        return 2
    fxp = shaderpkg.load_fxp(argv[2])
    base = shaderpkg.Package(fxp)
    known = {s.fnv for s in base.shaders}
    by_standard, exe, found = {}, set(), {}
    for s in base.shaders:
        if s.stage in ("ps", "cs"):
            by_standard.setdefault(s.fnv, s)
    by_standard = {standard_fnv(base.blob(s)): s.fnv for s in by_standard.values()}
    if "--exe" in argv:
        exe = {cf.fnv(c) for c in containers(open(argv[argv.index("--exe") + 1], "rb").read())}
    names = known | exe

    def note(fn, desc):
        u = cf.unpack_desc(desc)
        if not u["compute"] and fn[0] and all(f in names or not f for f in fn):
            found.setdefault((fn, json.dumps([u[k] for k in FIELDS], separators=(",", ":"))), 0)
            return 1
        return 0

    for i, a in enumerate(argv):
        if a != "--add":
            continue
        package, dll, path = argv[i + 1:i + 4]
        took = all_ = 0
        if path.endswith(".miss"):
            from . import misses
            for _why, desc in misses.read(path):
                all_ += 1
                took += note(tuple(k for k, _c in cf.unpack_desc(desc)["shaders"]), desc)
        else:
            pkg = shaderpkg.Package(fxp)
            pkg.attach_replacements(package, True)
            name = {}
            for s in pkg.shaders:
                name.setdefault(s.key_orig[0], s.fnv)
                if s.key_dxil:
                    name.setdefault(s.key_dxil[0], s.fnv)
            for key, original in replacements(dll).items():
                if original in by_standard:
                    name.setdefault(key, by_standard[original])
            _h, pipelines, shaders = cf.read(path)
            for key, (_check, code) in shaders.items():
                name.setdefault(key, cf.fnv(code))
            for _key, (_check, desc, _size) in pipelines.items():
                if len(desc) >= cf.STORED:
                    all_ += 1
                    took += note(tuple(name.get(k, 1) if k else 0 for k, _c in cf.unpack_desc(desc)["shaders"]), desc)
        print("%s: %d of %d pipelines are made of the game's shaders" % (path, took, all_))
    states = sorted({s for _fn, s in found})
    index = {s: i for i, s in enumerate(states)}
    with open(argv[1], "w", encoding="utf-8", newline="\n") as f:
        f.write("# Pipelines recorded play has used (written by psoscan/seen.py; see there). state: %s. draw: state number, then the\n# hashes of the vertex, pixel, hull, domain and geometry shader.\n" % ", ".join(FIELDS))
        for s in states:
            f.write("state\t%s\n" % s)
        for fn, s in sorted(found, key=lambda e: (e[0], index[e[1]])):
            f.write("draw\t%d\t%s\n" % (index[s], "\t".join("%016x" % x if x else "0" for x in fn)))
    inside = sum(1 for fn, _s in found if any(x in exe and x not in known for x in fn))
    print("%d pipelines (%d with a shader of the game's program), %d states -> %s" % (len(found), inside, len(states), argv[1]))
    return 0
