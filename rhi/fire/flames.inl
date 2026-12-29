// Flames (F4RHI_FIRE=1, live). Part of f4rhi.cpp, included after smoke\volume.inl. Called at stage 1 of F4RHI_SunGodrays, after the smoke.
// The game draws a flame as a stack of filmed cards, each adding its own red-orange: many of them are only more of the same
// orange at night, and by day the street shows through. Here the same cards, drawn by the game itself with its own shaders, films and
// soft edges, go into a picture of their own (N11_DrawInto, asked for by ParticlesPacked draw by draw). What has added up there is
// taken as heat, and the heat gives the colour, as in a glowing body: dark red where it is thin, orange, pale yellow in the thick of it; and
// the thick of it hides what is behind. Fire that is not the colour of fire (plasma, gas) keeps its own.
struct Flames { bool tried = false, ok = false; ComPtr<ID3D11Texture2D> tex; ComPtr<ID3D11RenderTargetView> rtv; ComPtr<ID3D11ShaderResourceView> srv; ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11BlendState> blend; ComPtr<ID3D11Buffer> cb; UINT width = 0, height = 0; int mode = 0; UINT64 readAt = 0, drawn = 0; float strength = 1; };
static Flames flm;
static const char kFlamesApply[] =
    "Texture2D<float4> heat : register(t0); cbuffer c : register(b0) { float4 k; }\n"   // k.x: strength, k.y: how bright the day is, 0 to 1
    "float4 ps(float4 pos : SV_Position) : SV_Target {\n"
    "  float3 s = heat.Load(int3(pos.xy, 0)).rgb; float top = max(s.r, max(s.g, s.b)); if (!(top > 0.002)) discard;\n"
    "  float h = s.r * 0.45 + s.g * 1.5; float warm = saturate((s.r - s.g) / top * 6) * saturate((s.g * 1.3 - s.b) / top * 8 + 0.6);\n"
    "  float t = h / (h + 0.62);\n"   // 0: cold, 1: as hot as it gets
    "  float3 c = lerp(lerp(float3(1, 0.11, 0.012), float3(1, 0.33, 0.05), saturate(t * 2.1)), float3(1, 0.60, 0.20), saturate(t * 1.9 - 0.9));\n"
    "  float3 glow = c * (0.95 * t + 1.9 * t * t * t) * (0.8 + 1.0 * k.y);\n"
    "  float3 own = s * (1 + 0.6 * k.y); float a = saturate(1 - exp(-top * 2.6)) * lerp(0.6, 0.95, t);\n"
    "  return float4(lerp(own, glow, warm) * k.x, a); }\n";
static bool FlameObjects()
{
    if (flm.tried) return flm.ok; flm.tried = true; HRESULT hr; ComPtr<ID3DBlob> ps, err; int step = 1;
    do {
        if (FAILED(hr = D3DCompile(kFlamesApply, sizeof kFlamesApply - 1, "flames", nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, &err)) || FAILED(hr = g.device11->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &flm.ps))) break;
        D3D11_BLEND_DESC b = {}; auto& t = b.RenderTarget[0]; t.BlendEnable = TRUE; t.SrcBlend = D3D11_BLEND_ONE; t.DestBlend = D3D11_BLEND_INV_SRC_ALPHA; t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD; t.SrcBlendAlpha = D3D11_BLEND_ZERO; t.DestBlendAlpha = D3D11_BLEND_ONE; t.RenderTargetWriteMask = 7;
        step = 2; if (FAILED(hr = g.device11->CreateBlendState(&b, &flm.blend))) break;
        D3D11_BUFFER_DESC d = {}; d.ByteWidth = 16; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_CONSTANT_BUFFER; step = 3; if (FAILED(hr = g.device11->CreateBuffer(&d, nullptr, &flm.cb))) break;
        flm.ok = true;
    } while (false);
    Log("fire: flames -> 0x%08lx (step %d) %s", hr, step, err ? (const char*)err->GetBufferPointer() : ""); return flm.ok;
}
static void FlamesDraw(void* a, void* b)
{
    if (!flm.readAt || g_presentIndex + 1 - flm.readAt >= 30) {
        flm.readAt = g_presentIndex + 1; char e[16]; const int mode = f4opt::Env("F4RHI_FIRE", e, sizeof e) ? atoi(e) == 1 : 0; const float k = f4opt::Env("F4RHI_FIRE_BRIGHT", e, sizeof e) ? (float)atof(e) : 1.0f; flm.strength = k >= 0 && k <= 10 ? k : 1;
        if (mode != flm.mode) { flm.mode = mode; Log("fire: %s (F4RHI_FIRE)", mode ? "flames coloured by their heat" : "the game's own flames"); } }
    const bool ready = flm.mode && ptc && ptc->hooked && g.mode == 3 && a && b && Bridged() && !dv.failed && FlameObjects(); if (!ready) { g_fireHeat = nullptr; return; }
    const game::RendererData* rd = static_cast<const game::RendererData*>(a); const UINT main = reinterpret_cast<const UINT*>(static_cast<const char*>(b) + game::kRenderTargetIds)[game::RT_MAIN]; if (main >= 101 || !rd->renderTargets[main].rtView || !rd->renderTargets[main].texture) { g_fireHeat = nullptr; return; }
    D3D11_TEXTURE2D_DESC d = {}; rd->renderTargets[main].texture->GetDesc(&d);
    if (flm.width != d.Width || flm.height != d.Height) {
        g_fireHeat = nullptr; D3D11_TEXTURE2D_DESC t = {}; t.Width = d.Width; t.Height = d.Height; t.MipLevels = t.ArraySize = 1; t.SampleDesc.Count = 1; t.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; t.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; HRESULT hr; flm.tex.Reset(); flm.rtv.Reset(); flm.srv.Reset();
        if (FAILED(hr = g.device11->CreateTexture2D(&t, nullptr, &flm.tex)) || FAILED(hr = g.device11->CreateRenderTargetView(flm.tex.Get(), nullptr, &flm.rtv)) || FAILED(hr = g.device11->CreateShaderResourceView(flm.tex.Get(), nullptr, &flm.srv))) { Log("fire: the heat's picture -> 0x%08lx", hr); flm.ok = false; return; }
        flm.width = d.Width; flm.height = d.Height; const float none[4] = {}; g.context11->ClearRenderTargetView(flm.rtv.Get(), none); g_fireHeat = flm.rtv.Get(); return;
    }
    g_fireHeat = flm.rtv.Get();
    const long n = g_fireDraws.exchange(0); { static UINT64 at = 0; if (n && g_presentIndex - at > 1200) { at = g_presentIndex; Log("fire: %ld flame systems this frame; %ld of their draws taken since the last line", n, N11_DrawnInto()); } } if (!n || !dv.vs11) return;   // no flames this frame: nothing to clear either
    ID3D11DeviceContext* dc = dv.deferred.Get(); ComPtr<ID3D11CommandList> cl; const float sun = (std::max)(g_smokeLight.sun[0], g_smokeLight.sun[1]), k[4] = { flm.strength, (std::min)(1.0f, sun / 3.0f), 0, 0 }, factor[4] = { 1, 1, 1, 1 }, none[4] = {}; D3D11_VIEWPORT vp = { 0, 0, (float)RenderW(), (float)RenderH(), 0, 1 };
    ID3D11ShaderResourceView* sr = flm.srv.Get(); ID3D11Buffer* cb = flm.cb.Get(); ID3D11RenderTargetView* to = rd->renderTargets[main].rtView;
    dc->UpdateSubresource(cb, 0, nullptr, k, 0, 0); dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); dc->OMSetRenderTargets(1, &to, nullptr); dc->OMSetBlendState(flm.blend.Get(), factor, ~0u); dc->RSSetViewports(1, &vp);
    dc->VSSetShader(dv.vs11.Get(), nullptr, 0); dc->PSSetShader(flm.ps.Get(), nullptr, 0); dc->PSSetShaderResources(0, 1, &sr); dc->PSSetConstantBuffers(0, 1, &cb); dc->Draw(3, 0);
    ID3D11ShaderResourceView* no = nullptr; dc->PSSetShaderResources(0, 1, &no); dc->ClearRenderTargetView(flm.rtv.Get(), none);
    if (SUCCEEDED(dc->FinishCommandList(FALSE, &cl))) g.context11->ExecuteCommandList(cl.Get(), TRUE);
}
