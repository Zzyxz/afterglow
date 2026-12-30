"""compare <Data folder> <scan file> <cache file> [--package f4rhi_shaders.bin] [--rt] [--misses out.tsv]

What of a recorded pipeline cache the plan (plan.py, built again here from the scan file) has, by the cache's own key,
and for every recorded pipeline it does not have, which part was not foreseen: the set of shaders, the vertex layout,
or one of blend / rasterizer / depth-stencil / targets. Pipelines whose shaders are neither the game's package nor its
replacements (the layer's own passes, the GGX replacements, Scaleform) are counted apart: no data scan can name them."""
import sys
from collections import Counter, defaultdict

from . import cachefile as cf
from . import plan as planner
from . import shaderpkg


def main(argv):
    if len(argv) < 4:
        print(__doc__)
        return 2
    package = argv[argv.index("--package") + 1] if "--package" in argv else None
    pkg = shaderpkg.Package(shaderpkg.load_fxp(argv[1]))
    if package:
        pkg.attach_replacements(package, "--rt" in argv)
    records, _fp = planner.read_scan(argv[2])
    plan = planner.build(pkg, records)
    by_fnv = {}
    for s in pkg.shaders:
        by_fnv.setdefault(s.fnv, s)
    # the plan's keys, in the form the layer would create them (replacements when every stage has one)
    prefix = {}
    keys = {}
    per_set = defaultdict(list)
    for (fn, state), layer in plan.entries.items():
        if state == b"compute":
            continue
        pre = prefix.get(fn)
        if pre is None:
            if any(f and f not in by_fnv for f in fn):   # a shader of the game's program (seen.tsv): no replacement, and not in the package
                continue
            ss = [by_fnv[f] if f else None for f in fn]
            dxil = all(s.dxil is not None for s in ss if s is not None)
            h = cf.KeyHash()
            h.add(cf.CACHE_VERSION)
            for s in ss:
                if s is None:
                    h.add(0)
                else:
                    (s.dxil if dxil else s.orig).feed(h)
            pre = prefix[fn] = (h.a, h.b)
        d = cf.unpack_desc(state)
        h = cf.KeyHash()
        h.a, h.b = pre
        cf.state_feed(h, d)
        keys[h.a] = layer
        per_set[fn].append(d)
    header, pipelines, shaders = cf.read(argv[3])
    by_key = {}
    for s in pkg.shaders:
        by_key.setdefault(s.key_orig[0], s)
        if s.key_dxil:
            by_key.setdefault(s.key_dxil[0], s)
    hit = Counter()
    why = Counter()
    rows = []
    vs_planned = {fn[0] for fn in per_set}
    compute_planned = {fn[0] for (fn, state) in plan.entries if state == b"compute"}
    total = 0
    for key, (check, desc, size) in pipelines.items():
        if len(desc) < cf.STORED:
            continue
        total += 1
        d = cf.unpack_desc(desc)
        ss = [by_key.get(k[0]) if k[0] else None for k in d["shaders"]]
        names = ["-" if k[0] == 0 else (s.family + "." + s.stage + "." + "/".join("%x" % x.id for x in pkg.by_fnv[s.fnv][:6])) if s else "?" for k, s in zip(d["shaders"], ss)]
        if d["compute"]:
            if ss[0] is not None and ss[0].fnv in compute_planned:
                hit[1] += 1
            else:
                why["compute shader not the game's"] += 1
            continue
        if any(k[0] and s is None for k, s in zip(d["shaders"], ss)):
            why["a shader that is not the game's (own pass, GGX, Scaleform)"] += 1
            rows.append(("foreign", names, d))
            continue
        if key in keys:
            hit[keys[key]] += 1
            continue
        fn = tuple(s.fnv if s else 0 for s in ss)
        if fn not in per_set:
            reason = "shaders never planned together" if fn[0] in vs_planned else "vertex shader never planned"
        else:
            have = per_set[fn]
            same_layout = [x for x in have if x["layout"] == d["layout"]]
            if not same_layout:
                reason = "layout"
            else:
                parts = []
                for name, get in (("targets", lambda x: (x["rtv"], x["dsv"], x["targets"])), ("blend", lambda x: (x["blend"], x["independent"], x["a2c"])),
                                  ("raster", lambda x: x["raster"]), ("depth", lambda x: x["depth"]), ("topology", lambda x: (x["topology"], x["strip"], x["sample_mask"]))):
                    if not any(get(x) == get(d) for x in same_layout):
                        parts.append(name)
                reason = "state: " + ("+".join(parts) if parts else "combination")
        why[reason + " [" + (ss[0].family if ss[0].group != "ImageSpace" else "image space") + "]"] += 1
        rows.append((reason, names, d))
    game = total - why["a shader that is not the game's (own pass, GGX, Scaleform)"] - why["compute shader not the game's"]
    got = sum(hit.values())
    print("plan: %d pipelines. recorded: %d, of them %d made only of the game's shaders" % (len(plan.entries), total, game))
    print("predicted: %d of %d (%.1f%%): %s" % (got, game, 100.0 * got / max(1, game), ", ".join("%s %d" % (planner.LAYER_NAMES[k], hit[k]) for k in sorted(hit))))
    for k, n in sorted(why.items(), key=lambda x: -x[1]):
        print("  %4d  %s" % (n, k))
    if "--misses" in argv:
        with open(argv[argv.index("--misses") + 1], "w", newline="\n") as f:
            for reason, names, d in sorted(rows, key=lambda r: (r[0], r[1])):
                f.write("\t".join([reason] + names + [",".join("%s%d/%d/%d/%d" % e[:5] for e in d["layout"]),
                                                      "RT:" + ",".join(str(x) for x in d["rtv"][:d["targets"]]) + "/%d" % d["dsv"],
                                                      "B:%d " % d["independent"] + " ".join("%d:%d/%d,%d/%d,w%x" % (t[0], t[2], t[3], t[5], t[6], t[9]) for t in d["blend"][:max(1, d["targets"])]),
                                                      "R:cull%d,bias%d" % (d["raster"][1], d["raster"][3]), "Z:" + ",".join(str(x) for x in d["depth"]), "T:%d" % d["topology"]]) + "\n")
    return 0
