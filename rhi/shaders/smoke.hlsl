// Volumetric smoke (F4RHI_SMOKE; rhi\smoke\volume.inl): the game's smoke puffs as soft balls of density in the world instead of flat
// cards. One pixel in four is marched, inside the rectangle of the screen that has smoke. Light: the sun through the ray tracing scene
// (so a building's shadow falls through the smoke), the sky's ambient, and the fires near it. Output: light toward the eye (already
// weighted) and how much of the scene is hidden. Compiled by rhi\build.ps1 with dxc into out\smoke_ps.h.
Texture2D<float> depthTex : register(t0);
RaytracingAccelerationStructure scene : register(t1);
#include "cutout.hlsli"
StructuredBuffer<float4> puffs : register(t5);   // kFires fires (place and size, colour), then two rows a puff: place and radius, colour and optical depth through its middle
cbuffer c : register(b0) { row_major float4x4 clipToWorld; uint sizePacked; uint counts; float rise; float depthMin; float3 toSun; float frame; float3 origin; float detail; float3 sun; float skyUp; }
// counts: puffs, fires << 16. The sky's light is in the two rows behind the fires: from above, from below.
static const uint kFires = 8, kHead = kFires * 2 + 2, kNear = 24, kSteps = 20;

float SunReaches(float3 p)
{
    RayDesc r; r.Origin = p; r.Direction = toSun; r.TMin = 0; r.TMax = 1e6;
    RayQuery<RAY_FLAG_NONE> q; q.TraceRayInline(scene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, 0xeb, r); TRACE(q)
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0 : 1;
}
float Hash(int3 p) { uint n = uint(p.x) * 73856093u ^ uint(p.y) * 19349663u ^ uint(p.z) * 83492791u; n = (n ^ (n >> 13)) * 1274126177u; return float((n ^ (n >> 16)) & 0xffff) / 65535.0; }
float Noise(float3 p)
{
    int3 i = int3(floor(p)); float3 f = frac(p); f = f * f * (3 - 2 * f);
    float4 a = float4(Hash(i), Hash(i + int3(1, 0, 0)), Hash(i + int3(0, 1, 0)), Hash(i + int3(1, 1, 0)));
    float4 b = float4(Hash(i + int3(0, 0, 1)), Hash(i + int3(1, 0, 1)), Hash(i + int3(0, 1, 1)), Hash(i + int3(1, 1, 1)));
    float4 z = lerp(a, b, f.z); float2 y = lerp(z.xy, z.zw, f.y); return lerp(y.x, y.y, f.x);
}
static uint g_near[kNear]; static uint g_nearCount = 0;
float Density(float3 p, bool fine, out float3 colour)   // a game unit; colour weighted by it
{
    float sum = 0; colour = 0;
    for (uint i = 0; i < g_nearCount; ++i) {
        float4 a = puffs[g_near[i]]; float3 d = p - a.xyz; float s = 1 - dot(d, d) / (a.w * a.w); if (s <= 0) continue;
        float4 b = puffs[g_near[i] + 1]; float k = b.w * s * s * (15.0 / 16.0) / a.w; sum += k; colour += b.rgb * k;
    }
    if (sum <= 0) return 0;
    if (fine) {   // the noise eats into the edges and leaves the middle: billows, not balls. It drifts upward with the smoke
        float3 q = (p + origin - float3(0, 0, rise)) / detail; float n = Noise(q) * 0.6 + Noise(q * 2.3 + 7) * 0.28 + Noise(q * 5.1 + 19) * 0.12;
        float k = saturate((n - 0.4) * 4.5) * 1.9; sum *= k; colour *= k;
    }
    return sum;
}
float3 Unproject(float2 ndc, float d) { float4 p = mul(clipToWorld, float4(ndc, d, 1)); return p.xyz / p.w; }

float4 main(float4 pos : SV_Position) : SV_Target
{
    uint2 cell = uint2(pos.xy), px = cell * 2; float2 size = float2(sizePacked & 0xffff, sizePacked >> 16), at = float2(px) + 1;
    float2 ndc = float2(at.x / size.x * 2 - 1, 1 - at.y / size.y * 2);
    float3 eye = Unproject(ndc, 0), dir = normalize(Unproject(ndc, 1) - eye); float raw = depthTex.Load(int3(px, 0)), far_ = 1e6;
    if (raw < 0.99999) far_ = length(Unproject(ndc, saturate((raw - depthMin) / (1 - depthMin))) - eye);
    float t0 = 1e6, t1 = 0; uint n = counts & 0xffff, i;
    for (i = 0; i < n; ++i) {
        float4 a = puffs[kHead + i * 2]; float3 o = a.xyz - eye; float m = dot(o, dir), h = a.w * a.w - (dot(o, o) - m * m); if (h <= 0) continue;
        h = sqrt(h); float lo = max(m - h, 0), hi = min(m + h, far_); if (hi <= lo) continue;
        t0 = min(t0, lo); t1 = max(t1, hi); if (g_nearCount < kNear) g_near[g_nearCount++] = kHead + i * 2;
    }
    if (g_nearCount == 0) return 0;
    float phase = frac(52.9829189 * frac(dot(float2(cell) + 5.588238 * frame, float2(0.06711056, 0.00583715)))), dt = (t1 - t0) / kSteps;
    float c = dot(dir, toSun), g = 0.45, hg = (1 - g * g) / pow(max(1 + g * g - 2 * g * c, 1e-3), 1.5); float3 sunLight = sun * (0.35 + 0.3 * hg);
    float3 above = puffs[kFires * 2].rgb, below = puffs[kFires * 2 + 1].rgb, light = 0; float through = 1, lit = 0; bool sunny = any(sun > 0); uint fires = counts >> 16, since = 99;
    [loop] for (i = 0; i < kSteps && through > 0.02; ++i) {
        float3 p = eye + dir * (t0 + (i + phase) * dt), colour; float d = Density(p, true, colour); ++since; if (d <= 0) continue;
        colour /= d; float3 unused;
        // how deep in the smoke the point lies, toward the sun and upward: its own shadow
        float reach = detail * 0.5, own = (Density(p + toSun * reach, false, unused) + Density(p + toSun * reach * 3, false, unused) * 2) * reach;
        if (sunny && since > 4) { lit = SunReaches(p); since = 0; }
        float up = Density(p + float3(0, 0, reach), false, unused) * reach * 2;
        float3 got = sunLight * lit * (exp(-own) * 0.8 + exp(-own * 0.25) * 0.2) + lerp(below, above, 0.35 + 0.5 * exp(-up));
        for (uint f = 0; f < fires; ++f) { float4 a = puffs[f * 2]; float3 o = a.xyz - p; float r2 = dot(o, o) + a.w * a.w; got += puffs[f * 2 + 1].rgb * (a.w * a.w / r2) * exp(-d * sqrt(r2) * 0.35); }   // (smoke hides the fire from itself)
        float kept = exp(-d * dt); light += through * (1 - kept) * colour * got; through *= kept;
    }
    return float4(light, 1 - through);
}
