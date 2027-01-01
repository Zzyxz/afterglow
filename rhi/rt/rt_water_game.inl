// Water in the game's frame (F4RHI_RTREFLECT_WATER=1): what it mirrors, its waves, its depth and its foam. Included by rt_reflect_game.inl.
// A pass of its own (rtp::Reflections with waterOnly), so that it runs whatever F4RHI_RTREFLECT is: until 2026-12-29 the two shared one, and
// F4RHI_RTREFLECT=metal silently left the water to the game.
//   Direct3D 12, after the other passes: the water the game registered (f4rhi.cpp, WaterSeen / WaterGather) is met by a ray for every rendered pixel;
//     from there one ray to what is mirrored, one straight down to the bed and one to the sun (rt_reflect.hlsl `water`); the resolve pass puts
//     waves, depth and foam together (rt_water.hlsli)                                                              (WaterRun12)
//   Direct3D 11, after the game has drawn its own water into the lit scene (target 1), before tone mapping:         (WaterDraw11)
//     scene = light to add + scene x (1 - what covers it) x what the way through the water leaves of each colour
// The game's shaders and its water meshes stay as they are, so water changed by other mods gets the same treatment.
//   F4RHI_RTREFLECT_WATER_FAR      0: a mirror ray that meets nothing leaves the game's water as it is
//   F4RHI_RTREFLECT_WATER_RIPPLE   the faint ripples that are there without waves (1)
//   F4RHI_RTREFLECT_WATER_GAIN     multiplies the Fresnel share (1; never over 0.9)
//   F4RHI_RTREFLECT_WATER_REACH    the mirror ray's length in game units (8192)
//   F4RHI_RTREFLECT_WATER_MAXDIST  water further from the camera than this is left alone (24000)
//   F4RHI_WAVES (live)             0: the ripples alone. _HEIGHT crest to trough (16 units), _LENGTH (520), _HEADING degrees (35)
//   F4RHI_FOAM (live)              0..2, 0: none
//   F4RHI_WATER_COLOUR (live)      0..2: the water's own colour and what it takes from the bed's light; 0: as the game draws it
static struct RtWater {
    bool read = false, failed = false; rtp::Reflections pass; UINT width = 0, height = 0, inWidth = 0, inHeight = 0;
    std::vector<float> tris; ComPtr<ID3D11Texture2D> out11; ComPtr<ID3D12Resource> out12; ComPtr<ID3D11ShaderResourceView> outSrv; ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11BlendState> mix;
    UINT64 inputsAt = 0, ranAt = 0, lookAt = 0; long frames = 0, drawn = 0;
} rfw;
static void WaterRead()
{
    if (rfw.read) return; rfw.read = true; ReflectRead();   // (its scene copy, F4RHI_RTREFLECT_REUSE, is used here too)
    rtp::ReflectSettings& s = rfw.pass.settings;
    auto num = [](const char* name, float d, float lo, float hi) { char t[32]; const float f = GetEnvironmentVariableA(name, t, sizeof t) ? (float)atof(t) : d; return f >= lo && f <= hi ? f : d; };
    s.water = s.waterOnly = true; s.ratio = 1; s.denoise = false; s.rawOut = false; s.reuse = rfl.reuse; s.waterFar = !EnvIs("F4RHI_RTREFLECT_WATER_FAR", "0");
    s.waterRipple = num("F4RHI_RTREFLECT_WATER_RIPPLE", 1, 0, 10); s.waterGain = num("F4RHI_RTREFLECT_WATER_GAIN", 1, 0, 100);
    s.waterReach = num("F4RHI_RTREFLECT_WATER_REACH", 8192, 16, 1e6f); s.waterMaxDist = num("F4RHI_RTREFLECT_WATER_MAXDIST", 24000, 16, 1e6f);
}
static void WaterLive()
{
    if (rfw.lookAt && g_presentIndex - rfw.lookAt < 15) return; rfw.lookAt = g_presentIndex;
    auto num = [](const char* name, float d, float lo, float hi) { char t[32]; const float f = f4opt::Env(name, t, sizeof t) ? (float)atof(t) : d; return f >= lo && f <= hi ? f : d; };
    rtp::ReflectSettings& s = rfw.pass.settings; const float tall = num("F4RHI_WAVES", 0, 0, 1) > 0 ? num("F4RHI_WAVES_HEIGHT", 16, 1, 400) : 0, foam = num("F4RHI_FOAM", 0, 0, 2), depth = num("F4RHI_WATER_COLOUR", 0, 0, 2);
    s.waveLength = num("F4RHI_WAVES_LENGTH", 520, 50, 10000); s.waveHeading = num("F4RHI_WAVES_HEADING", 35, 0, 360) * 0.01745329f;
    if (tall != s.waveTall || foam != s.waterFoam || depth != s.waterDepth) Log("better water: waves %.0f units, foam %.2f, depth colour %.2f", tall, foam, depth);
    s.waveTall = tall; s.waterFoam = foam; s.waterDepth = depth;
}
static bool WaterInputs11()
{
    WaterRead(); if (rfw.failed || EnvIs("F4RHI_RTREFLECT_SHOW", "0")) return false;
    HRESULT hr;
    if (!rfw.ps) {
        // (WaterPack, rt_water.hlsli: the half float's bits less 1024 are cover x 192 + way)
        // way x exp(-way / 150): the bed of shallow water takes the water's hue; under deep water the game shows no bed any more, and what is bright there is the sun on the surface, which keeps its colour
        static const char kMix[] = "Texture2D<float4> t : register(t0);\nvoid ps(float4 pos : SV_Position, out float4 add : SV_Target0, out float4 keep : SV_Target1) { float4 c = t.Load(int3(pos.xy, 0)); if (!(c.a < 0)) discard;\n"
            " uint b = max(f32tof16(-c.a), 1024) - 1024; float way = (b % 192) / 191.0; way *= way * 600; way *= exp(-way / 150);\n add = float4(max(c.rgb, 0), 0); keep = float4((1 - (b / 192) / 159.0) * exp(-way * float3(0.0075, 0.0022, 0.0034)), 1); }\n";
        ComPtr<ID3DBlob> p, err; D3D11_BLEND_DESC mix = {}; D3D11_RENDER_TARGET_BLEND_DESC& b = mix.RenderTarget[0]; b.BlendEnable = TRUE; b.SrcBlend = D3D11_BLEND_ONE; b.DestBlend = D3D11_BLEND_SRC1_COLOR; b.BlendOp = D3D11_BLEND_OP_ADD;
        b.SrcBlendAlpha = D3D11_BLEND_ZERO; b.DestBlendAlpha = D3D11_BLEND_ONE; b.BlendOpAlpha = D3D11_BLEND_OP_ADD; b.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
        if (FAILED(hr = D3DCompile(kMix, sizeof kMix - 1, "water", nullptr, nullptr, "ps", "ps_5_0", 0, 0, &p, &err)) || FAILED(hr = g.device11->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, &rfw.ps)) || FAILED(hr = g.device11->CreateBlendState(&mix, &rfw.mix))) {
            Log("better water: the draw's Direct3D 11 shader -> 0x%08lx %s; off", hr, err ? (const char*)err->GetBufferPointer() : ""); rfw.failed = true; return false; }
    }
    if (rfw.inWidth != dv.width || rfw.inHeight != dv.height || !rfw.out11) {
        WaitForD3D12(dv.lastSubmitted); rfw.out11.Reset(); rfw.out12.Reset(); rfw.outSrv.Reset();
        D3D11_TEXTURE2D_DESC s = {}; s.Width = dv.width; s.Height = dv.height; s.MipLevels = 1; s.ArraySize = 1; s.SampleDesc.Count = 1; s.Usage = D3D11_USAGE_DEFAULT;
        s.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE; s.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; s.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(hr = ShareAs(s, rfw.out11, rfw.out12)) || FAILED(hr = g.device11->CreateShaderResourceView(rfw.out11.Get(), nullptr, &rfw.outSrv))) { Log("better water: shared result texture -> 0x%08lx; off", hr); rfw.failed = true; return false; }
        rfw.inWidth = dv.width; rfw.inHeight = dv.height;
    }
    rfw.inputsAt = g_presentIndex + 1; return true;
}
// The motion of what each pixel shows (F4RHI_MIRROR_MOTION, live; docs\port\mirror_motion.md), for the upscaler and frame generation: the water pass's where it
// ran this frame (it starts from the reflections'), or the reflections'. Not for Ray Reconstruction, which has the reflections' ray lengths instead.
static struct { UINT64 at = 0, readAt = 0; ID3D12Resource* map = nullptr; bool on = false; long used = 0; } mirrorMotion;
static bool MirrorMotionOn()
{
    if (!mirrorMotion.readAt || g_presentIndex - mirrorMotion.readAt > 15) { char t[8]; mirrorMotion.readAt = g_presentIndex; mirrorMotion.on = f4opt::Env("F4RHI_MIRROR_MOTION", t, sizeof t) && t[0] == '1'; }
    return mirrorMotion.on && !RrActive();
}
static ID3D12Resource* MirrorMotion(ID3D12Resource* game)   // in the common state, and to be left so
{
    if (mirrorMotion.at != g_presentIndex + 1 || !mirrorMotion.map || !game) return game;
    const D3D12_RESOURCE_DESC a = game->GetDesc(), b = mirrorMotion.map->GetDesc(); if (a.Width != b.Width || a.Height != b.Height) return game;
    if (++mirrorMotion.used == 1) Log("mirror motion: the upscaler gets the motion of what water and mirrors show"); return mirrorMotion.map;
}
// False: no water in view, or it could not run; nothing is drawn then.
static bool WaterRun12(const rtp::Frame& frame, bool reset)
{
    if (rfw.failed || rfw.inputsAt != g_presentIndex + 1) return false;
    rtp::ReflectSettings& s = rfw.pass.settings;
    WaterGather(rn.posAdjustNow, frame.c.cameraPos, s.waterMaxDist, rtp::Reflections::kWaterTriangles, rfw.tris); if (rfw.tris.empty()) return false;   // in the scene's space (the same PosAdjust the instances were given)
    if (rfw.width != dv.width || rfw.height != dv.height) {
        if (rfw.width) WaitForD3D12((std::max)(dv.lastSubmitted, g.fenceValue)); rfw.width = rfw.height = 0;
        if (!rfw.pass.Init(rt.device.Get(), dv.width, dv.height, 16)) { Log("better water: Init failed (%s); off", rfw.pass.Error()); rfw.failed = true; return false; }
        rfw.pass.mark = [](ID3D12GraphicsCommandList4* l, const char* name) { Crumb(l, name); g_gpuTime.Mark(l, !strcmp(name, "reflect water") ? "water trace" : "water shade"); };
        rfw.pass.SetMaterialTexture(0, scene.atlas12.Get(), DXGI_FORMAT_R8G8B8A8_UNORM); if (scene.mask12) rfw.pass.SetMaterialTexture(5, scene.mask12.Get(), DXGI_FORMAT_R8G8B8A8_UNORM); if (scene.table12) rfw.pass.SetMaterialTexture(1, scene.table12.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
        rfw.width = dv.width; rfw.height = dv.height; reset = true;
        Log("better water: ready at %ux%u; mirror rays of %.0f units off water within %.0f units; %.0f MB of textures", dv.width, dv.height, s.waterReach, s.waterMaxDist, rfw.pass.TextureBytes() / 1048576.0);
    }
    WaterLive(); if (reset || rfw.ranAt != g_presentIndex) rfw.pass.ResetHistory();
    { float w[4]; WaveLook(w); s.waterTime = fmodf(w[0], 3600); for (int i = 0; i < 2; ++i) s.waterAt[i] = fmodf(rn.posAdjustNow[i], 65536.0f); }   // the game's own clock: a paused game's water stands still
    {   // the loaded cells: 5 x 5 round the camera's own, or as many more as there is water in (uGridsToLoad)
        float half = 10240; for (int i = 0; i < 2; ++i) s.waterEdge[i] = (floorf((frame.c.cameraPos[i] + rn.posAdjustNow[i]) / 4096) + 0.5f) * 4096 - rn.posAdjustNow[i];
        for (size_t i = 0; i < rfw.tris.size(); i += 3) half = (std::max)(half, (std::max)(fabsf(rfw.tris[i] - s.waterEdge[0]), fabsf(rfw.tris[i + 1] - s.waterEdge[1])));
        s.waterEdge[2] = half; }
    rtp::ReflectFrame f; f.scene = frame; f.skyDome = SkyDome12(); f.scene.lit = nullptr; s.motion = MirrorMotionOn(); s.waterMoves = !RrActive() && !(g_rtTune & 4096);   // ("rttune 4096": held, as before) 
    if (s.motion) { if (ID3D12Resource* m = WetMotion()) f.scene.motion = m; else if (rfl.ranAt == g_presentIndex + 1 && rfl.pass.settings.motion) f.scene.motion = rfl.pass.Motion(); }
    f.water = rfw.tris.data(); f.waterTriangles = (UINT)(rfw.tris.size() / 9);
    const bool color = rfl.reuse && rfl.color12 && rfl.colorAt == g_presentIndex && !reset; f.prevColor = color ? rfl.color12.Get() : nullptr;   // the copy made in the frame just before this one (ReflectKeepScene)
    f.scale[0] = g_renderRatio[0]; f.scale[1] = g_renderRatio[1];
    { const float toNdc[2] = { 2.0f / RenderW(), -2.0f / RenderH() }; for (int i = 0; i < 2; ++i) { f.jitter[i] = frame.c.jitter[i] * toNdc[i]; f.prevJitter[i] = frame.c.prevJitter[i] * toNdc[i]; } }   // (as ReflectRun12)
    const D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    if (color) Transition(f.prevColor, D3D12_RESOURCE_STATE_COMMON, kRead);
    rfw.pass.Run(rt.list.Get(), f);
    if (color) Transition(f.prevColor, kRead, D3D12_RESOURCE_STATE_COMMON);
    Transition(rfw.pass.Result(), kRead, D3D12_RESOURCE_STATE_COPY_SOURCE); Transition(rfw.out12.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    { const UINT w = (std::min)((UINT)RenderW(), dv.width), h = (std::min)((UINT)RenderH(), dv.height);
      D3D12_TEXTURE_COPY_LOCATION dst = {}, src = {}; dst.pResource = rfw.out12.Get(); src.pResource = rfw.pass.Result(); dst.Type = src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
      const D3D12_BOX box = { 0, 0, 0, w, h, 1 }; g.list->CopyTextureRegion(&dst, 0, 0, 0, &src, &box); }
    Transition(rfw.out12.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON); Transition(rfw.pass.Result(), D3D12_RESOURCE_STATE_COPY_SOURCE, kRead);
    rfw.ranAt = g_presentIndex + 1;
    if (++rfw.frames % 600 == 30) { Log("better water: %u triangles this frame; the eye %.1f units above the nearest; frames with water %ld, drawn %ld; water geometries registered %ld (refused %ld)", f.waterTriangles, frame.c.cameraPos[2] - rfw.tris[2], rfw.frames, rfw.drawn, g_waterSeen.exchange(0), g_waterRefused.load()); }
    return true;
}
static void WaterDraw11(const game::RendererData* rd, UINT main)
{
    if (rfw.failed || rfw.ranAt != g_presentIndex + 1 || !rfw.outSrv || !rfw.ps) return;
    ID3D11RenderTargetView* target = main < 101 ? rd->renderTargets[main].rtView : nullptr; if (!target) return;
    ID3D11DeviceContext* c = dv.deferred.Get(); D3D11_VIEWPORT v = { 0, 0, (float)RenderW(), (float)RenderH(), 0, 1 }; ID3D11ShaderResourceView* sr = rfw.outSrv.Get(); const float factor[4] = { 1, 1, 1, 1 };
    c->RSSetViewports(1, &v); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); c->VSSetShader(dv.vs11.Get(), nullptr, 0); c->PSSetShaderResources(0, 1, &sr);
    c->OMSetRenderTargets(1, &target, nullptr); c->OMSetBlendState(rfw.mix.Get(), factor, ~0u); c->PSSetShader(rfw.ps.Get(), nullptr, 0); c->Draw(3, 0);
    ComPtr<ID3D11CommandList> cl; if (SUCCEEDED(c->FinishCommandList(FALSE, &cl))) { g.context11->ExecuteCommandList(cl.Get(), TRUE); ++rfw.drawn; }   // TRUE: the game's own state is put back
}
