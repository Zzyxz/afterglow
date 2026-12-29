// Ray-traced light on glass (F4RHI_GLASS_LIGHT, live; on unless "0"). The game lights glass, its reflection included,
// with ONE colour for the whole outdoors, so a phone booth's dome shines in a black alley. Here a few rays from each
// glass object measure what light arrives there against an open sky (rt_glass.hlsl), and the plugin's hook where the
// game writes that colour (EffectLight, plugin/patches.cpp) corrects it. The answers come back three or so frames late
// and are smoothed; an object not measured yet takes its nearest neighbour's. Outdoors only: rooms have their own light.
namespace glasslight {
enum { kSlots = 256, kRays = 8, kBack = 4 };
struct Slot { const void* geo; float at[3]; float share[3]; UINT seen; UINT known; };   // at: the world
static SRWLOCK lock = SRWLOCK_INIT; static Slot slots[kSlots]; static UINT now = 1, used = 0; static std::atomic<int> active{ 0 };
static ComPtr<ID3D12PipelineState> pso; static ComPtr<ID3D12Resource> in, out, up, back; static char* upAt = nullptr; static const float* backAt = nullptr; static bool made = false, failed = false;
struct Sent { UINT64 fence = 0; const void* geo[kSlots] = {}; }; static Sent sent[kBack];
static UINT asked = 0, skippedFull = 0;

static bool Make(ID3D12Device5* device, ID3D12RootSignature* root)
{
    made = true; D3D12_COMPUTE_PIPELINE_STATE_DESC d = {}; d.pRootSignature = root; d.CS.pShaderBytecode = kRtGlassCs; d.CS.BytecodeLength = sizeof kRtGlassCs;
    if (FAILED(device->CreateComputePipelineState(&d, IID_PPV_ARGS(&pso)))) return false;
    D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT; D3D12_RESOURCE_DESC t = {}; t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; t.Width = kSlots; t.Height = 1; t.DepthOrArraySize = 1; t.MipLevels = 1; t.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; t.SampleDesc.Count = 1;
    if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&in)))) return false;
    t.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS; if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&out)))) return false;
    return SUCCEEDED(Buffer12(kSlots * 16 * kBack, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ, up)) && SUCCEEDED(up->Map(0, nullptr, (void**)&upAt)) &&
           SUCCEEDED(Buffer12(kSlots * 16 * kBack, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST, back)) && SUCCEEDED(back->Map(0, nullptr, (void**)&backAt));
}
static bool Asked()
{
    static UINT64 at = 0; static bool on = true; if (!at || g_presentIndex - at >= 30) { at = g_presentIndex + 1; char e[8]; on = !(f4opt::Env("F4RHI_GLASS_LIGHT", e, sizeof e) && e[0] == '0'); }
    return on;
}
// Once a frame on the ray tracing list, after Passes::Begin. origin: scene space + origin = the world.
static void Run(ID3D12GraphicsCommandList4* list, rtp::Passes& passes, bool outdoors, const float origin[3])
{
    if (!outdoors || failed || !Asked()) { active = 0; return; }
    if (!made && !Make(rt.device.Get(), passes.RootSignature())) { failed = true; active = 0; Log("glass light: could not be set up; glass keeps the game's own light"); return; }
    const UINT64 done = g.fence12->GetCompletedValue(); int free = -1;
    AcquireSRWLockExclusive(&lock);
    for (int b = 0; b < kBack; ++b) {
        Sent& s = sent[b]; if (s.fence > done) continue;
        if (s.fence) { s.fence = 0; const float* v = backAt + b * kSlots * 4;
            for (UINT i = 0; i < used; ++i, v += 4) { Slot& o = slots[i]; if (!o.geo || o.geo != s.geo[i] || v[3] != 1) continue;
                const float k = 1.0f / (float)((std::min)(++o.known, 40u)); for (int c = 0; c < 3; ++c) { const float x = v[c] >= 0 && v[c] < 1.25f ? v[c] : v[c] >= 1.25f ? 1.25f : 0.0f; o.share[c] += (x - o.share[c]) * k; } } }
        free = b;
    }
    ++now;
    if (free >= 0 && (now & 1)) {   // every second frame is enough
        Sent& s = sent[free]; float* p = reinterpret_cast<float*>(upAt + free * kSlots * 16); UINT live = 0;
        for (UINT i = 0; i < kSlots; ++i, p += 4) { const Slot& o = slots[i]; const bool on = i < used && o.geo && now - o.seen < 60; s.geo[i] = on ? o.geo : nullptr; live += on; for (int c = 0; c < 3; ++c) p[c] = on ? o.at[c] - origin[c] : 0; p[3] = on ? 1.0f : 0.0f; }
        asked = live;
        if (live) {
            s.fence = g.fenceValue + 2;   // (as SceneRetire: the list being recorded is through by then)
            const D3D12_RESOURCE_STATES read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
            auto turn = [&](ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) { D3D12_RESOURCE_BARRIER x = {}; x.Transition = { r, 0, a, b }; list->ResourceBarrier(1, &x); };
            D3D12_TEXTURE_COPY_LOCATION tex = {}, buf = {}; buf.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; buf.PlacedFootprint.Offset = (UINT64)free * kSlots * 16; buf.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_FLOAT, kSlots, 1, 1, kSlots * 16 };
            turn(in.Get(), read, D3D12_RESOURCE_STATE_COPY_DEST); tex.pResource = in.Get(); buf.pResource = up.Get(); list->CopyTextureRegion(&tex, 0, 0, 0, &buf, nullptr); turn(in.Get(), D3D12_RESOURCE_STATE_COPY_DEST, read);
            ID3D12Resource* const srv[6] = { nullptr, nullptr, in.Get(), nullptr, nullptr, nullptr }; ID3D12Resource* const uav[3] = { out.Get(), nullptr, nullptr };   // srv[2] = t_a
            passes.Custom(list, pso.Get(), "glass light", kSlots, 1, srv, uav, kRays, 0, false);
            turn(out.Get(), write, D3D12_RESOURCE_STATE_COPY_SOURCE); tex.pResource = out.Get(); buf.pResource = back.Get(); list->CopyTextureRegion(&buf, 0, 0, 0, &tex, nullptr); turn(out.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, write);
        }
    }
    static UINT said = 0; if (said < 12 && (now == 300 || now % 1800 == 0)) { ++said; float lo = 9, hi = 0, sum = 0; UINT n = 0; for (UINT i = 0; i < used; ++i) if (slots[i].known && now - slots[i].seen < 60) { const float l = slots[i].share[1]; lo = (std::min)(lo, l); hi = (std::max)(hi, l); sum += l; ++n; }
        Log("glass light: %u objects measured, %u in view; light against an open sky: least %.2f, mean %.2f, most %.2f; %u times no room", used, asked, n ? lo : 0, n ? sum / n : 0, hi, skippedFull); }
    ReleaseSRWLockExclusive(&lock); active = 1;
}
}
// The hook's call, on whichever thread the game sets the draw up: scales the light it is about to use (rgb) for this
// object. The shader blends that light in by the material's `influence` (0..1): colour x (1 + influence x (light - 1)).
// The whole colour is to change by the share, so the light is solved for (it may come out below zero; the sum does not).
extern "C" void __cdecl F4RHI_GlassLight(const void* geometry, const float* bound, float influence, float* light)
{
    using namespace glasslight; if (!active || !geometry || !(influence > 0.02f) || !(bound[3] > 0 && bound[3] < 600)) return;
    float share[3] = { 1, 1, 1 };
    AcquireSRWLockExclusive(&lock);
    Slot* s = nullptr; UINT oldest = 0; const UINT home = ((UINT)((size_t)geometry >> 4) * 2654435761u) >> 24;   // the usual place first
    if (slots[home].geo == geometry) s = &slots[home]; else for (UINT i = 0; i < used; ++i) { if (slots[i].geo == geometry) { s = &slots[i]; break; } if (slots[i].seen < slots[oldest].seen) oldest = i; }
    auto far2 = [&](const Slot& o) { float d = 0; for (int c = 0; c < 3; ++c) d += (o.at[c] - bound[c]) * (o.at[c] - bound[c]); return d; };
    if (!s || far2(*s) > 128 * 128) {   // new, or another object at the address
        Slot n = { geometry, { bound[0], bound[1], bound[2] }, { 1, 1, 1 }, now, 0 }; float best = 1500 * 1500; for (UINT i = 0; i < used; ++i) if (slots[i].known && far2(slots[i]) < best) { best = far2(slots[i]); memcpy(n.share, slots[i].share, sizeof n.share); }
        if (!s) { if (!slots[home].geo) { s = &slots[home]; if (home >= used) used = home + 1; } else { for (UINT i = 0; i < kSlots && !s; ++i) if (!slots[i].geo) { s = &slots[i]; if (i >= used) used = i + 1; } if (!s && now - slots[oldest].seen > 60) s = &slots[oldest]; } }
        if (s) *s = n; else { ++skippedFull; memcpy(share, n.share, sizeof share); }
    }
    if (s) { s->seen = now; for (int c = 0; c < 3; ++c) s->at[c] = bound[c]; memcpy(share, s->share, sizeof share); }
    ReleaseSRWLockExclusive(&lock);
    for (int c = 0; c < 3; ++c) light[c] = (share[c] * (1 + influence * (light[c] - 1)) - 1 + influence) / influence;
}
