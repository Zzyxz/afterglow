// Replacement for the shading passes of Fallout 4's tiled deferred lighting (family DFTiledLighting, compute shader
// ids 1 and 2): per pixel, every unshadowed point light of the pixel's 8x8 tile, written to RT 35 (diffuse / 3) and
// RT 36 (specular). Id 2 also adds the ambient cube. The culling passes (ids 0 and 3..18) are not replaced.
//
// Same bindings as the originals: cb0, cb12, t0 depth, t1 albedo, t2 normals, t4 material, t6 lights (48 bytes),
// t7 per-tile light lists (512 bytes), u0, u1.
//
//   DF_MODEL          0 = the game's own model (parity build), 1 = GGX (default)
//   DF_TILED_AMBIENT  id 2: ambient cube at cb0[4..6]
#ifndef DF_MODEL
#define DF_MODEL 1
#endif

#include "ggx_brdf.hlsl"

#if defined(DF_TILED_AMBIENT)
#define DF_CB0_ROWS 7
#else
#define DF_CB0_ROWS 4
#endif

cbuffer Tiled : register(b0) { float4 c0[DF_CB0_ROWS]; }
cbuffer PerFrame : register(b12) { float4 c12[30]; }

struct TiledLight
{
    uint flags;          // 1 point, 2 ignore roughness, 4 ignore rim, 8 attenuation only, 16 specular
    float3 position;     // view space
    float radius;
    float3 colour;       // linear, times dimmer and fade
    float3 attenuation;
    float pad;
};
struct TileList
{
    uint count;
    uint index[127];
};

Texture2D<float4> tDepth : register(t0);
Texture2D<float4> tAlbedo : register(t1);
Texture2D<float4> tNormal : register(t2);
Texture2D<float4> tMaterial : register(t4);
StructuredBuffer<TiledLight> tLights : register(t6);
StructuredBuffer<TileList> tTiles : register(t7);
RWTexture2D<float4> uDiffuse : register(u0);
RWTexture2D<float4> uSpecular : register(u1);

#if defined(DF_TILED_AMBIENT)
float3 AmbientCube(float3 n)
{
    float4 v = float4(n, 1.0);
    float3 gammaSpace = float3(dot(c0[4], v), dot(c0[5], v), dot(c0[6], v));
#if DF_MODEL == 0
    return pow(gammaSpace, 2.2);                 // as the game: undefined for a negative value
#else
    return pow(max(gammaSpace, 0.0), 2.2);
#endif
}
#endif

[numthreads(8, 8, 1)]
void main(uint3 group : SV_GroupID, uint3 inGroup : SV_GroupThreadID)
{
    uint tile = group.y * (uint)c0[2].z + group.x;
    uint2 pixel = group.xy * 8 + inGroup.xy;
    uint count = tTiles[tile].count;
    uint used = min(count, 127u);

    float depth = tDepth.Load(int3(pixel, 0)).x;
    float4 ndc;
    ndc.x = (float)pixel.x * c0[3].x * 2.0 - 1.0;
    ndc.y = (1.0 - c0[3].y * (float)pixel.y) * 2.0 - 1.0;
    ndc.w = 1.0;
    float4 m0, m1, m2, m3;
    if (depth <= 0.01) { ndc.z = depth * 100.0; m0 = c12[24]; m1 = c12[25]; m2 = c12[26]; m3 = c12[27]; }
    else { ndc.z = depth * 1.01 - 0.01; m0 = c12[20]; m1 = c12[21]; m2 = c12[22]; m3 = c12[23]; }
    float3 P = float3(dot(m0, ndc), dot(m1, ndc), dot(m2, ndc)) / dot(m3, ndc);

    float2 e = tNormal.Load(int3(pixel, 0)).xy * 4.0 - 2.0;
    float f = dot(e, e);
    float3 N = float3(e * sqrt(max(1.0 - f * 0.25, 0.0)), f * 0.5 - 1.0);
    float3 V = normalize(-P);
    float NV = dot(N, V);

    float4 material = tMaterial.Load(int3(pixel, 0));
    bool hair = abs(material.w * 255.0 - 1.0) < 0.25;
    float gloss = material.x;
    float strength = hair ? 0.0 : material.y;
    float exponent = GameSpecularExponent(gloss);
#if DF_MODEL != 0
    GgxMaterial ggx = GgxMaterialFromGame(exponent, strength);
#endif

    float3 diffuseSum = 0.0, specularSum = 0.0;
#if defined(DF_TILED_AMBIENT)
    {
        diffuseSum = AmbientCube(N);
#if DF_MODEL == 0
        float3 R = (NV + NV) * N - V;
        specularSum = AmbientCube(R) * (0.25 * pow(1.0 - saturate(NV), 3.0 - gloss)) * strength;
#else
        if (!hair)
        {
            float ad, as;
            GgxAmbient(ggx, N, V, ad, as);
            specularSum = AmbientCube(GgxAmbientDirection(ggx, N, V)) * as;
            diffuseSum *= ad;
        }
#endif
    }
#endif

    if (count != 0)
    {
        float albedoAlpha = tAlbedo.Load(int3(pixel, 0)).w;
        for (uint i = 0; i < used; ++i)
        {
            TiledLight light = tLights[tTiles[tile].index[i]];
            float3 toLight = light.position - P;
            float distanceSquared = dot(toLight, toLight);
            float3 d3 = light.colour, s3 = 0.0;
            if ((light.flags & 8) == 0)
            {
                float3 L = toLight * rsqrt(distanceSquared);
                float NL = dot(N, L);
                float nl = min(max(NL, 0.0), 1.0);
                float d = 0.0, s = 0.0;
                if (hair)
                {
                    VanillaHair(material.xyz, V, L, NL, albedoAlpha, c12[28], c12[29], d, s);
                    s = (light.flags & 16) ? s * nl : 0.0;
                }
                else
                {
#if DF_MODEL == 0
                    float rough = (light.flags & 2) ? 0.0 : 1.0 - gloss;
                    d = rough != 0.0 ? VanillaDiffuse(N, V, L, NL, NV, rough) : nl;
                    if (light.flags & 16)
                        s = VanillaSpecular(N, V, L, nl, NV, exponent, exponent) * (strength * 3.141593) * nl;
#else
                    GgxLight(ggx, N, V, L, (light.flags & 16) != 0, d, s);
#endif
                }
#if DF_MODEL == 0
                if ((light.flags & 4) == 0) d += VanillaRim(V, L, nl, NV, 1.0 - gloss);
#else
                if (hair && (light.flags & 4) == 0) d += VanillaRim(V, L, nl, NV, 1.0 - gloss);
#endif
                d3 = light.colour * d;
                s3 = light.colour * s;
            }
            float x = saturate(sqrt(distanceSquared) / light.radius);
            float att = pow(1.0 - saturate(light.attenuation.y * pow(x, light.attenuation.z) + light.attenuation.x), 2.2);
            diffuseSum += d3 * att;
            specularSum += s3 * att;
        }
    }

    uDiffuse[pixel] = float4(diffuseSum * (c0[2].y * 0.333333), 0.0);
    uSpecular[pixel] = float4(specularSum, 0.0);
}
