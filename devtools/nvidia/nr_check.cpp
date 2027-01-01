// nr_check.exe: what an NVIDIA card says to Afterglow's two ways to neural rendering. Made for one run on a Windows PC; nothing is
// installed or changed. Needs beside it: nvngx_dlssnr.dll (NVIDIA's, the player's own) and picture.bmp (a game picture, 24 or 32 bit).
// 1. NVIDIA's own software (NGX feature 18, the calls of rhi/dlss/f4nr.inl): is it allowed on this card, can it be made, does it run?
//    answer.bmp is what the network made of the picture.
// 2. Mochi's shaders (Vulkan, VK_KHR_cooperative_matrix): which matrix sizes the card offers, and how wide its groups are.
// Everything is written to nr_check.txt.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <nvsdk_ngx.h>
#include <nvsdk_ngx_helpers.h>
#include <stdarg.h>
#include <stdio.h>
#include <string>
#include <vector>
using Microsoft::WRL::ComPtr;
static FILE* g_out; static void Say(const char* f, ...) { va_list a; va_start(a, f); char s[1024]; vsnprintf(s, sizeof s, f, a); va_end(a); puts(s); if (g_out) { fputs(s, g_out); fputc('\n', g_out); fflush(g_out); } }
static void NVSDK_CONV Heard(const char* m, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature) { std::string s = m ? m : ""; while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back(); Say("   NGX: %s", s.c_str()); }
struct Picture { UINT w = 0, h = 0; std::vector<unsigned char> px; };   // RGBA, top row first
static bool Load(const wchar_t* p, Picture& o) { FILE* f = _wfopen(p, L"rb"); if (!f) return false; BITMAPFILEHEADER a; BITMAPINFOHEADER b; bool ok = fread(&a, sizeof a, 1, f) == 1 && fread(&b, sizeof b, 1, f) == 1 && a.bfType == 0x4d42 && b.biWidth > 0 && b.biWidth < 8192 && abs(b.biHeight) < 8192 && b.biHeight && (b.biBitCount == 24 || b.biBitCount == 32);
    if (ok) { o.w = b.biWidth; o.h = abs(b.biHeight); const UINT n = b.biBitCount / 8, row = (o.w * n + 3) & ~3u; std::vector<unsigned char> in(row * (size_t)o.h); fseek(f, a.bfOffBits, SEEK_SET); ok = fread(in.data(), 1, in.size(), f) == in.size(); o.px.resize(o.w * (size_t)o.h * 4);
        for (UINT y = 0; y < o.h; ++y) for (UINT x = 0; x < o.w; ++x) { const unsigned char* s = &in[(b.biHeight > 0 ? o.h - 1 - y : y) * (size_t)row + x * n]; unsigned char* d = &o.px[(y * (size_t)o.w + x) * 4]; d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = 255; } } fclose(f); return ok; }
static void Save(const wchar_t* p, UINT w, UINT h, const unsigned char* px, UINT pitch) { FILE* f = _wfopen(p, L"wb"); if (!f) return; BITMAPFILEHEADER a = {}; BITMAPINFOHEADER b = { sizeof b, (LONG)w, -(LONG)h, 1, 32 }; a.bfType = 0x4d42; a.bfOffBits = sizeof a + sizeof b; a.bfSize = a.bfOffBits + w * h * 4; fwrite(&a, sizeof a, 1, f); fwrite(&b, sizeof b, 1, f);
    std::vector<unsigned char> r(w * 4); for (UINT y = 0; y < h; ++y) { const unsigned char* s = px + y * (size_t)pitch; for (UINT x = 0; x < w; ++x) { r[x * 4] = s[x * 4 + 2]; r[x * 4 + 1] = s[x * 4 + 1]; r[x * 4 + 2] = s[x * 4]; r[x * 4 + 3] = 255; } fwrite(r.data(), 1, r.size(), f); } fclose(f); }
static const wchar_t* Here() { static wchar_t d[MAX_PATH]; if (!d[0]) { DWORD n = GetModuleFileNameW(nullptr, d, MAX_PATH); while (n && d[n - 1] != L'\\') --n; d[n] = 0; } return d; }
static std::wstring At(const wchar_t* n) { return std::wstring(Here()) + n; }

static void Ngx()
{
    ComPtr<IDXGIFactory6> factory; ComPtr<IDXGIAdapter1> adapter, pick; if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) { Say("no DXGI"); return; }
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i) { DXGI_ADAPTER_DESC1 d; adapter->GetDesc1(&d); LARGE_INTEGER v = {}; adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &v);
        Say("card %u: %ls, vendor %04x, device %04x, %.1f GB, driver %u.%u.%u.%u", i, d.Description, d.VendorId, d.DeviceId, d.DedicatedVideoMemory / 1073741824.0, HIWORD(v.HighPart), LOWORD(v.HighPart), HIWORD(v.LowPart), LOWORD(v.LowPart)); if (!pick && d.VendorId == 0x10de) pick = adapter; }
    if (!pick) { Say("RESULT 1: no NVIDIA card was found"); return; }
    ComPtr<ID3D12Device> dev; if (FAILED(D3D12CreateDevice(pick.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&dev)))) { Say("RESULT 1: no Direct3D 12 device"); return; }
    const bool file = GetFileAttributesW(At(L"nvngx_dlssnr.dll").c_str()) != INVALID_FILE_ATTRIBUTES; Say("nvngx_dlssnr.dll beside this program: %s", file ? "yes" : "NO");
    NVSDK_NGX_FeatureCommonInfo info = {}; const wchar_t* paths[1] = { Here() }; info.PathListInfo.Path = paths; info.PathListInfo.Length = 1; info.LoggingInfo.LoggingCallback = Heard; info.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_ON;
    const char* const id = "7d1c2b7e-6a54-4e0f-9b0e-f4a1c0de0001"; NVSDK_NGX_FeatureDiscoveryInfo q = {}; q.SDKVersion = NVSDK_NGX_Version_API; q.FeatureID = (NVSDK_NGX_Feature)18; q.ApplicationDataPath = Here(); q.FeatureInfo = &info;
    q.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id; q.Identifier.v.ProjectDesc = { id, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "0.1" };
    NVSDK_NGX_FeatureRequirement need = {}; NVSDK_NGX_Result r = NVSDK_NGX_D3D12_GetFeatureRequirements(pick.Get(), &q, &need); need.MinOSVersion[254] = 0;
    Say("asked about feature 18: 0x%08x; supported %u (0 yes, 1 not present, 2 driver too old, 4 card, 8 Windows too old, 16 not implemented), least architecture 0x%x, least Windows %s", (unsigned)r, (unsigned)need.FeatureSupported, need.MinHWArchitecture, need.MinOSVersion);
    if (NVSDK_NGX_FAILED(r = NVSDK_NGX_D3D12_Init_with_ProjectID(id, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "0.1", Here(), dev.Get(), &info))) { Say("RESULT 1: NGX did not start, 0x%08x", (unsigned)r); return; }
    Picture pic; if (!Load(At(L"picture.bmp").c_str(), pic)) { Say("no picture.bmp: a plain one is used"); pic.w = 1280; pic.h = 720; pic.px.resize(1280 * 720 * 4); for (UINT i = 0; i < 1280 * 720; ++i) { pic.px[i * 4] = i % 1280 / 5; pic.px[i * 4 + 1] = i / 1280 / 3; pic.px[i * 4 + 2] = 90; pic.px[i * 4 + 3] = 255; } }
    ComPtr<ID3D12CommandQueue> queue; D3D12_COMMAND_QUEUE_DESC qd = {}; dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)); ComPtr<ID3D12CommandAllocator> alloc; dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc));
    ComPtr<ID3D12GraphicsCommandList> list; dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(&list)); ComPtr<ID3D12Fence> fence; dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)); UINT64 at = 0;
    const auto go = [&]() -> double { LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); list->Close(); ID3D12CommandList* l[] = { list.Get() }; QueryPerformanceCounter(&a); queue->ExecuteCommandLists(1, l); queue->Signal(fence.Get(), ++at); HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr); fence->SetEventOnCompletion(at, e); WaitForSingleObject(e, 60000); CloseHandle(e); QueryPerformanceCounter(&b); alloc->Reset(); list->Reset(alloc.Get(), nullptr); return (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart; };
    const auto tex = [&](DXGI_FORMAT f, bool uav, D3D12_RESOURCE_STATES s) { ComPtr<ID3D12Resource> t; D3D12_HEAP_PROPERTIES h = {}; h.Type = D3D12_HEAP_TYPE_DEFAULT; D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; d.Width = pic.w; d.Height = pic.h; d.DepthOrArraySize = d.MipLevels = 1; d.Format = f; d.SampleDesc.Count = 1; d.Flags = uav ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE; dev->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, s, nullptr, IID_PPV_ARGS(&t)); return t; };
    const UINT pitch = (pic.w * 4 + 255) & ~255u; const auto buffer = [&](D3D12_HEAP_TYPE k, D3D12_RESOURCE_STATES s) { ComPtr<ID3D12Resource> t; D3D12_HEAP_PROPERTIES h = {}; h.Type = k; D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = pitch * (UINT64)pic.h; d.Height = d.DepthOrArraySize = d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; dev->CreateCommittedResource(&h, D3D12_HEAP_FLAG_NONE, &d, s, nullptr, IID_PPV_ARGS(&t)); return t; };
    auto colour = tex(DXGI_FORMAT_R8G8B8A8_UNORM, true, D3D12_RESOURCE_STATE_COPY_DEST), answer = tex(DXGI_FORMAT_R8G8B8A8_UNORM, true, D3D12_RESOURCE_STATE_UNORDERED_ACCESS), depth = tex(DXGI_FORMAT_R32_FLOAT, true, D3D12_RESOURCE_STATE_COPY_DEST), motion = tex(DXGI_FORMAT_R16G16_FLOAT, true, D3D12_RESOURCE_STATE_COPY_DEST);
    auto up = buffer(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ), zero = buffer(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ), back = buffer(D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST); if (!colour || !answer || !depth || !motion || !up || !zero || !back) { Say("RESULT 1: no room for the pictures"); return; }
    unsigned char* m; up->Map(0, nullptr, (void**)&m); for (UINT y = 0; y < pic.h; ++y) memcpy(m + y * (size_t)pitch, &pic.px[y * (size_t)pic.w * 4], pic.w * 4); up->Unmap(0, nullptr);
    const auto put = [&](ID3D12Resource* from, ID3D12Resource* to, DXGI_FORMAT f) { D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = from; a.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; a.PlacedFootprint.Footprint = { f, pic.w, pic.h, 1, pitch }; b.pResource = to; list->CopyTextureRegion(&b, 0, 0, 0, &a, nullptr); D3D12_RESOURCE_BARRIER t = {}; t.Transition = { to, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE }; list->ResourceBarrier(1, &t); };
    zero->Map(0, nullptr, (void**)&m); for (size_t i = 0; i < pitch * (size_t)pic.h / 4; ++i) ((float*)m)[i] = 0.5f; put(up.Get(), colour.Get(), DXGI_FORMAT_R8G8B8A8_UNORM); put(zero.Get(), depth.Get(), DXGI_FORMAT_R32_FLOAT); go();
    memset(m, 0, pitch * (size_t)pic.h); zero->Unmap(0, nullptr); put(zero.Get(), motion.Get(), DXGI_FORMAT_R16G16_FLOAT); go();
    bool any = false;
    for (unsigned preset = 0; preset < 3; ++preset) {
        NVSDK_NGX_Parameter* p = nullptr; if (NVSDK_NGX_FAILED(r = NVSDK_NGX_D3D12_AllocateParameters(&p))) { Say("no parameters, 0x%08x", (unsigned)r); break; }
        p->Set("CreationNodeMask", 1u); p->Set("VisibilityNodeMask", 1u); p->Set("DLSSNR.Enabled", 1u); p->Set("DLSSNR.Width", pic.w); p->Set("DLSSNR.Height", pic.h); p->Set("DLSSNR.Hint.Render.Preset", preset); p->Set("DLSSNR.UICorrection", 0u);
        p->Set("DLSSNR.Intensity", 1.0f); p->Set("DLSSNR.Style", 0u); p->Set("DLSSNR.LocalStructureStrength", 1.0f); p->Set("DLSSNR.LocalToneStrength", 1.0f); p->Set("DLSSNR.SkinStructureStrength", -1.0f); p->Set("DLSSNR.ControlMask", (ID3D12Resource*)nullptr); p->Set("DLSSNR.UseAutoMask", 1u);
        NVSDK_NGX_Handle* h = nullptr; r = NVSDK_NGX_D3D12_CreateFeature(list.Get(), (NVSDK_NGX_Feature)18, p, &h); const double made = go(); Say("network %u (0 NVIDIA's choice, 1 large, 2 small) for %ux%u: made 0x%08x, %.0f ms", preset, pic.w, pic.h, (unsigned)r, made);
        if (NVSDK_NGX_SUCCEED(r) && h) {
            p->Set("DLSSNR.DepthInverted", 0u); p->Set("DLSSNR.Color", colour.Get()); p->Set("DLSSNR.Output", answer.Get()); p->Set("DLSSNR.Depth", depth.Get()); p->Set("DLSSNR.MVec", motion.Get()); p->Set("DLSSNR.MVecScaleX", 1.0f); p->Set("DLSSNR.MVecScaleY", 1.0f);
            for (const char* n : { "Color", "Output", "Depth", "MVec" }) { char k[64]; for (const char* e : { "BaseX", "BaseY" }) { sprintf_s(k, "DLSSNR.%sSubrect%s", n, e); p->Set(k, 0u); } sprintf_s(k, "DLSSNR.%sSubrectWidth", n); p->Set(k, pic.w); sprintf_s(k, "DLSSNR.%sSubrectHeight", n); p->Set(k, pic.h); }
            double ms = 0; for (int i = 0; i < 20 && NVSDK_NGX_SUCCEED(r); ++i) { p->Set("DLSSNR.Reset", i ? 0u : 1u); r = NVSDK_NGX_D3D12_EvaluateFeature(list.Get(), h, p, nullptr); const double t = go(); if (i >= 10) ms += t / 10; } Say("   it ran: 0x%08x, %.1f ms a picture", (unsigned)r, ms); const HRESULT gone = dev->GetDeviceRemovedReason(); if (FAILED(gone)) { Say("   the graphics card was reset, 0x%08lx", gone); return; }
            if (NVSDK_NGX_SUCCEED(r)) { D3D12_RESOURCE_BARRIER t = {}; t.Transition = { answer.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE }; list->ResourceBarrier(1, &t); D3D12_TEXTURE_COPY_LOCATION a = {}, b = {}; a.pResource = answer.Get(); b.pResource = back.Get(); b.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; b.PlacedFootprint.Footprint = { DXGI_FORMAT_R8G8B8A8_UNORM, pic.w, pic.h, 1, pitch };
                list->CopyTextureRegion(&b, 0, 0, 0, &a, nullptr); std::swap(t.Transition.StateBefore, t.Transition.StateAfter); list->ResourceBarrier(1, &t); go(); unsigned char* o; back->Map(0, nullptr, (void**)&o); double sum = 0; for (UINT y = 0; y < pic.h; ++y) for (UINT x = 0; x < pic.w * 4; ++x) sum += abs(o[y * (size_t)pitch + x] - pic.px[y * (size_t)pic.w * 4 + x]); Say("   it changed the picture by %.2f of 255 on average", sum / (pic.w * (double)pic.h * 3)); wchar_t name[32]; swprintf_s(name, L"answer%u.bmp", preset); Save(At(name).c_str(), pic.w, pic.h, o, pitch); back->Unmap(0, nullptr); any = true; }
            NVSDK_NGX_D3D12_ReleaseFeature(h);
        }
        NVSDK_NGX_D3D12_DestroyParameters(p);
    }
    NVSDK_NGX_D3D12_Shutdown1(dev.Get()); Say("RESULT 1: NVIDIA's own software %s on this card", any ? "RUNS the network" : "does NOT run the network");
}

// The few things of Vulkan that are needed, by the Khronos specification's numbers.
typedef unsigned u32; typedef void* H; struct ExtProp { char name[256]; u32 version; }; struct Mat { u32 sType; void* next; u32 m, n, k, a, b, c, r; u32 saturating; u32 scope; };
struct AppInfo { u32 sType; const void* next; const char* app; u32 av; const char* eng; u32 ev, api; }; struct InstInfo { u32 sType; const void* next; u32 flags; const AppInfo* app; u32 nl; const char* const* l; u32 ne; const char* const* e; };
static void Vulkan()
{
    HMODULE vk = LoadLibraryW(L"vulkan-1.dll"); auto get = vk ? (H(WINAPI*)(H, const char*))GetProcAddress(vk, "vkGetInstanceProcAddr") : nullptr; if (!get) { Say("RESULT 2: no Vulkan"); return; }
    AppInfo app = { 0, nullptr, "nr_check", 1, "", 1, (1u << 22) | (3u << 12) }; InstInfo ii = { 1, nullptr, 0, &app }; H inst = nullptr; auto create = (int(WINAPI*)(const InstInfo*, const void*, H*))get(nullptr, "vkCreateInstance"); if (!create || create(&ii, nullptr, &inst)) { Say("RESULT 2: no Vulkan 1.3"); return; }
    auto list = (int(WINAPI*)(H, u32*, H*))get(inst, "vkEnumeratePhysicalDevices"); auto prop2 = (void(WINAPI*)(H, void*))get(inst, "vkGetPhysicalDeviceProperties2"); auto exts = (int(WINAPI*)(H, const char*, u32*, ExtProp*))get(inst, "vkEnumerateDeviceExtensionProperties"); auto mats = (int(WINAPI*)(H, u32*, Mat*))get(inst, "vkGetPhysicalDeviceCooperativeMatrixPropertiesKHR");
    static const char* const type[] = { "float16", "float32", "float64", "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64" }; bool fits = false, seen = false; H d[8]; u32 n = 8; list(inst, &n, d);
    for (u32 i = 0; i < n; ++i) {
        struct Sub { u32 sType; void* next; u32 size, stages, ops, quad; } sub = { 1000094000, nullptr }; struct Size { u32 sType; void* next; u32 least, most, groups, stages; } size = { 1000225000, &sub }; alignas(8) unsigned char p[2048] = {}; *(u32*)p = 1000059001; *(void**)(p + 8) = &size; prop2(d[i], p); const u32* q = (const u32*)(p + 16);
        Say("Vulkan card %u: %s, vendor %04x, driver %u.%u.%u.%u, Vulkan %u.%u; groups of %u (%u to %u)", i, (const char*)(q + 5), q[2], q[1] >> 22, q[1] >> 14 & 255, q[1] >> 6 & 255, q[1] & 63, q[0] >> 22, q[0] >> 12 & 1023, sub.size, size.least, size.most);
        u32 ne = 0; exts(d[i], nullptr, &ne, nullptr); std::vector<ExtProp> e(ne); exts(d[i], nullptr, &ne, e.data()); bool has = false; for (auto& x : e) if (strstr(x.name, "cooperative") || strstr(x.name, "external_memory_win32") || strstr(x.name, "shader_float16") || strstr(x.name, "16bit_storage") || strstr(x.name, "subgroup_size") || strstr(x.name, "external_semaphore_win32")) { Say("   %s %u", x.name, x.version); has |= !strcmp(x.name, "VK_KHR_cooperative_matrix"); }
        const bool nv = q[2] == 0x10de; seen |= nv; if (!has || !mats) continue; u32 nm = 0; mats(d[i], &nm, nullptr); std::vector<Mat> ms(nm, Mat{ 1000506001 }); mats(d[i], &nm, ms.data());
        for (auto& x : ms) { Say("   matrices %ux%ux%u: %s %s %s -> %s%s, scope %u", x.m, x.n, x.k, type[x.a % 11], type[x.b % 11], type[x.c % 11], type[x.r % 11], x.saturating ? ", saturating" : "", x.scope); fits |= nv && x.m == 16 && x.n == 16 && x.k == 16 && !x.a && !x.b && !x.c && !x.r && x.scope == 3; }
    }
    Say("RESULT 2: %s", !seen ? "no NVIDIA card in Vulkan" : fits ? "the card offers the matrices Mochi's shaders are made of (16x16x16, float16)" : "the card does NOT offer the matrices Mochi's shaders are made of");
}
int main(int n, char** a)
{
    g_out = _wfopen(At(L"nr_check.txt").c_str(), L"w"); Say("nr_check, for Afterglow"); Vulkan(); Say(""); Ngx(); Say("\nDone. Please send nr_check.txt back, and the answer pictures if there are any."); if (g_out) fclose(g_out); if (n < 2) { puts("Press Enter to close."); getchar(); } return 0;
}
