// The path tracer (F4RHI_PATHTRACE; docs\port\rt_path.md): what a ray that left a visible surface brings back when the light is
// followed from surface to surface, g_ptBounces of them, instead of being looked up after the first. At every surface: its glow,
// the sun (one shadow ray into its disc) and g_ptLamps local lights (one shadow ray each); then on in a cosine-weighted direction.
// Included by rt_gi.hlsl and rt_reflect.hlsl under RT_PATH. The includer has to give, before this file:
//   Thrown(albedo), SunTint(light, share, d)   the colour rules of rt_gi.hlsl
//   PathTail(px, k, at, h, d)                  light that arrives at the last surface by still more bounces
#ifndef RT_PATH_HLSLI
#define RT_PATH_HLSLI
#define PT_ROULETTE 1u   // paths that carry little light are ended early at random, the others count for them
#define PT_TAIL     2u   // the last surface takes what last frame's result knows of further bounces
float PathRnd(inout uint s) { s = s * 747796405u + 2891336453u; uint w = ((s >> ((s >> 28) + 4)) ^ s) * 277803737u; w ^= w >> 22; return (w >> 8) * (1.0 / 16777216.0); }
// The surface h at `at`, met by a ray along d. px, k: the same pair gives the same path (rt_restir_gi.hlsl works a sample's light out again with them).
float3 PathLight(uint2 px, uint k, float3 at, float3 d, RtHit h, uint bounces)
{
    uint seed = Pcg(px.x + Pcg(px.y + Pcg(k ^ 0x9e3779b9u)));
    float3 sum = 0, through = 1; bounces = clamp(bounces, 1u, 8u); const uint lamps = clamp(g_ptLamps, 1u, 4u);
    [loop] for (uint b = 0; b < bounces; ++b) {
        if (h.back && (g_flags & RT_FLAG_BACK_BLACK)) break;
        if (h.inst != ~0u && (g_instances[h.inst].flags & RT_INST_NOGLOW)) h.emissive = 0;   // its light is in the lamps' list
        const float3 colour = Thrown(h.albedo), from = at + h.normal * g_rayBias; float3 light = 0;
        const float sunNl = (g_flags & RT_FLAG_SUN) ? dot(h.normal, g_toSun) : 0; uint first, count; bool grid; const bool any_ = LightList(at, first, count, grid);
        [loop] for (uint r = sunNl > 0 ? 0 : 1; r <= (any_ ? lamps : 0); ++r) {   // one loop, one shadow ray in it, for the sun (0) and the lamps
            float3 got, to; float far_ = g_shadowRayLength; const float u0 = PathRnd(seed), u1 = PathRnd(seed);
            if (r == 0) { got = g_sunColor * sunNl; to = SunSample(float2(u0, u1)); }
            else { got = LocalLightPick(at, h.normal, u0, u1, first, count, grid, to, far_) * (g_ptLamp / lamps); if (far_ < 0) { light += got; continue; } if (!any(got > 0)) continue; }
            got *= Visibility(from, to, 0, far_); light += r == 0 ? SunTint(got, 1, d) : got;
        }
        sum += through * (h.emissive * g_ptGlow + colour * light);
        through *= colour;
        if (b + 1 == bounces) { sum += through * PathTail(px, k, at, h, d); break; }
        if (b && (g_ptFlags & PT_ROULETTE)) { const float p = clamp(max(through.r, max(through.g, through.b)) * 1.5, 0.05, 1.0); if (PathRnd(seed) >= p) break; through /= p; }
        { const float v0 = PathRnd(seed), v1 = PathRnd(seed); d = CosineSample(h.normal, float2(v0, v1)); }
        RtHit next; if (!Closest(from, d, 0, g_giRayLength, next)) { sum += through * Sky(d); break; }
        at = from + d * next.t; h = next;
    }
    return sum;
}
#endif
