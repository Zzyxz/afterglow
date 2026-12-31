// Intel XeSS Super Resolution (F4RHI_UPSCALER=xess, or auto on an Intel card) through the XeSS SDK's interface. Direct3D 12 only.
// Self-contained: a device, a command list and the frame's inputs (dlss\f4dlss_inputs.h, the same description DLSS and FSR get).
// Intel's libxess.dll (never committed) is loaded at run time from Afterglow's own folder; without it, or on a card without
// shader model 6.4, Init() is false. Intel cards run it on their own path, other cards on a general one.
// After Fallout4-RT's rhi\upscale\f4up.cpp (theSchizz92, CC0). With F4XESS_OFF (built without the SDK's headers) everything is "not available".
#pragma once
#include "../dlss/f4dlss_inputs.h"
#include <wrl/client.h>

namespace f4xess {

class Upscaler {
public:
    typedef void (*LogFn)(const char* line);
    bool Init(ID3D12Device* device, LogFn log);              // loads Intel's library and asks whether it runs on this card; false: Why()
    const char* Why() const { return why_; }
    const char* Version() const { return version_; }
    bool Fits(const f4dlss::Inputs& in) const { return context_ && f4dlss::FeatureKey{ in.renderW, in.renderH, in.outW, in.outH, Flags(in), false } == key_; }
    bool Create(const f4dlss::Inputs& in);                   // the graphics card must have finished every list that used the old one
    // Records the upscale. Inputs readable (compute), output in UNORDERED_ACCESS; both the same on return. Sets descriptor heaps, a root signature and a pipeline of its own.
    bool Record(ID3D12GraphicsCommandList* list, const f4dlss::Inputs& in);
    void Release();                                          // the graphics card must be idle
    unsigned long long VramBytes() const { return vram_; }   // the working memory Intel's library names

private:
    static int Flags(const f4dlss::Inputs& in);
    bool Texture(Microsoft::WRL::ComPtr<ID3D12Resource>& t, UINT w, UINT h);
    void Convert(ID3D12GraphicsCommandList* list, ID3D12Resource* from, ID3D12Resource* to, UINT w, UINT h, UINT flags);
    Microsoft::WRL::ComPtr<ID3D12Device> device_; Microsoft::WRL::ComPtr<ID3D12RootSignature> root_; Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_; Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> colour_, output_;   // linear light, at the render size and at the output size
    enum { kSets = 64 }; UINT inc_ = 0, set_ = 0; bool ready_ = false; void* context_ = nullptr; f4dlss::FeatureKey key_ = {}; unsigned long long vram_ = 0; LogFn log_ = nullptr;
    char why_[200] = "not started", version_[32] = "";
};

}
