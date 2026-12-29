#!/usr/bin/env python3
"""Validator and resolver for the shader naming tables in this folder.

    python -I devtools\\shaders\\names\\check_names.py                  # validate everything, print coverage
    python -I devtools\\shaders\\names\\check_names.py --family DFLight -v
    python -I devtools\\shaders\\names\\check_names.py --resolve DFLight_ps_00000204
    python -I devtools\\shaders\\names\\check_names.py --unnamed DFPrepass   # which reads have no name yet

Inputs: the *.json files next to this script (the tables), and under .local\\shaders (game data, never committed)
unique.json, manifest.json, meta\\<md5>.json and hlsl\\<md5>.hlsl as written by extract.py / pipeline.py.

How a table is applied to one shader (the same rule the engine uses, see docs\\port\\shader_names.md):

- A member with "row" sits at that row of its register in every shader it applies to.
- A member with "index" is one of the engine's named parameters of the shader class. Its place comes from the
  shader record's constant table: byte = constantTable[index]; 0xff = the shader does not have it; otherwise
  row = byte // 4 and first component = byte % 4 (the byte is an offset in floats inside the group's buffer).
- "comps" are the components the member uses, written for a member that starts at component x; they are shifted
  when the table puts the member at another component.
- "rows" is the number of consecutive rows, or "auto": up to the next member of the same register in this shader
  (or the end of the declared buffer), at most "maxRows".
- "when" restricts a member, field, texture or sampler to some permutations. Keys, all of which must hold:
  idAll / idAny / idNone (masks on the record id), hasIndex / noIndex (lists of parameter indices that the
  constant table has / lacks), declares / notDeclares (lists of registers such as "t5", "b0" that the shader
  declares or not).
- "aliasOf": the parameter is another name for rows inside the member with that index; it is not laid out.
- "fields": finer names inside a member (relative "row", "comps"); they do not take part in the overlap check
  against other members, only against each other.
"""
import argparse
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
LOCAL = os.environ.get("F4SHADER_WORK") or os.path.join(ROOT, ".local", "shaders")
FAMILIES = ["DFLight", "DFComposite", "DFTiledLighting", "DFPrepass", "Utility", "Lighting"]
COMPS = "xyzw"
TYPE_ROWS = {"float": 1, "float2": 1, "float3": 1, "float4": 1, "float3x4": 3, "float4x4": 4, "float4x3": 3,
             "uint": 1, "int": 1}
IDENT = re.compile(r"^[A-Za-z_][A-Za-z0-9_]*$")
HLSL_KEYWORDS = {"float", "int", "uint", "bool", "matrix", "vector", "sampler", "texture", "struct", "cbuffer",
                 "register", "return", "if", "else", "for", "while", "do", "switch", "case", "default", "break",
                 "continue", "discard", "in", "out", "inout", "static", "const", "line", "point", "triangle",
                 "linear", "sample", "centroid", "pass", "technique", "half", "double", "void", "true", "false"}
READ = re.compile(r"(?<![A-Za-z0-9_])cb(\d+)\[([^\]]*)\](?:\.([xyzw]+))?")


def as_int(v):
    return int(v, 0) if isinstance(v, str) else int(v)


def load_tables(folder=HERE):
    tables = {}
    for fn in sorted(os.listdir(folder)):
        if fn.endswith(".json"):
            with open(os.path.join(folder, fn), encoding="utf-8") as f:
                t = json.load(f)
            tables[t["family"]] = t
    return tables


class Shader:
    """One distinct blob with the record data the tables key on."""

    def __init__(self, uniq, record, meta):
        self.md5 = uniq["md5"]
        self.name = uniq["name"]
        self.family = uniq["family"]
        self.stage = uniq["stage"]
        self.id = record["id"]
        self.table = bytes.fromhex(record["constantTable"])
        self.groups = record["constantGroups"]
        self.cbs = {int(k): v["rows"] for k, v in meta.get("cbs", {}).items()}
        self.declared = set("b%d" % k for k in self.cbs)
        self.declared |= set("t%s" % k for k in meta.get("resources", {}))
        self.declared |= set("s%s" % k for k in meta.get("samplers", {}))
        self.declared |= set("u%s" % k for k in meta.get("uavs", {}))

    def hlsl(self):
        with open(os.path.join(LOCAL, "hlsl", self.md5 + ".hlsl"), encoding="utf-8") as f:
            return f.read()


def load_shaders(families):
    with open(os.path.join(LOCAL, "unique.json"), encoding="utf-8") as f:
        uniq = json.load(f)
    with open(os.path.join(LOCAL, "manifest.json"), encoding="utf-8") as f:
        records = {r["name"]: r for r in json.load(f)["records"]}
    out = []
    problems = []
    for u in uniq:
        if u["family"] not in families:
            continue
        recs = [records[n] for n in u["records"] if records[n]["family"] == u["family"]]
        tables = set(r["constantTable"] for r in recs)
        if len(tables) > 1:
            problems.append("%s: records of one blob have different constant tables" % u["name"])
        mp = os.path.join(LOCAL, "meta", u["md5"] + ".json")
        if not os.path.exists(mp):
            problems.append("%s: no meta file" % u["name"])
            continue
        with open(mp, encoding="utf-8") as f:
            meta = json.load(f)
        sh = Shader(u, recs[0], meta)
        sh.all_ids = sorted(set(r["id"] for r in recs))
        out.append(sh)
    return out, problems


def holds(when, sh):
    if not when:
        return True
    for key, val in when.items():
        if key == "idAll":
            if sh.id & as_int(val) != as_int(val):
                return False
        elif key == "idAny":
            if not sh.id & as_int(val):
                return False
        elif key == "idNone":
            if sh.id & as_int(val):
                return False
        elif key == "idIn":
            if sh.id not in [as_int(v) for v in val]:
                return False
        elif key == "hasIndex":
            if any(sh.table[i] == 0xFF for i in val):
                return False
        elif key == "noIndex":
            if any(sh.table[i] != 0xFF for i in val):
                return False
        elif key == "declares":
            if any(r not in sh.declared for r in val):
                return False
        elif key == "notDeclares":
            if any(r in sh.declared for r in val):
                return False
        else:
            raise ValueError("unknown condition %r" % key)
    return True


def shift_comps(comps, first):
    return "".join(COMPS[COMPS.index(c) + first] for c in comps if COMPS.index(c) + first < 4)


def resolve(tables, sh):
    """The layout of one shader: {register: {"name", "members": [...]}}, textures, samplers, uavs, issues."""
    issues = []
    cbuffers = {}
    textures = {}
    samplers = {}
    uavs = {}
    for fam in ("common", sh.family):
        t = tables.get(fam)
        if not t:
            continue
        stage_blocks = []
        for key, block in t.get("cbuffers", {}).items():
            if key == sh.stage or key == "all" or sh.stage in key.split(","):
                stage_blocks.append(block)
        for block in stage_blocks:
            for reg, spec in block.items():
                if not holds(spec.get("when"), sh):
                    continue
                regno = int(reg[1:])
                group = spec.get("group")
                dst = cbuffers.setdefault(reg, {"name": spec["name"], "members": [], "declared": sh.cbs.get(regno)})
                for m in spec["members"]:
                    if "aliasOf" in m or not holds(m.get("when"), sh):
                        continue
                    if "index" in m:
                        byte = sh.table[m["index"]]
                        if byte == 0xFF:
                            continue
                        row, first = byte // 4, byte % 4
                    else:
                        row, first = m["row"], 0
                    comps = shift_comps(m.get("comps", "xyzw"), first)
                    r = dict(m)
                    r.update(row=row, comps=comps, first=first, family=fam, group=group)
                    dst["members"].append(r)
        for kind, dstmap in (("textures", textures), ("samplers", samplers), ("uavs", uavs)):
            for key, block in t.get(kind, {}).items():
                if not (key == sh.stage or key == "all" or sh.stage in key.split(",")):
                    continue
                for reg, spec in block.items():
                    for alt in (spec if isinstance(spec, list) else [spec]):
                        if holds(alt.get("when"), sh):
                            if reg in dstmap:
                                issues.append("%s: two names apply (%s, %s)" % (reg, dstmap[reg]["name"], alt["name"]))
                            dstmap[reg] = alt
    # rows: fixed or auto
    for reg, cb in cbuffers.items():
        ms = sorted(cb["members"], key=lambda m: (m["row"], m["first"]))
        for i, m in enumerate(ms):
            rows = m.get("rows", TYPE_ROWS.get(m.get("type", "float4"), 1))
            if rows == "auto":
                later = [n["row"] for n in ms if n["row"] > m["row"]]
                end = min(later) if later else (cb["declared"] or m["row"] + 1)
                rows = max(1, min(end - m["row"], m.get("maxRows", 4096)))
            m["rows"] = rows
        cb["members"] = ms
    return {"cbuffers": cbuffers, "textures": textures, "samplers": samplers, "uavs": uavs, "issues": issues}


def cells(m):
    for r in range(m["row"], m["row"] + m["rows"]):
        for c in (m["comps"] if m["rows"] == 1 else "xyzw"):
            yield (r, c)


def field_cells(m, sh):
    out = {}
    for f in m.get("fields", []):
        if not holds(f.get("when"), sh):
            continue
        r0 = m["row"] + f.get("row", 0)
        for r in range(r0, r0 + f.get("rows", 1)):
            for c in shift_comps(f.get("comps", "xyzw"), m["first"] if m["rows"] == 1 else 0):
                out.setdefault((r, c), []).append(f["name"])
    return out


def check_shader(tables, sh):
    lay = resolve(tables, sh)
    issues = list(lay["issues"])
    names = {}
    cover = {}      # reg number -> {(row, comp): member name}
    fcover = {}     # reg number -> {(row, comp): field name}
    arrays = {}     # reg number -> list of (row, rows, name) for members of more than one row
    for reg, cb in lay["cbuffers"].items():
        regno = int(reg[1:])
        if cb["declared"] is None:
            continue    # register not declared by this shader: nothing to lay out
        owner = {}
        for m in cb["members"]:
            if not IDENT.match(m["name"]) or m["name"] in HLSL_KEYWORDS:
                issues.append("%s: %r is not a valid identifier" % (reg, m["name"]))
            if names.setdefault(m["name"], reg + str(m["row"])) != reg + str(m["row"]):
                issues.append("%s: name %s used twice in one shader" % (reg, m["name"]))
            if m["row"] >= cb["declared"]:
                # A parameter the constant table lists must be inside the buffer the shader declares. A member
                # with a fixed row belongs to a buffer with one layout for all shaders; a shader declares only
                # the leading part it reads, so the rest is merely not visible to it.
                if "index" in m:
                    issues.append("%s: member %s at row %d is outside the %d declared rows" %
                                  (reg, m["name"], m["row"], cb["declared"]))
                else:
                    issues.append("note %s: fixed-row members past the %d declared rows (not read by this shader)" %
                                  (reg, cb["declared"]))
                continue
            elif m["row"] + m["rows"] > cb["declared"]:
                issues.append("note %s: member %s rows %d..%d reach past the %d declared rows (tail not read)" %
                              (reg, m["name"], m["row"], m["row"] + m["rows"] - 1, cb["declared"]))
            for cell in cells(m):
                if cell in owner:
                    issues.append("%s: %s overlaps %s at row %d.%s" % (reg, m["name"], owner[cell], cell[0], cell[1]))
                owner[cell] = m["name"]
            if m["rows"] > 1 or m.get("dynamic"):
                arrays.setdefault(regno, []).append((m["row"], m["rows"], m["name"]))
            fc = field_cells(m, sh)
            for cell, fl in fc.items():
                if len(fl) > 1:
                    issues.append("%s: fields %s overlap at row %d.%s" % (reg, "/".join(fl), cell[0], cell[1]))
                if cell not in owner or owner[cell] != m["name"]:
                    issues.append("%s: field %s lies outside its member %s" % (reg, fl[0], m["name"]))
                fcover.setdefault(regno, {})[cell] = fl[0]
        cover[regno] = owner
    for kind in ("textures", "samplers", "uavs"):
        for reg, spec in lay[kind].items():
            if reg not in sh.declared:
                continue
            if not IDENT.match(spec["name"]):
                issues.append("%s: %r is not a valid identifier" % (reg, spec["name"]))
            if names.setdefault(spec["name"], reg) != reg:
                issues.append("%s: name %s used twice in one shader" % (reg, spec["name"]))
    # reads ("own" = registers of the family table, i.e. not the shared ones of common.json)
    shared = set()
    for block in tables.get("common", {}).get("cbuffers", {}).values():
        shared |= set(block)
    stat = collections.Counter()
    unnamed = collections.Counter()
    src = sh.hlsl()
    for mt in READ.finditer(src):
        if src[max(0, mt.start() - 7):mt.start()] == "float4 ":
            continue    # the declaration
        regno, index, swz = int(mt.group(1)), mt.group(2).strip(), mt.group(3) or "xyzw"
        if index.isdigit():
            row = int(index)
            own = "b%d" % regno not in shared
            for c in sorted(set(swz)):
                stat["static"] += 1
                stat["own"] += own
                if (row, c) in cover.get(regno, {}):
                    stat["static_named"] += 1
                    stat["own_named"] += own
                    if (row, c) in fcover.get(regno, {}):
                        stat["static_field"] += 1
                else:
                    unnamed[(regno, row, c)] += 1
            stat["static_expr"] += 1
            if all((row, c) in cover.get(regno, {}) for c in set(swz)):
                stat["static_expr_named"] += 1
        else:
            k = re.search(r"\+\s*(\d+)\s*$", index)
            base = int(k.group(1)) if k else 0
            stat["dynamic"] += 1
            hit = [a for a in arrays.get(regno, []) if a[0] <= base < a[0] + a[1]]
            if hit:
                stat["dynamic_named"] += 1
            else:
                unnamed[(regno, "dyn+%d" % base, "")] += 1
    # declared registers without a name
    for reg in sorted(sh.declared):
        kind = {"b": "cbuffers", "t": "textures", "s": "samplers", "u": "uavs"}[reg[0]]
        stat["decl_" + reg[0]] += 1
        if reg in lay[kind] and (kind != "cbuffers" or lay[kind][reg]["declared"] is not None):
            stat["decl_named_" + reg[0]] += 1
        else:
            unnamed[(reg, "register", "")] += 1
    return lay, issues, stat, unnamed


def never_declared(tables, shaders):
    """Registers a table names for a family/stage that no shader of that family/stage declares."""
    out = []
    by = collections.defaultdict(set)
    for sh in shaders:
        by[(sh.family, sh.stage)] |= sh.declared
    for fam, t in tables.items():
        for kind in ("cbuffers", "textures", "samplers", "uavs"):
            for key, block in t.get(kind, {}).items():
                for reg in block:
                    for (f, st), decl in sorted(by.items()):
                        if fam not in ("common", f):
                            continue
                        if not (key == st or key == "all" or st in key.split(",")):
                            continue
                        if fam == "common":
                            continue    # shared registers are checked over all families below
                        if reg not in decl:
                            alts = block[reg] if isinstance(block[reg], list) else [block[reg]]
                            if all(a.get("unused") for a in alts):
                                out.append("note %s %s: %s is named but never declared (marked unused in the table)" % (f, st, reg))
                            else:
                                out.append("%s %s: %s is named but never declared" % (f, st, reg))
        if fam == "common":
            alld = set()
            for decl in by.values():
                alld |= decl
            for kind in ("cbuffers", "textures", "samplers", "uavs"):
                for key, block in t.get(kind, {}).items():
                    for reg in block:
                        if reg not in alld:
                            out.append("common: %s is named but never declared by any checked family" % reg)
    return out


def print_layout(sh, lay):
    print("%s  (%s, id 0x%x, constant table %s)" % (sh.name, sh.md5, sh.id, sh.table.hex()))
    for reg in sorted(lay["cbuffers"], key=lambda r: int(r[1:])):
        cb = lay["cbuffers"][reg]
        if cb["declared"] is None:
            continue
        print("  %s %s  (%d rows declared)" % (reg, cb["name"], cb["declared"]))
        for m in cb["members"]:
            where = "row %d" % m["row"] if m["rows"] == 1 else "rows %d..%d" % (m["row"], m["row"] + m["rows"] - 1)
            print("    %-14s %-5s %-9s %-34s %s%s" % (where, m["comps"] if m["rows"] == 1 else "", m.get("type", ""),
                  m["name"], m.get("source", ""), "  (index %d)" % m["index"] if "index" in m else ""))
            for f in m.get("fields", []):
                if holds(f.get("when"), sh):
                    print("        .%-4s row+%d  %-30s %s" % (shift_comps(f.get("comps", "xyzw"),
                          m["first"] if m["rows"] == 1 else 0), f.get("row", 0), f["name"], f.get("source", "")))
    for kind in ("textures", "samplers", "uavs"):
        for reg in sorted(lay[kind], key=lambda r: int(r[1:])):
            if reg in sh.declared:
                print("  %-4s %-28s %s" % (reg, lay[kind][reg]["name"], lay[kind][reg].get("source", "")))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--family", action="append", help="limit to these families")
    ap.add_argument("--resolve", metavar="NAME", help="print the resolved layout of one record name or md5")
    ap.add_argument("--unnamed", metavar="FAMILY", help="list the reads of a family that have no name")
    ap.add_argument("-v", "--verbose", action="store_true", help="print every issue, not only counts")
    args = ap.parse_args()

    tables = load_tables()
    fams = args.family or FAMILIES
    if args.unnamed:
        fams = [args.unnamed]
    shaders, problems = load_shaders(fams if not args.resolve else FAMILIES)
    if args.resolve:
        for sh in shaders:
            if args.resolve in (sh.md5, sh.name) or any(args.resolve.lower() == "%s_%s_%08x" % (sh.family.lower(), sh.stage, i) for i in sh.all_ids):
                lay, issues, stat, unnamed = check_shader(tables, sh)
                print_layout(sh, lay)
                for i in issues:
                    print("  !", i)
                for k, n in sorted(unnamed.items(), key=str):
                    print("  unnamed:", k, n)
                return 0
        print("no such shader:", args.resolve)
        return 1

    errors = 0
    total = collections.defaultdict(collections.Counter)
    issue_count = collections.defaultdict(collections.Counter)
    unnamed_all = collections.defaultdict(collections.Counter)
    for p in problems:
        print("!", p)
        errors += 1
    for sh in shaders:
        lay, issues, stat, unnamed = check_shader(tables, sh)
        total[sh.family].update(stat)
        total[sh.family]["shaders"] += 1
        for (reg, row, c), n in unnamed.items():
            unnamed_all[sh.family][(sh.stage, reg, row, c)] += n
        for i in issues:
            kind = "note" if i.startswith("note ") else "error"
            key = re.sub(r"\d+", "N", i)
            issue_count[sh.family][(kind, key)] += 1
            if kind == "error":
                errors += 1
            if args.verbose:
                print("%s %s: %s" % ("." if kind == "note" else "!", sh.name, i))
    nd = never_declared(tables, shaders)
    for line in nd:
        if line.startswith("note "):
            print(".", line[5:])
        else:
            print("!", line)
            errors += 1

    print("%-16s %7s  %-22s %-22s %-22s %-18s %-20s %s" % ("family", "shaders", "static reads named",
          "of which b0-b2 etc.", "(with a field name)", "dynamic named", "expr named", "registers named b/t/s/u"))
    for fam in fams:
        s = total[fam]

        def pct(a, b):
            return "%d/%d = %.1f%%" % (s[a], s[b], 100.0 * s[a] / s[b]) if s[b] else "-"
        regs = " ".join("%s %d/%d" % (k, s["decl_named_" + k], s["decl_" + k]) for k in "btsu" if s["decl_" + k])
        print("%-16s %7d  %-22s %-22s %-22s %-18s %-20s %s" % (fam, s["shaders"], pct("static_named", "static"),
              pct("own_named", "own"), pct("static_field", "static"), pct("dynamic_named", "dynamic"),
              pct("static_expr_named", "static_expr"), regs))
    for fam in fams:
        if issue_count[fam]:
            print("\n%s issues (shader count, with numbers replaced by N):" % fam)
            for (kind, key), n in sorted(issue_count[fam].items(), key=lambda x: (x[0][0], -x[1])):
                print("  %5d  %s %s" % (n, "note:" if kind == "note" else "ERROR:", key.replace("note ", "")))
    if args.unnamed or args.verbose:
        for fam in fams:
            print("\n%s reads without a name (stage, register, row, component: count):" % fam)
            for k, n in sorted(unnamed_all[fam].items(), key=lambda x: str(x[0])):
                print("  %s %s row %s %s: %d" % (k[0], k[1], k[2], k[3], n))
    print("\n%d error(s)" % errors)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
