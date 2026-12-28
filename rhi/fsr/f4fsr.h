// AMD FSR upscaling (F4RHI_UPSCALER=fsr, or auto without DLSS) through the FSR SDK's API. Direct3D 12 only.
// Self-contained: a device, a command list and the frame's inputs (dlss\f4dlss_inputs.h, the same description DLSS gets).
// AMD's libraries (amd_fidelityfx_loader_dx12.dll and amd_fidelityfx_upscaler_dx12.dll, never committed) are loaded at
// run time from the folder of f4rhi.dll; without them, or on a card with no version for it, Available() is false.
// The library offers one or more versions for the card (FSR 4 with its machine-learned model, FSR 3.1, FSR 2); the first
// is AMD's choice for the card. One that cannot be created is passed over for the next.
// With F4FSR_OFF defined (built without the FSR SDK's headers) everything compiles to "not available".
#pragma once
#include "../dlss/f4dlss_inputs.h"

namespace f4fsr {

struct Camera { float nearZ = 0, farZ = 0, fovY = 0; };   // units of the game, radians

class Upscaler {
public:
    typedef void (*LogFn)(const char* line);
    // version: "" for the library's own order, or the start of a version's name ("4", "3.1"): that one first.
    bool Init(ID3D12Device* device, const char* version, LogFn log);
    bool Available() const { return count_ > 0; }
    const char* Why() const { return why_; }
    const char* Version() const { return ctx_ ? name_[at_] : count_ ? name_[0] : ""; }
    bool Fits(const f4dlss::Inputs& in) const { return ctx_ && f4dlss::FeatureKey{ in.renderW, in.renderH, in.outW, in.outH, Flags(in), false } == key_; }
    // Makes the context for these inputs. The graphics card must have finished every list that used the old one.
    bool Create(const f4dlss::Inputs& in);
    // Records the upscale. Inputs in NON_PIXEL | PIXEL_SHADER_RESOURCE, output in UNORDERED_ACCESS; both the same on return.
    // Sets descriptor heaps, a root signature and a pipeline of its own on the list.
    bool Record(ID3D12GraphicsCommandList* list, const f4dlss::Inputs& in, const Camera& camera);
    // The version in use failed while running: the next Create takes the next one. False: there is none left.
    bool NextVersion();
    void Release();                    // the graphics card must be idle
    unsigned long long VramBytes();    // 0: unknown

private:
    enum { kMost = 8 };
    static int Flags(const f4dlss::Inputs& in);
    ID3D12Device* device_ = nullptr; void* ctx_ = nullptr; f4dlss::FeatureKey key_ = {}; LogFn log_ = nullptr; const char* why_ = "not started";
    unsigned long long id_[kMost] = {}; char name_[kMost][48] = {}; int count_ = 0, at_ = 0;
};

// FSR Ray Regeneration: AMD's machine-learned denoiser (F4RHI_RTDENOISE=fsr), here for the indirect light alone. It runs on
// Radeon RX 9000 cards and later: on others Init says so and is false. Needs amd_fidelityfx_denoiser_dx12.dll beside the loader.
// NOT YET SEEN RUNNING: the card this was written on is an RX 7900 XTX. What it is given is tested (rt_test, RegenTests).
struct RegenFrame {                   // textures as rtp::GiJob has them (rt\rt_regen.hlsl); distances in the game's units
    ID3D12Resource *depth = nullptr, *motion = nullptr, *normal = nullptr, *albedo = nullptr, *noisy = nullptr, *out = nullptr;
    unsigned width = 0, height = 0, maxWidth = 0, maxHeight = 0, frame = 0; bool reset = false;
    float view[16] = {}, projection[16] = {};   // row-major, column vectors, no jitter (rtnrd::Denoiser::Decompose's)
    float jitter[2] = {};             // in pixels of width x height: a point at unjittered position p was drawn at p + jitter
    float cameraDelta[3] = {};        // last frame's camera minus this frame's, scene space
    float farthest = 400000.0f;       // view depth beyond which nothing is denoised
};
class Regeneration {
public:
    typedef void (*LogFn)(const char* line);
    bool Init(ID3D12Device* device, LogFn log);
    bool Available() const { return count_ > 0; }
    const char* Why() const { return why_; }
    const char* Version() const { return name_; }
    bool Fits(unsigned maxWidth, unsigned maxHeight) const { return ctx_ && maxWidth == w_ && maxHeight == h_; }
    bool Create(unsigned maxWidth, unsigned maxHeight);   // the graphics card must have finished with the old one
    // Inputs in NON_PIXEL_SHADER_RESOURCE, out in UNORDERED_ACCESS, both the same on return. Sets heaps, root signature, pipeline.
    bool Record(ID3D12GraphicsCommandList* list, const RegenFrame& f);
    void Release();
private:
    ID3D12Device* device_ = nullptr; void* ctx_ = nullptr; LogFn log_ = nullptr; const char* why_ = "not started"; char name_[48] = {}; int count_ = 0; unsigned w_ = 0, h_ = 0;
};

}
