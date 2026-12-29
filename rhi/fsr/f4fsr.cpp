// See f4fsr.h. The conventions (motion, jitter, colour space) are in docs\port\fsr.md.
#include "f4fsr.h"
#include "../where.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

namespace f4fsr {

#ifdef F4FSR_OFF
bool Upscaler::Init(ID3D12Device*, const char*, LogFn) { why_ = "this build was made without the FSR SDK"; return false; }
int Upscaler::Flags(const f4dlss::Inputs&) { return 0; }
bool Upscaler::Create(const f4dlss::Inputs&) { return false; }
bool Upscaler::Record(ID3D12GraphicsCommandList*, const f4dlss::Inputs&, const Camera&) { return false; }
bool Upscaler::NextVersion() { return false; }
void Upscaler::Release() {}
unsigned long long Upscaler::VramBytes() { return 0; }
bool Regeneration::Init(ID3D12Device*, LogFn) { why_ = "this build was made without the FSR SDK"; return false; }
bool Regeneration::Create(unsigned, unsigned) { return false; }
bool Regeneration::Record(ID3D12GraphicsCommandList*, const RegenFrame&) { return false; }
void Regeneration::Release() {}
}
#else
}
#include <ffx_api.h>
#include <dx12/ffx_api_dx12.h>
#include <ffx_upscale.h>
#include <ffx_denoiser.h>

namespace f4fsr {

static struct { PfnFfxCreateContext create; PfnFfxDestroyContext destroy; PfnFfxQuery query; PfnFfxDispatch dispatch; } api;
static Upscaler::LogFn g_log;
static void Message(uint32_t type, const wchar_t* text)
{
    static int said = 0; if (said++ >= 20 || !g_log) return;
    char line[400]; snprintf(line, sizeof line, "FSR: %s: %ls", type == FFX_API_MESSAGE_TYPE_ERROR ? "error" : "warning", text ? text : L""); g_log(line);
}

static bool Load(const char** why)
{
    if (api.dispatch) return true;
    wchar_t path[MAX_PATH]; HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&Load), &self);
    DWORD n = F4WhereW(self, path, MAX_PATH); while (n && path[n - 1] != L'\\') --n; path[n] = 0;
    if (n + 40 >= MAX_PATH) { *why = "the folder's path is too long"; return false; }
    wcscat_s(path, L"amd_fidelityfx_loader_dx12.dll");   // a full path: never one from elsewhere on the search path
    HMODULE m = LoadLibraryW(path);
    if (!m) { *why = "amd_fidelityfx_loader_dx12.dll is not beside f4rhi.dll"; return false; }
    api.create = reinterpret_cast<PfnFfxCreateContext>(GetProcAddress(m, "ffxCreateContext")); api.destroy = reinterpret_cast<PfnFfxDestroyContext>(GetProcAddress(m, "ffxDestroyContext"));
    api.query = reinterpret_cast<PfnFfxQuery>(GetProcAddress(m, "ffxQuery")); api.dispatch = reinterpret_cast<PfnFfxDispatch>(GetProcAddress(m, "ffxDispatch"));
    if (!api.create || !api.destroy || !api.query || !api.dispatch) { api.dispatch = nullptr; *why = "amd_fidelityfx_loader_dx12.dll lacks an entry point"; return false; }
    return true;
}

bool Upscaler::Init(ID3D12Device* device, const char* version, LogFn log)
{
    log_ = g_log = log; device_ = device; count_ = 0;
    if (!device) { why_ = "no Direct3D 12 device"; return false; }
    if (!Load(&why_)) return false;
    uint64_t n = kMost, ids[kMost] = {}; const char* names[kMost] = {};
    ffxQueryDescGetVersions q = {}; q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS; q.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE; q.device = device;
    q.outputCount = &n; q.versionIds = ids; q.versionNames = names;
    const ffxReturnCode_t r = api.query(nullptr, &q.header);
    if (r != FFX_API_RETURN_OK || !n) { why_ = r == FFX_API_RETURN_NO_PROVIDER ? "amd_fidelityfx_upscaler_dx12.dll is not beside f4rhi.dll" : "the library has no version for this card"; return false; }
    if (n > kMost) n = kMost;
    char line[400] = "FSR: versions for this card:"; size_t at = strlen(line);
    for (int pass = 0; pass < 2; ++pass) for (uint64_t i = 0; i < n; ++i) {   // the asked-for version first, then the rest in the library's order
        const char* name = names[i] ? names[i] : "?"; const bool wanted = version && version[0] && !strncmp(name, version, strlen(version));
        if (wanted != (pass == 0)) continue;
        id_[count_] = ids[i]; strncpy_s(name_[count_], name, _TRUNCATE); ++count_;
        if (at < sizeof line) { const int w = snprintf(line + at, sizeof line - at, " %s", name); if (w > 0) at += (size_t)w; }
    }
    if (log_) log_(line);
    why_ = ""; return true;
}

int Upscaler::Flags(const f4dlss::Inputs& in)
{
    // Colour from the anti-aliasing slot is tone-mapped and gamma-encoded; before post-processing (in.hdr) it is linear.
    return (in.hdr ? FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE : FFX_UPSCALE_ENABLE_NON_LINEAR_COLORSPACE) | (in.rrHeadroom > 1 ? FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE : 0) | (in.mvAtOutputSize ? FFX_UPSCALE_ENABLE_DISPLAY_RESOLUTION_MOTION_VECTORS : 0) |
           (in.mvJittered ? FFX_UPSCALE_ENABLE_MOTION_VECTORS_JITTER_CANCELLATION : 0) | (in.depthInverted ? FFX_UPSCALE_ENABLE_DEPTH_INVERTED : 0) | (in.autoExposure ? FFX_UPSCALE_ENABLE_AUTO_EXPOSURE : 0);
}

bool Upscaler::Create(const f4dlss::Inputs& in)
{
    Release();
    char e[4]; const bool check = GetEnvironmentVariableA("F4RHI_FSR_CHECK", e, sizeof e) && e[0] == '1';   // the library's own checks of what it is given, into the log
    for (; at_ < count_; ++at_) {
        ffxOverrideVersion ver = {}; ver.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION; ver.versionId = id_[at_];
        ffxCreateContextDescUpscaleVersion built = {}; built.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION; built.header.pNext = &ver.header; built.version = FFX_UPSCALER_VERSION;
        ffxCreateBackendDX12Desc dx = {}; dx.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12; dx.header.pNext = &built.header; dx.device = device_;
        ffxCreateContextDescUpscale c = {}; c.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE; c.header.pNext = &dx.header;
        c.flags = (uint32_t)Flags(in) | (check ? FFX_UPSCALE_ENABLE_DEBUG_CHECKING : 0); c.maxRenderSize = { in.renderW, in.renderH }; c.maxUpscaleSize = { in.outW, in.outH }; c.fpMessage = Message;
        ffxContext made = nullptr; ffxReturnCode_t r = api.create(&made, &c.header, nullptr);
        unsigned v[3] = {};   // a version that comes with the driver (or with Proton) may be older than the SDK this was built with, and refuses a newer interface number: its own is given then
        if (r != FFX_API_RETURN_OK && sscanf_s(name_[at_], "%u.%u.%u", &v[0], &v[1], &v[2]) == 3 && FFX_UPSCALER_MAKE_VERSION(v[0], v[1], v[2]) < FFX_UPSCALER_VERSION) {
            built.version = FFX_UPSCALER_MAKE_VERSION(v[0], v[1], v[2]); made = nullptr; r = api.create(&made, &c.header, nullptr); }
        if (r == FFX_API_RETURN_OK && made) { ctx_ = made; key_ = { in.renderW, in.renderH, in.outW, in.outH, Flags(in), false }; return true; }
        char line[160]; snprintf(line, sizeof line, "FSR: version %s cannot be created (%u)%s", name_[at_], (unsigned)r, at_ + 1 < count_ ? "; the next one is tried" : ""); if (log_) log_(line);
    }
    why_ = "no version could be created"; return false;
}

bool Upscaler::Record(ID3D12GraphicsCommandList* list, const f4dlss::Inputs& in, const Camera& camera)
{
    if (!ctx_) return false;
    ffxDispatchDescUpscale d = {}; d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE; d.commandList = list;
    d.color = ffxApiGetResourceDX12(in.color, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ); d.depth = ffxApiGetResourceDX12(in.depth, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    d.motionVectors = ffxApiGetResourceDX12(in.motion, FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ); d.output = ffxApiGetResourceDX12(in.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    d.jitterOffset = { in.jitterX, in.jitterY }; d.motionVectorScale = { in.mvScaleX, in.mvScaleY }; d.renderSize = { in.renderW, in.renderH }; d.upscaleSize = { in.outW, in.outH };
    d.frameTimeDelta = in.frameMs > 0 ? in.frameMs : 16.7f; d.preExposure = 1; d.reset = in.reset;
    d.cameraNear = camera.nearZ; d.cameraFar = camera.farZ; d.cameraFovAngleVertical = camera.fovY; d.viewSpaceToMetersFactor = 1 / 70.0f;   // 70 of the game's units are a metre
    d.flags = in.hdr ? 0u : (uint32_t)FFX_UPSCALE_FLAG_NON_LINEAR_COLOR_SRGB;
    ffxContext c = ctx_; return api.dispatch(&c, &d.header) == FFX_API_RETURN_OK;
}

bool Upscaler::NextVersion() { Release(); return ++at_ < count_; }
void Upscaler::Release() { if (ctx_) { ffxContext c = ctx_; api.destroy(&c, nullptr); ctx_ = nullptr; } }
unsigned long long Upscaler::VramBytes()
{
    if (!ctx_) return 0;
    FfxApiEffectMemoryUsage use = {}; ffxQueryDescUpscaleGetGPUMemoryUsage q = {}; q.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GPU_MEMORY_USAGE; q.gpuMemoryUsageUpscaler = &use;
    ffxContext c = ctx_; return api.query(&c, &q.header) == FFX_API_RETURN_OK ? use.totalUsageInBytes : 0;
}

// ---- Ray Regeneration ------------------------------------------------------------------------------------------------
bool Regeneration::Init(ID3D12Device* device, LogFn log)
{
    log_ = g_log = log; device_ = device; count_ = 0; if (!device) { why_ = "no Direct3D 12 device"; return false; }
    if (!Load(&why_)) return false;
    uint64_t n = 1, id = 0; const char* name = nullptr;
    ffxQueryDescGetVersions q = {}; q.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS; q.createDescType = FFX_API_EFFECT_ID_DENOISER; q.device = device; q.outputCount = &n; q.versionIds = &id; q.versionNames = &name;
    const ffxReturnCode_t r = api.query(nullptr, &q.header);
    if (r != FFX_API_RETURN_OK || !n) { why_ = r == FFX_API_RETURN_NO_PROVIDER ? "amd_fidelityfx_denoiser_dx12.dll is not beside f4rhi.dll, or this card has no version of it (it needs a Radeon RX 9000 or later)" : "it needs a Radeon RX 9000 card or later"; return false; }
    strncpy_s(name_, name ? name : "?", _TRUNCATE); count_ = 1; why_ = ""; return true;
}
bool Regeneration::Create(unsigned maxWidth, unsigned maxHeight)
{
    Release(); if (!count_) return false;
    char e[4]; const bool check = GetEnvironmentVariableA("F4RHI_FSR_CHECK", e, sizeof e) && e[0] == '1';
    ffxCreateBackendDX12Desc dx = {}; dx.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12; dx.device = device_;
    ffxCreateContextDescDenoiser c = {}; c.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_DENOISER; c.header.pNext = &dx.header; c.version = FFX_DENOISER_VERSION; c.maxRenderSize = { maxWidth, maxHeight };
    c.signalFlags = FFX_DENOISER_SIGNAL_INDIRECT_DIFFUSE; c.flags = check ? FFX_DENOISER_ENABLE_VALIDATION : 0;
    ffxContext made = nullptr; const ffxReturnCode_t r = api.create(&made, &c.header, nullptr);
    if (r != FFX_API_RETURN_OK || !made) { why_ = "it could not be created"; char line[96]; snprintf(line, sizeof line, "FSR Ray Regeneration: create -> %u", (unsigned)r); if (log_) log_(line); return false; }
    ctx_ = made; w_ = maxWidth; h_ = maxHeight; return true;
}
static FfxApiMatrix4x4 RowVectors(const float* m)   // ours multiplies column vectors, AMD's row vectors: the transpose
{
    FfxApiMatrix4x4 o; for (int r = 0; r < 4; ++r) { o.rows[r].x = m[r]; o.rows[r].y = m[4 + r]; o.rows[r].z = m[8 + r]; o.rows[r].w = m[12 + r]; } return o;
}
bool Regeneration::Record(ID3D12GraphicsCommandList* list, const RegenFrame& f)
{
    if (!ctx_) return false;
    auto in = [](ID3D12Resource* r) { return ffxApiGetResourceDX12(r, FFX_API_RESOURCE_STATE_COMPUTE_READ); };
    ffxDispatchDescDenoiserIndirectDiffuse gi = {}; gi.header.type = FFX_API_DISPATCH_DESC_TYPE_DENOISER_INDIRECT_DIFFUSE; gi.signal.input = in(f.noisy); gi.signal.output = ffxApiGetResourceDX12(f.out, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
    ffxDispatchDescDenoiser d = {}; d.header.type = FFX_API_DISPATCH_DESC_TYPE_DENOISER; d.header.pNext = &gi.header; d.commandList = list;
    d.linearDepth = in(f.depth); d.motionVectors = in(f.motion); d.normals = in(f.normal); d.diffuseAlbedo = in(f.albedo);   // (no specular signal: no specular albedo)
    d.motionVectorScale = { 1, 1, 1 }; d.jitterOffsets = { f.jitter[0], f.jitter[1] }; d.cameraPositionDelta = { f.cameraDelta[0], f.cameraDelta[1], f.cameraDelta[2] };
    d.view = RowVectors(f.view); d.projection = RowVectors(f.projection); d.linearDepthBounds = { 0, f.farthest }; d.renderSize = { f.width, f.height }; d.frameIndex = f.frame;
    d.flags = f.reset ? FFX_DENOISER_DISPATCH_RESET : 0;
    ffxContext c = ctx_; return api.dispatch(&c, &d.header) == FFX_API_RETURN_OK;
}
void Regeneration::Release() { if (ctx_) { ffxContext c = ctx_; api.destroy(&c, nullptr); ctx_ = nullptr; } }

}
#endif   // F4FSR_OFF
