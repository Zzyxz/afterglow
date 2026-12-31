// Intel's frame generation in the game (F4RHI_FGMAKER=xess; f4xefg.h, docs/port/xess_fg.md). Included by f4rhi.cpp above FgInit.
// The layer keeps copying its picture into "the real swap chain" and presenting it, which is Intel's here. What this adds: before each of those presents the
// frame's number, depth, motion and camera (XePresentHook, which answers S_FALSE: the layer presents), and XeLL at every frame's start (LowLatencyStart).
static void XeIdle() { const UINT64 v = ++g.fenceValue; subq::Signal(g.queue.Get(), g.fence12.Get(), v); WaitForD3D12(v); }   // XeLL's settings may change only while the card has nothing to do
// With it off, the low latency of the card's own maker comes back: on other makers' cards XeLL does nothing without it.
static void XeSwitch(bool on)
{
    if (!on) f4xefg::Enable(false);
    if (lowLat.base == LowLatency::XELL || (on == (lowLat.kind == LowLatency::XELL))) return;
#ifdef F4_ANTILAG2
    if (on && lowLat.kind == LowLatency::ANTILAG && lowLat.told) AMD::AntiLag2DX12::Update(&g_antiLag, false, 0);
#endif
    XeIdle(); f4xell::SetMode(on, fg.xeLimit); lowLat.kind = on ? LowLatency::XELL : lowLat.base; lowLat.told = on;
}
// Whether a generated picture is worth having. On a display that shows at least 130 pictures a second always. On a slower one the game would be held to half
// of its rate for it: 90 to 130, only while the game alone reaches less than 85 % of the rate; below, only while it is slower than half (as f4fg has it).
static bool XeRoom()
{
    const double share = fg.xeRate / fg.asked; if (!(fg.xeRate > 0) || share >= 65) return true;
    const double need = (std::max)(fg.xeBuild, N11_CardMs(fg.layerChain)); if (!(need > 0)) return fg.xeRoom;
    const double alone = 1000 / need, line = fg.xeRate * (fg.xeRate / 2 >= 45 ? 0.85 : 0.5);
    const bool want = fg.xeRoom ? alone < line * 1.08 : alone < line; if (want == fg.xeRoom) { fg.xeWait = 0; return want; }
    if (++fg.xeWait > 90) { fg.xeWait = 0; fg.xeRoom = want; static int said = 0; if (said++ < 20) Log("XeSS-FG: %s: the game alone would show %.0f of the display's %.0f pictures a second", want ? "pictures are generated" : "no pictures are generated", alone, fg.xeRate); }
    return fg.xeRoom;
}
static HRESULT XePresentHook(ID3D12Resource*, UINT)
{
    if (!fg.most) return S_FALSE;
    f4xefg::Presented();   // what became of the last one
    FgKey(); const bool world = FgWorld(), main = OnMainThread();
    if (fg.startedAt > 0) { const double ms = NowMs() - fg.startedAt; fg.xeBuild = fg.xeBuild > 0 ? fg.xeBuild * 0.9 + ms * 0.1 : ms; fg.buildSum += ms; ++fg.buildCount; fg.startedAt = 0; }
    const bool make = world && fg.on && lowLat.kind == LowLatency::XELL && lowLat.told && XeRoom() && f4xefg::Enable(true);
    if (!make) f4xefg::Enable(false);
    fg.xeId = f4xell::Number(fg.xeId);
    if (make) {
        f4xefg::Frame f; f.depth = { fg.depth, fg.takenW, fg.takenH }; f.motion = { fg.motion, fg.takenW, fg.takenH };
        if (fg.useHud && fg.hudless && fg.hudlessAt + 1 == g_presentIndex) { f.hudless = { fg.hudless, fg.width, fg.height }; ++fg.hudFrames; }
        memcpy(f.view, fg.xeView, 64); memcpy(f.projection, fg.constants.viewToClip, 64); memcpy(f.jitter, fg.constants.jitter, 8); memcpy(f.motionScale, fg.constants.mvecScale, 8); f.reset = fg.reset;
        f4xefg::Tag(fg.xeId, &f);
    } else f4xefg::Tag(fg.xeId, nullptr);
    if (world) ++fg.worldFrames; else ++fg.otherFrames;
    fg.reset = !make; fg.making = make; (void)main;
    if (++fg.hostFrames % 600 == 60) {
        static f4xefg::Stats was; static double at = 0; f4xefg::Stats x; f4xefg::GetStats(&x); const double now = NowMs(), slept = f4xell::S().slept; f4xell::S().slept = 0;
        Log("XeSS-FG: %llu rendered frames (%llu in the world, %llu with the picture without the interface, %llu menus, loading or paused); since the last line %llu of them with it on showed %llu pictures, %llu went without (Intel's reason for the latest %d); %.1f rendered frames a second",
            fg.hostFrames, fg.worldFrames, fg.hudFrames, fg.otherFrames, x.frames - was.frames, x.shown - was.shown, x.skipped - was.skipped, x.lastSkip, at > 0 ? 600000 / (now - at) : 0.0);
        Log("XeSS-FG: a frame, average ms: %.2f waited by XeLL before it starts, %.2f from there to its present, the card's time %.2f; XeLL %s, limit %u us a picture", 1000 * slept / 600, fg.buildCount ? fg.buildSum / fg.buildCount : 0.0, N11_CardMs(fg.layerChain), lowLat.kind == LowLatency::XELL && lowLat.told ? "on" : "off", fg.xeLimit);
        was = x; at = now; fg.buildSum = 0; fg.buildCount = 0;
    }
    return S_FALSE;
}
// Phases as in n11_device.h. The buffers belong to Intel's swap chain and go through the layer's ResizeBuffers like any other's.
static void XeResizeHook(int phase, UINT w, UINT h)
{
    if (phase == 3) { if (fg.xe) { f4xefg::Shutdown(); f4xell::Shutdown(); fg.xe = false; lowLat.kind = lowLat.base = LowLatency::OWN; Log("XeSS-FG: shut down with the swap chain"); } return; }
    if (!fg.most) return;
    if (phase == 0) { f4xefg::Enable(false); XeIdle(); return; }
    if (phase == 1) { fg.width = w; fg.height = h; fg.renderW = w; fg.renderH = h; fg.hudCopy.Reset(); fg.hudless = nullptr; fg.reset = true; fg.havePrev = false; fg.leftAt = ~0ull; fg.hudlessAt = ~0ull; return; }
    f4xefg::Enable(false); XeIdle(); fg.most = 0; fg.depth = fg.motion = fg.hudless = nullptr; fg.depthCopy.Reset(); fg.motionCopy.Reset(); fg.hudCopy.Reset(); fg.layerChain = fg.lateChain = nullptr; fg.making = false;
}
static double FgCeiling(HWND window);
// False: not here; everything is as before it was tried, and another maker's may be.
static bool XeInit(IDXGISwapChain* layerChain, HWND window, int asked)
{
    IDXGISwapChain3* real = N11_SwapChain12(layerChain); DXGI_SWAP_CHAIN_DESC1 sd = {}; if (!real || FAILED(real->GetDesc1(&sd))) return false;
    if (sd.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) { Log("XeSS-FG: not with HDR as scRGB (F4RHI_HDR=2)"); return false; }
    const bool hadXell = f4xell::On(); const double t0 = NowMs(); const int most = f4xefg::Init(g.device12.Get(), FgLogLine);
    auto no = [&](const char* why) { Log("XeSS-FG: not available (%s); another maker's frame generation is tried", why); f4xefg::Shutdown(); if (!hadXell) f4xell::Shutdown(); return false; };
    if (!most) return no(f4xefg::Why());
    int shown = asked == 99 ? 2 : asked > most ? most : asked;
    const HRESULT hr = N11_ReplaceSwapChain(layerChain, [](void* user, IDXGIFactory2* factory, HWND w, const DXGI_SWAP_CHAIN_DESC1* d, IDXGISwapChain3** out) { return f4xefg::MakeSwapChain(factory, w, d, g.queue.Get(), *static_cast<int*>(user), out); }, &shown);
    if (FAILED(hr)) return no(f4xefg::Why()[0] ? f4xefg::Why() : "the swap chain could not be replaced");
    fg.xeRate = FgCeiling(window); fg.xeLimit = fg.xeRate > 0 ? (UINT)(1e6 / fg.xeRate + 0.5) : 0;   // pictures shown a second are kept just under the display's rate, at the frame's start
    fg.xe = true; fg.asked = shown; fg.width = fg.renderW = sd.Width; fg.height = fg.renderH = sd.Height; fg.layerChain = layerChain; fg.useHud = !EnvIs("F4RHI_FGHUD", "0"); fg.reset = true; fg.hold = fg.ceiling = 0; fg.fill = false; fg.most = most;
    lowLat.base = lowLat.kind; if (lowLat.kind == LowLatency::REFLEX) lowLat.base = LowLatency::OWN;   // (ReflexInit comes after this and starts nothing then)
    fg.on = true; if (lowLat.kind == LowLatency::XELL) { f4xell::SetMode(true, fg.xeLimit); lowLat.told = true; } else XeSwitch(true);
    N11_SetPresentHook(XePresentHook, XeResizeHook);
    Log("frame generation: Intel XeSS, %dx, ready in %.0f ms; pictures held to %.0f a second (0: no limit); swap chain %ux%u format %d; the picture without the interface %s", shown, NowMs() - t0, fg.xeRate, sd.Width, sd.Height, (int)sd.Format, fg.useHud ? "is used when the game hands it over" : "is ignored (F4RHI_FGHUD=0)");
    return true;
}
