// The two small passes round Intel's XeSS (rhi\xess\f4xess.cpp). cs_6_0. After Fallout4-RT's up_convert.hlsl (theSchizz92, CC0).
//   in    the game's colour as it stands where the upscaler sits -> linear light, which the model is made for
//   out   the model's linear picture -> the game's encoding
// The pair is exact, so the picture's look stays the game's. 1 = paper white; under HDR output values go on above it.
cbuffer C : register(b0) { uint2 g_size; uint g_flags; uint g_pad; };
#define UP_OUT    1u   // the way back
#define UP_LINEAR 2u   // the colour is linear already (F4RHI_DLSS_HDR=1: the upscaler sits before tone mapping)
Texture2D<float4> t_colour : register(t0);
RWTexture2D<float4> u_colour : register(u0);

[numthreads(8, 8, 1)]
void main(uint2 px : SV_DispatchThreadID)
{
    if (any(px >= g_size)) return;
    float3 c = max(t_colour.Load(int3(px, 0)).rgb, 0);
    if (!(g_flags & UP_LINEAR)) c = pow(c, g_flags & UP_OUT ? 1 / 2.2 : 2.2);
    u_colour[px] = float4(c, 1);
}
