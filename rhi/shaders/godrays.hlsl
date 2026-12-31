// Sun shafts without the sun's shadow cascades (F4RHI_GODRAYS=1; docs\port\main_thread_cost.md 9.9): for every second
// pixel of every second row, the share of the view ray, from the eye to the surface the game drew (or `reach`), that the
// sun reaches, found with `steps` rays toward the sun into the ray tracing scene. Output: that share in the red channel;
// pixels that are not traced are left alone. f4rhi's apply pass (rhi\sun\godrays.inl) filters it and adds the scattered
// light to the scene. The marching is rt\rt_godrays.hlsli, which rt\test checks offline.
// Compiled by rhi\build.ps1 with dxc into out\godrays_ps.h. The vertex shader is rayview.hlsl's.
Texture2D<float> depthTex : register(t0);
RaytracingAccelerationStructure scene : register(t1);
#include "cutout.hlsli"
cbuffer c : register(b0) { row_major float4x4 clipToWorld; uint sizePacked; uint steps; float reach; float sigma; float3 toSun; float depthMin; float3 origin; float airHeight; float2 airDrift; uint airBases; float airSigma; }
static const float airBase = f16tof32(airBases), airWater = f16tof32(airBases >> 16);   // where the fog lies, and the water

static uint g_shaded = 0;   // points in a row, up to the last one asked about, that lay in shadow: after two the next probably does too
float SunReaches(float3 p, float3 s)
{
    RayDesc r; r.Origin = p; r.Direction = s; r.TMin = 0; r.TMax = 1e6;
    // `steps` bit 19 (F4RHI_GODRAYS_OPAQUE): cut-out surfaces (leaves, fences) stop the ray like solid ones, so the loop below
    // never runs: with a low sun a ray crosses whole rows of trees, and each leaf triangle on the way cost a texture read.
    // `steps` bit 22: where the last point was in shadow, the solid things first and then the cut-outs (rt_common.hlsli, Visibility).
    const bool two = g_shaded > 1 && (steps & 0x480000) == 0x400000; RayQuery<RAY_FLAG_NONE> q;
    [loop] for (uint round = two ? 0 : 1; round < 2; ++round) {
        q.TraceRayInline(scene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | ((steps & 0x80000) ? RAY_FLAG_FORCE_OPAQUE : 0), round == 0 ? 0xc1 : two ? 0x22 : 0xe3, r); TRACE(q)
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) { ++g_shaded; return 0; }
    }
    g_shaded = 0; return 1;
}
#define GODRAY_LIT(p, s) SunReaches(p, s)
#include "../rt/rt_godrays.hlsli"

float3 Unproject(float2 ndc, float d) { float4 p = mul(clipToWorld, float4(ndc, d, 1)); return p.xyz / p.w; }

float4 main(float4 pos : SV_Position) : SV_Target
{
    // `steps` bit 16 (F4RHI_GODRAYS_PACK): the traced pixels lie side by side in the top-left quarter of the rectangle
    // (output pixel i, j is the full-resolution pixel 2i, 2j) and every pixel this shader is run for is traced. Without
    // it three pixels of every 2 x 2 block the rasteriser shades are thrown away here, and the ray queries of the
    // fourth run with a quarter of the GPU's lanes in use. The same rays and the same values either way.
    uint2 px = uint2(pos.xy), cell; float2 at = pos.xy;
    // bits 17-18 (F4RHI_GODRAYS_STRIDE=4, packed only): 1 = every fourth pixel of every fourth row (output i, j is the pixel 4i, 4j).
    if (steps & 0x10000) { uint sh = 1 + ((steps >> 17) & 3); float s = float(1u << sh); cell = px; px = px << sh; at = pos.xy * s - (s * 0.5 - 0.5); }
    else { if ((px.x | px.y) & 1) discard; cell = px >> 1; }
    float2 size = float2(sizePacked & 0xffff, sizePacked >> 16);
    // bit 21 (F4RHI_GODRAYS_EDGES): where the 4 x 4 pixels of the block are not at one distance, the farthest or the nearest of them (GodRayPicksFar)
    if ((steps & 0x230000) == 0x230000) {
        uint2 first = px, low = px, high = px, end = uint2(size) - 1; float a = 2, b = -1;
        for (uint i = 0; i < 16; ++i) { uint2 q = min(first + uint2(i & 3, i >> 2), end); float d = depthTex.Load(int3(q, 0)); if (d < a) { a = d; low = q; } if (d > b) { b = d; high = q; } }
        if (1.0001 - a > 1.1 * (1.0001 - b)) { px = GodRayPicksFar(cell) ? high : low; at = float2(px) + 0.5; }
    }
    float2 ndc = float2(at.x / size.x * 2 - 1, 1 - at.y / size.y * 2);
    float3 eye = Unproject(ndc, 0), dir = normalize(Unproject(ndc, 1) - eye);
    float raw = depthTex.Load(int3(px, 0)), len = reach;
    if (raw < 0.99999) len = min(len, length(Unproject(ndc, saturate((raw - depthMin) / (1 - depthMin))) - eye));
    const float phase = (steps >> 24) / 256.0;   // F4RHI_GODRAYS_JITTER
    if (airSigma > 0) {   // F4RHI_AIR: the same rays also give the haze's mean density along the view ray (green, as a square root of half of it) and how much of it is lit (blue)
        len = min(len, AirWater(eye.z + origin.z, dir.z, airWater));
        float sum = 0, weights = 0, air = 0, airLit = 0, seen = 0; uint count = steps & 0xffff; float offset = GodRayOffset(cell, phase), deep = 0;
        for (uint i = 0; i < count; ++i) {
            float t = len * (float(i) + offset) / float(count), w = exp(-sigma * t); float3 p = eye + dir * t;
            float on = 0; [branch] if (!(steps & 0x100000)) on = SunReaches(p, toSun);   // bit 20: no sun or moon that gives light: nothing to trace
            float d = AirDensity(p + origin, airDrift, airBase, airHeight);
            sum += w * on; weights += w; air += d; deep += d * airSigma * len / float(count);
            float through = d * exp(-deep); airLit += through * on; seen += through;
        }
        return float4(sum / max(weights, 1e-6), sqrt(saturate(air / float(count) * 0.5)), airLit / max(seen, 1e-6), len);
    }
    float lit = GodRayMarch(eye, dir, len, toSun, steps & 0xffff, GodRayOffset(cell, phase), sigma);
    return float4(lit, lit, lit, len);   // alpha: the length traced (the pass that keeps earlier frames compares it)
}
