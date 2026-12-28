// What AMD's FSR Ray Regeneration reads besides the noisy indirect light (rhi\fsr\f4fsr.h, Regeneration; docs\port\fsr.md).
// One dispatch over the half resolution; pixel q stands for the game's pixel q * p_a, as in rt_gi.hlsl.
//   t_geo: full resolution, the surface's normal and distance; t_a: the raw trace (rgb, a = the ray's length, 0: it met nothing)
//   p_b (float): the length of the w row of the world-to-clip matrix (as rt_nrd.hlsl's guides): clip w over it = view depth
//   u_0 view depth, positive in front of the camera (the sky: beyond every depth the denoiser is told to look at)
//   u_1 motion: previous minus current UV, and previous minus current view depth of the point (as if it stood still)
//   u_2 normal in scene space (octahedral, 0..1), roughness 1, material type / 3 (1: the first-person arms and weapon)
//   u_3 the trace with "met nothing" as the largest distance
// p_c = 1: u_0 is filled with white instead (the surface colour the denoiser is given: the light it filters has none in it).
#include "rt_common.hlsli"

float2 Octahedral(float3 n)
{
    n.xy /= abs(n.x) + abs(n.y) + abs(n.z);
    if (n.z < 0) n.xy = (1 - abs(n.yx)) * float2(n.x >= 0 ? 1 : -1, n.y >= 0 ? 1 : -1);
    return n.xy * 0.5 + 0.5;
}
[numthreads(8, 8, 1)]
void guides(uint3 id : SV_DispatchThreadID)
{
    uint2 q = id.xy, px = q * p_a;
    if (p_c == 1) { u_0[q] = 1; return; }
    if (any(px >= uint2(g_size))) return;
    float4 geo = t_geo.Load(int3(px, 0)), c = t_a.Load(int3(q, 0)); float3 pos;
    if (c.a <= 0) c.a = 65504;
    u_3[q] = c;
    if (!SurfaceAt(px, pos) || geo.w <= 0) { u_0[q] = 1e7; u_1[q] = 0; u_2[q] = float4(0.5, 0.5, 1, 0); return; }
    float raw = t_depth.Load(int3(px, 0)).r;
    float4 p = mul(g_clipToWorld, float4(NdcOf(px + 0.5), saturate((raw - g_depthMin) / (1 - g_depthMin)), 1));
    float z = 1 / (p.w * asfloat(p_b)), before = mul(g_worldToPrevClip, float4(pos, 1)).w / length(g_worldToPrevClip[3].xyz);
    u_0[q] = z;
    u_1[q] = float4(t_motion.Load(int3(px, 0)).xy, before - z, 0);
    u_2[q] = float4(Octahedral(geo.xyz), 1, raw <= g_depthMin ? 1.0 / 3 : 0);
}
