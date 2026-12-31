// The light that reaches the player (F4RHI_PLAYER_LIGHT=1, live). The game works out how brightly he is lit for its enemies'
// eyes: every lamp in reach of his torso, walls or not (only lamps with shadows are looked at), the room's ambient and its
// directional light, all in the colours as they are stored. Here the same lamps, asked with the game's own formula, are
// followed by shadow rays, and rays in all directions find what of the room's light gets to him: ten times a second, on the
// card. Each time the game adds up his light (every half second, plugin/patches.cpp PlayerLamps) it is given the lamps and
// the ambient as measured since (rt_player.h, Judge). Directional light, muzzle flashes and what it takes off stay its own.
// Without a measurement (no ray tracing, just arrived) its own numbers stand. A lamp is looked at only while the game's thread
// holds on to it; the frame's thread knows it by its address and what the picture's own lists have noted of it.
#include "rt_player.h"
static float ReadSunImageScale();
static bool LampsShown(float* stop);   // the lamp pass lights the picture, with shadows; how far before every lamp its rays end
namespace playerlight {
enum { kWide = 32, kHigh = 8, kIn = 64, kRays = 32, kBack = 4 };
static SRWLOCK lock = SRWLOCK_INIT; static Ask asked; static Answer given; static bool waiting = false; static Sample ring[kSamples]; static UINT ringAt = 0; static Share share; struct Tally { UINT asked, unread, bare; double us, most; }; static Tally tally;   // (under the lock: the game's thread asks, the frame's measures)
static ComPtr<ID3D12PipelineState> pso; static ComPtr<ID3D12Resource> in, out, up, back; static char* upAt = nullptr; static const float* backAt = nullptr; static bool made = false, failed = false;
struct Sent { UINT64 fence = 0; Sample s; float share[kLamps]; bool bare[kLamps]; }; static Sent sent[kBack];
static Ask kept; static double keptAt = -1e9; static UINT measured = 0; static bool told = false, release = false;   // (the frame's thread alone)

static bool Make(ID3D12Device5* device, ID3D12RootSignature* root)
{
    made = true; D3D12_COMPUTE_PIPELINE_STATE_DESC d = {}; d.pRootSignature = root; d.CS.pShaderBytecode = kRtPlayerCs; d.CS.BytecodeLength = sizeof kRtPlayerCs;
    if (FAILED(device->CreateComputePipelineState(&d, IID_PPV_ARGS(&pso)))) return false;
    D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_DEFAULT; D3D12_RESOURCE_DESC t = {}; t.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; t.Width = kIn; t.Height = 1; t.DepthOrArraySize = 1; t.MipLevels = 1; t.Format = DXGI_FORMAT_R32G32B32A32_FLOAT; t.SampleDesc.Count = 1;
    if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr, IID_PPV_ARGS(&in)))) return false;
    t.Width = kWide; t.Height = kHigh; t.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS; if (FAILED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &t, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr, IID_PPV_ARGS(&out)))) return false;
    return SUCCEEDED(Buffer12(kIn * 16 * kBack, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ, up)) && SUCCEEDED(up->Map(0, nullptr, (void**)&upAt)) &&
           SUCCEEDED(Buffer12(kWide * kHigh * 16 * kBack, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST, back)) && SUCCEEDED(back->Map(0, nullptr, (void**)&backAt));
}
static bool Asked()
{
    static UINT64 at = 0; static bool on = false; if (!at || g_presentIndex - at >= 30) { at = g_presentIndex + 1; on = EnvIs("F4RHI_PLAYER_LIGHT", "1"); }
    return on;
}
static const char* Player() { return *reinterpret_cast<const char* const*>(reinterpret_cast<const char*>(GetModuleHandleA(nullptr)) + RVA(0x5aa4388)); }
static bool Place(Sample& s, float& feet)
{
    __try {
        const char* p = Player(); if (!p) return false; memcpy(s.pos, p + 0xd0, 12); feet = s.pos[2]; s.cell = *(const void* const*)(p + 0xb8); if (!s.cell) return false; s.interior = *((const unsigned char*)s.cell + 0x40) & 1; s.world = *(const void* const*)((const char*)s.cell + 0xc8); return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static void Forget()   // switched off: nothing measured before counts when it is switched on again
{
    AcquireSRWLockExclusive(&lock); for (Sample& s : ring) s.at = -1e9; share = Share(); waiting = false; ReleaseSRWLockExclusive(&lock);
    for (Sent& s : sent) s.s.at = -1e9; keptAt = -1e9; told = false; release = true;
}
// Switched off: the game is to work the light out again (AIProcess::SetShouldCalculateLight); outdoors it would keep the last value until somebody looks.
static void Release() { __try { const char* p = Player(); p = p ? *(const char* const*)(p + 0x300) : nullptr; char* q = p ? *(char* const*)(p + 8) : nullptr; if (q) q[0x4ac] = 1; } __except (EXCEPTION_EXECUTE_HANDLER) {} }
static void Let(char* light) { if (!InterlockedDecrement(reinterpret_cast<volatile LONG*>(light + 8))) (*reinterpret_cast<void(__fastcall***)(void*)>(light))[1](light); }   // NiRefObject: the count, DeleteThis
static bool Weigh(float(__fastcall* value)(const void*, const float*, const void*), char* light, const float* at, const void* without, Lamp& l)
{
    const char* ni = *(const char* const*)(light + 0xb8); if (!ni) return false;
    const float was = *(float*)(light + 0x14); l.light = light; l.value = value(light, at, without); *(float*)(light + 0x14) = was;   // (it notes the result in the light)
    memcpy(l.at, ni + 0xa0, 12); return l.value > 0.001f && l.value < 1000;
}
// What the game's own formula gives for each lamp at `at`, on the game's thread, right after it added them up itself. As there
// (ShadowSceneNode::GetLuminanceAtPoint), each is held while it is looked at.
static bool Read(Ask& a, const char* node, const void* without, const char* seen)
{
    __try {
        char* exe = reinterpret_cast<char*>(GetModuleHandleA(nullptr)); const auto value = reinterpret_cast<float(__fastcall*)(const void*, const float*, const void*)>(exe + RVA(0x285be50));   // BSLight::GetLuminanceAtPoint
        if (*(const volatile UINT*)(node + 0x1d0 + 4)) return false;
        a.off = (float)*(const int*)(exe + (a.interior ? RVA(0x3719710) : RVA(0x3719728)));   // iLightLevelInteriorMod, iLightLevelExteriorMod
        const UINT words = seen ? *(const UINT*)(seen + 16) : 0; const UINT* const bits = words > 1 ? *(const UINT* const*)(seen + 8) : (const UINT*)(seen + 8);
        for (int list = 0; list < 2; ++list) {
            const char* const* data = *(const char* const* const*)(node + (list ? 0x170 : 0x158)); const UINT count = *(const UINT*)(node + (list ? 0x170 : 0x158) + 0x10); if (!data || count > 8192) continue;
            for (UINT i = 0; i < count; ++i) {
                char* light = const_cast<char*>(data[i]); if (!light) continue; Lamp l = {};
                bool counts = false; InterlockedIncrement(reinterpret_cast<volatile LONG*>(light + 8)); __try { counts = Weigh(value, light, a.at, without, l); } __finally { Let(light); } if (!counts) continue;
                l.shadow = list == 1; l.counted = !l.shadow || !seen || (i >> 5 < words && (bits[i >> 5] >> (i & 31) & 1));
                UINT to = a.count; if (to == kLamps) { ++a.more; if (a.lamp[to - 1].value >= l.value) continue; --to; } else ++a.count;   // (the weakest stay as the game counts them)
                for (; to && a.lamp[to - 1].value < l.value; --to) a.lamp[to] = a.lamp[to - 1];
                a.lamp[to] = l;
            }
        }
        return *(const volatile UINT*)(node + 0x1d0 + 4) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static float Stored() { __try { const char* p = Player(); p = p ? *(const char* const*)(p + 0x300) : nullptr; p = p ? *(const char* const*)(p + 0x10) : nullptr; return p ? *(const float*)(p + 0x490) : -1; } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; } }
static float Level(const Ask& a, float lamps, float room, bool direct)
{
    const float v = (lamps + room + (direct ? a.direct : 0)) * 100 - (a.interior ? (std::min)(room * 100, a.off) : a.off); return v > 0 ? v : 0;
}
static void Tell(const Ask& a, const Answer& r, const Sample& last)
{
    const float stored = Stored(), with = Level(a, r.lamps, r.room, true), dark = Level(a, r.lamps, r.room, false); const bool direct = a.interior || fabsf(stored - with) <= fabsf(stored - dark);
    const float game = Level(a, a.lamps, a.room, direct), ours = direct ? with : dark;
    static float was[2] = { -99, -99 }; static double at = -1e9; static UINT lines = 0; const double now = NowMs();
    if (lines >= 40 || (fabsf(game - was[0]) < 3 && fabsf(ours - was[1]) < 3 && now - at < 5000)) return;
    ++lines; was[0] = game; was[1] = ours; at = now;
    Log("player light %u: the game %.1f (lamps %.1f, room %.1f), given %.1f (lamps %.1f, room %.1f; %u measurements, the newest %.0f ms old); directional %.1f%s; the game keeps %.1f; the last alone: room without the further bounces %.1f, ambient in the open %.1f; %s, %.0f %.0f %.0f, torso %.0f above the feet",
        a.number, game, a.lamps * 100, a.room * 100, ours, r.lamps * 100, r.room * 100, r.used, r.newest, a.direct * 100, direct ? "" : " not counted", stored, RoomLight(a.room, last.once, last.open) * 100, powf((std::max)(last.open, 0.0f), 1 / 2.2f) * 100,
        a.interior ? "indoors" : "outdoors", a.at[0], a.at[1], a.at[2], a.at[2] - a.feet);
    static const char* const names[4] = { "?", "fixture", "effect", "fill" }; char text[900]; int n = 0; text[0] = 0;
    for (UINT i = 0; i < a.count && i < 8; ++i) { const Lamp& l = a.lamp[i]; float d = 0; for (int k = 0; k < 3; ++k) d += (l.at[k] - a.at[k]) * (l.at[k] - a.at[k]);
        const Through* t = nullptr; for (UINT q = 0; q < last.count && !t; ++q) if (last.lamp[q].light == l.light) t = &last.lamp[q];
        n += snprintf(text + n, sizeof text - n, "%s%.1f x %.2f %s%s, stop %u, %.0f away", i ? "; " : "", l.value * 100, t ? t->through : -1.0f, names[l.cls & 3], !l.shadow ? "" : l.counted ? ", shadowed, the game sees it" : ", shadowed, the game does not see it", l.skip * 4u, sqrtf(d)); if (n >= (int)sizeof text - 120) break; }
    if (a.count) Log("player light %u, lamps: %u, %u more: %s", a.number, a.count, a.more, text);
}
static void Take(Sent& s, const float* v)   // a measurement has come back
{
    static const float body[3] = { 0.25f, 0.5f, 0.25f }; Sample& m = s.s; m.once = m.light = m.open = 0;
    for (int p = 0; p < 3; ++p) for (int r = 0; r < kRays; ++r) { const float* t = v + (p * kRays + r) * 4; const float w = body[p] / kRays, free = t[3] < 0 ? t[2] : 0; m.once += w * (free + t[0]); m.light += w * (free + t[1]); m.open += w * t[2]; }
    const float* t = v + 3 * kRays * 4; for (UINT i = 0; i < m.count; ++i) { float x = 0; for (int p = 0; p < 3; ++p, t += 4) x += body[p] * t[0]; m.lamp[i].through = (s.bare[i] ? 1 : x) * s.share[i]; if (!std::isfinite(x)) m.lampsToo = false; }
    if (!std::isfinite(m.light) || !std::isfinite(m.open)) m.roomToo = false;
    ++measured; if (!told && m.at > 0) { told = true; Log("player light: the game gets the light that reaches the player%s", !m.lampsToo ? " (the room's alone: no lamp shadows)" : !m.roomToo ? " (the lamps' alone: no indirect light)" : ""); }
    AcquireSRWLockExclusive(&lock); ring[ringAt++ % kSamples] = m; ReleaseSRWLockExclusive(&lock);
}
// Once a frame on the ray tracing list, after Passes::Begin. origin: scene space + origin = the world. The picture has to show
// what is measured: the ambient counts where the indirect light is traced this frame (roomToo), the lamps where their shadows are.
static void Run(ID3D12GraphicsCommandList4* list, rtp::Passes& passes, const float origin[3], bool roomToo)
{
    static bool was = false; const bool on = !failed && Asked();
    if (on != was) { was = on; if (!on) { Log("player light: off, the game's own"); Forget(); } else release = false; }
    if (release && OnMainThread()) { release = false; Release(); }
    if (!on) { g_lightProbe = false; return; }
    if (!made && !Make(rt.device.Get(), passes.RootSignature())) { failed = true; g_lightProbe = false; Log("player light: could not be set up"); return; }
    float stop = 16; const double now = NowMs(); const bool lampsToo = LampsShown(&stop);
    if (!g_lightProbe) { float feet; Sample s; if (Place(s, feet)) { memcpy(g_lightProbeAt, s.pos, 12); g_lightProbeAt[2] += 90; g_lightProbe = true; } return; }   // (his own body is told apart from the next frame's scene on)
    const UINT64 done = g.fence12->GetCompletedValue(); if (done == UINT64_MAX) return;
    int free = -1; for (int b = 0; b < kBack; ++b) { Sent& s = sent[b]; if (s.fence > done) continue; if (s.fence) { s.fence = 0; Take(s, backAt + b * kWide * kHigh * 4); } free = b; }
    Answer r; bool any; Tally sums; static Sample last; AcquireSRWLockExclusive(&lock); sums = tally; any = waiting; if (any) { kept = asked; r = given; waiting = false; } if (ringAt) last = ring[(ringAt - 1) % kSamples]; ReleaseSRWLockExclusive(&lock);
    if (any) {
        keptAt = now; for (UINT i = 0; i < kept.count; ++i) { Lamp& l = kept.lamp[i]; l.cls = LightClassKnown(l.light, &l.skip, &l.radius); }
        Tell(kept, r, last); if (sums.asked == 20 || sums.asked % 480 == 0) Log("player light: asked %u times (%u times before there was a measurement, %u times without its lamps), measured %u times; a question takes the game's thread %.1f us, at most %.1f", sums.asked, sums.bare, sums.unread, measured, sums.us / (std::max)(sums.asked, 1u), sums.most);
    }
    static double next = 0; if (free < 0 || now < next || (!lampsToo && !roomToo)) return;
    Sent& s = sent[free]; float feet = 0; if (!Place(s.s, feet)) return;
    next = now + 100; const float tall = keptAt > 0 ? (std::min)((std::max)(kept.at[2] - kept.feet, 20.0f), 250.0f) : 90.0f, heights[3] = { feet + 0.25f * tall, feet + tall, feet + 1.35f * tall };
    s.s.pos[2] = feet + tall; s.s.at = now; s.s.count = 0; s.s.lampsToo = lampsToo; s.s.roomToo = roomToo; memcpy(g_lightProbeAt, s.s.pos, 12);
    if (lampsToo && now - keptAt < 5000 && SamplePlace(s.s, kept)) s.s.count = kept.count;
    float* p = reinterpret_cast<float*>(upAt + free * kIn * 16); memset(p, 0, kIn * 16);
    for (int i = 0; i < 3; ++i) { p[i * 4] = s.s.pos[0] - origin[0]; p[i * 4 + 1] = s.s.pos[1] - origin[1]; p[i * 4 + 2] = heights[i] - origin[2]; p[i * 4 + 3] = stop; }
    for (UINT i = 0; i < s.s.count; ++i) {
        const Lamp& l = kept.lamp[i]; const Way w = LampWay(l.cls == rtp::LC_FILL, l.skip, l.radius, lcls.fill, lcls.fillScale, lcls.fillNear, lcls.fillSize); float* q = p + (3 + i) * 4; for (int k = 0; k < 3; ++k) q[k] = l.at[k] - origin[k]; q[3] = w.stop;
        s.s.lamp[i] = { l.light, { l.at[0], l.at[1], l.at[2] }, 0 }; s.share[i] = w.share; s.bare[i] = w.bare; }
    s.fence = g.fenceValue + 2;   // (as SceneRetire: the list being recorded is through by then)
    const D3D12_RESOURCE_STATES read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    auto turn = [&](ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) { D3D12_RESOURCE_BARRIER x = {}; x.Transition = { r, 0, a, b }; list->ResourceBarrier(1, &x); };
    D3D12_TEXTURE_COPY_LOCATION tex = {}, buf = {}; buf.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    buf.PlacedFootprint.Offset = (UINT64)free * kIn * 16; buf.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_FLOAT, kIn, 1, 1, kIn * 16 };
    turn(in.Get(), read, D3D12_RESOURCE_STATE_COPY_DEST); tex.pResource = in.Get(); buf.pResource = up.Get(); list->CopyTextureRegion(&tex, 0, 0, 0, &buf, nullptr); turn(in.Get(), D3D12_RESOURCE_STATE_COPY_DEST, read);
    ID3D12Resource* const srv[6] = { nullptr, nullptr, in.Get(), nullptr, nullptr, nullptr }; ID3D12Resource* const uav[3] = { out.Get(), nullptr, nullptr };   // srv[2] = t_a
    passes.Custom(list, pso.Get(), "player light", kWide, kHigh, srv, uav, kRays, s.s.count, false);
    buf.PlacedFootprint.Offset = (UINT64)free * kWide * kHigh * 16; buf.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_FLOAT, kWide, kHigh, 1, kWide * 16 };
    turn(out.Get(), write, D3D12_RESOURCE_STATE_COPY_SOURCE); tex.pResource = out.Get(); buf.pResource = back.Get(); list->CopyTextureRegion(&buf, 0, 0, 0, &tex, nullptr); turn(out.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, write);
}
}
// The hook's call (PlayerLamps, plugin/patches.cpp), on the game's thread: the game has just added up the lamps at the player's
// torso. lamps, room: its two numbers, replaced here.
extern "C" void __cdecl F4RHI_PlayerLight(const char* node, const float* at, const void* without, const char* seen, float* lamps, float* room, float direct)
{
    using namespace playerlight; if (!g_lightProbe || !node) return;
    LARGE_INTEGER from, to, second; QueryPerformanceFrequency(&second); QueryPerformanceCounter(&from); const double now = NowMs();
    Sample here; float feet = 0; if (!Place(here, feet)) return;
    Ask a; memset(&a, 0, sizeof a); a.cell = here.cell; a.world = here.world; a.interior = here.interior; a.feet = feet; memcpy(a.at, at, 12); a.lamps = *lamps; a.room = *room; a.direct = direct * ReadSunImageScale();
    const bool read = Read(a, node, without, seen); Answer r;
    AcquireSRWLockExclusive(&lock);
    if (read) { a.number = ++tally.asked; r = Judge(a, ring, kSamples, now); share = Remember(a, r, now); if (!r.used) ++tally.bare; asked = a; given = r; waiting = true; }
    else { ++tally.unread; r = Again(a, share, now); }   // (the lights are being changed: as a moment ago, if that was here)
    QueryPerformanceCounter(&to); const double us = (double)(to.QuadPart - from.QuadPart) * 1e6 / (double)second.QuadPart; tally.us += us; tally.most = (std::max)(tally.most, us);
    ReleaseSRWLockExclusive(&lock);
    *lamps = r.lamps; *room = r.room;
}
