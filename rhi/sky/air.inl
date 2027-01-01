// Lamps in the air, and the haze of rooms (F4RHI_LAMPAIR, live; docs\port\fog.md). Part of f4rhi.cpp, included before sun\godrays.inl; called at stage 1 of F4RHI_SunGodrays,
// before the smoke. shaders\air.hlsl traces one pixel in sixteen; what comes out is averaged over the frames, spread over the full picture by distance, and added.
// Outdoors the ground fog (F4RHI_AIR) thickens it where it lies: a street lamp has its halo in the mist. No lamp in reach and no room: nothing runs.
#include "../out/air_ps.h"
static void GodraysTraceDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& p, ID3D12RootSignature* root);   // sun\godrays.inl
struct LampAir {
    enum { kMax = 64, kSlots = 6 }; bool tried = false, ok = false; ComPtr<ID3D12PipelineState> pso; ComPtr<ID3D12DescriptorHeap> rtvHeap; ComPtr<ID3D12Resource> upload, tex12; float* uploadAt = nullptr; int slot = 0;
    ComPtr<ID3D11Texture2D> tex11, kept[2]; ComPtr<ID3D11RenderTargetView> keptTo[2]; ComPtr<ID3D11ShaderResourceView> srv, depthSrv, keptFrom[2]; ComPtr<ID3D11PixelShader> keep, lay; ComPtr<ID3D11BlendState> blend; ComPtr<ID3D11Buffer> cb;
    UINT width = 0, height = 0; int now = 0; UINT64 keptAt = 0, readAt = 0, said = 0; float before[16], pos[3], on = 0, rays = 2; double inv[16]; long frames = 0; double ms = 0;
};
static LampAir la;
static const char kLampAirText[] =
    "Texture2D<float4> t : register(t0); Texture2D<float> depthTex : register(t1); Texture2D<float4> before : register(t2); SamplerState s : register(s0);\n"
    "cbuffer c : register(b0) { row_major float4x4 clipToWorld; row_major float4x4 was; float4 moved; float4 size; float4 haze; float4 sky; }\n"   // moved: this origin to the last one's, w: this frame's share; size: the picture, the depth where the world begins, 1 / the kept texture's width; haze: its light, thickness a unit; sky.x: the most it hides
    "float3 Un(float2 n, float d) { float4 p = mul(clipToWorld, float4(n, d, 1)); return p.xyz / p.w; }\n"
    "float Win(float d) { return saturate(2.5 - abs(d)); }\n"
    "float4 keep(float4 pos : SV_Position) : SV_Target { int2 c = int2(pos.xy), top = int2(ceil(size.xy / 4)) - 1; float4 now = t.Load(int3(c, 0)); float len = max(now.a, 1); float3 mean = 0, sq = 0; float n = 0; float4 rough = 0;\n"
    "  for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) { int2 q = c + int2(x, y); if (any(q < 0) || any(q > top)) continue; float4 v = t.Load(int3(q, 0)); float near_ = Win(x) * Win(y), w = near_ * max(saturate((0.2 - abs(v.a / len - 1)) / 0.1), 0.002); float3 l = v.rgb / (1 + dot(v.rgb, 0.4)); mean += l * w; sq += l * l * w; n += w; rough += float4(l * sqrt(min(len / max(v.a, 1), 1)), 1) * (near_ / (1 + 8 * abs(v.a / len - 1))); }\n"
    "  mean /= n; float3 dev = sqrt(max(sq / n - mean * mean, 0)); mean = lerp(rough.rgb / max(rough.a, 1e-4), mean, saturate(n / 4)); if (moved.w <= 0) return float4(mean, now.a);\n"
    "  float2 at = float2(c) * 4 + 2, nd = float2(at.x / size.x * 2 - 1, 1 - at.y / size.y * 2); float3 eye = Un(nd, 0), dir = normalize(Un(nd, 1) - eye); float4 h = mul(was, float4(eye + dir * len * 0.7 + moved.xyz, 1)); if (h.w <= 0) return float4(mean, now.a);\n"
    "  float2 u = float2(h.x / h.w * 0.5 + 0.5, 0.5 - h.y / h.w * 0.5) * size.xy / 4 - 0.5; if (any(u < -0.5) || any(u > float2(top) + 0.5)) return float4(mean, now.a); int2 b = int2(floor(u)); float2 f = u - b; float3 old = 0; float have = 0;\n"
    "  for (int j = 0; j < 4; ++j) { int2 o = int2(j & 1, j >> 1); float4 v = before.Load(int3(clamp(b + o, 0, top), 0)); float w = (o.x ? f.x : 1 - f.x) * (o.y ? f.y : 1 - f.y) * saturate((0.25 - abs(v.a / len - 1)) / 0.1); old += v.rgb * w; have += w; }\n"
    "  if (have < 0.05) { old = 0; have = 0; b = int2(floor(u + 0.5)); for (int m = -2; m <= 2; ++m) for (int k = -2; k <= 2; ++k) { int2 o = b + int2(k, m); if (any(o < 0) || any(o > top)) continue; float4 v = before.Load(int3(o, 0)); float w = Win(o.x - u.x) * Win(o.y - u.y) * saturate((0.25 - abs(v.a / len - 1)) / 0.1); old += v.rgb * w; have += w; } }\n"   // the jitter moves a cell between a fence and what lies behind it: its neighbours still know the other distance
    "  if (have < 0.05) return float4(mean, now.a); old /= have; float3 band = dev * 1.5 + mean * 0.35 + 0.0005; old = clamp(old, mean - band, mean + band); return float4(lerp(old, mean, moved.w), now.a); }\n"
    "float4 ps(float4 pos : SV_Position) : SV_Target { int2 p = int2(pos.xy), top = int2(ceil(size.xy / 4)) - 1; float2 nd = float2(pos.x / size.x * 2 - 1, 1 - pos.y / size.y * 2); float3 eye = Un(nd, 0), ray = Un(nd, 1) - eye; float raw = depthTex.Load(int3(p, 0)), len = raw < 0.99999 ? length(Un(nd, saturate((raw - size.z) / (1 - size.z))) - eye) : 1e5; float cut = min(len, sky.y);\n"
    "  float2 u = (pos.xy - 0.5) / 4; int2 f0 = int2(floor(u + 0.5)) - 2; float3 sum = 0; float n = 0; float4 rough = 0; for (int y = 0; y < 5; ++y) for (int x = 0; x < 5; ++x) { int2 q = f0 + int2(x, y); float w = Win(q.x - u.x) * Win(q.y - u.y); if (w <= 0) continue; float4 v = t.Load(int3(clamp(q, 0, top), 0)); rough += float4(v.rgb * sqrt(min(cut / max(v.a, 1), 1)), 1) * (w / (1 + 8 * abs(v.a / max(cut, 1) - 1))); w *= max(saturate((0.12 - abs(v.a / max(cut, 1) - 1)) / 0.08), 0.0005); sum += v.rgb * w; n += w; }\n"
    "  sum = lerp(rough.rgb / max(rough.a, 1e-4), sum / n, saturate(n / 4)); sum /= max(1 - dot(sum, 0.4), 0.05); float hides = min(1 - exp(-haze.w * len), sky.x); return float4(sum + haze.rgb * hides, hides); }\n";
static bool LampAirObjects()
{
    if (la.tried) return la.ok; la.tried = true; HRESULT hr = S_OK; int step = 0; ComPtr<ID3DBlob> b, err; const double t0 = NowMs();
    do {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p = {}; GodraysTraceDesc(p, scene.root.Get()); p.PS = { kAirPs, sizeof kAirPs }; step = 1; if (FAILED(hr = g.device12->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&la.pso)))) break;
        D3D12_DESCRIPTOR_HEAP_DESC h = {}; h.NumDescriptors = 1; h.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV; step = 2; if (FAILED(hr = g.device12->CreateDescriptorHeap(&h, IID_PPV_ARGS(&la.rtvHeap)))) break;
        step = 3; if (FAILED(hr = Buffer12(sizeof(rtp::Light) * LampAir::kMax * LampAir::kSlots, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ, la.upload)) || FAILED(hr = la.upload->Map(0, nullptr, (void**)&la.uploadAt))) break;
        step = 4; if (FAILED(hr = D3DCompile(kLampAirText, sizeof kLampAirText - 1, "lampair", nullptr, nullptr, "keep", "ps_5_0", 0, 0, &b, &err)) || FAILED(hr = g.device11->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &la.keep))) break; b.Reset(); err.Reset();
        step = 5; if (FAILED(hr = D3DCompile(kLampAirText, sizeof kLampAirText - 1, "lampair", nullptr, nullptr, "ps", "ps_5_0", 0, 0, &b, &err)) || FAILED(hr = g.device11->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &la.lay))) break;
        D3D11_BLEND_DESC bl = {}; auto& t = bl.RenderTarget[0]; t.BlendEnable = TRUE; t.SrcBlend = D3D11_BLEND_ONE; t.DestBlend = D3D11_BLEND_INV_SRC_ALPHA; t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD; t.SrcBlendAlpha = D3D11_BLEND_ZERO; t.DestBlendAlpha = D3D11_BLEND_ONE; t.RenderTargetWriteMask = 7; step = 6; if (FAILED(hr = g.device11->CreateBlendState(&bl, &la.blend))) break;
        D3D11_BUFFER_DESC d = {}; d.ByteWidth = 192; d.BindFlags = D3D11_BIND_CONSTANT_BUFFER; step = 7; if (FAILED(hr = g.device11->CreateBuffer(&d, nullptr, &la.cb))) break; la.ok = true;
    } while (false);
    Log("lamps in the air: made -> 0x%08lx (step %d) %s, %.1f ms", hr, step, err ? (const char*)err->GetBufferPointer() : "", NowMs() - t0); return la.ok;
}
static struct LampAirDue { bool due = false; RayViewArgs ray; float c[32]; UINT64 address = 0; bool room = false; float amb[3], reach = 0; double t0 = 0; } lad;
// Where a lamp's glow in the air sits, and how much of it there is. The game often hangs the light well below the lamp (WorkshopStreetLamp03: the bulb
// 303 units up, the light some 80 lower), so that the ground is lit: a ball of light in empty air. The glow goes to the glowing shape nearest the light,
// within the reach that makes a light a fixture; found once, it stays (the shape may leave the scene). A designer's fill light has no lamp and no
// glow; one without a glowing shape has no bright middle. The player's own light: only its beam in first person, or it is a fog around the player.
enum : UINT { LAMPAIR_PLAIN = 1u << 30 };   // air.hlsl: no bright middle
static long g_airMoved = 0, g_airLeft = 0;
// A lamp that stands in for the sun (Enhanced Lights and FX puts one far above a roof: radius 6119, 6.6 times as bright as white) would fill the room with white fog: the air takes as much
// of it as of the strongest street lamp.
static float LampAirShare(const rtp::Light& l) { const float much = l.radius * (0.3f * l.color[0] + 0.55f * l.color[1] + 0.15f * l.color[2]); return much > 6000 ? 6000 / much : 1.0f; }
static float LampAirPlace(rtp::Light& l, const float* posAdjust, UINT64 frame)
{
    float w[3]; for (int i = 0; i < 3; ++i) w[i] = l.pos[i] + posAdjust[i];
    if (l.flags & LAMPAIR_PLAYER) { l.flags |= LAMPAIR_PLAIN; return g_airThird || !(l.flags & rtp::LIGHT_SPOT) ? 0.0f : 0.35f; }
    const UINT cls = (l.flags & rtp::LIGHT_CLASS_MASK) >> rtp::LIGHT_CLASS_SHIFT; if (cls == rtp::LC_FILL) { ++g_airLeft; return 0; }
    struct Bulb { float off[3], radius; bool found; UINT64 seen; }; static std::unordered_map<UINT64, Bulb> bulbs; const UINT64 key = ((UINT64)(UINT)(int)floorf(w[0] / 4) * 73856093ull) ^ ((UINT64)(UINT)(int)floorf(w[1] / 4) * 19349663ull << 7) ^ ((UINT64)(UINT)(int)floorf(w[2] / 4) * 83492791ull << 13);
    if (bulbs.size() > 2048) for (auto it = bulbs.begin(); it != bulbs.end();) it = frame - it->second.seen > 600 ? bulbs.erase(it) : std::next(it);
    Bulb& b = bulbs[key]; const bool fresh = !b.seen || (!b.found && (frame & 15) == (key & 15)); b.seen = frame;
    if (fresh) { float best = rtp::LightEmissiveReach(l.radius, lcls.rules); if (l.flags & LAMPAIR_OWN) best = (std::max)(best, (std::min)(0.6f * l.radius, 320.0f));   // (a lamp's own bulb: up to 270 units off in the workshop's street lamps)
        for (const EmissiveShape& s : lcls.glow) { if (!(s.radius < 96)) continue; const float o[3] = { s.pos[0] - w[0], s.pos[1] - w[1], s.pos[2] - w[2] }, d = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]); if (d < best) { best = d; memcpy(b.off, o, 12); b.radius = s.radius; b.found = true; } } }
    if (!b.found) { l.flags |= LAMPAIR_PLAIN; return (cls == rtp::LC_UNKNOWN ? 0.5f : 1.0f) * LampAirShare(l); }
    for (int i = 0; i < 3; ++i) l.pos[i] += b.off[i]; ++g_airMoved;
    const UINT stop = (UINT)(std::min)(63.0f, ceilf((b.radius + 8) / 4)); l.flags = (l.flags & ~(63u << rtp::LIGHT_SKIP_SHIFT)) | (stop << rtp::LIGHT_SKIP_SHIFT); return LampAirShare(l);   // its shadow rays end outside the bulb
}
static void LampAirPrepare(void* a, void* b, float ground, const float* drift, float base, float height)   // ground: how much the ground fog adds to the dust (0: none)
{
    lad.due = false; g_traceAlso.due = false; if (!la.readAt || g_presentIndex + 1 - la.readAt >= 30) { la.readAt = g_presentIndex + 1; char e[16]; const float v = f4opt::Env("F4RHI_LAMPAIR", e, sizeof e) ? (float)atof(e) : 0, on = v > 0 && v <= 10 ? v : 0; if (on != la.on) { la.on = on; Log("lamps in the air (F4RHI_LAMPAIR): %.2f", on); }
        const int n = f4opt::Env("F4RHI_LAMPAIR_RAYS", e, sizeof e) ? atoi(e) : 2; const float rays = n >= 4 ? 4.0f : n >= 2 || n < 1 ? 2.0f : 1.0f; if (rays != la.rays) { la.rays = rays; Log("lamps in the air: %.0f shadow rays a cell (F4RHI_LAMPAIR_RAYS)", rays); } }
    if (!(la.on > 0) || !a || !b || g.mode != 3 || !Bridged() || dv.failed || !scene.ok || !scene.root || classic::NoHaze()) return;
    LightRead2 lr; if (!ReadSunAndAmbient(&lr)) return; const UINT64 frame = g_presentIndex + 1; CameraRead cam = {}; CameraPick pick = {}; RayViewArgs ray = {}; ray.fromGame = true; ray.depthMin = GameDepthMin(); ray.bias = 1.0f;
    if (!ReadCameraCache(&cam, &pick) || !ClipToWorld(cam.viewProj, cam.viewDir, ray.clipToWorld, nullptr)) return; memcpy(ray.posAdjust, cam.posAdjust, sizeof ray.posAdjust); if (!ReadSun(ray.toSun)) { ray.toSun[0] = ray.toSun[1] = 0; ray.toSun[2] = 1; }
    if (g_airLampsAt != frame) { static rtp::Light all[kRtMaxLights]; long boxes = 0; const int n = ReadLights(all, cam.posAdjust, 1, &boxes); if (n < 0) return; g_airLamps.assign(all, all + n); g_airLampsAt = frame; }
    double m44[16], inv[16]; for (int i = 0; i < 16; ++i) m44[i] = ray.clipToWorld[i]; if (!Invert4(m44, inv)) return; const float reach = lr.interior ? 5000.0f : 7000.0f; float eye[3]; for (int i = 0; i < 3; ++i) eye[i] = ray.clipToWorld[i * 4 + 3] / (ray.clipToWorld[15] ? ray.clipToWorld[15] : 1);
    struct Pick { float w; rtp::Light l; }; static std::vector<Pick> list; list.clear(); const float day = CloudsLum(lr.sun) + 0.5f * CloudsLum(lr.amb[3]); const float shown = lr.interior ? 1.0f : (std::min)(1.0f, (std::max)(0.0f, 1.3f - 2 * day));   // outdoors by day a lamp lights no air one could see
    for (const rtp::Light& l : g_airLamps) {
        if (!(l.radius > 8) || (l.flags & rtp::LIGHT_BOX)) continue; const float lum = CloudsLum(l.color); if (!(lum * shown > 0.004f)) continue; const float o[3] = { l.pos[0], l.pos[1], l.pos[2] }; const float dist = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]); if (dist - l.radius > reach) continue;
        double r[4] = {}; for (int y = 0; y < 4; ++y) r[y] = inv[y * 4] * o[0] + inv[y * 4 + 1] * o[1] + inv[y * 4 + 2] * o[2] + inv[y * 4 + 3]; if (dist > l.radius) { if (r[3] < -l.radius) continue; const double room = r[3] + l.radius * 2.2; if (fabs(r[0]) > room || fabs(r[1]) > room * 1.8) continue; }   // wholly out of view
        rtp::Light at = l; const float dim = LampAirPlace(at, cam.posAdjust, frame); if (!(dim > 0.01f)) continue; for (int i = 0; i < 3; ++i) at.color[i] *= dim * shown;
        list.push_back({ lum * l.radius / (dist + 200), at });
    }
    if (list.empty() && !lr.interior) return; if (list.size() > LampAir::kMax) { std::nth_element(list.begin(), list.begin() + LampAir::kMax, list.end(), [](const Pick& x, const Pick& y) { return x.w > y.w; }); list.resize(LampAir::kMax); }
    if (!LampAirObjects()) return; hitch::Scope hsPass(hitch::kRtPass); const double t0 = NowMs();
    const game::RendererData* rd = static_cast<const game::RendererData*>(a); const UINT ds = reinterpret_cast<const UINT*>(static_cast<const char*>(b) + game::kDepthStencilTargetIds)[game::DS_MAIN], main = reinterpret_cast<const UINT*>(static_cast<const char*>(b) + game::kRenderTargetIds)[game::RT_MAIN];
    if (!(ds < 13 && main < 101 && rd->depthStencilTargets[ds].texture && rd->renderTargets[main].rtView && rd->renderTargets[main].texture)) return; ID3D11Texture2D* depth = rd->depthStencilTargets[ds].texture; if (!DepthViewPrepare(depth, rd->renderTargets[main].texture, true)) return;
    if (la.width != dv.width || la.height != dv.height) {
        if (la.tex12) WaitForD3D12(dv.lastSubmitted); la.keptAt = 0; HRESULT hr; la.tex11.Reset(); la.tex12.Reset(); la.srv.Reset(); la.depthSrv.Reset(); D3D11_TEXTURE2D_DESC s = {}; s.Width = (dv.width + 3) / 4; s.Height = (dv.height + 3) / 4; s.MipLevels = s.ArraySize = 1; s.SampleDesc.Count = 1; s.Format = DXGI_FORMAT_R16G16B16A16_FLOAT; s.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; bool ok = true;
        for (int i = 0; i < 2 && ok; ++i) { la.kept[i].Reset(); la.keptTo[i].Reset(); la.keptFrom[i].Reset(); ok = SUCCEEDED(hr = g.device11->CreateTexture2D(&s, nullptr, &la.kept[i])) && SUCCEEDED(hr = g.device11->CreateRenderTargetView(la.kept[i].Get(), nullptr, &la.keptTo[i])) && SUCCEEDED(hr = g.device11->CreateShaderResourceView(la.kept[i].Get(), nullptr, &la.keptFrom[i])); }
        s.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE; if (!ok || FAILED(hr = ShareAs(s, la.tex11, la.tex12)) || FAILED(hr = g.device11->CreateShaderResourceView(la.tex11.Get(), nullptr, &la.srv)) || FAILED(hr = g.device11->CreateShaderResourceView(dv.depth11.Get(), nullptr, &la.depthSrv))) { Log("lamps in the air: textures -> 0x%08lx", hr); la.ok = false; return; }
        g.device12->CreateRenderTargetView(la.tex12.Get(), nullptr, la.rtvHeap->GetCPUDescriptorHandleForHeapStart()); la.width = dv.width; la.height = dv.height;
    }
    rtp::Light* to = (rtp::Light*)la.uploadAt + la.slot * LampAir::kMax; const UINT64 address = la.upload->GetGPUVirtualAddress() + (UINT64)la.slot * LampAir::kMax * sizeof(rtp::Light); la.slot = (la.slot + 1) % LampAir::kSlots; for (size_t i = 0; i < list.size(); ++i) to[i] = list[i].l;
    const float sigma = (lr.interior ? 0.95e-4f : 0.8e-4f) * la.on; float c[32] = {}; memcpy(c, ray.clipToWorld, 64); const UINT size = (RenderW() & 0xffff) | (RenderH() << 16), count = (UINT)list.size(); memcpy(&c[16], &size, 4); memcpy(&c[17], &count, 4); c[18] = (float)(g_presentIndex % 64); c[19] = ray.depthMin; memcpy(&c[20], cam.posAdjust, 12); c[23] = sigma;
    c[24] = drift ? drift[0] : (float)fmod(NowMs() * 0.004, 43520.0); c[25] = drift ? drift[1] : 0; c[26] = base; c[27] = height > 1 ? height : 3000; c[28] = lr.interior ? 0 : ground; c[29] = reach; c[30] = 2; c[31] = la.rays;
    const D3D12_RECT run = { 0, 0, (LONG)((RenderW() + 3) / 4), (LONG)((RenderH() + 3) / 4) }; TraceAlso& t = g_traceAlso; t.due = lad.due = true; t.pso = la.pso.Get(); t.target = la.tex12.Get(); t.rtv = la.rtvHeap->GetCPUDescriptorHandleForHeapStart(); memcpy(t.c, c, sizeof c); t.extra = address; t.run = run; t.name = "lamps in the air";
    lad.ray = ray; lad.room = lr.interior; memcpy(lad.amb, lr.amb[3], 12); lad.reach = reach; memcpy(la.inv, inv, sizeof inv); la.ms += NowMs() - t0;
    if (++la.frames && g_presentIndex - la.said > 1200) { la.said = g_presentIndex; Log("lamps in the air: %u of %zu lamps (%.1f a frame at their bulbs, %.1f fill lights left out), %s, ground fog adds %.2f, daylight %.3f, %.2f ms a frame on the main thread", count, g_airLamps.size(), (double)g_airMoved / la.frames, (double)g_airLeft / la.frames, lr.interior ? "a room" : "outdoors", c[28], day, la.ms / la.frames); la.ms = 0; la.frames = 0; g_airMoved = g_airLeft = 0; }
}
static void LampAirLay(void* a, void* b)   // after the shafts: averages, spreads and adds it. If no shafts were traced this frame it is traced here
{
    if (!lad.due) return; lad.due = false; const double t0 = NowMs(); const RayViewArgs& ray = lad.ray; const UINT64 frame = g_presentIndex + 1; const float reach = lad.reach; const double* inv = la.inv;
    const game::RendererData* rd = static_cast<const game::RendererData*>(a); const UINT ds = reinterpret_cast<const UINT*>(static_cast<const char*>(b) + game::kDepthStencilTargetIds)[game::DS_MAIN], main = reinterpret_cast<const UINT*>(static_cast<const char*>(b) + game::kRenderTargetIds)[game::RT_MAIN]; const D3D12_RECT run = g_traceAlso.run;
    if (g_traceAlso.due) { TraceAlso t = g_traceAlso; g_traceAlso.due = false; if (!TracePass(rd->depthStencilTargets[ds].texture, ray, t.pso, t.target, t.rtv, t.c, t.name, &run, 32, t.extra)) return; }
    float k[48] = {}; memcpy(k, ray.clipToWorld, 64); if (la.keptAt && frame - la.keptAt == 1) { memcpy(&k[16], la.before, 64); for (int i = 0; i < 3; ++i) k[32 + i] = ray.posAdjust[i] - la.pos[i]; k[35] = 1 / 32.0f; } for (int i = 0; i < 16; ++i) la.before[i] = (float)inv[i]; memcpy(la.pos, ray.posAdjust, 12); la.keptAt = frame;
    k[36] = (float)RenderW(); k[37] = (float)RenderH(); k[38] = ray.depthMin; if (lad.room) { for (int i = 0; i < 3; ++i) k[40 + i] = powf((std::max)(0.0f, lad.amb[i]), 2.2f) * 1.1f; k[43] = 3.0e-5f * la.on; } k[44] = 0.3f; k[45] = reach;
    ID3D11DeviceContext* dc = dv.deferred.Get(); ID3D11Buffer* cb = la.cb.Get(); ID3D11ShaderResourceView* sr[3] = { la.srv.Get(), la.depthSrv.Get(), la.keptFrom[la.now].Get() }, *no[3] = {}; ID3D11RenderTargetView* rt = la.keptTo[la.now ^ 1].Get(); D3D11_VIEWPORT vp = { 0, 0, (float)run.right, (float)run.bottom, 0, 1 }; const float one[4] = { 1, 1, 1, 1 };
    dc->UpdateSubresource(cb, 0, nullptr, k, 0, 0); dc->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); dc->VSSetShader(dv.vs11.Get(), nullptr, 0); dc->PSSetConstantBuffers(0, 1, &cb); dc->OMSetRenderTargets(1, &rt, nullptr); dc->RSSetViewports(1, &vp); dc->PSSetShader(la.keep.Get(), nullptr, 0); dc->PSSetShaderResources(0, 3, sr); dc->Draw(3, 0);
    la.now ^= 1; dc->PSSetShaderResources(0, 3, no); rt = rd->renderTargets[main].rtView; vp.Width = (float)RenderW(); vp.Height = (float)RenderH(); sr[0] = la.keptFrom[la.now].Get(); dc->OMSetRenderTargets(1, &rt, nullptr); dc->OMSetBlendState(la.blend.Get(), one, ~0u); dc->RSSetViewports(1, &vp); dc->PSSetShader(la.lay.Get(), nullptr, 0); dc->PSSetShaderResources(0, 2, sr); dc->Draw(3, 0); dc->PSSetShaderResources(0, 3, no);
    ComPtr<ID3D11CommandList> cl; if (SUCCEEDED(dc->FinishCommandList(FALSE, &cl))) g.context11->ExecuteCommandList(cl.Get(), TRUE);
    la.ms += NowMs() - t0;
}
