// Frame generation for the Direct3D 12 path: NVIDIA DLSS Frame Generation through the NGX SDK directly (no Streamline).
// See docs\port\CHANGES.md 3.10; dev notes frame_generation.md for why this route, and docs\port\CHANGES.md 3.10; dev notes frame_generation_patch.md for the call sites.
//
// The interface is narrow on purpose: the host hands over the device, the queue its lists go to and the real swap chain;
// once a frame it hands over the finished picture with depth, motion vectors and (if it has them) the picture without
// the HUD and the HUD alone, plus the camera constants; Present() does the rest. NGX produces the in-between pictures
// but neither times nor presents them (DLSS-FG Programming Guide 310.7.0, chapter 7), so this module owns a presenting
// thread: generated pictures first, then the rendered one, evenly spaced over the host's measured frame interval.
//
// Nothing here knows about the game or about rhi\native; it is used by rhi\fg\test\fgtest.cpp as it stands.
#pragma once
#include <d3d12.h>
#include <dxgi1_5.h>

namespace f4fg {

struct InitDesc {
    ID3D12Device* device = nullptr;
    ID3D12CommandQueue* queue = nullptr;          // the direct queue the swap chain was created on
    ID3D12CommandQueue* presentQueue = nullptr;   // optional: a queue of its own (direct, high priority) the swap chain was created on, so that a picture does not wait behind the next frame's work; null: `queue`
    IDXGISwapChain3* swapChain = nullptr;         // flip model; this module becomes the only caller of its Present
    UINT width = 0, height = 0;                   // of the swap chain's buffers and of every "final" picture
    DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;   // of the buffers (not an sRGB or FP16 format)
    UINT renderWidth = 0, renderHeight = 0;       // of depth and motion vectors (the DLSS input size); 0: same as width, height
    bool ngxReady = false;                        // true: the host has initialised NGX on this device (as f4rhi.cpp does for DLSS)
    bool ngxMissing = false;                      // true: there is no NGX here (another maker's card, or a build without it): FSR makes the pictures
    const wchar_t* ngxDataPath = L".";            // used when ngxReady is false: where NGX may write its logs
    const wchar_t* ngxDllPath = nullptr;          // used when ngxReady is false: folder holding nvngx_dlssg.dll (null: beside the executable)
    bool tearing = false;                         // the swap chain was created with DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING
    bool hdr = false;                             // the swap chain is HDR10 or scRGB: the pictures handed over are in that encoding (F4RHI_HDR)
    bool uiRecomposition = false;                 // create-time: generate from the HUD-less picture and put the UI back on top (needs hudless and ui every frame)
    void (*log)(const char* line) = nullptr;
    // Optional, called on the presenting thread just before (phase 0) and just after (phase 1) each IDXGISwapChain::Present:
    // `tag` is Frame::tag of the rendered frame the picture belongs to, `presentId` counts every picture presented.
    // For latency markers (rhi\fg\f4reflex); must not call back into this module.
    void (*presentMarker)(int phase, unsigned long long tag, unsigned long long presentId, bool generated) = nullptr;
    // Optional, on the presenting thread: with pictures being generated, one Present after another is stuck for many times a refresh. The host switches off
    // what of its own may be the cause (a driver's low latency mode) and says true; false: there is nothing (left) to switch off, and generation pauses.
    bool (*stuck)() = nullptr;
};

struct Resource {                                 // a texture and the state the host leaves it in; it is returned in that state
    ID3D12Resource* texture = nullptr;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
};

// Matrices are float[16] in row-major order for row vectors (clip = view * viewToClip), without the anti-aliasing jitter.
struct Constants {
    float viewToClip[16], clipToView[16], clipToPrevClip[16], prevClipToClip[16];
    float cameraPos[3], cameraUp[3], cameraRight[3], cameraFwd[3];   // world space, unit vectors
    float cameraNear = 0, cameraFar = 0, cameraFov = 0, cameraAspect = 0;   // fov: vertical, radians
    float jitter[2] = { 0, 0 };                   // this frame's jitter in pixels of the render size
    float mvecScale[2] = { 1, 1 };                // motion vector value times this = pixels of the motion texture, towards the previous frame
    bool depthInverted = false;
    bool cameraMotionIncluded = true;             // the motion texture holds camera motion too (false: object motion only)
};

struct Frame {
    Resource final;                               // the finished picture, HUD included, as it would be presented
    Resource depth, motion;                       // required for a generated frame
    Resource hudless;                             // optional: the same picture before the HUD was drawn
    Resource ui;                                  // optional: the HUD alone, colour premultiplied by alpha (final = ui + (1 - ui.a) * hudless)
    Constants constants;
    bool reset = false;                           // this frame has nothing to do with the last one (camera cut, load): none generated
    bool gameFrame = true;                        // false in menus, loading screens, video, pause: none generated
    UINT renderWidth = 0, renderHeight = 0;       // the used part of depth and motion (top left), 0: all of it
    unsigned long long tag = 0;                   // the host's own number for this frame, handed back to InitDesc::presentMarker
};

struct Stats {
    unsigned long long hostFrames, presents, generated, evaluateFailed, presentFailed;
    double hostIntervalMs;                        // smoothed interval between the host's Present calls, less the time it was held back in them
    double evalCpuMs;                             // host-thread time inside Present (recording, submitting), averaged over the last 60 frames
    int multiplierNow;                            // the multiplier in use (differs from SetMultiplier's under a ceiling)
    double heldMs;                                // host-thread time a frame held back in Present because the presenting thread was behind, same average
    double shownAfterMs;                          // from the host's Present call to the rendered picture's own Present having returned, average over the last 60 frames:
                                                  // what this module adds to the frame's way to the display (the evaluates, and the wait behind its generated pictures)
    double gpuFrameMs;                            // the card's own time for a frame (its work from start to end, queueing left out), smoothed; the pace is the larger of this and hostIntervalMs
    double startWaitMs;                           // time waited in FrameStart, average over the last 60 frames
    double readyAfterMs;                          // the same to the card having finished the frame's pictures (the evaluates), as seen by the presenting thread
    double blockMs, blockMost, fenceMs; int blocks;   // since the last GetStats: a present's own time in the system's Present, the longest, the wait for the card before a frame's pictures, and how many presents
    int throttled;                                // 1: something outside lets fewer pictures through than the display could show, and generation is paused for it
    double firstAfterMs;                          // the same to the first picture of the frame (a generated one when there are any)
};

// 0 when frame generation cannot run here (the reason is logged), else the largest multiplier (2: one generated frame
// for each rendered one; 4 on cards with multi frame generation).
int Init(const InitDesc& desc);
bool ByFsr();                                     // the pictures come from AMD's FSR (else NVIDIA's DLSS)
void Shutdown();

// multiplier 1 switches generation off (frames still go through the presenting thread), 2..Init()'s result switches it on.
// May be called between any two Present calls.
void SetMultiplier(int multiplier);
// The most pictures a second the display path takes (the refresh rate, or a driver frame limit below it); 0: no ceiling.
// With one set, the multiplier in use is the largest, up to SetMultiplier's, that fits under it at the host's own
// frame rate, re-chosen as that rate changes (1, so no generation, when the host alone is near the ceiling).
// fill > 0 (for 2x on a display whose half is still a fair rate, 100 to 130 Hz): 2x whenever the host alone fills less than this share of the
// ceiling; the host is then held to half of it by its owner, who tells the time it waited by Held(). Chosen(): the multiplier in use.
void SetPresentCeiling(double presentsPerSecond, double fill = 0);
void Held(double seconds);
int Chosen();
// How early a frame's first picture may be ready before its turn without the presenting thread pulling its turns
// forward, as a fraction of a slot (the time between two pictures): 0.5 at the start, 0.05 to 0.5 accepted. This is the
// room for the host's frame time to vary without a picture coming late; it is also time every picture waits. Smaller:
// less delay, less even spacing when the host's frame time is uneven.
void SetSlack(double fractionOfSlot);
// The display's own rate (0: not known). When presents are let through far below it (a driver's or another program's limit), generated pictures would only
// take the places of rendered ones: generation then pauses, and is tried again after a while. blockTest: ms every present is made to take, for a test.
void SetDisplayRate(double presentsPerSecond, double blockTest);

// In place of IDXGISwapChain::Present. Called from the thread that renders; records and executes one command list of
// its own on the queue, hands the result to the presenting thread and returns. Blocks only while the frame before last
// is still being presented. syncInterval as for Present (0 with `tearing` presents with DXGI_PRESENT_ALLOW_TEARING).
void CaptureTo(const char* file, char* text, size_t size);   // test aid: records the presented pictures (f4fg.cpp, Capture)
HRESULT Present(const Frame& frame, UINT syncInterval);

// Optional, at the very start of the host's frame (before its sleep point and before input is read): when the graphics
// card has not yet finished the frame before the one just handed over, waits here until that frame's pictures have been
// presented. That is the wait Present would otherwise make with the next frame already built (and its input already
// old), and made here the driver's low-latency sleep sees a short frame behind a busy card and can do the rest.
// justInTime: after that, waits on until the card is about to finish the frame it is working on, less the host's own time
// for a frame and a margin of 1.5 ms, so the new frame reaches the queue as the card comes free and does not sit in it.
// Returns the milliseconds waited. Does nothing when the card keeps up.
double FrameStart(bool justInTime);

// Waits until everything handed over has been presented (before ResizeBuffers, before reading the debug textures).
void Flush();
// Around IDXGISwapChain::ResizeBuffers: BeforeResize() (waits, lets go of the buffers), the host resizes, then Resize().
void BeforeResize();
bool Resize(UINT width, UINT height, UINT renderWidth, UINT renderHeight);

void GetStats(Stats* out);
// Times of the last presents (QueryPerformanceCounter seconds, oldest first) and whether each was a generated frame.
// Returns the count written (at most `capacity`).
unsigned PresentTimes(double* times, unsigned char* generated, unsigned capacity);
// Test aid: the textures of the frame presented last (first generated picture, and the rendered one), both left in
// D3D12_RESOURCE_STATE_UNORDERED_ACCESS. Valid after Flush() until the next Present.
void DebugLast(ID3D12Resource** generated, ID3D12Resource** rendered);

}   // namespace f4fg
