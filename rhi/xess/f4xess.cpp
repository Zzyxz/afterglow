// See f4xess.h.
#include "f4xess.h"
#include "../where.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

namespace f4xess {

#ifdef F4XESS_OFF
bool Upscaler::Init(ID3D12Device*, LogFn) { strcpy_s(why_, "this build was made without the XeSS SDK"); return false; }
int Upscaler::Flags(const f4dlss::Inputs&) { return 0; }
bool Upscaler::Create(const f4dlss::Inputs&) { return false; }
bool Upscaler::Record(ID3D12GraphicsCommandList*, const f4dlss::Inputs&) { return false; }
void Upscaler::Release() {}
}
#else
}
#include <xess/xess_d3d12.h>
#include "xess_convert_cs.h"
using Microsoft::WRL::ComPtr;

namespace f4xess {

#define XESS_FUNCTIONS(X) X(xessGetVersion) X(xessD3D12CreateContext) X(xessDestroyContext) X(xessD3D12Init) X(xessD3D12Execute) X(xessSetVelocityScale) X(xessForceLegacyScaleFactors) X(xessGetProperties) X(xessIsOptimalDriver) X(xessSetLoggingCallback)
static struct {
#define X(f) decltype(&::f) f;
    XESS_FUNCTIONS(X)
#undef X
} api;
static Upscaler::LogFn g_log;
static void Message(const char* text, xess_logging_level_t)
{
    static int said = 0; if (said++ >= 40 || !g_log) return; char line[400]; snprintf(line, sizeof line, "XeSS: %s", text ? text : ""); g_log(line);
}
static bool Check() { char e[4]; return GetEnvironmentVariableA("F4RHI_XESS_CHECK", e, sizeof e) && e[0] == '1'; }   // Intel's own messages at every level, into the log

static bool Load(char (&why)[200])
{
    if (api.xessD3D12Execute) return true;
    wchar_t path[MAX_PATH]; HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&Load), &self);
    DWORD n = F4WhereW(self, path, MAX_PATH); while (n && path[n - 1] != L'\\') --n; path[n] = 0;
    if (n + 16 >= MAX_PATH) { strcpy_s(why, "the folder's path is too long"); return false; }
    wcscat_s(path, L"libxess.dll");   // a full path: never one from elsewhere on the search path
    const HMODULE m = LoadLibraryW(path);
    if (!m) { const DWORD e = GetLastError(); snprintf(why, sizeof why, e == ERROR_MOD_NOT_FOUND ? "libxess.dll is not in Afterglow's folder, or Microsoft's Visual C++ runtime is missing (error %lu)" : "libxess.dll does not load (error %lu)", e); return false; }
    bool all = true;
#define X(f) api.f = reinterpret_cast<decltype(api.f)>(GetProcAddress(m, #f)); all = all && api.f;
    XESS_FUNCTIONS(X)
#undef X
    if (!all) { api.xessD3D12Execute = nullptr; strcpy_s(why, "libxess.dll lacks an entry point (another version of it?)"); return false; }
    return true;
}

bool Upscaler::Init(ID3D12Device* device, LogFn log)
{
    log_ = g_log = log; device_ = device; ready_ = false;
    if (!device) { strcpy_s(why_, "no Direct3D 12 device"); return false; }
    if (!Load(why_)) return false;
    xess_version_t v = {}; api.xessGetVersion(&v); snprintf(version_, sizeof version_, "%u.%u.%u", v.major, v.minor, v.patch);
    if (!pso_) {
        D3D12_DESCRIPTOR_RANGE r[2] = {}; r[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; r[0].NumDescriptors = 1; r[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV; r[1].NumDescriptors = 1; r[1].OffsetInDescriptorsFromTableStart = 1;
        D3D12_ROOT_PARAMETER p[2] = {}; p[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS; p[0].Constants.Num32BitValues = 4;
        p[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; p[1].DescriptorTable.NumDescriptorRanges = 2; p[1].DescriptorTable.pDescriptorRanges = r;
        D3D12_ROOT_SIGNATURE_DESC d = {}; d.NumParameters = 2; d.pParameters = p; ComPtr<ID3DBlob> blob, err; HRESULT hr;
        D3D12_COMPUTE_PIPELINE_STATE_DESC c = {}; c.CS.pShaderBytecode = kXessConvertCs; c.CS.BytecodeLength = sizeof kXessConvertCs;
        D3D12_DESCRIPTOR_HEAP_DESC h = {}; h.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV; h.NumDescriptors = kSets * 2; h.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(hr = D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, &err)) || FAILED(hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_))) ||
            (c.pRootSignature = root_.Get(), FAILED(hr = device->CreateDescriptorHeap(&h, IID_PPV_ARGS(&heap_)))) || FAILED(hr = device->CreateComputePipelineState(&c, IID_PPV_ARGS(&pso_)))) {
            pso_.Reset(); snprintf(why_, sizeof why_, "the colour pass cannot be made, 0x%08lx", hr); return false; }
        inc_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }
    ready_ = true; why_[0] = 0; return true;
}

bool Upscaler::Texture(ComPtr<ID3D12Resource>& t, UINT w, UINT h)
{
    if (t) { const D3D12_RESOURCE_DESC have = t->GetDesc(); if (have.Width == w && have.Height == h) return true; }
    D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = w; d.Height = h; d.DepthOrArraySize = 1; d.MipLevels = 1; d.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; d.SampleDesc.Count = 1; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    t.Reset(); const HRESULT hr = device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&t));
    if (FAILED(hr)) { snprintf(why_, sizeof why_, "a %ux%u texture cannot be made, 0x%08lx", w, h, hr); return false; }
    return true;
}

int Upscaler::Flags(const f4dlss::Inputs& in)
{
    return (in.mvAtOutputSize ? XESS_INIT_FLAG_HIGH_RES_MV : 0) | (in.depthInverted ? XESS_INIT_FLAG_INVERTED_DEPTH : 0) | (in.mvJittered ? XESS_INIT_FLAG_JITTERED_MV : 0) | (in.autoExposure ? XESS_INIT_FLAG_ENABLE_AUTOEXPOSURE : 0);
}

void Upscaler::Release()
{
    if (context_) api.xessDestroyContext(static_cast<xess_context_handle_t>(context_));
    context_ = nullptr; vram_ = 0; colour_.Reset(); output_.Reset();
}

bool Upscaler::Create(const f4dlss::Inputs& in)
{
    if (!ready_) return false;
    Release(); if (!Texture(colour_, in.renderW, in.renderH) || !Texture(output_, in.outW, in.outH)) return false;
    xess_context_handle_t c = nullptr; int code = (int)api.xessD3D12CreateContext(device_.Get(), &c);
    if (code >= 0 && c) {
        context_ = c; api.xessSetLoggingCallback(c, Check() ? XESS_LOGGING_LEVEL_DEBUG : XESS_LOGGING_LEVEL_ERROR, Message);
        if (api.xessIsOptimalDriver(c) == XESS_RESULT_WARNING_OLD_DRIVER && log_) log_("XeSS: the graphics driver is older than Intel recommends");
        api.xessForceLegacyScaleFactors(c, true);   // quality, balanced and performance at 1.5, 1.7 and 2 a side, as with DLSS and FSR; Intel's newer names mean 1.7, 2 and 2.3
        const float r = in.renderH ? (float)in.outH / (float)in.renderH : 1.0f;
        xess_d3d12_init_params_t p = {}; p.outputResolution = { in.outW, in.outH }; p.initFlags = (uint32_t)Flags(in);
        p.qualitySetting = r < 1.1f ? XESS_QUALITY_SETTING_AA : r < 1.6f ? XESS_QUALITY_SETTING_QUALITY : r < 1.85f ? XESS_QUALITY_SETTING_BALANCED : XESS_QUALITY_SETTING_PERFORMANCE;
        code = (int)api.xessD3D12Init(c, &p);
        if (code >= 0) { xess_properties_t need = {}; if (api.xessGetProperties(c, &p.outputResolution, &need) >= 0) vram_ = need.tempBufferHeapSize + need.tempTextureHeapSize; }
    } else if (code >= 0) code = XESS_RESULT_ERROR_UNKNOWN;
    if (code < 0) {
        Release(); snprintf(why_, sizeof why_, "%s (code %d)", code == XESS_RESULT_ERROR_UNSUPPORTED_DEVICE ? "this card cannot run it: it needs shader model 6.4" : code == XESS_RESULT_ERROR_UNSUPPORTED_DRIVER ? "it needs a newer graphics driver" :
            code == XESS_RESULT_ERROR_DEVICE_OUT_OF_MEMORY ? "not enough video memory" : "it could not be set up", code); return false; }
    key_ = { in.renderW, in.renderH, in.outW, in.outH, Flags(in), false }; why_[0] = 0; return true;
}

static DXGI_FORMAT ReadFormat(DXGI_FORMAT f)
{
    switch (f) {
    case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
    default: return f;
    }
}
static void Barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b)
{
    D3D12_RESOURCE_BARRIER x = {}; x.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; x.Transition.pResource = r; x.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES; x.Transition.StateBefore = a; x.Transition.StateAfter = b; list->ResourceBarrier(1, &x);
}
void Upscaler::Convert(ID3D12GraphicsCommandList* list, ID3D12Resource* from, ID3D12Resource* to, UINT w, UINT h, UINT flags)
{
    set_ = (set_ + 1) % kSets;   // two a frame: far more than the frames that can be in flight
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = heap_->GetCPUDescriptorHandleForHeapStart(); cpu.ptr += (SIZE_T)set_ * 2 * inc_; D3D12_GPU_DESCRIPTOR_HANDLE gpu = heap_->GetGPUDescriptorHandleForHeapStart(); gpu.ptr += (UINT64)set_ * 2 * inc_;
    D3D12_SHADER_RESOURCE_VIEW_DESC s = {}; s.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; s.Texture2D.MipLevels = 1; s.Format = ReadFormat(from->GetDesc().Format);
    device_->CreateShaderResourceView(from, &s, cpu); cpu.ptr += inc_;
    D3D12_UNORDERED_ACCESS_VIEW_DESC u = {}; u.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D; u.Format = ReadFormat(to->GetDesc().Format); device_->CreateUnorderedAccessView(to, nullptr, &u, cpu);
    ID3D12DescriptorHeap* heaps[] = { heap_.Get() }; list->SetDescriptorHeaps(1, heaps); list->SetComputeRootSignature(root_.Get()); list->SetPipelineState(pso_.Get());
    const UINT c[4] = { w, h, flags, 0 }; list->SetComputeRoot32BitConstants(0, 4, c, 0); list->SetComputeRootDescriptorTable(1, gpu); list->Dispatch((w + 7) / 8, (h + 7) / 8, 1);
}

bool Upscaler::Record(ID3D12GraphicsCommandList* list, const f4dlss::Inputs& in)
{
    if (!context_ || !in.color || !in.depth || !in.motion || !in.output) return false;
    const D3D12_RESOURCE_STATES read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS; const UINT linear = in.hdr ? 2u : 0u;
    Barrier(list, colour_.Get(), read, write); Convert(list, in.color, colour_.Get(), in.renderW, in.renderH, linear);
    Barrier(list, colour_.Get(), write, read); Barrier(list, output_.Get(), read, write);
    const xess_context_handle_t c = static_cast<xess_context_handle_t>(context_); api.xessSetVelocityScale(c, in.mvScaleX, in.mvScaleY);
    xess_d3d12_execute_params_t p = {}; p.pColorTexture = colour_.Get(); p.pDepthTexture = in.depth; p.pVelocityTexture = in.motion; p.pOutputTexture = output_.Get();
    p.jitterOffsetX = in.jitterX; p.jitterOffsetY = in.jitterY; p.exposureScale = 1; p.resetHistory = in.reset; p.inputWidth = in.renderW; p.inputHeight = in.renderH;
    const int code = (int)api.xessD3D12Execute(c, list, &p);
    Barrier(list, output_.Get(), write, read);
    if (code < 0) { snprintf(why_, sizeof why_, "execute -> %d", code); return false; }
    Convert(list, output_.Get(), in.output, in.outW, in.outH, 1u | linear);
    return true;
}

}
#endif   // F4XESS_OFF
