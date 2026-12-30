// The sky's clouds as volumes (F4RHI_CLOUDS, live; docs\port\clouds.md). Part of f4rhi.cpp. The text of the shaders: sky\clouds.hlsli.
// Three layers (heaps of cloud or a closed sheet at 1.3 to 2.9 km, rows of small ones at 4.2 km, threads of ice at 9 km) are marched into a map of the whole
// sky, a few rows of it a frame, so that a frame pays for a sixtieth of a sky and nothing in it is noisy. Two finished maps are always at hand: each is
// shifted by how far the wind and the eye have gone since, and the older gives way to the newer while a third is made. Beside each goes a map of what the
// clouds let through to the ground: the shadows on the land (F4RHI_CLOUDSHADOWS).
// The weather decides: how much of the sky is covered and how closed from its class (and that of the weather it comes from), the wind from the sky,
// the light on the clouds from the colours this weather gives its own flat clouds at this hour. Those are then left out (F4RHI_SkyDraw, at each draw of the sky's shader).
#include "out/clouds_hlsli.h"
struct SkyRead { const char* sky; float colors[19][3]; float wind, angle, hour, pct, flash, wet; int mode; int kind[2]; unsigned form[2]; };   // kind: the class of the weather and of the one before it, -1: none
static bool SkyReadNow(SkyRead* o)
{
    __try {
        const char* exe = reinterpret_cast<const char*>(GetModuleHandleA(nullptr)); const char* tes = *(const char* const*)(exe + RVA(0x5aa4288)); const char* s = tes ? *(const char* const*)(tes + 0x98) : nullptr; o->sky = s; if (!s) return false;
        memcpy(o->colors, s + 0xa8, sizeof o->colors); o->wet = *(const float*)(s + 0x300); o->wind = *(const float*)(s + 0x31c); o->angle = *(const float*)(s + 0x320); o->hour = *(const float*)(s + 0x358); o->pct = *(const float*)(s + 0x360); o->mode = *(const int*)(s + 0x36c); o->flash = *(const float*)(s + 0x378);
        for (int i = 0; i < 2; ++i) { const char* w = *(const char* const*)(s + 0x48 + 8 * i); o->kind[i] = w ? *(const unsigned char*)(w + 0xa6c + 11) : -1; o->form[i] = w ? *(const unsigned*)(w + 0x14) : 0; }
        if (!(o->pct >= 0 && o->pct <= 1)) o->pct = 1; if (!(o->wind >= 0 && o->wind <= 10)) o->wind = 0.3f; if (!(o->angle > -100 && o->angle < 100)) o->angle = 0; return o->kind[0] >= 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static float SkyScale() { __try { const char* p = *(const char* const*)(reinterpret_cast<const char*>(GetModuleHandleA(nullptr)) + RVA(0x67220e8)); const float v = p ? *(const float*)(p + 0x9c) : 1; return v > 0.01f && v < 100 ? v : 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 1; } }

enum { kShapeN = 128, kFineN = 64, kShadeN = 512 }; static const float kCloudMetres = 2.5f / 70 /* metres of cloud a game unit: the land is a small model of a real one, so its sky is one too; from below it looks the same, and a valley has several shadows in it */, kShadeWide = 9000;
struct CloudSky { float cover[3], sheet, thick; };
struct CloudMap { ComPtr<ID3D11Texture2D> sky, shade; ComPtr<ID3D11RenderTargetView> skyTo, shadeTo; ComPtr<ID3D11ShaderResourceView> skyFrom, shadeFrom; double place[2] = {}; bool made = false; };
struct Clouds {
    std::atomic<int> state{ 0 }; bool made = false, failed = false; HRESULT hr = S_OK; std::vector<unsigned char> shape, fine; ComPtr<ID3DBlob> code[5], err;   // state: 0 nothing, 1 a thread works, 2 its part is done
    ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps[4]; ComPtr<ID3D11ShaderResourceView> noise[2], depthSrv; void* depthOf = nullptr; ComPtr<ID3D11SamplerState> wrap, clamp; ComPtr<ID3D11Buffer> air, show; ComPtr<ID3D11BlendState> over; ComPtr<ID3D11DepthStencilState> behind; ComPtr<ID3D11RasterizerState> raster;
    CloudMap map[3]; UINT size = 0; int older = 0, newer = 1, next = 2; UINT row = 0; float constants[16]; bool begun = false; double beganAt = 0, sliceAt = 0, swapAt = 0, span = 1; int burst = 0;
    double drift[2] = {}, clock = 0, movedAt = 0; float hour = -1; double place[2] = {}; unsigned form = 0; float bright[3] = {}, brightW = 0, darkC[3] = {}; UINT64 shownAt = 0, readAt = 0; int on = 0; float shadows = 0; CloudSky now = {}; float sun[3] = { 0, 0, 1 }; float eyeZ = 0; UINT64 maps = 0;
};
static Clouds cl_;

#include "cloud_noise.h"
static void CloudsPrepare()   // on a thread
{
    const double t0 = NowMs(); CloudNoise(kShapeN, false, &cl_.shape); CloudNoise(kFineN, true, &cl_.fine); const double t1 = NowMs(); static const char* const entry[5] = { "vs", "sky", "shade", "lay", "shadow" }; HRESULT hr = S_OK;
    for (int i = 0; i < 5 && SUCCEEDED(hr); ++i) { cl_.err.Reset(); hr = D3DCompile(kCloudsHlsli, sizeof kCloudsHlsli - 1, "clouds", nullptr, nullptr, entry[i], i ? "ps_5_0" : "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &cl_.code[i], &cl_.err); }
    cl_.hr = hr; Log("clouds: noise %.0f ms, shaders %.0f ms -> 0x%08lx %s", t1 - t0, NowMs() - t1, hr, FAILED(hr) && cl_.err ? (const char*)cl_.err->GetBufferPointer() : ""); cl_.state = 2;
}
static bool CloudsObjects(UINT size)
{
    Clouds& c = cl_; if (c.failed) return false; int step = 0; HRESULT hr = c.hr; ID3D11Device* d = g.device11.Get();
    do {
        if (FAILED(hr)) break;
        if (!c.made) {
            step = 1; if (FAILED(hr = d->CreateVertexShader(c.code[0]->GetBufferPointer(), c.code[0]->GetBufferSize(), nullptr, &c.vs))) break; for (int i = 0; i < 4 && SUCCEEDED(hr); ++i) hr = d->CreatePixelShader(c.code[i + 1]->GetBufferPointer(), c.code[i + 1]->GetBufferSize(), nullptr, &c.ps[i]); if (FAILED(hr)) break;
            step = 2; for (int i = 0; i < 2 && SUCCEEDED(hr); ++i) { const int n = i ? kFineN : kShapeN; D3D11_TEXTURE3D_DESC t = {}; t.Width = t.Height = t.Depth = n; t.Format = DXGI_FORMAT_R8G8B8A8_UNORM; t.Usage = D3D11_USAGE_DEFAULT; t.BindFlags = D3D11_BIND_SHADER_RESOURCE; D3D11_SUBRESOURCE_DATA s[8] = {}; const unsigned char* p = (i ? c.fine : c.shape).data();
                for (int m = n; m >= 4; m /= 2) { D3D11_SUBRESOURCE_DATA& q = s[t.MipLevels++]; q.pSysMem = p; q.SysMemPitch = m * 4; q.SysMemSlicePitch = m * m * 4; p += (size_t)m * m * m * 4; } ComPtr<ID3D11Texture3D> x; if (SUCCEEDED(hr = d->CreateTexture3D(&t, s, &x))) hr = d->CreateShaderResourceView(x.Get(), nullptr, &c.noise[i]); } if (FAILED(hr)) break;
            step = 3; D3D11_SAMPLER_DESC sd = {}; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP; sd.MaxLOD = 100; sd.ComparisonFunc = D3D11_COMPARISON_NEVER; if (FAILED(hr = d->CreateSamplerState(&sd, &c.wrap))) break; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; if (FAILED(hr = d->CreateSamplerState(&sd, &c.clamp))) break;
            step = 4; D3D11_BUFFER_DESC b = {}; b.ByteWidth = 64; b.BindFlags = D3D11_BIND_CONSTANT_BUFFER; if (FAILED(hr = d->CreateBuffer(&b, nullptr, &c.air))) break; b.ByteWidth = 208; if (FAILED(hr = d->CreateBuffer(&b, nullptr, &c.show))) break;
            step = 5; D3D11_BLEND_DESC bl = {}; auto& t = bl.RenderTarget[0]; t.BlendEnable = TRUE; t.SrcBlend = D3D11_BLEND_ONE; t.DestBlend = D3D11_BLEND_INV_SRC_ALPHA; t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD; t.SrcBlendAlpha = D3D11_BLEND_ZERO; t.DestBlendAlpha = D3D11_BLEND_ONE; t.RenderTargetWriteMask = 7; if (FAILED(hr = d->CreateBlendState(&bl, &c.over))) break;
            D3D11_DEPTH_STENCIL_DESC z = {}; z.DepthEnable = TRUE; z.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO; z.DepthFunc = D3D11_COMPARISON_LESS_EQUAL; if (FAILED(hr = d->CreateDepthStencilState(&z, &c.behind))) break; D3D11_RASTERIZER_DESC r = {}; r.FillMode = D3D11_FILL_SOLID; r.CullMode = D3D11_CULL_NONE; r.DepthClipEnable = FALSE; if (FAILED(hr = d->CreateRasterizerState(&r, &c.raster))) break;
            c.made = true; c.shape = {}; c.fine = {}; for (auto& x : c.code) x.Reset();
        }
        if (c.size != size) {
            for (CloudMap& m : c.map) { m = CloudMap(); D3D11_TEXTURE2D_DESC t = {}; t.Width = t.Height = size; t.MipLevels = t.ArraySize = 1; t.SampleDesc.Count = 1; t.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; t.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; step = 6; if (FAILED(hr = d->CreateTexture2D(&t, nullptr, &m.sky)) || FAILED(hr = d->CreateRenderTargetView(m.sky.Get(), nullptr, &m.skyTo)) || FAILED(hr = d->CreateShaderResourceView(m.sky.Get(), nullptr, &m.skyFrom))) break;
                t.Width = t.Height = kShadeN; t.Format = DXGI_FORMAT_R16_FLOAT; step = 7; if (FAILED(hr = d->CreateTexture2D(&t, nullptr, &m.shade)) || FAILED(hr = d->CreateRenderTargetView(m.shade.Get(), nullptr, &m.shadeTo)) || FAILED(hr = d->CreateShaderResourceView(m.shade.Get(), nullptr, &m.shadeFrom))) break; }
            if (FAILED(hr)) break; c.size = size; c.begun = false; c.burst = 3;
        }
        return true;
    } while (false);
    c.failed = true; Log("clouds: not made -> 0x%08lx (step %d): the game's own stay", hr, step); return false;
}

// What a weather's sky looks like. kind: 1 pleasant, 2 cloudy, 4 rainy, 8 snowy or foggy (more than one may be set). The same weather always has the same sky; two of one class differ a little.
static CloudSky CloudsOf(int kind, unsigned form)
{
    const unsigned h = CloudHash((int)(form & 0xffffff), 7, 3); const float a = (h & 255) / 255.0f - 0.5f, b = (h >> 8 & 255) / 255.0f - 0.5f, c = (h >> 16 & 255) / 255.0f - 0.5f;
    if (kind < 0) return { { 0.4f, 0.3f, 0.4f }, 0, 0.012f }; if (kind & 4) return { { 1, 0.6f, 0.3f }, 1, 0.017f }; if (kind & 0x18) return { { 0.97f, 0.6f, 0.3f }, 0.85f, 0.014f }; if (kind & 2) return { { 0.88f + 0.08f * a, 0.55f, 0.3f }, 0.7f, 0.013f };
    return { { 0.33f + 0.16f * a, 0.34f + 0.3f * b, 0.45f + 0.4f * c }, 0, 0.022f };
}
static int CloudsOn()
{
    Clouds& c = cl_; if (!c.readAt || g_presentIndex + 1 - c.readAt >= 30) { c.readAt = g_presentIndex + 1; char e[16]; const int on = f4opt::Env("F4RHI_CLOUDS", e, sizeof e) ? atoi(e) : 0; c.shadows = f4opt::Env("F4RHI_CLOUDSHADOWS", e, sizeof e) ? (float)atof(e) : 0; if (!(c.shadows >= 0 && c.shadows <= 1)) c.shadows = 0; if (on != c.on) { c.on = on; Log("clouds: %s (F4RHI_CLOUDS=%d)", on ? "volumes" : "the game's own", on); } }
    return c.on;
}
static float CloudsLum(const float* v) { return v[0] * 0.21f + v[1] * 0.72f + v[2] * 0.07f; }
static float CloudsLinear(float v) { return v > 0 ? powf(v, 2.2f) : 0; }

// The maps' next rows, on `dc`. Returns whether there is something to show.
static bool CloudsMarch(ID3D11DeviceContext* dc, const SkyRead& s)
{
    Clouds& c = cl_; const double now = NowMs(); double dt = c.movedAt ? (now - c.movedAt) * 0.001 : 0; if (dt > 0.25) dt = 0.25; c.movedAt = now;
    const float a = s.angle, wind[2] = { sinf(a), cosf(a) }; const double speed = 5 + 22 * s.wind; for (int i = 0; i < 2; ++i) c.drift[i] -= wind[i] * speed * dt;
    c.clock += dt * 6e-5 * (1 + s.wind); double gone = c.hour >= 0 ? s.hour - c.hour : 0; if (gone < -12) gone += 24; if (fabs(gone) > 0.05) { c.clock += fabs(gone) * 0.21; c.burst = 3; } c.hour = s.hour;   // time that was slept or waited away: another sky
    double place[2] = { c.drift[0] + g_cameraPos[0] * kCloudMetres, c.drift[1] + g_cameraPos[1] * kCloudMetres }; if (hypot(place[0] - c.place[0], place[1] - c.place[1]) > 150) c.burst = (std::max)(c.burst, 2); memcpy(c.place, place, sizeof place); c.eyeZ = (std::min)((std::max)(g_cameraPos[2] * kCloudMetres, -200.0f), 900.0f);
    CloudSky w = CloudsOf(s.kind[0], s.form[0]); if (s.kind[1] >= 0 && s.pct < 1) { const CloudSky o = CloudsOf(s.kind[1], s.form[1]); float* p = (float*)&w; const float* q = (const float*)&o; for (int i = 0; i < 5; ++i) p[i] = q[i] + (p[i] - q[i]) * s.pct; }
    if (c.maps && (fabsf(w.cover[0] - c.now.cover[0]) > 0.15f || fabsf(w.sheet - c.now.sheet) > 0.3f) && c.form != s.form[0] && s.pct >= 0.999f) c.burst = 3; c.now = w; c.form = s.form[0];
    const UINT slices = c.size > 2048 ? 96 : 64, parts = c.burst ? 8 : 1; if (!c.burst && now - c.sliceAt < 1000.0 / 75) return c.maps >= 2; c.sliceAt = now;   // (at most 75 slices a second: a fast game does not make more skies)
    CloudMap& m = c.map[c.next]; D3D11_RECT rect; D3D11_VIEWPORT vp = { 0, 0, (float)c.size, (float)c.size, 0, 1 };
    if (!c.begun) { c.begun = true; c.row = 0; c.beganAt = now; memcpy(m.place, place, sizeof place); float* k = c.constants; memcpy(k, c.sun, 12); k[3] = 1 / kShadeWide; k[4] = w.cover[0]; k[5] = w.cover[1]; k[6] = w.cover[2]; k[7] = w.sheet; k[8] = (float)place[0]; k[9] = (float)place[1]; k[10] = c.eyeZ; k[11] = (float)fmod(c.clock, 1000.0); k[12] = wind[0]; k[13] = wind[1]; k[14] = w.thick; k[15] = (float)c.size; }
    ID3D11Buffer* cb = c.air.Get(); ID3D11ShaderResourceView* sr[2] = { c.noise[0].Get(), c.noise[1].Get() }; ID3D11SamplerState* sm[2] = { c.wrap.Get(), c.clamp.Get() }; ID3D11RenderTargetView* to = m.skyTo.Get();
    dc->UpdateSubresource(cb, 0, nullptr, c.constants, 0, 0); dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); dc->VSSetShader(c.vs.Get(), nullptr, 0); dc->PSSetConstantBuffers(0, 1, &cb); dc->PSSetShaderResources(0, 2, sr); dc->PSSetSamplers(0, 2, sm);
    D3D11_RASTERIZER_DESC rd = {}; static ComPtr<ID3D11RasterizerState> cut; if (!cut) { rd.FillMode = D3D11_FILL_SOLID; rd.CullMode = D3D11_CULL_NONE; rd.ScissorEnable = TRUE; g.device11->CreateRasterizerState(&rd, &cut); } dc->RSSetState(cut.Get());
    auto rows = [&](UINT n) { const UINT last = (std::min)(slices, c.row + parts); rect = { 0, (LONG)(n * c.row / slices), (LONG)n, (LONG)(n * last / slices) }; vp.Width = vp.Height = (float)n; dc->OMSetRenderTargets(1, &to, nullptr); dc->RSSetViewports(1, &vp); dc->RSSetScissorRects(1, &rect); dc->Draw(3, 0); };
    dc->PSSetShader(c.ps[0].Get(), nullptr, 0); rows(c.size); to = m.shadeTo.Get(); dc->PSSetShader(c.ps[1].Get(), nullptr, 0); rows(kShadeN); dc->RSSetState(nullptr);
    if ((c.row += parts) >= slices) { c.begun = false; m.made = true; const int free_ = c.older; c.older = c.newer; c.newer = c.next; c.next = free_; ++c.maps; if (c.burst) --c.burst; c.swapAt = now; c.span = (std::max)(now - c.beganAt, 1.0); if (c.maps == 1) { c.older = c.newer; c.next = (c.newer + 1) % 3; } else if (c.maps == 2) c.next = 3 - c.older - c.newer; }
    return c.maps >= 2;
}
static void CloudsConstants(float* k, const float* clipToWorld)
{
    Clouds& c = cl_; memset(k, 0, 208); memcpy(k, clipToWorld, 64); k[16] = 1.0f / RenderW(); k[17] = 1.0f / RenderH(); const double t = (NowMs() - c.swapAt) / c.span; k[18] = t < 1 ? (float)t : 1; k[19] = (float)c.size;
    for (int i = 0; i < 2; ++i) { k[20 + i] = (float)(c.place[i] - c.map[c.older].place[i]); k[24 + i] = (float)(c.place[i] - c.map[c.newer].place[i]); }
    memcpy(&k[28], c.bright, 12); k[31] = 1 / 26.0f; memcpy(&k[32], c.darkC, 12); k[39] = c.shadows * (1 - 0.8f * c.now.sheet); memcpy(&k[40], c.sun, 12); k[43] = 1 / kShadeWide; k[44] = c.eyeZ; k[45] = kCloudMetres; k[46] = GameDepthMin();
}
// One draw of the sky's shader, before the game sets it up. `property`: a BSSkyShaderProperty: colour +0x70, layer +0xa4, type +0xa8 (3: a sheet of clouds). 1: this draw shows nothing (its colour is taken away).
extern "C" __declspec(dllexport) int __cdecl F4RHI_SkyDraw(void* rendererData, void* renderTargetManager, const char* property, unsigned)
{
    // 0: draw it as it is; 1: not at all; 2 and more: that many thousandths of it, and two. The sun's disc is far brighter than the picture holds: the last hundredth that a closed sheet lets through still shows as a coin.
    if (property && *(const int*)(property + 0xa8) == 0 && cl_.on && cl_.maps >= 2 && cl_.now.sheet > 0.05f && g_presentIndex + 1 - cl_.shownAt <= 2 && OnMainThread()) { const float v = (std::min)((std::max)((0.85f - cl_.now.sheet) / 0.8f, 0.0f), 1.0f); return 2 + (int)(1000 * v * v); }
    if (!property || *(const int*)(property + 0xa8) != 3 || g.mode != 3 || !Bridged() || dv.failed || !dv.deferred || !CloudsOn() || !rendererData || !renderTargetManager || !OnMainThread()) return 0;
    Clouds& c = cl_; const UINT64 frame = g_presentIndex + 1; const game::RendererData* rd = static_cast<const game::RendererData*>(rendererData); const UINT main = reinterpret_cast<const UINT*>(static_cast<const char*>(renderTargetManager) + game::kRenderTargetIds)[game::RT_MAIN];
    if (c.failed || main >= 101 || !rd->renderTargets[main].rtView) return 0; ComPtr<ID3D11RenderTargetView> v; ComPtr<ID3D11DepthStencilView> z; g.context11->OMGetRenderTargets(1, &v, &z); if (v.Get() != rd->renderTargets[main].rtView || !z) return 0;   // the world's own picture alone
    if (!c.state) { c.state = 1; std::thread(CloudsPrepare).detach(); return 0; } if (c.state != 2) return 0;
    static float sum[3], weight; static UINT64 sumAt = 0; static float seen[3], seenW; if (sumAt != frame) { if (weight > 0) { memcpy(seen, sum, sizeof seen); seenW = weight; } sumAt = frame; sum[0] = sum[1] = sum[2] = weight = 0; }   // the light this weather gives its flat clouds now, from the frame before
    { const float* q = (const float*)(property + 0x70); const float w = q[3] > 0 && q[3] <= 1 ? q[3] : 0; const float r[3] = { CloudsLinear(q[0]), CloudsLinear(q[1]), CloudsLinear(q[2]) }; const float n = w * (0.02f + CloudsLum(r)); for (int i = 0; i < 3; ++i) sum[i] += r[i] * n; weight += n; }   // the light ones count for more: they are the sunny side
    if (c.shownAt == frame) return c.maps >= 2;
    c.shownAt = frame; SkyRead s; CameraRead cam = {}; CameraPick pick = {}; float clip[16]; if (!SkyReadNow(&s) || !CloudsObjects(c.on >= 2 ? 3072 : 2048) || !ReadCameraCache(&cam, &pick) || !ClipToWorld(cam.viewProj, cam.viewDir, clip, nullptr)) return 0;
    memcpy(g_cameraPos, cam.posAdjust, sizeof g_cameraPos); ReadSun(c.sun); LightRead2 l = {}; ReadSunAndAmbient(&l);
    ID3D11DeviceContext* dc = dv.deferred.Get(); const bool show = CloudsMarch(dc, s);
    {   // light: what the weather's own clouds have at this hour; how much of it is the sun's, from the sun against the sky
        const float scale = SkyScale(), ratio = CloudsLum(l.sun) / (CloudsLum(l.amb[3]) + 0.02f), sunny = ratio / (ratio + 0.9f); float up[3], low[3]; for (int i = 0; i < 3; ++i) { up[i] = CloudsLinear(s.colors[0][i]) * scale; low[i] = CloudsLinear(s.colors[8][i]) * scale; }
        const float top = (std::max)(CloudsLum(l.sun), 1e-4f); for (int i = 0; i < 3; ++i) { const float own = seenW > 0 ? seen[i] / seenW * scale : low[i], hue = own * (0.6f + 0.4f * l.sun[i] / top); c.bright[i] = hue * (0.25f + 0.88f * sunny); c.darkC[i] = (own * (0.78f - 0.58f * sunny) + (0.33f - 0.08f * sunny) * up[i] + 0.13f * low[i]) * (1 + 2 * s.flash); }
        {   // the game paints its sheets in strong colours, a pink dawn above all: on a body with a light and a dark side half of that is enough. And no brighter than leaves the picture room for the shading
            const float a = CloudsLum(c.bright), b = CloudsLum(c.darkC), most = 1.05f, fit = a > 0.6f ? (0.6f + (most - 0.6f) * (1 - expf(-(a - 0.6f) / (most - 0.6f)))) / a : 1; for (int i = 0; i < 3; ++i) { c.bright[i] = (a + (c.bright[i] - a) * 0.5f) * fit; c.darkC[i] = b + (c.darkC[i] - b) * 0.65f; } }
        static UINT64 said = 0; if (!said || frame - said > 1500) { said = frame; Log("clouds: cover %.2f %.2f %.2f, sheet %.2f; weather %08x class %d, %.2f from class %d; wind %.2f toward %.2f; map %llu took %.0f ms; sky light x %.2f, sun to sky %.2f, sunny side %.3f %.3f %.3f, shade %.3f %.3f %.3f", c.now.cover[0], c.now.cover[1], c.now.cover[2], c.now.sheet, s.form[0], s.kind[0], s.pct, s.kind[1], s.wind, s.angle, c.maps, c.span, scale, ratio, c.bright[0], c.bright[1], c.bright[2], c.darkC[0], c.darkC[1], c.darkC[2]); }
        if (show) {
            float k[52]; CloudsConstants(k, clip); memcpy(&k[36], low, 12); UINT vps = 1; D3D11_VIEWPORT vp = {}; g.context11->RSGetViewports(&vps, &vp); vp.MinDepth = 0; vp.MaxDepth = 1; ID3D11Buffer* cb = c.show.Get(); const float one[4] = { 1, 1, 1, 1 };
            ID3D11ShaderResourceView* sr[2] = { c.map[c.older].skyFrom.Get(), c.map[c.newer].skyFrom.Get() }, *no[2] = {}; ID3D11SamplerState* sm = c.clamp.Get(); ID3D11RenderTargetView* to = v.Get(); dc->UpdateSubresource(cb, 0, nullptr, k, 0, 0); dc->OMSetRenderTargets(1, &to, z.Get()); dc->RSSetState(c.raster.Get()); dc->RSSetViewports(1, &vp); dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            dc->OMSetBlendState(c.over.Get(), one, ~0u); dc->OMSetDepthStencilState(c.behind.Get(), 0); dc->VSSetShader(c.vs.Get(), nullptr, 0); dc->PSSetShader(c.ps[2].Get(), nullptr, 0); dc->PSSetConstantBuffers(1, 1, &cb); dc->PSSetShaderResources(2, 2, sr); dc->PSSetSamplers(1, 1, &sm); dc->Draw(3, 0); dc->PSSetShaderResources(2, 2, no);
        }
    }
    ComPtr<ID3D11CommandList> list; if (SUCCEEDED(dc->FinishCommandList(FALSE, &list))) g.context11->ExecuteCommandList(list.Get(), TRUE); return show;
}
// How much of the sun gets to the land around the eye through the clouds, 0..1, over the last second: for its shafts. Sixteen texels of the shadow map, read back some frames later.
static struct { ComPtr<ID3D11Texture2D> back[4]; UINT64 asked[4] = {}, at = 0; float now = 1, want = 1; double last = 0; int next = 0; } csh;
static float CloudsSunHere() { return csh.at && g_presentIndex + 1 - csh.at < 30 ? csh.now : 1.0f; }
static void CloudsSunAsk(const CloudMap& m, float u, float v, float strength)
{
    const UINT64 frame = g_presentIndex + 1; D3D11_TEXTURE2D_DESC t = {}; t.Width = t.Height = 4; t.MipLevels = t.ArraySize = 1; t.SampleDesc.Count = 1; t.Format = DXGI_FORMAT_R16_FLOAT; t.Usage = D3D11_USAGE_STAGING; t.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    const int i = csh.next; csh.next = (i + 1) & 3; if (!csh.back[i] && FAILED(g.device11->CreateTexture2D(&t, nullptr, &csh.back[i]))) return;
    if (csh.asked[i] && frame - csh.asked[i] >= 3) { D3D11_MAPPED_SUBRESOURCE p; if (SUCCEEDED(g.context11->Map(csh.back[i].Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &p))) { float sum = 0; for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) { const UINT h = ((const UINT16*)((const char*)p.pData + y * p.RowPitch))[x]; const int e = h >> 10 & 31; sum += e ? ldexpf((float)(1024 + (h & 1023)), e - 25) : 0; } g.context11->Unmap(csh.back[i].Get(), 0); const float s = sum / 16; if (s >= 0 && s <= 1.01f) { csh.want = 1 + (s - 1) * strength; csh.at = frame; } } }
    const UINT x = (UINT)(std::min)((std::max)(u * kShadeN - 2, 0.0f), kShadeN - 4.0f), y = (UINT)(std::min)((std::max)(v * kShadeN - 2, 0.0f), kShadeN - 4.0f); const D3D11_BOX b = { x, y, 0, x + 4, y + 4, 1 }; g.context11->CopySubresourceRegion(csh.back[i].Get(), 0, 0, 0, 0, m.shade.Get(), 0, &b); csh.asked[i] = frame;
    const double now = NowMs(); const float k = csh.last ? (float)(std::min)((now - csh.last) / 900, 1.0) : 1; csh.last = now; csh.now += (csh.want - csh.now) * k;
}
// After the sun's mask: what the clouds hold back of it. The targets are the ones the mask was multiplied into (F4RHI_SunShadows).
static void CloudsShadow(const ApplyTargets& t, const RayViewArgs& ray)
{
    Clouds& c = cl_; if (!CloudsOn() || !(c.shadows > 0) || c.maps < 2 || !c.made || g_presentIndex + 1 - c.shownAt > 3 || !dv.depth11 || !dv.multiply11) return;   // (no sky seen lately: indoors)
    if (c.depthOf != dv.depth11.Get()) { c.depthSrv.Reset(); if (FAILED(g.device11->CreateShaderResourceView(dv.depth11.Get(), nullptr, &c.depthSrv))) return; c.depthOf = dv.depth11.Get(); }
    float k[52]; CloudsConstants(k, ray.clipToWorld); if (k[39] < 0.01f) return; memcpy(&k[40], ray.toSun, 12); const double px = g_cameraPos[0] * kCloudMetres + c.drift[0], py = g_cameraPos[1] * kCloudMetres + c.drift[1]; k[20] = (float)(px - c.map[c.older].place[0]); k[21] = (float)(py - c.map[c.older].place[1]); k[24] = (float)(px - c.map[c.newer].place[0]); k[25] = (float)(py - c.map[c.newer].place[1]);
    if (!(g_presentIndex & 3)) { const float up = (std::max)(ray.toSun[2], 0.12f); CloudsSunAsk(c.map[c.newer], (k[24] - ray.toSun[0] / up * c.eyeZ) / kShadeWide + 0.5f, (k[25] - ray.toSun[1] / up * c.eyeZ) / kShadeWide + 0.5f, 0.85f * (1 - c.now.sheet)); }
    ID3D11DeviceContext* dc = dv.deferred.Get(); D3D11_VIEWPORT vp = { 0, 0, (float)RenderW(), (float)RenderH(), 0, 1 }; const float one[4] = { 1, 1, 1, 1 }; ID3D11Buffer* cb = c.show.Get(); ID3D11SamplerState* sm = c.clamp.Get(); ID3D11ShaderResourceView* sr[3] = { c.map[c.older].shadeFrom.Get(), c.map[c.newer].shadeFrom.Get(), c.depthSrv.Get() }, *no[3] = {};
    dc->UpdateSubresource(cb, 0, nullptr, k, 0, 0); dc->OMSetRenderTargets((UINT)t.count, t.rtv, nullptr); dc->OMSetBlendState(dv.multiply11.Get(), one, ~0u); dc->RSSetState(c.raster.Get()); dc->RSSetViewports(1, &vp); dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    dc->VSSetShader(c.vs.Get(), nullptr, 0); dc->PSSetShader(c.ps[3].Get(), nullptr, 0); dc->PSSetConstantBuffers(1, 1, &cb); dc->PSSetShaderResources(4, 3, sr); dc->PSSetSamplers(1, 1, &sm); dc->Draw(3, 0); dc->PSSetShaderResources(4, 3, no);
    ComPtr<ID3D11CommandList> list; if (SUCCEEDED(dc->FinishCommandList(FALSE, &list))) g.context11->ExecuteCommandList(list.Get(), TRUE);
}
