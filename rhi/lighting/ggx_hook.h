// GGX lighting: putting the replacement shaders (rhi/lighting/*.hlsl) in place of the game's own.
// Design, checks and merge steps: docs/port/CHANGES.md 3.2; dev notes lighting_ggx.md, docs/port/lighting_ggx_wiring.patch.
//
// The game's deferred-light, tiled-light and composite shaders are recognised by the 64-bit FNV-1a hash of their
// bytecode when the game creates them; nothing in the game changes. Switches (environment, read once in Ggx_Init):
//
//   F4RHI_GGX        unset or 0: off, nothing is hooked.
//                    1: the replacement is created instead of the original. Fixed for the run; no cost per draw.
//                    2: comparison mode. Original and replacement(s) are both created; the game keeps the original's
//                       pointer and the swap is made below the game, in PSSetShader / CSSetShader. Numpad + steps
//                       through: the game's shaders, set 0, set 1, ... (takes effect at each shader's next bind,
//                       that is within one frame for the light passes).
//   F4RHI_GGX_PACKS  ';'-separated files written by rhi/lighting/make_table.ps1 -Pack: further sets of replacement
//                    shaders (other diffuse model, multiple scattering, other environment weight), after the set
//                    built into the DLL.
//   F4RHI_GGX_SET    which set F4RHI_GGX=1 uses and comparison mode starts on (default 0).
//
// A pack holds hashes of the game's shaders and our own compiled bytecode; never the game's bytecode.
#pragma once
#include <d3d11.h>

// Once, before the game creates shaders. `log` takes one text line (may be null). Returns the mode (0, 1 or 2).
int Ggx_Init(void (*log)(const char* line));

// Hooks the device the game is given (CreatePixelShader, CreateComputeShader, CreateDeferredContext) and its context
// (PSSetShader, CSSetShader; comparison mode only) by replacing those entries in the objects' function tables. Works
// for every F4RHI_MODE, because it needs nothing from the class behind the interface. Does nothing when off.
void Ggx_Attach(ID3D11Device* device, ID3D11DeviceContext* context);

// Once a frame: the comparison key, and the log line "n of m expected shaders seen".
void Ggx_Frame();

// The pieces Ggx_Attach is made of, for a device class that prefers to call them itself (rhi/native):
// The replacement bytecode for a shader the game is about to create, or false. kind: 0 pixel, 1 compute.
bool Ggx_Lookup(int kind, const void* code, size_t size, int set, const void** replacement, size_t* replacementSize, const char** name);
// Comparison mode: the shader to bind in place of `shader` now (the argument itself when there is none).
ID3D11DeviceChild* Ggx_Resolve(ID3D11DeviceChild* shader);
// Comparison mode: 0 the game's shaders, 1.. = set 0.. ; Ggx_Select(-1) steps to the next. Returns the new state.
int Ggx_Select(int state);
int Ggx_Sets();
// Called from now on for every shader created in place of one of the game's (F4RHI_GGX=1), with the bytecode of both: for the pipeline
// plan (rhi/native/n11_plan.h), which names the game's shaders by a hash of its own. May come from any thread.
void Ggx_OnReplace(void (*replaced)(const void* original, size_t originalSize, const void* replacement, size_t size));
// Counts so far: distinct expected shaders seen at creation, how many are expected, replacements created, refused.
void Ggx_Stats(unsigned* seen, unsigned* expected, unsigned* created, unsigned* refused);
