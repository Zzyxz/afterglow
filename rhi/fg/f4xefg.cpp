// See f4xefg.h.
#include "f4xefg.h"
#include "f4xell.h"
#include <stdio.h>
#include <string.h>

namespace f4xefg {
static char g_why[200] = "not started";
const char* Why() { return g_why; }
}

#ifdef F4XESS_OFF
namespace f4xefg {
int Init(ID3D12Device*, void (*)(const char*)) { strcpy_s(g_why, "this build was made without the XeSS SDK"); return 0; }
HRESULT MakeSwapChain(IDXGIFactory2*, HWND, const DXGI_SWAP_CHAIN_DESC1*, ID3D12CommandQueue*, int, IDXGISwapChain3**) { return E_NOTIMPL; }
bool Active() { return false; }
bool Enable(bool) { return false; }
bool Enabled() { return false; }
bool SetPictures(int) { return false; }
bool Tag(unsigned, const Frame*) { return false; }
void Presented() {}
void GetStats(Stats* out) { *out = Stats(); }
void Shutdown() {}
}
#else
#include <xess_fg/xefg_swapchain_d3d12.h>
#include <xess_fg/xefg_swapchain_debug.h>

namespace f4xefg {

#define XEFG_FUNCTIONS(X) X(xefgSwapChainGetVersion) X(xefgSwapChainGetProperties) X(xefgSwapChainD3D12CreateContext) X(xefgSwapChainSetLoggingCallback) X(xefgSwapChainSetLatencyReduction) \
    X(xefgSwapChainD3D12InitFromSwapChainDesc) X(xefgSwapChainD3D12GetSwapChainPtr) X(xefgSwapChainSetEnabled) X(xefgSwapChainSetNumInterpolatedFrames) X(xefgSwapChainD3D12TagFrameResource) \
    X(xefgSwapChainTagFrameConstants) X(xefgSwapChainSetPresentId) X(xefgSwapChainGetLastPresentStatus) X(xefgSwapChainSetUiCompositionState) X(xefgSwapChainEnableDebugFeature) X(xefgSwapChainDestroy)
static struct {
#define X(f) decltype(&::f) f;
    XEFG_FUNCTIONS(X)
#undef X
} api;
static struct { xefg_swapchain_handle_t context = nullptr; bool chain = false, on = false; int most = 0, shown = 2; void (*log)(const char*) = nullptr; Stats stats; int saidTag = 0; } s;
static void Say(const char* format, ...) { if (!s.log) return; char t[500]; va_list a; va_start(a, format); vsnprintf(t, sizeof t, format, a); va_end(a); s.log(t); }
static void Message(const char* text, xefg_swapchain_logging_level_t, void*) { static int said = 0; if (said++ < 60) Say("XeSS-FG: %s", text ? text : ""); }
static bool Is(const char* name, char value) { char e[8]; return GetEnvironmentVariableA(name, e, sizeof e) && e[0] == value; }

static bool Load()
{
    if (api.xefgSwapChainDestroy) return true;
    wchar_t path[MAX_PATH]; HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&Load), &self);
    DWORD n = F4WhereW(self, path, MAX_PATH); while (n && path[n - 1] != L'\\') --n; path[n] = 0;
    if (n + 20 >= MAX_PATH) { strcpy_s(g_why, "the folder's path is too long"); return false; }
    wcscat_s(path, L"libxess_fg.dll");   // a full path: never one from elsewhere on the search path
    const HMODULE m = LoadLibraryW(path);
    if (!m) { const DWORD e = GetLastError(); snprintf(g_why, sizeof g_why, e == ERROR_MOD_NOT_FOUND ? "libxess_fg.dll is not in Afterglow's folder, or Microsoft's Visual C++ runtime is missing (error %lu)" : "libxess_fg.dll does not load (error %lu)", e); return false; }
    bool all = true;
#define X(f) api.f = reinterpret_cast<decltype(api.f)>(GetProcAddress(m, #f)); all = all && api.f;
    XEFG_FUNCTIONS(X)
#undef X
    if (!all) { api.xefgSwapChainDestroy = nullptr; strcpy_s(g_why, "libxess_fg.dll lacks an entry point (another version of it?)"); return false; }
    return true;
}

int Init(ID3D12Device* device, void (*log)(const char*))
{
    s.log = log; if (s.context) return s.most;
    if (!device) { strcpy_s(g_why, "no Direct3D 12 device"); return 0; }
    // XeLL first: Intel's frame generation does nothing without it, and its file is the smaller one
    if (const int r = f4xell::Init(device, true)) { snprintf(g_why, sizeof g_why, r == -100 ? "libxell.dll is not in Afterglow's folder" : "XeLL (Intel's low latency) does not start (%d)", r); return 0; }
    if (!Load()) return 0;
    xefg_swapchain_version_t v = {}; api.xefgSwapChainGetVersion(&v);
    xefg_swapchain_handle_t c = nullptr; int r = (int)api.xefgSwapChainD3D12CreateContext(device, &c);
    if (r < 0 || !c) { snprintf(g_why, sizeof g_why, r == XEFG_SWAPCHAIN_RESULT_ERROR_UNSUPPORTED_DRIVER ? "it needs a newer graphics driver (%d)" : r == XEFG_SWAPCHAIN_RESULT_ERROR_UNSUPPORTED_DEVICE ? "this card cannot run it: it needs shader model 6.4 (%d)" : "no context (%d)", r); return 0; }
    s.context = c; api.xefgSwapChainSetLoggingCallback(c, Is("F4RHI_XESS_CHECK", '1') ? XEFG_SWAPCHAIN_LOGGING_LEVEL_DEBUG : XEFG_SWAPCHAIN_LOGGING_LEVEL_WARNING, Message, nullptr);
    if ((r = (int)api.xefgSwapChainSetLatencyReduction(c, f4xell::S().context)) < 0) { snprintf(g_why, sizeof g_why, "it refuses XeLL (%d)", r); Shutdown(); return 0; }
    xefg_swapchain_properties_t p = {}; api.xefgSwapChainGetProperties(c, &p); s.most = 1 + (int)(p.maxSupportedInterpolations < 1 ? 1 : p.maxSupportedInterpolations > 3 ? 3 : p.maxSupportedInterpolations);
    Say("XeSS-FG %u.%u.%u: up to %d pictures shown a rendered frame on this card", v.major, v.minor, v.patch, s.most); g_why[0] = 0; return s.most;
}

HRESULT MakeSwapChain(IDXGIFactory2* factory, HWND window, const DXGI_SWAP_CHAIN_DESC1* desc, ID3D12CommandQueue* queue, int most, IDXGISwapChain3** out)
{
    *out = nullptr; if (!s.context || s.chain) return E_FAIL;
    xefg_swapchain_d3d12_init_params_t p = {}; p.maxInterpolatedFrames = (uint32_t)((most < 2 ? 2 : most > s.most ? s.most : most) - 1); p.uiMode = XEFG_SWAPCHAIN_UI_MODE_AUTO;
    DXGI_SWAP_CHAIN_FULLSCREEN_DESC full = {}; full.Windowed = TRUE;
    int r = (int)api.xefgSwapChainD3D12InitFromSwapChainDesc(s.context, window, desc, &full, queue, factory, &p);
    if (r >= 0) { s.chain = true; r = (int)api.xefgSwapChainD3D12GetSwapChainPtr(s.context, __uuidof(IDXGISwapChain3), reinterpret_cast<void**>(out)); }
    if (r < 0 || !*out) { snprintf(g_why, sizeof g_why, "no swap chain of its own (%d)", r); return E_FAIL; }
    s.shown = (int)p.maxInterpolatedFrames + 1;
    // The interface: Intel's advice is to let the network move it with the rest. F4RHI_XEFG_UI=1: taken from the finished picture and laid over the generated one instead.
    if (Is("F4RHI_XEFG_UI", '1')) { api.xefgSwapChainSetUiCompositionState(s.context, XEFG_SWAPCHAIN_UI_COMPOSITION_STATE_ENABLED); Say("XeSS-FG: the interface is laid over the generated pictures (F4RHI_XEFG_UI=1)"); }
    // F4RHI_XEFG_SHOW (tests): 1 only generated pictures, 2 generated ones marked, 3 both
    char e[8]; const int show = GetEnvironmentVariableA("F4RHI_XEFG_SHOW", e, sizeof e) ? atoi(e) : 0;
    if (show & 1) { api.xefgSwapChainEnableDebugFeature(s.context, XEFG_SWAPCHAIN_DEBUG_FEATURE_SHOW_ONLY_INTERPOLATION, 1, nullptr); api.xefgSwapChainEnableDebugFeature(s.context, XEFG_SWAPCHAIN_DEBUG_FEATURE_PRESENT_FAILED_INTERPOLATION, 1, nullptr); }
    if (show & 2) api.xefgSwapChainEnableDebugFeature(s.context, XEFG_SWAPCHAIN_DEBUG_FEATURE_TAG_INTERPOLATED_FRAMES, 1, nullptr);
    return S_OK;
}

bool Active() { return s.chain; }
bool Enabled() { return s.on; }
bool Enable(bool on)
{
    if (!s.chain) return false; if (on == s.on) return true;
    const int r = (int)api.xefgSwapChainSetEnabled(s.context, on ? 1 : 0);
    if (r < 0) { static int said = 0; if (said++ < 5) Say("XeSS-FG: switching %s -> %d", on ? "on" : "off", r); return false; }
    s.on = on; return true;
}
bool SetPictures(int shown)
{
    if (!s.chain || shown < 2 || shown == s.shown) return s.chain;
    const int r = (int)api.xefgSwapChainSetNumInterpolatedFrames(s.context, (uint32_t)(shown - 1)); if (r < 0) { Say("XeSS-FG: %d pictures a frame -> %d", shown, r); return false; }
    s.shown = shown; return true;
}

bool Tag(unsigned id, const Frame* f)
{
    if (!s.chain) return false; int worst = 0;
    if (f) {
        auto give = [&](xefg_swapchain_resource_type_t type, const Picture& p) {
            xefg_swapchain_d3d12_resource_data_t d = {}; d.type = type; d.validity = XEFG_SWAPCHAIN_RV_UNTIL_NEXT_PRESENT; d.resourceSize = { p.width, p.height }; d.pResource = p.texture; d.incomingState = D3D12_RESOURCE_STATE_COMMON;
            const int r = (int)api.xefgSwapChainD3D12TagFrameResource(s.context, nullptr, id, &d); if (r < worst) worst = r; };
        give(XEFG_SWAPCHAIN_RES_MOTION_VECTOR, f->motion); give(XEFG_SWAPCHAIN_RES_DEPTH, f->depth); if (f->hudless.texture) give(XEFG_SWAPCHAIN_RES_HUDLESS_COLOR, f->hudless);
        xefg_swapchain_frame_constant_data_t c = {}; memcpy(c.viewMatrix, f->view, 64); memcpy(c.projectionMatrix, f->projection, 64); c.jitterOffsetX = f->jitter[0]; c.jitterOffsetY = f->jitter[1];
        c.motionVectorScaleX = f->motionScale[0]; c.motionVectorScaleY = f->motionScale[1]; c.resetHistory = f->reset ? 1 : 0;
        const int r = (int)api.xefgSwapChainTagFrameConstants(s.context, id, &c); if (r < worst) worst = r;
        if (worst < 0 && s.saidTag++ < 5) Say("XeSS-FG: a frame's textures or numbers were refused (%d)", worst);
    }
    const int r = (int)api.xefgSwapChainSetPresentId(s.context, id); return r >= 0 && worst >= 0;
}
void Presented()
{
    if (!s.chain || !s.on) return;
    xefg_swapchain_present_status_t p = {}; if ((int)api.xefgSwapChainGetLastPresentStatus(s.context, &p) < 0) return;
    ++s.stats.frames; s.stats.shown += p.framesPresented ? p.framesPresented : 1; if (p.framesPresented < 2) { ++s.stats.skipped; s.stats.lastSkip = (int)p.frameGenResult; }
}
void GetStats(Stats* out) { *out = s.stats; }
void Shutdown()
{
    if (!s.context) return; s.on = false;
    const int r = (int)api.xefgSwapChainDestroy(s.context); if (r < 0) Say("XeSS-FG: not let go of (%d): something still holds its swap chain", r);
    s.context = nullptr; s.chain = false; s.most = 0;
}

}
#endif   // F4XESS_OFF
