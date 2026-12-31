// The light that reaches the player (rhi\rt\rt_player.hlsl), in the two rooms of bounce_test.inl (the door between them
// shut) and in the furnace. RT_PLAYER_ONLY: these checks alone. Included by bounce_test.inl.
#include "rt_player_cs.h"
#include "../rt_player.h"
static ComPtr<ID3D12PipelineState> psoPlayer; static ComPtr<ID3D12Resource> playerIn, playerOut, playerUp; static UINT playerLamps = 0;
static void PlayerInit()
{
    D3D12_COMPUTE_PIPELINE_STATE_DESC d = {}; d.pRootSignature = passes.RootSignature(); d.CS.pShaderBytecode = kRtPlayerCs; d.CS.BytecodeLength = sizeof kRtPlayerCs; Check(dev->CreateComputePipelineState(&d, IID_PPV_ARGS(&psoPlayer)), "player light pipeline");
    playerIn = Texture(64, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_FLAG_NONE, kRead); playerOut = Texture(32, 8, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, kRead);
    playerUp = Buffer(1024, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
}
static void PlayerPass()
{
    Transition(playerIn.Get(), kRead, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION dst = {}, src = {}; dst.pResource = playerIn.Get(); src.pResource = playerUp.Get(); src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; src.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_FLOAT, 64, 1, 1, 1024 };
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr); Transition(playerIn.Get(), D3D12_RESOURCE_STATE_COPY_DEST, kRead);
    ID3D12Resource* in[6] = { nullptr, nullptr, playerIn.Get() }; ID3D12Resource* out[3] = { playerOut.Get() };
    Transition(playerOut.Get(), kRead, kWrite); passes.Custom(list.Get(), psoPlayer.Get(), "player light", 32, 8, in, out, 32, playerLamps, false); Transition(playerOut.Get(), kWrite, kRead);
}
struct PlayerSum { double one = 0, full = 0, open = 0, gone = 0, through = 0; };
static PlayerSum PlayerAdd(const Img& m)
{
    PlayerSum s; for (int k = 0; k < 96; ++k) { const float* t = m.at(k % 32, k / 32); s.one += t[0] / 96; s.full += t[1] / 96; s.open += t[2] / 96; s.gone += t[3] < 0 ? 1.0 / 96 : 0; }
    for (UINT k = 96; k < 96 + playerLamps * 3; ++k) s.through += m.at(k % 32, k / 32)[0] / (playerLamps * 3.0); return s;
}
static Img PlayerAt(const Camera& cam, const Opt& o, V3 at, const std::vector<V3>& lamps, float stop = 0)
{
    float* p = nullptr; Check(playerUp->Map(0, nullptr, reinterpret_cast<void**>(&p)), "map player light"); memset(p, 0, 1024); playerLamps = (UINT)lamps.size();
    for (int i = 0; i < 3; ++i) { p[i * 4] = at.x; p[i * 4 + 1] = at.y; p[i * 4 + 2] = at.z * (i == 0 ? 0.25f : i == 1 ? 1.0f : 1.35f); p[i * 4 + 3] = 16; }
    for (size_t i = 0; i < lamps.size(); ++i) { p[(3 + i) * 4] = lamps[i].x; p[(3 + i) * 4 + 1] = lamps[i].y; p[(3 + i) * 4 + 2] = lamps[i].z; p[(3 + i) * 4 + 3] = stop; }
    playerUp->Unmap(0, nullptr); playerRun = true; RFrame(cam, cam, o, false); playerRun = false; return ReadBack(playerOut.Get());
}
static void JudgeTests()   // rt_player.h: from the measurements to the two numbers the game gets
{
    using namespace playerlight; static Ask a; a = Ask(); a.lamps = 0.6f; a.room = 0.2f; a.count = 3; int one, two, three, cell, other; a.cell = &cell; a.interior = true;   // (0.05 of its lamps is in nobody's list)
    a.lamp[0] = { &one, { 0, 0, 0 }, 0.4f, 0, false, true }; a.lamp[1] = { &two, { 100, 0, 0 }, 0.15f, 0, true, true }; a.lamp[2] = { &three, { 200, 0, 0 }, 0.3f, 0, true, false };
    static Sample s[kSamples]; for (Sample& x : s) x = Sample(); const double now = 10000;
    Answer r = Judge(a, s, kSamples, now); Expect(r.used == 0 && r.lamps == a.lamps && r.room == a.room, "no measurement yet: the game's own numbers (%.3f, %.3f)", r.lamps, r.room);
    auto put = [&](Sample& x, double at, float v0, float v2, float light) { x = Sample(); x.at = at; x.cell = &cell; x.interior = x.lampsToo = x.roomToo = true; x.open = 0.5f; x.light = light; x.count = 2; x.lamp[0] = { &one, { 0, 0, 0 }, v0 }; x.lamp[1] = { &three, { 200, 0, 0 }, v2 }; };
    put(s[0], now - 100, 0, 1, 0.5f); r = Judge(a, s, kSamples, now);
    Expect(r.used == 1 && std::fabs(r.lamps - (0.05f + 0.15f + 0.3f)) < 1e-6 && std::fabs(r.room - 0.2f) < 1e-6, "a hidden lamp counts nothing, one the game missed counts, one not measured yet counts as the game has it (%.3f); an open place keeps the ambient (%.3f)", r.lamps, r.room);
    put(s[1], now - 200, 1, 1, 0); r = Judge(a, s, kSamples, now);
    Expect(r.used == 2 && std::fabs(r.lamps - (0.05f + 0.2f + 0.15f + 0.3f)) < 1e-6 && std::fabs(r.room - RoomLight(0.2f, 0.25f, 0.5f)) < 1e-6 && r.room > 0.1f && r.room < 0.18f, "the measurements of the last half second are averaged (%.3f, %.3f)", r.lamps, r.room);
    s[0] = Sample(); put(s[1], now - 1200, 0, 0, 0); r = Judge(a, s, kSamples, now); const bool held = r.used == 1 && std::fabs(r.lamps - 0.2f) < 1e-6 && r.room == 0; put(s[1], now - 1600, 0, 0, 0); r = Judge(a, s, kSamples, now);
    Expect(held && r.used == 0, "without a newer one the last is kept for a second and a half");
    put(s[1], now - 100, 0, 0, 0); s[1].cell = &other; r = Judge(a, s, kSamples, now); const bool room = r.used == 0; put(s[1], now - 100, 0, 0, 0); s[1].pos[0] = 500; r = Judge(a, s, kSamples, now); const bool far_ = r.used == 0;
    put(s[1], now - 100, 0, 0, 0); s[1].lamp[0].at[1] = 90; r = Judge(a, s, kSamples, now); Expect(room && far_ && std::fabs(r.lamps - (0.05f + 0.4f + 0.15f)) < 1e-6, "one from another room or from far away is not used, nor for another lamp at the same address (%.3f)", r.lamps);
    put(s[1], now - 100, 0, 0, 0.5f); s[1].roomToo = false; r = Judge(a, s, kSamples, now); const bool ambient = r.room == a.room && r.lamps < 0.21f; put(s[1], now - 100, 0, 0, 0.0f); s[1].lampsToo = false; r = Judge(a, s, kSamples, now);
    Expect(ambient && r.lamps == a.lamps && r.room == 0, "without lamp shadows the lamps stay the game's, without indirect light the ambient does");
    a.lamps = 2; put(s[1], now - 100, 0, 1, 0); r = Judge(a, s, kSamples, now); Expect(std::fabs(r.lamps - (2 - 0.4f + 0.3f)) < 1e-6, "what the game adds up beyond the lamps looked at stays (%.3f)", r.lamps); a.lamps = 0.6f;
    int here, there; a.interior = false; a.world = &here; put(s[1], now - 100, 0, 0, 0); s[1].interior = false; s[1].cell = &other; s[1].world = &here; r = Judge(a, s, kSamples, now); const bool next = r.used == 1; s[1].world = &there; r = Judge(a, s, kSamples, now);
    Expect(next && r.used == 0, "outdoors the next cell counts, another world does not"); a.interior = true;
    // a question that finds the lights being changed
    put(s[1], now - 300, 0, 0, 0); r = Judge(a, s, kSamples, now); const Share kept = Remember(a, r, now); const Answer soon = Again(a, kept, now + 1100), late = Again(a, kept, now + 1300); const void* const cell_ = a.cell; a.cell = &other; const Answer away = Again(a, kept, now + 100); a.cell = cell_;
    Expect(soon.room == 0 && std::fabs(soon.lamps - 0.2f) < 1e-6 && late.lamps == a.lamps && late.room == a.room && away.lamps == a.lamps && away.room == a.room, "when the lights are being changed the last answer holds (%.3f), but not for longer than its measurement and not in another room (%.3f, %.3f)", soon.lamps, late.lamps, away.lamps);
    // the room's light in the game's measure
    float jump = 0, was = -1, off = 0, exact = 0; for (int i = 0; i <= 3000; ++i) { const float amb = i * 1e-4f, open = std::pow(amb, 2.2f), v = RoomLight(amb, 0.04f, open); if (was >= 0) jump = std::max(jump, std::fabs(v - was)); was = v; off = std::max(off, std::fabs(v - std::pow(0.04f, 1 / 2.2f))); exact = std::max(exact, std::fabs(RoomLight(amb * 0.8f, open, open) - amb * 0.8f)); }
    Expect(jump < 1e-4f && off < 1e-3f && exact < 1e-6f, "the same light on the walls is the same number whatever the ambient (off by %.5f, largest step %.5f), and an open place keeps its ambient (%.7f)", off, jump, exact);
    bool same = true; const float radii[3] = { 60, 300, 2000 };   // what a fill mode does to the picture's lamp is done to his
    for (int mode = 0; mode <= 4; ++mode) for (float radius : radii) for (unsigned skip : { 0u, 5u, 40u }) for (int fill = 0; fill < 2; ++fill) {
        rtp::Light l = {}; l.radius = radius; l.color[0] = 1; l.flags = skip << 10; const unsigned char cls = fill ? rtp::LC_FILL : rtp::LC_FIXTURE; const unsigned n = rtp::ApplyLightFill(&l, (int*)nullptr, &cls, 1, mode, 0.25f); const Way w = LampWay(fill != 0, skip, radius, mode, 0.25f, -1, 32);
        const float stop = (float)((l.flags >> 10) & 63) * 4; same = same && (n ? std::fabs(w.share - std::pow(l.color[0], 1 / 2.2f)) < 1e-6 && w.bare == ((l.flags & rtp::LIGHT_NOSHADOW) != 0) && w.stop == (fill && mode == 4 ? -(stop + 32) : stop) : w.share == 0); }
    Expect(same, "a fill counts as the picture shows it, in each of the five modes");
}
static void PlayerTests()
{
    printf("\n==== the light that reaches the player ====\n"); PlayerInit(); BMode(B_OFF);
    {   // every surface gives off 0.2 and nothing else shines: each ray brings exactly that, and none gets out
        std::vector<rtp::Instance> saved(objects.size()); memcpy(saved.data(), instAt, saved.size() * sizeof(rtp::Instance));
        for (size_t i = 0; i < objects.size(); ++i) { rtp::Instance x = saved[i]; x.tex = ~0u; x.glow = 0; x.albedo[0] = x.albedo[1] = x.albedo[2] = 0.8f; x.emissive[0] = x.emissive[1] = x.emissive[2] = 0.2f; memcpy(&instAt[i], &x, sizeof x); }
        objects[iBPlug].on = true; Opt o; o.scene = 4; o.lights = 0; o.flags = 0; o.furnace = true; const PlayerSum s = PlayerAdd(PlayerAt(CameraInA(), o, { kBx - 300, 60, 80 }, {}));
        memcpy(instAt, saved.data(), saved.size() * sizeof(rtp::Instance));
        Expect(std::fabs(s.one - 0.2) < 0.002 && s.gone == 0 && s.full >= s.one, "the furnace: the light of the surfaces themselves comes back as %.4f (0.2), with the further bounces %.3f; %.0f %% of the rays got out (0)", s.one, s.full, s.gone * 100);
    }
    const rtp::Light lamp = TwoRoomLamp(); SetLights({ lamp }, { kBx, 0, 150 }); const std::vector<V3> lamps = { { lamp.pos[0], lamp.pos[1], lamp.pos[2] } };
    Opt o; o.scene = 4; o.flags = rtp::FLAG_FEEDBACK; o.lights = 1; objects[iBPlug].on = true; const V3 lit = { kBx - 420, 40, 80 }, dark = { kBx + 400, 120, 80 };
    const PlayerSum a = PlayerAdd(PlayerAt(CameraInA(), o, lit, lamps)), b = PlayerAdd(PlayerAt(CameraInA(), o, dark, lamps));
    Expect(a.through == 1 && b.through == 0, "the lamp is seen from its own room (%.2f) and not through the wall (%.2f)", a.through, b.through);
    Expect(a.one > 0.01 && b.one < 1e-6 && a.gone == 0 && b.gone == 0, "its light comes back from the walls of its own room (%.4f) and does not reach the other (%.6f); no ray gets out of either (%.0f %%, %.0f %%)", a.one, b.one, a.gone * 100, b.gone * 100);
    const UINT at = frameIndex; const Img m = PlayerAt(CameraInA(), o, lit, lamps); frameIndex = at; const Img n = PlayerAt(CameraInB(), o, lit, lamps); double most = 0; for (int y = 0; y < 8; ++y) for (int x = 0; x < 32; ++x) for (int k = 0; k < 4; ++k) most = std::max(most, (double)std::fabs(m.at(x, y)[k] - n.at(x, y)[k]));
    Expect(most == 0, "where the camera looks makes no difference: %.6f at most", most);
    objects[iBBody].on = true; const PlayerSum c = PlayerAdd(PlayerAt(CameraInA(), o, lit, lamps)); objects[iBBody].mask = rtp::MASK_OPAQUE; const PlayerSum e = PlayerAdd(PlayerAt(CameraInA(), o, lit, lamps)); objects[iBBody].mask = rtp::MASK_PLAYER; objects[iBBody].on = false;
    Expect(c.through == 1 && c.one > 0.01 && e.through == 0, "his own body does not stand in the way (%.2f, %.4f; as an ordinary thing it would: %.2f, %.4f)", c.through, c.one, e.through, e.one);
    {   // a lamp inside a box, 25 units behind its side: a bulb in its shade
        objects[iBBody].on = true; objects[iBBody].mask = rtp::MASK_OPAQUE; const V3 from = { kBx - 420, -150, 80 }; const std::vector<V3> bulb = { { kBx - 420, 50, 60 } };
        const double bare = PlayerAdd(PlayerAt(CameraInA(), o, from, bulb)).through, shade = PlayerAdd(PlayerAt(CameraInA(), o, from, bulb, 40)).through, soft = PlayerAdd(PlayerAt(CameraInA(), o, from, bulb, -40)).through;
        objects[iBBody].mask = rtp::MASK_PLAYER; objects[iBBody].on = false;
        Expect(bare == 0 && shade == 1 && soft == 1, "a bulb in its shade: hidden by it (%.2f), lit with the stop the lamp shadows use (%.2f, a soft fill %.2f)", bare, shade, soft);
    }
    {   // the cache's light: with the look control the picture has, also where the cache holds one bounce
        const rtp::CacheSettings keep = cache.settings; BMode(B_ALWAYS); cache.settings.addToAmbient = true; cache.settings.jitter = 0; cache.Reset(); Opt q = o; q.flags = 0; double full[4]; for (int i = 0; i < 60; ++i) PlayerAt(CameraInA(), q, lit, lamps);
        const UINT when = frameIndex; const struct { float scale; bool every; } way[4] = { { 0, true }, { 1, true }, { 2, true }, { 2, false } }; for (int i = 0; i < 4; ++i) { cache.settings.scale = way[i].scale; cache.settings.everyBounce = way[i].every; frameIndex = when; full[i] = PlayerAdd(PlayerAt(CameraInA(), q, lit, lamps)).full; }
        BMode(B_OFF); cache.settings = keep; const double one = full[1] - full[0], two = full[2] - full[0], single = full[3] - full[0];
        Expect(one > 0.01 && std::fabs(two / one - 2) < 0.1 && std::fabs(single / one - 2) < 0.1, "the cache's light counts as bright as the picture shows it: %.4f, at twice the brightness %.4f, holding one bounce %.4f", one, two, single);
    }
    double sum = 0, sq = 0; const int runs = 40; for (int i = 0; i < runs; ++i) { const double v = std::pow(PlayerAdd(PlayerAt(CameraInA(), o, lit, lamps)).one, 1 / 2.2) * 100; sum += v; sq += v * v; }
    printf("            the light of the walls alone, in the game's measure: %.1f, one measurement is off by %.1f\n", sum / runs, std::sqrt(std::max(sq / runs - sum / runs * sum / runs, 0.0)));
    const std::vector<V3> many(20, lamps[0]); double least = 1e9; for (int i = 0; i < 40; ++i) { passMs.clear(); passOrder.clear(); timedFrames = 0; timing = true; PlayerAt(CameraInA(), o, lit, many); timing = false; if (passMs.count("player light")) least = std::min(least, passMs["player light"]); }
    printf("            GPU time with 96 rays around him and 20 lamps x 3 points x 2: %.3f ms\n", least);
    objects[iBPlug].on = false;
    JudgeTests();
}
