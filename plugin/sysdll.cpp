// The graphics DLLs' functions, looked up when they are called instead of being asked for by the plugin's file. A DLL of the same name in the
// game's folder (ENB and other add-ons put a d3d11.dll there, ReShade a dxgi.dll) need not have every function; one missing, and Windows refuses
// the whole plugin before a line of it runs: "couldn't load plugin (Error 127)", with nothing in our log. So: the DLL the game itself would get
// first, as before, and Windows' own copy for what that one lacks. The same for the names of threads (Windows 10 1607 and newer; only for debuggers).
#include <windows.h>
#include <d3d11.h>
#include <d3d11on12.h>
#include <d3d12.h>
#include <dxgi1_3.h>

extern "C" void F4RHI_Say(const char* text);   // a line in the log

static FARPROC Find(const wchar_t* dll, const char* name)
{
    HMODULE m = LoadLibraryW(dll); FARPROC p = m ? GetProcAddress(m, name) : nullptr; if (p) return p;
    wchar_t path[MAX_PATH + 32]; const UINT n = GetSystemDirectoryW(path, MAX_PATH); if (!n || n >= MAX_PATH) return nullptr;
    path[n] = L'\\'; lstrcpyW(path + n + 1, dll);
    HMODULE own = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH); p = own ? GetProcAddress(own, name) : nullptr;
    char said[256]; wsprintfA(said, "system: %s is not in the %ls the game gets%s", name, dll, p ? "; Windows' own is used (an add-on's DLL in the game's folder?)" : " and not in Windows' own either"); F4RHI_Say(said);
    return p;
}
#define FN(dll, name) static const auto f = reinterpret_cast<decltype(&name)>(Find(dll, #name)); if (!f) return E_NOINTERFACE; return f

extern "C" {
HRESULT WINAPI D3D11CreateDeviceAndSwapChain(IDXGIAdapter* a, D3D_DRIVER_TYPE t, HMODULE s, UINT fl, const D3D_FEATURE_LEVEL* l, UINT n, UINT v, const DXGI_SWAP_CHAIN_DESC* d, IDXGISwapChain** c, ID3D11Device** dev, D3D_FEATURE_LEVEL* got, ID3D11DeviceContext** ctx)
{ FN(L"d3d11.dll", D3D11CreateDeviceAndSwapChain)(a, t, s, fl, l, n, v, d, c, dev, got, ctx); }
HRESULT WINAPI D3D11On12CreateDevice(IUnknown* d, UINT fl, const D3D_FEATURE_LEVEL* l, UINT n, IUnknown* const* q, UINT nq, UINT mask, ID3D11Device** dev, ID3D11DeviceContext** ctx, D3D_FEATURE_LEVEL* got)
{ FN(L"d3d11.dll", D3D11On12CreateDevice)(d, fl, l, n, q, nq, mask, dev, ctx, got); }
HRESULT WINAPI CreateDXGIFactory1(REFIID id, void** o) { FN(L"dxgi.dll", CreateDXGIFactory1)(id, o); }
HRESULT WINAPI CreateDXGIFactory2(UINT fl, REFIID id, void** o) { FN(L"dxgi.dll", CreateDXGIFactory2)(fl, id, o); }
HRESULT WINAPI D3D12CreateDevice(IUnknown* a, D3D_FEATURE_LEVEL l, REFIID id, void** o) { FN(L"d3d12.dll", D3D12CreateDevice)(a, l, id, o); }
HRESULT WINAPI D3D12GetDebugInterface(REFIID id, void** o) { FN(L"d3d12.dll", D3D12GetDebugInterface)(id, o); }
HRESULT WINAPI D3D12SerializeRootSignature(const D3D12_ROOT_SIGNATURE_DESC* d, D3D_ROOT_SIGNATURE_VERSION v, ID3DBlob** o, ID3DBlob** e) { FN(L"d3d12.dll", D3D12SerializeRootSignature)(d, v, o, e); }

static HRESULT WINAPI SetName(HANDLE t, PCWSTR n) { static const auto f = reinterpret_cast<HRESULT(WINAPI*)(HANDLE, PCWSTR)>(GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "SetThreadDescription")); return f ? f(t, n) : E_NOTIMPL; }
static HRESULT WINAPI GetName(HANDLE t, PWSTR* n) { static const auto f = reinterpret_cast<HRESULT(WINAPI*)(HANDLE, PWSTR*)>(GetProcAddress(GetModuleHandleW(L"kernelbase.dll"), "GetThreadDescription")); if (f) return f(t, n); if (n) *n = nullptr; return E_NOTIMPL; }
extern HRESULT (WINAPI* const __imp_SetThreadDescription)(HANDLE, PCWSTR) = SetName;
extern HRESULT (WINAPI* const __imp_GetThreadDescription)(HANDLE, PWSTR*) = GetName;
}
