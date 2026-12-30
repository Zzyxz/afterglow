// The whole sky as one small picture, for water and wet ground (F4RHI_SKYMIRROR=0: not), and the rainbow (F4RHI_RAINBOW, live). Included after sky\clouds.inl, before rt_wet_game.inl's bodies.
// A mirror at one's feet shows the sky overhead, which is not in the picture: until now such a ray got the mean light of the surroundings. The map is laid out as the clouds' own (SkyToMap),
// 256 x 256, drawn once a frame: the weather's colours from the horizon up, our clouds with this moment's light, the rainbow.
static const char kSkyDomeText[] = R"(
// clipToWorld's rows hold the sky's colours in `dome`: overhead (w: clouds or none), a little up, at the horizon. low.w: how strong the rainbow is.
float3 Hue(float x) { return saturate(float3(1.15 - abs(x - 0.12) * 3.4, 1.0 - abs(x - 0.47) * 3.2, 1.05 - abs(x - 0.84) * 3.0)) + float3(0.35, 0, 0.35) * saturate((x - 0.85) * 5); }   // red at 0 .. violet at 1
float3 BowLight(float3 d)
{
    float a = acos(clamp(-dot(d, sunAt.xyz), -1, 1)) * 57.29578; float x = (42.6 - a) / 2.3, y = (a - 50.2) / 3.6;   // degrees from the point opposite the sun
    float3 c = Hue(saturate(x)) * smoothstep(0, 0.12, x) * smoothstep(1.12, 0.85, x) + 0.3 * Hue(saturate(y)) * smoothstep(0, 0.15, y) * smoothstep(1.1, 0.85, y);
    c += 0.07 * smoothstep(42, 40, a) * smoothstep(5, 38, a);   // the sky inside it is lighter
    return c * low.w * smoothstep(-0.03, 0.06, d.z);
}
float4 dome(V i) : SV_Target
{
    float3 d = MapToSky(i.pos.xy / 256); float h = saturate(d.z); float3 c = h < 0.22 ? lerp(clipToWorld[2].rgb, clipToWorld[1].rgb, smoothstep(0, 1, h / 0.22)) : lerp(clipToWorld[1].rgb, clipToWorld[0].rgb, smoothstep(0, 1, (h - 0.22) / 0.55)); c += BowLight(d) * 0.16 * dot(clipToWorld[1].rgb + 0.1, 0.5);
    if (clipToWorld[0].w > 0) { float4 m = lerp(Map(tOld, d, movedOld.xy), Map(tNew, d, movedNew.xy), size.z); float hides = 1 - m.a, clear = exp(-m.b * bright.w) * smoothstep(-0.02, 0.06, d.z); float3 shade = lerp(low.rgb, dark.rgb, saturate(d.z * 2.5 + 0.25)); c = c * (1 - hides * clear) + (m.r * bright.rgb + m.g * shade) * clear; }
    return float4(max(c, 0), 1);
}
float4 bow(V i) : SV_Target
{
    float z = tDepth.Load(int3(i.pos.xy, 0)); if (z < eye.z) discard; float2 uv = i.pos.xy * size.xy; float4 q = mul(clipToWorld, float4(uv * float2(2, -2) + float2(-1, 1), min(z, 0.99999), 1)); float3 p = q.xyz / q.w; float far = z >= 0.99999 ? 1 : smoothstep(5000, 26000, length(p));
    float3 c = BowLight(normalize(p)) * far; if (dot(c, 1) < 0.0005) discard; return float4(c * (0.05 + 0.11 * dot(bright.rgb, 0.33)), 0);
}
)";
static struct SkyDome {
    ComPtr<ID3D11Texture2D> t11; ComPtr<ID3D12Resource> t12; ComPtr<ID3D11RenderTargetView> to; ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> ps, bow; ComPtr<ID3D11Buffer> cb; ComPtr<ID3D11BlendState> add; ComPtr<ID3D11SamplerState> clamp; ComPtr<ID3D11ShaderResourceView> depth; void* depthOf = nullptr; ComPtr<ID3DBlob> code[3];
    std::atomic<int> state{ 0 }; bool failed = false, on = false, bows = false; UINT64 readAt = 0, drawnAt = 0; float bowNow = 0; long said = 0;
} sdm;
static float WetFilmNow(), WetRainNow();
static void SkyDomeMake()   // on a thread
{
    std::string text(kCloudsHlsli, sizeof kCloudsHlsli - 1); text += kSkyDomeText; const char* const entry[3] = { "vs", "dome", "bow" }; ComPtr<ID3DBlob> err;
    for (int i = 0; i < 3; ++i) if (FAILED(D3DCompile(text.data(), text.size(), "dome", nullptr, nullptr, entry[i], i ? "ps_5_0" : "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &sdm.code[i], &err))) { Log("sky map: %s: %s", entry[i], err ? (const char*)err->GetBufferPointer() : "?"); sdm.failed = true; }
    sdm.state = 2;
}
static bool SkyDomeReady()
{
    if (!sdm.readAt || g_presentIndex + 1 - sdm.readAt >= 15) { sdm.readAt = g_presentIndex + 1; char e[16]; sdm.on = !EnvIs("F4RHI_SKYMIRROR", "0") && ((RtNextFlags() & 32) || (f4opt::Env("F4RHI_WETGROUND", e, sizeof e) && atof(e) > 0)); sdm.bows = f4opt::Env("F4RHI_RAINBOW", e, sizeof e) && atoi(e) > 0; }
    if ((!sdm.on && !sdm.bows) || sdm.failed) return false; if (!sdm.state) { sdm.state = 1; std::thread(SkyDomeMake).detach(); return false; } if (sdm.state != 2) return false; if (sdm.to) return true;
    ID3D11Device* d = g.device11.Get(); HRESULT hr; D3D11_TEXTURE2D_DESC s = {}; s.Width = s.Height = 256; s.MipLevels = s.ArraySize = 1; s.SampleDesc.Count = 1; s.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; s.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; s.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
    D3D11_BUFFER_DESC b = {}; b.ByteWidth = 208; b.BindFlags = D3D11_BIND_CONSTANT_BUFFER; D3D11_BLEND_DESC bl = {}; auto& t = bl.RenderTarget[0]; t.BlendEnable = TRUE; t.SrcBlend = t.DestBlend = D3D11_BLEND_ONE; t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD; t.SrcBlendAlpha = D3D11_BLEND_ZERO; t.DestBlendAlpha = D3D11_BLEND_ONE; t.RenderTargetWriteMask = 7; D3D11_SAMPLER_DESC sd = {}; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = 100; sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    if (FAILED(hr = ShareAs(s, sdm.t11, sdm.t12)) || FAILED(hr = d->CreateVertexShader(sdm.code[0]->GetBufferPointer(), sdm.code[0]->GetBufferSize(), nullptr, &sdm.vs)) || FAILED(hr = d->CreatePixelShader(sdm.code[1]->GetBufferPointer(), sdm.code[1]->GetBufferSize(), nullptr, &sdm.ps)) || FAILED(hr = d->CreatePixelShader(sdm.code[2]->GetBufferPointer(), sdm.code[2]->GetBufferSize(), nullptr, &sdm.bow)) || FAILED(hr = d->CreateBuffer(&b, nullptr, &sdm.cb)) || FAILED(hr = d->CreateBlendState(&bl, &sdm.add)) || FAILED(hr = d->CreateSamplerState(&sd, &sdm.clamp)) || FAILED(hr = d->CreateRenderTargetView(sdm.t11.Get(), nullptr, &sdm.to))) { Log("sky map: objects -> 0x%08lx; off", hr); sdm.failed = true; sdm.to.Reset(); return false; }
    return true;
}
// The bow stands opposite the sun while there are drops in the air and the sun is out: at the end of a shower and for an hour or two of the clock after it.
static float RainbowNow(const SkyRead& s, const float* sun)
{
    char e[16]; if (!sdm.bows) return 0; if (GetEnvironmentVariableA("F4RHI_RAINBOW_LEVEL", e, sizeof e)) return (float)atof(e);
    const float rain = WetRainNow(), wet = (std::min)(1.0f, (std::max)(0.0f, (WetFilmNow() - 0.35f) / 0.4f)), low = (std::min)(1.0f, (std::max)(0.0f, (0.68f - sun[2]) / 0.12f)) * (std::min)(1.0f, (std::max)(0.0f, sun[2] / 0.06f)); auto open = [](int kind) { return kind >= 0 && (kind & 1) ? 1.0f : kind >= 0 && (kind & 2) && !(kind & 0x1c) ? 0.35f : 0.0f; };
    float clear = open(s.kind[0]); if (s.kind[1] >= 0 && s.pct < 1) clear = open(s.kind[1]) + (clear - open(s.kind[1])) * s.pct; LightRead2 l = {}; const bool day = ReadSunAndAmbient(&l) && CloudsLum(l.sun) > 0.25f; return day ? wet * low * clear * (1 - 0.6f * rain) : 0;   // (by day alone: at night the light is the moon's)
}
static void SkyDomeConstants(float* k, const float* clip, const SkyRead& s)
{
    CloudsConstants(k, clip); float sun[3]; if (!ReadSun(sun)) sun[0] = sun[1] = 0, sun[2] = 1; memcpy(&k[40], sun, 12); const float want = RainbowNow(s, sun); sdm.bowNow += (want - sdm.bowNow) * 0.02f; if (GetEnvironmentVariableA("F4RHI_RAINBOW_LEVEL", nullptr, 0) > 0) sdm.bowNow = want; k[39] = sdm.bowNow;
}
static void SkyDomeDraw11(bool interior)   // before the passes' signal
{
    if (interior || sdm.drawnAt == g_presentIndex + 1 || !SkyDomeReady() || !sdm.on) return; SkyRead s; if (!SkyReadNow(&s)) return; float k[52]; const float none[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; SkyDomeConstants(k, none, s);
    const float scale = SkyScale(); for (int i = 0; i < 3; ++i) { k[i] = CloudsLinear(s.colors[0][i]) * scale; k[4 + i] = CloudsLinear(s.colors[7][i]) * scale; k[8 + i] = CloudsLinear(s.colors[8][i]) * scale; } memcpy(&k[36], &k[8], 12);
    const bool clouds = cl_.on && cl_.made && cl_.maps >= 2 && g_presentIndex + 1 - cl_.shownAt < 200; k[3] = clouds ? 1.0f : 0.0f; if (!clouds) {   // the game's own flat clouds: under a closed sky they are what is overhead, in the light the sky has low down
        float closed = CloudsOf(s.kind[0], s.form[0]).sheet; if (s.kind[1] >= 0 && s.pct < 1) { const float was = CloudsOf(s.kind[1], s.form[1]).sheet; closed = was + (closed - was) * s.pct; } for (int i = 0; i < 3; ++i) { k[i] += (k[8 + i] * 1.3f - k[i]) * closed; k[4 + i] += (k[8 + i] * 1.15f - k[4 + i]) * closed; } } ID3D11DeviceContext* dc = dv.deferred.Get(); D3D11_VIEWPORT vp = { 0, 0, 256, 256, 0, 1 }; ID3D11Buffer* cb = sdm.cb.Get(); ID3D11SamplerState* sm = sdm.clamp.Get(); ID3D11RenderTargetView* to = sdm.to.Get(); ID3D11ShaderResourceView* sr[2] = { clouds ? cl_.map[cl_.older].skyFrom.Get() : nullptr, clouds ? cl_.map[cl_.newer].skyFrom.Get() : nullptr }, *no[2] = {};
    dc->UpdateSubresource(cb, 0, nullptr, k, 0, 0); dc->OMSetRenderTargets(1, &to, nullptr); dc->OMSetBlendState(nullptr, nullptr, ~0u); dc->RSSetViewports(1, &vp); dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); dc->VSSetShader(sdm.vs.Get(), nullptr, 0); dc->PSSetShader(sdm.ps.Get(), nullptr, 0); dc->PSSetConstantBuffers(1, 1, &cb); dc->PSSetShaderResources(2, 2, sr); dc->PSSetSamplers(1, 1, &sm); dc->Draw(3, 0); dc->PSSetShaderResources(2, 2, no);
    ComPtr<ID3D11CommandList> cl; if (SUCCEEDED(dc->FinishCommandList(FALSE, &cl))) { g.context11->ExecuteCommandList(cl.Get(), TRUE); sdm.drawnAt = g_presentIndex + 1; if (!(sdm.said++ % 3000)) Log("sky map: up %.3f %.3f %.3f, low %.3f %.3f %.3f, horizon %.3f %.3f %.3f, clouds %d, rainbow %.2f", k[0], k[1], k[2], k[4], k[5], k[6], k[8], k[9], k[10], (int)clouds, sdm.bowNow); }
}
static ID3D12Resource* SkyDome12() { return sdm.drawnAt == g_presentIndex + 1 ? sdm.t12.Get() : nullptr; }
// Into the finished picture, over sky and far land. `a`, `b`: the game's renderer data and render target manager.
static void RainbowLay(void* a, void* b)
{
    if (!a || !b || g.mode != 3 || !Bridged() || dv.failed || !dv.deferred || !dv.depth11 || !SkyDomeReady() || !sdm.bows) return; LightRead2 lr; SkyRead s; if (!ReadSunAndAmbient(&lr) || lr.interior || !SkyReadNow(&s)) return;
    CameraRead cam = {}; CameraPick pick = {}; float clip[16], k[52]; if (!ReadCameraCache(&cam, &pick) || !ClipToWorld(cam.viewProj, cam.viewDir, clip, nullptr)) return; SkyDomeConstants(k, clip, s); if (sdm.bowNow < 0.01f) return;
    const game::RendererData* rd = static_cast<const game::RendererData*>(a); const UINT main = reinterpret_cast<const UINT*>(static_cast<const char*>(b) + game::kRenderTargetIds)[game::RT_MAIN]; if (main >= 101 || !rd->renderTargets[main].rtView) return; if (sdm.depthOf != dv.depth11.Get()) { sdm.depth.Reset(); if (FAILED(g.device11->CreateShaderResourceView(dv.depth11.Get(), nullptr, &sdm.depth))) return; sdm.depthOf = dv.depth11.Get(); }
    for (int i = 0; i < 3; ++i) k[28 + i] = lr.sun[i]; ID3D11DeviceContext* dc = dv.deferred.Get(); D3D11_VIEWPORT vp = { 0, 0, (float)RenderW(), (float)RenderH(), 0, 1 }; const float one[4] = { 1, 1, 1, 1 }; ID3D11Buffer* cb = sdm.cb.Get(); ID3D11ShaderResourceView* sr = sdm.depth.Get(), *no = nullptr; ID3D11RenderTargetView* to = rd->renderTargets[main].rtView;
    dc->UpdateSubresource(cb, 0, nullptr, k, 0, 0); dc->OMSetRenderTargets(1, &to, nullptr); dc->OMSetBlendState(sdm.add.Get(), one, ~0u); dc->RSSetViewports(1, &vp); dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); dc->VSSetShader(sdm.vs.Get(), nullptr, 0); dc->PSSetShader(sdm.bow.Get(), nullptr, 0); dc->PSSetConstantBuffers(1, 1, &cb); dc->PSSetShaderResources(6, 1, &sr); dc->Draw(3, 0); dc->PSSetShaderResources(6, 1, &no);
    ComPtr<ID3D11CommandList> cl; if (SUCCEEDED(dc->FinishCommandList(FALSE, &cl))) g.context11->ExecuteCommandList(cl.Get(), TRUE);
}
