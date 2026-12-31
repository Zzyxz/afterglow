// ReSTIR GI: the indirect light of rt_gi.hlsl with reservoirs (check R10; design and results: docs\port\rt_restir_gi.md).
// Each pixel of the trace grid (the rendered rectangle over r_ratio) keeps ONE indirect sample - the point a bounce ray
// hit, that point's normal, the light it sends back - with a weight W, and reuses the samples of last frame (along the
// motion vectors) and of its neighbours instead of averaging its own rays only. C++ side: rt_restir_gi.h (RestirCb).
//
//   rg_prep      the game's depth, normal and motion targets -> the trace grid's geometry (u_0: scene-space normal,
//                distance; 0: sky) and motion (u_1: where each trace pixel was last frame, in trace pixels over the grid's
//                size). The ONLY place besides GBuffer()'s other callers where the game's targets are read.
//   rg_sample    one new sample a pixel (a cosine-weighted ray, shaded at its hit by rt_gi.hlsl's Shade(): sun, light
//                grid, emissive, colour table, last frame's light), merged into last frame's reservoir. On a pixel's
//                validation turn the ray goes to the reservoir's own sample instead: what it hits and the light there
//                today replace what was stored (a lamp switched off, a door closed).
//   rg_spatial   merges the reservoirs of a few neighbours with the Jacobian of moving a sample to another surface
//                point, checks the chosen sample with one ray, and writes the pixel's light (u_0: rgb = the
//                cosine-weighted mean of incoming radiance, what rt_gi.hlsl's trace writes; a = the sample's distance).
//   rg_upsample  the denoised trace grid to the rendered rectangle (u_0), weighting the four nearest by plane and normal.
//
// The denoiser between rg_spatial and rg_upsample is not here: it is whatever rtp::RestirGi is given (by default
// rt_denoise.hlsl run on the trace grid as if it were a whole frame; see rt_restir_gi.cpp).
#define RT_GI_ONE_LOOP
#include "rt_gi.hlsl"   // Shade(), and through it rt_common.hlsli. Its entry points are not used.

cbuffer RestirCb : register(b2)
{
    float2 r_rectSize;    float2 r_rectScale;      // the rendered rectangle in pixels (the top-left corner of the game's targets); its share of them (1: all, DLSS quality 0.667)
    float2 r_jitter;      float2 r_jitterPrev;     // this and last frame's projection jitter, in pixels of the rectangle: a point the unjittered projection puts at c is drawn at c + jitter
    float2 r_motionScale; uint2  r_traceSize;      // the motion target times this is previous minus current position in fractions of the rectangle; the trace grid
    uint   r_ratio;       uint   r_flags;  uint r_frame;  uint r_maxHistory;      // rectangle pixels a trace pixel; RG_*; frame counter; most samples a reservoir may stand for
    uint   r_spatialCount; float r_spatialRadius; uint r_rate; uint r_validateEvery;   // neighbours tried; their reach in trace pixels; a pixel traces every r_rate-th frame; every r_validateEvery-th of those turns is a validation
    float  r_normalMin;   float  r_jacobianMax; float r_validateTol; uint r_debug;     // cosine between normals for reuse; largest Jacobian (and 1 / smallest) accepted; share of the distance a validated hit may differ; 0, or the view rg_spatial writes
};
#define RG_TEMPORAL    1u    // last frame's reservoir is reused
#define RG_SPATIAL     2u    // neighbours' reservoirs are reused
#define RG_VALIDATE    4u    // validation turns (r_validateEvery)
#define RG_VISIBILITY  8u    // a ray checks the sample rg_spatial took from a neighbour
#define RG_RESET       16u   // nothing of last frame is to be trusted
#define RG_NO_JACOBIAN 32u   // (for comparison) neighbours' samples are reused as if made here
#define RG_NO_ZFIX     64u   // (for comparison) the merged weight is normalised by every neighbour's count, not only by those that could have made the sample
#define RG_FALLBACK    128u  // a blocked neighbour sample is replaced by the pixel's own reservoir instead of contributing nothing (less noise at corners, slightly bright)
#define RG_MOTION_TEX_UV 256u // the motion target is in fractions of the whole target, not of the rectangle
#ifndef RT_FLAG_OCCLUDER_DIST
#define RT_FLAG_OCCLUDER_DIST 512u   // (rt_nrd.h's convention: a miss reports a far distance instead of none)
#endif

Texture2D<float4> t_r0 : register(t15);   // reservoir: sample position minus the camera of the frame that stored it (sky: the direction), W
Texture2D<float4> t_r1 : register(t16);   // the light the sample sends back, M
Texture2D<uint2>  t_r2 : register(t17);   // x: the sample's normal (2 x 12 bits), age in frames (7 bits), sky (bit 31); y: the random numbers its light was worked out with
RWTexture2D<uint2> u_r2 : register(u3);   // (u_3 on branch w3-restirgi; rt_common.hlsli has a float4 u_3 at this register since w3-lights. A shader uses one of the two)

// ---- the game's G-buffer: every read goes through here -----------------------------------------------------------------
// Pixel p of the rendered rectangle. The rectangle is the top-left r_rectSize pixels of the targets; reads never leave
// it. The projection was jittered: the surface at pixel centre p + 0.5 is where the unjittered matrices (g_clipToWorld,
// g_worldToPrevClip) have p + 0.5 - r_jitter. prevUv: where that point was last frame, in fractions of the rectangle,
// unjittered.
struct GSurf { float3 pos; float3 n; float dist; float2 prevUv; };
float2 RectNdc(float2 c) { float2 uv = c / r_rectSize; return float2(uv.x * 2 - 1, 1 - uv.y * 2); }
float3 RectDir(float2 c) { return normalize(Unproject(RectNdc(c), 1) - g_cameraPos); }                 // from the camera through unjittered rectangle position c
float2 TraceCentre(float2 hp) { return hp * r_ratio + 0.5 - r_jitter; }                                // the unjittered rectangle position trace pixel hp looks at
bool GBuffer(int2 p, out GSurf s)
{
    s.pos = 0; s.n = float3(0, 0, 1); s.dist = 0; s.prevUv = 0;
    p = clamp(p, 0, int2(r_rectSize) - 1);
    float raw = t_depth.Load(int3(p, 0));
    if (raw >= 0.99999) return false;
    g_rtBody = raw <= g_depthMin ? RT_BODY_FP : RT_BODY_ALL;   // as SurfaceAt (rt_common.hlsli): rays from a first-person pixel do not meet the player's own body
    float2 c = float2(p) + 0.5 - r_jitter;
    s.pos = Unproject(RectNdc(c), saturate((raw - g_depthMin) / (1 - g_depthMin)));
    s.n = DecodeNormal(t_normal.Load(int3(p, 0)));
    s.dist = length(s.pos - g_cameraPos);
    float2 m = t_motion.Load(int3(p, 0)) * r_motionScale; if (r_flags & RG_MOTION_TEX_UV) m /= r_rectScale;
    s.prevUv = c / r_rectSize + m;
    return true;
}
// A trace pixel's surface from the trace grid's own geometry texture (this frame's or last frame's camera).
float3 TracePos(int2 hp, float dist) { return g_cameraPos + RectDir(TraceCentre(hp)) * dist; }

// ---- random numbers (the bounce direction keeps rt_common's blue noise; the rest is a hash) ---------------------------
uint Hash(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
uint Seed(uint2 p, uint salt) { return Hash(p.x + Hash(p.y + Hash(r_frame * 8 + salt))); }
float Next(inout uint s) { s = s * 747796405u + 2891336453u; uint w = ((s >> ((s >> 28) + 4)) ^ s) * 277803737u; w ^= w >> 22; return (w >> 8) * (1.0 / 16777216.0); }

// ---- reservoirs ------------------------------------------------------------------------------------------------------
// seed: which random numbers Shade() used for the sample's light (the sun's disc point, the lamp picked). Lo is ONE such
// estimate, and the reservoir chose the sample for it; working the light out again with other numbers and keeping W
// would lose light (every sample whose first estimate was zero is missing from the reservoirs). So validation repeats
// the same numbers: nothing changed gives the same light, a lamp switched off gives none.
struct Reservoir { float3 pos; float W; float3 Lo; float M; float3 n; uint age; bool sky; uint seed; };   // pos: scene space of this frame; sky: the sample is the sky in direction pos
Reservoir Empty() { Reservoir r; r.pos = 0; r.W = 0; r.Lo = 0; r.M = 0; r.n = float3(0, 0, 1); r.age = 0; r.sky = false; r.seed = 0; return r; }
uint MakeSeed(uint2 hp, uint n) { return (hp.x & 63) | ((hp.y & 63) << 6) | ((n & 0xffff) << 12); }
float3 ShadeSeeded(uint seed, float3 at, float3 d, RtHit h) { return Shade(uint2(seed & 63, (seed >> 6) & 63), seed >> 12, at, d, h); }
uint PackNormal(float3 n)
{
    float2 e = n.xy / (abs(n.x) + abs(n.y) + abs(n.z));
    if (n.z < 0) e = (1 - abs(e.yx)) * float2(e.x >= 0 ? 1 : -1, e.y >= 0 ? 1 : -1);
    uint2 q = uint2(saturate(e * 0.5 + 0.5) * 4095 + 0.5);
    return q.x | (q.y << 12);
}
float3 UnpackNormal(uint v)
{
    float2 e = float2(v & 4095, (v >> 12) & 4095) / 4095.0 * 2 - 1;
    float3 n = float3(e, 1 - abs(e.x) - abs(e.y));
    float t = saturate(-n.z); n.x += n.x >= 0 ? -t : t; n.y += n.y >= 0 ? -t : t;
    return normalize(n);
}
// camera: that of the frame the textures were written in (g_cameraPos for this frame's, g_prevCameraPos for last frame's)
Reservoir LoadReservoir(int2 q, float3 camera)
{
    float4 a = t_r0.Load(int3(q, 0)), b = t_r1.Load(int3(q, 0)); uint2 c2 = t_r2.Load(int3(q, 0)); uint c = c2.x;
    Reservoir r; r.seed = c2.y; r.sky = (c >> 31) != 0; r.pos = r.sky ? a.xyz : a.xyz + camera; r.W = a.w; r.Lo = b.rgb; r.M = b.a;
    r.n = UnpackNormal(c); r.age = (c >> 24) & 127;
    if (!(r.W >= 0 && r.W < 1e6) || !(r.M >= 0)) r = Empty();
    return r;
}
void StoreReservoir(uint2 hp, Reservoir r)
{
    if (!(r.W >= 0 && r.W < 1e6)) r.W = 0;
    u_0[hp] = float4(r.sky ? r.pos : r.pos - g_cameraPos, r.W);
    u_1[hp] = float4(r.Lo, r.M);
    u_r2[hp] = uint2(PackNormal(r.n) | (min(r.age, 127u) << 24) | (r.sky ? 0x80000000u : 0u), r.seed);
}
// The direction from surface point x to the sample, the distance (0 for the sky), and whether the sample's surface
// faces x at all.
bool ToSample(Reservoir r, float3 x, out float3 d, out float len)
{
    if (r.sky) { d = r.pos; len = 0; return true; }
    d = r.pos - x; len = length(d); d /= max(len, 1e-4);
    return dot(r.n, d) < 0;
}
// The target function: what the sample would add to a surface at x facing n, as one number.
float Target(Reservoir r, float3 x, float3 n)
{
    float3 d; float len; if (!ToSample(r, x, d, len)) return 0;
    return Luma(r.Lo) * max(dot(n, d), 0);
}
float3 ClampLuma(float3 c) { c = max(c, 0); float l = Luma(c); return l > g_giClamp ? c * (g_giClamp / l) : c; }

// ---- prep ------------------------------------------------------------------------------------------------------------
[numthreads(8, 8, 1)]
void rg_prep(uint3 id : SV_DispatchThreadID)
{
    uint2 hp = id.xy; if (any(hp >= r_traceSize)) return;
    GSurf s; float4 geo = 0; float2 mv = 0;
    if (GBuffer(hp * r_ratio, s)) {
        geo = float4(s.n, min(s.dist, 60000.0));
        // last frame's trace pixel hq looked at rectangle position hq * ratio + 0.5 - jitterPrev
        float2 was = (s.prevUv * r_rectSize - 0.5 + r_jitterPrev) / r_ratio;
        mv = (was - float2(hp)) / float2(r_traceSize);
    }
    u_0[hp] = geo; u_1[hp] = float4(mv, 0, 0);
}

// ---- new samples and last frame's ------------------------------------------------------------------------------------
// t_geo: this frame's trace-grid geometry; t_geoPrev: last frame's; t_a: last frame's denoised light on the trace grid
// and t_b: last frame's lit picture (both for Shade()); t_c: rg_prep's motion; t_r0..2: last frame's reservoirs.
// u_0, u_1, u_3: this frame's reservoirs.
bool History(uint2 hp, GSurf s, inout uint seed, out Reservoir prev)
{
    prev = Empty();
    float2 pp = float2(hp) + t_c.Load(int3(hp, 0)).xy * float2(r_traceSize); int2 ip = int2(floor(pp)); float2 f = pp - ip;
    float3 view = normalize(s.pos - g_cameraPos);
    float expect = length(s.pos - g_prevCameraPos);
    float tol = expect * (0.01 + 2.0 * r_ratio / r_rectSize.y / max(abs(dot(s.n, view)), 0.02));
    // a surface that moves by itself: the distance test assumes a still world (as rt_denoise.hlsl)
    float4 sc = mul(g_worldToPrevClip, float4(s.pos, 1));
    if (sc.w > 0) { float2 still = float2(sc.x / sc.w * 0.5 + 0.5, 0.5 - sc.y / sc.w * 0.5); if (length((s.prevUv - still) * r_rectSize) > 0.75 * r_ratio) tol = max(tol, 0.1 * expect); }
    float w[4]; float wSum = 0; int j;
    for (j = 0; j < 4; ++j) {
        int2 q = ip + int2(j & 1, j >> 1); w[j] = 0;
        if (any(q < 0) || any(q >= int2(r_traceSize))) continue;
        float4 gp = t_geoPrev.Load(int3(q, 0));
        if (gp.w <= 0 || abs(gp.w - expect) > tol || dot(gp.xyz, s.n) < r_normalMin) continue;
        w[j] = ((j & 1) ? f.x : 1 - f.x) * ((j >> 1) ? f.y : 1 - f.y) + 0.02; wSum += w[j];
    }
    if (wSum <= 0) return false;
    // The nearest of the four when it passed: under a steady motion (and under jitter) each of last frame's reservoirs
    // then goes to one pixel. Picking by bilinear weight copies some to several pixels and loses others, and the
    // copies are noise the denoiser cannot average away. Only where the nearest failed is one of the others drawn.
    int pick = (f.x >= 0.5 ? 1 : 0) + (f.y >= 0.5 ? 2 : 0);
    if (w[pick] <= 0) { float u = Next(seed) * wSum; for (j = 0; j < 4; ++j) { if (w[j] <= 0) continue; pick = j; u -= w[j]; if (u <= 0) break; } }
    prev = LoadReservoir(ip + int2(pick & 1, pick >> 1), g_prevCameraPos);
    prev.M = min(prev.M, float(r_maxHistory)); prev.age = min(prev.age + 1, 127u);
    return prev.M > 0;
}
// A pixel traces on one frame in r_rate; which frame is staggered over the 8 x 8 thread groups, not over single
// pixels: a group in which only every second pixel traces costs the card as much as one in which all do (measured:
// a pixel checkerboard saved 8 % of the pass, not half).
uint Stagger(uint2 hp) { uint2 b = hp >> 3; return r_rate >= 4 ? ((b.y & 1) ? ((b.x & 1) ? 1u : 3u) : ((b.x & 1) ? 2u : 0u)) : r_rate == 2 ? ((b.x + b.y) & 1u) : 0u; }

[numthreads(8, 8, 1)]
void rg_sample(uint3 id : SV_DispatchThreadID)
{
    s_feedbackRatio = r_ratio;
    uint2 hp = id.xy; if (any(hp >= r_traceSize)) return;
    GSurf s;
    if (!GBuffer(hp * r_ratio, s)) { StoreReservoir(hp, Empty()); return; }
    uint seed = Seed(hp, 1);
    float3 from = s.pos + s.n * Bias(s.dist);
    Reservoir prev; bool have = (r_flags & RG_TEMPORAL) && !(r_flags & RG_RESET) && History(hp, s, seed, prev);
    if (!have) prev = Empty();

    uint rate = max(r_rate, 1u), slot = r_frame + Stagger(hp), turn = slot / rate;
    bool traces = !have || slot % rate == 0;
    if (!traces) { StoreReservoir(hp, prev); return; }   // (W stands as it is: the surface is the same one)

    // One loop, one ray and one Shade() in it, for both kinds of turn (two copies would cost a wave of pixels both).
    // Turn 0 is a validation: the ray goes to the reservoir's own sample, and what it finds today replaces what was
    // stored - the light there (worked out with the sample's own random numbers, see Reservoir), or, when something
    // is now in the way, that thing and its light. W and M stand in both cases: the reservoir chose a DIRECTION, W
    // is one over that direction's chance, and the estimate stays unbiased for whatever the direction shows now.
    // (Two things that look right and are not: starting the reservoir anew from what the ray hit, with a cosine
    // sample's weight - the direction was chosen for the light that is gone, not by cosine; and dropping the reservoir
    // for a fresh sample - the reservoirs that survive are then the ones that held some OTHER light, with weights that
    // stand for all the light there was, and the room brightens when a door shuts.)
    bool validate = have && (r_flags & RG_VALIDATE) && r_validateEvery && (turn + Hash(hp.x + hp.y * 65536u)) % r_validateEvery == 0;
    float3 dv = 0; float lenv = 0; if (validate) ToSample(prev, from, dv, lenv);
    // new samples: cosine-weighted directions, so each one's weight (target over density) is its luma times pi
    Reservoir r = Empty(); float wSum = 0; uint spp = max(g_giSpp, 1u);
    for (uint k = validate ? 0 : 1; k <= spp; ++k) {
        bool v = k == 0; uint n = g_frame * spp + (v ? 0 : k - 1);
        float3 d = dv; if (!v) d = CosineSample(s.n, float2(Rand(hp, n, 0), Rand(hp, n, 1)));
        float much = 1;
#ifdef RT_PATH
        if (!v && g_ptGlowCount) { const float u0 = Next(seed), u1 = Next(seed), u2 = Next(seed); much = GlowDirection(from, s.n, s.n, u0, u1, u2, d); }   // (0: into the surface; it counts as a sample that found nothing)
#endif
        RtHit h; bool hit = Closest(from, d, 0, g_giRayLength, h);
        bool same = v && (prev.sky ? !hit : (hit && abs(h.t - lenv) < r_validateTol * lenv + 2 * g_rayBias));
        uint sd = same ? prev.seed : MakeSeed(hp, n);
        float3 lo = ClampLuma(hit ? ShadeSeeded(sd, from + d * h.t, d, h) : Sky(d));
        if (v) { if (!same) { prev.seed = sd; prev.sky = !hit; prev.pos = hit ? from + d * h.t : d; prev.n = HIT_FACE(h); } prev.Lo = lo; prev.age = 0; StoreReservoir(hp, prev); return; }
        float w = Luma(lo) * 3.14159265 * much; wSum += w;
        if (k == 1 || Next(seed) * wSum < w) { r.seed = sd; r.sky = !hit; r.pos = hit ? from + d * h.t : d; r.n = HIT_FACE(h); r.Lo = lo; }
    }
    r.M = spp; r.age = 0;
    if (have) {
        float w = Target(prev, s.pos, s.n) * prev.W * prev.M; wSum += w;
        if (Next(seed) * wSum < w) { float m = r.M; r = prev; r.M = m; }
        r.M += prev.M;
    }
    float p = Target(r, s.pos, s.n);
    r.W = p > 0 ? wSum / (r.M * p) : 0;
    StoreReservoir(hp, r);
}

// rg_sample with one new sample a pixel, its shadow rays gathered into one list for each 8 x 8 group before they are
// traced (as rt_gi.hlsl's tracePacked, whose slots and list it shares): the same rays, random numbers and reservoirs.
// Used when RestirSettings::packed is set, g_giSpp is 1 and RT_FLAG_ALL_LIGHTS is off.
[numthreads(GG, GG, 1)]
void rg_sample_packed(uint3 id : SV_DispatchThreadID, uint me : SV_GroupIndex)
{
    s_feedbackRatio = r_ratio;
    uint2 hp = id.xy; uint at;
    if (me == 0) { gs_front = 0; gs_back = 0; }
    gs_slot[me].sun = 0; gs_slot[me].lamp = 0;
    GroupMemoryBarrierWithGroupSync();
    GSurf s = (GSurf)0; Reservoir prev = Empty(); RtHit h = (RtHit)0;
    bool inside = all(hp < r_traceSize), surface = false, have = false, traces = false, validate = false, hit = false, same = false;
    uint seed = Seed(hp, 1), sd = 0; float3 from = 0, d = 0, base = 0, albedo = 0;
    if (inside) surface = GBuffer(hp * r_ratio, s);
    if (surface) {
        from = s.pos + s.n * Bias(s.dist);
        if ((r_flags & RG_TEMPORAL) && !(r_flags & RG_RESET)) have = History(hp, s, seed, prev);
        if (!have) prev = Empty();
        uint rate = max(r_rate, 1u), slot = r_frame + Stagger(hp), turn = slot / rate;
        traces = !have || slot % rate == 0;
        validate = traces && have && (r_flags & RG_VALIDATE) && r_validateEvery && (turn + Hash(hp.x + hp.y * 65536u)) % r_validateEvery == 0;
    }
    if (traces) {
        float lenv = 0;
        if (validate) ToSample(prev, from, d, lenv); else d = CosineSample(s.n, float2(Rand(hp, g_frame, 0), Rand(hp, g_frame, 1)));
        hit = Closest(from, d, 0, g_giRayLength, h);
        same = validate && (prev.sky ? !hit : (hit && abs(h.t - lenv) < r_validateTol * lenv + 2 * g_rayBias));
        sd = same ? prev.seed : MakeSeed(hp, g_frame);
        if (!hit) base = Sky(d);
        else {
            float3 p = from + d * h.t; uint2 sp = uint2(sd & 63, (sd >> 6) & 63); uint k = sd >> 12; bool lit;
            base = ShadeUnlit(sp, k, p, h, lit);
            if (lit) {
                albedo = Thrown(h.albedo);
                gs_slot[me].from = p + h.normal * g_rayBias; gs_slot[me].body = g_rtBody; gs_slot[me].seed = sd;
                float nl = (g_flags & RT_FLAG_SUN) ? dot(h.normal, g_toSun) : 0;
                if (nl > 0) { gs_slot[me].sun = PackC(g_sunColor * nl); InterlockedAdd(gs_front, 1, at); gs_list[at] = me; }
                uint first, lights; bool grid;
                if (LightList(p, first, lights, grid)) {
                    float3 to; float tMax; float3 c = albedo * LocalLightPick(p, h.normal, Rand(sp, k, 4), Rand(sp, k, 5), first, lights, grid, to, tMax);
                    if (tMax < 0) base += c;
                    else if (any(c > 0)) { gs_slot[me].lamp = PackC(c); gs_slot[me].to = to; gs_slot[me].tMax = tMax; InterlockedAdd(gs_back, 1, at); gs_list[2 * GN - 1 - at] = me; }
                }
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    uint suns = gs_front, rays = suns + gs_back;
    for (uint i = me; i < rays; i += GN) {
        bool sun = i < suns; uint o = sun ? gs_list[i] : gs_list[2 * GN - 1 - (i - suns)], os = gs_slot[o].seed; uint2 op = uint2(os & 63, (os >> 6) & 63);
        float3 to = sun ? SunSample(float2(Rand(op, os >> 12, 2), Rand(op, os >> 12, 3))) : gs_slot[o].to; g_rtBody = gs_slot[o].body;
        float3 v = Visibility(gs_slot[o].from, to, 0, sun ? g_shadowRayLength : gs_slot[o].tMax);
        if (sun) gs_slot[o].sun = PackC(UnpackC(gs_slot[o].sun) * v); else gs_slot[o].lamp = PackC(UnpackC(gs_slot[o].lamp) * v);
    }
    GroupMemoryBarrierWithGroupSync();
    if (!inside) return;
    if (!surface) { StoreReservoir(hp, Empty()); return; }
    if (!traces) { StoreReservoir(hp, prev); return; }
    // from here as rg_sample
    float3 sunlight = UnpackC(gs_slot[me].sun);
    if (any(sunlight > 0)) sunlight = albedo * SunTint(sunlight, 1, d);
    float3 lo = ClampLuma(base + sunlight + UnpackC(gs_slot[me].lamp));
    if (validate) { if (!same) { prev.seed = sd; prev.sky = !hit; prev.pos = hit ? from + d * h.t : d; prev.n = HIT_FACE(h); } prev.Lo = lo; prev.age = 0; StoreReservoir(hp, prev); return; }
    Reservoir r = Empty(); float wSum = Luma(lo) * 3.14159265;
    r.seed = sd; r.sky = !hit; r.pos = hit ? from + d * h.t : d; r.n = HIT_FACE(h); r.Lo = lo; r.M = 1;
    if (have) {
        float w = Target(prev, s.pos, s.n) * prev.W * prev.M; wSum += w;
        if (Next(seed) * wSum < w) { float m = r.M; r = prev; r.M = m; }
        r.M += prev.M;
    }
    float p1 = Target(r, s.pos, s.n);
    r.W = p1 > 0 ? wSum / (r.M * p1) : 0;
    StoreReservoir(hp, r);
}

// ---- neighbours, the visibility check, the pixel's light ---------------------------------------------------------------
// t_geo: this frame's trace-grid geometry; t_r0..2: this frame's reservoirs (rg_sample's). u_0: the light.
float3 DebugRamp(float v) { v = saturate(v); return float3(v, 1 - abs(v * 2 - 1), 1 - v) * 0.5; }   // blue (0) through green to red (1)
[numthreads(8, 8, 1)]
void rg_spatial(uint3 id : SV_DispatchThreadID)
{
    s_feedbackRatio = r_ratio;
    int2 hp = id.xy; if (any(uint2(hp) >= r_traceSize)) return;
    GSurf s;
    if (!GBuffer(hp * r_ratio, s)) { u_0[hp] = 0; return; }
    uint seed = Seed(hp, 2);
    Reservoir own = LoadReservoir(hp, g_cameraPos), sel = own;
    float wSum = Target(own, s.pos, s.n) * own.W * own.M; bool foreign = false;

    const int kMost = 8; float3 nx[kMost], nn[kMost]; float nm[kMost]; int taken = 0;
    if (r_flags & RG_SPATIAL) {
        int count = min(int(r_spatialCount) * (own.M < 4 ? 2 : 1), kMost);   // a pixel with little history (just uncovered) leans on its neighbours more
        for (int i = 0; i < count; ++i) {
            float rad = r_spatialRadius * sqrt(Next(seed)), ang = Next(seed) * 6.2831853;
            int2 q = hp + int2(round(float2(cos(ang), sin(ang)) * rad));
            if (all(q == hp) || any(q < 0) || any(q >= int2(r_traceSize))) continue;
            float4 gq = t_geo.Load(int3(q, 0));
            if (gq.w <= 0 || dot(gq.xyz, s.n) < r_normalMin) continue;
            float3 xq = TracePos(q, gq.w), off = xq - s.pos;
            if (abs(dot(s.n, off)) > 0.25 * length(off) + 0.002 * s.dist) continue;   // not this surface (the same test as the denoiser's)
            Reservoir r = LoadReservoir(q, g_cameraPos); if (r.M <= 0) continue;
            // moving the sample from the neighbour's point to this one changes the solid angle it stands for
            float jac = 1;
            if (!r.sky && !(r_flags & RG_NO_JACOBIAN)) {
                float3 vq = xq - r.pos, vx = s.pos - r.pos; float dq2 = dot(vq, vq), dx2 = dot(vx, vx);
                float cq = dot(r.n, vq) / sqrt(max(dq2, 1e-8)), cx = dot(r.n, vx) / sqrt(max(dx2, 1e-8));
                if (cq <= 1e-3 || cx <= 0 || dx2 < 1e-4) continue;
                jac = (cx / cq) * (dq2 / dx2);
                if (jac > r_jacobianMax || jac < 1 / r_jacobianMax) continue;   // (a sample that changes this much is one this pixel could hardly have made)
            }
            float w = Target(r, s.pos, s.n) * r.W * r.M * jac; wSum += w;
            if (w > 0 && Next(seed) * wSum < w) { sel = r; foreign = true; }
            nx[taken] = xq; nn[taken] = gq.xyz; nm[taken] = r.M; ++taken;
        }
    }
    // The merged weight: the sum over the count of those that could have produced the chosen sample (it lies in
    // their hemisphere). Counting every neighbour would darken corners, where half the neighbours face away.
    float p = Target(sel, s.pos, s.n), z = own.M;
    for (int k = 0; k < taken; ++k) {
        float3 d; float len; bool faces = ToSample(sel, nx[k], d, len);
        if ((r_flags & RG_NO_ZFIX) || (faces && dot(nn[k], d) > 0)) z += nm[k];
    }
    float W = p > 0 && z > 0 ? wSum / (z * p) : 0;
    float3 d; float len; ToSample(sel, s.pos, d, len);
    if (foreign && W > 0 && (r_flags & RG_VISIBILITY)) {
        // the neighbour saw this point; does this pixel? (light through thin walls, contact shadows)
        float3 from = s.pos + s.n * Bias(s.dist), to = sel.sky ? sel.pos : sel.pos - from; float tMax = g_giRayLength;
        if (!sel.sky) { float l = length(to); to /= max(l, 1e-4); tMax = l - max(0.01 * l, g_rayBias); }
        if (tMax > 0 && !any(Visibility(from, to, 0, tMax) > 0)) {
            if (r_flags & RG_FALLBACK) { sel = own; W = own.W; ToSample(sel, s.pos, d, len); } else W = 0;
        }
    }
    float3 c = ClampLuma(sel.Lo * (max(dot(s.n, d), 0) * W / 3.14159265));
    float dist = sel.sky ? ((g_flags & RT_FLAG_OCCLUDER_DIST) ? min(g_giRayLength, 60000.0) : 0) : len;
    if (r_debug == 1) c = min(own.W / 3.14159265, 4) * 0.25;                  // the reservoir's weight: 1 / (pi x the chance of its sample); grey 0.25 = an ordinary cosine sample head-on
    else if (r_debug == 2) c = DebugRamp(own.age / 32.0);                      // frames since the sample was made or validated
    else if (r_debug == 3) c = DebugRamp(own.M / max(float(r_maxHistory + 1), 1));   // samples the reservoir stands for
    else if (r_debug == 4) c = foreign ? (W > 0 ? float3(0, 0.5, 0) : float3(0.5, 0, 0)) : 0.1;   // green: a neighbour's sample was used; red: it was blocked
    if ((g_flags & RT_FLAG_CACHE) && c_debug) { float3 e; c = CacheLight(s.pos, s.n, 0x80038000u, e) ? e : float3(0.25, 0, 0.25); }   // the radiance cache at the visible surface (rt_cache.hlsli; magenta: no answer)
    u_0[hp] = float4(c, dist);
}

// ---- to the rendered rectangle -------------------------------------------------------------------------------------------
// t_geo: the trace grid's geometry; t_a: the (denoised) light on the trace grid. u_0: rgb the light, a = 1 (0: sky).
[numthreads(8, 8, 1)]
void rg_upsample(uint3 id : SV_DispatchThreadID)
{
    int2 px = id.xy; if (px.x >= (int)r_rectSize.x || px.y >= (int)r_rectSize.y) return;
    GSurf s;
    if (!GBuffer(px, s)) { u_0[px] = 0; return; }
    float2 h = float2(px) / r_ratio; int2 base = int2(floor(h)); float2 f = h - base;   // trace pixel hx sits on rectangle pixel hx * ratio
    int2 last = int2(r_traceSize) - 1;
    float3 sum = 0, best = 0; float wSum = 0, wBest = -1;
    for (int j = 0; j < 4; ++j) {
        int2 o = int2(j & 1, j >> 1), q = min(base + o, last);
        float4 gq = t_geo.Load(int3(q, 0)); if (gq.w <= 0) continue;
        float3 off = TracePos(q, gq.w) - s.pos;
        float w = (o.x ? f.x : 1 - f.x) * (o.y ? f.y : 1 - f.y) + 0.01;
        w *= exp(-abs(dot(s.n, off)) / (0.25 * length(off) + 0.001 * s.dist)) * pow(saturate(dot(s.n, gq.xyz)), 8);
        float3 c = t_a.Load(int3(q, 0)).rgb;
        if (w > wBest) { wBest = w; best = c; }
        sum += c * w; wSum += w;
    }
    u_0[px] = float4(wSum > 1e-4 ? sum / wSum : best, 1);
}
