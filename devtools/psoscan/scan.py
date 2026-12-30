"""scan <Data folder> <out: scan file> [--jobs N]

Layer 2, first half: every mesh of an install (general BA2 archives and loose files; a loose file wins over an archive,
a later archive over an earlier one, as the names sort) reduced to the distinct "draws" its shapes can be: shape
class, vertex descriptor, shader property kind, the flag word as the engine has it after the material file was applied
(material.py), the alpha property, and which textures an effect names. The output is a text table, a few thousand
lines, derived from the game's files: it is not for the repository.

The first line carries a fingerprint of the Data folder (names, sizes and times of the archives and plugin files, and
the count of loose mesh and material files); the DLL compares the same fingerprint to know the list is stale."""
import os
import struct
import sys
import time
from collections import Counter
from concurrent.futures import ProcessPoolExecutor

from . import ba2, material, nif
from .cachefile import fnv

_materials = None
MESHES = (".nif", ".btr", ".bto", ".btt")


def fingerprint(data_dir):
    """Mirrors rhi/native/n11_plan.h DataFingerprint: FNV-1a over 'name|size|mtime\\n' of the files right under Data
    whose names end in .ba2, .esm, .esp or .esl, in lower case and in name order."""
    h = bytearray()
    for name, real in sorted((n.lower(), n) for n in os.listdir(data_dir)):
        if name.endswith((".ba2", ".esm", ".esp", ".esl")):
            st = os.stat(os.path.join(data_dir, real))
            if not os.path.isfile(os.path.join(data_dir, real)):
                continue
            filetime = st.st_mtime_ns // 100 + 116444736000000000
            h += ("%s|%d|%d\n" % (name, st.st_size, filetime // 10000000)).encode("utf-8", "replace")
    return fnv(bytes(h))


def load_materials(data_dir, sources):
    out = {}
    for src in sources:
        it = ba2.loose(data_dir, (".bgsm", ".bgem")) if src is None else ba2.files(src, (".bgsm", ".bgem"))
        for name, read in it:
            m = material.parse(read(), name.endswith(".bgem"))
            if m is not None:
                out[name] = m
    return out


def reduce_shape(s, materials):
    flags, alpha, state = s["flags"], s["alpha"], 0
    tex, zero = s["tex"], s["influence_zero"]
    has_color = ((s["desc"] >> 22) & 0x3c) != 0
    if s["prop"] in ("L", "E"):
        path = material.normal_name(s["material"])
        if path:
            m = materials.get(path)
            if m is None:
                state = 2
            elif m["effect"] != (s["prop"] == "E"):
                state = 3      # a material of the other kind: the engine applies nothing
            else:
                state = 1
                flags, alpha = material.apply(m, flags, alpha, s["skin"])
                if m["effect"]:
                    tex = (1 if m["base_tex"] else 0) | (2 if m["gray_tex"] else 0) | (4 if m["env_tex"] else 0) | (8 if m["mask_tex"] else 0)
                    zero = m["influence_zero"]
                elif m.get("spec_black"):
                    flags &= ~1
        flags = material.bit(flags, 37, has_color)
        if s["prop"] == "L":
            if not has_color:
                flags &= ~(1 << 61)
            if not s["skin"]:
                flags &= ~(1 << 17)
            if flags >> 7 & 1:
                flags &= ~(1 << 38)
            flags &= ~(1 << 40)
        else:
            if zero:
                flags &= ~(1 << 62)
            if s["kind"] in ("particles", "strip"):
                flags &= ~(1 << 7)
    return (s["kind"], s["desc"], s["prop"] or "-", flags, -1 if alpha is None else alpha, tex, int(s["bted"]), int(s["skin"]), state)


def _init(materials):
    global _materials
    _materials = materials


def _work(job):
    src, data_dir, names = job
    found = Counter()
    example = {}
    bad = 0
    wanted = set(names)
    it = ba2.loose(data_dir, MESHES) if src is None else ba2.files(src, MESHES)
    for name, read in it:
        if name not in wanted:
            continue
        try:
            for s in nif.shapes(read()):
                r = reduce_shape(s, _materials)
                found[r] += 1
                example.setdefault(r, name)
        except (ValueError, struct.error, IndexError, OSError, Exception):
            bad += 1
    return found, example, bad


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    data_dir, out = argv[1], argv[2]
    jobs = int(argv[argv.index("--jobs") + 1]) if "--jobs" in argv else max(1, (os.cpu_count() or 2) - 1)
    t0 = time.time()
    sources = ba2.archives(data_dir) + [None]
    materials = load_materials(data_dir, sources)
    owner = {}
    for src in sources:        # the last source that has a name owns it
        it = ba2.loose(data_dir, MESHES) if src is None else ba2.files(src, MESHES)
        for name, _read in it:
            owner[name] = src
    per = {}
    for name, src in owner.items():
        per.setdefault(src, []).append(name)
    work = []
    for src, names in per.items():
        step = max(200, len(names) // (jobs * 4) + 1)
        for i in range(0, len(names), step):
            work.append((src, data_dir, names[i:i + step]))
    print("%d material files, %d meshes in %d sources; %d jobs" % (len(materials), len(owner), len(per), jobs))
    found, example, bad = Counter(), {}, 0
    with ProcessPoolExecutor(jobs, initializer=_init, initargs=(materials,)) as pool:
        for f, e, b in pool.map(_work, work):
            found.update(f)
            for k, v in e.items():
                example.setdefault(k, v)
            bad += b
    with open(out, "w", newline="\n", encoding="utf-8") as f:
        f.write("# psoscan 1 fingerprint %016x meshes %d materials %d\n" % (fingerprint(data_dir), len(owner), len(materials)))
        f.write("# kind\tdescriptor\tproperty\tflags\talpha\ttextures\tbted\tskin\tmaterial(0 none 1 applied 2 missing 3 other kind)\tshapes\texample\n")
        for r, n in sorted(found.items(), key=lambda x: -x[1]):
            f.write("%s\t%016x\t%s\t%016x\t%d\t%d\t%d\t%d\t%d\t%d\t%s\n" % (r + (n, example[r])))
    print("%d shapes, %d distinct; %d files did not read; %.0f s; written to %s" % (sum(found.values()), len(found), bad, time.time() - t0, out))
    return 0
