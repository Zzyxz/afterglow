// Volumetric smoke, second part (F4RHI_SMOKE=1, live): the puffs particles.inl reads, drawn as a volume (shaders\smoke.hlsl) where the
// game drew flat cards. Part of f4rhi.cpp, included after sun\godrays.inl. Called at stage 1 of F4RHI_SunGodrays: the scene is lit, the
// interface and the upscaler come later. A frame without smoke on the screen costs nothing on the graphics card. The cards of a system
// are taken out (their vertices zeroed as they are packed) only while the volume is being drawn, so a frame has one or the other.
#include "../out/smoke_ps.h"
struct SmokeVolume {
    enum { kFires = 8, kHead = kFires * 2 + 2, kMax = 256, kRows = kHead + kMax * 2, kSlots = 8 };
    bool tried = false, ok = false; ComPtr<ID3D12PipelineState> pso; ComPtr<ID3D12DescriptorHeap> rtvHeap; ComPtr<ID3D12Resource> upload; float* uploadAt = nullptr; int slot = 0;
    ComPtr<ID3D11Texture2D> tex11; ComPtr<ID3D12Resource> tex12; ComPtr<ID3D11ShaderResourceView> srv, depthSrv; UINT width = 0, height = 0;
    ComPtr<ID3D11PixelShader> ps; ComPtr<ID3D11BlendState> blend; ComPtr<ID3D11Buffer> cb; double ms = 0; long frames = 0; UINT64 said = 0; std::vector<std::pair<float, const Puff*>> order; std::vector<const void*> seen;
};
static SmokeVolume smk;
static const char kSmokeApply[] =
    "Texture2D<float4> traced : register(t0); Texture2D<float> depthTex : register(t1);\n"
    "cbuffer c : register(b0) { int4 rect; }\n"   // the traced pixels there are
    "float Z(int2 p) { return 1 / (1.000001 - depthTex.Load(int3(p, 0))); }\n"
    "float4 ps(float4 pos : SV_Position) : SV_Target { int2 p = int2(pos.xy); float2 at = (pos.xy - 1) * 0.5; int2 q0 = int2(floor(at + 0.5)); float z = Z(p); float4 sum = 0; float all = 0;\n"
    "  for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) { int2 q = clamp(q0 + int2(x, y), rect.xy, rect.zw - 1); float2 d = float2(q0 + int2(x, y)) - at; float zq = Z(q * 2);\n"
    "    float w = exp(-dot(d, d) * 0.9) * max(1e-4, saturate(1 - abs(zq - z) / (0.12 * z))); sum += traced.Load(int3(q, 0)) * w; all += w; }\n"
    "  sum /= all; if (sum.a < 0.002) discard; return sum; }\n";
static bool SmokeObjects()
{
    if (smk.tried) return smk.ok; smk.tried = true; HRESULT hr = S_OK; int step = 0; ComPtr<ID3DBlob> ps, err; const double t0 = NowMs();
    do {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p = {}; GodraysTraceDesc(p, scene.root.Get()); p.PS = { kSmokePs, sizeof kSmokePs };
        step = 1; if (FAILED(hr = g.device12->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&smk.pso)))) break;
        D3D12_DESCRIPTOR_HEAP_DESC h = {}; h.NumDescriptors = 1; h.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; step = 2; if (FAILED(hr = g.device12->CreateDescriptorHeap(&h, IID_PPV_ARGS(&smk.rtvHeap)))) break;
        step = 3; if (FAILED(hr = Buffer12(SmokeVolume::kRows * 16 * SmokeVolume::kSlots, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ, smk.upload)) || FAILED(hr = smk.upload->Map(0, nullptr, (void**)&smk.uploadAt))) break;
        step = 4; if (FAILED(hr = D3DCompile(kSmokeApply, sizeof kSmokeApply - 1, "smoke", nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, &err)) || FAILED(hr = g.device11->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &smk.ps))) break;
        D3D11_BLEND_DESC b = {}; auto& t = b.RenderTarget[0]; t.BlendEnable = TRUE; t.SrcBlend = D3D11_BLEND_ONE; t.DestBlend = D3D11_BLEND_INV_SRC_ALPHA; t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD; t.SrcBlendAlpha = D3D11_BLEND_ZERO; t.DestBlendAlpha = D3D11_BLEND_ONE; t.RenderTargetWriteMask = 7;
        step = 5; if (FAILED(hr = g.device11->CreateBlendState(&b, &smk.blend))) break;
        D3D11_BUFFER_DESC d = {}; d.ByteWidth = 16; d.Usage = D3D11_USAGE_DEFAULT; d.BindFlags = D3D11_BIND_CONSTANT_BUFFER; step = 6; if (FAILED(hr = g.device11->CreateBuffer(&d, nullptr, &smk.cb))) break;
        smk.ok = true;
    } while (false);
    Log("smoke: pipeline -> 0x%08lx (step %d) %s, %.1f ms", hr, step, err ? (const char*)err->GetBufferPointer() : "", NowMs() - t0); return smk.ok;
}
static void SmokeDraw(void* a, void* b)
{
    static UINT64 readAt = 0; if (!readAt || g_presentIndex - readAt >= 30) { readAt = g_presentIndex + 1; char e[16]; const int mode = f4opt::Env("F4RHI_SMOKE", e, sizeof e) ? !strcmp(e, "1") : 0; if (mode != g_smokeMode.load()) { g_smokeMode = mode; Log("smoke: %s (F4RHI_SMOKE)", mode ? "a volume" : "the game's own cards"); } }
    if (!g_smokeMode.load() || !ptc || !ptc->hooked || !a || !b || !Bridged() || dv.failed || !scene.ok || !scene.root || g_presentIndex + 1 - g_smokeLight.at > 2) return;
    CameraRead cam = {}; CameraPick pick = {}; RayViewArgs ray = {}; ray.fromGame = true; ray.depthMin = GameDepthMin(); ray.bias = 1.0f;
    if (!ReadCameraCache(&cam, &pick) || !ClipToWorld(cam.viewProj, cam.viewDir, ray.clipToWorld, nullptr)) return;
    memcpy(ray.posAdjust, cam.posAdjust, sizeof ray.posAdjust); if (!ReadSun(ray.toSun)) { ray.toSun[0] = ray.toSun[1] = 0; ray.toSun[2] = 1; }
    if (!SmokeObjects()) return;
    for (int i = 0; i < 3; ++i) g_smokeEye[i].store(cam.posAdjust[i], std::memory_order_relaxed); g_smokeDrawnAt = g_presentIndex + 1;   // from here on the cards of the systems this takes are left out
    const int side = (int)((g_presentIndex + 1) & 1); if (ptc->frame[side] != g_presentIndex + 1) return;   // no particles at all this frame
    const UINT n = (std::min)(ptc->systems[side].load(), (UINT)Particles::kSystems);
    double m44[16], w2c[16]; for (int i = 0; i < 16; ++i) m44[i] = ray.clipToWorld[i]; if (!Invert4(m44, w2c)) return;
    struct Fire { float at[3], size, colour[3], far_; } fire[SmokeVolume::kFires + 1]; int fires = 0; smk.order.clear(); smk.seen.clear(); float low[2] = { 1, 1 }, high[2] = { -1, -1 };
    for (UINT i = 0; i < n; ++i) {
        const PuffSystem& s = ptc->system[side][i]; if (!s.count || (!s.taken && (((s.alphaFlags >> 5) & 15) != 0 || !s.flame))) continue;
        if (std::find(smk.seen.begin(), smk.seen.end(), s.geo) != smk.seen.end()) continue; smk.seen.push_back(s.geo);   // drawn twice (another view): one volume
        if (!s.taken) {   // additive and large: a fire
            Fire f = {}; float w = 0; for (UINT k = 0; k < s.count; ++k) { const Puff& p = ptc->puff[side][s.first + k]; if (p.radius < 12) continue; const float q = p.rgba[3]; w += q; f.size += p.radius * q; for (int c = 0; c < 3; ++c) { f.at[c] += p.at[c] * q; f.colour[c] += p.rgba[c] * q; } }
            if (w < 0.2f) continue; f.size = f.size / w * 2; float d2 = 0; for (int c = 0; c < 3; ++c) { f.at[c] = f.at[c] / w - cam.posAdjust[c]; f.colour[c] /= w; d2 += f.at[c] * f.at[c]; } f.far_ = d2;
            if (d2 > 6000.0f * 6000.0f) continue; const float red[3] = { 3.2f, 1.15f, 0.27f }; for (int c = 0; c < 3; ++c) f.colour[c] *= red[c];
            int at = fires; while (at > 0 && fire[at - 1].far_ > f.far_) { fire[at] = fire[at - 1]; --at; } fire[at] = f; if (fires < SmokeVolume::kFires) ++fires; continue;
        }
        for (UINT k = 0; k < s.count; ++k) {
            const Puff& p = ptc->puff[side][s.first + k]; if (p.rgba[3] < 0.01f || p.radius < 4) continue; const float o[3] = { p.at[0] - cam.posAdjust[0], p.at[1] - cam.posAdjust[1], p.at[2] - cam.posAdjust[2] };
            float box[4] = { 1e9f, 1e9f, -1e9f, -1e9f }; bool around = false;   // its rectangle on the screen, from the corners of the box around it
            for (int c = 0; c < 8; ++c) { const double q[4] = { o[0] + (c & 1 ? p.radius : -p.radius), o[1] + (c & 2 ? p.radius : -p.radius), o[2] + (c & 4 ? p.radius : -p.radius), 1 }; double r[4] = {}; for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) r[y] += w2c[y * 4 + x] * q[x];
                if (r[3] < 5) { around = true; continue; } for (int x = 0; x < 2; ++x) { const float v = (float)(r[x] / r[3]); if (v < box[x]) box[x] = v; if (v > box[2 + x]) box[2 + x] = v; } }
            if (box[2] < box[0]) continue;   // wholly behind the eye
            if (around) { box[0] = box[1] = -1; box[2] = box[3] = 1; } if (box[0] >= 1 || box[1] >= 1 || box[2] <= -1 || box[3] <= -1) continue;
            for (int x = 0; x < 2; ++x) { low[x] = (std::min)(low[x], box[x]); high[x] = (std::max)(high[x], box[2 + x]); }
            smk.order.push_back({ sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]) - p.radius, &p });
        }
    }
    if (smk.order.empty()) return;
    hitch::Scope hsPass(hitch::kRtPass); const double t0 = NowMs();
    std::sort(smk.order.begin(), smk.order.end(), [](const std::pair<float, const Puff*>& x, const std::pair<float, const Puff*>& y) { return x.first < y.first; });
    const UINT count = (std::min)((UINT)smk.order.size(), (UINT)SmokeVolume::kMax);
    const game::RendererData* rd = static_cast<const game::RendererData*>(a);
    const UINT* rtIds = reinterpret_cast<const UINT*>(static_cast<const char*>(b) + game::kRenderTargetIds), *dsIds = reinterpret_cast<const UINT*>(static_cast<const char*>(b) + game::kDepthStencilTargetIds); const UINT ds = dsIds[game::DS_MAIN], main = rtIds[game::RT_MAIN];
    if (!(ds < 13 && main < 101 && rd->depthStencilTargets[ds].texture && rd->renderTargets[main].rtView && rd->renderTargets[main].texture)) return;
    ID3D11Texture2D* depth = rd->depthStencilTargets[ds].texture; if (!DepthViewPrepare(depth, rd->renderTargets[main].texture, true)) return;
    if (smk.width != dv.width || smk.height != dv.height) {
        if (smk.tex12) WaitForD3D12(dv.lastSubmitted); smk.tex11.Reset(); smk.tex12.Reset(); smk.srv.Reset(); smk.depthSrv.Reset(); HRESULT hr;
        D3D11_TEXTURE2D_DESC s = {}; s.Width = (dv.width + 1) / 2; s.Height = (dv.height + 1) / 2; s.MipLevels = s.ArraySize = 1; s.SampleDesc.Count = 1; s.Usage = D3D11_USAGE_DEFAULT; s.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE; s.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; s.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(hr = ShareAs(s, smk.tex11, smk.tex12)) || FAILED(hr = g.device11->CreateShaderResourceView(smk.tex11.Get(), nullptr, &smk.srv)) || FAILED(hr = g.device11->CreateShaderResourceView(dv.depth11.Get(), nullptr, &smk.depthSrv))) { Log("smoke: textures -> 0x%08lx", hr); smk.ok = false; g_smokeDrawnAt = 0; return; }
        g.device12->CreateRenderTargetView(smk.tex12.Get(), nullptr, smk.rtvHeap->GetCPUDescriptorHandleForHeapStart()); smk.width = dv.width; smk.height = dv.height;
    }
    const int hw = (int)(RenderW() + 1) / 2, hh = (int)(RenderH() + 1) / 2; D3D12_RECT rect;
    rect.left = (std::max)(0, (int)((low[0] * 0.5f + 0.5f) * hw) - 2); rect.right = (std::min)(hw, (int)((high[0] * 0.5f + 0.5f) * hw) + 3); rect.top = (std::max)(0, (int)((0.5f - high[1] * 0.5f) * hh) - 2); rect.bottom = (std::min)(hh, (int)((0.5f - low[1] * 0.5f) * hh) + 3);
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;
    float* v = smk.uploadAt + (size_t)smk.slot * SmokeVolume::kRows * 4; const UINT64 address = smk.upload->GetGPUVirtualAddress() + (UINT64)smk.slot * SmokeVolume::kRows * 16; smk.slot = (smk.slot + 1) % SmokeVolume::kSlots;
    float strength = 1.0f; { static UINT64 at = 0; static float k = 1; if (!at || g_presentIndex - at >= 30) { at = g_presentIndex + 1; char e[16]; k = f4opt::Env("F4RHI_SMOKE_DENSITY", e, sizeof e) ? (float)atof(e) : 1.0f; if (!(k >= 0 && k <= 10)) k = 1; } strength = k; }
    for (int i = 0; i < fires; ++i) { float* q = v + i * 8; memcpy(q, fire[i].at, 12); q[3] = fire[i].size; memcpy(q + 4, fire[i].colour, 12); q[7] = 0; }
    { const SmokeLight& l = g_smokeLight; float* q = v + SmokeVolume::kFires * 8; for (int i = 0; i < 3; ++i) { const float mid = l.amb[3][i], z = l.amb[2][i]; q[i] = powf((std::max)(0.0f, mid + z), 2.2f); q[4 + i] = powf((std::max)(0.0f, mid - z), 2.2f); } q[3] = q[7] = 0;
      for (int k = 0; k < 8; k += 4) { const float grey = 0.3f * q[k] + 0.59f * q[k + 1] + 0.11f * q[k + 2]; for (int i = 0; i < 3; ++i) q[k + i] = grey + (q[k + i] - grey) * 0.35f; } }   // soot is grey: under the plain blue of the sky it looked like steam lit by a lamp
    for (UINT i = 0; i < count; ++i) { const Puff& p = *smk.order[i].second; float* q = v + (SmokeVolume::kHead + i * 2) * 4; for (int c = 0; c < 3; ++c) { q[c] = p.at[c] - cam.posAdjust[c]; q[4 + c] = 0.04f + 0.36f * (std::min)(1.0f, (std::max)(0.0f, p.rgba[c])); } q[3] = p.radius; float born = 1; for (int f = 0; f < fires; ++f) { float d2 = 0; for (int c = 0; c < 3; ++c) d2 += (q[c] - fire[f].at[c]) * (q[c] - fire[f].at[c]); born = (std::min)(born, sqrtf(d2) / (fire[f].size * 2.2f + 1)); } q[7] = -logf(1 - (std::min)(0.95f, p.rgba[3] * 0.7f)) * strength * (0.08f + 0.92f * born * born); }   // (a flame burns its smoke: it thickens above it)
    float c[32] = {}; memcpy(c, ray.clipToWorld, 64); const UINT size = (RenderW() & 0xffff) | (RenderH() << 16), counts = count | ((UINT)fires << 16); memcpy(&c[16], &size, 4); memcpy(&c[17], &counts, 4);
    c[18] = (float)fmod(NowMs() * 0.001 * 45, 1e5); c[19] = ray.depthMin; memcpy(&c[20], ray.toSun, 12); c[23] = (float)(g_presentIndex % 64); memcpy(&c[24], cam.posAdjust, 12); c[27] = 44; memcpy(&c[28], g_smokeLight.sun, 12);
    if (!TracePass(depth, ray, smk.pso.Get(), smk.tex12.Get(), smk.rtvHeap->GetCPUDescriptorHandleForHeapStart(), c, "smoke", &rect, 32, address)) return;
    {
        ID3D11DeviceContext* d = dv.deferred.Get(); const int r[4] = { (int)rect.left, (int)rect.top, (int)rect.right, (int)rect.bottom }; D3D11_VIEWPORT vp = { (float)r[0] * 2, (float)r[1] * 2, (float)(r[2] - r[0]) * 2, (float)(r[3] - r[1]) * 2, 0, 1 };
        ID3D11ShaderResourceView* sr[2] = { smk.srv.Get(), smk.depthSrv.Get() }; ID3D11Buffer* cb = smk.cb.Get(); ID3D11RenderTargetView* to = rd->renderTargets[main].rtView; const float factor[4] = { 1, 1, 1, 1 }; ComPtr<ID3D11CommandList> cl;
        d->UpdateSubresource(cb, 0, nullptr, r, 0, 0); d->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); d->OMSetRenderTargets(1, &to, nullptr); d->OMSetBlendState(smk.blend.Get(), factor, ~0u); d->RSSetViewports(1, &vp);
        d->VSSetShader(dv.vs11.Get(), nullptr, 0); d->PSSetShader(smk.ps.Get(), nullptr, 0); d->PSSetShaderResources(0, 2, sr); d->PSSetConstantBuffers(0, 1, &cb); d->Draw(3, 0);
        if (SUCCEEDED(d->FinishCommandList(FALSE, &cl))) g.context11->ExecuteCommandList(cl.Get(), TRUE);
    }
    smk.ms += NowMs() - t0; ++smk.frames;
    if (g_presentIndex - smk.said >= 1200) { smk.said = g_presentIndex; Log("smoke: %u puffs of %u, %d fires, %ld x %ld traced pixels of %d x %d, %.2f ms a frame on the main thread; sun %.2f %.2f %.2f, first puff alpha %.2f colour %.2f %.2f %.2f", count, (UINT)smk.order.size(), fires, rect.right - rect.left, rect.bottom - rect.top, hw, hh, smk.ms / smk.frames, g_smokeLight.sun[0], g_smokeLight.sun[1], g_smokeLight.sun[2], smk.order[0].second->rgba[3], smk.order[0].second->rgba[0], smk.order[0].second->rgba[1], smk.order[0].second->rgba[2]); smk.ms = 0; smk.frames = 0; }
}
