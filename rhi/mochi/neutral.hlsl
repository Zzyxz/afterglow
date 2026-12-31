// "Neutral colours" (F4RHI_MOCHI_NEUTRAL, mochi.inl): what the neural network is given. The game tints and darkens its
// picture by weather, most of all under clouds; the network keeps the colours it gets. MEASURE looks at 64 x 36 places of
// the picture (the world without the interface) and follows them slowly, so nothing jumps when the view turns. The other
// pass takes the tint out, brings a dark day to a middle brightness and adds a little contrast. Nights and dark rooms are
// left nearly as they are (`day`), warm light is corrected by a third only, strongly coloured things hardly count.
Texture2D<float4> In : register(t0);
RWTexture2D<unorm float4> Out : register(u0);
RWStructuredBuffer<float4> Seen : register(u1);   // 0: colour of the light (rgb, brightness 1), how much day; 1: exposure, brightness seen
cbuffer C : register(b0) { uint c_w, c_h, c_reset; float c_follow, c_strength; };
#define ROOT "RootConstants(num32BitConstants = 5, b0), DescriptorTable(SRV(t0), UAV(u0)), UAV(u1)"
static const float3 kLum = float3(0.2126, 0.7152, 0.0722);
float3 Lin(float3 x) { return select(x <= 0.04045, x / 12.92, pow((x + 0.055) / 1.055, 2.4)); }
float3 Enc(float3 x) { x = saturate(x); return select(x <= 0.0031308, x * 12.92, 1.055 * pow(x, 1 / 2.4) - 0.055); }
#ifdef MEASURE
groupshared float4 g_sum[64]; groupshared float g_log[64];
[RootSignature(ROOT)]
[numthreads(64, 1, 1)]
void main(uint i : SV_GroupIndex)
{
    float4 sum = 0; float logs = 0;
    for (uint k = 0; k < 36; ++k) {
        const float3 q = Lin(In[uint2((i + 0.5) / 64 * c_w, (k + 0.5) / 36 * c_h)].rgb); const float y = dot(q, kLum), hi = max(q.r, max(q.g, q.b)), sat = (hi - min(q.r, min(q.g, q.b))) / (hi + 1e-3);
        const float w = smoothstep(0.001, 0.008, y) * (1 - smoothstep(0.6, 0.95, y)) * (1 - 0.8 * smoothstep(0.45, 0.85, sat)) + 1e-4;
        sum += float4(log(q + 1e-3) * w, w); logs += log(y + 1e-3);
    }
    g_sum[i] = sum; g_log[i] = logs;
    GroupMemoryBarrierWithGroupSync();
    if (i) return;
    for (uint n = 1; n < 64; ++n) { sum += g_sum[n]; logs += g_log[n]; }
    float3 m = exp(sum.rgb / sum.w); m /= dot(m, kLum); const float seen = exp(logs / (64 * 36)) - 1e-3, day = smoothstep(0.012, 0.06, seen);
    float4 a = float4(m, day), b = float4(clamp(0.18 / max(seen, 1e-4), 0.85, 1.8), seen, 0, 0);
    const float4 a0 = Seen[0], b0 = Seen[1]; if (!c_reset && all(isfinite(a0)) && all(isfinite(b0)) && b0.x > 0) { a = lerp(a0, a, c_follow); b = lerp(b0, b, c_follow); }
    Seen[0] = a; Seen[1] = b;
}
#else
[RootSignature(ROOT)]
[numthreads(8, 8, 1)]
void main(uint2 p : SV_DispatchThreadID)
{
    if (p.x >= c_w || p.y >= c_h) return;
    const float4 c = In[p], a = Seen[0]; const float day = a.w; const float3 m = max(a.rgb, 0.05);
    float3 g = clamp(pow(m, -0.9 * (m.b > m.r ? 1 : 0.35) * (0.3 + 0.7 * day)), 0.6, 1.6); g /= dot(g * m, kLum);
    float3 o = Lin(c.rgb) * g * lerp(1, Seen[1].x, day); const float y = dot(o, kLum); o = lerp(o, y, 0.12 * day);
    o = select(o > 0.6, 0.6 + 0.4 * (1 - exp(-(o - 0.6) / 0.4)), o);   // bright things stay below white
    o = Enc(o); o += 0.12 * day * (o - 0.45) * 4 * o * (1 - o);
    const float grain = frac(52.9829189 * frac(dot(float2(p), float2(0.06711056, 0.00583715)))) - 0.5;   // fixed on the screen: no contour lines where the dark is lifted
    Out[p] = float4(saturate(lerp(c.rgb, o, c_strength) + grain * c_strength / 255), c.a);
}
#endif
