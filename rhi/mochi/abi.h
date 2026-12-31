// Private x64 interface shared by Afterglow (MSVC ABI) and the optional MinGW companion.
// Borrowed pointers, no CRT allocation, C++ class or exceptions cross the module boundary.
#pragma once
#include <d3d12.h>
namespace agmochi {
enum Route : unsigned { Windows = 1, Proton3 = 2, Proton4 = 3 };
enum Result : int { Failed = -1, Skipped = 0, Recorded = 1, Warming = 2 };
struct Frame {
    unsigned bytes, route;
    ID3D12Device* device;
    ID3D12GraphicsCommandList* list;
    ID3D12Resource* target; // private copy of FSR output in UNORDERED_ACCESS
    ID3D12Resource* motion;
    ID3D12Resource* depth;
    unsigned readState, x, y, width, height;
    unsigned inverted, reset, skin;
    float mvX, mvY; // multiplier from stored vectors to normalized screen offsets
    float scale, strength;
    // ---- the network's own settings (V2); names and ranges as in Mochi's Settings ----
    unsigned style, passes, enlarge, mask, view;   // 0 standard, 1 natural, 2 cinematic; 1..3; how the work is brought back to full size; find characters; 0..3
    float structure, tone, skinStructure;          // 0..2, 0..2, -1..2 (-1: as structure)
    float detail, colour, limit, history;          // 0..2, 0..2, 1..8, 0..1
    float skinDetail, skinColour, worldDetail, worldColour;   // 0..1, with skin
    unsigned fast, network;                        // network: 0 the small one (310.9's default), 1 the large one (310.8's). fast: 0: `passes` runs of the network; 1..3: one run made as strong as `passes` (1 extrapolation, 2 feedback, 3 both)
};
static_assert(sizeof(Frame) == 168, "Mochi needs matching x64 packing");
using RecordFn = int (__cdecl *)(const Frame*, char*, unsigned);
using PrepareModelFn = int (__cdecl *)(const wchar_t* dll, const wchar_t* folder, char* why, unsigned size);   // AfterglowMochiPrepareModel
using ProgressFn = void (__cdecl *)(unsigned* done, unsigned* total);   // AfterglowMochiProgress, may be absent
}
