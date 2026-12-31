// Ray-traced alignment view (check R1): one primary ray per pixel into the scene gathered from the game, compared with
// the game's own depth buffer at that pixel.
//   green   the traced surface is where the rasterized one is
//   red     the traced surface is in front of the rasterized one (geometry the game did not draw there, or misplaced)
//   yellow  the traced surface is behind the rasterized one (the nearer surface is missing from the ray tracing scene)
//   blue    the ray hit nothing although the game drew something
//   magenta the ray hit something where the game shows sky
//   black   sky in both
// Compiled by rhi\build.ps1 with dxc into out\rayview_vs.h and out\rayview_ps.h.
Texture2D<float> depthTex : register(t0);
RaytracingAccelerationStructure scene : register(t1);
#include "cutout.hlsli"
cbuffer c : register(b0) { row_major float4x4 clipToWorld; float2 size; uint mode; float bias; float3 toSun; float depthMin; }   // depthMin: the game draws the world into the depth range depthMin..1   // mode 0: alignment, 1: sun shadow view, 2: sun shadow mask (1 lit, 0 shadowed) for the game's lighting

float4 vsmain(uint id : SV_VertexID) : SV_Position { return float4(float(id & 1) * 4 - 1, 1 - float(id >> 1) * 4, 0, 1); }

float3 Unproject(float2 ndc, float d) { float4 p = mul(clipToWorld, float4(ndc, d, 1)); return p.xyz / p.w; }

float4 main(float4 pos : SV_Position) : SV_Target
{
    float2 ndc = float2(pos.x / size.x * 2 - 1, 1 - pos.y / size.y * 2);
    float d = depthTex.Load(int3(pos.xy, 0));
    float3 o = Unproject(ndc, 0), f = Unproject(ndc, 1);
    float reach = length(f - o);
    bool sky = d >= 0.99999;
    d = saturate((d - depthMin) / (1 - depthMin));
    float tDepth = length(Unproject(ndc, d) - o);

    // Sun shadows: from the surface the game drew at this pixel, one ray toward the sun. White: lit. Dark: something is in the way.
    // mode 3, why a pixel is in shadow: white lit; green the surface faces away from the sun (dark in any case); red the ray
    // was stopped within 16 units (suspect: the surface shadows itself); orange within 256; grey further off (a real caster)
    // mode 5, which object shadows a pixel: its ID as the colour (red, green, blue = the ID's three bytes); white where lit
    if (mode == 5) {
        if (sky) return float4(1, 1, 1, 1);
        float3 dir5 = (f - o) / reach;
        RayDesc s5; s5.Origin = o + dir5 * tDepth - dir5 * bias * (1 + tDepth * 0.001); s5.Direction = toSun; s5.TMin = bias * 0.5; s5.TMax = 1e6;
        RayQuery<RAY_FLAG_NONE> q5; q5.TraceRayInline(scene, 0, 0xe3, s5); TRACE(q5)
        if (q5.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return float4(1, 1, 1, 1);
        uint id = q5.CommittedInstanceID();
        return float4(float((id >> 16) & 255) / 255.0, float((id >> 8) & 255) / 255.0, float(id & 255) / 255.0, 1);
    }
    // mode 6, the traced scene itself: the first object along the view ray, a colour per object, shaded per triangle; black: no hit
    if (mode == 6) {
        RayDesc r6; r6.Origin = o; r6.Direction = (f - o) / reach; r6.TMin = 0; r6.TMax = reach;
        RayQuery<RAY_FLAG_NONE> q6; q6.TraceRayInline(scene, 0, 0xe3, r6); TRACE(q6)
        if (q6.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return float4(0, 0, 0, 1);
        uint id6 = q6.CommittedInstanceID(), h6 = q6.CommittedPrimitiveIndex() * 2654435761u;
        float shade6 = 0.6 + 0.4 * float((h6 >> 16) & 255) / 255.0;
        return float4(shade6 * (0.25 + 0.75 * float((id6 >> 16) & 255) / 255.0), shade6 * (0.25 + 0.75 * float((id6 >> 8) & 255) / 255.0), shade6 * (0.25 + 0.75 * float(id6 & 255) / 255.0), 1);
    }
    if (mode == 3) {
        if (sky) return float4(0.35, 0.55, 0.9, 1);
        float3 dir = (f - o) / reach, p = o + dir * tDepth;
        float3 n = normalize(cross(ddx(p), ddy(p))); if (dot(n, dir) > 0) n = -n;
        RayDesc s; s.Origin = p - dir * bias * (1 + tDepth * 0.001); s.Direction = toSun; s.TMin = bias * 0.5; s.TMax = 1e6;
        RayQuery<RAY_FLAG_NONE> sq; sq.TraceRayInline(scene, 0, 0xe3, s); TRACE(sq)
        float facing = dot(n, toSun);
        if (sq.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return facing < 0 ? float4(0.6, 1, 0.6, 1) : float4(1, 1, 1, 1);
        float t = sq.CommittedRayT();
        if (facing < 0) return float4(0, 0.45, 0, 1);
        if (t < 16) {   // red: stopped by the object seen at this pixel; magenta: by another object
            RayDesc pr; pr.Origin = o; pr.Direction = dir; pr.TMin = 0; pr.TMax = reach;
            RayQuery<RAY_FLAG_NONE> pq; pq.TraceRayInline(scene, 0, 0xe3, pr); TRACE(pq)
            bool same = pq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && pq.CommittedInstanceID() == sq.CommittedInstanceID();
            return same ? float4(0.9, 0, 0, 1) : float4(0.9, 0, 0.9, 1);
        }
        if (t < 256) return float4(0.95, 0.55, 0, 1);
        return float4(0.3, 0.3, 0.3, 1);
    }
    if (mode == 1 || mode == 2) {
        if (sky) return mode == 2 ? float4(1, 1, 1, 1) : float4(0.35, 0.55, 0.9, 1);
        float3 dir = (f - o) / reach;
        RayDesc s; s.Origin = o + dir * tDepth - dir * bias * (1 + tDepth * 0.001); s.Direction = toSun; s.TMin = bias * 0.5; s.TMax = 1e6;
        RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> sq;
        sq.TraceRayInline(scene, 0, 0xe3, s);
        TRACE(sq)
        bool lit = sq.CommittedStatus() != COMMITTED_TRIANGLE_HIT;
        if (mode == 2) return lit ? float4(1, 1, 1, 1) : float4(0, 0, 0, 1);
        float v = (lit ? 1.0 : 0.3) * (0.6 + 0.4 * (1 - saturate(tDepth / 20000)));   // a little darker with distance, so shapes read
        return float4(v, v, lit ? v * 0.9 : v, 1);
    }
    // mode 4, how far the traced surface is from the rasterized one along the view ray, in game units: green under 0.25;
    // traced in front: cyan under 2, red more; traced behind: yellow under 2, orange under 16, grey more; blue no hit
    if (mode == 4) {
        if (sky) return float4(0, 0, 0, 1);
        RayDesc pr; pr.Origin = o; pr.Direction = (f - o) / reach; pr.TMin = 0; pr.TMax = reach;
        RayQuery<RAY_FLAG_NONE> pq; pq.TraceRayInline(scene, 0, 0xe3, pr); TRACE(pq)
        if (pq.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return float4(0, 0, 0.6, 1);
        float dt = pq.CommittedRayT() - tDepth;
        if (bias > 100) return float4(saturate(-dt / tDepth * 50), saturate(-dt / 64), saturate(tDepth / 8192), 1);   // numbers for reading back from a capture
        if (abs(dt) < 0.25) return float4(0, 0.7, 0, 1);
        if (dt < 0) return dt > -2 ? float4(0, 0.8, 0.8, 1) : float4(0.9, 0, 0, 1);
        return dt < 2 ? float4(0.9, 0.9, 0, 1) : dt < 16 ? float4(0.95, 0.55, 0, 1) : float4(0.4, 0.4, 0.4, 1);
    }
    RayDesc ray; ray.Origin = o; ray.Direction = (f - o) / reach; ray.TMin = 0; ray.TMax = reach;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(scene, 0, 0xe3, ray);
    TRACE(q)
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return sky ? float4(0, 0, 0, 1) : float4(0, 0, 0.6, 1);

    float t = q.CommittedRayT();
    uint h = q.CommittedInstanceID() * 2654435761u + q.CommittedPrimitiveIndex() * 40503u;   // a shade per triangle, so shapes show; the ID is fixed per object, so shades do not change as objects enter and leave view
    float shade = 0.55 + 0.45 * float((h >> 16) & 255) / 255.0;
    if (sky) return float4(shade, 0, shade, 1);
    if (abs(t - tDepth) < 0.02 * max(tDepth, 1)) return float4(0, shade, 0, 1);
    return t < tDepth ? float4(shade, 0, 0, 1) : float4(shade, shade, 0, 1);
}
