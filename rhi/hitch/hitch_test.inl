// hitch_test.inl: the door rhi\hitch\test\hitch_test.cpp uses to drive the scene build and read what it did. Part of
// f4rhi.cpp. Nothing in the game calls it.
namespace hitchtest {
struct BuildArgs { float viewProj[16]; float viewDir[3]; float toSun[3]; float posAdjust[3]; };
struct BuildOut { double ms; unsigned listed, top, meshes, waiting; };
static unsigned long long Mix(const void* p, size_t n) { unsigned long long h = 1469598103934665603ull; const unsigned char* b = static_cast<const unsigned char*>(p); for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; } return h; }
}
// op 0: the scene on; a: float[3] camera position (PosAdjust)        op 1: the frame mark (hitch report, feed armed)
// op 2: one scene build; a: BuildArgs, b: BuildOut                   op 3: instance IDs of the top-level structure -> b (UINT[]), a: UINT capacity; returns the count
// op 4: order-independent hash of the instance descriptors (and records) -> b (UINT64[2])
// op 5: hitch buckets, ms summed since op 6 -> b (double[kCount + 2]: buckets, game, frames)      op 6: those sums cleared
// op 7: one build as behind the loading screen; a: double budget ms  op 8: wait for the GPU to finish our lists
// op 9: counters -> b (UINT64[8]): structures built so far, structures alive, bytes, meshes waiting (build), with the worker, read-backs in flight, pipelines pending, releases pending
// op 20: the light classes' view of the scene -> b (UINT64[8]): glowing shapes, whether they are known, their hash as a set
//        (place and radius), the hash of the probes' classes in order, probes classed unknown / fixture / effect / fill.
//        a: UINT64[2] the number of probes and a pointer to float[4] each (place, radius): each is classed as a bare
//        placed light would be (rt_lightclass.h) from the nearest glowing shape, the way LightClassOf does.
extern "C" void N11_HitchPending(unsigned long long* out);
extern "C" __declspec(dllexport) int __cdecl F4RHI_HitchTest(int op, void* a, void* b)
{
    using namespace hitchtest;
    switch (op) {
    case 0: scene.on = true; if (a) memcpy(g_cameraPos, a, sizeof g_cameraPos); return 1;
    case 1: hitchrep::Frame(); scenejobs::FeedArm(); return 1;
    case 2: {
        const BuildArgs* in = static_cast<const BuildArgs*>(a); RayViewArgs r = {};
        if (!ClipToWorld(in->viewProj, in->viewDir, r.clipToWorld, nullptr)) return 0;
        memcpy(r.posAdjust, in->posAdjust, sizeof r.posAdjust); memcpy(r.toSun, in->toSun, sizeof r.toSun); r.shadows = 1; memcpy(g_cameraPos, in->posAdjust, sizeof g_cameraPos);
        // F4RHI_TEST_EARLY=ms: as in the game, the early walk is asked for (F4RHI_GeoBegin) and the build comes that much later
        static const double gap = [] { char e[16]; return GetEnvironmentVariableA("F4RHI_TEST_EARLY", e, sizeof e) ? atof(e) : -1.0; }();
        if (gap >= 0) { scenejobs::EarlyAsk(); const double g0 = NowMs(); while (NowMs() - g0 < gap) YieldProcessor(); }
        const double t0 = NowMs(); const bool ok = scenejobs::BuildOnly(r);
        if (b) { BuildOut* o = static_cast<BuildOut*>(b); o->ms = NowMs() - t0; o->listed = scene.listedInstances; o->top = scene.liveInstances; o->meshes = (unsigned)scene.blas.size(); o->waiting = (unsigned)(scenejobs::g_waiting + (scenejobs::PrepOn() ? scenejobs::PrepWaiting() : 0)); }
        return ok ? 1 : 0; }
    case 3: { const UINT cap = *static_cast<const UINT*>(a); UINT* out = static_cast<UINT*>(b); const UINT n = scene.liveInstances < cap ? scene.liveInstances : cap;
              for (UINT i = 0; i < n; ++i) { D3D12_RAYTRACING_INSTANCE_DESC d; memcpy(&d, &scene.instanceAt[i], sizeof d); out[i] = d.InstanceID; } return (int)n; }
    case 4: { unsigned long long h[2] = {};
              for (UINT i = 0; i < scene.liveInstances; ++i) { D3D12_RAYTRACING_INSTANCE_DESC d; memcpy(&d, &scene.instanceAt[i], sizeof d); d.AccelerationStructure = 0; /* (an address in the pool: which chunk a structure landed in depends on when its read-back came) */ const unsigned long long k = Mix(&d, sizeof d); h[0] += k * (k | 1); h[1] = h[1] * 0x100000001b3ull + k;
                  if (scene.instAt) { rtp::Instance r; memcpy(&r, &scene.instAt[i], sizeof r); r.attrBase = 0; /* (likewise a place in a pool) */ const unsigned long long q = Mix(&r, sizeof r); h[0] += q ^ k; h[1] = h[1] * 0x100000001b3ull + q; } }
              memcpy(b, h, sizeof h); return (int)scene.liveInstances; }
    case 5: { double* out = static_cast<double*>(b); for (int i = 0; i <= hitch::kCount; ++i) out[i] = hitchrep::g_total[i]; out[hitch::kCount + 1] = hitchrep::g_totalFrames; return hitch::kCount; }
    case 6: for (double& v : hitchrep::g_total) v = 0; hitchrep::g_totalFrames = 0; return 1;
    case 7: loadhold::Pump(a ? *static_cast<const double*>(a) : 12.0); return 1;
    case 8: WaitForD3D12(dv.lastSubmitted); return 1;
    case 13: { unsigned long long* out = static_cast<unsigned long long*>(b); for (int i = 0; i < 8; ++i) out[i] = 0; if (g.mode == 3) N11_PsoPlanStats(out); return 1; }   // the pipeline plan (rhi\native\n11_plan.h)
    case 12: { unsigned long long* out = static_cast<unsigned long long*>(b); for (int i = 0; i < 8; ++i) out[i] = 0; if (g.mode == 3) N11_PsoStats(out); return 1; }   // the layer's pipeline counts (n11.cpp)
    // hitch-s1b: op 15: the geometry life guard and the "moved" drops -> b (UINT64[6]): reads left out as destroyed, destructors that waited, guarded reads that faulted, instances dropped as moved, geometries the feed holds, guard on
    case 15: { unsigned long long* o = static_cast<unsigned long long*>(b); o[0] = (unsigned long long)g_life.skipped.load(); o[1] = (unsigned long long)g_life.waited.load(); o[2] = (unsigned long long)g_life.faults.load();
               o[3] = g_dropWhy[0][6] + g_dropWhy[1][6]; o[4] = cf.live.size(); o[5] = LifeGuardOn() ? 1 : 0; return 6; }
    // hitch-s1b: op 16: the checks -> b (UINT64[9], the last: buffers refused because the game had let go of them): scene-check violations, top-level builds checked, meshes refused for a position, as a soup, skinned poses refused, instance records left out, builds that waited for the oldest buffer set, resources waiting for the GPU
    case 16: { unsigned long long* o = static_cast<unsigned long long*>(b); o[0] = (unsigned long long)g_sceneViolations.load(); o[1] = (unsigned long long)g_sceneChecks; for (int i = 0; i < 4; ++i) o[2 + i] = (unsigned long long)g_geoRejected[i].load(); o[6] = (unsigned long long)scenejobs::g_ringWaits; o[7] = g_sceneRetired.size(); o[8] = (unsigned long long)g_holdRefused.load(); return 9; }
    // hitch-s1b: op 17: a: int n. Every scene build's list from now on ends with n copies of 64 MB from one buffer to another: the GPU falls behind the processor (0: no more)
    case 20: { unsigned long long* o = static_cast<unsigned long long*>(b); const unsigned long long* in = static_cast<const unsigned long long*>(a); memset(o, 0, 8 * sizeof *o);
        const bool wanted = LightClassWanted(); std::lock_guard<std::mutex> hold(lcls.lock);
        o[0] = lcls.glow.size(); o[1] = wanted && lcls.glowKnown ? 1 : 0;
        for (const EmissiveShape& s : lcls.glow) { const float v[4] = { s.pos[0], s.pos[1], s.pos[2], s.radius }; const unsigned long long k = Mix(v, sizeof v); o[2] += k * (k | 1); }
        const float* probes = in ? reinterpret_cast<const float*>((size_t)in[1]) : nullptr; unsigned long long h = 1469598103934665603ull;
        for (unsigned long long i = 0; in && probes && i < in[0]; ++i) {
            rtp::LightFacts f; f.parentKnown = f.ownerKnown = true; f.refFormType = rtp::FORM_REFR; f.baseFormType = rtp::FORM_LIGH; f.lighKnown = true; f.radius = probes[i * 4 + 3];
            const void* nearest; float nearestRadius; f.emissiveKnown = lcls.glowKnown; f.emissiveDistance = LightGlowNearest(probes + i * 4, &nearest, &nearestRadius);
            const unsigned char c = (unsigned char)rtp::ClassifyLight(f, lcls.rules); ++o[4 + (c & 3)]; h = (h ^ c) * 1099511628211ull; }
        o[3] = h; return (int)lcls.glow.size(); }
    // op 21: F4RHI_EMISSIVE_LIGHTS, the lights made of the scene's glowing shapes this frame -> b (UINT64[8]): lights, shapes
    //        remembered, the lights as a set (place, reach, colour, flags), one-sided lights, shapes that have a lamp, instances
    //        whose own glow the hits leave out, the build's time in ns. a: UINT64[3] as op 20 (the probes stand for the game's
    //        lights: place, radius) and the frame, counted from 1. Returns the number of lights; 0 with the switch off.
    case 21: { unsigned long long* o = static_cast<unsigned long long*>(b); const unsigned long long* in = static_cast<const unsigned long long*>(a); memset(o, 0, 8 * sizeof *o);
        if (!EmissiveLightsOn() || !in) return 0;
        const float* probes = reinterpret_cast<const float*>((size_t)in[1]); em.gameAll.clear();
        for (unsigned long long i = 0; probes && i < in[0]; ++i) em.gameAll.push_back({ { probes[i * 4], probes[i * 4 + 1], probes[i * 4 + 2] }, rtp::LightEmissiveReach(probes[i * 4 + 3], lcls.rules) * em.match });
        EmissiveLightsBuild(g_cameraPos, in[2]);
        o[0] = em.lights.size(); o[1] = em.shapes.size(); o[5] = em.litIds.size(); o[6] = (unsigned long long)(em.lastMs * 1e6);
        for (const rtp::Light& l : em.lights) { const float v[8] = { l.pos[0], l.pos[1], l.pos[2], l.radius, l.color[0], l.color[1], l.color[2], (float)(l.flags & 0xffff) }; const unsigned long long k = Mix(v, sizeof v); o[2] += k * (k | 1); if (l.flags & rtp::LIGHT_HEMI) ++o[3]; }
        for (const auto& e : em.shapes) if (e.second.why == 1) ++o[4];
        return (int)em.lights.size(); }
    // op 22: F4RHI_SCENEDEFER, the order of things forced: a: const char*, one letter a step, all with the instance table held (the feed's
    //        thread waits): n the geometry is registered (noted), d destroyed and written over, b made again at the same address,
    //        t the feed's scan (which takes the list of the destroyed), T the same without the feed, x the notes thrown away as at
    //        a present, r the notes are gone through. b: void*[2] the geometry and 0x190 bytes to make it of again. Returns how many of its
    //        notes were read in the r steps; -1: the notes are not on; -2: a read faulted.
    case 22: { const char* s = static_cast<const char*>(a); void* const* q = static_cast<void* const*>(b); char* const geo = static_cast<char*>(q[0]); if (!scenejobs::g_deferOn.load()) return -1;
        scenejobs::TableHold table; scenejobs::RegDrop(); const long long faults = g_life.faults.load(); long long read = 0;
        for (; *s; ++s) switch (*s) {
            case 'n': F4RHI_Geometry(geo, geo, geo, 0, 0, 1u << 25); break;
            case 'd': F4RHI_GeometryLife(geo, 0); memset(geo, 0xff, 0x190); break;
            case 'b': memcpy(geo, q[1], 0x190); F4RHI_GeometryLife(geo, 1); break;
            case 't': CasterFeed(); break;
            case 'T': { std::vector<const void*> gone; const unsigned long long seq = LifeTake(nullptr, &gone); LifeForget(gone, seq, true); break; }
            case 'x': scenejobs::RegDrop(); break;
            case 'r': { const long long was = (long long)scene.seen; scenejobs::RegWork(); read += (long long)scene.seen - was; break; } }
        return g_life.faults.load() != faults ? -2 : (int)read; }
    case 17: scenejobs::g_testLag = a ? *static_cast<const int*>(a) : 0; return 1;
    // hitch-s1d: op 19: skinned stand-ins, a new pose each call (what SceneSkinned leaves in scene.skinned, without the
    // game's bones). a: UINT[4] count, vertices a side, flags (1: the counts change under the key every 16 calls, as a
    // re-made mesh's do; 2: a fifth of them miss some calls), call number. b: float[3] the place they stand around.
    case 19: { const UINT* p = static_cast<const UINT*>(a); const float* c = static_cast<const float*>(b); const UINT count = p[0], flags = p[2], t = p[3];
        for (UINT i = 0; i < count; ++i) {
            if ((flags & 2) && (i + t / 7) % 5 == 0) continue;
            UINT side = p[1] + ((flags & 1) ? ((t / 16 + i) % 3) * 3 : 0); if (side < 2) side = 2; if (side > 200) side = 200;
            const void* geometry = reinterpret_cast<const void*>((size_t)0x7000000000ull + (size_t)i * 64);
            std::vector<float> world((size_t)side * side * 3);
            const float cx = c[0] + (float)(i % 16) * 160.0f - 1280.0f, cy = c[1] + 400.0f + (float)(i / 16) * 160.0f, cz = c[2] - 60.0f, step = 120.0f / (float)(side - 1);
            for (UINT y = 0; y < side; ++y) for (UINT x = 0; x < side; ++x) { float* v = &world[((size_t)y * side + x) * 3];
                v[0] = cx + x * step; v[1] = cy + 25.0f * sinf(t * 0.31f + x * 0.4f + (float)i) * cosf(y * 0.3f + t * 0.17f); v[2] = cz + y * step; }
            WithSkinned(geometry, [&](SkinnedEntry& e) {
                if (!e.source || e.source->key.vertices != side * side) {
                    auto s = std::make_shared<SkinSource>(); s->key = MeshKey(); s->key.shape = geometry; s->key.vertices = side * side; s->key.indices = (side - 1) * (side - 1) * 6; s->indices.reserve(s->key.indices);
                    for (UINT y = 0; y + 1 < side; ++y) for (UINT x = 0; x + 1 < side; ++x) { const unsigned short q = (unsigned short)(y * side + x), r = (unsigned short)(q + side);
                        s->indices.push_back(q); s->indices.push_back(r); s->indices.push_back((unsigned short)(q + 1)); s->indices.push_back((unsigned short)(q + 1)); s->indices.push_back(r); s->indices.push_back((unsigned short)(r + 1)); }
                    e.source = s; e.sourceChanged = true;
                }
                e.world.swap(world); ++e.version; e.lastSeen = scene.frameNow; e.hints |= 3u << 25; e.id = 0x700000 + i; });
        }
        return (int)count; }
    case 11: { double* out = static_cast<double*>(b); out[0] = scenejobs::g_pool.workTicks.exchange(0) * hitchrep::g_msPerTick; out[1] = scenejobs::g_pool.spinSpent.exchange(0) * hitchrep::g_msPerTick; out[2] = scenejobs::Helpers(); return 1; }   // the pool: ms inside chunks on every thread, ms helpers spun, helpers
    case 10: if (b) *static_cast<double*>(b) = hitch::g_state.c[hitch::kPresent].ticks * hitchrep::g_msPerTick; return 1;   // this frame's time inside the swap chain's own Present so far, ms
    case 9: { unsigned long long* out = static_cast<unsigned long long*>(b); unsigned long long layer[2] = {}; if (g.mode == 3) N11_HitchPending(layer);
              out[0] = (unsigned long long)g_cost[8]; out[1] = scene.blas.size(); out[2] = scene.blasBytes; out[3] = scenejobs::g_waiting; out[4] = scenejobs::PrepOn() ? scenejobs::PrepWaiting() : 0; out[5] = scenejobs::g_reads.size(); out[6] = layer[0]; out[7] = layer[1]; return 1; }
    }
    return 0;
}
