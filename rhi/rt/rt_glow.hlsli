// Rays aimed at glowing surfaces (F4RHI_PT_GLOWAIM; rt_glow_game.inl). A direction for light that arrives at a surface is drawn from a MIX of the
// cosine and of cones around balls that hold glowing things (g_ptGlowCount of them, behind the lights in g_lights: pos, radius, color.x = power).
// What the ray meets counts by the cosine's density over the mix's (both ways of finding a direction weighed together: multiple importance
// sampling with one ray), so nothing is counted twice and the mean stays what it was.
#ifndef RT_GLOW_HLSLI
#define RT_GLOW_HLSLI
#define GLOW_ROOM 0.05   // how much glow at a surface sends half as many rays there as the most that go
float GlowPower(uint i, float3 at, float3 n)   // about what ball i gives there; 0 inside it (the cosine finds it) and when it lies behind the surface
{
    const RtLight b = g_lights[g_lightCount + i]; const float3 to = b.pos - at; const float d2 = dot(to, to), r2 = b.radius * b.radius;
    if (d2 <= r2 * 1.05) return 0; const float up = dot(n, to) + b.radius; return up <= 0 ? 0 : b.color.x / d2 * saturate(up / (2 * b.radius));
}
float GlowSpan(uint i, float3 at, out float3 axis) { const RtLight b = g_lights[g_lightCount + i]; axis = b.pos - at; const float d2 = dot(axis, axis), s2 = b.radius * b.radius / d2; axis /= sqrt(d2); return s2 / (1 + sqrt(1 - s2)); }   // 1 - the cosine of the cone's half angle
// d comes in drawn by the cosine about n. Returns what the light found along d (as it goes out) has to be multiplied by; 0: that way is into the surface.
float GlowDirection(float3 at, float3 n, float3 face, float u0, float u1, float u2, inout float3 d)
{
    if (!g_ptGlowCount) return 1; float sum = 0; uint pick = 0; const uint count = min(g_ptGlowCount, 24u); uint i;
    float run = u0; for (i = 0; i < count; ++i) { const float w = GlowPower(i, at, n); if (w <= 0) continue; sum += w; const float p = w / sum; if (run < p) { pick = i; run /= p; } else run = (run - p) / max(1 - p, 1e-6); }   // one drawn by weight, with one random number used again
    if (sum <= 0) return 1; const float share = 0.5 * sum / (sum + GLOW_ROOM); bool aimed = false;
    if (u1 < share) {
        aimed = true; float3 axis, t, side; const float span = GlowSpan(pick, at, axis); Basis(axis, t, side);
        const float down = span * (u1 / share), c = 1 - down, s = sqrt(saturate(down * (1 + c))), a = 6.2831853 * u2; d = normalize(t * (cos(a) * s) + side * (sin(a) * s) + axis * c);
    }
    const float nl = dot(n, d); if (nl <= 0 || (aimed && dot(face, d) <= 0)) return 0; float cones = 0;
    for (i = 0; i < count; ++i) { const float w = GlowPower(i, at, n); if (w <= 0) continue; float3 axis; const float span = GlowSpan(i, at, axis); const float3 off = d - axis; if ((aimed && i == pick) || dot(off, off) * 0.5 <= span) cones += w / span; }   // (1 - cosine = half the squared distance: exact for narrow cones too)
    const float cosine = nl * 0.31830989; return cosine / ((1 - share) * cosine + share * cones / (sum * 6.2831853));
}
#endif
