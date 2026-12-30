// The sky's clouds (rhi\sky\clouds.inl; docs\port\clouds.md): three layers of air with water in it, marched. Lengths in metres, z up, the eye's place is the origin of the map.
// Compiled by f4rhi at run time (fxc, ps_5_0).
Texture3D<float4> tShape : register(t0); Texture3D<float4> tFine : register(t1); SamplerState wrapSampler : register(s0);
cbuffer Air : register(b0) {
    float4 toSun;       // xyz; w: 1 / the shadow map's width in metres
    float4 cover;       // of the low, the middle and the high layer, 0..1; w: how much of the low one is a closed grey sheet
    float4 place;       // xy: where the eye stands in the moving air of the low layer; z: the eye's height; w: the clock of what forms and goes, in turns
    float4 wind;        // xy: its direction; z: how thick the low layer's water is, per metre; w: the map's size
};
static const float kEarth = 6371000, kPi = 3.14159265;
static const float2 kLow = float2(1300, 2900), kMiddle = float2(4200, 4900), kHigh = float2(8600, 9400);

struct V { float4 pos : SV_Position; };
V vs(uint id : SV_VertexID) { V o; float2 uv = float2((id << 1) & 2, id & 2); o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 1, 1); return o; }

// The whole sky, and a little below its edge, on a square: an octahedron's upper half, its rim at kRim under the horizon.
static const float kRim = 0.05;
float2 SkyToMap(float3 d) { float3 m = float3(d.xy, max((d.z + kRim) / (1 + kRim), 0)); m /= abs(m.x) + abs(m.y) + m.z; return float2(m.x + m.y, m.x - m.y) * 0.5 + 0.5; }
float3 MapToSky(float2 uv)
{
    uv = uv * 2 - 1; float3 v = float3((uv.x + uv.y) * 0.5, (uv.x - uv.y) * 0.5, 0); v.z = 1 - abs(v.x) - abs(v.y); v = normalize(v);
    float k = 1 + kRim, a = dot(v.xy, v.xy) + k * k * v.z * v.z, b = kRim * k * v.z, q = (b + sqrt(b * b + a * (1 - kRim * kRim))) / a; return normalize(float3(v.xy * q, k * v.z * q - kRim));
}
float ToShell(float3 d, float h) { float r = kEarth + place.z, b = r * d.z, e = kEarth + h; return -b + sqrt(max(b * b + e * e - r * r, 0)); }
float Height(float3 p) { return p.z + place.z + dot(p.xy, p.xy) / (2 * kEarth); }
float Remap(float x, float a, float b) { return saturate((x - a) / max(b - a, 1e-4)); }

// How thick the low layer is at p, 0..1. fine: with the frayed edges. Heaps come from four sizes of the same noise, so an outline is ragged at every size, and thin out
// toward their edges instead of ending there; two sizes of finer noise, pulled about by a third, draw them into shreds.
float LowAt(float3 p, float mip, bool fine)
{
    float h = (Height(p) - kLow.x) / (kLow.y - kLow.x); if (h <= 0 || h >= 1) return 0;
    float2 g = p.xy + place.xy; float lean = h * 420; float3 q = float3(g + wind.xy * lean, 0); float form = place.w * 2.3;
    float4 wide = tShape.SampleLevel(wrapSampler, float3(g / 23000, place.w), 0); float land = saturate(cover.x + (wide.b - 0.5) * 1.0 * (1 - cover.w));
    float top = lerp(lerp(0.22, 0.95, wide.g * wide.g), 0.8, cover.w), rise = smoothstep(0, 0.12, h) * smoothstep(top, top * 0.25, h);
    float up = lerp(rise, sqrt(rise), cover.w), least = 1 - (0.98 + 0.12 * cover.w) * land, s = 0.60 * tShape.SampleLevel(wrapSampler, float3(q.xy / 7400, h * 0.22 + form), mip).r;
    if ((s + 0.40 - 0.1552) * 1.45 * up <= least) return 0;   // whatever the smaller sizes add
    s += 0.27 * tShape.SampleLevel(wrapSampler, float3(q.yx / 2900 + 0.31, h * 0.55 + form * 2), mip).r; s += fine ? 0.13 * tShape.SampleLevel(wrapSampler, float3(q.xy / 1130 + 0.67, h * 1.4 + form * 4), mip + 0.5).r : 0.065;
    s = saturate((s - 0.5) * 1.45 + 0.5); float d = Remap(s * up, least, 1); if (d <= 0) return 0; if (!fine) return saturate((d - 0.10 * (1 - cover.w)) * 2.2);
    float3 pull = tShape.SampleLevel(wrapSampler, float3(q.xy / 1700, h * 0.9 + form * 3), mip).rgb - 0.5; float2 w = q.xy + pull.xy * 260 * (1.3 - h);
    float3 e = tFine.SampleLevel(wrapSampler, float3(w / 900, h * 1.7 + place.w * 9), mip).rgb; float e2 = tShape.SampleLevel(wrapSampler, float3(w.yx / 420, h * 3.6 - place.w * 17), mip + 0.5).r;
    float f = lerp(1 - dot(e, float3(0.5, 0.3, 0.2)), e2, 0.45); f = saturate((f - 0.5) * 1.6 + 0.5); f = lerp(1 - f, f, saturate(h * 5 + 0.2));
    d = Remap(d, f * 0.42 * (1 - 0.45 * cover.w), 1); return saturate(d * lerp(2.3, 2.6, cover.w)) * (0.35 + 0.65 * saturate(h * 2.2));
}
float MiddleAt(float3 p, float mip)   // a thin veil that has broken up into ripples and shreds
{
    float h = (Height(p) - kMiddle.x) / (kMiddle.y - kMiddle.x); if (h <= 0 || h >= 1 || cover.y <= 0.01) return 0; float2 g = p.xy + place.xy * 1.35 + 7100;
    float wide = tShape.SampleLevel(wrapSampler, float3(g / 37000, 0.37 + place.w), 0).b, land = saturate(cover.y + (wide - 0.5) * 1.5); if (land <= 0.02) return 0;
    float2 pull = tShape.SampleLevel(wrapSampler, float3(g / 5200, 0.2 + place.w * 3), mip).rb - 0.5; g += pull * 900;
    float s = 0.5 * tShape.SampleLevel(wrapSampler, float3(g / 13000, h * 0.05 + 0.6), mip).r + 0.3 * tShape.SampleLevel(wrapSampler, float3(g.yx / float2(3400, 5200), h * 0.15), mip).r + 0.2 * tShape.SampleLevel(wrapSampler, float3(g / 1300, h * 0.4), mip + 0.5).r;
    s = Remap(saturate((s - 0.5) * 1.5 + 0.5) * (1 - pow(abs(2 * h - 1), 2)), 1 - land, 1.05); return s * s * 1.6 + s * 0.15;
}
float HighAt(float2 g0, float mip)
{
    if (cover.z <= 0.01) return 0; float2 g = g0 + place.xy * 1.8 - 5200, a = wind.xy, o = float2(dot(g, a), dot(g, float2(-a.y, a.x)));
    float bend = tShape.SampleLevel(wrapSampler, float3(g / 61000, 0.81), 0).b; o.y += bend * 3000;                 // long threads, combed by the wind up there
    float wide = tShape.SampleLevel(wrapSampler, float3(g / 41000, 0.13 + place.w), 0).b, land = saturate(cover.z + (wide - 0.5) * 1.5);
    float2 pull = tShape.SampleLevel(wrapSampler, float3(g / 19000, 0.33), mip).rb - 0.5; o += pull * float2(2600, 900);
    float s = 0.45 * tShape.SampleLevel(wrapSampler, float3(o.x / 42000, o.y / 14000, 0.45), mip).b + 0.33 * tShape.SampleLevel(wrapSampler, float3(o.x / 26000, o.y / 5200, 0.2), mip).r + 0.14 * tShape.SampleLevel(wrapSampler, float3(o.x / 13000, o.y / 2300, 0.7), mip).r + 0.08 * tShape.SampleLevel(wrapSampler, float3(o.x / 5200, o.y / 1100, 0.9), mip + 0.5).r;
    s = Remap(s, 0.78 - 0.55 * land, 1); return s * s * 1.7;
}
float Hg(float g, float c) { return (1 - g * g) / (4 * kPi * pow(max(1 + g * g - 2 * g * c, 1e-4), 1.5)); }
// Sunlight that has come through `deep` of cloud and goes on to the eye: once scattered, and what has been thrown about inside (softer and further each time).
float Scatter(float deep, float c)
{
    float s = 0, a = 1, b = 1, g = 1; for (int i = 0; i < 4; ++i) { s += a * exp(-deep * b) * lerp(Hg(0.80 * g, c), Hg(-0.25 * g, c), 0.35); a *= 0.62; b *= 0.32; g *= 0.55; } return s * kPi;
}
float Order(float2 p) { return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715)))); }

// One place of the sky's map. r: sunlight, g: light of the sky, both of what the clouds send; b: how far off they are (kilometres, weighted); a: what gets through.
float4 sky(V i) : SV_Target
{
    float3 d = MapToSky(i.pos.xy / wind.w), sun = toSun.xyz; float c = dot(d, sun), through = 1, lit = 0, own = 0, way = 0, seen = 0, jitter = 0.125 + 0.25 * (((uint)i.pos.x & 1) * 2 + (((uint)i.pos.x ^ (uint)i.pos.y) & 1));
    if (d.z < -0.045) return float4(0, 0, 0, 1);
    {   // low
        float a = ToShell(d, kLow.x), b = ToShell(d, kLow.y), len = min(b - a, 14000), n = clamp(len / 26, 60, 144), dt = len / n, t = a + dt * jitter, mip = clamp(log2(a / 9000), 0, 3);
        [loop] for (int k = 0; k < (int)n && through > 0.01; ++k, t += dt) {
            float3 p = d * t; float m = LowAt(p, mip, true); if (m <= 0) continue; float h = saturate((Height(p) - kLow.x) / (kLow.y - kLow.x)), x = m * wind.z, deep = 0, s0 = 25;
            [loop] for (int j = 0; j < 6; ++j) { float s1 = s0 * 1.9; deep += LowAt(p + sun * (0.5 * (s0 + s1)), mip + 0.5 * j, j < 2) * (s1 - s0); s0 = s1; } deep *= wind.z;
            float step = exp(-x * dt), w = through * (1 - step), powder = 1 - 0.45 * exp(-deep * 1.5 - x * 40) * saturate(0.6 - 0.4 * c);
            lit += w * Scatter(deep, c) * powder; own += w * (0.22 + 0.78 * h) * lerp(1, 0.62, cover.w * (1 - h)); way += w * t; seen += w; through *= step;
        }
    }
    [branch] if (through > 0.02) {   // middle
        float a = ToShell(d, kMiddle.x), b = ToShell(d, kMiddle.y), len = min(b - a, 9000), dt = len / 16, t = a + dt * jitter, mip = clamp(log2(a / 16000), 0, 3);
        for (int k = 0; k < 16; ++k, t += dt) { float3 p = d * t; float m = MiddleAt(p, mip); if (m <= 0) continue; const float thick = 0.0042; float deep = (m * 120 + MiddleAt(p + sun * 160, mip + 1) * 240) * thick, step = exp(-m * thick * dt), w = through * (1 - step);
            lit += w * Scatter(deep, c); own += w * 0.85; way += w * t; seen += w; through *= step; }
    }
    [branch] if (through > 0.02) {   // high
        float a = ToShell(d, 0.5 * (kHigh.x + kHigh.y)); float m = HighAt(d.xy * a, clamp(log2(a / 26000), 0, 3)), step = exp(-m * 0.55 * min(1 / max(d.z, 0.12), 4)), w = through * (1 - step);
        lit += w * Scatter(0.25 * m, c); own += w * 0.9; way += w * a; seen += w; through *= step;
    }
    return float4(lit, own, seen > 0 ? way / seen / 1000 : 60, through);
}
// What of the sun gets through the clouds to a place on the ground (height 0), for the square around the eye.
float4 shade(V i) : SV_Target
{
    float3 sun = toSun.xyz, p0 = float3((i.pos.xy / 512 - 0.5) / toSun.w, -place.z); float up = max(sun.z, 0.12), deep = 0, jitter = Order(i.pos.xy);
    const int n = 14; float dt = (kLow.y - kLow.x) / n / up; for (int k = 0; k < n; ++k) deep += LowAt(p0 + sun * ((kLow.x - 0) / up + dt * (k + jitter)), 1, false) * dt; deep *= wind.z * 0.8;
    for (int j = 0; j < 3; ++j) deep += MiddleAt(p0 + sun * ((lerp(kMiddle.x, kMiddle.y, (j + 0.5) / 3)) / up), 1) * (kMiddle.y - kMiddle.x) / 3 / up * 0.006;
    float t = 0.72 * exp(-deep) + 0.28 * exp(-deep * 0.12); return float4(t, t, t, t);
}

// ---- laid into the picture ----
Texture2D<float4> tOld : register(t2); Texture2D<float4> tNew : register(t3); Texture2D<float4> tShadeOld : register(t4); Texture2D<float4> tShadeNew : register(t5); Texture2D<float> tDepth : register(t6); SamplerState clampSampler : register(s1);
cbuffer Show : register(b1) {
    row_major float4x4 clipToWorld; float4 size;    // 1 / width, 1 / height of the rendered picture, how much of the new map (0..1), the map's size
    float4 movedOld, movedNew;                      // xy: how far the air has gone past the eye since each map was made, metres
    float4 bright, dark;                            // the light on the clouds' sunny side and in their shade; bright.w: 1 / the distance the haze takes them in, km
    float4 low;                                     // the light of the sky low down (what the shade far off takes on); w: how strong the shadows are
    float4 sunAt;                                   // xyz: to the sun; w: 1 / the shadow map's width in metres
    float4 eye;                                     // x: the eye's height in metres; y: metres a game unit; z: the depth where the world begins
};
float4 Map(Texture2D<float4> t, float3 d, float2 moved)
{
    float far = t.SampleLevel(clampSampler, SkyToMap(d), 0).b * 1000; float2 uv = SkyToMap(normalize(float3(d.xy * far + moved, d.z * far)));
    // Four reads half a texel out: any two neighbours count alike, so the four offsets the march uses in turn (sky, jitter) cancel out exactly.
    float2 e = 0.5 / size.w; float4 s = 0.25 * (t.SampleLevel(clampSampler, uv - e, 0) + t.SampleLevel(clampSampler, uv + e, 0) + t.SampleLevel(clampSampler, uv + float2(e.x, -e.y), 0) + t.SampleLevel(clampSampler, uv + float2(-e.x, e.y), 0));
    return float4(max(s.rgb, 0), saturate(s.a));
}
float4 lay(V i) : SV_Target
{
    float2 uv = i.pos.xy * size.xy; float4 q = mul(clipToWorld, float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1)); float3 d = normalize(q.xyz / q.w); if (d.z < -0.04) discard;
    float4 m = lerp(Map(tOld, d, movedOld.xy), Map(tNew, d, movedNew.xy), size.z); float hides = 1 - m.a; if (hides < 0.002) discard;
    float clear = exp(-m.b * bright.w) * smoothstep(-0.02, 0.06, d.z); float3 shade = lerp(low.rgb, dark.rgb, saturate(d.z * 2.5 + 0.25));
    return float4((m.r * bright.rgb + m.g * shade) * clear, hides * clear);
}
float CloudOver(V i)
{
    float z = tDepth.Load(int3(i.pos.xy, 0)); if (z >= 1 || z < eye.z) return 1; float2 uv = i.pos.xy * size.xy; float4 q = mul(clipToWorld, float4(uv * float2(2, -2) + float2(-1, 1), z, 1)); float3 p = q.xyz / q.w * eye.y;
    float2 g = p.xy - sunAt.xy / max(sunAt.z, 0.12) * (p.z + eye.x); float t = lerp(tShadeOld.SampleLevel(clampSampler, (g + movedOld.xy) * sunAt.w + 0.5, 0).r, tShadeNew.SampleLevel(clampSampler, (g + movedNew.xy) * sunAt.w + 0.5, 0).r, size.z);
    float2 e = abs(g * sunAt.w) * 2; t = lerp(t, 0.75, smoothstep(0.75, 0.95, max(e.x, e.y))); return lerp(1, t, low.w);
}
void shadow(V i, out float4 a : SV_Target0, out float4 b : SV_Target1) { a = b = CloudOver(i); }
