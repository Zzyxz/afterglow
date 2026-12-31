// Distant-LOD stand-in shapes as shadow casters (F4RHI_LODCASTERS=1 objects, =2 objects and terrain; needs F4RHI_CASTERS=1)
// and the LOD switch distances (F4RHI_LODDIST, F4RHI_LODDIST_TERRAIN; export F4RHI_LodDistances). Part of f4rhi.cpp:
// included there after sun/lodcensus.inl; RayViewBuild calls LodCasters once a frame, before the registrations are applied.
// Nothing here has been run in the game (BASELINE_CHECKS.md, R: the 2026-12-25 note on distant LOD).
//
// WHAT IS PUT IN. The game stands a BGSDistantObjectBlock in for the cells that are not loaded: a few large static shapes
// (shader flag 34; terrain LOD: flag 33). The scene refused them (SceneGeometry, the caster feed), so nothing past the
// loaded cells cast a traced shadow. With the switch on, each such shape that is attached, shown and within
// F4RHI_LODCASTERS_RANGE units (24,000; measured from the camera to the nearest point of its world bound) gets one
// bottom-level structure of its own, built once through the scene's ordinary queue (scene.pending: F4RHI_BLASRATE,
// F4RHI_BLASMS and the structure pool apply as to any mesh), and one instance.
//
// A STAND-IN AND THE MODEL IT STANDS FOR ARE NEVER BOTH IN THE SCENE, by exclusion, not by a bias: a block's shape also
// holds the triangles of the cells that ARE loaded, cut into segments by cell (BSSubIndexTriShape, BSGeometrySegmentData),
// and BGSTerrainNode::UpdateBlockVisibility (0x1407c65a0) turns a cell's segment off when the cell attaches. The structure
// is built from the index ranges of the segments that are ON only, i.e. from what the game draws. When the set changes
// (the camera crosses a cell border) the shape's structure is built again from the new set; until the new one exists the
// old one stays in use, so for those few frames the triangles of a just-attached cell and the cell's real statics are
// both there (the game itself cross-fades the two then). A shape whose segment table this reading does not understand is
// left out, never taken whole. A shape with no table is drawn whole by the game and is taken whole.
//
// WHO MEETS THEM. The instances carry the mask rtp::MASK_LOD alone: shadow rays (rt_common.hlsli Visibility /
// VisibilityT: the sun's, and the sun term of the indirect light and of reflections) include it; closest-hit rays
// (indirect light, reflections) do not, so nothing ever shades a stand-in. The older debug shaders (raytest, ao,
// lightmask, godrays) trace with their own masks: those that use 0xff meet them too.
//
// HOW IT STAYS. A registration (SceneTouch) every third frame per shape, after a look that it is still alive (the geometry
// life guard), attached, shown, in range and drawn with the same segments. Stop registering and the scene's own rule
// lets the instance go four frames later; the unused structure is swept after 600 frames like any other.
//
// BOUNDS. F4RHI_LODCASTERS_MAXTRIS (1,500,000) triangles in all: a shape that would pass it waits (nearest are not
// preferred: first come). At most two meshes are copied a frame. Memory: a structure takes what the driver asks for an
// uncompacted fast-trace build, 60 to 100 bytes a triangle by the scene's other meshes, so about 90 to 150 MB at the
// bound; the 600-frame line gives the real figure (the sum of the structures' sizes).

struct LodCasterRec {
    const void* geometry; UINT64 born;            // the feed's entry it was found as (its frame of birth tells a new object at the address)
    MeshKey key = {}, next = {}; bool have = false, waiting = false; UINT64 sig = 0, nextSig = 0, askedAt = 0;   // key: the structure in use; next: one asked for and not built yet
    UINT tris = 0, nextTris = 0; unsigned char state = 0;   // state: 0 not looked at, 1 in the scene, 2 hidden or detached, 3 out of range, 4 no mesh data yet, 5 segment table not understood, 6 over the triangle bound, 7 not a shape we take, 8 nothing drawn, 9 refused by the scene
    bool terrain = false, listed = false, cut = false; float alphaRef = 0;   // cut: an alpha-tested shape (tree and fence cards); alphaRef: its threshold when it is in the scene cut out (F4RHI_LODCASTERS_TREES=1)   // listed: registered at its last turn
};
struct LodCastersState {
    std::vector<LodCasterRec> recs; std::unordered_map<const void*, UINT> index;
    bool read = false; float range = 24000; UINT64 maxTris = 1500000, frames = 0, builds = 0, rebuilds = 0, touches = 0, dropped = 0; bool byDraws = false; double ms = 0;
    UINT generation = 0; UINT64 cutWhy[5] = {};   // alpha-tested shapes refused since the last line: 0 left out by F4RHI_LODCASTERS_TREES=0, 1 no texture coordinates in the vertex, 2 material or texture not readable, 3 another atlas than the one copied, 4 the copy is not drawn yet
};
static LodCastersState lodc;

// The index ranges the game draws of a shape: (first index, triangles). 0: no table, the whole shape; 1: ranges (possibly
// none); 2: a table this reading does not understand. BSGeometrySegmentData (PDB 1.10.155: size 0x40): segments +0x18,
// draw ranges +0x20, their count +0x28, top-level segments +0x2c, all segments +0x30, bIgnoreSegments +0x3d. A segment is
// 20 bytes (first index, triangles, parent, sub-segments, a byte that is non-zero while it is NOT drawn), a draw range 8.
// byDraws (F4RHI_LODCASTERS_RANGES=draw): the game's own draw ranges in place of the top-level segments that are on.
static int LodDrawRanges(const void* geometry, UINT triangles, bool byDraws, std::vector<std::pair<UINT, UINT>>* out, UINT64* sig)
{
    out->clear(); *sig = 0;
    __try {
        const char* sd = *(const char* const*)(static_cast<const char*>(geometry) + 0x170); if (!sd) return 0;
        // (No VirtualQuery probe of the table here: three of them a call cost 2.1 to 2.8 ms a frame in the game at Faneuil Hall, 2026-12-25. The reads are inside this __try, under the geometry life guard, and every count and range is checked.)
        if (*(const unsigned char*)(sd + 0x3d)) return 0;   // segments ignored: drawn whole
        const char* segs = *(const char* const*)(sd + 0x18); const char* draws = *(const char* const*)(sd + 0x20);
        const UINT nDraws = *(const UINT*)(sd + 0x28), nTop = *(const UINT*)(sd + 0x2c), nAll = *(const UINT*)(sd + 0x30);
        if (!segs || !nAll || nAll > 4096 || nTop > nAll || nDraws > nAll) return 2;
        UINT64 h = 1469598103934665603ull;
        if (byDraws) {
            if (nDraws && !draws) return 2;
            for (UINT i = 0; i < nDraws; ++i) {
                const UINT start = *(const UINT*)(draws + (size_t)i * 8), tris = *(const UINT*)(draws + (size_t)i * 8 + 4);
                if (start % 3 || tris > triangles || start / 3 + tris > triangles) return 2;
                if (tris) { out->push_back({ start, tris }); h = (h ^ start) * 1099511628211ull; h = (h ^ tris) * 1099511628211ull; }
            }
        } else {
            for (UINT i = 0; i < nAll; ++i) {
                const char* s = segs + (size_t)i * 0x14;
                const UINT start = *(const UINT*)s, tris = *(const UINT*)(s + 4), parent = *(const UINT*)(s + 8); const bool off = *(const unsigned char*)(s + 0x10) != 0;
                if (start % 3 || tris > triangles || start / 3 + tris > triangles) return 2;
                if (parent != ~0u) { if (parent >= nAll) return 2; continue; }   // a sub-segment: inside its parent's range
                if (!off && tris) { out->push_back({ start, tris }); h = (h ^ start) * 1099511628211ull; h = (h ^ tris) * 1099511628211ull; }
            }
        }
        *sig = h | 1; return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { LifeFault(); out->clear(); return 2; }
}
// The mesh of the ranges: every vertex, the indices of the ranges alone. 0 copied, else CopyMesh's answers.
static int LodCopy(const GeomRead* r, UINT stride, UINT take, const std::vector<std::pair<UINT, UINT>>& ranges, bool whole, MeshCpu* m)
{
    __try {
        for (UINT i = 0; i < r->vertices; ++i) memcpy(m->positions.data() + (size_t)i * take, r->vdata + (size_t)i * stride, take);
        const unsigned short* s = (const unsigned short*)r->idata; size_t at = 0;
        if (whole) { const UINT n = r->triangles * 3; for (UINT i = 0; i < n; ++i) { const unsigned short v = s[i]; if (v >= r->vertices) return 2; m->indices[at++] = v; } }
        else for (const auto& g : ranges) { const UINT n = g.second * 3; for (UINT i = 0; i < n; ++i) { const unsigned short v = s[g.first + i]; if (v >= r->vertices) return 2; m->indices[at++] = v; } }
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { LifeFault(); return 1; }
}

// The texture coordinates of the same triangles, three a triangle (two halves each), for a cut-out shape.
static bool LodCopyUv(const GeomRead* r, UINT stride, UINT uvOffset, const std::vector<std::pair<UINT, UINT>>& ranges, bool whole, MeshCpu* m)
{
    __try {
        const unsigned short* s = (const unsigned short*)r->idata; size_t at = 0;
        if (whole) { const UINT n = r->triangles * 3; for (UINT i = 0; i < n; ++i) { const unsigned short v = s[i]; if (v >= r->vertices) return false; memcpy(&m->triUv[at++], r->vdata + (size_t)v * stride + uvOffset, 4); } }
        else for (const auto& g : ranges) { const UINT n = g.second * 3; for (UINT i = 0; i < n; ++i) { const unsigned short v = s[g.first + i]; if (v >= r->vertices) return false; memcpy(&m->triUv[at++], r->vdata + (size_t)v * stride + uvOffset, 4); } }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { LifeFault(); return false; }
}
// F4RHI_LODCASTERS_TREES=1: is the copy of this shape's atlas there to cut it out by? Asks for it when it is not (one atlas
// at a time: another world's is taken once no shape has used the old one for 600 frames). 0 yes, else the cutWhy index.
static int LodAlphaAsk(const void* geometry, unsigned char* ref)
{
    CutRead cr = {}; if (!ReadCutout(static_cast<const char*>(geometry), &cr)) return 2;
    *ref = cr.ref ? cr.ref : 128; LodAlpha& a = g_lodAlpha; if (a.failed) return 2;
    if (a.key == cr.key && a.ready.load(std::memory_order_relaxed)) { a.switchedAt = lodc.frames; return 0; }
    if (a.wantKey == cr.key) return 4;
    if (a.wantKey || a.want) return 3;
    if (a.key && a.switchedAt + 600 > lodc.frames) return 3;
    ID3D11ShaderResourceView* srv = FindSrv(cr.gtex); if (!srv) return 2;
    a.ready.store(false, std::memory_order_release); a.key = nullptr; a.want = srv; a.wantKey = cr.key; a.switchedAt = lodc.frames;
    return 4;
}

// Frame thread, in RayViewBuild after CasterFeed and before SceneApplyTouches, with the instance table held.
static void LodCasters()
{
    const int mode = LodCastersMode(); if (!mode) return;
    const int trees = LodTreesMode();   // -1 unset: alpha-tested shapes as before; 0 left out; 1 cut out
    static bool saidOff = false;
    if (!CasterFeedOn() || !scene.on.load(std::memory_order_relaxed)) {
        if (!CasterFeedOn() && !saidOff) { saidOff = true; Log("lod casters: F4RHI_LODCASTERS needs F4RHI_CASTERS=1 (the feed is what finds the LOD shapes): nothing is added"); }
        return;
    }
    const double t0 = NowMs();
    if (!lodc.read) {
        lodc.read = true; char e[32];
        if (GetEnvironmentVariableA("F4RHI_LODCASTERS_RANGE", e, sizeof e)) lodc.range = (float)atof(e); if (!(lodc.range >= 1000 && lodc.range <= 300000)) lodc.range = 24000;
        if (GetEnvironmentVariableA("F4RHI_LODCASTERS_MAXTRIS", e, sizeof e)) lodc.maxTris = _strtoui64(e, nullptr, 10); if (lodc.maxTris < 10000 || lodc.maxTris > 20000000) lodc.maxTris = 1500000;
        lodc.byDraws = EnvIs("F4RHI_LODCASTERS_RANGES", "draw");
        Log("lod casters: on (F4RHI_LODCASTERS=%d: object LOD%s): shapes whose world bound comes within %.0f units, %llu triangles at most, ranges from %s; their instances are met by shadow rays alone (mask 0x%x)",
            mode, mode > 1 ? " and terrain LOD" : "", lodc.range, lodc.maxTris, lodc.byDraws ? "the game's draw ranges" : "the top-level segments that are on", (UINT)rtp::MASK_LOD);
    }
    ++lodc.frames;
    // 1. what the feed has found since
    static std::vector<const void*> found; found.clear();
    AcquireSRWLockExclusive(&g_lodFoundLock); found.swap(g_lodFound); ReleaseSRWLockExclusive(&g_lodFoundLock);
    for (const void* p : found) {
        auto fi = cf.index.find(p); if (fi == cf.index.end()) continue;
        LodCasterRec rec; rec.geometry = p; rec.born = cf.live[fi->second].born;
        auto it = lodc.index.find(p);
        if (it != lodc.index.end()) lodc.recs[it->second] = rec; else { lodc.index[p] = (UINT)lodc.recs.size(); lodc.recs.push_back(rec); }
    }
    // 2. every shape in its turn (a third of them a frame)
    UINT64 trisNow = 0; for (const LodCasterRec& r : lodc.recs) trisNow += r.waiting ? (r.nextTris > r.tris ? r.nextTris : r.tris) : r.have ? r.tris : 0;
    static std::vector<std::pair<UINT, UINT>> ranges; int copies = 0;
    LifeRead life; UINT breath = 0;
    for (size_t k = 0; k < lodc.recs.size();) {
        LodCasterRec& rec = lodc.recs[k];
        // gone, or another object at the address: the record goes (the feed has already taken the instance out)
        auto fi = cf.index.find(rec.geometry);
        if (fi == cf.index.end() || cf.live[fi->second].born != rec.born) {
            g_lodGeoms.erase(rec.geometry); lodc.index.erase(rec.geometry); ++lodc.dropped;
            if (k + 1 != lodc.recs.size()) { lodc.recs[k] = lodc.recs.back(); lodc.index[lodc.recs[k].geometry] = (UINT)k; }
            lodc.recs.pop_back(); continue;
        }
        ++k;
        if ((((size_t)rec.geometry >> 4) + lodc.frames) % 3) continue;
        if (rec.have && scene.blas.find(rec.key) == scene.blas.end()) rec.have = false;   // swept after long disuse (the shape was out of range or not drawn): built again when it is wanted again; until then it does not count against the triangle bound
        if ((++breath & 63) == 0) life.Breath();
        if (LifeDead(rec.geometry)) continue;   // destroyed, its event not read yet
        // Not to be in the scene (any more): its instance goes now. Left to the scene's own rule it could stay (a shape whose origin is within 6,000
        // units is kept while it is attached and shown), with a structure that holds cells that have since been loaded.
        auto unlist = [&rec](unsigned char why) { rec.state = why; if (rec.listed) { scene.instances.erase(rec.geometry); rec.listed = false; } };
        CasterLook look = {}; GeomRead r = {}; float wb[4] = {};
        if (!CasterRead(rec.geometry, &look) || !look.attached || look.hidden || !ReadGeometry(static_cast<const char*>(rec.geometry), &r) || !ReadWorldBound(rec.geometry, wb)) { unlist(2); continue; }
        rec.terrain = (r.flags >> 33 & 1) != 0;
        if (!(r.flags & (3ull << 33)) || (rec.terrain && mode < 2) || r.skinned || (r.type != 3 && r.type != 8) || (r.alpha && (r.alphaFlags & 1))) { unlist(7); continue; }
        {   // in range: the camera to the nearest point of the world bound
            const float d[3] = { wb[0] - g_cameraPos[0], wb[1] - g_cameraPos[1], wb[2] - g_cameraPos[2] }; const float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (!(wb[3] > 0 && wb[3] < 1e6f) || !(dist - wb[3] < lodc.range)) { unlist(3); continue; }
        }
        if (!XfSane(r.xf)) { unlist(9); continue; }
        // an alpha-tested shape (the block's tree and fence cards): by the switch, as before (a solid sheet), left out, or cut out
        rec.cut = r.alpha && (r.alphaFlags & 0x200); float alphaRef = 0; const UINT uvOffset = (UINT)((r.desc >> 8) & 0xf) * 4;
        if (rec.cut && trees >= 0) {
            unsigned char ref = 128; int why = 0;
            if (trees == 0) why = 0;
            else if (!scene.cutouts || !((r.desc >> 45) & 1) || uvOffset + 4 > (UINT)(r.desc & 0xf) * 4) why = 1;
            else why = LodAlphaAsk(rec.geometry, &ref) + 100;
            if (why != 100) { ++lodc.cutWhy[why >= 100 ? why - 100 : why]; unlist(10); continue; }
            alphaRef = ref / 255.0f;
        }
        UINT64 sig = 0; const int table = r.type == 8 ? LodDrawRanges(rec.geometry, r.triangles, lodc.byDraws, &ranges, &sig) : 0;
        if (table == 2) { unlist(5); continue; }
        UINT tris = r.triangles; if (table == 1) { tris = 0; for (const auto& g : ranges) tris += g.second; }
        if (alphaRef > 0) sig ^= 0x7ee5ull << 48;   // (cut out and solid are two meshes: the cut-out one carries texture coordinates)
        sig ^= ((UINT64)r.vertices << 40) ^ ((UINT64)(size_t)r.shape << 1) ^ ((UINT64)r.triangles << 20);   // (another mesh under the same geometry is another signature)
        if (!tris) { unlist(8); continue; }   // nothing of it is drawn: every cell it covers is loaded
        // a structure asked for earlier: is it there?
        if (rec.waiting) {
            if (scene.blas.find(rec.next) != scene.blas.end()) { rec.key = rec.next; rec.sig = rec.nextSig; rec.tris = rec.nextTris; rec.have = true; rec.waiting = false; }
            else if (rec.askedAt + 1800 < lodc.frames) { rec.waiting = false; rec.state = 9; }   // the scene refused the mesh (F4RHI_GEOCHECK) or never got to it: asked again below
        }
        const UINT64 wanted = rec.waiting ? rec.nextSig : rec.have ? rec.sig : 0;
        if (wanted != sig && !rec.waiting && copies < (scenejobs::OneCopyAFrame() ? 1 : 2)) {   // (one a frame, 3 to 5 ms for a large one; two before 2026-12-27)
            // the mesh of what is drawn now -> the scene's queue
            UINT stride = (UINT)(r.desc & 0xf) * 4; const bool full = (r.desc >> 54) & 1; const UINT take = full ? 12 : 8;
            if (!((r.desc >> 44) & 1) || stride < take || !r.vertices || tris > 500000 /* (one build's scratch must fit the scene's 64 MB) */) { rec.state = 7; }
            else if (trisNow - (rec.have ? rec.tris : 0) + tris > lodc.maxTris) { rec.state = 6; }
            else {
                std::shared_ptr<Readback> keep;
                if (!EnsureCpuData(r, keep) || (keep && (keep->vertices.size() < (size_t)stride * r.vertices || keep->indices.size() < (size_t)r.triangles * 6))) { if (!rec.have) rec.state = 4; }
                else {
                    MeshCpu m; m.key = { rec.geometry, (const void*)(size_t)(0x10d00000u + ++lodc.generation), r.vertices, tris * 3 };
                    m.format = full ? DXGI_FORMAT_R32G32B32_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT; m.stride = take; memcpy(m.at, r.xf + 12, sizeof m.at);
                    m.positions.resize((size_t)take * r.vertices); m.indices.resize((size_t)tris * 3);
                    const int bad = LodCopy(&r, stride, take, ranges, table == 0, &m); ++copies;
                    bool uvBad = false; if (alphaRef > 0 && !bad) { m.triUv.resize((size_t)tris * 3); uvBad = !LodCopyUv(&r, stride, uvOffset, ranges, table == 0, &m); }
                    if (bad || uvBad || MeshWhyNot(m.positions.data(), take, full, r.vertices, m.indices.data(), m.key.indices) == 1) { rec.state = 9; }
                    else {
                        rec.next = m.key; rec.nextSig = sig; rec.nextTris = tris; rec.waiting = true; rec.askedAt = lodc.frames; trisNow += tris;
                        if (rec.have) ++lodc.rebuilds; else ++lodc.builds;
                        std::lock_guard<SceneLock> hold(scene.lock); scene.known[m.key] = 1; scene.pending.push_back(std::move(m));
                    }
                }
            }
        }
        // registered with the structure in use, or, before the first one exists, with the one asked for (the scene lists an instance only once its structure is there)
        if (rec.have || rec.waiting) {
            t_touch.vtable = r.vtable; t_touch.main = false; t_touch.radius = r.bound[3]; t_touch.type = r.type; t_touch.flags = r.flags; t_touch.tile = 0; t_touch.alphaRef = alphaRef /* above 0: an LOD cut-out (RayViewBuild, FillChunk: lodCut) */; t_touch.glass = false;
            t_touch.tint[0] = t_touch.tint[1] = t_touch.tint[2] = 0; t_touch.color = t_touch.glow = 0; t_touch.emissive[0] = t_touch.emissive[1] = t_touch.emissive[2] = 0; t_touch.backLight = 0;
            g_lodGeoms.insert(rec.geometry);
            SceneTouch(rec.geometry, rec.have ? rec.key : rec.next, r.xf, 1u << 25); ++lodc.touches; rec.state = 1; rec.listed = true;
        }
    }
    lodc.ms += NowMs() - t0;
    if (lodc.frames % 600 != 150) return;
    UINT64 states[11] = {}, inScene = 0, tris = 0, bytes = 0, terrain = 0, waiting = 0, cutIn = 0, cutTris = 0, cutBytes = 0, cutKnown = 0;
    for (const LodCasterRec& r : lodc.recs) {
        ++states[r.state < 11 ? r.state : 0]; if (r.waiting) ++waiting; if (r.cut) ++cutKnown;
        if (r.state == 1 && r.have) { auto it = scene.blas.find(r.key); if (it != scene.blas.end()) { ++inScene; tris += r.tris; bytes += it->second.bytes; if (r.terrain) ++terrain; if (r.cut) { ++cutIn; cutTris += r.tris; cutBytes += it->second.bytes; } } }
    }
    Log("lod casters: %zu LOD shapes known; in the scene %llu (%llu of them terrain) with %llu triangles in structures of %.1f MB (%.0f bytes a triangle); structures built %llu, built again after a change of the drawn segments %llu, waiting for a build %llu; not in: hidden or detached %llu, out of range %llu, mesh data not there yet %llu, segment table not understood %llu, over the triangle bound %llu, not a shape taken (terrain without =2, blended, layout) %llu, nothing of it drawn %llu, refused %llu, not looked at yet %llu; records dropped with their geometry %llu; %.3f ms a frame, %.1f registrations a frame",
        lodc.recs.size(), inScene, terrain, tris, bytes / 1048576.0, tris ? (double)bytes / tris : 0.0, lodc.builds, lodc.rebuilds, waiting, states[2], states[3], states[4], states[5], states[6], states[7], states[8], states[9], states[0], lodc.dropped, lodc.ms / 600, lodc.touches / 600.0);
    {   // the alpha-tested shapes (F4RHI_LODCASTERS_TREES). Their cost on the CPU is part of the line above (the same loop).
        const long long skipped = g_lodCutSkipped.exchange(0);
        Log("lod casters: trees (alpha-tested LOD shapes; F4RHI_LODCASTERS_TREES %s): %llu known, %llu instances in the scene with %llu triangles in structures of %.2f MB%s; the LOD atlas copy: %s, %u x %u (%.0f MB), drawn %u time(s); refused since the last line (shape looks, a third of the shapes a frame): left out by the switch %llu, no texture coordinates %llu, material or texture not readable %llu, another atlas than the one copied %llu, the copy not drawn yet %llu; instance records left out because the cut-out could not be applied %lld; CPU: inside the %.3f ms a frame above",
            trees < 0 ? "unset: taken as SOLID sheets, as before" : trees ? "1: cut out by the atlas' alpha" : "0: left out", cutKnown, cutIn, cutTris, cutBytes / 1048576.0, trees < 0 && cutIn ? " (solid)" : "",
            g_lodAlpha.failed ? "FAILED" : g_lodAlpha.ready.load() ? "ready" : g_lodAlpha.t12 ? "being drawn" : "none", g_lodAlpha.t12 ? g_lodAlpha.size : 0, g_lodAlpha.t12 ? g_lodAlpha.size : 0, g_lodAlpha.t12 ? g_lodAlpha.size * (double)g_lodAlpha.size * 4 / 1048576.0 : 0.0, g_lodAlpha.draws,
            lodc.cutWhy[0], lodc.cutWhy[1], lodc.cutWhy[2], lodc.cutWhy[3], lodc.cutWhy[4], skipped, lodc.ms / 600);
        memset(lodc.cutWhy, 0, sizeof lodc.cutWhy);
    }
    lodc.ms = 0; lodc.touches = 0;
}

// ---- the LOD switch distances (F4RHI_LODDIST, F4RHI_LODDIST_TERRAIN) ---------------------------------------------------
// The game keeps BGSTerrainNode::Settings (0x145a54550: the squares of fBlockLevel0Distance, fBlockLevel1Distance,
// fBlockLevel2Distance, fBlockMaximumDistance and fTreeLoadDistance, then fSplitDistanceMult) and fills it again from the
// ini settings at every BGSTerrainManager::Update (the filling function is 0x1407c7070: src\f4staging f4blk_1407c0000_7_o2.cpp; its caller
// f4blk_1407c0000_1_f5_mnipoint3ops-nipoint3.cpp), so a value written into that table from outside lasts one update, and a value written into
// the Setting objects would be saved into Fallout4Prefs.ini by the game. The game therefore calls this at the end of that
// function with the table it has just filled; no ini and no Setting is touched.
//   s[0..2]: a node of 8, 16, 32 cells splits into its four children (the next finer stand-in level) while the camera is
//            nearer than this (BGSTerrainNode::ShouldSplitObjects 0x1407c72f0). F4RHI_LODDIST=<m>: each times m (squared
//            here), so every level reaches m times as far; level 4, the finest, to m x fBlockLevel0Distance.
//   s[5]:    terrain LOD: a node splits while nearer than its half diagonal times this (ShouldSplitTerrain 0x1407c7210).
//            F4RHI_LODDIST_TERRAIN=<m>: times m.
// m from 0.25 to 4; unset or 1: the table is left as it is. s[3] (how far any object LOD is shown) and s[4] are not changed.
// F4RHI_FARLAND=1 or 2 (live; "Distant land" in the menu): floors under the five distances, whatever preset the game is at: 1 a little over its Ultra, 2 as far as
// the land goes (Boston's skyline from Sanctuary). A mod or an ini that asks for more keeps it. The game loads the blocks one by one as it does when he travels.
// Any thread the game updates its terrain on; reads its own statics only.
extern "C" __declspec(dllexport) void __cdecl F4RHI_LodDistances(float* s)
{
    static const float obj = [] { char e[32]; if (!GetEnvironmentVariableA("F4RHI_LODDIST", e, sizeof e)) return 1.0f; const float m = (float)atof(e); return m >= 0.25f && m <= 4.0f ? m : 1.0f; }();
    static const float land = [] { char e[32]; if (!GetEnvironmentVariableA("F4RHI_LODDIST_TERRAIN", e, sizeof e)) return 1.0f; const float m = (float)atof(e); return m >= 0.25f && m <= 4.0f ? m : 1.0f; }();
    if (!s) return;
    {   static const float far_[2][5] = { { 60000, 90000, 110000, 250000, 125000 }, { 150000, 200000, 250000, 400000, 250000 } }; static std::atomic<int> was{ 0 };
        char e[8]; const int v = f4opt::Env("F4RHI_FARLAND", e, sizeof e) ? atoi(e) : 0;
        if (v == 1 || v == 2) for (int i = 0; i < 5; ++i) s[i] = (std::max)(s[i], far_[v - 1][i] * far_[v - 1][i]);
        if (was.exchange(v) != v) Log("distant land (F4RHI_FARLAND %d): buildings in full detail to %.0f units, shown to %.0f, trees to %.0f", v, sqrtf(s[0]), sqrtf(s[3]), sqrtf(s[4])); }
    if (obj == 1.0f && land == 1.0f) return;
    static std::atomic<int> said{ 0 }; static std::atomic<float> last{ 0 };
    const float in0 = s[0], in1 = s[1], in2 = s[2], in5 = s[5];
    s[0] *= obj * obj; s[1] *= obj * obj; s[2] *= obj * obj; s[5] *= land;
    if (last.exchange(in0 + in1 + in2 + in5) != in0 + in1 + in2 + in5 && said++ < 8)   // at the first call and when the game's own values change (the settings menu)
        Log("lod distances (F4RHI_LODDIST %.2f, F4RHI_LODDIST_TERRAIN %.2f): object LOD level 4 to %.0f units (the game's %.0f), level 8 to %.0f (%.0f), level 16 to %.0f (%.0f), shown to %.0f; terrain split multiplier %.2f (%.2f)",
            obj, land, sqrtf(s[0]), sqrtf(in0), sqrtf(s[1]), sqrtf(in1), sqrtf(s[2]), sqrtf(in2), sqrtf(s[3]), s[5], in5);
}
