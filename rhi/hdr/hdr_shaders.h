// HDR output: the shaders (docs/port/hdr_output.md). All of them are our own; none of the game's is replaced.
//
// kHdrLift runs once a frame, when the game's effects have finished their picture and before the 3D interface and the menus are drawn over it.
// It has that picture (what an SDR display would show), the scene's light as it was before the game's tone map, and the light the eye is used
// to. From those it works out how much brighter than white a place really is, and raises the picture there. Dark and middle tones, and the
// colour the game (or a mod: weather, ENB-like tables, image spaces) gave the picture, stay.
// kHdrEncode is the pass at Present: the picture with its interface into the swap chain's encoding.
#pragma once

static const char kHdrLift[] = R"f4hdr(
cbuffer Args : register(b0) {
    float2 toScene, shift;         // output pixel -> texel of the scene's copy; the frame's jitter in its texels
    float2 sceneMost; float peak, level;   // the last texel; the display's peak over paper white; paper white over interface white
    float keep, knee, noise, show; // how much of the picture's own hue a highlight keeps; where raising begins; frame number; 1: a view of the raise
};
cbuffer Eye : register(b1) { float4 unused, eye; }   // eye: x most, y least exposure, z the brightness aimed at (the game's settings for this place)
Texture2D<float4> tPicture : register(t0); Texture2D<float4> tScene : register(t1); Texture2D<float4> tLight : register(t2); SamplerState smooth : register(s0);
struct V { float4 pos : SV_Position; };
V vs(uint id : SV_VertexID) { V o; float2 uv = float2((id << 1) & 2, id & 2); o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }
static const float3 kLum = float3(0.2126, 0.7152, 0.0722);

float3 Scene(float2 at) { float2 size; tScene.GetDimensions(size.x, size.y); return max(tScene.SampleLevel(smooth, clamp(at, 0.5, sceneMost) / size, 0).xyz, 0.0); }

// How bright a place is to be, and how bright a picture that ends at white shows it, both with 1 = paper white, for exposed light x.
// Under the knee they are the same. Over it the first goes on in proportion to the light and bends towards the display's peak.
float Wanted(float x) { float over = max(0.5 * x - knee, 0.0), room = max(peak - knee, 1e-3); return knee + room * (1.0 - exp(-over / room)); }
float Shown(float x) { return 1.0 - (1.0 - knee) * exp(-0.54 * max(x - 2.0 * knee, 0.0)); }
float Raise(float3 c) { float x = max(dot(c, kLum), 0.6 * max(c.x, max(c.y, c.z))); return clamp(Wanted(x) / Shown(x), 1.0, peak); }

float4 ps(V i) : SV_Target
{
    float3 v = tPicture.Load(int3(i.pos.xy, 0)).xyz, lin = pow(max(v, 0.0), 2.2);
    float light = tLight.Load(int3(0, 0, 0)).x, exposure = clamp(eye.z / max(light, 1e-3), eye.y, max(eye.y, eye.x));
    // nine samples about the place, weighted to a tent, and the raise averaged as a ratio: the scene's copy is not anti-aliased, the picture is
    float2 at = i.pos.xy * toScene + shift; float sum = 0; float3 near = 0;
    [unroll] for (int y = -1; y <= 1; ++y) [unroll] for (int x = -1; x <= 1; ++x) {
        float w = (2 - abs(x)) * (2 - abs(y)) / 16.0; float3 c = Scene(at + float2(x, y)) * exposure; sum += w * log2(Raise(c)); near += w * c / (1.0 + dot(c, kLum)); }
    // only where the picture itself is bright: not on smoke, a fade to black, a menu's grey or a blurred edge in front of a lamp
    float raise = exp2(sum * smoothstep(0.12, 0.55, max(lin.x, max(lin.y, lin.z))));
    float3 wide = lin * raise;
    if (keep < 1.0 && raise > 1.0) { float3 own = near * (dot(wide, kLum) / max(dot(near, kLum), 1e-4)); wide = lerp(wide, own, (1.0 - keep) * saturate((raise - 1.0) * 2.0)); }
    if (show > 0) return float4(pow(saturate(log2(raise) / log2(max(peak, 1.01))), 1 / 2.2), dot(lin, kLum) * 0.5, 0, 1);
    float3 o = pow(wide * level, 1 / 2.2);
    float n = frac(52.9829189 * frac(dot(i.pos.xy + 5.588238 * noise, float2(0.06711056, 0.00583715)))) - 0.5;   // the game's picture has 8 bits: no steps where it is raised
    return float4(raise > 1.001 ? max(o + n / 255.0 * pow(raise, 1 / 2.2), 0.0) : o, 1);
}
)f4hdr";

// The pass at Present: the float back buffer (2.2-encoded values relative to interface white, not clipped at 1) into
// the swap chain's encoding. Also the debug views, and the 8-bit picture for screenshots.
static const char kHdrEncode[] = R"f4hdr(
cbuffer Args : register(b0) {
    float uiNits, peakNits, paperNits, gamut;   // gamut: 0 = BT.709 colours as they are, up to 1 = read as BT.2020
    int mode, view, srgb, uiClamp;              // mode: 1 HDR10, 2 scRGB, 3 the 8-bit picture; view: F4RHI_HDR_DEBUG; uiClamp: tBefore holds this frame's picture
};
Texture2D<float4> tBack : register(t0); Texture2D<float4> tBefore : register(t1);   // tBefore: the picture before the menus were drawn
struct V { float4 pos : SV_Position; };
V vs(uint id : SV_VertexID) { V o; float2 uv = float2((id << 1) & 2, id & 2); o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }
float3 Decode(float3 v) { v = max(v, 0.0); return srgb ? (v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4)) : pow(v, 2.2); }
float3 Pq(float3 nits)
{
    float3 p = pow(saturate(nits / 10000.0), 0.1593017578125);
    return pow((0.8359375 + 18.8515625 * p) / (1.0 + 18.6875 * p), 78.84375);
}
float3 Bands(float nits)   // luminance in steps: the legend is in docs\port\hdr_output.md
{
    if (nits < 0.1) return float3(0, 0, 0);          if (nits < 1) return float3(0.02, 0.02, 0.10);
    if (nits < 10) return float3(0.0, 0.05, 0.45);    if (nits < 50) return float3(0.0, 0.35, 0.55);
    if (nits < 100) return float3(0.0, 0.5, 0.15);    if (nits < paperNits) return float3(0.35, 0.6, 0.1);
    if (nits < 2 * paperNits) return float3(0.8, 0.8, 0.0);  if (nits < 1000) return float3(0.9, 0.45, 0.0);
    if (nits < 2000) return float3(0.9, 0.05, 0.0);   if (nits < 4000) return float3(0.9, 0.0, 0.7);
    return float3(1, 1, 1);
}
float4 ps(V i) : SV_Target
{
    int3 at = int3(i.pos.xy, 0);
    float3 v = tBack.Load(at).xyz;
    if (mode == 3) return float4(saturate(v), 1);   // screenshots: what an 8-bit back buffer would have held
    if (uiClamp) {
        // What the menus drew cannot lift a pixel above interface white, or above what the scene had there: an 8-bit
        // back buffer clips an additive HUD element over a bright background at white, and so does this.
        float3 was = tBefore.Load(at).xyz; v = min(v, max(was, 1.0));
        if (view == 3) { float3 d = abs(v - was); if (max(d.x, max(d.y, d.z)) < 0.002) v = 0; }   // interface only
    }
    float3 nits = Decode(v) * uiNits;                // BT.709 primaries
    float y = dot(nits, float3(0.2126, 0.7152, 0.0722));
    if (view == 1) nits = Bands(y) * 200.0;
    else if (view == 2) {                            // grey picture; over paper white orange, at the display's peak magenta
        float grey = min(y, paperNits) * 0.5; bool top = max(nits.x, max(nits.y, nits.z)) >= peakNits * 0.98;
        nits = top ? float3(1, 0, 1) * 300.0 : y > paperNits ? float3(1, 0.5, 0) * (100.0 + 200.0 * saturate((y - paperNits) / max(peakNits - paperNits, 1.0))) : grey.xxx;
    }
    else if (view == 4) nits = min(nits, uiNits);   // nothing above white: the 8-bit picture in the HDR signal
    if (mode == 2) return float4(min(nits, peakNits) / 80.0, 1);
    float3 wide = float3(dot(nits, float3(0.6274038959, 0.3292830384, 0.0433130657)), dot(nits, float3(0.0690972894, 0.9195403951, 0.0113623156)), dot(nits, float3(0.0163914389, 0.0880133079, 0.8955952532)));
    wide = lerp(wide, nits, gamut);
    return float4(Pq(min(max(wide, 0.0), peakNits)), 1);
}
)f4hdr";
