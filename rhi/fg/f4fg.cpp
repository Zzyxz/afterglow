// Frame generation on NGX DLSS-FG, Direct3D 12. Interface and reasoning: f4fg.h, docs\port\frame_generation.md.
//
// Threads: the host's rendering thread calls Present (records one list: the NGX evaluates, or a plain copy when no
// frame is generated). The presenting thread owns IDXGISwapChain::Present: per job it copies each picture into the
// current back buffer and presents it, generated pictures first, then the rendered one, spaced over the host's frame
// interval. What makes the in-between picture is NGX (GeForce RTX) or, where there is no NGX, FSR frame generation
// (any card; the kit's own swap chain is not used, the presenting thread below stays the only caller of Present).
// Two sets of output textures alternate, and the host is held back while two jobs are unfinished, so a set
// is never written while it is still being shown.
#include "f4fg.h"
#if !defined(F4FSR_OFF) && defined(__has_include)
#if __has_include(<ffx_framegeneration.h>)
#define F4FG_FSR 1
#endif
#endif
#if defined(F4DLSS_OFF) && !defined(F4FG_FSR)   // built with neither SDK: frame generation reports itself unavailable, and a host that calls Init first never gets further
#include <cstring>
namespace f4fg {
int Init(const InitDesc& desc) { if (desc.log) desc.log("fg: this build has no frame generation (made without the DLSS SDK and without the frame generation part of the FSR SDK)"); return 0; }
void Shutdown() {}
void SetMultiplier(int) {}
void SetPresentCeiling(double, double) {}
void Held(double) {}
int Chosen() { return 1; }
void SetSlack(double) {}
void SetDisplayRate(double, double) {}
void CaptureTo(const char*, char* text, size_t size) { if (size) *text = 0; }
HRESULT Present(const Frame&, UINT) { return E_NOTIMPL; }
double FrameStart(bool) { return 0; }
void Flush() {}
void BeforeResize() {}
bool Resize(UINT, UINT, UINT, UINT) { return false; }
void GetStats(Stats* out) { if (out) memset(out, 0, sizeof *out); }
unsigned PresentTimes(double*, unsigned char*, unsigned) { return 0; }
void DebugLast(ID3D12Resource** generated, ID3D12Resource** rendered) { if (generated) *generated = nullptr; if (rendered) *rendered = nullptr; }
}   // namespace f4fg
#else
#include <windows.h>
#include <wrl/client.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>
#include "../submit_thread.h"
#include "../where.h"
#ifndef F4DLSS_OFF
#include "nvsdk_ngx.h"
#include "nvsdk_ngx_helpers_dlssg_d3d.h"
#endif
#ifdef F4FG_FSR
#include <ffx_api.h>
#include <dx12/ffx_api_dx12.h>
#include <ffx_framegeneration.h>
#if __has_include("fg_hud_cs.h")
#include "fg_hud_cs.h"   // rhi\dlss\fg_hud.hlsl, by build.ps1
#define F4FG_HUD 1
#endif
#endif

using Microsoft::WRL::ComPtr;

namespace f4fg {
namespace {

const int kMaxGenerated = 5;   // 6x is the largest multiplier the SDK names (310.6.0)
const int kSets = 2;
const D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;   // what the guide asks of every input
const D3D12_RESOURCE_STATES kWrite = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;           // and of every output

struct Job { int set; UINT64 fence; int generated; double interval; UINT sync; unsigned long long tag; double handed; double submitted; };

struct Ring {   // command allocators picked by fence value, so a reset never waits for the card unless all are in flight
    ID3D12Fence* own = nullptr;   // the presenting thread's, on a queue of its own; null: State::fence
    ComPtr<ID3D12CommandAllocator> a[4]; UINT64 fence[4] = {}; int made = 0, now = -1;
};

struct State {
    InitDesc d; bool up = false, ownNgx = false;
    ComPtr<ID3D12Device> device; ComPtr<ID3D12CommandQueue> queue; ComPtr<IDXGISwapChain3> swap;
    bool fsr = false;   // FSR makes the pictures, not NGX
#ifndef F4DLSS_OFF
    NVSDK_NGX_Parameter* caps = nullptr; NVSDK_NGX_Parameter* params = nullptr; NVSDK_NGX_Handle* feature = nullptr;
#endif
#ifdef F4FG_FSR
    ffxContext ffx = nullptr; UINT64 ffxFrame = 0; ComPtr<ID3D12RootSignature> hudRoot; ComPtr<ID3D12PipelineState> hudPso; ComPtr<ID3D12DescriptorHeap> hudHeap;
    struct { PfnFfxCreateContext create; PfnFfxDestroyContext destroy; PfnFfxConfigure configure; PfnFfxQuery query; PfnFfxDispatch dispatch; } api = {};
#endif
    int maxMultiplier = 0; std::atomic<int> multiplier{ 1 }; std::atomic<double> ceiling{ 0 }, slack{ 0.5 }, fill{ 0 }; int chosen = 1, steady = 0; double whole = 0, upAt = 0, downAt = -100, stay = 10;
    UINT renderW = 0, renderH = 0;
    ComPtr<ID3D12Resource> interp[kSets][kMaxGenerated], real[kSets]; std::vector<ComPtr<ID3D12Resource>> buffers;
    ComPtr<ID3D12CommandQueue> presentQueue; ComPtr<ID3D12Fence> presentFence; std::atomic<UINT64> presentValue{ 0 };   // InitDesc::presentQueue; the last value signalled there
    ComPtr<ID3D12Fence> fence; UINT64 fenceValue = 0; std::mutex submitLock;   // Execute + Signal as one step, from either thread
    Ring hostRing, presentRing; ComPtr<ID3D12GraphicsCommandList> hostList, presentList;
    // host thread
    unsigned long long hostFrames = 0; double lastHostTime = 0, interval = 0, lastHeld = 0, heldSum = 0, heldMs = 0; bool needReset = true; UINT64 lastEval = 0;
    double evalMsSum = 0, evalMs = 0; int evalMsCount = 0;
    // presenting thread
    std::thread thread; std::mutex lock; std::condition_variable wake, done; std::deque<Job> jobs; int unfinished = 0; bool quit = false;
    double lastPresentTime = 0; bool trim = false; int lastGenerated = 0; std::atomic<HRESULT> presentResult{ S_OK };
    std::atomic<unsigned long long> presents{ 0 }, generated{ 0 }, evaluateFailed{ 0 }, presentFailed{ 0 };
    std::atomic<double> display{ 0 }; double blockTest = 0, blockSum = 0, blockMost = 0, fenceSum = 0; int blockCount = 0, fenceCount = 0; std::mutex blockLock;   // SetDisplayRate; what the log tells
    double watchBlock = 0, watchFrom = 0, retryAt = 0, retryGap = 10, resumedAt = 0, stuckAfter = 0; int stuckCount = 0; bool freeLies = false, stuckGenerated = false; int watchCount = 0; std::atomic<bool> throttled{ false };   // the presenting thread's: is somebody outside holding the pictures up?
    std::mutex timesLock; std::vector<double> times; std::vector<unsigned char> timesGenerated; int lastSet = 0;
    HANDLE timer = nullptr, hostTimer = nullptr;
    std::atomic<double> gpuBusy{ 0 }, softHeld{ 0 }; std::atomic<UINT64> lastJobFence{ 0 }, prevJobFence{ 0 }; std::atomic<double> lastDone{ 0 }; double startWaitSum = 0, startWaitMs = 0;
    std::mutex delayLock; double shownSum = 0, firstSum = 0, readySum = 0, shownMs = 0, firstMs = 0, readyMs = 0; int delayCount = 0; unsigned long long presentId = 0;
};
// On the heap and never destroyed: at process exit the presenting thread is gone without having been joined, and the
// destructor of a joinable std::thread (run with the module's static objects) ends the process through std::terminate.
State& s = *new State;

void Log(const char* format, ...)
{
    if (!s.d.log) return;
    char line[1024]; va_list a; va_start(a, format); vsnprintf(line, sizeof line, format, a); va_end(a); s.d.log(line);
}
double Now() { static LARGE_INTEGER f = {}; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER c; QueryPerformanceCounter(&c); return (double)c.QuadPart / (double)f.QuadPart; }
void SleepUntil(double t, HANDLE timer)
{
    for (;;) {
        double left = t - Now(); if (left <= 0) return;
        if (left > 0.0015 && timer) { LARGE_INTEGER due; due.QuadPart = -(LONGLONG)((left - 0.001) * 1e7); SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE); WaitForSingleObject(timer, 100); }
        else YieldProcessor();
    }
}
void WaitFence(UINT64 value, ID3D12Fence* fence = nullptr)
{
    if (!fence) fence = s.fence.Get(); if (fence->GetCompletedValue() >= value) return;
    HANDLE e = CreateEventA(nullptr, FALSE, FALSE, nullptr); if (!e) return;
    if (SUCCEEDED(fence->SetEventOnCompletion(value, e))) WaitForSingleObject(e, 5000);
    CloseHandle(e);
}
bool Begin(Ring& ring, ComPtr<ID3D12GraphicsCommandList>& list)
{
    UINT64 finished = (ring.own ? ring.own : s.fence.Get())->GetCompletedValue(); int pick = -1;
    for (int i = 0; i < ring.made && pick < 0; ++i) if (ring.fence[i] <= finished) pick = i;
    if (pick < 0 && ring.made < 4 && SUCCEEDED(s.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&ring.a[ring.made])))) pick = ring.made++;
    if (pick < 0) { if (!ring.made) return false; pick = 0; for (int i = 1; i < ring.made; ++i) if (ring.fence[i] < ring.fence[pick]) pick = i; WaitFence(ring.fence[pick], ring.own); }
    ring.now = pick; ring.fence[pick] = ~0ull;
    if (FAILED(ring.a[pick]->Reset())) return false;
    if (!list) return SUCCEEDED(s.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, ring.a[pick].Get(), nullptr, IID_PPV_ARGS(&list)));
    return SUCCEEDED(list->Reset(ring.a[pick].Get(), nullptr));
}
UINT64 Run(Ring& ring, ID3D12GraphicsCommandList* list)
{
    if (FAILED(list->Close())) { Log("fg: list Close failed"); if (ring.now >= 0) ring.fence[ring.now] = 0; return 0; }
    if (ring.own) {   // the presenting thread alone uses this queue, and has waited for the pictures
        ID3D12CommandList* lists[] = { list }; s.presentQueue->ExecuteCommandLists(1, lists); const UINT64 v = s.presentValue.load() + 1; s.presentQueue->Signal(ring.own, v); s.presentValue = v;
        if (ring.now >= 0) ring.fence[ring.now] = v; return v;
    }
    std::lock_guard<std::mutex> hold(s.submitLock);
    ID3D12CommandList* lists[] = { list }; subq::Flush(); s.queue->ExecuteCommandLists(1, lists);
    UINT64 v = ++s.fenceValue; s.queue->Signal(s.fence.Get(), v); if (ring.now >= 0) ring.fence[ring.now] = v; return v;
}
void Move(ID3D12GraphicsCommandList* list, ID3D12Resource* r, D3D12_RESOURCE_STATES from, D3D12_RESOURCE_STATES to)
{
    if (!r || from == to) return;
    D3D12_RESOURCE_BARRIER b = {}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; b.Transition.pResource = r; b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = from; b.Transition.StateAfter = to; list->ResourceBarrier(1, &b);
}

bool MakeTextures()
{
    D3D12_HEAP_PROPERTIES heap = {}; heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC t = {}; t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; t.Width = s.d.width; t.Height = s.d.height; t.DepthOrArraySize = 1; t.MipLevels = 1;
    t.Format = s.d.format; t.SampleDesc.Count = 1; t.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    int perSet = s.maxMultiplier > 1 ? s.maxMultiplier - 1 : 1;
    for (int k = 0; k < kSets; ++k) {
        for (int i = 0; i < kMaxGenerated; ++i) { s.interp[k][i].Reset();
            if (i < perSet && FAILED(s.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &t, kWrite, nullptr, IID_PPV_ARGS(&s.interp[k][i])))) return false; }
        s.real[k].Reset(); if (FAILED(s.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &t, kWrite, nullptr, IID_PPV_ARGS(&s.real[k])))) return false;
    }
    DXGI_SWAP_CHAIN_DESC1 sd; if (FAILED(s.swap->GetDesc1(&sd))) return false;
    s.buffers.clear(); s.buffers.resize(sd.BufferCount);
    for (UINT i = 0; i < sd.BufferCount; ++i) if (FAILED(s.swap->GetBuffer(i, IID_PPV_ARGS(&s.buffers[i])))) return false;
    return true;
}
#ifdef F4FG_FSR
void FfxMessage(uint32_t type, const wchar_t* text) { static int said = 0; if (said++ < 20) Log("fg: FSR %s: %ls", type == FFX_API_MESSAGE_TYPE_ERROR ? "error" : "warning", text ? text : L""); }
bool FfxLoad()
{
    if (s.api.dispatch) return true;
    wchar_t path[MAX_PATH]; HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&FfxLoad), &self);
    DWORD n = F4WhereW(self, path, MAX_PATH); while (n && path[n - 1] != L'\\') --n; path[n] = 0;
    if (n + 40 >= MAX_PATH) return false;
    wcscat_s(path, L"amd_fidelityfx_loader_dx12.dll");   // a full path, as rhi\fsr\f4fsr.cpp has it
    HMODULE m = LoadLibraryW(path); if (!m) { Log("fg: amd_fidelityfx_loader_dx12.dll is not beside f4rhi.dll"); return false; }
    s.api.create = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(m, "ffxCreateContext")); s.api.destroy = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(m, "ffxDestroyContext"));
    s.api.configure = reinterpret_cast<PfnFfxConfigure>(GetProcAddress(m, "ffxConfigure")); s.api.query = reinterpret_cast<PfnFfxQuery>(GetProcAddress(m, "ffxQuery"));
    s.api.dispatch = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(m, "ffxDispatch"));
    if (!s.api.create || !s.api.destroy || !s.api.configure || !s.api.query || !s.api.dispatch) { s.api = {}; Log("fg: amd_fidelityfx_loader_dx12.dll lacks an entry point"); return false; }
    return true;
}
bool FfxAvailable()   // names the versions there are for this card
{
    if (!FfxLoad()) return false;
    uint64_t n = 8, ids[8] = {}; const char* names[8] = {}; ffxQueryDescGetVersions q = {}; q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS; q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION;
    q.device = s.device.Get(); q.outputCount = &n; q.versionIds = ids; q.versionNames = names;
    const ffxReturnCode_t r = s.api.query(nullptr, &q.header);
    if (r != FFX_API_RETURN_OK || !n) { Log("fg: FSR frame generation is not available (%u): amd_fidelityfx_framegeneration_dx12.dll must be beside f4rhi.dll", (unsigned)r); return false; }
    for (uint64_t i = 0; i < n && i < 8; ++i) Log("fg: FSR frame generation %s%s", names[i] ? names[i] : "?", i ? "" : " (in use)");
    return true;
}
void FfxRelease() { if (s.ffx) { WaitFence(s.lastEval); s.api.destroy(&s.ffx, nullptr); s.ffx = nullptr; } }
bool FfxMake()
{
    FfxRelease(); char e[4]; const bool check = GetEnvironmentVariableA("F4RHI_FSR_CHECK", e, sizeof e) && e[0] == '1';
    ffxCreateContextDescFrameGenerationVersion ver = {}; ver.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION; ver.version = FFX_FRAMEGENERATION_VERSION;
    ffxCreateBackendDX12Desc dx = {}; dx.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12; dx.header.pNext = &ver.header; dx.device = s.device.Get();
    ffxCreateContextDescFrameGenerationHudless hud = {}; hud.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_HUDLESS; hud.header.pNext = &dx.header; hud.hudlessBackBufferFormat = ffxApiGetSurfaceFormatDX12(s.d.format);
    ffxCreateContextDescFrameGeneration c = {}; c.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION; c.header.pNext = &hud.header;
    c.flags = (s.d.hdr ? FFX_FRAMEGENERATION_ENABLE_HIGH_DYNAMIC_RANGE : 0) | (check ? FFX_FRAMEGENERATION_ENABLE_DEBUG_CHECKING : 0);
    c.displaySize = { s.d.width, s.d.height }; c.maxRenderSize = { s.renderW, s.renderH }; c.backBufferFormat = ffxApiGetSurfaceFormatDX12(s.d.format);
    const ffxReturnCode_t r = s.api.create(&s.ffx, &c.header, nullptr);
    Log("fg: FSR frame generation context %ux%u (render %ux%u), format %d: %u", s.d.width, s.d.height, s.renderW, s.renderH, (int)s.d.format, (unsigned)r);
    if (r != FFX_API_RETURN_OK) { s.ffx = nullptr; return false; }
    if (check) { ffxConfigureDescGlobalDebug1 g = {}; g.header.type = FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG1; g.fpMessage = FfxMessage; g.debugLevel = 0; s.api.configure(&s.ffx, &g.header); }
    s.needReset = true; return true;
}
// The interface goes over the generated picture as the game drew it (rhi\dlss\fg_hud.hlsl). FSR's own use of the picture
// without the interface (HUDLessColor) still moves bars and numbers with the world. F4RHI_FG_HUD=fsr: FSR's own, for comparison.
void HudMake()
{
#ifdef F4FG_HUD
    char e[8]; if (GetEnvironmentVariableA("F4RHI_FG_HUD", e, sizeof e) && !strcmp(e, "fsr")) { Log("fg: the interface is left to FSR (F4RHI_FG_HUD)"); return; }
    D3D12_FEATURE_DATA_FORMAT_SUPPORT f = { s.d.format }; s.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &f, sizeof f);
    D3D12_DESCRIPTOR_HEAP_DESC h = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 3 * 8, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
    D3D12_COMPUTE_PIPELINE_STATE_DESC c = {}; c.CS = { kFgHudCs, sizeof kFgHudCs };
    const bool ok = !s.d.hdr && (f.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD) && SUCCEEDED(s.device->CreateRootSignature(0, kFgHudCs, sizeof kFgHudCs, IID_PPV_ARGS(&s.hudRoot)))
        && SUCCEEDED(s.device->CreateComputePipelineState(&c, IID_PPV_ARGS(&s.hudPso))) && SUCCEEDED(s.device->CreateDescriptorHeap(&h, IID_PPV_ARGS(&s.hudHeap)));
    if (!ok) s.hudPso.Reset();
    Log("fg: the interface is %s", ok ? "kept out of the generated picture and laid over it" : "left to FSR (HDR, or this card cannot read the format back)");
#endif
}
void HudOver(ID3D12GraphicsCommandList* l, const Frame& f, ID3D12Resource* out)
{
    const UINT step = s.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV), at = (UINT)(s.ffxFrame % 8) * 3 * step;   // at most four lists are in flight (Ring)
    D3D12_CPU_DESCRIPTOR_HANDLE c = s.hudHeap->GetCPUDescriptorHandleForHeapStart(); c.ptr += at; D3D12_GPU_DESCRIPTOR_HANDLE g = s.hudHeap->GetGPUDescriptorHandleForHeapStart(); g.ptr += at;
    D3D12_SHADER_RESOURCE_VIEW_DESC v = {}; v.Format = s.d.format; v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; v.Texture2D.MipLevels = 1;
    s.device->CreateShaderResourceView(f.final.texture, &v, c); c.ptr += step; s.device->CreateShaderResourceView(f.hudless.texture, &v, c); c.ptr += step;
    D3D12_UNORDERED_ACCESS_VIEW_DESC u = {}; u.Format = s.d.format; u.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D; s.device->CreateUnorderedAccessView(out, nullptr, &u, c);
    D3D12_RESOURCE_BARRIER b = {}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; b.UAV.pResource = out; l->ResourceBarrier(1, &b);
    ID3D12DescriptorHeap* heap = s.hudHeap.Get(); l->SetDescriptorHeaps(1, &heap); l->SetComputeRootSignature(s.hudRoot.Get()); l->SetPipelineState(s.hudPso.Get()); l->SetComputeRootDescriptorTable(0, g);
    l->Dispatch((s.d.width + 7) / 8, (s.d.height + 7) / 8, 1); l->ResourceBarrier(1, &b);
}
// Records the picture between the last frame and this one into `out`; on a reset frame only the history is taken.
bool FfxRecord(ID3D12GraphicsCommandList* l, const Frame& f, ID3D12Resource* out, bool reset)
{
    const Constants& c = f.constants; const UINT64 id = ++s.ffxFrame; const uint32_t read = FFX_API_RESOURCE_STATE_COMPUTE_READ;
    FfxApiRect2D all = {}; all.width = (int)s.d.width; all.height = (int)s.d.height;
    ffxConfigureDescFrameGeneration g = {}; g.header.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION; g.frameGenerationEnabled = true; g.flags = FFX_FRAMEGENERATION_FLAG_NO_SWAPCHAIN_CONTEXT_NOTIFY;
    const bool over = s.hudPso && f.hudless.texture;   // the generator sees the world alone
    if (f.hudless.texture && !over) g.HUDLessColor = ffxApiGetResourceDX12(f.hudless.texture, read); g.generationRect = all; g.frameID = id;
    ffxReturnCode_t r = s.api.configure(&s.ffx, &g.header); if (r != FFX_API_RETURN_OK) { if (s.evaluateFailed < 5) Log("fg: FSR configure failed, %u", (unsigned)r); return false; }
    ffxDispatchDescFrameGenerationPrepareV2 p = {}; p.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2; p.frameID = id; p.commandList = l;
    p.renderSize = { f.renderWidth ? f.renderWidth : s.renderW, f.renderHeight ? f.renderHeight : s.renderH }; p.jitterOffset = { c.jitter[0], c.jitter[1] }; p.motionVectorScale = { c.mvecScale[0], c.mvecScale[1] };
    { const double each = s.fill.load() > 0 ? s.whole : s.interval; p.frameTimeDelta = each > 0 ? (float)(each * 1000.0) : 16.7f; } p.reset = reset; p.cameraNear = c.cameraNear; p.cameraFar = c.cameraFar; p.cameraFovAngleVertical = c.cameraFov; p.viewSpaceToMetersFactor = 1 / 70.0f;   // 70 of the game's units are a metre
    p.depth = ffxApiGetResourceDX12(f.depth.texture, read); p.motionVectors = ffxApiGetResourceDX12(f.motion.texture, read);
    memcpy(p.cameraPosition, c.cameraPos, 12); memcpy(p.cameraUp, c.cameraUp, 12); memcpy(p.cameraRight, c.cameraRight, 12); memcpy(p.cameraForward, c.cameraFwd, 12);
    r = s.api.dispatch(&s.ffx, &p.header); if (r != FFX_API_RETURN_OK) { if (s.evaluateFailed < 5) Log("fg: FSR prepare failed, %u", (unsigned)r); return false; }
    ffxDispatchDescFrameGeneration d = {}; d.header.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION; d.commandList = l; d.presentColor = ffxApiGetResourceDX12(over ? f.hudless.texture : f.final.texture, read);
    d.outputs[0] = ffxApiGetResourceDX12(out, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS); d.numGeneratedFrames = 1; d.reset = reset; d.minMaxLuminance[0] = 0; d.minMaxLuminance[1] = 1000; d.generationRect = all; d.frameID = id;
    d.backbufferTransferFunction = !s.d.hdr ? FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SRGB : s.d.format == DXGI_FORMAT_R16G16B16A16_FLOAT ? FFX_API_BACKBUFFER_TRANSFER_FUNCTION_SCRGB : FFX_API_BACKBUFFER_TRANSFER_FUNCTION_PQ;
    r = s.api.dispatch(&s.ffx, &d.header); if (r != FFX_API_RETURN_OK) { if (s.evaluateFailed < 5) Log("fg: FSR frame generation failed, %u", (unsigned)r); return false; }
    if (over) HudOver(l, f, out);
    return true;
}
#endif
bool HaveFeature()
{
#ifdef F4FG_FSR
    if (s.fsr) return s.ffx != nullptr;
#endif
#ifndef F4DLSS_OFF
    return s.feature != nullptr;
#else
    return false;
#endif
}
bool MakeFeature()
{
#ifdef F4FG_FSR
    if (s.fsr) return FfxMake();
#endif
#ifndef F4DLSS_OFF
    if (s.feature) { WaitFence(s.lastEval); NVSDK_NGX_D3D12_ReleaseFeature(s.feature); s.feature = nullptr; }
    if (s.maxMultiplier < 2) return false;
    NVSDK_NGX_DLSSG_Create_Params c = {}; c.Width = s.d.width; c.Height = s.d.height; c.NativeBackbufferFormat = (unsigned)s.d.format;
    c.RenderWidth = s.renderW; c.RenderHeight = s.renderH; c.DynamicResolutionScaling = false;
    NVSDK_NGX_Parameter_SetUI(s.params, NVSDK_NGX_DLSSG_Parameter_UserInterfaceRecompositionEnabled, s.d.uiRecomposition ? 1u : 0u);
    if (!Begin(s.hostRing, s.hostList)) { Log("fg: no command list for the feature"); return false; }
    NVSDK_NGX_Result r = NGX_D3D12_CREATE_DLSSG(s.hostList.Get(), 1, 1, &s.feature, s.params, &c);
    UINT64 v = Run(s.hostRing, s.hostList.Get()); WaitFence(v);
    Log("fg: DLSS-FG feature %ux%u (render %ux%u), format %d, UI recomposition %d: 0x%08x", s.d.width, s.d.height, s.renderW, s.renderH, (int)s.d.format, s.d.uiRecomposition ? 1 : 0, (unsigned)r);
    if (NVSDK_NGX_FAILED(r)) { s.feature = nullptr; return false; }
    s.needReset = true; return true;
#else
    return false;
#endif
}

// Recording for comparison videos ("capture FILE" and "capture off" in the console list): the middle half of the pictures as
// they are presented, sixty a second by the clock (the picture nearest to each sixtieth), uncompressed NV12 (BT.601, limited
// range). A screen recorder waits for the card behind the game and misses pictures when the card is busy; here the copy is
// part of the picture's own list. A thread turns them to NV12 and writes; when it falls behind, pictures are repeated and counted.
struct Capture {
    enum { N = 40 }; std::atomic<bool> on{ false }; bool made = false; UINT w = 0, h = 0, left = 0; ComPtr<ID3D12Resource> buf[N]; const unsigned char* at[N] = {}; UINT64 fenceOf[N] = {}; int copies[N] = {};
    ComPtr<ID3D12Fence> fence; UINT64 value = 0; std::mutex m; std::condition_variable cv; std::deque<int> full; std::vector<int> free; FILE* file = nullptr; double next = 0, last = 0; int written = 0, repeats = 0, late = 0; std::thread thread; bool quit = false;
} cap;
void CaptureThread()
{
    std::vector<unsigned char> out((size_t)cap.w * cap.h * 3 / 2);
    for (;;) {
        int i; { std::unique_lock<std::mutex> hold(cap.m); cap.cv.wait(hold, [] { return cap.quit || !cap.full.empty(); }); if (cap.full.empty()) return; i = cap.full.front(); cap.full.pop_front(); }
        while (cap.fence->GetCompletedValue() < cap.fenceOf[i]) Sleep(1);
        const UINT w = cap.w, h = cap.h; const unsigned char* src = cap.at[i]; unsigned char* Y = out.data(); unsigned char* C = Y + (size_t)w * h;
        for (UINT y = 0; y < h; ++y) { const unsigned char* p = src + (size_t)y * w * 4; unsigned char* o = Y + (size_t)y * w; for (UINT x = 0; x < w; ++x) o[x] = (unsigned char)((66 * p[4 * x] + 129 * p[4 * x + 1] + 25 * p[4 * x + 2] + 4224) >> 8); }
        for (UINT y = 0; y < h; y += 2) { const unsigned char* p = src + (size_t)y * w * 4; const unsigned char* q = p + (size_t)w * 4; unsigned char* o = C + (size_t)(y / 2) * w;
            for (UINT x = 0; x < w; x += 2) { const int r = p[4 * x] + p[4 * x + 4] + q[4 * x] + q[4 * x + 4], g = p[4 * x + 1] + p[4 * x + 5] + q[4 * x + 1] + q[4 * x + 5], b = p[4 * x + 2] + p[4 * x + 6] + q[4 * x + 2] + q[4 * x + 6];
                o[x] = (unsigned char)((-38 * r - 74 * g + 112 * b + 131584) >> 10); o[x + 1] = (unsigned char)((112 * r - 94 * g - 18 * b + 131584) >> 10); } }
        for (int k = 0; k < cap.copies[i]; ++k) { fwrite(out.data(), 1, out.size(), cap.file); ++cap.written; }
        std::lock_guard<std::mutex> hold(cap.m); cap.free.push_back(i);
    }
}
// Into the list that copies the picture to the swap chain, the picture being a copy source: the slot used, or -1.
int CaptureCopy(ID3D12GraphicsCommandList* l, ID3D12Resource* picture)
{
    if (!cap.on.load()) return -1;
    const double now = Now(), step = 1.0 / 60 /* Now() is in seconds */, gap = cap.last > 0 ? now - cap.last : step; cap.last = now;
    if (cap.next == 0) cap.next = now;
    if (now + (gap < step ? gap : step) / 2 < cap.next) return -1;   // the picture after this one is nearer to the next sixtieth
    int n = 0; while (cap.next <= now + gap / 2 || !n) { cap.next += step; ++n; if (n > 120) break; }
    int i = -1; { std::lock_guard<std::mutex> hold(cap.m); if (!cap.free.empty()) { i = cap.free.back(); cap.free.pop_back(); } }
    if (i < 0) { cap.late += n; cap.next -= n * step; return -1; }   // the writer is behind: these sixtieths go to the next picture
    cap.copies[i] = n; cap.repeats += n - 1;
    D3D12_TEXTURE_COPY_LOCATION s0 = {}, d0 = {}; s0.pResource = picture; s0.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    d0.pResource = cap.buf[i].Get(); d0.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; d0.PlacedFootprint.Footprint = { picture->GetDesc().Format, cap.w, cap.h, 1, cap.w * 4 };
    const D3D12_BOX box = { cap.left, 0, 0, cap.left + cap.w, cap.h, 1 }; l->CopyTextureRegion(&d0, 0, 0, 0, &s0, &box);
    return i;
}
void CaptureSent(int i) { if (i < 0) return; cap.fenceOf[i] = ++cap.value; (s.presentQueue ? s.presentQueue : s.queue)->Signal(cap.fence.Get(), cap.value); { std::lock_guard<std::mutex> hold(cap.m); cap.full.push_back(i); } cap.cv.notify_one(); }

// Generation pauses. That rendered pictures alone then come through freely says nothing when it was so before and the hold-up came back with the first
// generated ones (0.7.0 switched back and forth every four seconds, two of them at a few pictures a second): from then on only time counts, each wait twice the last.
void Pause(double now)
{
    if (s.resumedAt > 0 && now - s.resumedAt < 10) s.freeLies = true;
    s.throttled = true; s.retryAt = now + s.retryGap; s.retryGap = s.retryGap < 320 ? s.retryGap * 2 : 320; s.stuckCount = 0;
}
// Five presents running, generated ones among them, each stuck for over 60 ms: no display and no frame limit does that. Found within half a second.
void Stuck(double block, double now, bool generated)
{
    if (block < 0.06) { s.stuckCount = 0; s.stuckGenerated = false; return; }
    s.stuckGenerated |= generated; if (++s.stuckCount < 5 || !s.stuckGenerated || s.throttled || now < s.stuckAfter) return;
    static int said = 0; const bool cured = s.d.stuck && s.d.stuck();
    if (said++ < 20) Log("fg: presents are stuck for %.0f ms each while pictures are generated: %s", block * 1000, cured ? "the driver's low latency mode is switched off, generation goes on" : "generation pauses");
    s.stuckCount = 0; s.stuckGenerated = false; s.watchCount = 0; s.watchBlock = 0; if (cured) s.stuckAfter = now + 1; else Pause(now);
}
// Forty-eight presents at a time: when most of their time went by inside Present and fewer than 0.7 of the display's rate came through, the pace is somebody else's.
void Watch(double block, double now)
{
    { std::lock_guard<std::mutex> hold(s.blockLock); s.blockSum += block; if (block > s.blockMost) s.blockMost = block; ++s.blockCount; }
    const double display = s.display.load(); if (display <= 0) return; if (!s.watchCount) s.watchFrom = now - block; s.watchBlock += block; if (++s.watchCount < 48) return;
    const double all = now - s.watchFrom, rate = s.watchCount / (all > 0 ? all : 1), share = s.watchBlock / (all > 0 ? all : 1); s.watchCount = 0; s.watchBlock = 0; if (all > 12) return;   // (a loading screen)
    static int said = 0;
    if (!s.throttled && share > 0.6 && rate < 0.7 * display && s.multiplier.load() > 1) { if (said++ < 20) Log("fg: only %.0f pictures a second get through (%.1f ms inside each present, a display of %.0f): a frame limit or vertical sync outside this program. Generated pictures pause, so that rendered ones get the places", rate, block * 1000, display); Pause(now); }
    else if (s.throttled && ((share < 0.3 && !s.freeLies) || now > s.retryAt)) { if (share < 0.3 && !s.freeLies) s.retryGap = 10; s.throttled = false; s.resumedAt = now; if (said++ < 20) Log("fg: generated pictures again (%.0f a second, %.0f%% of the time inside present)", rate, share * 100); }
    else if (!s.throttled && s.freeLies && now - s.resumedAt > 60) { s.freeLies = false; s.retryGap = 10; }
}
// The picture into the back buffer: as soon as it is there, not when its turn comes, so that only the present itself is left then.
bool Prepare(ID3D12Resource* picture)
{
    ID3D12Resource* target = s.buffers[s.swap->GetCurrentBackBufferIndex()].Get();
    if (!Begin(s.presentRing, s.presentList)) { ++s.presentFailed; return false; }
    ID3D12GraphicsCommandList* l = s.presentList.Get();
    Move(l, picture, kWrite, D3D12_RESOURCE_STATE_COPY_SOURCE); Move(l, target, D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST);
    l->CopyResource(target, picture); const int captured = CaptureCopy(l, picture);
    Move(l, picture, D3D12_RESOURCE_STATE_COPY_SOURCE, kWrite); Move(l, target, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT);
    Run(s.presentRing, l); CaptureSent(captured); return true;
}
void PresentOne(UINT sync, bool generatedFrame, unsigned long long tag)
{
    const unsigned long long id = ++s.presentId;
    if (s.d.presentMarker) s.d.presentMarker(0, tag, id, generatedFrame);
    const double before = Now(); HRESULT hr = s.swap->Present(sync, (!sync && s.d.tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0);
    if (s.blockTest > 0 || (s.blockTest < 0 && s.chosen > 1 && !s.throttled && !(s.blockTest > -1000 && s.stuckAfter > 0))) SleepUntil(before + fmod(fabs(s.blockTest), 1000) * 0.001, s.timer);   // (below 0: only while pictures are generated, until the host has switched something off; below -1000: also after that)
    if (s.d.presentMarker) s.d.presentMarker(1, tag, id, generatedFrame);
    double t = Now(); s.lastPresentTime = t; Stuck(t - before, t, generatedFrame); Watch(t - before, t);
    if (FAILED(hr)) { ++s.presentFailed; s.presentResult = hr; }
    ++s.presents; if (generatedFrame) ++s.generated;
    std::lock_guard<std::mutex> hold(s.timesLock);
    if (s.times.size() >= 8192) { s.times.erase(s.times.begin(), s.times.begin() + 4096); s.timesGenerated.erase(s.timesGenerated.begin(), s.timesGenerated.begin() + 4096); }
    s.times.push_back(t); s.timesGenerated.push_back(generatedFrame ? 1 : 0);
}
void PresentThread()
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    for (;;) {
        Job j;
        { std::unique_lock<std::mutex> hold(s.lock); s.wake.wait(hold, [] { return s.quit || !s.jobs.empty(); }); if (s.jobs.empty()) return; j = s.jobs.front(); s.jobs.pop_front(); }
        // The card's own time for this frame: from its start (the list reaching the queue, or the frame before it ending) to
        // its end. Known when the end was waited for here; when it had already ended, the time since its start is only an
        // upper bound, and is taken when it is below the figure so far (or there is none yet).
        { const bool waited = s.fence->GetCompletedValue() < j.fence; const double asked = Now(); WaitFence(j.fence); const double done = Now(), was = s.gpuBusy.load();
          const double before = s.lastDone.load(), busy = done - (j.submitted > before ? j.submitted : before);
          if (waited) s.gpuBusy = was <= 0 ? busy : was + (busy - was) * 0.2; else if (was <= 0 || busy < was) s.gpuBusy = busy;
          { std::lock_guard<std::mutex> hold(s.blockLock); s.fenceSum += done - asked; ++s.fenceCount; }
          s.lastDone = done; std::lock_guard<std::mutex> hold(s.delayLock); s.readySum += done - j.handed; }
        // One rule for every picture: not before one slot after the picture shown last (a slot is the host's own frame
        // interval divided by the pictures per frame). A picture that is ready late is shown at once and the ones
        // after it keep their distance from it. Being late is never made up by showing pictures closer together,
        // with two exceptions that keep the delay from growing for good: when the next job is already waiting the
        // slot is cut by 15%, and when a job had to be held for more than half a slot, or the fraction SetSlack names (it is early: delay left over
        // from an earlier hitch) by 5%. When Present itself blocks (vertical sync, a driver frame limit) the slots are
        // shorter than the blocking and the blocking sets the pace; the host is then held back in f4fg::Present.
        double slot = j.interval / (j.generated + 1); bool behind;
        { std::lock_guard<std::mutex> hold(s.lock); behind = !s.jobs.empty(); }
        if (behind) slot *= 0.85; else if (s.trim) slot *= 0.95;
        s.trim = false;
        for (int i = 0; i <= j.generated; ++i) {
            const bool ready = Prepare(i < j.generated ? s.interp[j.set][i].Get() : s.real[j.set].Get());
            if (s.lastPresentTime > 0 && (j.generated || s.lastGenerated)) { double due = s.lastPresentTime + slot, now = Now(); if (due > now && due - now < 2 * slot) { if (i == 0 && due - now > s.slack.load() * slot) s.trim = true; SleepUntil(due, s.timer); } }
            if (ready) PresentOne(j.sync, i < j.generated, j.tag);
            if (i == 0 || i == j.generated) { std::lock_guard<std::mutex> hold(s.delayLock); const double after = s.lastPresentTime - j.handed; if (i == 0) s.firstSum += after; if (i == j.generated) { s.shownSum += after; if (++s.delayCount >= 60) { s.shownMs = s.shownSum * 1000.0 / s.delayCount; s.firstMs = s.firstSum * 1000.0 / s.delayCount; s.readyMs = s.readySum * 1000.0 / s.delayCount; s.shownSum = s.firstSum = s.readySum = 0; s.delayCount = 0; } } }
        }
        s.lastGenerated = j.generated;
        { std::lock_guard<std::mutex> hold(s.lock); --s.unfinished; s.lastSet = j.set; }
        s.done.notify_all();
    }
}

}   // namespace

bool ByFsr() { return s.fsr; }
#ifndef F4DLSS_OFF
static void NgxRelease()
{
    if (s.feature) { NVSDK_NGX_D3D12_ReleaseFeature(s.feature); s.feature = nullptr; }
    if (s.params) { NVSDK_NGX_D3D12_DestroyParameters(s.params); s.params = nullptr; }
    if (s.caps) { NVSDK_NGX_D3D12_DestroyParameters(s.caps); s.caps = nullptr; }
    if (s.ownNgx) { NVSDK_NGX_D3D12_Shutdown1(s.device.Get()); s.ownNgx = false; }
    s.maxMultiplier = 0;
}
#endif
static int InitNgx(const InitDesc& desc);

int Init(const InitDesc& desc)
{
    if (s.up) return s.maxMultiplier;
    s.d = desc; s.device = desc.device; s.queue = desc.queue; s.swap = desc.swapChain;
    if (!s.device || !s.queue || !s.swap || !desc.width || !desc.height) { Log("fg: device, queue, swap chain and size are needed"); return 0; }
    if (desc.presentQueue && desc.presentQueue != desc.queue) { s.presentQueue = desc.presentQueue; if (FAILED(s.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&s.presentFence)))) return 0; s.presentValue = 0; s.presentRing.own = s.presentFence.Get(); }
    s.renderW = desc.renderWidth ? desc.renderWidth : desc.width; s.renderH = desc.renderHeight ? desc.renderHeight : desc.height;
    if (FAILED(s.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&s.fence)))) return 0;
    s.timer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
    if (!s.timer) s.timer = CreateWaitableTimerW(nullptr, TRUE, nullptr);
    s.hostTimer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002, TIMER_ALL_ACCESS); if (!s.hostTimer) s.hostTimer = CreateWaitableTimerW(nullptr, TRUE, nullptr);
    // NVIDIA's own where the card has it (RTX 40 and later), else AMD's FSR, which runs on every maker's cards.
#ifndef F4DLSS_OFF
    if (!desc.ngxMissing) { if (const int most = InitNgx(desc)) return most; NgxRelease(); Log("fg: no DLSS frame generation on this card; FSR is tried"); }
#endif
#ifdef F4FG_FSR
    {
        if (!FfxAvailable()) return 0;
        s.fsr = true; s.maxMultiplier = 2;   // one picture between two rendered ones
        if (!MakeTextures()) { Log("fg: textures not created"); s.maxMultiplier = 0; return 0; }
        if (!MakeFeature()) { s.maxMultiplier = 0; return 0; }
        HudMake();
        s.quit = false; s.thread = std::thread(PresentThread); s.up = true; return s.maxMultiplier;
    }
#endif
    Log("fg: this build has no FSR frame generation"); return 0;
}

static int InitNgx(const InitDesc& desc)
{
#ifdef F4DLSS_OFF
    return 0;
#else
    NVSDK_NGX_Result r;
    if (!desc.ngxReady) {
        NVSDK_NGX_FeatureCommonInfo info = {}; const wchar_t* paths[1] = { desc.ngxDllPath };
        if (desc.ngxDllPath) { info.PathListInfo.Path = paths; info.PathListInfo.Length = 1; }
        // A project id of the form the driver checks for custom engines (guide, "Project ID"); the same one f4rhi.cpp uses for DLSS.
        r = NVSDK_NGX_D3D12_Init_with_ProjectID("7d1c2b7e-6a54-4e0f-9b0e-f4a1c0de0001", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "0.1", desc.ngxDataPath ? desc.ngxDataPath : L".", s.device.Get(), &info, NVSDK_NGX_Version_API);
        if (NVSDK_NGX_FAILED(r)) { Log("fg: NGX did not initialise, 0x%08x", (unsigned)r); return 0; }
        s.ownNgx = true;
    }
    if (NVSDK_NGX_FAILED(r = NVSDK_NGX_D3D12_GetCapabilityParameters(&s.caps)) || !s.caps) { Log("fg: no NGX capability parameters, 0x%08x", (unsigned)r); return 0; }
    int available = 0, needsDriver = 0, initResult = 0; unsigned int major = 0, minor = 0, multiMax = 0;
    s.caps->Get(NVSDK_NGX_Parameter_FrameGeneration_Available, &available); s.caps->Get(NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver, &needsDriver);
    s.caps->Get(NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult, &initResult);
    s.caps->Get(NVSDK_NGX_Parameter_FrameGeneration_MinDriverVersionMajor, &major); s.caps->Get(NVSDK_NGX_Parameter_FrameGeneration_MinDriverVersionMinor, &minor);
    s.caps->Get(NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax, &multiMax);
    Log("fg: DLSS-FG available %d (init result 0x%08x, needs newer driver %d, minimum driver %u.%u), most generated frames per rendered one %u", available, (unsigned)initResult, needsDriver, major, minor, multiMax);
    if (!available) return 0;
    if (multiMax < 1) multiMax = 1; if (multiMax > (unsigned)kMaxGenerated) multiMax = kMaxGenerated;
    s.maxMultiplier = (int)multiMax + 1;
    if (NVSDK_NGX_FAILED(r = NVSDK_NGX_D3D12_AllocateParameters(&s.params)) || !s.params) { Log("fg: no parameter map, 0x%08x", (unsigned)r); s.maxMultiplier = 0; return 0; }
    if (!MakeTextures()) { Log("fg: textures not created"); s.maxMultiplier = 0; return 0; }
    if (!MakeFeature()) { s.maxMultiplier = 0; return 0; }
    s.quit = false; s.thread = std::thread(PresentThread); s.up = true;
    return s.maxMultiplier;
#endif
}

void Flush()
{
    if (!s.up) return;
    std::unique_lock<std::mutex> hold(s.lock); s.done.wait(hold, [] { return s.unfinished == 0; });
    hold.unlock(); WaitFence(s.fenceValue); if (s.presentFence) WaitFence(s.presentValue, s.presentFence.Get());
}

void Shutdown()
{
    if (s.up) {
        Flush();
        { std::lock_guard<std::mutex> hold(s.lock); s.quit = true; } s.wake.notify_all(); if (s.thread.joinable()) s.thread.join();
    }
#ifdef F4FG_FSR
    FfxRelease(); s.fsr = false; s.hudPso.Reset(); s.hudRoot.Reset(); s.hudHeap.Reset();
#endif
#ifndef F4DLSS_OFF
    NgxRelease();
#endif
    for (auto& set : s.interp) for (auto& t : set) t.Reset(); for (auto& t : s.real) t.Reset(); s.buffers.clear();
    s.hostList.Reset(); s.presentList.Reset(); s.hostRing = Ring(); s.presentRing = Ring();
    if (s.timer) { CloseHandle(s.timer); s.timer = nullptr; } if (s.hostTimer) { CloseHandle(s.hostTimer); s.hostTimer = nullptr; }
    s.presentFence.Reset(); s.presentQueue.Reset(); s.fence.Reset(); s.swap.Reset(); s.queue.Reset(); s.device.Reset(); s.up = false; s.maxMultiplier = 0;
}

void SetMultiplier(int multiplier)
{
    if (multiplier < 1) multiplier = 1; if (multiplier > s.maxMultiplier) multiplier = s.maxMultiplier > 0 ? s.maxMultiplier : 1;
    if (s.multiplier.exchange(multiplier) != multiplier) Log("fg: multiplier %d", multiplier);
}

void SetPresentCeiling(double presentsPerSecond, double fill) { s.ceiling = presentsPerSecond > 0 ? presentsPerSecond : 0; s.fill = fill > 0 ? fill : 0; }
void Held(double seconds) { s.softHeld = s.softHeld.load() + seconds; }
int Chosen() { return s.chosen; }

void SetDisplayRate(double presentsPerSecond, double blockTest) { s.display = presentsPerSecond > 0 ? presentsPerSecond : 0; s.blockTest = blockTest; }
void SetSlack(double fractionOfSlot) { s.slack = fractionOfSlot < 0.05 ? 0.05 : fractionOfSlot > 0.5 ? 0.5 : fractionOfSlot; }

void BeforeResize() { if (!s.up) return; Flush(); s.buffers.clear(); }
bool Resize(UINT width, UINT height, UINT renderWidth, UINT renderHeight)
{
    if (!s.up) return false;
    s.d.width = width; s.d.height = height; s.renderW = renderWidth ? renderWidth : width; s.renderH = renderHeight ? renderHeight : height;
    if (!MakeTextures()) { Log("fg: textures not created after the resize"); return false; }
    return MakeFeature();
}

// file: starts a recording (the width of the picture's middle half must be a multiple of 64); null: ends it. The text is for the log.
void CaptureTo(const char* file, char* text, size_t size)
{
    if (!file) {
        if (!cap.on.exchange(false)) { sprintf_s(text, size, "nothing was being recorded"); return; }
        Sleep(100); { std::lock_guard<std::mutex> hold(cap.m); cap.quit = true; } cap.cv.notify_one(); cap.thread.join(); fclose(cap.file); cap.file = nullptr;
        sprintf_s(text, size, "%d pictures of %ux%u written, %d of them repeats, %d times the writer was behind", cap.written, cap.w, cap.h, cap.repeats, cap.late); return;
    }
    if (cap.on.load() || !s.up || !s.swap) { sprintf_s(text, size, "not started: %s", cap.on.load() ? "already recording" : "frame generation is not running"); return; }
    DXGI_SWAP_CHAIN_DESC1 sd = {}; s.swap->GetDesc1(&sd); const UINT w = sd.Width / 2, h = sd.Height & ~1u;
    if ((sd.Format != DXGI_FORMAT_R8G8B8A8_UNORM && sd.Format != DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) || w % 64) { sprintf_s(text, size, "not started: format %d, %u wide", (int)sd.Format, sd.Width); return; }
    if (!cap.made || cap.w != w || cap.h != h) {
        cap.w = w; cap.h = h; cap.left = sd.Width / 4; if (!cap.fence && FAILED(s.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&cap.fence)))) { sprintf_s(text, size, "no fence"); return; }
        D3D12_HEAP_PROPERTIES heap = {}; heap.Type = D3D12_HEAP_TYPE_READBACK; D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = (UINT64)w * h * 4; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        for (int i = 0; i < Capture::N; ++i) { cap.buf[i].Reset(); void* p = nullptr; if (FAILED(s.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&cap.buf[i]))) || FAILED(cap.buf[i]->Map(0, nullptr, &p))) { sprintf_s(text, size, "no memory for the pictures"); return; } cap.at[i] = (const unsigned char*)p; }
        cap.made = true;
    }
    if (fopen_s(&cap.file, file, "wb")) { cap.file = nullptr; sprintf_s(text, size, "cannot write %s", file); return; }
    cap.free.clear(); cap.full.clear(); for (int i = 0; i < Capture::N; ++i) cap.free.push_back(i); cap.next = cap.last = 0; cap.written = cap.repeats = cap.late = 0; cap.quit = false; cap.thread = std::thread(CaptureThread); cap.on = true;
    sprintf_s(text, size, "%s, %ux%u at 60 a second", file, w, h);
}

HRESULT Present(const Frame& f, UINT syncInterval)
{
    if (!s.up || !f.final.texture) return E_FAIL;
    double t = Now();
    // The host's own frame interval: from one call to the next, less the time the last call was held back here (so a
    // presenting thread that cannot keep up does not stretch the interval it paces by, which would never recover).
    if (s.lastHostTime > 0) { const double all = t - s.lastHostTime; s.whole = all > 0.25 || s.whole <= 0 ? (all > 0.25 ? 0.25 : all) : s.whole + (all - s.whole) * 0.1; }   // with every wait in it
    if (s.lastHostTime > 0) { double dt = t - s.lastHostTime - s.lastHeld - s.softHeld.exchange(0); if (dt < 0.001) dt = 0.001; if (dt > 0.25 || s.interval <= 0) s.interval = dt > 0.25 ? 0.25 : dt; else s.interval += (dt - s.interval) * 0.1; }
    s.lastHostTime = t;
    { std::unique_lock<std::mutex> hold(s.lock); s.done.wait(hold, [] { return s.unfinished < kSets; }); }   // the set about to be written is no longer shown
    s.lastHeld = Now() - t; s.heldSum += s.lastHeld;
    int set = (int)(s.hostFrames++ % kSets), multiplier = s.multiplier.load();
    // With a ceiling on presents a second (the display's rate, or the driver's limit below it), no more pictures are
    // made per rendered frame than fit under it at the host's own rate: otherwise the host would be held back to
    // ceiling / multiplier rendered frames a second, which costs real frames and latency. Going up needs 8% of room
    // to spare, going down happens once 2% is missing, so the choice does not flip at a boundary.
    double ceiling = s.ceiling.load();
    // The pace pictures are spaced by: the host's own interval, or the card's time for a frame when that is the longer
    // (a host bound by the card is held back, and time held back is not in its interval).
    const double gpuBusy = s.gpuBusy.load(), pace = s.interval > gpuBusy ? s.interval : gpuBusy > 0.25 ? 0.25 : gpuBusy;
    const double fill = s.fill.load();
    if (ceiling > 0 && multiplier > 1 && pace > 0 && fill > 0) {
        // Up is decided while nothing holds the host, by its real interval (`whole`). Held to half the display's rate its own speed is only guessed (its
        // work without the waits, and the card's time, which misses what the card did before the last list): so down only when that says there is
        // room for a good deal more than the display takes, and if it proves wrong the next try waits longer. A menu or a loading screen starts anew.
        int now = s.chosen < 2 ? 1 : 2; const double room = ceiling * pace;
        if (!f.gameFrame || f.reset) { now = 1; s.steady = 0; }
        else if (now == 1) { if (++s.steady > 24 && ceiling * s.whole * fill >= 1) { now = 2; if (t - s.downAt < 4) s.stay = s.stay < 160 ? s.stay * 2 : 160; s.upAt = t; s.steady = 0; } }
        else if (room < 0.7 && t - s.upAt > s.stay) { if (++s.steady > 60) { now = 1; s.downAt = t; s.steady = 0; } } else s.steady = 0;
        if (now != s.chosen) { static int said = 0; if (said++ < 40) Log("fg: %d picture(s) a rendered frame (frame interval %.2f ms, %.2f without waits, ceiling %.0f a second, 2 below %.0f)", now, s.whole * 1000.0, pace * 1000.0, ceiling, ceiling * fill); s.chosen = now; }
        multiplier = now;
    } else if (ceiling > 0 && multiplier > 1 && pace > 0) {
        double room = ceiling * pace; int now = s.chosen < 1 ? 1 : s.chosen > multiplier ? multiplier : s.chosen;
        if (room >= now + 1.08) now = (int)(room - 0.08); else if (room < now - 0.02) now = (int)(room + 0.02);
        if (now < 1) now = 1; if (now > multiplier) now = multiplier;
        if (now != s.chosen) { static int said = 0; if (said++ < 40) Log("fg: %d picture(s) a rendered frame (frame interval %.2f ms, ceiling %.0f a second)", now, pace * 1000.0, ceiling); s.chosen = now; }
        multiplier = now;
    } else s.chosen = multiplier;
    if (s.throttled.load() && multiplier > 1) s.chosen = multiplier = 1;
    // While pictures are made they are paced here, below the display's rate. A vertical sync asked for by the game or another plugin (High FPS Physics Fix does by
    // default) would make the rendered and the generated picture wait for a refresh each, and the game with them.
    if (multiplier > 1 && syncInterval && s.display.load() > 0) { static bool said = false; if (!said) { said = true; Log("fg: vertical sync (interval %u) is left out while pictures are generated: they are paced below the display's rate", syncInterval); } syncInterval = 0; }
    bool evaluate = multiplier > 1 && HaveFeature() && f.gameFrame && f.depth.texture && f.motion.texture;
    bool reset = f.reset || s.needReset;
    int generatedCount = evaluate && !reset ? multiplier - 1 : 0;
    if (!Begin(s.hostRing, s.hostList)) return E_FAIL;
    ID3D12GraphicsCommandList* l = s.hostList.Get();
    bool realWritten = false; int made = 0;
    if (evaluate) {
        Move(l, f.final.texture, f.final.state, kRead); Move(l, f.depth.texture, f.depth.state, kRead); Move(l, f.motion.texture, f.motion.state, kRead);
        Move(l, f.hudless.texture, f.hudless.state, kRead); Move(l, f.ui.texture, f.ui.state, kRead);
        const int calls = generatedCount ? generatedCount : 1;   // a reset frame is still evaluated once: it becomes the history of the next one
#ifdef F4FG_FSR
        if (s.fsr) { if (FfxRecord(l, f, s.interp[set][0].Get(), reset)) made = 1; else ++s.evaluateFailed; }
#endif
#ifndef F4DLSS_OFF
        if (!s.fsr) {
        NVSDK_NGX_DLSSG_Opt_Eval_Params o = {}; const Constants& c = f.constants;
        memcpy(o.cameraViewToClip, c.viewToClip, 64); memcpy(o.clipToCameraView, c.clipToView, 64); memcpy(o.clipToPrevClip, c.clipToPrevClip, 64); memcpy(o.prevClipToClip, c.prevClipToClip, 64);
        for (int i = 0; i < 4; ++i) o.clipToLensClip[i][i] = 1.0f;
        o.jitterOffset[0] = c.jitter[0]; o.jitterOffset[1] = c.jitter[1]; o.mvecScale[0] = c.mvecScale[0]; o.mvecScale[1] = c.mvecScale[1];
        for (int i = 0; i < 3; ++i) { o.cameraPos[i] = c.cameraPos[i]; o.cameraUp[i] = c.cameraUp[i]; o.cameraRight[i] = c.cameraRight[i]; o.cameraFwd[i] = c.cameraFwd[i]; }
        o.cameraNear = c.cameraNear; o.cameraFar = c.cameraFar; o.cameraFOV = c.cameraFov; o.cameraAspectRatio = c.cameraAspect;
        o.colorBuffersHDR = s.d.hdr; o.depthInverted = c.depthInverted; o.cameraMotionIncluded = c.cameraMotionIncluded; o.reset = reset;
        o.notRenderingGameFrames = false; o.orthoProjection = false; o.motionVectorsInvalidValue = 0; o.motionVectorsDilated = false; o.menuDetectionEnabled = false;
        if (f.renderWidth && f.renderHeight) { o.mvecsSubrectSize.Width = f.renderWidth; o.mvecsSubrectSize.Height = f.renderHeight; o.depthSubrectSize.Width = f.renderWidth; o.depthSubrectSize.Height = f.renderHeight; }
        o.multiFrameCount = (unsigned)calls;
        for (int i = 0; i < calls; ++i) {
            NVSDK_NGX_D3D12_DLSSG_Eval_Params e = {}; e.pBackbuffer = f.final.texture; e.pDepth = f.depth.texture; e.pMVecs = f.motion.texture;
            e.pHudless = f.hudless.texture; e.pUI = f.ui.texture; e.pOutputInterpFrame = s.interp[set][i].Get();
            e.pOutputRealFrame = (i == 0 && generatedCount) ? s.real[set].Get() : nullptr;
            o.multiFrameIndex = (unsigned)(i + 1);
            NVSDK_NGX_Result r = NGX_D3D12_EVALUATE_DLSSG(l, s.feature, s.params, &e, &o);
            if (NVSDK_NGX_FAILED(r)) { if (s.evaluateFailed++ < 5) Log("fg: evaluate %d of %d failed, 0x%08x", i + 1, calls, (unsigned)r); break; }
            ++made; if (e.pOutputRealFrame) realWritten = true;
        }
        }
#endif
        if (made < calls) { generatedCount = 0; s.needReset = true; } else s.needReset = false;
        Move(l, f.final.texture, kRead, f.final.state); Move(l, f.depth.texture, kRead, f.depth.state); Move(l, f.motion.texture, kRead, f.motion.state);
        Move(l, f.hudless.texture, kRead, f.hudless.state); Move(l, f.ui.texture, kRead, f.ui.state);
    } else s.needReset = true;   // history broken: the next evaluated frame generates nothing
    if (!realWritten) {   // no generated frame: the rendered picture alone goes to the presenting thread
        Move(l, f.final.texture, f.final.state, D3D12_RESOURCE_STATE_COPY_SOURCE); Move(l, s.real[set].Get(), kWrite, D3D12_RESOURCE_STATE_COPY_DEST);
        l->CopyResource(s.real[set].Get(), f.final.texture);
        Move(l, f.final.texture, D3D12_RESOURCE_STATE_COPY_SOURCE, f.final.state); Move(l, s.real[set].Get(), D3D12_RESOURCE_STATE_COPY_DEST, kWrite);
    }
    if (s.presentFence) s.queue->Wait(s.presentFence.Get(), s.presentValue);   // the set written now was copied to the screen's buffers on the other queue
    UINT64 v = Run(s.hostRing, l); if (!v) return E_FAIL;
    if (evaluate) s.lastEval = v;
    s.prevJobFence = s.lastJobFence.load(); s.lastJobFence = v;
    const double apart = s.fill.load() > 0 && multiplier > 1 && ceiling > 0 && pace < 2 / ceiling ? 2 / ceiling : pace;   // (held to half of the display's rate: that far apart)
    { std::lock_guard<std::mutex> hold(s.lock); s.jobs.push_back({ set, v, generatedCount, apart > 0 ? apart : 1.0 / 60, syncInterval, f.tag, t, Now() }); ++s.unfinished; }
    s.wake.notify_one();
    s.evalMsSum += (Now() - t) * 1000.0; if (++s.evalMsCount >= 60) { s.evalMs = (s.evalMsSum - s.heldSum * 1000.0) / s.evalMsCount; s.heldMs = s.heldSum * 1000.0 / s.evalMsCount; s.startWaitMs = s.startWaitSum * 1000.0 / s.evalMsCount; s.startWaitSum = 0; s.evalMsSum = 0; s.heldSum = 0; s.evalMsCount = 0; }
    return s.presentResult.exchange(S_OK);
}

double FrameStart(bool justInTime)
{
    if (!s.up) return 0;
    const UINT64 before = s.prevJobFence.load(); if (!before || s.fence->GetCompletedValue() >= before) return 0;   // the card keeps up
    const double t = Now();
    { std::unique_lock<std::mutex> hold(s.lock); s.done.wait_for(hold, std::chrono::milliseconds(250), [] { return s.unfinished < kSets; }); }
    // The card is now on the frame handed over last, since about lastDone, and needs gpuBusy for it.
    if (justInTime && s.fence->GetCompletedValue() < s.lastJobFence.load()) { const double due = s.lastDone.load() + s.gpuBusy.load() - s.interval - 0.0015, left = due - Now(); if (left > 0 && left < 0.1) SleepUntil(due, s.hostTimer); }
    const double waited = Now() - t; s.softHeld = s.softHeld.load() + waited; s.startWaitSum += waited;
    return waited * 1000.0;
}

void GetStats(Stats* out)
{
    if (!out) return;
    out->hostFrames = s.hostFrames; out->presents = s.presents; out->generated = s.generated; out->evaluateFailed = s.evaluateFailed; out->presentFailed = s.presentFailed;
    { std::lock_guard<std::mutex> hold(s.blockLock); out->blocks = s.blockCount; out->blockMs = s.blockCount ? s.blockSum * 1000 / s.blockCount : 0; out->blockMost = s.blockMost * 1000; out->fenceMs = s.fenceCount ? s.fenceSum * 1000 / s.fenceCount : 0; s.blockSum = s.blockMost = s.fenceSum = 0; s.blockCount = s.fenceCount = 0; out->throttled = s.throttled.load(); }
    out->hostIntervalMs = s.interval * 1000.0; out->evalCpuMs = s.evalMs; out->heldMs = s.heldMs; out->multiplierNow = s.chosen; out->gpuFrameMs = s.gpuBusy.load() * 1000.0; out->startWaitMs = s.startWaitMs;
    { std::lock_guard<std::mutex> hold(s.delayLock); out->shownAfterMs = s.shownMs; out->firstAfterMs = s.firstMs; out->readyAfterMs = s.readyMs; }
}
unsigned PresentTimes(double* times, unsigned char* generated, unsigned capacity)
{
    std::lock_guard<std::mutex> hold(s.timesLock);
    size_t n = s.times.size() < capacity ? s.times.size() : capacity, from = s.times.size() - n;
    for (size_t i = 0; i < n; ++i) { if (times) times[i] = s.times[from + i]; if (generated) generated[i] = s.timesGenerated[from + i]; }
    return (unsigned)n;
}
void DebugLast(ID3D12Resource** generated, ID3D12Resource** rendered)
{
    if (generated) *generated = s.interp[s.lastSet][0].Get(); if (rendered) *rendered = s.real[s.lastSet].Get();
}

}   // namespace f4fg
#endif   // neither SDK
