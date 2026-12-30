// Soft sun shadows (checks R4, R6, R8): from the surface the game drew at each pixel, g_shadowSpp rays (1 in the game)
// into the sun's disc. Output u_0, full resolution: rgb = the fraction of sunlight arriving, coloured where it came
// through glass or thin things (RT_FLAG_TRANSMIT: leaves, cloth; rt_common.hlsli, ThinPass); a = 1. Noisy at 1 ray a
// pixel by design: rt_denoise.hlsl (temporal, then atrous) follows.
// A pixel facing away from the sun gets 0 without a ray unless RT_FLAG_BACKSUN is set (see below).
// With RT_FLAG_OCCLUDER_DIST (an outside denoiser, rt_nrd.h): a = the penumbra's radius at the pixel from the nearest
// occluder (RtNrdPenumbraSun: 0 where the surface faces away and is not traced, 65504 where nothing is in the way).
#include "rt_common.hlsli"
#include "rt_nrd_pack.hlsli"

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    uint2 px = id.xy; if (px.x >= (uint)g_size.x || px.y >= (uint)g_size.y) return;
    float3 pos;
    const bool wantT = (g_flags & RT_FLAG_OCCLUDER_DIST) != 0;
    if (!SurfaceAt(px, pos)) { u_0[px] = float4(1, 1, 1, wantT ? kRtNoOccluder : 1); return; }
    float3 n = ShadingNormal(px);   // (the game lights with this one: what faces away from the sun is its to say)
    // A surface facing away from the sun. The game's sun shader still lights some of them: back = albedo x albedo.a x
    // sat(-N.L) and a wrap term from target 30 (docs\lighting_model.md 297-300), which is how leaves and other thin
    // two-sided things glow against the light. Without RT_FLAG_BACKSUN they get 0 and lose that. With it they are traced,
    // from the side the pixel is seen from, and the leaf the pixel lies on does not count: cut-outs (and what
    // RT_FLAG_TRANSMIT calls thin) are passed over for the first stretch of the ray. Anything solid does count, also when it
    // is a single sheet: the game's walls are, their materials carry back-light too, and with the sun let through to their
    // backs the shaded side of a yellow wall glowed orange and that of a red one deep red (back is albedo x albedo).
    // RT_FLAG_BACK_SHEETS: the ray starts on the sunward side instead, and every single sheet passes the sun (the older way).
    bool away = dot(n, g_toSun) <= 0;
    if (away && !(g_flags & RT_FLAG_BACKSUN)) { u_0[px] = float4(0, 0, 0, wantT ? 0 : 1); return; }
    float dist = length(pos - g_cameraPos);
    // off the surface along its normal (pulling toward the eye instead gave rings next to lamps: BASELINE_CHECKS R4)
    const bool sheets = away && (g_flags & RT_FLAG_BACK_SHEETS), leaf = away && !sheets;
    float3 from = pos + (sheets ? -n : n) * Bias(dist);
    if (away && (g_flags & RT_FLAG_SKIN) && !wantT && t_depth.Load(int3(px, 0)) > g_depthMin && IsSkin(t_b.Load(int3(px, 0)).w)) {
        u_0[px] = float4(SkinPass(pos, n, SunSample(float2(Rand(px, g_frame, 0), Rand(px, g_frame, 1))), g_shadowRayLength), 1); return;
    }
    if (g_flags & RT_FLAG_SOLID_FIRST) {   // deep in a shadow last frame, here and around (t_a: the denoiser's history): a wall's, not a tree's. It only chooses the order of the search
        static const int2 kAround[5] = { int2(0, 0), int2(14, 5), int2(-5, 14), int2(-14, -5), int2(5, -14) }; float lit = 0;
        for (uint a = 0; a < 5; ++a) lit = max(lit, t_a.Load(int3(clamp(int2(px) + kAround[a], int2(0, 0), int2(g_size) - 1), 0)).g);
        g_solidFirst = lit < 0.02;
    }
    uint spp = max(g_shadowSpp, 1u); float3 sum = 0; float tNear = kRtNoOccluder;
    for (uint s = 0; s < spp; ++s) {
        uint k = g_frame * spp + s;
        float3 dir = SunSample(float2(Rand(px, k, 0), Rand(px, k, 1)));
        if (leaf) g_ownSheet = 2 * Bias(dist) / max(-dot(n, dir), 0.25);   // the sheet itself is met at half of this
        if (wantT) { float t; sum += VisibilityT(from, dir, 0, g_shadowRayLength, t); tNear = min(tNear, t); }
        else sum += Visibility(from, dir, 0, g_shadowRayLength);
    }
    if (!away && any(sum > 0) && ContactShadow(px, pos, n, g_toSun, dist) == 0) { sum = 0; tNear = min(tNear, 1.0); }   // RT_FLAG_CONTACT: what the start offset skipped (an occluder a unit away)
    u_0[px] = float4(sum / spp, wantT ? RtNrdPenumbraSun(tNear, g_sunTanRadius) : 1);
}
