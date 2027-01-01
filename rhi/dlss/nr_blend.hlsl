// NVIDIA's neural rendering (f4nr.inl): how its answer comes onto the picture. FIT: the finished picture made smaller for the
// network ("Network resolution" below 100 %). The other pass: what the network changed, as a factor of brightness and a shift
// of colour in linear light, goes onto the full picture; at 100 %, with every strength at 1, that is the network's own answer.
Texture2D<float4> Full : register(t0);    // the picture at full size, as the upscaler left it
Texture2D<float4> Given : register(t1);   // what the network was given (the same at 100 %)
Texture2D<float4> Answer : register(t2);
RWTexture2D<unorm float4> Out : register(u0);
SamplerState Smooth : register(s0);
cbuffer C : register(b0) { uint c_w, c_h, c_view; float c_strength, c_detail, c_colour, c_limit; };
#define ROOT "RootConstants(num32BitConstants = 7, b0), DescriptorTable(SRV(t0, numDescriptors = 3), UAV(u0)), StaticSampler(s0, filter = FILTER_MIN_MAG_LINEAR_MIP_POINT, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP)"
static const float3 kLum = float3(0.2126, 0.7152, 0.0722);
float3 Lin(float3 x) { return select(x <= 0.04045, x / 12.92, pow((x + 0.055) / 1.055, 2.4)); }
float3 Enc(float3 x) { x = saturate(x); return select(x <= 0.0031308, x * 12.92, 1.055 * pow(x, 1 / 2.4) - 0.055); }
[RootSignature(ROOT)]
[numthreads(8, 8, 1)]
void main(uint2 p : SV_DispatchThreadID)
{
    if (p.x >= c_w || p.y >= c_h) return;
    const float2 size = float2(c_w, c_h), uv = (p + 0.5) / size;
#ifdef FIT
    float fw, fh; Full.GetDimensions(fw, fh); const float2 step = float2(fw, fh) / size / 4 / float2(fw, fh);   // four smooth looks inside the pixel: enough down to a quarter of the width
    float3 sum = 0; for (int y = -1; y <= 1; y += 2) for (int x = -1; x <= 1; x += 2) sum += Lin(Full.SampleLevel(Smooth, uv + float2(x, y) * step, 0).rgb);
    Out[p] = float4(Enc(sum / 4), 1);
#else
    const float4 c = Full[p]; const float3 a = Lin(c.rgb), g = Lin(Given.SampleLevel(Smooth, uv, 0).rgb), n = Lin(Answer.SampleLevel(Smooth, uv, 0).rgb);
    if (c_view == 1) { Out[p] = float4(Enc(g), c.a); return; }
    if (c_view == 2) { Out[p] = float4(Enc(n), c.a); return; }
    const float e = 1.0 / 1024, ya = dot(a, kLum), yg = dot(g, kLum), yn = dot(n, kLum), by = pow(clamp((yn + e) / (yg + e), 1 / c_limit, c_limit), c_detail);
    float3 o = max(a * by + (by - 1) * e, 0);                                                // the change of brightness, colours kept
    const float yo = dot(o, kLum); const float3 tg = g / (yg + e), tn = n / (yn + e);        // the change of colour, as a shift of each colour's share of the light
    o = max(o + (tn - tg) * (yo + e) * c_colour, 0);
    o = lerp(a, all(isfinite(o)) ? o : a, c_strength);
    Out[p] = float4(c_view == 3 ? saturate(0.5 + (Enc(o) - c.rgb) * 2) : Enc(o), c.a);
#endif
}
