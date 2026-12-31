// The light that reaches the player (rt_player.inl). t_a: texels 0..2 = three points of his body in scene space, from 3 on
// the lamps the game counts for him (w: how far before the lamp a ray may stop, below 0 for a softly shadowed fill; of texel 0: before every lamp). One lane a ray, so that no lane has to wait for the rays of another; the program adds
// them up. The player's own body stands in no ray's way. u_0, texel k (32 a row):
//   k < 3 p_a: a ray from point k / p_a: luminance of (what the hit throws back of lamps, sun and glow; the same with the
//     further bounces the indirect light gives it; the open sky or the room's ambient there), distance (-1: it met nothing)
//   then p_b lamps x 3 points: how much gets through; 0; distance; 1
#define RT_GI_ONE_LOOP
#define RT_CACHE_UPDATE   // Shade(): no screen-space sources, the camera's direction must not matter
#define RT_CACHE_SEEN     // ... and the cache's light as the picture takes it
#include "rt_gi.hlsl"
[numthreads(8, 8, 1)]
void player(uint3 id : SV_DispatchThreadID)
{
    const uint rays = p_a, lamps = p_b; uint k = id.y * 32 + id.x; g_rtBody = 0; u_0[id.xy] = 0;
    if (k < rays * 3) {
        const uint p = k / rays, r = k % rays; const float turn = Rand(uint2(p, 7), g_frame, 0), lift = Rand(uint2(p, 7), g_frame, 1);
        const float z = 1 - 2 * (r + lift) / rays, a = (r * 0.61803399 + turn) * 6.2831853, s = sqrt(max(0, 1 - z * z)); const float3 d = float3(s * cos(a), s * sin(a), z), at = t_a.Load(int3(p, 0, 0)).xyz;
        const float open = Luma(Sky(d)); RtHit h; if (!Closest(at, d, 1, g_giRayLength, h)) { u_0[id.xy] = float4(0, 0, open, -1); return; }
        const float3 where = at + d * h.t; RtHit w = h; bool lit; const float3 bare = ShadeUnlit(id.xy, g_frame, where, w, lit), further = lit ? bare - w.emissive : 0, full = Shade(id.xy, g_frame, where, d, h);
        u_0[id.xy] = float4(Luma(max(full - further, 0)), Luma(full), open, h.t);
        return;
    }
    k -= rays * 3; if (k >= lamps * 3) return;
    const float3 from = t_a.Load(int3(k % 3, 0, 0)).xyz; const float4 lamp = t_a.Load(int3(3 + k / 3, 0, 0)); float3 to = lamp.xyz - from; const float len = length(to); to /= max(len, 1e-3);
    const float stop = max(min(t_a.Load(int3(0, 0, 0)).w, 0.25 * len), min(abs(lamp.w), (lamp.w < 0 ? 0.8 : 0.5) * len));   // rt_lights.hlsl, LampStop
    u_0[id.xy] = float4(Luma(Visibility(from, to, 0, len - stop)), 0, len, 1);
}
