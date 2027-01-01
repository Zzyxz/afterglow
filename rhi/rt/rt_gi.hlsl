// One-bounce diffuse indirect light at half resolution (check R10).
//
// trace (dispatch over the half resolution; p_a = 2, the size ratio):
//   from the surface at full-resolution pixel (2x, 2y), g_giSpp cosine-weighted rays (1 in the game). At the hit: the
//   object's colour, its own glow, the sun through a shadow ray into the sun's disc, one local light picked at random
//   with a shadow ray, and - when the hit point was on screen last frame - last frame's indirect light there, which
//   makes later frames carry further bounces. A miss returns the game's ambient for that direction (the sky outdoors,
//   the cell's ambient indoors).
//   Output u_0: rgb = the cosine-weighted mean of incoming radiance. This is the quantity the game's ambient amb(N) is:
//   surface colour times it is the reflected indirect light. a = mean hit distance (0 for all misses).
//   t_geo: full-resolution geometry; t_geoPrev: last frame's half-resolution geometry; t_a: last frame's result (half);
//   t_b: last frame's lit picture at full resolution (RT_FLAG_LIT; see Shade).
//
// upsample (dispatch over the full resolution): half-resolution result (t_a) with its geometry (t_geoPrev slot = this
//   frame's half-resolution geometry) to full resolution (u_0), weighting the four nearest by plane and normal.
#include "rt_common.hlsli"
#include "rt_cache.hlsli"   // the world-space radiance cache (RT_FLAG_CACHE; docs\port\rt_bounces.md)

// The colour a surface gives the light it throws back. F4RHI_GI_COLOUR: with less than 100 % the surface's colour is drawn
// towards the grey of the same luminance, so that a sunlit red wall lights the street as brightly as before but less red. The
// constant is the grey's share, 0 (as given by whoever does not know of it): the surface's own colour.
#define g_bounceGrey g_pad2
float3 Thrown(float3 albedo) { return lerp(albedo, Luma(albedo).xxx, saturate(g_bounceGrey)); }
// The same switch for the colour of the sunlight itself. The game lights whatever the sun does not reach with its ambient
// alone, outdoors a blue sky; bounced sunlight is as bright there and white, and orange-brown paint which the original shows
// as mustard yellow turns orange (measured at one wall by day: green / red 0.58 in the original, 0.37 with white light,
// 0.59 with the ambient's colour). So the sun's part of the light at a hit goes from the sun's colour towards that of the
// game's ambient from the hit's direction, at the same luminance (light that has that colour already stays as it is: this
// is applied at every bounce). share: how much of the light is the sun's, 0..1. Lamps, fires and glowing things keep theirs.
float3 SunTint(float3 light, float share, float3 d)
{
    float3 sky = Sky(d); float ls = Luma(sky);
    if (g_bounceGrey <= 0 || share <= 0 || ls <= 1e-5) return light;
    return lerp(light, sky * (Luma(light) / ls), saturate(g_bounceGrey) * saturate(share));
}

// What a hit sends back along the ray. Light arriving there, in order of preference:
//   the hit was on screen last frame and RT_FLAG_LIT: last frame's lit picture (t_b: all the diffuse light the game
//     and these passes put on that pixel - sun, every local light with the game's own shadows, indirect light), so the
//     hit costs one texture read and no ray, and every frame adds a bounce;
//   else the sun (one shadow ray into its disc) + the local lights (one shadow ray, LocalLights) + further bounces:
//     last frame's indirect light there if the hit was on screen (RT_FLAG_FEEDBACK), else the radiance cache's light
//     at the hit (RT_FLAG_CACHE, rt_cache.hlsli: every bounce, on screen or not), else a share of the ambient.
// ShadeUnlit is the part that needs no ray: the glow and the further bounces (or, with the lit picture, everything:
// `lit` is then false and there is nothing more to add).
static uint s_feedbackRatio = 2;   // game pixels a pixel of last frame's indirect light (t_a, t_geoPrev); rt_restir_gi.hlsl sets its own
float3 ShadeUnlit(uint2 px, uint k, float3 at, inout RtHit h, out bool lit)
{
    lit = false;
    if (h.back && (g_flags & RT_FLAG_BACK_BLACK)) return 0;
    if (h.inst != ~0u && (g_instances[h.inst].flags & RT_INST_NOGLOW)) h.emissive = 0;   // its light comes through LocalLights (and to the pixel itself through rt_lights): not twice
    float3 bounce = g_offscreenBounce * Sky(h.normal);
    bool cache = false, seen = false; if (g_flags & RT_FLAG_CACHE) cache = RcHere(at, h.normal);   // seen: the screen gave the further bounces
#ifndef RT_CACHE_UPDATE
    if ((g_flags & (RT_FLAG_FEEDBACK | RT_FLAG_LIT)) && !(cache && (c_flags & RC_ALWAYS))) {
        float4 c = mul(g_worldToPrevClip, float4(at, 1));
        float2 uv = float2(c.x / c.w * 0.5 + 0.5, 0.5 - c.y / c.w * 0.5);
        if (c.w > 0 && all(uv > 0) && all(uv < 1)) {
            int2 hp = int2(uv * g_size / s_feedbackRatio); float4 gp = t_geoPrev.Load(int3(hp, 0));
            float expect = length(at - g_prevCameraPos);
            if (gp.w > 0 && abs(gp.w - expect) < 0.03 * expect + 2 && dot(gp.xyz, h.normal) > 0.5) {
                if (g_flags & RT_FLAG_LIT) return h.emissive + Thrown(h.albedo) * max(t_b.Load(int3(hp * s_feedbackRatio, 0)).rgb, 0) * g_litScale;   // (the pixel the geometry test was made for)
                bounce = t_a.Load(int3(hp, 0)).rgb; seen = true;
            }
        }
    }
#endif
    if (cache && !seen) bounce = (c_flags & RC_ADD) ? bounce + CacheBounce(px, k, at, h.normal, 0) : CacheBounce(px, k, at, h.normal, bounce);   // the cell's light in place of the share of the ambient, or (RC_ADD) on top of it
    lit = true; return h.emissive + Thrown(h.albedo) * bounce;
}
#ifdef RT_PATH
float3 PathTail(uint2 px, uint k, float3 at, RtHit h, float3 d);
#include "rt_path.hlsli"
float3 PathTail(uint2 px, uint k, float3 at, RtHit h, float3 d)
{
    if (!(g_ptFlags & PT_TAIL)) return g_offscreenBounce * Sky(h.normal);
    bool lit; h.emissive = 0; h.albedo = 1; return ShadeUnlit(px, k, at, h, lit);
}
#endif
float3 Shade(uint2 px, uint k, float3 at, float3 d, RtHit h)
{
#ifdef RT_PATH
    return PathLight(px, k, at, d, h, g_ptBounces);
#endif
    bool lit; float3 c = ShadeUnlit(px, k, at, h, lit); if (!lit) return c;
    float3 light = 0, from = at + h.normal * g_rayBias;
#ifdef RT_GI_ONE_LOOP   // the sun's ray and the lamp's through ONE loop over one ray query (the same rays): every copy of the query's loop is dear on AMD's hardware (docs\port\amd_rt.md)
    if (!(g_flags & RT_FLAG_ALL_LIGHTS)) {
        float3 lamp = 0, toLamp = 0; float lampMax = -1, sunNl = (g_flags & RT_FLAG_SUN) ? dot(h.normal, g_toSun) : 0; uint first, count; bool grid;
        if (LightList(at, first, count, grid)) lamp = LocalLightPick(at, h.normal, Rand(px, k, 4), Rand(px, k, 5), first, count, grid, toLamp, lampMax);
        if (lampMax < 0) light += lamp;
        [loop] for (uint r = 0; r < 2; ++r) {
            bool sun = r == 0; if (sun ? sunNl <= 0 : lampMax < 0 || !any(lamp > 0)) continue;
            float3 got = (sun ? g_sunColor * sunNl : lamp) * Visibility(from, sun ? SunSample(float2(Rand(px, k, 2), Rand(px, k, 3))) : toLamp, 0, sun ? g_shadowRayLength : lampMax); light += sun ? SunTint(got, 1, d) : got;
        }
        return c + Thrown(h.albedo) * light;
    }
#endif
    if (g_flags & RT_FLAG_SUN) {
        float nl = dot(h.normal, g_toSun);
        if (nl > 0) { light = g_sunColor * nl * Visibility(from, SunSample(float2(Rand(px, k, 2), Rand(px, k, 3))), 0, g_shadowRayLength); light = SunTint(light, 1, d); }
    }
    light += LocalLights(at, h.normal, from, Rand(px, k, 4), Rand(px, k, 5));
    return c + Thrown(h.albedo) * light;
}

[numthreads(8, 8, 1)]
void trace(uint3 id : SV_DispatchThreadID)
{
    uint2 hp = id.xy, px = hp * p_a;
    if (px.x >= (uint)g_size.x || px.y >= (uint)g_size.y) return;
    float3 pos;
    if (!SurfaceAt(px, pos)) { u_0[hp] = 0; return; }
    float3 n = ShadingNormal(px);
    if ((g_flags & RT_FLAG_CACHE) && c_debug) { float3 e; u_0[hp] = CacheLight(pos, n, 0x80038000u, e) ? float4(e, 1) : float4(0.25, 0, 0.25, 0); return; }   // (debug: the cache at the visible surface; magenta where it has no answer)
    float3 from = pos + n * Bias(length(pos - g_cameraPos));
    uint spp = max(g_giSpp, 1u); float3 sum = 0; float tSum = 0;
    for (uint s = 0; s < spp; ++s) {
        uint k = g_frame * spp + s;
        float3 d = CosineSample(n, float2(Rand(hp, k, 0), Rand(hp, k, 1)));
        RtHit h; float3 c;
        if (Closest(from, d, 0, g_giRayLength, h)) { c = Shade(hp, k, from + d * h.t, d, h); tSum += h.t; }
        else { c = Sky(d); if (g_flags & RT_FLAG_OCCLUDER_DIST) tSum += min(g_giRayLength, 60000.0); }   // (for NRD a miss is a far hit, not "no distance")
        float l = Luma(c); if (l > g_giClamp) c *= g_giClamp / l;   // one very bright sample would take seconds to fade
        sum += c;
    }
    u_0[hp] = float4(sum / spp, p_a == 1 ? 1 : tSum / spp);   // at full resolution (Settings::giFull) this is the result itself: a = 1 marks a traced surface, as the upsample does
}
#ifndef RT_CACHE_UPDATE
// tracePacked: the same rays with the same random numbers as trace (one a pixel), arranged for hardware that steps many
// rays in lockstep and is held up by the longest of them (AMD's; Settings::giPacked). In groups of GG x GG pixels every
// pixel's first ray is traced and shaded without shadows; the shadow rays of the hits (at most two: the sun, one lamp) go
// into one list without gaps, so that no lane idles because its pixel saw the sky, and one loop traces both kinds.
// 8 x 8 was the fastest of the sizes tried (16 x 16 takes 1.35 times as long).
// (Tracing the first rays in order of their direction as well was measured, and cost more than it gave: docs\port\amd_rt.md.)
#define GG 8
#define GN (GG * GG)
struct GiSlot { float3 from; float3 to; float tMax; uint2 sun, lamp; uint body, seed; };   // colours as three halves
groupshared GiSlot gs_slot[GN];
groupshared uint gs_list[2 * GN], gs_front, gs_back;   // gs_list: sun rays from the front, lamp rays from the back
uint2 PackC(float3 c) { c = min(c, 65000); return uint2(f32tof16(c.x) | f32tof16(c.y) << 16, f32tof16(c.z)); }
float3 UnpackC(uint2 v) { return float3(f16tof32(v.x & 0xffff), f16tof32(v.x >> 16), f16tof32(v.y)); }
bool GiRay(uint2 hp, uint k, out float3 from, out float3 d)
{
    uint2 px = hp * p_a; float3 pos; from = 0; d = float3(0, 0, 1);
    if (px.x >= (uint)g_size.x || px.y >= (uint)g_size.y || !SurfaceAt(px, pos)) return false;
    float3 n = ShadingNormal(px); from = pos + n * Bias(length(pos - g_cameraPos));
    d = CosineSample(n, float2(Rand(hp, k, 0), Rand(hp, k, 1))); return true;
}
[numthreads(GG, GG, 1)]
void tracePacked(uint3 group : SV_GroupID, uint3 at2 : SV_GroupThreadID, uint s : SV_GroupIndex)
{
    uint2 corner = group.xy * GG, hp = corner + at2.xy; uint k = g_frame, at;
    if (s == 0) { gs_front = 0; gs_back = 0; }
    gs_slot[s].sun = 0; gs_slot[s].lamp = 0;
    GroupMemoryBarrierWithGroupSync();
    float3 from, d, base = 0, albedo = 0; float t = 0; bool surface = GiRay(hp, k, from, d);
    if (surface) {
        RtHit h;
        if (Closest(from, d, 0, g_giRayLength, h)) {
            float3 p = from + d * h.t; bool lit; base = ShadeUnlit(hp, k, p, h, lit); t = h.t;
            if (lit) {
                albedo = Thrown(h.albedo);
                float3 off = p + h.normal * g_rayBias; gs_slot[s].from = off; gs_slot[s].body = g_rtBody;   // (the ray may be traced by another pixel's lane)
                float nl = (g_flags & RT_FLAG_SUN) ? dot(h.normal, g_toSun) : 0;
                if (nl > 0) { gs_slot[s].sun = PackC(g_sunColor * nl); InterlockedAdd(gs_front, 1, at); gs_list[at] = s; }
                uint first, lights; bool grid;
                if (LightList(p, first, lights, grid)) {
                    float3 to; float tMax; float3 c = albedo * LocalLightPick(p, h.normal, Rand(hp, k, 4), Rand(hp, k, 5), first, lights, grid, to, tMax);
                    if (tMax < 0) base += c;
                    else if (any(c > 0)) { gs_slot[s].lamp = PackC(c); gs_slot[s].to = to; gs_slot[s].tMax = tMax; InterlockedAdd(gs_back, 1, at); gs_list[2 * GN - 1 - at] = s; }
                }
            }
        } else { base = Sky(d); if (g_flags & RT_FLAG_OCCLUDER_DIST) t = min(g_giRayLength, 60000.0); }
    }
    GroupMemoryBarrierWithGroupSync();
    uint suns = gs_front, rays = suns + gs_back;
    for (uint r = s; r < rays; r += GN) {
        bool sun = r < suns; uint o = sun ? gs_list[r] : gs_list[2 * GN - 1 - (r - suns)]; uint2 op = corner + uint2(o % GG, o / GG);
        float3 to = sun ? SunSample(float2(Rand(op, k, 2), Rand(op, k, 3))) : gs_slot[o].to; g_rtBody = gs_slot[o].body;
        float3 v = Visibility(gs_slot[o].from, to, 0, sun ? g_shadowRayLength : gs_slot[o].tMax);
        if (sun) gs_slot[o].sun = PackC(UnpackC(gs_slot[o].sun) * v); else gs_slot[o].lamp = PackC(UnpackC(gs_slot[o].lamp) * v);
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(hp * p_a >= uint2(g_size))) return;
    if (!surface) { u_0[hp] = 0; return; }
    if ((g_flags & RT_FLAG_CACHE) && c_debug) { float3 p, e; SurfaceAt(hp * p_a, p); u_0[hp] = CacheLight(p, ShadingNormal(hp * p_a), 0x80038000u, e) ? float4(e, 1) : float4(0.25, 0, 0.25, 0); return; }   // as in trace
    float3 sunlight = UnpackC(gs_slot[s].sun);
    if (any(sunlight > 0)) sunlight = albedo * SunTint(sunlight, 1, d);
    float3 c = base + sunlight + UnpackC(gs_slot[s].lamp);
    float l = Luma(c); if (l > g_giClamp) c *= g_giClamp / l;
    u_0[hp] = float4(c, p_a == 1 ? 1 : t);
}
// traceHalf (Settings::giHalf; F4RHI_GI_HALF): half the pixels a frame, in a checkerboard that swaps every frame, the rays packed as above. A thread has two pixels
// side by side: it traces one and fills the other from the traced ones around it on the same surface, so no part of a wave stands idle. After StarMrGamer's
// F4RHI_GI_CHECKER (Fallout4-RT pull request 27), written anew for the packed lists.
groupshared float4 gs_lit[GN], gs_at[GN];
uint2 HalfOf(uint2 id) { return uint2(id.x * 2 + ((id.y + g_frame) & 1), id.y); }
[numthreads(GG, GG, 1)]
void traceHalf(uint3 group : SV_GroupID, uint3 at2 : SV_GroupThreadID, uint s : SV_GroupIndex)
{
    uint2 corner = group.xy * GG; const uint2 id = corner + at2.xy, hp = HalfOf(id), gap = uint2(id.x * 2 + 1 - (hp.x & 1), id.y); uint k = g_frame >> 1, at;   // (a pixel traced every other frame still gets every member of its sequence)
    if (s == 0) { gs_front = 0; gs_back = 0; }
    gs_slot[s].sun = 0; gs_slot[s].lamp = 0;
    GroupMemoryBarrierWithGroupSync();
    float3 from, d, base = 0, albedo = 0; float t = 0; bool surface = GiRay(hp, k, from, d);
    if (surface) {
        RtHit h;
        if (Closest(from, d, 0, g_giRayLength, h)) {
            float3 p = from + d * h.t; bool lit; base = ShadeUnlit(hp, k, p, h, lit); t = h.t;
            if (lit) {
                albedo = Thrown(h.albedo);
                float3 off = p + h.normal * g_rayBias; gs_slot[s].from = off; gs_slot[s].body = g_rtBody;   // (the ray may be traced by another pixel's lane)
                float nl = (g_flags & RT_FLAG_SUN) ? dot(h.normal, g_toSun) : 0;
                if (nl > 0) { gs_slot[s].sun = PackC(g_sunColor * nl); InterlockedAdd(gs_front, 1, at); gs_list[at] = s; }
                uint first, lights; bool grid;
                if (LightList(p, first, lights, grid)) {
                    float3 to; float tMax; float3 c = albedo * LocalLightPick(p, h.normal, Rand(hp, k, 4), Rand(hp, k, 5), first, lights, grid, to, tMax);
                    if (tMax < 0) base += c;
                    else if (any(c > 0)) { gs_slot[s].lamp = PackC(c); gs_slot[s].to = to; gs_slot[s].tMax = tMax; InterlockedAdd(gs_back, 1, at); gs_list[2 * GN - 1 - at] = s; }
                }
            }
        } else { base = Sky(d); if (g_flags & RT_FLAG_OCCLUDER_DIST) t = min(g_giRayLength, 60000.0); }
    }
    GroupMemoryBarrierWithGroupSync();
    uint suns = gs_front, rays = suns + gs_back;
    for (uint r = s; r < rays; r += GN) {
        bool sun = r < suns; uint o = sun ? gs_list[r] : gs_list[2 * GN - 1 - (r - suns)]; uint2 op = HalfOf(corner + uint2(o % GG, o / GG));
        float3 to = sun ? SunSample(float2(Rand(op, k, 2), Rand(op, k, 3))) : gs_slot[o].to; g_rtBody = gs_slot[o].body;
        float3 v = Visibility(gs_slot[o].from, to, 0, sun ? g_shadowRayLength : gs_slot[o].tMax);
        if (sun) gs_slot[o].sun = PackC(UnpackC(gs_slot[o].sun) * v); else gs_slot[o].lamp = PackC(UnpackC(gs_slot[o].lamp) * v);
    }
    GroupMemoryBarrierWithGroupSync();
    const bool in0 = all(hp * p_a < uint2(g_size)), in1 = all(gap * p_a < uint2(g_size));
    float3 c = 0; if (surface) { float3 sunlight = UnpackC(gs_slot[s].sun); if (any(sunlight > 0)) sunlight = albedo * SunTint(sunlight, 1, d); c = base + sunlight + UnpackC(gs_slot[s].lamp); float l = Luma(c); if (l > g_giClamp) c *= g_giClamp / l; }
    gs_lit[s] = float4(c, t); gs_at[s] = in0 ? t_geo.Load(int3(hp * p_a, 0)) : 0; if (in0) u_0[hp] = float4(c, t);
    GroupMemoryBarrierWithGroupSync();
    if (!in1) return;
    const float4 g = t_geo.Load(int3(gap * p_a, 0)); if (g.w <= 0) { u_0[gap] = 0; return; }
    const int side = (hp.x & 1) ? 1 : -1; float4 sum = 0, loose = 0; float w = 0, lw = 0;   // the traced ones left, right, above and below (those this group has)
    const int2 near[4] = { int2(at2.xy), int2(at2.xy) + int2(side, 0), int2(at2.xy) + int2(0, -1), int2(at2.xy) + int2(0, 1) };
    for (uint j = 0; j < 4; ++j) {
        if (any(near[j] < 0) || any(near[j] >= GG)) continue;
        const uint q = near[j].y * GG + near[j].x; const float4 gq = gs_at[q]; if (gq.w <= 0) continue;
        const float v = pow(saturate(dot(gq.xyz, g.xyz)), 8) * exp(-abs(gq.w - g.w) / (0.02 * g.w + 1)); sum += gs_lit[q] * v; w += v;
        const float u = (0.15 + saturate(dot(gq.xyz, g.xyz))) * exp(-abs(gq.w - g.w) / (0.12 * g.w)); loose += gs_lit[q] * u; lw += u;   // grass and twigs: no two pixels face one way, the denoiser averages them by distance as well
    }
    if (w > 0.05) { u_0[gap] = sum / w; return; }
    if (lw > 0.15) { u_0[gap] = loose / lw; return; }
    float3 o2, d2; float4 own = 0; if (GiRay(gap, k, o2, d2)) {   // nothing of its surface around it: a ray of its own
        RtHit h; if (Closest(o2, d2, 0, g_giRayLength, h)) { own.rgb = Shade(gap, k, o2 + d2 * h.t, d2, h); own.a = h.t; } else own.rgb = Sky(d2);
        float l = Luma(own.rgb); if (l > g_giClamp) own.rgb *= g_giClamp / l; }
    u_0[gap] = own;
}
#endif
// Outlier split (rtp::Settings::giHalfSplit; F4RHI_RR_GIHALF=2; dispatch of the upsample's shader over the HALF
// resolution with p_b = 0x100, p_c = the factor k as a float). The raw half-resolution trace goes to Ray Reconstruction
// through the upsample, which turns every sample into a tent of 3 x 3 full-resolution pixels. Ordinary noise survives
// that; one rare bright sample on a dark surface becomes a bright 3 x 3 spot, which the model keeps as detail (the
// "stars" of dark rooms). Here a sample brighter than k times the brightest of its neighbours on the same surface is
// cut down to that, and what was cut is kept beside it: rgb = the sample after the cut, a = (what was cut) / (what is
// left). The upsample then spreads rgb as before and puts the cut part back on single pixels (see there): the
// four pixels' share in all, so the mean is what it was; a lone bright pixel is noise to the model, as at full
// resolution. Measured with the model: rhi\rt\test\rr_test_specks.inl. t_a: the raw trace; t_geoPrev: this frame's half-resolution geometry.
void OutlierSplit(uint2 hp)
{
    int2 last = int2((uint2(g_size) - 1) / 2); if (any(int2(hp) > last)) return;
    float4 c = t_a.Load(int3(hp, 0)), g = t_geoPrev.Load(int3(hp, 0));
    float l = Luma(c.rgb), v[8]; uint n = 0;
    if (g.w > 0 && l > 0) for (int j = 0; j < 9; ++j) {
        if (j == 4) continue;
        int2 q = int2(hp) + int2(j % 3 - 1, j / 3 - 1); if (any(q < 0) || any(q > last)) continue;
        float4 gq = t_geoPrev.Load(int3(q, 0)); if (gq.w <= 0 || dot(gq.xyz, g.xyz) < 0.8 || abs(gq.w - g.w) > 0.1 * g.w + 2) continue;
        float lq = Luma(t_a.Load(int3(q, 0)).rgb); uint i = n++; for (; i > 0 && v[i - 1] < lq; --i) v[i] = v[i - 1]; v[i] = lq;   // brightest first
    }
    float m = n ? v[min((p_b >> 9) & 7, n - 1)] : 0, lim = max(asfloat(p_c) * m, 1e-3), e = 0;   // (bits 9..11 of p_b: which neighbour, counted from the brightest)
    if (n >= 3 && l > lim) { e = min(l / lim - 1, 60000.0); c.rgb *= lim / l; }   // (fewer than three neighbours on the surface: nothing to judge it by)
    u_0[hp] = float4(c.rgb, e);
}
// The hands and the weapon in first person (Passes::GiFirstPerson; dispatch over the FULL resolution with p_b = 0x2000 | step).
// Only with the raw trace for Ray Reconstruction: in a dark room with holes in its roof a few rays carry all the light, and
// the model, whose memory of a swaying hand is short, left them standing as dots that flicker (a player's film, 2027-01-01).
// Every point of the hands is within a few units of the camera, so what arrives depends on the way the surface faces and on
// next to nothing else: the mean over pixels that face the same way is the light itself, not a blur of it. Nothing is cut
// off, the brightness stays. Four passes, 1, 3, 9 and 27 pixels wide at 1440 lines. Other pixels are neither read nor written.
float3 FirstPersonAt(float2 px, float raw) { float4 v = mul(g_fpInvProj, float4(NdcOf(px), raw / g_depthMin, 1)); return mul((float3x3)g_viewToWorld, v.xyz / v.w); }
// The share of the light around that reaches a point of the hands past the hands and the weapon themselves, which the ray scene does not hold: 12 points of their own depth within 3 units (4 cm).
// Without it thumb and fist ran into each other once the light on them was clean (laptop test, 2026-12-31).
float FirstPersonCrease(uint2 px, float raw, float3 n)
{
    if (!(g_lsFlags & RT_LS_FP_MATRIX)) return 1;
    const float reach = 3; float3 p = FirstPersonAt(px + 0.5, raw); float unit = length(FirstPersonAt(px + float2(1.5, 0.5), raw) - p); if (!(unit > 1e-5)) return 1;
    float size = clamp(reach / unit, 4, 0.12 * g_size.y), turn = Rand(px, g_frame, 3) * 6.2831853, dark = 0;
    for (uint i = 0; i < 12; ++i) {
        float a = turn + i * 2.3999632; int2 q = int2(px + 0.5 + float2(cos(a), sin(a)) * size * sqrt((i + 0.5) / 12)); if (any(q < 0) || any(q >= int2(g_size))) continue;
        float rq = t_depth.Load(int3(q, 0)); if (rq > g_depthMin) continue;
        float3 to = FirstPersonAt(q + 0.5, rq) - p; float d = length(to); if (d < 1e-4) continue;
        dark += saturate(dot(to / d, n) * 1.15 - 0.15) * saturate(1.5 - d / reach);
    }
    return saturate(1 - dark / 12 * 2.0);
}
void FirstPersonMean(uint2 px)
{
    if (px.x >= (uint)g_size.x || px.y >= (uint)g_size.y) return;
    float raw = t_depth.Load(int3(px, 0)); if (raw > g_depthMin) return;
    float4 g = t_geo.Load(int3(px, 0)); float4 c = t_a.Load(int3(px, 0)); if (g.w <= 0) { u_0[px] = c; return; }
    static const float K[3] = { 6, 4, 1 }; const int step = int(p_b & 0xff); float3 sum = 0; float wSum = 0;
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {
        int2 q = int2(px) + int2(x, y) * step; if (any(q < 0) || any(q >= int2(g_size))) continue;
        if (t_depth.Load(int3(q, 0)) > g_depthMin) continue;
        float4 gq = t_geo.Load(int3(q, 0)); if (gq.w <= 0) continue;
        float w = K[abs(x)] * K[abs(y)] * pow(saturate(dot(g.xyz, gq.xyz)), asfloat(p_c));
        sum += t_a.Load(int3(q, 0)).rgb * w; wSum += w;
    }
    float3 mean = wSum > 0 ? sum / wSum : c.rgb; if (p_a) mean *= lerp(1, FirstPersonCrease(px, raw, g.xyz), p_a * 0.01);
    u_0[px] = float4(mean, c.a);
}
[numthreads(8, 8, 1)]
void upsample(uint3 id : SV_DispatchThreadID)
{
    if (p_b & 0x2000) { FirstPersonMean(id.xy); return; }
    if (p_b & 0x100) { OutlierSplit(id.xy); return; }
    uint2 px = id.xy; if (px.x >= (uint)g_size.x || px.y >= (uint)g_size.y) return;
    float4 g = t_geo.Load(int3(px, 0));
    if (g.w <= 0) { u_0[px] = 0; return; }
    float3 at = g_cameraPos + ViewDir(px + 0.5) * g.w;
    float2 h = (float2(px) - 0.0) * 0.5; int2 base = int2(floor(h)); float2 f = h - base;   // half-resolution pixel hx sits on full-resolution pixel 2 hx
    int2 last = int2((uint2(g_size) - 1) / 2);
    float3 sum = 0, best = 0; float wSum = 0, wBest = -1;
    for (int j = 0; j < 4; ++j) {
        int2 o = int2(j & 1, j >> 1), q = min(base + o, last);
        float4 gq = t_geoPrev.Load(int3(q, 0)); if (gq.w <= 0) continue;
        float3 atQ = g_cameraPos + ViewDir(q * 2 + 0.5) * gq.w;
        float3 off = atQ - at;
        float w = (o.x ? f.x : 1 - f.x) * (o.y ? f.y : 1 - f.y) + 0.01;
        w *= exp(-abs(dot(g.xyz, off)) / (0.25 * length(off) + 0.001 * g.w)) * pow(saturate(dot(g.xyz, gq.xyz)), 8);
        float3 c = t_a.Load(int3(q, 0)).rgb;
        if (w > wBest) { wBest = w; best = c; }
        sum += c * w; wSum += w;
    }
    float3 r = wSum > 1e-4 ? sum / wSum : best;
    uint gain = p_b & 0xff;   // (not 0: t_a is OutlierSplit's result)
    if (gain) {
        // The cut part of a ray: once on the pixel it was traced at (so that pixel holds its whole sample, which is what
        // next frame's hits read of the lit picture: Shade, t_b at 2 hp), and gain - 1 times on ONE other pixel of its
        // 2 x 2 (bit 12 of p_b: 0 the diagonal one, 1 one of the three picked at random each frame), if that pixel is on
        // the same surface.
        uint2 o = px & 1, q = px >> 1; float share = 0;
        if (!any(o)) share = 1;
        else if (gain > 1) { uint pick = (p_b & 0x1000) ? Pcg(q.x + Pcg(q.y + Pcg(g_frame))) % 3u : 2u; if (o.x + o.y * 2 - 1 == pick) share = gain - 1; }
        if (share > 0) { float4 own = t_a.Load(int3(q, 0)), gq = t_geoPrev.Load(int3(q, 0));
            if (!any(o) || (gq.w > 0 && dot(g.xyz, gq.xyz) > 0.8 && abs(gq.w - g.w) < 0.1 * g.w + 2)) r += own.rgb * own.a * share; }
    }
    u_0[px] = float4(r, 1);
}
// downsample (dispatch over the half resolution; only with rtp::Settings::giFull, where the trace ran at full resolution
// with p_a = 1): the full-resolution raw trace (t_a) to the half-resolution texture next frame's hits read for their
// further bounces (Shade: t_a of the trace). The mean of the 2 x 2 traced pixels that lie on the surface of the first.
[numthreads(8, 8, 1)]
void downsample(uint3 id : SV_DispatchThreadID)
{
    uint2 hp = id.xy; uint2 last = uint2(g_size) - 1; if (any(hp * 2 > last)) return;
    float4 g = t_geo.Load(int3(hp * 2, 0));
    if (g.w <= 0) { u_0[hp] = 0; return; }
    float4 sum = 0; float n = 0;
    for (uint j = 0; j < 4; ++j) {
        uint2 q = min(hp * 2 + uint2(j & 1, j >> 1), last); float4 gq = t_geo.Load(int3(q, 0));
        if (gq.w <= 0 || dot(gq.xyz, g.xyz) < 0.9 || abs(gq.w - g.w) > 0.05 * g.w + 2) continue;
        sum += t_a.Load(int3(q, 0)); n += 1;
    }
    u_0[hp] = sum / max(n, 1);
}
