// Included by f4rhi.cpp beside the upscalers. Neural rendering on NVIDIA cards (F4RHI_MOCHI with DLSS as the upscaler): NVIDIA's
// own network, run by NVIDIA's own software. Afterglow asks the driver's NGX for feature 18 through the public SDK, as it asks for
// DLSS; the network is the player's own nvngx_dlssnr.dll, beside the other files. NVIDIA's software decides whether it runs on
// the card: a "no" is shown in the window and left at that. (AMD cards: mochi/mochi.inl, with FSR.)
// NVIDIA has published no header for the feature. The parameter names are those the MIT licensed DLSSNR-AMD (mochizuki0323) answers to.
// NOT YET RUN ON AN NVIDIA CARD. F4RHI_NR_STANDIN=1..4 (tests, any card, with FSR): test/nr_standin.inl answers in NGX's place.
#include "nr_fit_cs.h"   // nr_blend.hlsl, by build.ps1
#include "nr_blend_cs.h"
namespace f4nr {
static std::atomic<const char*> told{ nullptr };   // why it does nothing, for the options window
static std::atomic<UINT64> askedAt{ 0 };           // the frame Record last ran in
#ifdef F4DLSS_OFF
static bool Testing() { return false; }
static void Record(const f4dlss::Inputs&, D3D12_RESOURCE_STATES, UINT64) { told = "This build of Afterglow was made without NVIDIA's part."; }
#else
enum { kFeature = 18 };   // NVSDK_NGX_Feature_Reserved18
// What is used of NGX, so that a test can put something else there.
struct Api {
    NVSDK_NGX_Result (*may)(ID3D12Device*, const wchar_t* folder, NVSDK_NGX_FeatureRequirement*);
    NVSDK_NGX_Result (*block)(NVSDK_NGX_Parameter**);
    NVSDK_NGX_Result (*create)(ID3D12GraphicsCommandList*, NVSDK_NGX_Parameter*, NVSDK_NGX_Handle**);
    NVSDK_NGX_Result (*run)(ID3D12GraphicsCommandList*, const NVSDK_NGX_Handle*, NVSDK_NGX_Parameter*);
    void (*release)(NVSDK_NGX_Handle*);
};
static NVSDK_NGX_Result May(ID3D12Device* device, const wchar_t* folder, NVSDK_NGX_FeatureRequirement* out)
{
    ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter> adapter;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter)))) return NVSDK_NGX_Result_Fail;
    NVSDK_NGX_FeatureCommonInfo info = {}; const wchar_t* paths[1] = { folder }; info.PathListInfo.Path = paths; info.PathListInfo.Length = 1;
    NVSDK_NGX_FeatureDiscoveryInfo q = {}; q.SDKVersion = NVSDK_NGX_Version_API; q.FeatureID = (NVSDK_NGX_Feature)kFeature; q.ApplicationDataPath = folder; q.FeatureInfo = &info;
    q.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id; q.Identifier.v.ProjectDesc = { "7d1c2b7e-6a54-4e0f-9b0e-f4a1c0de0001", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "0.1" };   // as in ProbeDlss
    return NVSDK_NGX_D3D12_GetFeatureRequirements(adapter.Get(), &q, out);
}
static const Api kNgx = { May, [](NVSDK_NGX_Parameter** p) { return NVSDK_NGX_D3D12_AllocateParameters(p); },
    [](ID3D12GraphicsCommandList* l, NVSDK_NGX_Parameter* p, NVSDK_NGX_Handle** h) { return NVSDK_NGX_D3D12_CreateFeature(l, (NVSDK_NGX_Feature)kFeature, p, h); },
    [](ID3D12GraphicsCommandList* l, const NVSDK_NGX_Handle* h, NVSDK_NGX_Parameter* p) { return NVSDK_NGX_D3D12_EvaluateFeature(l, h, p, nullptr); },
    [](NVSDK_NGX_Handle* h) { NVSDK_NGX_D3D12_ReleaseFeature(h); } };
#include "test/nr_standin.inl"
static int StandIn() { static int v = -1; if (v < 0) { char e[8] = {}; GetEnvironmentVariableA("F4RHI_NR_STANDIN", e, sizeof e); v = atoi(e); } return v; }
static bool Testing() { return StandIn() != 0; }

static const char* const kNoFile = "Put NVIDIA's nvngx_dlssnr.dll into Data\\F4SE\\Plugins\\Afterglow and start the game again.";
static const char* const kCard = "NVIDIA's software does not run this network on your graphics card.";
static const char* const kDriver = "NVIDIA's software asks for a newer graphics driver for this.";
static const char* const kWindows = "NVIDIA's software asks for a newer version of Windows for this.";
static const char* const kRefused = "NVIDIA's software could not start the network. Afterglow.log has the details.";
static const char* const kStopped = "NVIDIA's network stopped with an error. Switch this off and on to try again.";
static struct {
    const Api* api = nullptr; NVSDK_NGX_Parameter* block = nullptr; NVSDK_NGX_Handle* made = nullptr;
    UINT w = 0, h = 0, preset = 0;                              // the size and network `made` is for
    ComPtr<ID3D12Resource> full, given, answer; UINT64 last = 0, used = 0; bool fresh = true;
    ComPtr<ID3D12RootSignature> root; ComPtr<ID3D12PipelineState> fit, blend; ComPtr<ID3D12DescriptorHeap> heap; UINT at = 0;
    int asked = 0;                                              // 0 not yet, 1 may try, 2 no (why: told)
    bool resting = false; int bad = 0, slow = 0; double before = 0; float heavy = 0; long frames = 0;
} s;
static agmochi::Guard guard;   // as Mochi's: a game that ended while this was starting does not start it again by itself

static void Rest(const char* why) { told = why; s.resting = true; }
// Asked once: is the file there, and what does NVIDIA's software say about this card?
static void Ask(ID3D12Device* device)
{
    s.asked = 2; wchar_t own[MAX_PATH], file[MAX_PATH]; DWORD n = F4WhereW(F4Self(), own, MAX_PATH); while (n && own[n - 1] != L'\\') --n; if (n >= MAX_PATH) n = 0; own[n] = 0;
    const int stand = StandIn(); s.api = stand ? &standin::kApi : &kNgx; if (stand) Log("neural rendering: a stand-in answers in NVIDIA's place (test %d)", stand);
    if (!stand && (!n || _snwprintf_s(file, MAX_PATH, _TRUNCATE, L"%lsnvngx_dlssnr.dll", own) < 0 || !agmochi::There(file))) { Log("neural rendering: no nvngx_dlssnr.dll in %ls", own); Rest(kNoFile); return; }
    guard.Find(own, L"nr_starting.txt"); if (guard.old) { Rest(agmochi::kCrashed); return; }
    NVSDK_NGX_FeatureRequirement need = {}; const NVSDK_NGX_Result r = s.api->may(device, own, &need); need.MinOSVersion[sizeof need.MinOSVersion - 1] = 0;
    Log("neural rendering: NVIDIA's software was asked about it: 0x%08x, answer %u, least architecture 0x%x, least system %s", (unsigned)r, (unsigned)need.FeatureSupported, need.MinHWArchitecture, need.MinOSVersion);
    if (NVSDK_NGX_SUCCEED(r)) {   // a clear no is taken as one; no opinion (not present, not implemented): creating it will tell
        if (need.FeatureSupported & NVSDK_NGX_FeatureSupportResult_AdapterUnsupported) { Rest(kCard); return; }
        if (need.FeatureSupported & NVSDK_NGX_FeatureSupportResult_DriverVersionUnsupported) { Rest(kDriver); return; }
        if (need.FeatureSupported & NVSDK_NGX_FeatureSupportResult_OSVersionBelowMinimumSupported) { Rest(kWindows); return; }
    }
    const NVSDK_NGX_Result b = s.api->block(&s.block); if (NVSDK_NGX_FAILED(b) || !s.block) { Log("neural rendering: no parameters, 0x%08x", (unsigned)b); Rest(kRefused); return; }
    D3D12_DESCRIPTOR_HEAP_DESC h = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 64, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 }; D3D12_COMPUTE_PIPELINE_STATE_DESC c = {};
    HRESULT hr = device->CreateRootSignature(0, kNrBlendCs, sizeof kNrBlendCs, IID_PPV_ARGS(&s.root)); c.pRootSignature = s.root.Get();
    c.CS = { kNrFitCs, sizeof kNrFitCs }; if (SUCCEEDED(hr)) hr = device->CreateComputePipelineState(&c, IID_PPV_ARGS(&s.fit)); c.CS = { kNrBlendCs, sizeof kNrBlendCs }; if (SUCCEEDED(hr)) hr = device->CreateComputePipelineState(&c, IID_PPV_ARGS(&s.blend));
    if (SUCCEEDED(hr)) hr = device->CreateDescriptorHeap(&h, IID_PPV_ARGS(&s.heap)); if (FAILED(hr)) { Log("neural rendering: no shaders, 0x%08lx", hr); Rest(kRefused); return; }
    s.asked = 1;
}
static void Look(NVSDK_NGX_Parameter* p)   // the network's own settings, by the window's rows
{
    p->Set("DLSSNR.Intensity", 1.0f); p->Set("DLSSNR.Style", (unsigned)agmochi::Number("F4RHI_MOCHI_STYLE", 0, 0, 2)); p->Set("DLSSNR.LocalStructureStrength", agmochi::Number("F4RHI_MOCHI_STRUCTURE", 1, 0, 2));
    p->Set("DLSSNR.LocalToneStrength", agmochi::Number("F4RHI_MOCHI_TONE", 0.4f, 0, 2)); p->Set("DLSSNR.SkinStructureStrength", agmochi::Number("F4RHI_MOCHI_SKINSHAPE", -1, -1, 2));
    p->Set("DLSSNR.ControlMask", (ID3D12Resource*)nullptr); p->Set("DLSSNR.UseAutoMask", (unsigned)agmochi::Number("F4RHI_MOCHI_MASK", 1, 0, 1));
}
static void Region(NVSDK_NGX_Parameter* p, const char* what, UINT x, UINT y, UINT w, UINT h)
{
    char name[64]; sprintf_s(name, "DLSSNR.%sSubrectBaseX", what); p->Set(name, x); sprintf_s(name, "DLSSNR.%sSubrectBaseY", what); p->Set(name, y);
    sprintf_s(name, "DLSSNR.%sSubrectWidth", what); p->Set(name, w); sprintf_s(name, "DLSSNR.%sSubrectHeight", what); p->Set(name, h);
}
// The network for a size of its own: made on a list of its own, which the card has finished before it is used. `used`: the fence of the last list that held the old one.
static bool Make(ID3D12Device* device, const D3D12_RESOURCE_DESC& out, UINT w, UINT h, UINT preset)
{
    WaitForD3D12(s.used); if (g.fence12->GetCompletedValue() == ~0ull) return false;
    if (s.made) { s.api->release(s.made); s.made = nullptr; } s.full.Reset(); s.given.Reset(); s.answer.Reset();
    const auto make = [&](UINT x, UINT y, D3D12_RESOURCE_STATES state, ComPtr<ID3D12Resource>& to) {
        D3D12_HEAP_PROPERTIES heap = {}; heap.Type = D3D12_HEAP_TYPE_DEFAULT; heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = x; d.Height = y; d.DepthOrArraySize = d.MipLevels = 1; d.Format = out.Format; d.SampleDesc.Count = 1; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&to))); };
    if (!make((UINT)out.Width, out.Height, D3D12_RESOURCE_STATE_COPY_DEST, s.full) || ((w != out.Width || h != out.Height) && !make(w, h, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, s.given)) || !make(w, h, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, s.answer)) { Log("neural rendering: no room for its pictures"); return false; }
    ComPtr<ID3D12CommandAllocator> alloc; ComPtr<ID3D12GraphicsCommandList> list;
    if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))) || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&list)))) return false;
    NVSDK_NGX_Parameter* const p = s.block; const double t = NowMs();
    p->Set(NVSDK_NGX_Parameter_CreationNodeMask, 1u); p->Set(NVSDK_NGX_Parameter_VisibilityNodeMask, 1u); p->Set("DLSSNR.Enabled", 1u); p->Set("DLSSNR.Width", w); p->Set("DLSSNR.Height", h); p->Set("DLSSNR.Hint.Render.Preset", preset); p->Set("DLSSNR.UICorrection", 0u); Look(p);
    const NVSDK_NGX_Result r = s.api->create(list.Get(), p, &s.made); const bool closed = SUCCEEDED(list->Close());
    if (closed) { ID3D12CommandList* lists[] = { list.Get() }; subq::Execute(g.queue.Get(), 1, lists); const UINT64 v = ++g.fenceValue; subq::Signal(g.queue.Get(), g.fence12.Get(), v); WaitForD3D12(v); }
    Log("neural rendering: NVIDIA's network for %ux%u (picture %ux%u), network %s: 0x%08x, %.0f ms", w, h, (UINT)out.Width, out.Height, preset ? "large" : "NVIDIA's choice", (unsigned)r, NowMs() - t);
    if (NVSDK_NGX_FAILED(r) || !s.made || !closed) { s.made = nullptr;
        Rest(r == NVSDK_NGX_Result_FAIL_FeatureNotSupported ? kCard : r == NVSDK_NGX_Result_FAIL_OutOfDate ? kDriver : r == NVSDK_NGX_Result_FAIL_FeatureNotFound ? kNoFile : kRefused); return false; }
    s.w = w; s.h = h; s.preset = preset; s.fresh = true; return true;
}
static void Pass(ID3D12GraphicsCommandList* l, ID3D12PipelineState* with, ID3D12Resource* const (&from)[3], ID3D12Resource* to, const void* k)
{
    ID3D12Device* const device = g.device12.Get(); const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV), at = s.at++ % 16 * 4 * step;   // two passes a frame: eight frames
    D3D12_CPU_DESCRIPTOR_HANDLE c = s.heap->GetCPUDescriptorHandleForHeapStart(); c.ptr += at; D3D12_GPU_DESCRIPTOR_HANDLE t = s.heap->GetGPUDescriptorHandleForHeapStart(); t.ptr += at;
    D3D12_SHADER_RESOURCE_VIEW_DESC v = {}; v.Format = DXGI_FORMAT_R8G8B8A8_UNORM; v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; v.Texture2D.MipLevels = 1;
    for (ID3D12Resource* r : from) { device->CreateShaderResourceView(r, &v, c); c.ptr += step; }
    D3D12_UNORDERED_ACCESS_VIEW_DESC u = {}; u.Format = DXGI_FORMAT_R8G8B8A8_UNORM; u.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D; device->CreateUnorderedAccessView(to, nullptr, &u, c);
    ID3D12DescriptorHeap* const heaps = s.heap.Get(); const auto d = to->GetDesc(); l->SetDescriptorHeaps(1, &heaps); l->SetComputeRootSignature(s.root.Get()); l->SetPipelineState(with);
    l->SetComputeRoot32BitConstants(0, 7, k, 0); l->SetComputeRootDescriptorTable(1, t); l->Dispatch(((UINT)d.Width + 7) / 8, (d.Height + 7) / 8, 1);
}
// On the upscaler's list, right after it: in.output is the finished picture (writable), depth and motion are readable. Nothing is
// written to in.output unless the network's work was recorded. `previous`: the fence of the last list handed over.
static void Record(const f4dlss::Inputs& in, D3D12_RESOURCE_STATES read, UINT64 previous)
{
    askedAt = g_presentIndex + 1; s.used = previous;
    if (!EnvIs("F4RHI_MOCHI", "1")) { if (s.resting) { s.resting = false; s.heavy = 0; s.bad = 0; told = nullptr; if (guard.old) guard.Clear(); if (s.asked == 2 && s.api) s.asked = 0; } return; }
    if (in.hdr || HdrOutOn()) { told = "It works on a normal (SDR) picture only: HDR output is on."; return; }
    if (s.resting && !s.heavy) return;
    ID3D12Device* const device = g.device12.Get(); if (!s.asked) Ask(device); if (s.asked != 1) return;
    const auto out = in.output->GetDesc(); if (out.Format != DXGI_FORMAT_R8G8B8A8_UNORM && out.Format != DXGI_FORMAT_R8G8B8A8_TYPELESS) { told = "This picture format is not supported."; return; }
    const float strength = agmochi::Percent("F4RHI_MOCHI_STRENGTH", 1.0f, 0), scale = agmochi::Scale(); if (!strength || !in.renderW || !in.renderH) return;
    // the cut-off, as in mochi.inl: a card that is busy with one frame for a fifth of a second freezes the desktop with it
    const double now = NowMs(); const bool goesOn = g_presentIndex == s.last + 1; if (s.heavy) { if (s.heavy == scale) return; s.heavy = 0; s.resting = false; }
    s.slow = goesOn && now - s.before > 200 && !s.fresh ? s.slow + 1 : 0; s.before = now;
    if (s.slow >= 4) { s.slow = 0; s.heavy = scale; Log("neural rendering: cut off: four frames in a row took over 200 ms at %.0f %%", scale * 100); Rest("Too heavy for this card, so it stopped. Choose a lower Network resolution."); return; }
    const UINT w = (std::max)(64u, (UINT)(in.outW * scale + 0.5f) & ~1u), h = (std::max)(64u, (UINT)(in.outH * scale + 0.5f) & ~1u), ww = scale >= 1 ? in.outW : w, hh = scale >= 1 ? in.outH : h;
    const UINT preset = EnvIs("F4RHI_MOCHI_NETWORK", "1") ? 1 : 0; const auto had = s.full ? s.full->GetDesc() : D3D12_RESOURCE_DESC{};
    static bool proved = false; if (!proved) guard.Set();
    if (!s.made || s.w != ww || s.h != hh || s.preset != preset || had.Width != out.Width || had.Height != out.Height) if (!Make(device, out, ww, hh, preset)) { if (!s.resting) Rest(kRefused); guard.Clear(); return; }
    ID3D12GraphicsCommandList* const l = g.list.Get(); const auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, src = D3D12_RESOURCE_STATE_COPY_SOURCE, dst = D3D12_RESOURCE_STATE_COPY_DEST, look = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    const bool reset = !goesOn || s.fresh || in.reset; const UINT view = (UINT)agmochi::Number("F4RHI_MOCHI_VIEW", 0, 0, 3); const float neutral = view ? 0 : agmochi::Percent("F4RHI_MOCHI_NEUTRAL", 0.0f, 0);
    bool turned = false; if (neutral > 0) { Transition(in.output, write, look); Transition(s.full.Get(), dst, write); turned = agmochi::Neutral(l, in.output, s.full.Get(), neutral, reset); Transition(s.full.Get(), write, turned ? look : dst); Transition(in.output, look, write); }
    if (!turned) { Transition(in.output, write, src); l->CopyResource(s.full.Get(), in.output); Transition(s.full.Get(), dst, look); Transition(in.output, src, write); }
    struct { UINT w, h, view; float strength, detail, colour, limit; } k = { ww, hh, view, strength, agmochi::Number("F4RHI_MOCHI_DETAIL", 1, 0, 2), agmochi::Number("F4RHI_MOCHI_COLOUR", 0.3f, 0, 2), agmochi::Number("F4RHI_MOCHI_LIMIT", 4, 1, 8) };
    ID3D12Resource* given = s.full.Get(); if (s.given) { given = s.given.Get(); ID3D12Resource* const from[3] = { s.full.Get(), s.full.Get(), s.full.Get() }; Pass(l, s.fit.Get(), from, given, &k); Transition(given, write, look); }
    NVSDK_NGX_Parameter* const p = s.block; Look(p); p->Set("DLSSNR.Enabled", 1u); p->Set("DLSSNR.Reset", reset ? 1u : 0u); p->Set("DLSSNR.DepthInverted", in.depthInverted ? 1u : 0u);
    p->Set("DLSSNR.Color", given); p->Set("DLSSNR.Output", s.answer.Get()); p->Set("DLSSNR.Depth", in.depth); p->Set("DLSSNR.MVec", in.motion);
    Region(p, "Color", 0, 0, ww, hh); Region(p, "Output", 0, 0, ww, hh); Region(p, "Depth", in.baseX, in.baseY, in.renderW, in.renderH); Region(p, "MVec", in.baseX, in.baseY, in.renderW, in.renderH);
    p->Set("DLSSNR.MVecScaleX", in.mvScaleX); p->Set("DLSSNR.MVecScaleY", in.mvScaleY);   // stored value x scale: pixels of the region the vectors were drawn at
    g_gpuTime.Begin(l, "neural"); const NVSDK_NGX_Result r = s.api->run(l, s.made, p); g_gpuTime.End(l, "neural");
    if (NVSDK_NGX_SUCCEED(r)) {
        Transition(s.answer.Get(), write, look); k.w = (UINT)out.Width; k.h = out.Height; ID3D12Resource* const from[3] = { s.full.Get(), given, s.answer.Get() };
        Pass(l, s.blend.Get(), from, in.output, &k); Transition(s.answer.Get(), look, write);
        told = nullptr; s.bad = 0; s.last = g_presentIndex; s.fresh = false; if (!proved && ++guard.good >= 120) { proved = true; guard.Clear(); }
        if (++s.frames == 1) Log("neural rendering: NVIDIA's network runs at %ux%u for a picture of %ux%u; vectors and depth %ux%u, scale %.1f %.1f", ww, hh, in.outW, in.outH, in.renderW, in.renderH, in.mvScaleX, in.mvScaleY);
    } else { if (s.bad < 5) Log("neural rendering: evaluate failed, 0x%08x", (unsigned)r); if (++s.bad >= 5) { guard.Clear(); Rest(kStopped); } }
    if (s.given) Transition(given, look, write); Transition(s.full.Get(), look, dst);
}
#endif
}   // namespace f4nr
