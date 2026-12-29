// The light that reaches glass (rt_glass.inl). One texel an object: t_a = its middle in scene space, w = 1 when it is to
// be measured. Rays go out evenly in all directions; what they bring in is weighed for the six directions a surface can
// face, and the brightest of the six is compared with the same direction under an open sky. (The brightest, because a
// pane in a wall has a dark room behind it.) u_0.rgb = that share, w = 1.
#define RT_GI_ONE_LOOP
#define RT_CACHE_UPDATE   // Shade(): no screen-space sources
#include "rt_gi.hlsl"
[numthreads(8, 8, 1)]
void glass(uint3 id : SV_DispatchThreadID)
{
    if (id.y) return;
    float4 at = t_a.Load(int3(id.x, 0, 0)); if (at.w == 0) { u_0[id.xy] = 0; return; }
    float3 got[6], open[6]; uint i; for (i = 0; i < 6; ++i) { got[i] = 0; open[i] = 0; }
    const uint rays = p_a; const float turn = Rand(id.xy, g_frame, 0), lift = Rand(id.xy, g_frame, 1);
    [loop] for (uint r = 0; r < rays; ++r) {
        float z = 1 - 2 * (r + lift) / rays, a = (r * 0.61803399 + turn) * 6.2831853, s = sqrt(max(0, 1 - z * z)); float3 d = float3(s * cos(a), s * sin(a), z);
        float3 sky = Sky(d), c = sky; RtHit h; if (Closest(at.xyz, d, 1, g_giRayLength, h)) c = Shade(id.xy, g_frame * rays + r, at.xyz + d * h.t, d, h);
        const float3 p = saturate(d), n = saturate(-d);
        got[0] += c * p.x; got[1] += c * p.y; got[2] += c * p.z; got[3] += c * n.x; got[4] += c * n.y; got[5] += c * n.z;
        open[0] += sky * p.x; open[1] += sky * p.y; open[2] += sky * p.z; open[3] += sky * n.x; open[4] += sky * n.y; open[5] += sky * n.z;
    }
    const float3 lum = float3(0.2126, 0.7152, 0.0722); float best = -1; float3 share = 0, sky = 0;
    for (i = 0; i < 6; ++i) { float l = dot(got[i], lum); if (l > best) { best = l; share = got[i]; } if (dot(open[i], lum) > dot(sky, lum)) sky = open[i]; }
    u_0[id.xy] = float4(share / max(sky, 1e-6), 1);
}
