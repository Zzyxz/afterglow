// The path tracer (F4RHI_PATHTRACE; docs\port\rt_path.md): what a ray that left a visible surface brings back when the light is
// followed from surface to surface, g_ptBounces of them, instead of being looked up after the first. At every surface: its glow,
// the sun (one shadow ray into its disc) and g_ptLamps local lights (one shadow ray each); then on in a cosine-weighted direction.
// Included by rt_gi.hlsl and rt_reflect.hlsl under RT_PATH. The includer has to give, before this file:
//   Thrown(albedo), SunTint(light, share, d)   the colour rules of rt_gi.hlsl
//   PathTail(px, k, at, h, d)                  light that arrives at the last surface by still more bounces
#ifndef RT_PATH_HLSLI
#define RT_PATH_HLSLI
#include "rt_glow.hlsli"
#define PT_ROULETTE 1u   // paths that carry little light are ended early at random, the others count for them
#define PT_TAIL     2u   // the last surface takes what last frame's result knows of further bounces
float PathRnd(inout uint s) { s = s * 747796405u + 2891336453u; uint w = ((s >> ((s >> 28) + 4)) ^ s) * 277803737u; w ^= w >> 22; return (w >> 8) * (1.0 / 16777216.0); }
#ifndef PT_ALPHA_MIN
#define PT_ALPHA_MIN 0.35    // shine is never taken sharper than this after a bounce: a lamp's image in a polished thing would be a white speck
#endif
// A surface's shine (RT_INST_MAT; the lamps' GGX of rhi/lighting/ggx_brdf.hlsl without its table). Bare metal, a pixel that shines and has no
// paint's colour, reflects in its own colour (metal.hlsli's rule in short).
struct PathShine { float3 f0; float alpha; bool on; };
PathShine ShineOf(RtHit h, uint b, inout float3 colour)
{
    PathShine s; const float hi = max(h.albedo.r, max(h.albedo.g, h.albedo.b)), lo = min(h.albedo.r, min(h.albedo.g, h.albedo.b));
    const float bare = h.metal * saturate(h.gloss * 2) * saturate(1.5 - 2 * (hi - lo) / max(hi, 1e-3));
    s.f0 = lerp(h.f0.xxx, 0.6 * lerp(1, h.albedo / max(hi, 1e-3), 0.5), bare); colour *= 1 - 0.65 * bare;
    s.alpha = max(sqrt(2.0 / (exp2(h.gloss * 10 + 1) + 2)), b ? 0.35 : PT_ALPHA_MIN); s.on = max(s.f0.r, max(s.f0.g, s.f0.b)) > 0.004; return s;
}
float3 ShineFresnel(float3 f0, float c) { return f0 + (saturate(50 * f0) - f0) * pow(1 - saturate(c), 5); }
float ShineV(float a, float nl, float nv) { const float a2 = a * a; return 0.5 / max(nl * sqrt(nv * nv * (1 - a2) + a2) + nv * sqrt(nl * nl * (1 - a2) + a2), 1e-4); }
// What a light toward `to` gives by shine, for light already multiplied by N.L (and, as all light here, by 1 / pi).
float3 ShineLit(PathShine s, float3 n, float3 v, float3 to)
{
    const float3 hv = normalize(v + to); const float nh = saturate(dot(n, hv)), nl = saturate(dot(n, to)), nv = max(dot(n, v), 0.05), a2 = s.alpha * s.alpha, k = nh * nh * (a2 - 1) + 1;
    return min(a2 / (k * k) * ShineV(s.alpha, nl, nv), 8) * ShineFresnel(s.f0, dot(v, hv));
}
// The surface h at `at`, met by a ray along d. px, k: the same pair gives the same path (rt_restir_gi.hlsl works a sample's light out again with them).
float3 PathLight(uint2 px, uint k, float3 at, float3 d, RtHit h, uint bounces)
{
    uint seed = Pcg(px.x + Pcg(px.y + Pcg(k ^ 0x9e3779b9u)));
    float3 sum = 0, through = 1; bounces = clamp(bounces, 1u, 8u); const uint lamps = clamp(g_ptLamps, 1u, 4u);
    [loop] for (uint b = 0; b < bounces; ++b) {
        if (h.back && (g_flags & RT_FLAG_BACK_BLACK)) break;
        if (h.inst != ~0u && (g_instances[h.inst].flags & RT_INST_NOGLOW)) h.emissive = 0;   // its light is in the lamps' list
        float3 colour = Thrown(h.albedo); const float3 from = at + HIT_FACE(h) * g_rayBias, eye = -d; float3 light = 0, shine = 0;
        const PathShine s = ShineOf(h, b, colour); const float3 mirrored = s.on ? ShineFresnel(s.f0, max(dot(h.normal, eye), 0.05)) : 0; colour *= 1 - mirrored;
        const float sunNl = (g_flags & RT_FLAG_SUN) ? dot(h.normal, g_toSun) : 0; uint first, count; bool grid; const bool any_ = LightList(at, first, count, grid);
        [loop] for (uint r = sunNl > 0 ? 0 : 1; r <= (any_ ? lamps : 0); ++r) {   // one loop, one shadow ray in it, for the sun (0) and the lamps
            float3 got, to; float far_ = g_shadowRayLength; const float u0 = PathRnd(seed), u1 = PathRnd(seed);
            if (r == 0) { got = g_sunColor * sunNl; to = SunSample(float2(u0, u1)); }
            else { got = LocalLightPick(at, h.normal, u0, u1, first, count, grid, to, far_) * (g_ptLamp / lamps); if (far_ < 0) { light += got; continue; } if (!any(got > 0)) continue; }
            if (dot(HIT_FACE(h), to) <= 0) continue;   // (the bumps face it, the surface does not)
            got *= Visibility(from, to, 0, far_); light += r == 0 ? SunTint(got, 1, d) : got; if (s.on) shine += got * ShineLit(s, h.normal, eye, to);
        }
        sum += through * (h.emissive * g_ptGlow + colour * light + shine);
        if (b + 1 == bounces) { through *= colour + mirrored; sum += through * PathTail(px, k, at, h, d); break; }
        // on by shine or by body colour, drawn by how much each sends on
        const float byShine = s.on ? clamp(Luma(mirrored) / max(Luma(mirrored) + Luma(colour), 1e-4), 0.1, 0.9) : 0; float3 next_ = 0;
        if (s.on && PathRnd(seed) < byShine) {
            const float u0 = PathRnd(seed), u1 = PathRnd(seed); const float3 local = float3(cos(6.2831853 * u1), sin(6.2831853 * u1), 0) * sqrt(saturate(1 - (1 - u0) / (1 + (s.alpha * s.alpha - 1) * u0)));
            float3 t, side; Basis(h.normal, t, side); const float3 hv = t * local.x + side * local.y + h.normal * sqrt(saturate(1 - dot(local.xy, local.xy)));
            next_ = reflect(-eye, hv); const float nl = dot(h.normal, next_), nv = max(dot(h.normal, eye), 0.05), vh = saturate(dot(eye, hv)), nh = max(dot(h.normal, hv), 1e-3);
            if (nl <= 0 || dot(HIT_FACE(h), next_) <= 0) break;
            through *= min(ShineFresnel(s.f0, vh) * (4 * ShineV(s.alpha, nl, nv) * nl * vh / nh) / byShine, 3);
        } else through *= colour / (1 - byShine);
        if (b && (g_ptFlags & PT_ROULETTE)) { const float p = clamp(max(through.r, max(through.g, through.b)) * 1.5, 0.05, 1.0); if (PathRnd(seed) >= p) break; through /= p; }
        if (any(next_ != 0)) d = next_;
        else { const float v0 = PathRnd(seed), v1 = PathRnd(seed); d = CosineSample(h.normal, float2(v0, v1));
            if (g_ptGlowCount) { const float u0 = PathRnd(seed), u1 = PathRnd(seed), u2 = PathRnd(seed), much = GlowDirection(from, h.normal, HIT_FACE(h), u0, u1, u2, d); if (much <= 0) break; through *= much; }
            const float up = dot(HIT_FACE(h), d); if (up < 0) d -= 2 * up * HIT_FACE(h); }
        RtHit next; if (!Closest(from, d, 0, g_giRayLength, next)) { sum += through * Sky(d); break; }
        at = from + d * next.t; h = next;
    }
    return sum;
}
#endif
