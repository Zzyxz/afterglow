// HDR output: finds the game's tone map among the pixel shaders it creates, by a hash of the bytecode, so that the scene's light can be kept just
// before it draws (hdr_out.inl). Nothing is replaced. Chains in either order with the GGX hook (rhi/lighting/ggx_hook.cpp) on the same entry of the
// device's function table; the entry is patched once (the table belongs to the class: patching again over another hook would make an endless loop).
#pragma once
#include <d3d11.h>
#include <atomic>

static const struct { unsigned long long hash; size_t size; const char* name; } kHdrToneMaps[4] = {   // 1.10.163, then 1.11.240
    { 0xd017c42271805785ull, 1772, "tone map" }, { 0x58afb48e5e4d13d4ull, 1848, "tone map with fade" },
    { 0x5e4cffe66ada6e18ull, 1772, "tone map" }, { 0x0ebb3a08e56b6980ull, 1848, "tone map with fade" } };
static struct HdrHook { void* realCreate = nullptr; std::atomic<long> found[4]; void (*mark)(ID3D11PixelShader*) = nullptr; void (*say)(const char* fmt, ...) = nullptr; } g_hdrHook;

typedef HRESULT (STDMETHODCALLTYPE* HdrCreatePsFn)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11PixelShader**);
static HRESULT STDMETHODCALLTYPE HdrOutCreatePixel(ID3D11Device* device, const void* code, SIZE_T size, ID3D11ClassLinkage* linkage, ID3D11PixelShader** out)
{
    HdrHook& k = g_hdrHook; const HRESULT hr = reinterpret_cast<HdrCreatePsFn>(k.realCreate)(device, code, size, linkage, out);
    if (SUCCEEDED(hr) && code && out && *out) for (int i = 0; i < 4; ++i) {
        if (size != kHdrToneMaps[i].size) continue;
        unsigned long long h = 14695981039346656037ull; for (SIZE_T n = 0; n < size; ++n) { h ^= static_cast<const unsigned char*>(code)[n]; h *= 1099511628211ull; }
        if (h != kHdrToneMaps[i].hash) continue;
        if (k.mark) k.mark(*out); if (k.found[i]++ == 0 && k.say) k.say("HDR output: the game's %s is known", kHdrToneMaps[i].name);
    }
    return hr;
}
static bool HdrHookInstall(ID3D11Device* device)   // ID3D11Device::CreatePixelShader is entry 15
{
    if (g_hdrHook.realCreate) return true; if (!device) return false;
    void** table = *reinterpret_cast<void***>(device); DWORD old = 0; if (!VirtualProtect(&table[15], sizeof(void*), PAGE_READWRITE, &old)) return false;
    g_hdrHook.realCreate = table[15]; table[15] = (void*)HdrOutCreatePixel; VirtualProtect(&table[15], sizeof(void*), old, &old); return true;
}
