// Sun shafts ("god rays") without a shadow map: the share of each view ray that the sun reaches, found with rays into
// the ray tracing scene, and the light the air scatters toward the eye from it. docs\port\main_thread_cost.md, 9.9.
// Shared by rhi\shaders\godrays.hlsl (the trace, dxc), the apply shader f4rhi compiles at run time (fxc, ps_5_0: keep
// this file to what both compilers take) and rhi\rt\test\rt_test.hlsl (the offline check of the same code).
//
// The trace runs on every second pixel of every second row. Each traced pixel takes `steps` samples along its view ray,
// evenly spaced and shifted by one of 16 offsets that repeat every 4 x 4 traced pixels; the apply pass averages the
// 4 x 4 traced pixels around each full-resolution pixel whose depth is like its own, so a pixel sees 16 x steps
// evenly spaced samples. With
// F4RHI_GODRAYS_JITTER=0 nothing changes from frame to frame; without it the offsets move, for the upscaler to average.
//
// The includer defines, before including:
//   GODRAY_LIT(p, toSun)   0..1: how much of the sun reaches the point p (for GodRayMarch)
//   GODRAY_TRACED(px)      the traced value at a full-resolution pixel with even coordinates (for GodRayFilter); where
//                          the traced pixels are stored side by side (F4RHI_GODRAYS_PACK) the includer halves px
//   GODRAY_DEPTH(px)       the game's depth value at a full-resolution pixel (for GodRayFilter)
#ifndef RT_GODRAYS_HLSLI
#define RT_GODRAYS_HLSLI

static const float kGodRayOrder[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };
// `cell`: the traced pixel's coordinates (full-resolution coordinates halved).
float GodRayOffset(uint2 cell) { return (kGodRayOrder[(cell.x & 3) + (cell.y & 3) * 4] + 0.5) / 16.0; }
// `phase` (0..1, another one each frame; F4RHI_GODRAYS_JITTER): every offset moved by the same amount round the circle, so that the
// upscaler, which averages over frames, sees many times the samples of one frame.
float GodRayOffset(uint2 cell, float phase) { return frac(GodRayOffset(cell) + phase); }

// Which of the two a block takes when it holds a near surface and a far one (a gap in a window, a lamp post against the street): half of
// the blocks the farthest pixel, half the nearest, in a pattern in which both halves have offsets spread evenly over 0..1. With one
// fixed pixel a block, the camera's movement within a pixel decided from frame to frame which of the two was traced at all, and the
// haze of the other came and went (F4RHI_GODRAYS_EDGES).
bool GodRayPicksFar(uint2 cell) { return (((cell.x >> 1) + cell.y) & 1) != 0; }

#ifdef GODRAY_LIT
// The lit share of the view ray from `eye` along `dir` up to `reach`, each sample weighted by what the air lets
// through from there to the eye (`sigma`: extinction per scene unit; 0 for a plain mean).
float GodRayMarch(float3 eye, float3 dir, float reach, float3 toSun, uint steps, float offset, float sigma)
{
    float sum = 0, weights = 0;
    for (uint i = 0; i < steps; ++i) {
        float t = reach * (float(i) + offset) / float(steps), w = exp(-sigma * t);
        sum += w * GODRAY_LIT(eye + dir * t, toSun); weights += w;
    }
    return weights > 0 ? sum / weights : 0;
}
#endif

#ifdef GODRAY_TRACED
// GODRAY_SHIFT (the includer may define it; 1 when not): the traced pixels are every 2^shift-th of every 2^shift-th
// row. 2 is F4RHI_GODRAYS_STRIDE=4: a sixteenth of the pixels, the same 16 x steps samples a pixel from an area
// twice as wide and high.
#ifndef GODRAY_SHIFT
#define GODRAY_SHIFT 1
#endif
// The average is a window four traced pixels wide that moves with the pixel, not in steps from block to block (a beam's edge
// came out as a staircase): the outermost of the five columns and rows count by the part of them that is inside. Whatever the
// pixel, each of the 16 offsets has the same share in it. The weight by depth falls off instead of ending at one value, and
// never quite reaches zero: a wire with no traced pixel of its own takes what is around it.
float GodRayWindow(float d) { return saturate(2.5 - abs(d)); }
float GodRayAlike(int2 q, float zc) { float r = abs((1.0001 - GODRAY_DEPTH(q)) / zc - 1); return max(saturate((0.05 - r) / 0.03), 0.001 / (1 + 50 * r)); }
#define GODRAY_FILTER(NAME, TYPE, TRACED) \
TYPE NAME(int2 p) \
{ \
    float zc = 1.0001 - GODRAY_DEPTH(p), n = 0; TYPE sum = 0; float2 u = float2(p) / float(1u << (uint)GODRAY_SHIFT); int2 first = int2(floor(u + 0.5)) - 2; \
    for (int y = 0; y < 5; ++y) for (int x = 0; x < 5; ++x) { \
        int2 c = first + int2(x, y); float w = GodRayWindow(c.x - u.x) * GodRayWindow(c.y - u.y); if (w <= 0 || c.x < 0 || c.y < 0) continue; \
        int2 q = c << GODRAY_SHIFT; w *= GodRayAlike(q, zc); sum += TRACED(q) * w; n += w; \
    } \
    return sum / max(n, 1e-6); \
}
GODRAY_FILTER(GodRayFilter, float, GODRAY_TRACED)
#ifdef GODRAY_TRACED3
GODRAY_FILTER(GodRayFilter3, float3, GODRAY_TRACED3)   // the same average of all three channels (F4RHI_AIR)
#endif
#ifdef GODRAY_TRACED4
// The same average where the traced pixel brings the length of its ray (alpha): `len` is the pixel's own. A traced pixel is then not
// tied to one place in its block (GodRayPick below), and one read does for two.
float3 GodRayFilterLen(int2 p, float len)
{
    float n = 0; float3 sum = 0; float2 u = float2(p) / float(1u << (uint)GODRAY_SHIFT); int2 first = int2(floor(u + 0.5)) - 2; len = max(len, 1);
    for (int y = 0; y < 5; ++y) for (int x = 0; x < 5; ++x) {
        int2 c = first + int2(x, y); float w = GodRayWindow(c.x - u.x) * GodRayWindow(c.y - u.y); if (w <= 0 || c.x < 0 || c.y < 0) continue;
        float4 v = GODRAY_TRACED4(c); if (v.a <= 0) continue; float r = abs(v.a / len - 1); w *= max(saturate((0.05 - r) / 0.03), 0.001 / (1 + 50 * r)); sum += v.rgb * w; n += w;
    }
    return sum / max(n, 1e-6);
}
#endif
#endif

// The outdoor haze (F4RHI_AIR; docs\port\water.md, "Fog"): air whose density falls off with height (scale height `h` above
// the height `base`, a sixth of it over six times that height), uneven at two sizes and drifting with the wind. Its
// thickness and colours are the weather's own fog's; only where it lies and how it is lit is ours. World coordinates.
float AirHash(int3 c) { uint3 q = uint3(c) * uint3(1597334673u, 3812015801u, 2798796415u); uint n = (q.x ^ q.y ^ q.z) * 1597334673u; n ^= n >> 15; return float(n & 0xffffffu) / 16777215.0; }
float AirNoise(float3 p)
{
    int3 i = int3(floor(p)); float3 f = p - floor(p); f = f * f * (3 - 2 * f); float v[2];
    for (int z = 0; z < 2; ++z)
        v[z] = lerp(lerp(AirHash(i + int3(0, 0, z)), AirHash(i + int3(1, 0, z)), f.x), lerp(AirHash(i + int3(0, 1, z)), AirHash(i + int3(1, 1, z)), f.x), f.y);
    return lerp(v[0], v[1], f.z);
}
// The base is the water level: where the view ray meets it (1e9: nowhere). The depth buffer holds the bed under the water, not its surface.
float AirWater(float eyeZ, float dirZ, float base) { return eyeZ > base && dirZ < -1e-5 ? (base - eyeZ) / dirZ : 1e9; }
float AirHeight(float z, float base, float h) { float up = max(z - base, 0); return 0.85 * exp(-up / h) + 0.15 * exp(-up / (6 * h)); }
float AirNoise2(float2 p) { int2 i = int2(floor(p)); float2 f = p - floor(p); f = f * f * (3 - 2 * f); return lerp(lerp(AirHash(int3(i, 0)), AirHash(int3(i + int2(1, 0), 0)), f.x), lerp(AirHash(int3(i + int2(0, 1), 0)), AirHash(int3(i + 1, 0)), f.x), f.y); }
float AirDensity(float3 w, float2 drift, float base, float h)
{
    float high = AirHeight(w.z, base, h); if (high < 0.004) return high; float3 p = float3(w.xy + drift, w.z * 2.5);   // (far above it: nothing to be uneven)
    float n = 0.65 * AirNoise2(p.xy / 2600.0) + 0.35 * AirNoise(float3(p.xy + drift * 0.6, p.z) / 800.0);
    float bank = smoothstep(0.3, 0.72, AirNoise2((w.xy + drift * 1.4) / 9000.0));   // banks of it, with thinner air between them
    return high * lerp(1.0, smoothstep(0.2, 0.8, n) * 2.0, 0.6) * (0.4 + 1.2 * bank);
}

// Light scattered toward the eye along a view ray `reach` long (in the medium's unit of length), of which the share
// `lit` is reached by the sun. The medium is the game's (Sky::GetGodraysSettings 0x14064cb40): three scattering terms,
// each a density per unit length and colour: air (Rayleigh phase), forward and backward (Henyey-Greenstein with
// eccentricities gFwd and -gBack). No absorption, so extinction is their sum. cosAngle: dot(view ray, toward the sun).
// Never more than `intensity` times the phase-weighted albedo: (1 - exp(-s x)) / s * s_k <= s_k / s <= 1.
float GodRayHg(float g, float c) { return (1 - g * g) / (12.5663706 * pow(max(1 + g * g - 2 * g * c, 1e-4), 1.5)); }
float3 GodRayScatter(float3 intensity, float3 air, float3 fwd, float3 back, float gFwd, float gBack, float cosAngle, float lit, float reach)
{
    float3 s = air + fwd + back;
    float3 toEye = air * (0.0596831037 * (1 + cosAngle * cosAngle)) + fwd * GodRayHg(gFwd, cosAngle) + back * GodRayHg(-gBack, cosAngle);
    float3 column = (1 - exp(-s * reach)) / max(s, 1e-12);   // the integral of what gets through, 0..reach
    return intensity * toEye * column * lit;
}
#endif
