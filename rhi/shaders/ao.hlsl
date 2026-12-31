// Ray-traced ambient occlusion (check R5): for the surface the game drew at each pixel, a few rays over the hemisphere
// around its normal, each `radius` long. Output: how open the surface is, 1 = nothing near, in the red channel.
// The normal comes from the depth buffer (the nearer neighbour on each axis, so edges do not bend it).
// Compiled by rhi\build.ps1 with dxc into out\ao_ps.h. The vertex shader is rayview.hlsl's.
Texture2D<float> depthTex : register(t0);
RaytracingAccelerationStructure scene : register(t1);
#include "cutout.hlsli"
cbuffer c : register(b0) { row_major float4x4 clipToWorld; float2 size; uint rays; float bias; float radius; float power; uint flags; float depthMin; }

float3 Unproject(float2 ndc, float d) { float4 p = mul(clipToWorld, float4(ndc, d, 1)); return p.xyz / p.w; }
float3 At(int2 px)
{
    float d = depthTex.Load(int3(px, 0));
    d = saturate((d - depthMin) / (1 - depthMin));
    float2 ndc = float2((px.x + 0.5) / size.x * 2 - 1, 1 - (px.y + 0.5) / size.y * 2);
    return Unproject(ndc, d);
}

float4 main(float4 pos : SV_Position) : SV_Target
{
    int2 px = int2(pos.xy);
    if (depthTex.Load(int3(px, 0)) >= 0.99999) return float4(1, 1, 1, 1);   // sky
    float3 p = At(px);
    float3 r = At(px + int2(1, 0)) - p, l = p - At(px - int2(1, 0)), u = At(px + int2(0, 1)) - p, d = p - At(px - int2(0, 1));
    float3 dx = dot(r, r) < dot(l, l) ? r : l, dy = dot(u, u) < dot(d, d) ? u : d;
    float2 ndc = float2(pos.x / size.x * 2 - 1, 1 - pos.y / size.y * 2);
    float3 eye = Unproject(ndc, 0), dir = normalize(p - eye);
    float3 n = cross(dx, dy); float nl = length(n);
    n = nl > 0 ? n / nl : -dir; if (dot(n, dir) > 0) n = -n;
    float tDepth = length(p - eye);
    float3 from = p + n * bias * (1 + tDepth * 0.002);
    float3 t = normalize(abs(n.z) < 0.9 ? cross(n, float3(0, 0, 1)) : cross(n, float3(1, 0, 0))), b = cross(n, t);
    // a fixed pattern that repeats every 4 pixels; the pass that applies the result averages over those 4x4 pixels
    float turn = frac(52.9829189 * frac(0.06711056 * float(px.x & 3) + 0.00583715 * float(px.y & 3))) * 6.2831853;
    float shift = float(((px.x & 3) * 4 + (px.y & 3)) * 7 % 16) / 16.0;
    float open = 0;
    for (uint i = 0; i < rays; ++i) {
        float a = (float(i) + shift) / float(rays);                      // cosine-weighted directions
        float phi = turn + float(i) * 2.3999632, cosT = sqrt(1 - a), sinT = sqrt(a);
        float3 w = t * (cos(phi) * sinT) + b * (sin(phi) * sinT) + n * cosT;
        RayDesc s; s.Origin = from; s.Direction = w; s.TMin = 0; s.TMax = radius;
        RayQuery<RAY_FLAG_NONE> q; q.TraceRayInline(scene, flags, 0xe3, s); TRACE(q)
        if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) { open += 1; continue; }
        open += q.CommittedRayT() / radius;                              // a far blocker counts for less
    }
    float v = pow(saturate(open / float(rays)), power);
    return float4(v, v, v, 1);
}
