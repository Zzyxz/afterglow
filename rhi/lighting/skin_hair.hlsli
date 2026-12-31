// Skin and hair (F4RHI_SKIN, F4RHI_HAIR; docs/port/skin_hair.md). Used by the game's light passes (df_light.hlsl), the composite
// (df_composite.hlsl), the lamps' pass (rt/rt_lights.hlsl) and the sun's shadow trace (rt/rt_shadow.hlsl), so that all agree.
#ifndef SKIN_HAIR_HLSLI
#define SKIN_HAIR_HLSLI

bool IsSkin(float materialId) { return abs(materialId * 255.0 - 5.0) < 0.25; }
bool IsHair(float materialId) { return abs(materialId * 255.0 - 1.0) < 0.25; }

// ---- skin -----------------------------------------------------------------------------------------------------------
// Light that enters skin leaves it a few millimetres further on, red furthest: the edge of a shadow and the line between
// day and night on a cheek are soft and reddish. Diffuse light for the cosine NL, per channel: 1 at NL = 1, and still
// something a little way past the edge.
static const float3 kSkinWrap = float3(0.22, 0.10, 0.06);
float3 SkinDiffuse(float NL) { float3 x = saturate((NL + kSkinWrap) / (1.0 + kSkinWrap)); return x * pow(x + 1e-4, kSkinWrap); }
// ... and light from behind that comes through thin parts (ears, nostrils, fingers), before the way through is known
float SkinBehind(float NL) { return 0.6 * saturate(0.15 - NL); }
// What is left after `depth` scene units (1.43 cm each) of flesh.
float3 SkinThrough(float depth) { return exp(-depth / float3(0.55, 0.17, 0.09)); }
#define SKIN_DEEPEST 6.0      // beyond this nothing is left worth a ray
#define SKIN_START 0.1        // the ray into the skin starts this far under the surface

// ---- hair -----------------------------------------------------------------------------------------------------------
// The direction of the strands. The game writes it in view space into a target that holds 0..1, so every negative part
// is stored as 0, and its own hair shader works with what is left: on average 45 degrees off. The lost parts follow
// from what is known: the direction has length 1 and lies about along the surface (normal N, view space). One part
// lost: exact. Two or three: about 7 and 19 degrees off. (A strand has no front end: the sign as a whole does not matter.)
float3 HairDirection(float3 stored, float3 N)
{
    float3 lost = 1.0 - step(1.5 / 255.0, stored), known = stored * (1.0 - lost); float n = lost.x + lost.y + lost.z;
    float left = saturate(1.0 - dot(known, known));
    if (n < 0.5) return normalize(known);
    if (n < 1.5) return normalize(known - lost * sqrt(left));
    float3 Nl = N * lost; float q = max(dot(Nl, Nl), 1e-6);
    float3 a = Nl * (-dot(known, N) / q); float la = length(a); a *= min(1.0, sqrt(left) / max(la, 1e-6));   // brings the direction onto the surface
    float3 b = -lost + Nl * (dot(lost, Nl) / q);                                                             // along it, the negative way
    return normalize(known + a + b * (sqrt(max(left - dot(a, a), 0.0)) / max(length(b), 1e-6)) + 1e-6);
}
float HairLobe(float width, float x) { return exp(-0.5 * x * x / (width * width)) / (2.5066283 * width); }
float HairFresnel(float c) { const float f0 = 0.0465; float k = 1.0 - saturate(c), k2 = k * k; return f0 + (1.0 - f0) * k2 * k2 * k; }   // keratin, index 1.55
// A strand as a tinted glass thread (Marschner 2003, with the approximations d'Eon and Karis published for games): R, light
// off its surface (white, towards the root); TT, through it (the glow against the light); TRT, in, off the far wall and out
// again (a second highlight in the hair's own colour, towards the tip). albedo: the hair's colour, linear.
// d: the light scattered from strand to strand, to be multiplied by the albedo; s: the three lobes, not to be.
#define HAIR_ROUGHNESS 0.36
#define HAIR_SHINE 0.40        // the game's hair is flat cards: every pixel of one shines, where a real head has gaps and shadow between the strands
void HairLight(float3 T, float3 N, float3 V, float3 L, float3 albedo, out float3 d, out float3 s)
{
    float TL = clamp(dot(T, L), -1.0, 1.0), TV = clamp(dot(T, V), -1.0, 1.0), VL = dot(V, L);
    float cosD = cos(0.5 * (asin(TV) - asin(TL)));
    float3 Lp = L - TL * T, Vp = V - TV * T;
    float cosPhi = dot(Lp, Vp) * rsqrt(dot(Lp, Lp) * dot(Vp, Vp) + 1e-4), cosHalf = sqrt(saturate(0.5 + 0.5 * cosPhi));
    const float shift = 0.035, rough2 = HAIR_ROUGHNESS * HAIR_ROUGHNESS; float x = TL + TV;
    float3 colour = clamp(albedo, 0.002, 0.98);
    // R
    float sa = sin(-2.0 * shift), ca = cos(2.0 * shift);
    float across = 2.0 * sa * (ca * cosHalf * sqrt(1.0 - TV * TV) + sa * TV);
    // (its own light is white; what it lies over is not, and with a dozen lamps round a head the white would be all one saw: it leans to the hair's hue)
    float3 hue = colour / max(colour.r, max(colour.g, colour.b));
    float3 sum = 0.40 * lerp(1.0, hue, 0.65) * HairLobe(max(rough2 * 1.4142 * cosHalf, 0.03), x - across) * 0.25 * cosHalf * HairFresnel(sqrt(saturate(0.5 + 0.5 * VL)));
    sum *= saturate((dot(N, L) + 0.2) / 0.8);          // (the head itself is in the way of what comes from behind; not for TT)
    // TT. A strand lets light through, a head does not: only near its outline, where the light grazes it, has the light a way through hair
    // alone (a lamp held in front of the face, like the Pip-Boy's, lit the whole back of the head)
    float head = smoothstep(-0.40, 0.15, dot(N, L));
    float eta = 1.19 / cosD + 0.36 * cosD, h = cosHalf * (1.0 + (0.6 - 0.8 * cosPhi) / eta), f = HairFresnel(cosD * sqrt(saturate(1.0 - h * h)));
    float3 inside = pow(colour, 0.5 * sqrt(saturate(1.0 - (h / eta) * (h / eta))) / cosD);
    sum += head * HairLobe(0.5 * rough2, x - shift) * exp(-3.65 * cosPhi - 3.98) * (1.0 - f) * (1.0 - f) * inside;
    // TRT
    f = HairFresnel(0.5 * cosD);
    sum += saturate((dot(N, L) + 0.2) / 0.8) * HairLobe(2.0 * rough2, x - 4.0 * shift) * exp(17.0 * cosPhi - 16.78) * (1.0 - f) * (1.0 - f) * f * pow(colour, 0.8 / cosD);
    s = HAIR_SHINE * 3.1415927 * sum;
    // many strands: soft light round the head
    float3 flat3 = normalize(lerp(N, normalize(V - T * TV + 1e-4), 0.33)); float round1 = saturate((dot(flat3, L) + 1.0) * 0.25);
    d = head * min(round1 * 0.2 / sqrt(dot(colour, float3(0.2126, 0.7152, 0.0722))), 0.7);
}
#endif
