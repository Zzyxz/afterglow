// Ray-traced visibility of local lights (check R4, interiors): for the surface the game drew at each pixel, one ray toward
// each light whose radius reaches it. Output: one bit per light, set where the light is visible (also where it is out of
// range, where the game's own falloff makes it black anyway).
// Compiled by rhi\build.ps1 with dxc into out\lightmask_ps.h. The vertex shader is rayview.hlsl's.
Texture2D<float> depthTex : register(t0);
RaytracingAccelerationStructure scene : register(t1);
#include "cutout.hlsli"
cbuffer c : register(b0) { row_major float4x4 clipToWorld; float2 size; uint count; float bias; float lightNear; float2 unused; float depthMin; }   // lightNear: the ray stops this far short of the light, so the lamp the light sits in does not shadow it
cbuffer l : register(b1) { float4 lights[32]; }   // xyz: position relative to the camera (the scene's space); w: radius

float3 Unproject(float2 ndc, float d) { float4 p = mul(clipToWorld, float4(ndc, d, 1)); return p.xyz / p.w; }

uint main(float4 pos : SV_Position) : SV_Target
{
    float2 ndc = float2(pos.x / size.x * 2 - 1, 1 - pos.y / size.y * 2);
    float d = depthTex.Load(int3(pos.xy, 0));
    if (d >= 0.99999) return 0xffffffffu;   // sky
    d = saturate((d - depthMin) / (1 - depthMin));
    float3 o = Unproject(ndc, 0), f = Unproject(ndc, 1);
    float3 dir = normalize(f - o);
    float3 p = Unproject(ndc, d);
    float tDepth = length(p - o);
    // The ray starts a little off the surface along its normal (from the depth buffer's slope, turned toward the eye): pulling
    // it toward the eye instead leaves it on the surface where the view grazes it, and a lamp close to a ceiling then draws rings.
    float3 n = cross(ddx(p), ddy(p)); float nl = length(n);
    n = nl > 0 ? n / nl : -dir; if (dot(n, dir) > 0) n = -n;
    float3 from = p + n * bias * (1 + tDepth * 0.002) - dir * bias * 0.25;
    uint lit = 0xffffffffu;
    for (uint i = 0; i < count; ++i) {
        float3 toLight = lights[i].xyz - from; float dist = length(toLight);
        if (dist >= lights[i].w || dist <= lightNear + bias) continue;
        RayDesc s; s.Origin = from; s.Direction = toLight / dist; s.TMin = bias * 0.5; s.TMax = dist - lightNear;   // (stripes on corrugated ceilings under a lamp level with them are real: the ridges are modelled)
        RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
        q.TraceRayInline(scene, 0, 0xe3, s); TRACE(q)
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) lit &= ~(1u << i);
    }
    return lit;
}
