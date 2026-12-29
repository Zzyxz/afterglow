// One description of what a frame hands NVIDIA's upscalers, read by both features: DLSS Super Resolution
// (nvngx_dlss.dll) uses the first block, DLSS Ray Reconstruction (nvngx_dlssd.dll, F4RHI_DLSS_RR) all of it.
// Header only; needs the NGX SDK headers on the include path (the DLSS SDK's include folder). docs\port\CHANGES.md 3.10; dev notes dlss_rr.md.
//
// The point of keeping this in one place: creation flags, motion-vector scale, sub-rectangles and jitter are facts about
// the game's frame, not about a feature. A mistake in them (motion vectors described at the wrong resolution, a jitter
// sequence too short for the scale) shows in both features, so both must be filled from the same Inputs.
#pragma once
#include <d3d11.h>
#include <d3d12.h>
#ifdef F4DLSS_OFF   // built without the DLSS SDK (rhi\build.ps1 found none, or -NoDlss)
#ifndef F4RR_OFF
#define F4RR_OFF    // Ray Reconstruction is part of that SDK
#endif
#include "ngx_off.h"
#else
#include <nvsdk_ngx.h>
#include <nvsdk_ngx_helpers.h>
#endif
#ifndef F4RR_OFF
#include <nvsdk_ngx_helpers_dlssd_d3d.h>
#endif

namespace f4dlss {

struct Inputs {
    // ---- both features ----
    ID3D12Resource* color = nullptr;     // the jittered picture at render size. RR: with the undenoised ray-traced light in it
    ID3D12Resource* depth = nullptr;     // the depth the motion vectors were made with
    ID3D12Resource* motion = nullptr;    // two channels; value * mvScale = pixels of the render size, from this frame's position to last frame's
    ID3D12Resource* output = nullptr;    // output size, writable (unordered access)
    UINT renderW = 0, renderH = 0;       // the rectangle of the inputs that was rendered (its top-left corner is `base` in each texture)
    UINT outW = 0, outH = 0;
    UINT baseX = 0, baseY = 0;           // the rendered rectangle's corner in colour, depth, motion and the guides (0, 0 under the game's dynamic resolution)
    float jitterX = 0, jitterY = 0;      // this frame's sub-pixel offset in render pixels (-0.5..0.5): where the pixel centre's sample was taken, relative to the centre
    float mvScaleX = 1, mvScaleY = 1;
    bool reset = false;                  // a cut: no history
    bool hdr = false;                    // colour is linear and unbounded (before tone mapping); false: 0..1, display-referred
    bool rrLinearize = false;            // Ray Reconstruction only, with hdr false: f4rr undoes a display transform around the model (it needs linear light; measured in rr_test)
    float rrFirefly = 0;                 // with rrLinearize: above 0, a pixel of the model's input brighter than this many times the brightest of its eight neighbours is brought down to that (not on the sky)
    float rrHue = 0;                     // 0 to 1: how far; with rrLinearize: the round trip scales a pixel's three channels by one factor (from its luminance) instead of each by its own (F4RHI_DLSS_RR_HUE)
    float rrKnee = -1;                   // with rrLinearize: 0..1, how far the round trip expands values near white (linear = c / (1 - knee c)); below 0: the old curve (knee 1)
    float dither = 0;                    // with rrLinearize: the step of the picture that is shown (1 / 255; 0 with HDR output); fine noise of that size goes on before the rounding. Below 0: none at all (F4RHI_DITHER=0)
    float rrHeadroom = 1;                // with rrLinearize: the signal level (1 = paper white) the round trip keeps; 1: clips at 0.996 (SDR). HDR output: (peak / paper white)^(1 / 2.2)
    bool mvJittered = false;             // motion vectors contain the jitter (the game's do not)
    bool mvAtOutputSize = false;         // motion vectors are at output size (the game's are at render size)
    bool depthInverted = false;          // 1 near, 0 far (the game's is not)
    bool autoExposure = false;           // Super Resolution only; Ray Reconstruction ignores exposure
    float frameMs = 0;                   // 0: unknown
    // ---- Ray Reconstruction only: guides at render size, none of them an sRGB format ----
    ID3D12Resource* diffuseAlbedo = nullptr;     // linear; sky 0.5
    ID3D12Resource* specularAlbedo = nullptr;    // linear; the lobe's reflectance toward the viewer (EnvBRDFApprox2); sky 0
    ID3D12Resource* normalRoughness = nullptr;   // xyz unit normal (world space unless specular motion vectors are given), w linear roughness; sky 0
    ID3D12Resource* roughness = nullptr;         // set instead of packing it into normalRoughness.w
    bool depthIsLinear = false;                  // depth holds view-space distance, not the projection's z
    ID3D12Resource* specularMotion = nullptr;    // optional: motion of what is seen in reflections
    ID3D12Resource* specularHitDistance = nullptr;   // optional, with the two matrices: world-space length of the reflection ray; sky 65504
    const float* worldToView = nullptr;          // 16 floats, row major, row vectors (v' = v * M), as NGX wants them
    const float* viewToClip = nullptr;
    ID3D12Resource* colorBeforeTransparency = nullptr;   // optional (presets E, F): the noisy colour before particles and glass
};

#ifndef F4DLSS_OFF
inline NVSDK_NGX_PerfQuality_Value Quality(UINT renderH, UINT outH)
{
    const float ratio = outH ? (float)renderH / (float)outH : 1.0f;
    return ratio > 0.99f ? NVSDK_NGX_PerfQuality_Value_DLAA : ratio > 0.62f ? NVSDK_NGX_PerfQuality_Value_MaxQuality :
           ratio > 0.54f ? NVSDK_NGX_PerfQuality_Value_Balanced : ratio > 0.40f ? NVSDK_NGX_PerfQuality_Value_MaxPerf : NVSDK_NGX_PerfQuality_Value_UltraPerformance;
}
// The creation flags both features share. MVLowRes is the one the first integration left out: without it NGX reads the
// motion vectors as if they were at output size, which is only true when nothing is upscaled.
inline int CreateFlags(const Inputs& in, bool rayReconstruction)
{
    return (in.hdr || (rayReconstruction && in.rrLinearize) ? NVSDK_NGX_DLSS_Feature_Flags_IsHDR : 0) | (in.mvAtOutputSize ? 0 : NVSDK_NGX_DLSS_Feature_Flags_MVLowRes) |
           (in.mvJittered ? NVSDK_NGX_DLSS_Feature_Flags_MVJittered : 0) | (in.depthInverted ? NVSDK_NGX_DLSS_Feature_Flags_DepthInverted : 0) |
           (in.autoExposure && !rayReconstruction ? NVSDK_NGX_DLSS_Feature_Flags_AutoExposure : 0);
}
#else
inline int CreateFlags(const Inputs&, bool) { return 0; }   // NGX flags: no feature is ever made in this build
#endif
// What makes a created feature unusable for a frame: sizes or flags changed.
struct FeatureKey { UINT renderW, renderH, outW, outH; int flags; bool rr;
    bool operator==(const FeatureKey& o) const { return renderW == o.renderW && renderH == o.renderH && outW == o.outW && outH == o.outH && flags == o.flags && rr == o.rr; } };
inline FeatureKey KeyOf(const Inputs& in, bool rr) { return { in.renderW, in.renderH, in.outW, in.outH, CreateFlags(in, rr), rr }; }

#ifndef F4DLSS_OFF
inline NVSDK_NGX_DLSS_Create_Params SrCreate(const Inputs& in)
{
    NVSDK_NGX_DLSS_Create_Params c = {}; c.Feature.InWidth = in.renderW; c.Feature.InHeight = in.renderH; c.Feature.InTargetWidth = in.outW; c.Feature.InTargetHeight = in.outH;
    c.Feature.InPerfQualityValue = Quality(in.renderH, in.outH); c.InFeatureCreateFlags = CreateFlags(in, false);
    return c;
}
inline NVSDK_NGX_D3D12_DLSS_Eval_Params SrEval(const Inputs& in)
{
    NVSDK_NGX_D3D12_DLSS_Eval_Params e = {}; e.Feature.pInColor = in.color; e.Feature.pInOutput = in.output; e.pInDepth = in.depth; e.pInMotionVectors = in.motion;
    e.InJitterOffsetX = in.jitterX; e.InJitterOffsetY = in.jitterY; e.InRenderSubrectDimensions.Width = in.renderW; e.InRenderSubrectDimensions.Height = in.renderH;
    e.InColorSubrectBase.X = e.InDepthSubrectBase.X = e.InMVSubrectBase.X = in.baseX; e.InColorSubrectBase.Y = e.InDepthSubrectBase.Y = e.InMVSubrectBase.Y = in.baseY;
    e.InReset = in.reset ? 1 : 0; e.InMVScaleX = in.mvScaleX; e.InMVScaleY = in.mvScaleY; e.InFrameTimeDeltaInMsec = in.frameMs;
    return e;
}
#endif
#ifndef F4RR_OFF
inline NVSDK_NGX_DLSSD_Create_Params RrCreate(const Inputs& in)
{
    NVSDK_NGX_DLSSD_Create_Params c = {}; c.InDenoiseMode = NVSDK_NGX_DLSS_Denoise_Mode_DLUnified;
    c.InRoughnessMode = in.roughness ? NVSDK_NGX_DLSS_Roughness_Mode_Unpacked : NVSDK_NGX_DLSS_Roughness_Mode_Packed;
    c.InUseHWDepth = in.depthIsLinear ? NVSDK_NGX_DLSS_Depth_Type_Linear : NVSDK_NGX_DLSS_Depth_Type_HW;
    c.InWidth = in.renderW; c.InHeight = in.renderH; c.InTargetWidth = in.outW; c.InTargetHeight = in.outH;
    c.InPerfQualityValue = Quality(in.renderH, in.outH); c.InFeatureCreateFlags = CreateFlags(in, true);
    return c;
}
inline NVSDK_NGX_D3D12_DLSSD_Eval_Params RrEval(const Inputs& in)
{
    NVSDK_NGX_D3D12_DLSSD_Eval_Params e = {};
    e.pInColor = in.color; e.pInOutput = in.output; e.pInDepth = in.depth; e.pInMotionVectors = in.motion;
    e.pInDiffuseAlbedo = in.diffuseAlbedo; e.pInSpecularAlbedo = in.specularAlbedo; e.pInNormals = in.normalRoughness; e.pInRoughness = in.roughness ? in.roughness : in.normalRoughness;
    e.InJitterOffsetX = in.jitterX; e.InJitterOffsetY = in.jitterY; e.InRenderSubrectDimensions.Width = in.renderW; e.InRenderSubrectDimensions.Height = in.renderH;
    e.InColorSubrectBase.X = e.InDepthSubrectBase.X = e.InMVSubrectBase.X = e.InDiffuseAlbedoSubrectBase.X = e.InSpecularAlbedoSubrectBase.X = e.InNormalsSubrectBase.X = e.InRoughnessSubrectBase.X = in.baseX;
    e.InColorSubrectBase.Y = e.InDepthSubrectBase.Y = e.InMVSubrectBase.Y = e.InDiffuseAlbedoSubrectBase.Y = e.InSpecularAlbedoSubrectBase.Y = e.InNormalsSubrectBase.Y = e.InRoughnessSubrectBase.Y = in.baseY;
    e.InReset = in.reset ? 1 : 0; e.InMVScaleX = in.mvScaleX; e.InMVScaleY = in.mvScaleY; e.InFrameTimeDeltaInMsec = in.frameMs;
    e.pInMotionVectorsReflections = in.specularMotion; e.pInSpecularHitDistance = in.specularHitDistance;
    e.InSpecularHitDistanceSubrectBase.X = in.baseX; e.InSpecularHitDistanceSubrectBase.Y = in.baseY;
    e.pInWorldToViewMatrix = const_cast<float*>(in.worldToView); e.pInViewToClipMatrix = const_cast<float*>(in.viewToClip);
    e.pInColorBeforeTransparency = in.colorBeforeTransparency; e.InColorBeforeTransparencySubrectBase.X = in.baseX; e.InColorBeforeTransparencySubrectBase.Y = in.baseY;
    return e;
}
#endif

// ---- jitter ----------------------------------------------------------------------------------------------------------
// Halton(2, 3), centred: sample `index` (from 0) as an offset in render pixels, each axis in -0.5..0.5.
inline void Halton23(UINT index, float* x, float* y)
{
    auto h = [](UINT i, UINT b) { float f = 1, r = 0; for (++i; i; i /= b) { f /= (float)b; r += f * (float)(i % b); } return r; };
    *x = h(index, 2) - 0.5f; *y = h(index, 3) - 0.5f;
}
// How long the sequence should be before it repeats: 8 x (output / render)^2 for Super Resolution (DLSS programming
// guide 3.7: 8 at native, 18 at quality, 32 at performance), and never fewer than 32 for Ray Reconstruction (RR guide
// 3.6). The game's own sequence has 8, which is right only when nothing is upscaled.
inline UINT JitterPhases(UINT renderW, UINT outW, bool rayReconstruction)
{
    const float s = renderW ? (float)outW / (float)renderW : 1.0f; UINT n = (UINT)(8.0f * s * s + 0.5f);
    if (n < 8) n = 8; if (rayReconstruction && n < 32) n = 32; return n;
}

}
