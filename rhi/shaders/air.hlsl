// Lamps in the air (F4RHI_LAMPAIR; rhi\sky\air.inl): what dust and fog between the eye and the surface send of the lamps' light, one pixel in sixteen. Every lamp whose
// reach the view ray crosses is weighed at two points of it (closer together near the lamp); one of all those points is picked by its weight and gets one
// shadow ray. The mean of 1, 2 or 4 such picks (F4RHI_LAMPAIR_RAYS), evenly apart: 0.19, 0.35 and 0.65 ms in Diamond City (RX 7900 XTX, 1440p Quality), each calmer than the one before. rgb: that light; alpha: how far the ray went. Compiled by rhi\build.ps1 with dxc into out\air_ps.h.
Texture2D<float> depthTex : register(t0);
RaytracingAccelerationStructure scene : register(t1);
#include "cutout.hlsli"
StructuredBuffer<float4> lamps : register(t5);   // four rows a lamp, as rtp::Light: place, reach; colour, flags; axis, the cone's cosine; three numbers of its falloff, the cone's exponent
cbuffer c : register(b0) { row_major float4x4 clipToWorld; uint sizePacked; uint count; float frame; float depthMin; float3 origin; float sigma; float2 drift; float base; float height; float ground; float reach; float peak; float rays; }
#define GODRAY_LIT(p, s) 0
#include "../rt/rt_godrays.hlsli"
float3 Unproject(float2 ndc, float d) { float4 p = mul(clipToWorld, float4(ndc, d, 1)); return p.xyz / p.w; }
float Thick(float3 p)   // of the air at a place, 1: plain dust. Outdoors the ground fog counts as well
{
    float3 w = p + origin; float n = 0.6 + 0.8 * AirNoise(float3(w.xy + drift, w.z * 1.7 - drift.x * 0.4) / 170.0); return n * (ground > 0 ? 0.6 + ground * AirDensity(w, drift, base, height) : 1);
}
float3 LampSample(uint2 cell, float3 eye, float3 dir, float len, float phase)
{
    float r1 = frac(52.9829189 * frac(dot(float2(cell) + 5.588238 * frame, float2(0.06711056, 0.00583715)))), r2 = frac(r1 * 7.13 + frame * 0.61803399 + float(cell.x & 3) * 0.25 + float(cell.y & 3) * 0.0625);
    r1 = frac(r1 + phase / rays); r2 = frac(r2 + phase * 0.61803399);
    float sum = 0; float3 hue = 0, from = 0, to = 0; float dist = 0, skip = 0;
    [loop] for (uint i = 0; i < count; ++i) {
        float4 l = lamps[i * 4]; float3 o = l.xyz - eye; float m = dot(o, dir), h = l.w * l.w - (dot(o, o) - m * m); if (h <= 0) continue; h = sqrt(h); float t0 = max(m - h, 0), t1 = min(m + h, len); if (t1 <= t0) continue;
        float4 k = lamps[i * 4 + 1], f = lamps[i * 4 + 3]; uint flags = asuint(k.w); float D = sqrt(max(dot(o, o) - m * m, 36)), a0 = atan((t0 - m) / D), a1 = atan((t1 - m) / D);
        for (uint s = 0; s < 2; ++s) {
            float x = D * tan(lerp(a0, a1, (s + r1) * 0.5)), t = m + x, pdf = D / max((a1 - a0) * (D * D + x * x), 1e-9); float3 p = eye + dir * t, v = l.xyz - p; float d = length(v), fall = pow(1 - saturate(f.x + f.y * pow(saturate(d / l.w), f.z)), 2.2);
            if (flags & 3) { float4 ax = lamps[i * 4 + 2]; float co = dot(-v / max(d, 1e-3), ax.xyz); if (flags & 1) fall *= min(1, pow(saturate(1 - (1 - co) / max(1 - ax.w, 1e-4)), f.w)); else if (co < 0) fall = 0; }
            if (fall <= 0) continue; if (!(flags & 0x40000000)) fall *= 1 + peak * 3600 / (d * d + 900);   // thicker near the lamp: a halo
            fall /= 1 + d * d / (350.0 * 350.0);   // the game's lights shine all but evenly over their reach; twenty of them round a great fire filled a square with orange fog (Faneuil Hall, laptop pictures 2027-01-01). Light in the air thins with distance
            float g = GodRayHg(0.35, dot(dir, v / max(d, 1e-3))) * 12.5663706; float3 w = k.rgb * (fall * sigma * Thick(p) * exp(-sigma * t * 0.5) * g / pdf * 0.5); float lum = dot(w, float3(0.3, 0.55, 0.15)); if (!(lum > 0)) continue;
            sum += lum; float pick = lum / sum; if (r2 < pick) { hue = w / lum; from = p; to = v / max(d, 1e-3); dist = d; skip = (flags & 8) ? 1e9 : float((flags >> 10) & 63) * 4; r2 = r2 / pick; } else r2 = (r2 - pick) / max(1 - pick, 1e-6);
        }
    }
    if (sum <= 0) return 0; float seen = 1, far_ = dist - skip - min(16, 0.25 * dist);
    [branch] if (far_ > 1) { RayDesc r; r.Origin = from; r.Direction = to; r.TMin = 0; r.TMax = far_; RayQuery<RAY_FLAG_NONE> q; q.TraceRayInline(scene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, 0xe3, r); TRACE(q) if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) seen = 0; }
    return hue * (sum * seen);
}
float4 main(float4 pos : SV_Position) : SV_Target
{
    uint2 cell = uint2(pos.xy), px = cell << 2; float2 size = float2(sizePacked & 0xffff, sizePacked >> 16); uint2 first = px, low = px, high = px, end = uint2(size) - 1; float a = 2, b = -1; uint i;
    for (i = 0; i < 16; ++i) { uint2 q = min(first + uint2(i & 3, i >> 2), end); float d = depthTex.Load(int3(q, 0)); if (d < a) { a = d; low = q; } if (d > b) { b = d; high = q; } }
    px = GodRayPicksFar(cell) ? high : low; float2 at = float2(px) + 0.5, ndc = float2(at.x / size.x * 2 - 1, 1 - at.y / size.y * 2); float3 eye = Unproject(ndc, 0), dir = normalize(Unproject(ndc, 1) - eye);
    float raw = depthTex.Load(int3(px, 0)), len = reach; if (raw < 0.99999) len = min(len, length(Unproject(ndc, saturate((raw - depthMin) / (1 - depthMin))) - eye));
    float3 light = 0;
    [loop] for (uint j = 0; j < uint(rays); ++j) light += LampSample(cell, eye, dir, len, float(j));
    return float4(light / rays, len);
}
