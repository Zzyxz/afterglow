// Glowing surfaces as light sources of the path tracer (F4RHI_PT_GLOWAIM, live; docs/port/rt_path.md). Two things:
// 1. Neon, lit screens and signs drawn as additive effect shapes (BSEffectShaderProperty) enter the ray scene as surfaces that give off light,
//    under a mask bit only the path tracer's rays take (MASK_PARTICLE): nothing gets a shadow from them. Left out: mist, beams, halos, flames
//    (F4RHI_FIRE_LIGHT has those), and a shape beside which the game has a lamp of its own - that lamp IS its light.
// 2. The nearest and strongest glowing surfaces become up to 24 balls around them, written behind the lights in the lights' buffer; the rays
//    of the path tracer go toward them more often and count for less there (rt_glow.hlsli). The balls only say where to look: how much light
//    there is comes from what a ray meets, so a wrong ball costs noise, never brightness.
struct GlowAim {
    enum { MOST = 24 }; struct Neon { UINT64 matchedAt = 0, seen = 0; UINT id = 0; };
    std::unordered_map<const void*, Neon> neon; std::unordered_map<const void*, UINT64> picked;    // frame thread
    SRWLOCK lock = SRWLOCK_INIT; std::vector<UINT> open;                                            // the neon shapes without a lamp, by id, in order
    UINT count = 0; long frames = 0, solids = 0, neons = 0, opened = 0, balls = 0;
};
static GlowAim g_glowAim;
static bool GlowAimOn() { return PathOn() && pathTune.aim.load(std::memory_order_relaxed) != 0; }
static bool NeonOpen(UINT id) { AcquireSRWLockShared(&g_glowAim.lock); const bool v = std::binary_search(g_glowAim.open.begin(), g_glowAim.open.end(), id); ReleaseSRWLockShared(&g_glowAim.lock); return v; }
static bool HasWord(const char* s, const char* word) { for (; *s; ++s) { size_t i = 0; while (word[i] && s[i] && (s[i] | 32) == word[i]) ++i; if (!word[i]) return true; } return false; }
// An additive effect shape that is a lit thing: its colour (linear, its opacity taken in) and its texture. Offsets seen right in the game 2026-12-30.
static bool ReadNeon(const char* geo, unsigned short alphaFlags, float radius, SurfaceRead* o)
{
    if (((alphaFlags >> 1) & 15) != 6 || ((alphaFlags >> 5) & 15) != 0 || !(radius > 3 && radius < 600)) return false;   // source alpha, one
    __try {
        const char* prop = *(const char* const*)(geo + 0x138); if (!prop || *(const char* const*)prop != g_effectPropertyVtable) return false;
        const char* mat = *(const char* const*)(prop + 0x58); if (!mat) return false;
        const char* tex = *(const char* const*)(mat + 0x58); if (!tex) return false; const char* name = *(const char* const*)(tex + 0x10); if (!name) return false;
        static const char* const yes[] = { "defaulttexture", "colorwhite", "neon", "sign", "screen", "terminal", "lightfixtures" }; bool lit = false; for (const char* w : yes) if (HasWord(name + 0x18, w)) { lit = true; break; }
        if (!lit) return false;
        const float* c = (const float*)(mat + 0x48); const float s = *(const float*)(mat + 0x84); if (!(c[3] > 0.02f && c[3] <= 4 && s > 0 && s < 1000)) return false;
        for (int i = 0; i < 3; ++i) { const float v = c[i] * s; o->emissive[i] = v > 0 ? powf(v < 4 ? v : 4.0f, 2.2f) * (c[3] < 1 ? c[3] : 1.0f) : 0; }
        if (HasWord(name + 0x18, "defaulttexture") || HasWord(name + 0x18, "colorwhite")) return true;   // (a stand-in: the shape shows its plain colour, not the stand-in's)
        o->glowKey = name; o->glowGtex = *(void* const*)(tex + 0x38); return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// This frame's balls, relative to posAdjust as the lights are, into out (room for MOST); lights: the game's own.
static UINT GlowAimBuild(const rtp::Light* lights, UINT n, const float* posAdjust, const float* eye, UINT64 now, rtp::Light* out)
{
    GlowAim& g = g_glowAim; g.count = 0; if (!GlowAimOn()) return 0;
    struct Ball { float pos[3], radius, power, score; const void* from; }; static std::vector<Ball> balls; balls.clear(); static std::vector<UINT> open; open.clear();
    const auto add = [&](const EmissiveShape& e, bool neon) {
        auto it = scene.instances.find(e.geometry); if (it == scene.instances.end()) return; const SceneInstance& si = it->second;
        auto b = scene.blas.find(si.key); if (b == scene.blas.end() || !(b->second.shape[6] > 0)) return;
        const float* sh = b->second.shape; const float* xf = si.xf; const float sc = xf[15] > 0 && xf[15] < 1000 ? xf[15] : 1.0f; float at[3], along[3]; int a0 = 0; for (int k = 1; k < 3; ++k) if (sh[3 + k] > sh[3 + a0]) a0 = k;
        const auto m = [&](int r, int c) { return scene.transposeRotation ? xf[c * 4 + r] : xf[r * 4 + c]; };
        for (int r = 0; r < 3; ++r) { at[r] = (m(r, 0) * sh[0] + m(r, 1) * sh[1] + m(r, 2) * sh[2]) * sc + xf[12 + r] - posAdjust[r]; along[r] = m(r, a0); }
        const float len = sh[3 + a0] * sc, w1 = sh[3 + (a0 + 1) % 3] * sc, w2 = sh[3 + (a0 + 2) % 3] * sc, wide = sqrtf(w1 * w1 + w2 * w2);
        if (neon) {   // has it a lamp? (EmissiveLightsBuild's question; an answer holds for 900 frames, for a lamp that flickers)
            GlowAim::Neon& s = g.neon[e.geometry]; if (s.id != si.id) { s = {}; s.id = si.id; } s.seen = now; const float off = (std::min)(sqrtf(len * len + wide * wide), 96.0f);
            for (UINT i = 0; i < n; ++i) { const UINT c = (lights[i].flags >> rtp::LIGHT_CLASS_SHIFT) & 3; if (c == rtp::LC_EFFECT || c == rtp::LC_FILL) continue;
                float d2 = 0; for (int k = 0; k < 3; ++k) { const float d = lights[i].pos[k] - at[k]; d2 += d * d; } const float reach = rtp::LightEmissiveReach(lights[i].radius, lcls.rules) + off; if (d2 <= reach * reach) { s.matchedAt = now; break; } }
            if (!pathTune.neonAll && s.matchedAt && now - s.matchedAt < 900) return; open.push_back(si.id);
        }
        const float power = (0.2126f * si.emissive[0] + 0.7152f * si.emissive[1] + 0.0722f * si.emissive[2]) * (si.glow ? 0.3f : 1.0f) * sh[6] * sc * sc * 0.25f; if (!(power > 0.5f)) return;
        const UINT parts = wide > 0 ? (std::min)(4u, (std::max)(1u, (UINT)(len / wide + 0.5f))) : 4u; const float half = len / parts, radius = (std::max)(sqrtf(half * half + wide * wide), 1.0f);
        const bool was = g.picked.count(e.geometry) != 0;
        for (UINT p = 0; p < parts; ++p) { Ball q; const float t = ((2 * p + 1) / (float)parts - 1) * len; float d2 = 0; for (int k = 0; k < 3; ++k) { q.pos[k] = at[k] + along[k] * t; const float d = q.pos[k] - eye[k]; d2 += d * d; }
            q.radius = radius; q.power = power / parts; q.score = q.power / (d2 + 300.0f * 300.0f) * (was ? 1.5f : 1.0f); q.from = e.geometry; balls.push_back(q); }
    };
    { std::lock_guard<std::mutex> hold(lcls.lock); for (const EmissiveShape& e : lcls.glow) add(e, false); for (const EmissiveShape& e : lcls.neon) add(e, true); g.solids += (long)lcls.glow.size(); g.neons += (long)lcls.neon.size(); }
    for (auto it = g.neon.begin(); it != g.neon.end();) if (now - it->second.seen > 1800) it = g.neon.erase(it); else ++it;
    std::sort(open.begin(), open.end()); if (open != g.open) { AcquireSRWLockExclusive(&g.lock); g.open = open; ReleaseSRWLockExclusive(&g.lock); }
    std::sort(balls.begin(), balls.end(), [](const Ball& a, const Ball& b) { return a.score > b.score; }); if (balls.size() > GlowAim::MOST) balls.resize(GlowAim::MOST);
    g.picked.clear(); for (const Ball& b : balls) { g.picked[b.from] = now; rtp::Light l = {}; memcpy(l.pos, b.pos, 12); l.radius = b.radius; l.color[0] = b.power; out[g.count++] = l; }
    g.opened += (long)open.size(); g.balls += g.count;
    if (++g.frames % 600 == 0) { Log("path tracing: glowing surfaces: %.1f solid, %.1f neon or screens of which %.1f without a lamp give light, %.1f balls to aim at a frame", g.solids / 600.0, g.neons / 600.0, g.opened / 600.0, g.balls / 600.0); g.solids = g.neons = g.opened = g.balls = 0; }
    return g.count;
}
