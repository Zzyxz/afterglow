// HDR display output (docs/port/hdr_output.md).
//
// Included into rhi\f4rhi.cpp after ContextState11. Uses from there: g, Log, EnvIs, ComPtr, ContextState11,
// g_presentIndex, N11_Park / N11_Resource12. The layer's side is rhi\native\n11_hdr.h.
//
//   F4RHI_HDR=1            HDR10 output (R10G10B10A2, ST.2084, BT.2020) when the display the game's window is on reports
//                          HDR as active; otherwise a line in the log and the game runs exactly as without the switch.
//                          Native mode only. Nothing of Windows' display configuration is ever changed.
//   F4RHI_HDR=scrgb        the same with an scRGB swap chain (R16G16B16A16 float, linear, BT.709 primaries).
//   F4RHI_HDR=force / forcescrgb   tests: the display's report is ignored (the desktop compositor converts).
//   F4RHI_HDR_PAPERWHITE=<nits>    what the game's white (1.0 after its tone map) is shown at. Default 200.
//   F4RHI_HDR_PEAK=<nits>          the display's peak instead of the one it reports.
//   F4RHI_HDR_UI=<nits>            white of menus, HUD, Pip-Boy screen text, subtitles. Default: paper white.
//   F4RHI_HDR_SHOULDER=<0.2..0.9>  the brightness (linear, 1 = paper white) from which on highlights are raised. Default 0.5.
//   F4RHI_HDR_COLOUR=<0..100>      how much of the game's own hue a raised highlight keeps (default 100); the rest is the scene's.
//   F4RHI_HDR_GAMUT=<0..1>         0 (default): BT.709 colours are shown as they are. Above: that share of the colour is
//                          read as BT.2020 (more saturated; not what the game's artists saw).
//   F4RHI_HDR_GAMMA=srgb           the 8-bit signal is decoded with the sRGB curve instead of a 2.2 power (default 2.2:
//                          what an SDR display does with it; srgb: what Windows does with an SDR window on an HDR desktop).
//   F4RHI_HDR_TONEMAP=0            highlights are not raised: the SDR picture in the HDR signal.
//   F4RHI_HDR_DEBUG=<n>            1 luminance in steps (legend in the doc), 2 grey picture with everything over paper
//                          white orange and everything at the display's peak magenta, 3 the interface only, 4 the picture
//                          with nothing above white, 5 how much is raised (red). "hdrdebug N" in the F4RHI_CONSOLE list changes it.
//   F4RHI_HDR_UICLAMP=0            the menus' drawing is not held to interface white (default 1: an additive HUD element over a
//                          bright background ends at white, as in the 8-bit picture; costs a copy of the back buffer a frame).
//   F4RHI_HDR_SHOTFLOAT=1          screenshots (f4rhi_shots) also save NAME_nn.pfm: linear BT.709 in nits, 32-bit floats.
#include "hdr/hdr_math.h"
#include "hdr/hdr_shaders.h"
#include "hdr/hdr_hook.h"      // g_hdrHook, HdrHookInstall: finds the game's tone map at ID3D11Device::CreatePixelShader
#include "native/n11_hdr.h"
extern "C" void N11_SetHdr(int want, void (*encode)(ID3D11Texture2D*, ID3D11Texture2D*));
extern "C" int N11_HdrInfo(IDXGISwapChain* layer, N11HdrInfo* out);

static struct HdrOut {
    int want = -1; bool on = false, tonemap = true, srgb = false, shotFloat = false, uiClamp = true; int mode = 0;
    double paper = 200, ui = 200, peak = 1000, shoulder = 0.5, gamut = 0; std::atomic<int> view{ 0 };
    N11HdrInfo info = {};
    bool tried = false, ready = false; unsigned long long presents = 0, failed = 0;
    ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps, liftPs; ComPtr<ID3D11Buffer> args, liftArgs, eye; ComPtr<ID3D11VertexShader> liftVs; ComPtr<ID3D11SamplerState> smooth;
    ComPtr<ID3D11Texture2D> scene, light, plain; ComPtr<ID3D11ShaderResourceView> sceneSrv, lightSrv; UINT sceneW = 0, sceneH = 0; UINT64 sceneAt = ~0ull, liftAt = ~0ull; unsigned long long lifted = 0, without = 0; double keep = 1; bool toneBad = false;
    ComPtr<ID3D11RasterizerState> raster; ComPtr<ID3D11DepthStencilState> noDepth; ComPtr<ID3D11BlendState> noBlend;
    ComPtr<ID3D11Texture2D> before, hudEncoded, shot8; UINT64 beforeAt = ~0ull;
} g_out;

static bool HdrOutOn() { return g_out.on; }
static IDXGISwapChain* g_hdrChain = nullptr;   // the layer's swap chain (not the proxy), no reference held

// Before the device and the swap chain are made (native mode): what is asked of the layer.
static void HdrOutBefore()
{
    char e[32] = ""; f4opt::Env("F4RHI_HDR", e, sizeof e);
    g_out.want = !_stricmp(e, "1") || !_stricmp(e, "hdr10") ? 1 : !_stricmp(e, "scrgb") ? 2 : !_stricmp(e, "force") ? 5 : !_stricmp(e, "forcescrgb") ? 6 : 0;
    if (g_out.want && EnvIs("F4RHI_HDR_PRETEND", "sdr")) g_out.want |= 8;   // tests: the display is taken as SDR
    N11_SetHdr(g_out.want, nullptr);   // the pass is named once the swap chain has turned out to be HDR
}

static void HdrOutPresent(ID3D11Texture2D* back, ID3D11Texture2D* encoded);
static void HdrOutTone();
extern "C" void N11_SetToneMap(void (*before)());
// The numbers that may change while the game runs, once more.
static double HdrOutNumber(const char* name, double otherwise, double least, double most) { char e[32]; double v = f4opt::Env(name, e, sizeof e) && atof(e) > 0 ? atof(e) : otherwise; return v < least ? least : v > most ? most : v; }
static void HdrOutRead()
{
    const double paper = g_out.paper, ui = g_out.ui, peak = g_out.peak; char e[32];
    g_out.paper = HdrOutNumber("F4RHI_HDR_PAPERWHITE", 200, 40, 1000); g_out.ui = HdrOutNumber("F4RHI_HDR_UI", g_out.paper, 40, 1000);
    const double reported = g_out.info.maxNits >= 100 && g_out.info.maxNits <= 10000 ? g_out.info.maxNits : 1000;
    g_out.peak = HdrOutNumber("F4RHI_HDR_PEAK", reported, g_out.paper, 10000); g_out.keep = f4opt::Env("F4RHI_HDR_COLOUR", e, sizeof e) ? atof(e) / 100 : 1;
    if (g_out.on && (paper != g_out.paper || ui != g_out.ui || peak != g_out.peak)) Log("HDR output: paper white %.0f nits, interface white %.0f nits, peak %.0f nits", g_out.paper, g_out.ui, g_out.peak);
}
// After it: what the display said and what the swap chain became.
static void HdrOutAfter(IDXGISwapChain* layerChain, ID3D11Device* device)
{
    if (g_out.want <= 0 || !layerChain || !device) return;
    const int mode = N11_HdrInfo(layerChain, &g_out.info); const N11HdrInfo& n = g_out.info;
    if (n.outputFound) Log("HDR output: the display %ls reports colour space %d (%s), %d bits a colour, luminance %.3f to %.0f nits, %.0f nits full frame", n.device, n.colorSpace, n.colorSpace == 12 ? "HDR10: HDR is active" : n.colorSpace == 0 ? "sRGB: HDR is not active" : "neither sRGB nor HDR10", n.bitsPerColor, n.minNits, n.maxNits, n.maxFullFrameNits);
    else Log("HDR output: the display the window is on was not found among the adapters' outputs");
    if (!mode) { Log("HDR output: off: %s. The game runs as without F4RHI_HDR (swap chain format %u). Windows' own setting is not touched: switch HDR on there (Settings, System, Display) and start the game again", n.outputFound && n.colorSpace == 12 ? "the system refused the HDR swap chain (see the line above)" : "HDR is not active on this display", n.format); return; }
    char e[32]; HdrOutRead(); const bool named = f4opt::Env("F4RHI_HDR_PEAK", e, sizeof e) && atof(e) > 0, reported = n.maxNits >= 100 && n.maxNits <= 10000;
    g_out.shoulder = HdrOutNumber("F4RHI_HDR_SHOULDER", 0.5, 0.2, 0.9);
    g_out.gamut = GetEnvironmentVariableA("F4RHI_HDR_GAMUT", e, sizeof e) ? atof(e) : 0; if (g_out.gamut < 0) g_out.gamut = 0; if (g_out.gamut > 1) g_out.gamut = 1;
    g_out.srgb = EnvIs("F4RHI_HDR_GAMMA", "srgb"); g_out.tonemap = !EnvIs("F4RHI_HDR_TONEMAP", "0"); g_out.shotFloat = EnvIs("F4RHI_HDR_SHOTFLOAT", "1"); g_out.uiClamp = !EnvIs("F4RHI_HDR_UICLAMP", "0");
    g_out.view = GetEnvironmentVariableA("F4RHI_HDR_DEBUG", e, sizeof e) ? atoi(e) : 0;
    g_out.mode = mode; g_out.on = true; N11_SetHdr(g_out.want, HdrOutPresent);
    Log("HDR output: on, %s (swap chain format %u)%s; paper white %.0f nits, interface white %.0f nits, peak %.0f nits (%s), highlights raised from %.2f of white on, gamut expansion %.2f, 8-bit signal decoded as %s, menus held to interface white %d, debug view %d",
        mode == 2 ? "scRGB" : "HDR10", n.format, n.forced ? ", forced although the display does not report HDR" : "", g_out.paper, g_out.ui, g_out.peak, named ? "F4RHI_HDR_PEAK" : reported ? "as the display reports" : "the display reports none: assumed",
        g_out.shoulder, g_out.gamut, g_out.srgb ? "sRGB" : "a 2.2 power", g_out.uiClamp ? 1 : 0, g_out.view.load());
    if (!g_out.tonemap) { Log("HDR output: highlights are not raised (F4RHI_HDR_TONEMAP=0): the SDR picture in the HDR signal"); return; }
    g_hdrHook.say = Log; g_hdrHook.mark = N11_MarkExposure; if (HdrHookInstall(device)) N11_SetToneMap(HdrOutTone); else Log("HDR output: the device could not be hooked: highlights are not raised");
}

static bool HdrOutReady()
{
    if (g_out.tried) return g_out.ready;
    g_out.tried = true; ID3D11Device* device = g.device11.Get(); ComPtr<ID3DBlob> v, p, err; HRESULT hr;
    if (FAILED(hr = D3DCompile(kHdrEncode, sizeof kHdrEncode - 1, "hdrencode", nullptr, nullptr, "vs", "vs_5_0", 0, 0, &v, &err)) ||
        FAILED(hr = D3DCompile(kHdrEncode, sizeof kHdrEncode - 1, "hdrencode", nullptr, nullptr, "ps", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &p, &err))) {
        Log("HDR output: the encoding pass does not compile (0x%08lx): %s", hr, err ? (const char*)err->GetBufferPointer() : ""); return false; }
    ComPtr<ID3DBlob> lv, lp; if (FAILED(hr = D3DCompile(kHdrLift, sizeof kHdrLift - 1, "hdrlift", nullptr, nullptr, "vs", "vs_5_0", 0, 0, &lv, &err)) || FAILED(hr = D3DCompile(kHdrLift, sizeof kHdrLift - 1, "hdrlift", nullptr, nullptr, "ps", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &lp, &err))) {
        Log("HDR output: the highlight pass does not compile (0x%08lx): %s", hr, err ? (const char*)err->GetBufferPointer() : ""); return false; }
    D3D11_BUFFER_DESC lb = {}; lb.ByteWidth = 48; lb.Usage = D3D11_USAGE_DYNAMIC; lb.BindFlags = D3D11_BIND_CONSTANT_BUFFER; lb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE; D3D11_BUFFER_DESC eb = {}; eb.ByteWidth = 32; eb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SAMPLER_DESC sm = {}; sm.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT; sm.AddressU = sm.AddressV = sm.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sm.MaxLOD = 0;
    if (FAILED(hr = device->CreateVertexShader(lv->GetBufferPointer(), lv->GetBufferSize(), nullptr, &g_out.liftVs)) || FAILED(hr = device->CreatePixelShader(lp->GetBufferPointer(), lp->GetBufferSize(), nullptr, &g_out.liftPs)) || FAILED(hr = device->CreateBuffer(&lb, nullptr, &g_out.liftArgs)) ||
        FAILED(hr = device->CreateBuffer(&eb, nullptr, &g_out.eye)) || FAILED(hr = device->CreateSamplerState(&sm, &g_out.smooth))) { Log("HDR output: objects of the highlight pass -> 0x%08lx", hr); return false; }
    D3D11_BUFFER_DESC bd = {}; bd.ByteWidth = 32; bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    D3D11_RASTERIZER_DESC r = {}; r.FillMode = D3D11_FILL_SOLID; r.CullMode = D3D11_CULL_NONE; r.DepthClipEnable = TRUE;
    D3D11_DEPTH_STENCIL_DESC d = {}; d.DepthEnable = FALSE; d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO; d.DepthFunc = D3D11_COMPARISON_ALWAYS;
    D3D11_BLEND_DESC bl = {}; bl.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(hr = device->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, &g_out.vs)) || FAILED(hr = device->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, &g_out.ps)) ||
        FAILED(hr = device->CreateBuffer(&bd, nullptr, &g_out.args)) || FAILED(hr = device->CreateRasterizerState(&r, &g_out.raster)) || FAILED(hr = device->CreateDepthStencilState(&d, &g_out.noDepth)) || FAILED(hr = device->CreateBlendState(&bl, &g_out.noBlend))) {
        Log("HDR output: objects of the encoding pass -> 0x%08lx", hr); return false; }
    return g_out.ready = true;
}

// One triangle: `from` (the float back buffer or a copy of it) into `to`. mode: 1 HDR10, 2 scRGB, 3 the 8-bit picture.
// The caller keeps the context's state.
static bool HdrOutDraw(ID3D11DeviceContext* c, ID3D11Texture2D* from, ID3D11Texture2D* to, int mode, int view, ID3D11Texture2D* before)
{
    ID3D11Device* device = g.device11.Get(); ComPtr<ID3D11ShaderResourceView> srv, was; ComPtr<ID3D11RenderTargetView> rtv;
    if (FAILED(device->CreateShaderResourceView(from, nullptr, &srv)) || FAILED(device->CreateRenderTargetView(to, nullptr, &rtv))) return false;
    if (before && FAILED(device->CreateShaderResourceView(before, nullptr, &was))) before = nullptr; if (view == 3 && !before) view = 0;
    D3D11_TEXTURE2D_DESC td; to->GetDesc(&td);
    D3D11_MAPPED_SUBRESOURCE map; if (FAILED(c->Map(g_out.args.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return false;
    struct { float ui, peak, paper, gamut; int mode, view, srgb, uiClamp; } a = { (float)g_out.ui, (float)g_out.peak, (float)g_out.paper, (float)g_out.gamut, mode, view, g_out.srgb ? 1 : 0, before ? 1 : 0 };
    memcpy(map.pData, &a, sizeof a); c->Unmap(g_out.args.Get(), 0);
    D3D11_VIEWPORT v = { 0, 0, (float)td.Width, (float)td.Height, 0, 1 }; D3D11_RECT sc = { 0, 0, (LONG)td.Width, (LONG)td.Height }; const float factor[4] = {};
    ID3D11ShaderResourceView* in[2] = { srv.Get(), was.Get() }; ID3D11ShaderResourceView* none[2] = {}; ID3D11RenderTargetView* target = rtv.Get(); ID3D11Buffer* cb = g_out.args.Get();
    c->PSSetShaderResources(0, 2, none);
    c->OMSetRenderTargets(1, &target, nullptr); c->OMSetBlendState(g_out.noBlend.Get(), factor, 0xffffffff); c->OMSetDepthStencilState(g_out.noDepth.Get(), 0);
    c->RSSetState(g_out.raster.Get()); c->RSSetViewports(1, &v); c->RSSetScissorRects(1, &sc);
    c->IASetInputLayout(nullptr); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->VSSetShader(g_out.vs.Get(), nullptr, 0); c->PSSetShader(g_out.ps.Get(), nullptr, 0); c->GSSetShader(nullptr, nullptr, 0); c->HSSetShader(nullptr, nullptr, 0); c->DSSetShader(nullptr, nullptr, 0);
    c->PSSetShaderResources(0, 2, in); c->PSSetConstantBuffers(0, 1, &cb);
    c->Draw(3, 0);
    c->PSSetShaderResources(0, 2, none); ID3D11RenderTargetView* noRt = nullptr; c->OMSetRenderTargets(1, &noRt, nullptr);
    return true;
}

// A texture like `like` with another format, made again when the size changes.
static bool HdrOutTexture(ComPtr<ID3D11Texture2D>& t, ID3D11Texture2D* like, DXGI_FORMAT format)
{
    D3D11_TEXTURE2D_DESC want; like->GetDesc(&want); D3D11_TEXTURE2D_DESC have = {}; if (t) t->GetDesc(&have);
    if (t && have.Width == want.Width && have.Height == want.Height && have.Format == format) return true;
    D3D11_TEXTURE2D_DESC m = {}; m.Width = want.Width; m.Height = want.Height; m.MipLevels = 1; m.ArraySize = 1; m.SampleDesc.Count = 1; m.Format = format; m.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    t.Reset(); return SUCCEEDED(g.device11->CreateTexture2D(&m, nullptr, &t));
}

// The layer's call at the start of every Present while HDR is on (any thread that presents: the loading screen's too).
static void HdrOutPresent(ID3D11Texture2D* back, ID3D11Texture2D* encoded)
{
    if (!back || !encoded || !HdrOutReady()) { if (g_out.failed++ == 0) Log("HDR output: the encoding pass is not available: the picture is not shown"); return; }
    ID3D11DeviceContext* c = g.context11.Get(); const int view = g_out.view.load();
    { ContextState11 saved(c);
      if (!HdrOutDraw(c, back, encoded, g_out.mode, view, g_out.beforeAt == g_presentIndex ? g_out.before.Get() : nullptr) && g_out.failed++ == 0) Log("HDR output: the encoding pass could not draw"); }
    if (++g_out.presents % 6000 == 600) Log("HDR output: %llu presents encoded, %llu failed; highlights raised in %llu pictures, %llu had no scene; debug view %d",
        g_out.presents, g_out.failed, g_out.lifted, g_out.without, view);
}

// From the layer, at the tone map's draw: the scene's light as the game's effects find it, the light the eye is used to and the settings of this place are kept.
static void HdrOutTone()
{
    if (!g_out.on || g_out.toneBad || !HdrOutReady()) return; ID3D11DeviceContext* const c = g.context11.Get(); ID3D11Device* const dev = g.device11.Get();
    ComPtr<ID3D11ShaderResourceView> v[3]; ComPtr<ID3D11Buffer> cb; ID3D11ShaderResourceView* raw[3] = {}; c->PSGetShaderResources(0, 3, raw); for (int i = 0; i < 3; ++i) v[i].Attach(raw[i]); c->PSGetConstantBuffers(2, 1, &cb); if (!v[1] || !v[2] || !cb) return;
    // The scene and its glow are t1 and t0 in 1.10.163, t0 and t1 in 1.11.240: the scene is the wider one.
    if (v[0]) { UINT wide[2] = {}; for (int i = 0; i < 2; ++i) { ComPtr<ID3D11Resource> r; v[i]->GetResource(&r); ComPtr<ID3D11Texture2D> x; if (SUCCEEDED(r.As(&x))) { D3D11_TEXTURE2D_DESC q; x->GetDesc(&q); wide[i] = q.Width; } } if (wide[0] > wide[1]) std::swap(v[0], v[1]); }
    D3D11_BUFFER_DESC bd; cb->GetDesc(&bd); D3D11_VIEWPORT vp = {}; UINT n = 1; c->RSGetViewports(&n, &vp); if (bd.ByteWidth < 32 || !n || vp.Width < 16) return;
    ComPtr<ID3D11Texture2D> t[2]; D3D11_TEXTURE2D_DESC d[2]; D3D11_SHADER_RESOURCE_VIEW_DESC sd[2]; UINT mip[2] = {};
    for (int i = 0; i < 2; ++i) { ComPtr<ID3D11Resource> r; v[1 + i]->GetResource(&r); if (FAILED(r.As(&t[i]))) return; t[i]->GetDesc(&d[i]); v[1 + i]->GetDesc(&sd[i]); if (sd[i].ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) return; mip[i] = sd[i].Texture2D.MostDetailedMip; }
    UINT w = (UINT)(vp.Width + 0.5f), h = (UINT)(vp.Height + 0.5f); if (w > d[0].Width) w = d[0].Width; if (h > d[0].Height) h = d[0].Height;
    D3D11_TEXTURE2D_DESC have = {}; if (g_out.scene) g_out.scene->GetDesc(&have);
    if (!g_out.scene || have.Width != d[0].Width || have.Height != d[0].Height || have.Format != sd[0].Format) {
        auto make = [&](ComPtr<ID3D11Texture2D>& x, ComPtr<ID3D11ShaderResourceView>& view, UINT mw, UINT mh, DXGI_FORMAT f) { D3D11_TEXTURE2D_DESC m = {}; m.Width = mw; m.Height = mh; m.MipLevels = m.ArraySize = m.SampleDesc.Count = 1; m.Format = f; m.BindFlags = D3D11_BIND_SHADER_RESOURCE; x.Reset(); view.Reset(); return SUCCEEDED(dev->CreateTexture2D(&m, nullptr, &x)) && SUCCEEDED(dev->CreateShaderResourceView(x.Get(), nullptr, &view)); };
        if (!make(g_out.scene, g_out.sceneSrv, d[0].Width, d[0].Height, sd[0].Format) || !make(g_out.light, g_out.lightSrv, 1, 1, sd[1].Format)) { g_out.toneBad = true; Log("HDR output: no room for the scene's copy: highlights are not raised"); return; }
        Log("HDR output: the scene before the tone map is %ux%u in a texture of %ux%u, format %d; the eye's light is %ux%u, format %d", w, h, d[0].Width, d[0].Height, (int)sd[0].Format, d[1].Width >> mip[1], d[1].Height >> mip[1], (int)sd[1].Format);
    }
    const D3D11_BOX all = { 0, 0, 0, w, h, 1 }, one = { (d[1].Width >> mip[1]) / 2, (d[1].Height >> mip[1]) / 2, 0, (d[1].Width >> mip[1]) / 2 + 1, (d[1].Height >> mip[1]) / 2 + 1, 1 }, rows = { 0, 0, 0, 32, 1, 1 };
    c->CopySubresourceRegion(g_out.scene.Get(), 0, 0, 0, 0, t[0].Get(), mip[0], &all); c->CopySubresourceRegion(g_out.light.Get(), 0, 0, 0, 0, t[1].Get(), mip[1], &one); c->CopySubresourceRegion(g_out.eye.Get(), 0, 0, 0, 0, cb.Get(), 0, &rows);
    g_out.sceneW = w; g_out.sceneH = h; g_out.sceneAt = g_presentIndex;
}
// From F4RHI_DlssHdr, stage 2: the game's effects have written the back buffer, the 3D interface and the menus follow. offsets: the frame's jitter in clip space.
static void HdrOutLift(IDXGISwapChain* chain, const float* offsets)
{
    if (!g_out.on || !g_out.tonemap || g_out.liftAt == g_presentIndex || !chain || !HdrOutReady()) return; g_out.liftAt = g_presentIndex;
    if (g_presentIndex % 16 == 0) HdrOutRead();
    if (g_out.sceneAt != g_presentIndex) { ++g_out.without; return; }
    ComPtr<ID3D11Texture2D> back; if (FAILED(chain->GetBuffer(0, IID_PPV_ARGS(&back))) || !back || !HdrOutTexture(g_out.plain, back.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT)) return;
    ID3D11DeviceContext* const c = g.context11.Get(); ID3D11Device* const dev = g.device11.Get(); D3D11_TEXTURE2D_DESC td; back->GetDesc(&td); ContextState11 saved(c); ID3D11RenderTargetView* noRt = nullptr; c->OMSetRenderTargets(1, &noRt, nullptr); c->CopyResource(g_out.plain.Get(), back.Get());
    ComPtr<ID3D11ShaderResourceView> srv; ComPtr<ID3D11RenderTargetView> rtv; D3D11_MAPPED_SUBRESOURCE map; if (FAILED(dev->CreateShaderResourceView(g_out.plain.Get(), nullptr, &srv)) || FAILED(dev->CreateRenderTargetView(back.Get(), nullptr, &rtv)) || FAILED(c->Map(g_out.liftArgs.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) return;
    const float w = (float)g_out.sceneW, h = (float)g_out.sceneH; const bool jittered = offsets && (g_out.sceneW < td.Width || g_dlss);
    const float a[12] = { w / td.Width, h / td.Height, jittered ? offsets[0] * 0.5f * w : 0, jittered ? -offsets[1] * 0.5f * h : 0, w - 0.5f, h - 0.5f, (float)(g_out.peak / g_out.paper), (float)(g_out.paper / g_out.ui),
        (float)g_out.keep, (float)g_out.shoulder, (float)(g_presentIndex % 64), g_out.view.load() == 5 ? 1.0f : 0.0f }; memcpy(map.pData, a, sizeof a); c->Unmap(g_out.liftArgs.Get(), 0);
    D3D11_VIEWPORT v = { 0, 0, (float)td.Width, (float)td.Height, 0, 1 }; D3D11_RECT sc = { 0, 0, (LONG)td.Width, (LONG)td.Height }; const float factor[4] = {};
    ID3D11ShaderResourceView* in[3] = { srv.Get(), g_out.sceneSrv.Get(), g_out.lightSrv.Get() }; ID3D11ShaderResourceView* none[3] = {}; ID3D11RenderTargetView* target = rtv.Get(); ID3D11Buffer* cb[2] = { g_out.liftArgs.Get(), g_out.eye.Get() }; ID3D11SamplerState* sm = g_out.smooth.Get();
    c->PSSetShaderResources(0, 3, none); c->OMSetRenderTargets(1, &target, nullptr); c->OMSetBlendState(g_out.noBlend.Get(), factor, 0xffffffff); c->OMSetDepthStencilState(g_out.noDepth.Get(), 0); c->RSSetState(g_out.raster.Get()); c->RSSetViewports(1, &v); c->RSSetScissorRects(1, &sc);
    c->IASetInputLayout(nullptr); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); c->VSSetShader(g_out.liftVs.Get(), nullptr, 0); c->PSSetShader(g_out.liftPs.Get(), nullptr, 0); c->GSSetShader(nullptr, nullptr, 0); c->HSSetShader(nullptr, nullptr, 0); c->DSSetShader(nullptr, nullptr, 0);
    c->PSSetShaderResources(0, 3, in); c->PSSetConstantBuffers(0, 2, cb); c->PSSetSamplers(0, 1, &sm); c->Draw(3, 0); c->PSSetShaderResources(0, 3, none); c->OMSetRenderTargets(1, &noRt, nullptr);
    if (g_out.lifted++ == 0) Log("HDR output: highlights are raised (jitter %.3f %.3f texels)", a[2], a[3]);
}

// From F4RHI_FgHudless (the game calls it just before the menus are drawn): the picture as it is now is kept, so that
// the pass at Present can hold what the menus draw to interface white (F4RHI_HDR_UICLAMP, default on) and for debug view 3.
static void HdrOutBeforeMenus(IDXGISwapChain* gameChain, int background)
{
    if (!g_out.on || (!g_out.uiClamp && g_out.view.load() != 3) || background || !gameChain) return;
    ComPtr<ID3D11Texture2D> back; if (FAILED(gameChain->GetBuffer(0, IID_PPV_ARGS(&back))) || !back || !HdrOutTexture(g_out.before, back.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT)) return;
    g.context11->CopyResource(g_out.before.Get(), back.Get()); g_out.beforeAt = g_presentIndex + 1;   // F4RHI_Frame counts the present before the layer's Present runs
}

// Frame generation's picture without the HUD, in the swap chain's encoding (the interpolator is given both pictures in
// the same one). Null when it cannot be made.
static ID3D11Texture2D* HdrOutEncodedCopy(ID3D11Texture2D* back)
{
    if (!g_out.on || !HdrOutReady() || !HdrOutTexture(g_out.hudEncoded, back, (DXGI_FORMAT)g_out.info.format)) return nullptr;
    ContextState11 saved(g.context11.Get());
    return HdrOutDraw(g.context11.Get(), back, g_out.hudEncoded.Get(), g_out.mode, 0, nullptr) ? g_out.hudEncoded.Get() : nullptr;
}

// Screenshots (SaveShot): the float back buffer as the 8-bit picture it would have been (values above interface white
// clip, as on an SDR display), and with F4RHI_HDR_SHOTFLOAT=1 the unclipped picture as a .pfm file in nits.
static ID3D11Texture2D* HdrOutShotSource(ID3D11Texture2D* source, const char* prefix, int number)
{
    if (!g_out.on || !HdrOutReady() || !HdrOutTexture(g_out.shot8, source, DXGI_FORMAT_R8G8B8A8_UNORM)) return nullptr;
    ID3D11DeviceContext* c = g.context11.Get();
    { ContextState11 saved(c); if (!HdrOutDraw(c, source, g_out.shot8.Get(), 3, 0, nullptr)) return nullptr; }
    if (g_out.shotFloat) {
        D3D11_TEXTURE2D_DESC d; source->GetDesc(&d); D3D11_TEXTURE2D_DESC sd = d; sd.MipLevels = 1; sd.ArraySize = 1; sd.Usage = D3D11_USAGE_STAGING; sd.BindFlags = 0; sd.MiscFlags = 0; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging; D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(g.device11->CreateTexture2D(&sd, nullptr, &staging))) { c->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source, 0, nullptr);
            if (SUCCEEDED(c->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m))) {
                static UINT k = 0; if (!k) { char v[8]; k = GetEnvironmentVariableA("F4RHI_SHOTSCALE", v, sizeof v) && v[0] >= '1' && v[0] <= '8' ? (UINT)(v[0] - '0') : 4; }
                const UINT w = d.Width / k, h = d.Height / k; std::vector<float> px((size_t)w * h * 3); double top = 0, sum = 0;
                for (UINT y = 0; y < h; ++y) { const unsigned short* src = reinterpret_cast<const unsigned short*>(static_cast<const unsigned char*>(m.pData) + (size_t)m.RowPitch * (y * k)); float* dst = px.data() + (size_t)(h - 1 - y) * w * 3;
                    for (UINT x = 0; x < w; ++x) { float n[3]; for (int i = 0; i < 3; ++i) { n[i] = (float)(hdrm::DecodeGamma(hdrm::HalfToFloat(src[x * k * 4 + i]), g_out.srgb) * g_out.ui); if (n[i] > g_out.peak) n[i] = (float)g_out.peak; dst[x * 3 + i] = n[i]; }
                        const double lum = 0.2126 * n[0] + 0.7152 * n[1] + 0.0722 * n[2]; sum += lum; if (lum > top) top = lum; } }
                c->Unmap(staging.Get(), 0);
                char path[MAX_PATH]; HMODULE self = nullptr; GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&HdrOutShotSource, &self);
                F4WhereA(self, path, sizeof path); char* slash = strrchr(path, '\\');
                if (slash) { strcpy_s(slash + 1, sizeof path - (slash + 1 - path), "f4rhi_shots"); CreateDirectoryA(path, nullptr); size_t at = strlen(path); snprintf(path + at, sizeof path - at, "\\%s_%02d.pfm", prefix, number);
                    FILE* f = nullptr; if (!fopen_s(&f, path, "wb") && f) { fprintf(f, "PF\n%u %u\n-1.0\n", w, h); fwrite(px.data(), sizeof(float), px.size(), f); fclose(f); } }
                Log("HDR output: shot %s %02d: luminance mean %.1f nits, highest %.0f nits (paper white %.0f, peak %.0f)", prefix, number, w && h ? sum / ((double)w * h) : 0.0, top, g_out.paper, g_out.peak);
            } }
    }
    return g_out.shot8.Get();
}

static void HdrOutConsole(const char* arg)
{
    if (!g_out.on) { Log("console: hdrdebug: HDR output is not on"); return; }
    g_out.view = atoi(arg); Log("console: HDR debug view %d (0 none, 1 luminance steps, 2 over paper white and at peak, 3 interface only, 4 nothing above white)", g_out.view.load());
}
