// Intel XeSS Frame Generation (F4RHI_FGMAKER=xess, or auto on an Intel card). Other than f4fg's two makers it does not hand pictures over: it is a swap
// chain of its own that takes the place of the real one, makes the pictures in between inside Present, and times all of them; on Intel cards their driver
// does that. It works only together with XeLL (f4xell.h), which gets the same frame numbers. Runs on every card with shader model 6.4: up to 3 pictures
// between two on Intel's, one on the others. libxess_fg.dll and libxell.dll come from the XeSS SDK (never committed) and are loaded from Afterglow's folder.
//
// A frame: f4xell::FrameStart (the number, the wait), Tag, the host copies its picture into the current back buffer and presents. docs/port/xess_fg.md.
#pragma once
#include <d3d12.h>
#include <dxgi1_5.h>

namespace f4xefg {

struct Picture { ID3D12Resource* texture = nullptr; UINT width = 0, height = 0; };   // in the common state, and left in it; width, height: the used part (top left)
struct Frame {
    Picture depth, motion;            // the same size; motion x scale = pixels from this frame's position to last frame's
    Picture hudless;                  // optional: the picture before the interface, in the back buffer's format
    float view[16], projection[16];   // row-major for row vectors (clip = position x view x projection), without jitter
    float jitter[2], motionScale[2]; bool reset = false;
};
struct Stats { unsigned long long frames = 0, shown = 0, skipped = 0; int lastSkip = 0; };   // presents of the host while on, pictures sent to the display for them, frames without a generated one, Intel's reason for the latest

// Loads the libraries and makes the contexts (XeLL's too, when it has none yet). 0: not here (Why()), else the most pictures shown a rendered frame (2 to 4).
int Init(ID3D12Device* device, void (*log)(const char* line));
const char* Why();
// In place of CreateSwapChainForHwnd: the window must have no swap chain. most: the most pictures shown a rendered frame.
HRESULT MakeSwapChain(IDXGIFactory2* factory, HWND window, const DXGI_SWAP_CHAIN_DESC1* desc, ID3D12CommandQueue* queue, int most, IDXGISwapChain3** out);
bool Active();                        // the swap chain is Intel's
bool Enable(bool on);                 // XeLL must be on before it goes on. Cheap when nothing changes
bool Enabled();
bool SetPictures(int shown);          // pictures shown a rendered frame, 2 to MakeSwapChain's most
bool Tag(unsigned id, const Frame* frame);   // before every Present: id is XeLL's number for the frame; frame null: nothing is generated for it
void Presented();                     // after every Present: what became of it
void GetStats(Stats* out);
void Shutdown();                      // the swap chain and its buffers must have been let go of; XeLL goes after this

}
