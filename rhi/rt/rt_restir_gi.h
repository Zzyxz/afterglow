// ReSTIR GI: the indirect light of rtp::Passes::Gi with reservoirs (check R10; docs\port\rt_restir_gi.md). Shaders:
// rt_restir_gi.hlsl, which shades hits with rt_gi.hlsl's Shade(), and the denoiser of rt_denoise.hlsl unchanged.
// A class of its own beside rtp::Passes: own root signature, descriptor heap and textures, the same Frame as input,
// so that it needs nothing from Passes and Passes nothing from it.
//
//     restir.Init(device, width, height, 16);                 // the size of the game's targets
//     restir.SetMaterialTexture(i, texture);                  // the same ones Passes was given
//     ... each frame, anywhere after the scene is built. It sets its own heap: between Passes::Begin and End only as the
//     last thing before End (f4rhi does that, so that `denoiser` can hand the light to Passes::NrdRadiance) ...
//     restir.Render(list, frame, view);                       // -> Result(): what Passes::GiResult() is
// Render sets a descriptor heap and a compute root signature; the caller sets its own again afterwards. The three game
// textures of Frame must be in NON_PIXEL_SHADER_RESOURCE; the result is left in NON_PIXEL_SHADER_RESOURCE.
//
// Render scale and jitter: the picture may occupy only the top-left corner of the game's targets (Frame::c.size is
// that rectangle, as for Passes) and be drawn with a jittered projection (RestirView). Every read of the game's
// targets is in one shader function (GBuffer() in rt_restir_gi.hlsl). The history is dropped when the rectangle
// changes, on ResetHistory(), and when the camera jumps (RestirSettings::cutDistance, cutCosine).
#pragma once
#include "rt_passes.h"

namespace rtp {

struct RestirSettings {
    // peel-back switches
    bool temporal = true;          // reuse last frame's reservoirs
    bool spatial = true;           // reuse neighbours' reservoirs
    bool validate = true;          // validation turns: the stored sample is traced again (lights that change, doors that close)
    bool visibility = true;        // one ray checks a sample taken from a neighbour (no light through thin walls)
    bool denoise = true;           // off: the reservoirs' light goes to the upsample as it is
    bool jacobian = true, hemisphereCount = true;   // (for comparison: the two corrections that keep corners from going dark or bright)
    bool occludedFallback = true;  // a blocked neighbour sample is replaced by the pixel's own instead of counting as no light
    // sample counts
    UINT maxHistory = 6;           // most samples last frame's reservoir may stand for (the weight of the past)
    UINT spatialCount = 3;         // neighbours tried a pixel (doubled on pixels with under 4 samples of history)
    float spatialRadius = 0;       // their reach in trace pixels; 0: 1.5 % of the trace grid's height (16 at 1920 x 1080)
    UINT rate = 1;                 // 1, 2 or 4: a pixel traces a ray every rate-th frame (staggered over the 8 x 8 thread groups); pixels without history always trace
    UINT validateEvery = 2;        // every n-th of a pixel's traced frames is a validation instead of a new sample (0: never)
    float normalMin = 0.8f;        // least cosine between two pixels' normals for one to reuse the other's sample
    float jacobianMax = 10;        // neighbours whose sample's solid angle changes by more than this factor are skipped
    float validateTol = 0.05f;     // a validated hit may be this share of the distance off (plus twice the ray bias)
    bool pathTrace = false;        // read at Init: a sample is a whole light path (rt_path.hlsli; Constants::pt*)
    bool packed = false;           // shadow rays gathered into one list a group before they are traced (rg_sample_packed): the same picture, faster on AMD's cards
    UINT debug = 0;                // 0, or what Result() shows instead of light: 1 the reservoir's weight W / pi (grey), 2 the sample's age (blue new, red 32 frames), 3 the sample count M (blue 0, red maxHistory), 4 neighbour sample used (green) / blocked (red)
    // the own denoiser (rt_denoise.hlsl on the trace grid); not used when `denoiser` is set
    bool scatter = true;           // grass, twigs, thin things: only a like distance is asked for there (rt_denoise.hlsl "Scatter", p_d bit 7)
    bool calm = true;              // a pixel without history starts from the mean around it (rt_denoise.hlsl p_d bit 5)
    UINT history = 12, atrous = 3; float clampK = 4.0f, sigma = 4.0f;
    // camera cuts: the history is dropped when the camera moves this far in a frame (scene units) or turns past this cosine
    float cutDistance = 1500.0f, cutCosine = 0.3f;
};
struct RestirView {                // how this frame's picture sits in the game's targets
    float jitter[2] = { 0, 0 };        // the projection's jitter in pixels of the rendered rectangle, x right, y down: a point the unjittered matrices of Frame::c put at c was drawn at c + jitter. Zeros: not known / none (the error is then under a pixel)
    float motionScale[2] = { 1, 1 };   // Frame::motion times this = previous minus current position in fractions of the rendered rectangle
    bool motionInTargetUv = false;     // Frame::motion is in fractions of the whole target instead (it is then divided by the rectangle's share)
    bool clipHasJitter = false;        // Frame::c.clipToWorld is the inverse of the matrix the frame was DRAWN with, jitter included (rtp::Constants' convention
                                       // since w3-rtscale, and what f4rhi hands over): Render takes `jitter` out of it. false: it is the unjittered one
};
// What a denoiser in place of the own one is given (the same contract as rtnrd::RadianceArgs::diffuse and its dest).
struct RestirDenoise {
    ID3D12Resource* noisy = nullptr;   // RGBA16F, trace grid: rgb = radiance without the surface's colour, a = distance to the sample (0: sky). NON_PIXEL_SHADER_RESOURCE
    ID3D12Resource* dest = nullptr;    // RGBA16F, trace grid. UNORDERED_ACCESS; rgb is read afterwards
    UINT width = 0, height = 0, ratio = 2;   // the trace grid in use (the textures may be larger); pixel q of it is the game's pixel q * ratio
    bool reset = false;                // no history this frame
};

class RestirGi {
public:
    bool Init(ID3D12Device5* device, UINT width, UINT height, UINT maxMaterialTextures = 16, UINT ratio = 2);   // false: see Error(). ratio: game pixels a trace pixel (2; rt_gi.hlsl's Shade() reads last frame's light at half resolution, so 2 is the only value that gives further bounces)
    const char* Error() const { return error_; }
    void SetMaterialTexture(UINT index, ID3D12Resource* texture, DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN);
    void ResetHistory() { reset_ = true; }
    void SetFrameCounter(UINT n) { frames_ = n; }   // (tests: the same random numbers in two runs)
    RestirSettings settings;
    std::function<void(ID3D12GraphicsCommandList4*, const char*)> mark;   // after each dispatch, with its name (timing)
    // Another denoiser (NRD through rt_nrd.h): called between the reservoir passes and the upsample. It may set its
    // own heap and root signature (this class binds its own again). Return false to let the own denoiser take the frame.
    std::function<bool(ID3D12GraphicsCommandList4*, const RestirDenoise&)> denoiser;

    void Render(ID3D12GraphicsCommandList4* list, const Frame& frame, const RestirView& view = RestirView());

    ID3D12Resource* Result() const { return result_; }     // the game's targets' size (the rendered rectangle of it), R16G16B16A16_FLOAT: rgb = indirect light in the units of the game's ambient, a = 1 (0: sky)
    ID3D12Resource* Half() const { return half_; }         // trace grid, after the denoiser (what Passes::GiHalf() is)
    ID3D12Resource* Raw() const { return raw_.r.Get(); }   // trace grid, before the denoiser: rgb, a = sample distance
    ID3D12Resource* Reservoirs(UINT which) const;          // this frame's reservoir textures (0: position, W; 1: light, M; 2: normal, age) for tests
    UINT TraceWidth() const { return tw_; } UINT TraceHeight() const { return th_; }   // the trace grid in use last Render
    bool WasReset() const { return wasReset_; }            // the last Render ran without history
    UINT64 TextureBytes() const { return bytes_; }

private:
    struct Tex { Microsoft::WRL::ComPtr<ID3D12Resource> r; D3D12_RESOURCE_STATES state; };
    struct Bind { Tex* srv[6] = {}; Tex* res[3] = {}; Tex* uav[4] = {}; ID3D12Resource* extB = nullptr; bool virtualFrame = false; };
    bool MakeTex(Tex& t, UINT w, UINT h, DXGI_FORMAT f);
    void Use(ID3D12GraphicsCommandList4* list, Tex& t, D3D12_RESOURCE_STATES s);
    void Dispatch(ID3D12GraphicsCommandList4* list, int pipeline, const char* name, UINT w, UINT h, const Bind& b, UINT pa, UINT pb, float pc, UINT pd);
    void Restore(ID3D12GraphicsCommandList4* list);

    Microsoft::WRL::ComPtr<ID3D12Device5> device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_[8];
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> cb_, dummy_, blueUpload_, noCache_;   // noCache_: what u8 is bound to when a frame has no radiance cache
    Tex blue_, geo_[2], motion_, res0_[2], res1_[2], res2_[2], raw_, hist_[2], mom_[2], filt_[2], prevGi_, full_;
    unsigned char* cbAt_ = nullptr;
    UINT w_ = 0, h_ = 0, ratio_ = 2, mw_ = 0, mh_ = 0, tw_ = 0, th_ = 0, inc_ = 0, maxTex_ = 0, pass_ = 0, cbSlot_ = 0, cur_ = 0, frames_ = 0;
    UINT64 bytes_ = 0; D3D12_GPU_VIRTUAL_ADDRESS cbReal_ = 0, cbVirtual_ = 0, cbRestir_ = 0;
    bool reset_ = true, wasReset_ = true, blueSent_ = false, havePrev_ = false, ownFailed_ = false, ownGap_ = true;
    float prevRect_[2] = { 0, 0 }, prevJitter_[2] = { 0, 0 }, prevForward_[3] = { 0, 0, 0 };
    Frame frame_;
    ID3D12Resource* result_ = nullptr; ID3D12Resource* half_ = nullptr;
    const char* error_ = "";
};

}
