// Intel Xe Low Latency (XeLL) for F4RHI_LOWLATENCY on Intel Arc cards. libxell.dll (github.com/intel/xess, bin\; fetched by
// tools/get-gpu-files.sh, never committed) is loaded at run time from beside f4rhi.dll; the few declarations needed are
// written out here from Intel's public description of the interface, so the build needs nothing of Intel's.
// The library wants, every frame with a counting number: Sleep at the very start, then the markers; the feature itself is
// switched with SetSleepMode only. On other makers' cards it works only together with Intel's own frame generation (f4xefg.h), so it
// is started there only with that. Checked against Intel's own header (XeSS SDK 3.0.2). Not run on an Intel card yet.
#pragma once
#include <windows.h>
#include "../where.h"
#include <d3d12.h>
#include <stdint.h>
#include <type_traits>
namespace f4xell {
#pragma pack(push, 8)
struct SleepParams { uint32_t minimumIntervalUs; uint32_t lowLatency : 1, boost : 1, reserved : 30; };
#pragma pack(pop)
struct State {
    int (*create)(ID3D12Device*, void**) = nullptr; int (*destroy)(void*) = nullptr; int (*mode)(void*, const SleepParams*) = nullptr;
    int (*sleep)(void*, uint32_t) = nullptr; int (*mark)(void*, uint32_t, int) = nullptr; void* context = nullptr; uint32_t frame = 0;
    double slept = 0;   // seconds spent in Sleep since it was last read
};
inline State& S() { static State s; return s; }
inline bool On() { return S().context != nullptr; }
// limitUs: at least that many microseconds between two pictures shown (0: no limit); with Intel's frame generation the generated ones count.
inline int SetMode(bool lowLatency, uint32_t limitUs = 0) { if (!On()) return -8; SleepParams p = {}; p.lowLatency = lowLatency; p.minimumIntervalUs = limitUs; return S().mode(S().context, &p); }
// 0 when it runs, else what stopped it: -100 no library, -101 a library without the functions, or the library's own code
inline int Init(ID3D12Device* device, bool lowLatency)
{
    State& s = S(); if (s.context) return 0;
    char path[MAX_PATH] = ""; HMODULE me = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(&S), &me);
    const DWORD n = F4WhereA(me, path, MAX_PATH); char* slash = strrchr(path, '\\'); if (!n || n >= MAX_PATH || !slash || (slash - path) + 16 >= MAX_PATH) return -100;
    strcpy_s(slash + 1, MAX_PATH - (slash + 1 - path), "libxell.dll");   // a full path: never one from elsewhere on the search path
    HMODULE m = LoadLibraryA(path); if (!m) return -100;
    auto get = [m](auto& f, const char* name) { f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(GetProcAddress(m, name)); return f != nullptr; };
    if (!get(s.create, "xellD3D12CreateContext") || !get(s.destroy, "xellDestroyContext") || !get(s.mode, "xellSetSleepMode") || !get(s.sleep, "xellSleep") || !get(s.mark, "xellAddMarkerData")) return -101;
    const int r = s.create(device, &s.context); if (r != 0 || !s.context) { s.context = nullptr; return r ? r : -1000; }
    SetMode(lowLatency); return 0;
}
inline void Mark(int marker) { State& s = S(); if (s.context && s.frame && marker < 7 /* XELL_MARKER_COUNT: NVIDIA's out-of-band ones are not known to it */) s.mark(s.context, s.frame, marker); }   // the numbers are those of f4reflex::Marker
inline void FrameStart() { State& s = S(); if (!s.context) return; ++s.frame; LARGE_INTEGER a, b, f; QueryPerformanceCounter(&a); s.sleep(s.context, s.frame); QueryPerformanceCounter(&b); QueryPerformanceFrequency(&f); s.slept += (double)(b.QuadPart - a.QuadPart) / (double)f.QuadPart; Mark(0); }
// A present without a frame start before it (a loading screen's thread): the number still has to be a new one.
inline uint32_t Number(uint32_t last) { State& s = S(); if (s.frame == last) ++s.frame; return s.frame; }
inline void Shutdown() { State& s = S(); if (s.context) { s.destroy(s.context); s.context = nullptr; s.frame = 0; } }
}
