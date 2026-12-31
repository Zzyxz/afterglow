// Offline test of rhi/lighting/ggx_hook.cpp on the native layer's device (rhi/native: the game's Direct3D 11 calls
// carried out on Direct3D 12), the device the game is given with F4RHI_MODE=native; no game, no swap chain.
//
//   hook_native_test.exe <folder with the game's shader bytecode> <output folder> <mode 1|2> [packs]
//
// The hook replaces entries in the function tables of the layer's own device and context classes; this shows that
// it takes there too: every light, tiled-light and composite shader of the game is created through the device, and in
// comparison mode what PSSetShader / CSSetShader bind follows Ggx_Select.
#define NOMINMAX
#include "harness.h"
#include "../ggx_hook.h"

extern "C" HRESULT N11_Create(IDXGIAdapter* adapter, UINT flags, const DXGI_SWAP_CHAIN_DESC* desc, IDXGISwapChain** swapChain, ID3D11Device** device, D3D_FEATURE_LEVEL* level, ID3D11DeviceContext** context);
extern "C" void N11_SetLog(void (*log)(const char*));

static void LogLine(const char* line) { Say("    [hook] %s", line); }
static void LayerLine(const char* line) { Say("    [native] %s", line); }

int main(int argc, char** argv)
{
    if (argc < 4) { printf("usage: hook_native_test <bytecode folder> <output folder> <mode 1|2> [packs]\n"); return 2; }
    char full[MAX_PATH];
    GetFullPathNameA(argv[1], MAX_PATH, full, nullptr); g_shaders = full;
    GetFullPathNameA(argv[2], MAX_PATH, full, nullptr); g_out = full;
    int mode = atoi(argv[3]);
    CreateDirectoryA(g_out.c_str(), nullptr);
    g_report = fopen((g_out + (mode == 2 ? "\\hook_native_report_2.txt" : "\\hook_native_report_1.txt")).c_str(), "w");
    SetEnvironmentVariableA("F4RHI_GGX", argv[3]);
    SetEnvironmentVariableA("F4RHI_GGX_PACKS", argc > 4 ? argv[4] : nullptr);
    SetEnvironmentVariableA("F4RHI_GGX_SET", nullptr);
    ComPtr<IDXGIFactory1> factory; CreateDXGIFactory1(IID_PPV_ARGS(&factory)); ComPtr<IDXGIAdapter1> pick;
    const char* asked = getenv("N11_TEST_ADAPTER"); const std::wstring part = Wide(asked ? asked : "NVIDIA");
    for (UINT i = 0; factory; ++i)
    {
        ComPtr<IDXGIAdapter1> a; if (factory->EnumAdapters1(i, &a) == DXGI_ERROR_NOT_FOUND) break;
        DXGI_ADAPTER_DESC1 d; a->GetDesc1(&d); if (wcsstr(d.Description, part.c_str())) { pick = a; Say("adapter %u: %ls", i, d.Description); break; }
    }
    if (!pick) { Say("no adapter whose name contains %ls", part.c_str()); return 1; }
    N11_SetLog(LayerLine);
    ID3D11Device* device = nullptr; ID3D11DeviceContext* context = nullptr; D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = N11_Create(pick.Get(), 0, nullptr, nullptr, &device, &level, &context);
    if (FAILED(hr) || !device || !context) { Say("N11_Create failed (0x%08x)", (unsigned)hr); return 1; }

    Say("== hook on the native layer's device, F4RHI_GGX=%d ==", mode);
    int got = Ggx_Init(LogLine);
    Check(got == mode && Ggx_Sets() > 0, "Ggx_Init reads the mode (%d) and finds %d set(s) of replacement shaders", mode, Ggx_Sets());
    if (!Ggx_Sets()) return 1;
    Ggx_Attach(device, context);

    std::vector<ID3D11DeviceChild*> kept; ID3D11PixelShader* sun = nullptr; ID3D11ComputeShader* tiled = nullptr; int files = 0, failed = 0;
    WIN32_FIND_DATAA fd; HANDLE find = FindFirstFileA((g_shaders + "\\*.dxbc").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE)
    {
        do
        {
            std::string name = fd.cFileName; bool cs = name.find("_cs_") != std::string::npos, ps = name.find("_ps_") != std::string::npos;
            if (!cs && !ps) continue;
            Bytes b; if (!ReadFile(g_shaders + "\\" + name, b)) continue;
            ++files;
            if (cs) { ID3D11ComputeShader* s = nullptr; hr = device->CreateComputeShader(b.data(), b.size(), nullptr, &s); kept.push_back(s); if (name == "DFTiledLighting_cs_1.dxbc") tiled = s; }
            else { ID3D11PixelShader* s = nullptr; hr = device->CreatePixelShader(b.data(), b.size(), nullptr, &s); kept.push_back(s); if (name == "DFLight_ps_201.dxbc") sun = s; }
            if (FAILED(hr)) ++failed;
        } while (FindNextFileA(find, &fd));
        FindClose(find);
    }
    unsigned seen = 0, expected = 0, created = 0, refused = 0; Ggx_Stats(&seen, &expected, &created, &refused);
    Check(files > 0 && failed == 0, "%d pixel and compute shaders of the game created through the hooked native device, %d failed", files, failed);
    Check(seen == expected && expected > 0, "%u of %u expected shaders were recognised by hash", seen, expected);
    Check(refused == 0 && created >= seen, "%u replacement shaders created, %u refused by the layer", created, refused);
    if (mode == 2)
    {
        Check(sun && tiled, "the sun light shader (0x201) and the tiled-light shader (0x1) are among them");
        if (sun && tiled)
        {
            Ggx_Select(1); ID3D11DeviceChild* want = Ggx_Resolve(sun);
            context->PSSetShader(sun, nullptr, 0); ID3D11PixelShader* bound1 = nullptr; context->PSGetShader(&bound1, nullptr, nullptr);
            Ggx_Select(0); context->PSSetShader(sun, nullptr, 0); ID3D11PixelShader* bound0 = nullptr; context->PSGetShader(&bound0, nullptr, nullptr);
            Check(bound0 == sun && bound1 != sun && bound1 == want, "immediate context: state 0 binds the game's shader, state 1 binds the replacement");
            Ggx_Select(1); want = Ggx_Resolve(tiled);
            context->CSSetShader(tiled, nullptr, 0); ID3D11ComputeShader* cs1 = nullptr; context->CSGetShader(&cs1, nullptr, nullptr);
            Check(cs1 != tiled && cs1 == want, "compute: state 1 binds the replacement of the tiled-light shader");
            Ggx_Select(0); context->PSSetShader(nullptr, nullptr, 0); context->CSSetShader(nullptr, nullptr, 0);
            ID3D11DeviceContext* deferred = nullptr; hr = device->CreateDeferredContext(0, &deferred);
            if (SUCCEEDED(hr) && deferred)
            {
                Ggx_Select(1); want = Ggx_Resolve(sun); deferred->PSSetShader(sun, nullptr, 0); ID3D11PixelShader* d1 = nullptr; deferred->PSGetShader(&d1, nullptr, nullptr);
                Check(d1 != sun && d1 == want, "deferred context: state 1 binds the replacement");
                Ggx_Select(0); deferred->PSSetShader(nullptr, nullptr, 0);
            }
            else Say("    the layer gave no deferred context (0x%08x): not tested", (unsigned)hr);
        }
    }
    for (int i = 0; i < 130; ++i) Ggx_Frame();
    Check(device->GetDeviceRemovedReason() == S_OK, "device still present at the end");
    Say("\n%s: %d failure(s)", g_failures ? "FAILED" : "ALL PASSED", g_failures);
    if (g_report) fclose(g_report);
    return g_failures ? 1 : 0;
}