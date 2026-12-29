// The interface over a generated picture (rhi\fg\f4fg.cpp, FfxHud). FSR makes the picture between two frames from the
// pictures without the interface; this puts the interface of the later frame on top, where the game drew it. Otherwise the
// generator moves the interface with the world behind it: the bars and numbers smear on every second picture.
//
// Only the finished picture and the one before the interface are known, not the interface's own opacity. The least opacity
// that explains the change is used: out = interface + (1 - a) * generated, finished = interface + (1 - a) * without.
// Where the two are equal the generated picture stays as it is.
Texture2D<float4> Finished : register(t0);
Texture2D<float4> Without : register(t1);
RWTexture2D<unorm float4> Picture : register(u0);
[RootSignature("DescriptorTable(SRV(t0, numDescriptors = 2), UAV(u0))")]
[numthreads(8, 8, 1)]
void main(uint2 p : SV_DispatchThreadID)
{
    uint w, h; Picture.GetDimensions(w, h); if (p.x >= w || p.y >= h) return;
    const float3 f = Finished[p].rgb, b = Without[p].rgb, d = f - b;
    if (all(abs(d) < 0.5 / 1023)) return;
    const float3 need = max(d / max(1 - b, 1e-4), -d / max(b, 1e-4));
    const float a = saturate(max(need.r, max(need.g, need.b)));
    const float4 g = Picture[p];
    Picture[p] = float4(saturate(f + (1 - a) * (g.rgb - b)), g.a);
}
