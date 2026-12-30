"""plan <Data folder> <scan file> <out: f4rhi_pso_plan.bin> [--package f4rhi_shaders.bin] [--rt]

The pipeline list of the first launch. Layer 1: the fixed sets of the render code (image space, sky, particles, blood,
distant trees, water, deferred lights and composite, the depth pre-pass, compute). Layer 2: every draw of the scan
file (scan.py) through the engine's own rules: technique number per pass (BSLightingShaderProperty::GetRenderPasses
0x1427cd790 and its shadow / depth / forward siblings, BSEffectShaderProperty 0x1427cb800 / 0x1427cae10), shaders by the
reducers (reducers.py), vertex layout by 0x141d15e90, and the states each shader class sets (states.py). Where the
engine leaves a state as the draw before left it, or a switch is closed until run time (fade, first person, merged /
instanced / combined geometry, head morphs, effect shaders on actors), every plausible variant is listed.

The output names shaders by the FNV-1a hash of their ORIGINAL bytecode (the layer's ShaderCore::key); the DLL puts the
bytecode in that the pipeline will really use (replacement or original) and so arrives at the cache's key
(rhi/native/n11_plan.h). --package is only for the statistics and for `compare`."""
import struct
import sys
import time
from collections import Counter

from . import cachefile as cf
from . import shaderpkg
from . import states as st
from . import seen
from .pairs import pairs_of
from .reducers import shaders_for

MAGIC = b"F4PSOPL1"
L1, L2, L2V = 1, 2, 3     # layer 1 fixed sets; layer 2 from the data; layer 2 closed switches and engine-built variants
LAYER_NAMES = {1: "fixed sets", 2: "data scan", 3: "data scan, closed switches"}


def blend_mode(alpha, faded=False):
    """BSShader::GetAlphaBlendMode 0x142890db0."""
    blending = alpha is not None and alpha & 1
    if not blending and not faded:
        return 0
    if not blending:
        return 1
    pair = ((alpha >> 1) & 15, (alpha >> 5) & 15)
    if pair == (6, 7): return 1
    if pair in ((6, 0), (6, 1), (0, 0), (6, 9)): return 2
    if pair in ((1, 2), (4, 1)): return 3
    if pair == (0, 7): return 4
    return 0


class Plan:
    def __init__(self, pkg):
        self.pkg = pkg
        self.entries = {}        # (five fnv, state bytes) -> layer
        self.used = set()        # those recorded play has used: first in the order
        self.missing = Counter() # (family, stage) technique numbers the package has no shader for
        self.real = {}
        self.layouts = {}
        self.needs = {}

    def has_inputs(self, v):
        r = self.real.get(v.fnv)
        if r is None:
            r = self.real[v.fnv] = any(i[5] == 0 and not i[0].upper().startswith("SV_") for i in self.pkg.inputs(v))
        return r

    def layout(self, v, desc):
        if desc is None or not self.has_inputs(v):
            return ()
        key = desc & v.desc
        r = self.layouts.get(key)
        if r is None:
            r = self.layouts[key] = st.layout(key)
        # a layout that lacks an input of the shader cannot be a pipeline (and the engine does not draw such a shape)
        need = self.needs.get(v.fnv)
        if need is None:
            need = self.needs[v.fnv] = {(i[0].upper(), i[1]) for i in self.pkg.inputs(v) if i[5] == 0 and not i[0].upper().startswith("SV_")}
        if not need <= {(e[0], e[1]) for e in r}:
            return None
        return r

    def emit(self, layer, sh, descs, targets, blends, rasters, depths, topology=3):
        """sh: (vs, ps, hs, ds) shader objects (ps..ds may be None). Lists are crossed. depths: argument tuples of
        states.depth (mode, stencil, ex). rasters: (cull, bias). blends: (mode, write)."""
        v = sh[0]
        if v is None:
            return 0
        fn = tuple(s.fnv if s is not None else 0 for s in sh) + (0,)
        n = 0
        for lay in {self.layout(v, d) for d in descs} - {None}:
            for rt, ds in targets:
                for b in blends:
                    a2c, ind, rts = st.blend(*b)
                    for r in rasters:
                        for z in depths:
                            d = {"layout": lay, "shaders": [(0, 0)] * 5, "sample_mask": 0xFFFFFFFF, "strip": 0, "topology": 4 if sh[2] is not None else topology,
                                 "targets": len(rt), "dsv": ds, "samples": 1, "quality": 0, "rtv": tuple(rt) + (0,) * (8 - len(rt)),
                                 "a2c": a2c, "independent": ind, "blend": rts, "raster": st.raster(*r),
                                 "depth": st.depth(*z, has_dsv=ds != 0, has_stencil=ds == st.D24S8)}
                            key = (fn, cf.pack_desc(d))
                            was = self.entries.get(key)
                            if was is None or layer < was:
                                self.entries[key] = layer
                                n += was is None
        return n

    def tech(self, family, technique, also=()):
        """The shader sets of a technique number; `also`: masks to try cleared as well when the engine may drop them."""
        out = []
        for t in (technique,) + tuple(technique & ~m for m in also):
            s = shaders_for(self.pkg, family, t)
            if s is None or s[0] is None:
                self.missing[(family, "vs")] += 1
                continue
            if s not in out:
                out.append(s)
        return out


# ---------------------------------------------------------------------------------------------------------------------
# layer 2
def bits(flags, *n):
    return [(flags >> i) & 1 for i in n]


def lighting(plan, rec, all_descs):
    kind, desc, flags, alpha, skin, bted = rec["kind"], rec["desc"], rec["flags"], rec["alpha"], rec["skin"], rec["bted"]
    b = lambda n: (flags >> n) & 1
    blending = alpha is not None and alpha & 1
    test = alpha is not None and alpha & 0x200
    decal = b(26) or b(27)
    culls = (0, 1)        # two-sided or not is the flag's, but half the recorded one-sided draws ran without culling: both
    cull = 1
    static = not skin and not b(1)
    # geometry classes: (layer, DFPrepass bits, Utility bits, Effect bit, descriptor)
    classes = [(L2, 0, 0, 0, desc)]
    if static:
        classes += [(L2V, 0x18000000, 0xa00000, 0x20000000, desc), (L2V, 0x10000140, 0x200040 | (0x80 if b(57) else 0), 0, desc),
                    (L2V, 0x8000000, 0x800000, 0, st.instanced_desc(desc)), (L2V, 0x80, 0x800000, 0, st.instanced_desc(desc)),
                    (L2V, 0x180, 0x800080, 0, st.instanced_desc(desc)), (L2V, 0x20000000, 0x100, 0, desc), (L2V, 0x800000, 0, 0, desc)]
        if b(37):
            classes += [(L2V, 0x480, 0x4800000, 0, st.instanced_desc(desc)), (L2V, 0x580, 0x4800080, 0, st.instanced_desc(desc)), (L2V, 0x800400, 0x40000000, 0, desc)]
    else:
        classes += [(L2V, 0, 0, 0, st.dynamic_desc(desc)), (L2V, 0, 0, 0, st.dynamic_desc(desc, True))]
    for layer, cls_pre, cls_util, _cls_fx, d in classes:
        # ---- refraction instead of the G-buffer
        if b(2) or b(15):
            t = (2 if b(12) else 0x1a) | b(37) | b(1) << 2 | 0x200 | (0x400 if b(16) else 0) | (0x800 if b(13) else 0) | (cls_util if cls_util == 0xa00000 else 0)
            for sh in plan.tech("Utility", t):
                plan.emit(layer, sh, [d], [st.FORWARD], [(0, 1), (0, 2)], [(c, 0) for c in culls], [(1, 0, 0), (3, 0, 0)])
            continue
        # ---- the G-buffer (DFPrepass)
        if not blending or decal:
            t = 0x2002 if b(12) else 0x1a
            t |= b(1) << 2 | b(37) | b(14) << 5 | b(46) << 25 | b(33) << 9
            if b(1) and bted: t |= 0x40000000
            if b(61): t |= 0x400
            if test: t |= 0x100
            if b(38): t |= 0x4000
            if b(55): t |= 0x10000
            if b(60): t |= 0x800000
            if b(28): t |= 0x1000
            if b(10) and d & ((1 << 52) | (1 << 62)): t |= 0x80000040
            if b(18): t |= 0x20000
            if b(21): t |= 0x40000
            if b(54): t |= 0x10800
            if b(4) and not b(10) and not b(21): t |= 0x4000000
            t |= cls_pre
            variants = [(layer, t)]
            if cls_pre in (0, 0x18000000, 0x10000140):
                variants.append((L2V, t | 0x1000000))                      # fade below 1, mesh LOD fade, an effect shader's mask
                if b(34) or b(33): variants.append((L2V, t | 0x20000000))  # clip volume
            if not static and d == desc:
                variants += [(L2V, t | 0x280040), (L2V, t | 0x400040)]     # dismemberment, its cuffs (drawn with eye data appended)
            pair = ((alpha >> 1) & 15, (alpha >> 5) & 15) if alpha is not None else (6, 7)
            one_blend = alpha is not None and 0 in pair
            for lay, tv in variants:
                ex = True                                                  # the character light mask is also set at run time
                dd = [d, st.eye_desc(d)] if tv & 0x680000 else [d]
                if decal:
                    m = blend_mode(alpha, False)
                    blends = {(0, 2), (m, 1), (m, 2), (1, 1), (1, 2), (6, 1)}   # 6: blood on it (set at run time as well)
                    techs = [tv, tv | 0x8000]
                    for tt in techs:
                        for sh in plan.tech("DFPrepass", tt):
                            plan.emit(lay, sh, dd, [st.GBUFFER, st.GBUFFER2], sorted(blends), [(c, 1) for c in culls], [(1, 1, 0), (0, 0, 13)])
                else:
                    for sh in plan.tech("DFPrepass", tv):
                        plan.emit(lay, sh, dd, [st.GBUFFER, st.GBUFFER2], [(0, 2)], [(c, 0) for c in culls],
                                  [(3, 1, 0), (1, 1, 0)] + ([(0, 0, 12), (0, 0, 13)] if ex else []))
        # ---- shadow maps and depth (Utility)
        if not blending and not decal:
            base = (2 if b(12) else 0x1a) | b(1) << 2 | b(37) | b(14) << 5 | b(17) << 6
            if b(61): base |= 0x40000000 if b(60) else 0x4000000
            base |= cls_util
            for mode in (0x2000, 0x4000, 0xc000, 0x14000):
                t = base | mode | (0x80 if test else 0)
                for tv in [t] + ([t | 0x100] if b(34) else []):
                    for sh in plan.tech("Utility", tv, (0x18,)):
                        keep_ps = (tv & 0x10000080) or (tv & 0x10000)
                        shs = [sh] if keep_ps else [(sh[0], None, None, None)]
                        for s in shs:
                            plan.emit(layer, s, [d], [st.SHADOW, st.SHADOW_R8, ((), st.D24S8)], [(0, 0)], [(c, 8) for c in culls], [(3, 0, 0), (5, 0, 0)])
            # depth pass, VATS mask, first-person depth, local map
            dp = (0x2002 if b(12) else 0x201a) | b(1) << 2 | b(37) | (0x80 if test else 0) | (0x20 if (b(14) or b(46)) else 0) | b(17) << 6 | (0x8000000 if b(34) else 0)
            vats = ((0x1000002 if b(12) else 0x100001a) | 8) | b(1) << 2 | b(37) | (0x80 if test else 0) | b(17) << 6
            first = 2 | b(37) | b(1) << 2 | (0 if b(12) else 0x18) | 0x1000 | (cls_util if cls_util == 0xa00000 else 0)
            for t, targets, blends, depths in ((dp, [st.FORWARD, ((), st.D24S8)], [(0, 0), (0, 1)], [(3, 0, 0)]),
                                               (vats, [st.FORWARD, st.UI], [(0, 1), (0, 2)], [(3, 0, 0), (1, 0, 0)]),
                                               (first, [st.GBUFFER, ((), st.D24S8)], [(0, 0), (0, 1)], [(3, 0, 0), (0, 1, 0)])):
                for sh in plan.tech("Utility", t, (0x18,)):
                    plan.emit(L2V, sh, [d], targets, blends, [(c, 0) for c in culls], depths)
            for sh in plan.tech("Utility", 0x1202 | b(37) | b(1) << 2):    # the stencil above water
                plan.emit(L2V, sh, [d], [st.FORWARD], [(0, 0)], [(c, 0) for c in culls], [(0, 1, 0)])
        # ---- forward (Lighting): blended objects, and anything shown in a 3D interface
        fid = b(37) | b(1) << 1 | b(12) << 2 | b(23) << 3 | b(53) << 4 | b(60) << 5 | b(55) << 7 | (0x40 if (b(4) and not b(10) and not b(21)) else 0)
        kindn = 0
        for n, k in ((7, 1), (38, 2), (10, 4), (21, 5), (18, 6), (14, 8), (46, 19), (33, 18), (34, 13), (56, 11), (61, 12), (23, 14), (17, 16)):
            if b(n): kindn = k
        m = blend_mode(alpha)
        for t in {(kindn << 8) | fid, fid}:
            for sh in plan.tech("Lighting", t):
                depths = [(3, 0, 0)] + ([(1, 0, 0)] if (blending or not b(32)) else []) + ([(0, 0, 0)] if not b(31) else [])
                plan.emit(layer if blending else L2V, sh, [d], [st.UI, st.FORWARD], sorted({(m, 2), (0, 2)} | ({(1, 2)} if not m else set())), [(c, 0) for c in culls], depths)


def effect(plan, rec):
    kind, desc, flags, alpha, tex = rec["kind"], rec["desc"], rec["flags"], rec["alpha"], rec["tex"]
    b = lambda n: (flags >> n) & 1
    particles = kind in ("particles", "strip")
    t = b(37) | b(1) << 1 | (4 if tex & 1 else 0)
    if not particles:
        t |= b(6) << 4 | b(8) << 21
    else:
        t |= 0x100 if kind == "strip" else 0x80
    if alpha is not None:
        src, dst = (alpha >> 1) & 15, (alpha >> 5) & 15
        if dst == 0: t |= 0x20
        if src == 4 and dst == 7: t |= 0x10000
        elif dst == 2 or src == 4: t |= 0x40
    t |= b(62) << 10 | b(23) << 11 | b(30) << 12
    gray = (0x2000 if b(4) else 0) | (0x4000 if b(5) else 0)
    if tex & 2: t |= gray
    t |= b(45) << 18 | b(7) << 19
    if (b(60) and not b(61)) or b(55): t |= 0x100000
    if particles and kind != "strip" and tex & 8 and tex & 4: t |= 0x400000
    if b(6) or b(8) or b(23) or b(7): t |= 0x800000
    t |= b(17) << 26 | b(11) << 27
    decal = b(26) or b(27)
    if decal: t |= 0x10000000
    culls = (0, 1)
    cull = 1
    static = not rec["skin"] and not b(1)
    descs = [(L2, desc, 0)]
    if particles:
        descs += [(L2, d, 0) for d in st.PARTICLE_DESCS]
    elif static:
        descs += [(L2V, desc, 0x20000000)]
    else:
        descs += [(L2V, st.dynamic_desc(desc), 0), (L2V, st.dynamic_desc(desc, True), 0)]
    variants = [(L2, t)]
    if t & 0x1000: variants.append((L2V, t & ~0x1000))                    # first person: no soft particles
    if gray and not tex & 2: variants.append((L2V, t | gray))             # the palette texture given at run time
    if particles: variants += [(L2V, t | 0x2000), (L2V, t | 0x4000), (L2V, t | 0x6000)]
    if particles:
        variants += [(L2V, t | 8), (L2V, (t | 0x1000000) & ~0x800000), (L2V, (t | 0x2000000) & ~0x800000)]
    m = blend_mode(alpha)
    blends = {(m, 1)} | ({(1, 1)} if not m else set())
    biases = [0] + ([1] if decal or True else []) + ([4] if b(45) else [])
    depths = [(1, 0, 0), (3, 0, 0)] + ([(0, 0, 0)] if not b(31) else [])
    targets = [st.FORWARD] + ([st.GBUFFER, st.GBUFFER2] if decal else [])
    ui = [st.UI, st.UI_FLAT, ((st.SRGB8,), 0)]
    for lay0, d, cls in descs:
        for lay1, tv in variants:
            lay = max(lay0, lay1)
            for sh in plan.tech("Effect", tv | cls):
                plan.emit(lay, sh, [d], targets, sorted(blends), [(c, x) for c in culls for x in biases], depths)
                plan.emit(L2V, sh, [d], ui, sorted(blends | {(0, 2)}), [(c, 0) for c in culls], [(3, 0, 0), (1, 0, 0), (0, 0, 0)])
                if not decal:   # as a decal laid at run time
                    plan.emit(L2V, sh, [d], [st.GBUFFER], sorted(blends | {(1, 1), (2, 1), (3, 1)}), [(c, 1) for c in culls], [(1, 0, 0)])
            for sh in plan.tech("Effect", tv | cls | 0x40000000):       # premultiplied alpha (a global of the renderer)
                plan.emit(L2V, sh, [d], targets, [(4, 2)], [(c, x) for c in culls for x in biases], depths)
            if tv & 0x3000000:
                for sh in plan.tech("Effect", tv | cls):
                    plan.emit(L2V, sh, [d], targets, [(2, 1)], [(0, 0)], depths)
    # refraction: the Utility shader alone
    if b(15):
        u = (0x1e if b(1) else 0x1a) | 0x200 | (0x400 if b(16) else 0) | (0x800 if b(13) else 0)
        for sh in plan.tech("Utility", u) + (plan.tech("Utility", u | 0xa00000) if static else []):
            plan.emit(L2, sh, [desc], [st.FORWARD], [(0, 1), (0, 2)], [(c, 0) for c in culls], [(1, 0, 0), (3, 0, 0)])


def membranes(plan, records):
    """An effect shader applied to an actor or an object (TESEffectShader): an Effect pass on top of a lit shape.
    The effect's fields are the plugin's: every combination the package has shaders for."""
    seen = set()
    for rec in records:
        if rec["prop"] != "L":
            continue
        f = rec["flags"]
        sig = (rec["desc"], (f >> 37) & 1, (f >> 1) & 1, (f >> 12) & 1)
        if sig in seen:
            continue
        seen.add(sig)
        base = 0x204 | sig[1] | sig[2] << 1 | (0 if sig[3] else 0x800000)
        extra = (0x2000, 0x4000, 0x8000, 0x800, 0x20000, 0x400, 0x20)
        descs = [rec["desc"]] + ([st.dynamic_desc(rec["desc"])] if sig[2] else [])
        for mask in range(128):
            t = base
            for i, e in enumerate(extra):
                if mask >> i & 1: t |= e
            s = shaders_for(plan.pkg, "Effect", t)
            if s and s[0] is not None and s[1] is not None:
                plan.emit(L2V, s, descs, [st.FORWARD], [(1, 1), (2, 1), (3, 1), (4, 1)], [(1, 1)], [(1, 0, 0)])


# ---------------------------------------------------------------------------------------------------------------------
# layer 1
def fixed(plan, all_descs):
    pkg = plan.pkg
    mesh = sorted(all_descs) + list(st.FIXED_DESCS)
    both = [(0, 0), (1, 0)]
    quad = st.FIXED_DESCS[:4] + st.FIXED_DESCS[10:12]
    # image space: each effect is vertex shader 0 and pixel shader 0 of its own block
    single = [((f,), 0) for f in (st.HDR, st.RGBA8, st.RGBA16F, st.R10, st.SRGB8, st.RG16, st.RG16F, st.R32F, st.R8, 11)]
    multi = [((st.RGBA8, st.RGBA8), 0), ((st.RGBA8, st.HDR), 0), ((st.HDR, st.HDR), 0)]
    with_depth = [((f,), st.D24S8) for f in (st.HDR, st.RGBA8, st.RG16, st.SRGB8)] + [((st.RG16F, st.R32F), st.D24S8)]
    for name, fam in pkg.families.items():
        if fam["group"] != "ImageSpace":
            continue
        for v, p, h, d, t in pairs_of(pkg, name):
            sh = (v, p, None, None)
            plan.emit(L1, sh, quad, single + multi, [(0, 2)], both, [(0, 0, 0)])
            plan.emit(L1, sh, quad, with_depth, [(0, 2)], both, [(0, 0, 0), (0, 12, 0), (0, 30, 0), (2, 0, 0)])
            plan.emit(L1, sh, quad, [st.FORWARD, ((st.HDR,), 0)], [(5, 2)], both, [(0, 0, 0)])
            plan.emit(L1, sh, quad, [((st.RGBA8,), st.D24S8)], [(0, 2)], both, [(3, 0, 0), (0, 1, 0)])
            plan.emit(L1, sh, quad, [((st.HDR,), 0), ((st.RGBA8,), 0)], [(1, 2)], both, [(0, 0, 0)])
            plan.emit(L1, sh, quad, [((st.RGBA8,), st.D24S8)], [(1, 2), (0, 1)], both, [(0, 0, 0), (0, 30, 0)])
            if "LensFlareVisibility" in name:
                plan.emit(L1, sh, quad, [((st.RGBA8,), 0)], [(0, 5), (0, 6), (0, 7), (0, 8)], both, [(0, 0, 0)])
    # the renderer's own shaders: the depth pre-pass (colour writes off) into the G-buffer set
    own = [f for n, f in pkg.families.items() if f["group"] == "RendererOwn"]
    vss = [s for f in own for s in f["vs"].values()]
    pss = [None] + [s for f in own for s in f["ps"].values()]
    for v in vss:
        for p in pss:
            plan.emit(L1, (v, p, None, None), mesh + [None], [st.GBUFFER, st.GBUFFER2], [(0, 0)], [(c, x) for c in (0, 1) for x in (0, 1)], [(3, 0, 0)])
    # sky
    sky_rules = {0: ([(0, 0)], [0], [1]), 1: ([(0, 1), (2, 1)], [0], [1]), 2: ([(0, 0)], [5, 0], [3]), 3: ([(2, 1)], [0], [1]),
                 4: ([(1, 1), (2, 1)], [4, 0], [1]), 5: ([(1, 1), (2, 1)], [4, 0], [1]), 6: ([(1, 1), (2, 1)], [4, 0], [1]), 7: ([(1, 1), (2, 1)], [4, 0], [1]),
                 8: ([(2, 1), (2, 0)], [0], [0, 1])}
    for v, p, h, d, t in pairs_of(pkg, "Sky"):
        blends, biases, zs = sky_rules.get(t, ([(0, 1)], [0], [1]))
        blends = sorted(set(blends) | {(m, 0) for m, w in blends} | {(2, 1), (2, 0), (0, 0)})
        plan.emit(L1, (v, p, None, None), mesh, [st.SKY, st.FORWARD], blends, [(c, x) for c in (0, 1) for x in biases], [(z, 0, 0) for z in zs])
    # precipitation: the effect shader on a mesh the engine builds (position, uv, a second uv)
    rain = (1 << 44) | (1 << 45) | (2 << 8) | (1 << 46) | (3 << 12)
    for v, p, h, d, t in pairs_of(pkg, "Effect"):
        if t & 0x3000000:
            plan.emit(L1, (v, p, None, None), [rain], [st.FORWARD], [(2, 1)], both, [(1, 0, 0), (3, 0, 0)])
    # particles, blood, distant trees, face customization
    for v, p, h, d, t in pairs_of(pkg, "Particle"):
        plan.emit(L1, (v, p, None, None), list(st.PARTICLE_DESCS) + mesh, [st.FORWARD], [(0, 1), (1, 1), (2, 1)], both, [(1, 0, 0), (3, 0, 0), (1, 38, 0), (3, 38, 0)])
    for v, p, h, d, t in pairs_of(pkg, "BloodSplatter"):
        plan.emit(L1, (v, p, None, None), mesh, [st.UI_FLAT, st.UI, st.FORWARD, ((st.HDR,), 0)], [(3, 1), (5, 1)] if True else [], both, [(0, 0, 0)])
    for v, p, h, d, t in pairs_of(pkg, "DistantTree"):
        inst = mesh + [st.instanced_desc(x) for x in all_descs]
        if t == 0:
            plan.emit(L1, (v, p, None, None), inst, [st.GBUFFER, st.GBUFFER2], [(0, 2)], both, [(3, 1, 0), (1, 1, 0)])
        else:
            for s in ((v, p, None, None), (v, None, None, None)):
                plan.emit(L1, s, inst, [st.SHADOW, st.SHADOW_R8], [(0, 0)], [(0, 8), (1, 8)], [(3, 0, 0), (5, 0, 0)])
    for v, p, h, d, t in pairs_of(pkg, "FaceCustomization"):
        plan.emit(L1, (v, p, None, None), st.FIXED_DESCS, [((st.RGBA8,), 0), ((st.RGBA8,) * 3, 0), ((st.SRGB8,), 0), ((st.HDR,), 0)], [(0, 2), (1, 2), (1, 1), (0, 1)], both, [(0, 0, 0), (3, 0, 0)])
    # water
    for v, p, h, d, t in pairs_of(pkg, "Water"):
        mode = (t >> 13) & 15
        blend = 2 if 1 <= mode <= 7 else 1 if mode == 12 else 0
        sh = (v, p, None, None)
        if mode == 10:
            plan.emit(L1, sh, quad, [st.UI], [(0, 9)], [(0, 0)], [(0, s, 0) for s in range(31, 38)])
        elif mode == 9:
            plan.emit(L1, sh, quad, [st.UI], [(0, 9)], [(0, 0)], [(1, s, 0) for s in [0] + list(range(2, 10))])
        else:
            stencils = [0, 1, 29] + list(range(22, 29)) + (list(range(13, 21)) if t & 0x40 else [])
            plan.emit(L1, sh, quad, [st.FORWARD], [(blend, 1)], [(0, 0)], [(z, s, 0) for z in (1, 3) for s in stencils])
            if t & 0x200:
                plan.emit(L1, sh, quad, [((st.RG16F, st.R32F), st.D24S8)], [(0, 2)], [(0, 0)], [(1, 1, 0), (3, 1, 0)])
        plan.emit(L1, (v, None, None, None), quad, [((), st.D24S8), st.SHADOW_R8, st.SHADOW], [(0, 1), (0, 0)], [(0, 0)], [(3, 0, 0)])
    # deferred lights: volumes and full-screen passes into the light buffers
    for v, p, h, d, t in pairs_of(pkg, "DFLight"):
        sh = (v, p, None, None)
        steps = [(0, 0, 2), (0, 0, 4), (0, 0, 5), (0, 0, 6), (5, 0, 0)]
        plan.emit(L1, sh, [1 << 44], [st.LIGHTS], [(0, 0)], [(0, 0)], [(0, 0, 1), (0, 0, 3)])
        plan.emit(L1, sh, [1 << 44], [st.LIGHTS], [(5, 2), (5, 1)], [(2, 0), (1, 0), (0, 0)], steps)
        plan.emit(L1, sh, [1 << 44], [st.LIGHTS], [(5, 0), (3, 2)], [(2, 0)], steps)
    # deferred composite and deferred decals
    for v, p, h, d, t in pairs_of(pkg, "DFComposite"):
        sh = (v, p, None, None)
        plan.emit(L1, sh, quad, [st.FORWARD], [(0, 1), (1, 1)], both, [(6, 0, 0), (1, 0, 0)])
        if t & 0x1000:
            plan.emit(L1, sh, quad, [st.GBUFFER, st.GBUFFER2], [(1, 1), (0, 1)], [(1, 0), (2, 0), (0, 0)], [(1, 21, 0), (5, 21, 0)])


def compute(plan):
    n = 0
    for s in plan.pkg.shaders:
        if s.stage == "cs":
            key = ((s.fnv, 0, 0, 0, 0), b"compute")
            if key not in plan.entries:
                plan.entries[key] = L1
                n += 1
    return n


def read_scan(path):
    records, head = [], ""
    with open(path, encoding="utf-8") as f:
        for line in f:
            if line.startswith("#"):
                head = head or line
                continue
            p = line.rstrip("\n").split("\t")
            records.append({"kind": p[0], "desc": int(p[1], 16), "prop": p[2], "flags": int(p[3], 16), "alpha": None if int(p[4]) < 0 else int(p[4]),
                            "tex": int(p[5]), "bted": p[6] == "1", "skin": p[7] == "1", "state": int(p[8]), "count": int(p[9])})
    fp = int(head.split("fingerprint ")[1].split()[0], 16) if "fingerprint " in head else 0
    return records, fp


def build(pkg, records):
    plan = Plan(pkg)
    all_descs = {r["desc"] for r in records} | {st.LAND_DESC}
    fixed(plan, all_descs)
    compute(plan)
    land = {"kind": "tri", "desc": st.LAND_DESC, "prop": "L", "alpha": None, "tex": 0, "bted": False, "skin": False}
    extra = [dict(land, flags=f) for f in ((1 << 14) | (1 << 37) | (1 << 31) | (1 << 32), (1 << 14) | (1 << 46) | (1 << 37) | (1 << 31) | (1 << 32))]
    for rec in records + extra:
        if rec["prop"] == "L":
            lighting(plan, rec, all_descs)
        elif rec["prop"] == "E":
            effect(plan, rec)
    membranes(plan, records)
    for entry in seen.read():        # what recorded play has used, foreseen or not (seen.tsv)
        plan.entries[entry] = L1
        plan.used.add(entry)
    return plan


def in_order(entries, used=()):
    """The entries in the order they are worth compiling in: what recorded play has used, then one for every set of shaders and input layout (that is
    where the driver's time goes: 14 to 28 ms for shaders it has not seen, about 1 ms for another state of them), then the
    rest; in both parts what the game's data asks for before the variants. A wait that is cut short has done the most.
    Sorted, so that the same game always gives the same file."""
    first, rest, seen = [], [], set()
    for item in sorted(entries.items(), key=lambda e: (e[1], e[0])):
        (fn, state), _layer = item
        kind = (fn, b"" if state == b"compute" else bytes(state[cf.STORED:]))
        (rest if kind in seen else first).append(item)
        seen.add(kind)
    order = first + rest
    return [e for e in order if e[0] in used] + [e for e in order if e[0] not in used]


def write(plan, path, fingerprint):
    body = bytearray()
    for (fn, state), layer in in_order(plan.entries, plan.used):
        if state == b"compute":
            d = bytearray(cf.STORED)
            struct.pack_into("<II", d, 0, 1, 0)
        else:
            d = bytearray(state)
        for i in range(5):
            struct.pack_into("<QQ", d, 8 + 16 * i, fn[i], 0)
        body += struct.pack("<II", len(d), layer) + d
    head = MAGIC + struct.pack("<IIQQ", 1, len(plan.entries), fingerprint, cf.fnv(bytes(body[:1 << 16])) ^ len(body))
    with open(path, "wb") as f:
        f.write(head)
        f.write(body)
    return len(head) + len(body)


def main(argv):
    if len(argv) < 4:
        print(__doc__)
        return 2
    t0 = time.time()
    pkg = shaderpkg.Package(shaderpkg.load_fxp(argv[1]))
    records, fp = read_scan(argv[2])
    plan = build(pkg, records)
    size = write(plan, argv[3], fp)
    layers = Counter(plan.entries.values())
    sets = {k[0] for k in plan.entries}
    print("%d pipelines planned (%s); %d sets of shaders; %.1f MB written to %s; %.0f s" % (
        len(plan.entries), ", ".join("%s %d" % (LAYER_NAMES[k], layers[k]) for k in sorted(layers)), len(sets), size / 1048576.0, argv[3], time.time() - t0))
    fam = Counter()
    by_fnv = {s.fnv: s for s in pkg.shaders}
    for (fn, state), layer in plan.entries.items():
        s = by_fnv.get(fn[0])
        fam[("the game's program" if s is None else s.family if s.group != "ImageSpace" else "image space", layer)] += 1
    for (name, layer), n in sorted(fam.items(), key=lambda x: -x[1]):
        print("  %7d  %-26s %s" % (n, name, LAYER_NAMES[layer]))
    return 0
