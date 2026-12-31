// Included by f4rhi.cpp in the native FSR path. World frames only. HDR is bypassed.
#include "abi.h"
#include "neutral_see_cs.h"   // neutral.hlsl, by build.ps1
#include "neutral_cs.h"
namespace agmochi {
static std::atomic<const char*> told{ nullptr };   // why the pass does nothing, for the options window
static std::atomic<UINT64> askedAt{ 0 };           // the frame Record last ran in
// What Prepare (at startup) and Record (in play) share: the companion, and the scratch picture the network was made for.
static struct { ID3D12Device* device = nullptr; Route route = Route(0); RecordFn fn = nullptr; ProgressFn progress = nullptr; ComPtr<ID3D12Resource> scratch; } opened;
static Route Select(ID3D12Device* device)
{
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 d = {};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
        FAILED(factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter))) ||
        FAILED(adapter->GetDesc1(&d)) || d.VendorId != 0x1002) return Route(0);
    // Desktop Navi 31/32/33 and 44/48. Unknown IDs stay on the regular renderer.
    Route linuxRoute;
    switch (d.DeviceId) {
    case 0x744c: case 0x747e: case 0x7480: linuxRoute = Proton3; break;
    case 0x7550: case 0x7551: case 0x7590: linuxRoute = Proton4; break;
    default: Log("Mochi: AMD device %04x outside the supported device list", d.DeviceId); return Route(0);
    }
    return GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") ? linuxRoute : Windows;
}

static RecordFn Load(Route route)
{
    if (!route) { Log("Mochi: unsupported adapter, keeping FSR"); return nullptr; }
    wchar_t path[MAX_PATH];
    DWORD n = F4WhereW(F4Self(), path, MAX_PATH);
    if (!n || n >= MAX_PATH) { Log("Mochi: plugin path unavailable"); return nullptr; }
    while (n && path[n-1] != L'\\') --n;
    const wchar_t* folder = route == Windows ? L"windows" :
                             route == Proton3 ? L"proton-rdna3" : L"proton-rdna4";
    if (!n || _snwprintf_s(path+n, MAX_PATH-n, _TRUNCATE, L"Mochi\\%ls\\AfterglowMochi.dll", folder) < 0) {
        Log("Mochi: plugin path too long"); return nullptr;
    }
    const wchar_t* model = route == Proton3 ? L"dlssnr-small.bin" : L"CC_SMALL_FP8.bin";
    wchar_t data[MAX_PATH];
    for (const wchar_t* asset : {model, L"shaders\\shader-constants.txt", L"shaders\\wilsjo2\\wilsjo2_encode.spv",
                                 L"shaders\\wilsjo2\\wilsjo2_resolve.spv"}) {
        if (_snwprintf_s(data, MAX_PATH, _TRUNCATE, L"%.*lsMochi\\%ls\\dlssnr-amd\\%ls",
                         int(n), path, folder, asset) < 0) {
            Log("Mochi: data path too long"); return nullptr;
        }
        WIN32_FILE_ATTRIBUTE_DATA info = {};
        if (!GetFileAttributesExW(data, GetFileExInfoStandard, &info) ||
            (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !(info.nFileSizeHigh || info.nFileSizeLow)) {
            Log("Mochi: missing or empty %ls, keeping FSR", data); return nullptr;
        }
    }
    HMODULE h = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!h) { const DWORD error = GetLastError(); Log("Mochi: cannot load %ls (error %lu), keeping FSR", path, error); return nullptr; }
    auto fn = reinterpret_cast<RecordFn>(GetProcAddress(h, "AfterglowMochiRecordV2"));
    if (!fn) { Log("Mochi: wrong companion version, keeping FSR"); FreeLibrary(h); return nullptr; }
    // Keep this module resident. Mochi can have outstanding GPU work and asynchronous network creation.
    opened.progress = reinterpret_cast<ProgressFn>(GetProcAddress(h, "AfterglowMochiProgress"));
    Log("Mochi: loaded %ls", path);
    return fn;
}

static float Number(const char* key, float fallback, float lo, float hi)
{
    char value[f4opt::VALUE] = {};
    const DWORD n = f4opt::Env(key, value, sizeof value);
    if (!n || n >= sizeof value) return fallback;
    char* end;
    const double v = strtod(value, &end);
    return end != value && !*end && v >= lo && v <= hi ? float(v) : fallback;
}

static float Percent(const char* key, float fallback, float minimum)
{
    char value[f4opt::VALUE] = {};
    const DWORD n = f4opt::Env(key, value, sizeof value);
    if (!n || n >= sizeof value) return fallback;
    char* end;
    const double v = strtod(value, &end);
    return end != value && !*end && v >= minimum && v <= 100 ? float(v * 0.01) : fallback;
}

// The size the network works at: "Full size after upscaling" is the whole picture in one pass.
static bool Full() { return EnvIs("F4RHI_MOCHI_FULL", "1"); }
static float Scale() { return Full() ? 1.0f : Percent("F4RHI_MOCHI_SCALE", 0.6f, 25); }

// The network's own settings, by the window's rows.
static void Style(Frame& f)
{
    f.network = unsigned(Number("F4RHI_MOCHI_NETWORK", 0, 0, 1)); f.style = unsigned(Number("F4RHI_MOCHI_STYLE", 0, 0, 2)); f.fast = unsigned(Number("F4RHI_MOCHI_FAST", 1, 0, 3)); f.passes = Full() && !f.fast ? 1 : unsigned(Number("F4RHI_MOCHI_PASSES", 2, 1, 3));
    f.enlarge = unsigned(Number("F4RHI_MOCHI_ENLARGE", 1, 0, 3)); f.view = unsigned(Number("F4RHI_MOCHI_VIEW", 0, 0, 3));
    f.mask = unsigned(Number("F4RHI_MOCHI_MASK", 1, 0, 1));
    f.structure = Number("F4RHI_MOCHI_STRUCTURE", 1, 0, 2); f.tone = Number("F4RHI_MOCHI_TONE", 0.4f, 0, 2);
    f.skinStructure = Number("F4RHI_MOCHI_SKINSHAPE", -1, -1, 2);
    f.detail = Number("F4RHI_MOCHI_DETAIL", 1, 0, 2); f.colour = Number("F4RHI_MOCHI_COLOUR", 0.3f, 0, 2);
    f.limit = Number("F4RHI_MOCHI_LIMIT", 4, 1, 8); f.history = Number("F4RHI_MOCHI_HISTORY", 100, 0, 100) * 0.01f;
    f.skinDetail = Number("F4RHI_MOCHI_SKIN_DETAIL", 0, 0, 1); f.skinColour = Number("F4RHI_MOCHI_SKIN_COLOUR", 0, 0, 1);
    f.worldDetail = Number("F4RHI_MOCHI_WORLD_DETAIL", 1, 0, 1); f.worldColour = Number("F4RHI_MOCHI_WORLD_COLOUR", 1, 0, 1);
}

// "Neutral colours": the picture the network is given, without the weather's tint and darkness (neutral.hlsl). In place of
// the plain copy into the scratch picture; `in` is readable for compute, `out` writable. False: nothing was recorded.
static bool Neutral(ID3D12GraphicsCommandList* l, ID3D12Resource* in, ID3D12Resource* out, float strength, bool cut)
{
    static struct { ID3D12Device* device = nullptr; ComPtr<ID3D12RootSignature> root; ComPtr<ID3D12PipelineState> see, turn; ComPtr<ID3D12DescriptorHeap> heap; ComPtr<ID3D12Resource> seen; UINT at = 0; UINT64 last = 0; double before = 0; } s;
    ID3D12Device* const device = g.device12.Get(); const auto id = in->GetDesc(), od = out->GetDesc(); enum { kKept = 8 };
    if (s.device != device) {
        s = {}; s.device = device; D3D12_DESCRIPTOR_HEAP_DESC h = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2 * kKept, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE, 0 };
        D3D12_HEAP_PROPERTIES heap = {}; heap.Type = D3D12_HEAP_TYPE_DEFAULT; heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = 32; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        D3D12_COMPUTE_PIPELINE_STATE_DESC c = {}; HRESULT hr = device->CreateRootSignature(0, kNeutralCs, sizeof kNeutralCs, IID_PPV_ARGS(&s.root)); c.pRootSignature = s.root.Get();
        c.CS = { kNeutralSeeCs, sizeof kNeutralSeeCs }; if (SUCCEEDED(hr)) hr = device->CreateComputePipelineState(&c, IID_PPV_ARGS(&s.see)); c.CS = { kNeutralCs, sizeof kNeutralCs }; if (SUCCEEDED(hr)) hr = device->CreateComputePipelineState(&c, IID_PPV_ARGS(&s.turn));
        if (SUCCEEDED(hr)) hr = device->CreateDescriptorHeap(&h, IID_PPV_ARGS(&s.heap)); if (SUCCEEDED(hr)) hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&s.seen));
        if (FAILED(hr)) s.seen.Reset(); Log("Mochi: neutral colours: %s (0x%08lx)", s.seen ? "ready" : "not available", hr);
    }
    if (!s.seen || (id.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)) return false;
    const DXGI_FORMAT format = id.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS ? DXGI_FORMAT_R8G8B8A8_UNORM : id.Format;
    const double now = NowMs(); const bool fresh = cut || s.last + 1 != g_presentIndex; const float follow = float(1 - exp(-(std::min)(now - s.before, 100.0) / 600)); s.last = g_presentIndex; s.before = now;
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV), at = s.at++ % kKept * 2 * step;   // (as many lists as f4fg.cpp's HudOver allows for)
    D3D12_CPU_DESCRIPTOR_HANDLE c = s.heap->GetCPUDescriptorHandleForHeapStart(); c.ptr += at; D3D12_GPU_DESCRIPTOR_HANDLE t = s.heap->GetGPUDescriptorHandleForHeapStart(); t.ptr += at;
    D3D12_SHADER_RESOURCE_VIEW_DESC v = {}; v.Format = format; v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D; v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; v.Texture2D.MipLevels = 1; device->CreateShaderResourceView(in, &v, c); c.ptr += step;
    D3D12_UNORDERED_ACCESS_VIEW_DESC u = {}; u.Format = format; u.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D; device->CreateUnorderedAccessView(out, nullptr, &u, c);
    struct { UINT w, h, reset; float follow, strength; } k = { (UINT)id.Width, id.Height, fresh, follow, strength }; ID3D12DescriptorHeap* const heaps = s.heap.Get();
    l->SetDescriptorHeaps(1, &heaps); l->SetComputeRootSignature(s.root.Get()); l->SetComputeRoot32BitConstants(0, 5, &k, 0); l->SetComputeRootDescriptorTable(1, t); l->SetComputeRootUnorderedAccessView(2, s.seen->GetGPUVirtualAddress());
    D3D12_RESOURCE_BARRIER b = {}; b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; b.UAV.pResource = s.seen.Get();
    l->ResourceBarrier(1, &b); l->SetPipelineState(s.see.Get()); l->Dispatch(1, 1, 1); l->ResourceBarrier(1, &b);
    l->SetPipelineState(s.turn.Get()); l->Dispatch((k.w + 7) / 8, (k.h + 7) / 8, 1); b.UAV.pResource = out; l->ResourceBarrier(1, &b);
    return od.Width == id.Width && od.Height == id.Height;
}

// This runs on the same thread and queue as FsrNative. The only image the companion may write
// is a scratch texture. Commit the result only when the whole pass was recorded successfully.
static void Record(const f4dlss::Inputs& in, D3D12_RESOURCE_STATES read, UINT64 previousFence)
{
    static struct {
        ID3D12Device* device = nullptr;
        Route route = Route(0);
        RecordFn fn = nullptr;
        ComPtr<ID3D12Resource> scratch;
        UINT64 last = 0;
        UINT width = 0, height = 0;
        float strength = 0, scale = 0;
        bool skin = false, history = false, stopped = false;
        int reported = -2;
        double before = 0; int slow = 0; float heavy = 0, load = 0;   // the cut-off
    } s;
    askedAt = g_presentIndex + 1;
    if (s.stopped) { if (s.fn || EnvIs("F4RHI_MOCHI", "1")) return; s.stopped = false; s.reported = -2; told = nullptr; }   // (files that were missing are looked for again once it has been switched off)
    const bool continuity = s.history && g_presentIndex == s.last + 1;
    s.history = false;
    if (!EnvIs("F4RHI_MOCHI", "1")) { s.heavy = 0; s.slow = 0; return; }
    if (in.hdr || HdrOutOn() || in.mvJittered || !in.renderW || !in.renderH) {
        if (s.reported != -3) Log("Mochi: requires an SDR frame and unjittered motion, keeping FSR");
        told = "It works on a normal (SDR) picture only: HDR output is on."; s.reported = -3; return;
    }
    const float strength = Percent("F4RHI_MOCHI_STRENGTH", 1.0f, 0);
    if (!strength) return;
    const float scale = Scale();
    // The cut-off: a card that is busy with one frame for a fifth of a second freezes the whole desktop with it. Four such
    // frames in a row with the network at work, and it rests until its size or passes are changed or it is switched off and on.
    const float load = scale * scale * (Full() || !EnvIs("F4RHI_MOCHI_FAST", "0") ? 1 : Number("F4RHI_MOCHI_PASSES", 2, 1, 3)); const double now = NowMs(); static const float limit = Number("F4RHI_MOCHI_CUT", 200, 5, 10000);   // milliseconds
    if (s.heavy > 0) { if (load == s.heavy) return; s.heavy = 0; }
    s.slow = continuity && now - s.before > limit && load == s.load ? s.slow + 1 : 0; if (s.slow) Log("Mochi: a slow frame, %.0f ms (%d in a row)", now - s.before, s.slow); s.before = now; s.load = load;
    if (s.slow >= 4) {
        s.slow = 0; s.heavy = load; s.reported = -2; told = "Too heavy for this card: switched off by itself. Choose a lower Network resolution or fewer Passes.";
        Log("Mochi: cut off: four frames in a row took over %.0f ms at %.0f %% and %.1f times the work of one full pass", limit, scale * 100, load); return;
    }
    const bool skin = EnvIs("F4RHI_MOCHI_SKIN", "1");
    ID3D12Device* device = g.device12.Get();
    if (!s.fn) {
        if (!opened.fn) { opened.device = device; opened.route = Select(device); opened.fn = Load(opened.route); }
        s.device = opened.device; s.route = opened.route; s.fn = opened.fn; s.scratch = std::move(opened.scratch);
        if (!s.fn) { s.stopped = true; told = s.route ? "The Mochi add-on files are missing or do not fit. See README, Neural rendering." : "This graphics card is not one Mochi supports."; return; }
    }
    if (device != s.device) { Log("Mochi: device changed, restart required"); s.stopped = true; return; }

    auto desc = in.output->GetDesc();
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.SampleDesc.Count != 1 ||
        desc.MipLevels != 1 || desc.DepthOrArraySize != 1 || desc.Width != in.outW || desc.Height != in.outH) return;
    for (auto* guide : {in.depth, in.motion}) {
        const auto gd = guide->GetDesc();
        if (UINT64(in.baseX) + in.renderW > gd.Width || UINT64(in.baseY) + in.renderH > gd.Height) return;
    }
    const auto old = s.scratch ? s.scratch->GetDesc() : D3D12_RESOURCE_DESC{};
    const bool resize = desc.Width != old.Width || desc.Height != old.Height || desc.Format != old.Format;
    if (resize) {
        if (s.scratch) {
            WaitForD3D12(previousFence);
            const auto done = g.fence12->GetCompletedValue();
            if (done < previousFence || done == ~0ull) { s.stopped = true; Log("Mochi: resize fence failed"); return; }
            s.scratch.Reset();
        }
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        desc.Alignment = 0;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        D3D12_HEAP_PROPERTIES heap = {};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        const HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&s.scratch));
        if (FAILED(hr)) { Log("Mochi: scratch allocation failed (0x%08lx), keeping FSR", hr); s.stopped = true; return; }
    }
    const bool reset = !continuity || resize || in.reset || s.width != in.renderW || s.height != in.renderH ||
                       strength != s.strength || scale != s.scale || skin != s.skin;
    Frame f = { sizeof(Frame), s.route, device, g.list.Get(), s.scratch.Get(), in.motion, in.depth,
                unsigned(read), in.baseX, in.baseY, in.renderW, in.renderH, unsigned(in.depthInverted),
                unsigned(reset), unsigned(skin), in.mvScaleX / in.renderW, in.mvScaleY / in.renderH, scale, strength };
    Style(f);
    const auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    const auto src = D3D12_RESOURCE_STATE_COPY_SOURCE, dst = D3D12_RESOURCE_STATE_COPY_DEST;
    const float neutral = Percent("F4RHI_MOCHI_NEUTRAL", 0.0f, 0); const auto look = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    if (neutral > 0 && !f.view) {
        Transition(in.output, write, look); Transition(f.target, dst, write);
        const bool turned = Neutral(f.list, in.output, f.target, neutral, resize || in.reset); Transition(in.output, look, src);
        if (!turned) { Transition(f.target, write, dst); f.list->CopyResource(f.target, in.output); Transition(f.target, dst, write); }
    } else {
        Transition(in.output, write, src);
        f.list->CopyResource(f.target, in.output);
        Transition(f.target, dst, write);
    }
    char why[256] = {};
    const int result = s.fn(&f, why, sizeof why);
    why[sizeof why - 1] = 0;
    if (result == Recorded) {
        Transition(f.target, write, src);
        Transition(in.output, src, dst);
        f.list->CopyResource(in.output, f.target);
        Transition(in.output, dst, write);
        Transition(f.target, src, dst);
        told = nullptr; s.last = g_presentIndex; s.history = true;
        s.width = in.renderW; s.height = in.renderH;
        s.scale = scale; s.strength = strength; s.skin = skin;
    } else {
        Transition(f.target, write, dst);
        Transition(in.output, src, write);
        s.stopped = result != Skipped && result != Warming;
        told = s.stopped ? "Mochi stopped with an error; Afterglow.log says which. Restart to try again." : result == Warming ? "Getting the network ready..." : "Mochi skipped this frame.";
    }
    if (result != s.reported) {
        Log("Mochi: %s %s", result == Recorded ? "recorded" : result == Warming ? "warming up, keeping FSR" :
            result == Skipped ? "skipped, keeping FSR" : "stopped, keeping FSR", why);
        s.reported = result;
    }
}
// At startup, while the shaders are prepared (N11_SetAlsoPrepare): the network for this window size is asked for with an
// empty picture, so that it is there when the world comes. Called at every present. 0: nothing to do, 2: ready. Also with
// Mochi switched off, so that it can be switched on in play without a wait; only where the companion is installed and FSR
// is in use. 1: still being made. `skip`: the player does not want to wait; it goes on in the background.
static int Prepare(UINT w, UINT h, int skip, long* done, long* total)
{
    static bool over = false, ready = false; static ULONGLONG began = 0, asked = 0; static int skipped = 0;
    static ComPtr<ID3D12Resource> motion, depth; static ComPtr<ID3D12CommandAllocator> alloc; static ComPtr<ID3D12GraphicsCommandList> list; static UINT64 last = 0;
    if (over) return ready ? 2 : 0;
    const auto end = [&](const char* how) { over = true; if (began) Log("Mochi: the network at startup: %s after %.1f s", how, (GetTickCount64() - began) / 1000.0); return 0; };
    if (g_upscaler != 2 || !g_dlss || HdrOutOn()) return end("");
    if (skip) return end("not waited for");
    ID3D12Device* const device = g.device12.Get(); if (!device || !g.queue || !g.fence12 || w < 64 || h < 64) return 0;   // not yet
    const ULONGLONG now = GetTickCount64(); if (done) { unsigned a = 0, b = 0; if (opened.progress) opened.progress(&a, &b); *done = long(a); *total = long(b); }
    if (began && now - began > 180000) return end("not ready, no longer waited for");
    if (asked && now - asked < 100) return 1;
    asked = now;
    const auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    if (!began) {
        began = now; opened.device = device; opened.route = Select(device); opened.fn = Load(opened.route); if (!opened.fn) return end("no companion");
        const auto make = [&](UINT x, UINT y, DXGI_FORMAT format, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state, ComPtr<ID3D12Resource>& to) {
            D3D12_HEAP_PROPERTIES heap = {}; heap.Type = D3D12_HEAP_TYPE_DEFAULT; heap.CreationNodeMask = heap.VisibleNodeMask = 1;
            D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = x; d.Height = y; d.DepthOrArraySize = d.MipLevels = 1; d.Format = format; d.SampleDesc.Count = 1; d.Flags = flags;
            return SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, state, nullptr, IID_PPV_ARGS(&to))); };
        // (the game's picture under FSR is R8G8B8A8; should it be another one, the network is made again in the background)
        if (!make(w, h, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST, opened.scratch) ||
            !make(64, 64, DXGI_FORMAT_R16G16_FLOAT, D3D12_RESOURCE_FLAG_NONE, read, motion) || !make(64, 64, DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_FLAG_NONE, read, depth) ||
            FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))) ||
            FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&list))) || FAILED(list->Close())) { opened.scratch.Reset(); return end("no room"); }
    }
    if (g.fence12->GetCompletedValue() < last) return 1;
    if (FAILED(alloc->Reset()) || FAILED(list->Reset(alloc.Get(), nullptr))) return end("no command list");
    const auto turn = [&](D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) { D3D12_RESOURCE_BARRIER t = {}; t.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; t.Transition = { opened.scratch.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b }; list->ResourceBarrier(1, &t); };
    Frame f = { sizeof(Frame), opened.route, device, list.Get(), opened.scratch.Get(), motion.Get(), depth.Get(), unsigned(read), 0, 0, 64, 64, 1, 1,
                unsigned(EnvIs("F4RHI_MOCHI_SKIN", "1")), 1.0f / 64, 1.0f / 64, Scale(), 0.5f };
    Style(f); f.passes = 1; char why[256] = {}; turn(D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const int result = opened.fn(&f, why, sizeof why); why[sizeof why - 1] = 0;
    turn(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_DEST); if (FAILED(list->Close())) return end("the list did not close");
    ID3D12CommandList* lists[] = { list.Get() }; subq::Execute(g.queue.Get(), 1, lists); last = ++g.fenceValue; subq::Signal(g.queue.Get(), g.fence12.Get(), last);
    if (result == Recorded) { ready = true; end("ready"); return 2; }
    if (result == Warming) return 1;
    if (result == Skipped && ++skipped < 20) return 1;
    Log("Mochi: at startup: %s", why); return end("given up");
}
}
