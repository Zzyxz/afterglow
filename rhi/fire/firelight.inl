// Fires as lights (F4RHI_FIRE_LIGHT=<strength>, 1; 0: off, live). Part of f4rhi.cpp, included after smoke\particles.inl.
// The game's fires are cards with a glow painted on; where no lamp was placed beside them (a burning molotov, oil, a wreck, a
// placed fire) the ground next to a wall of flame stays dark. Here each group of flame particles the game drew becomes a lamp of the
// traced lights and of the bounced light: it sits where the flames are, is as strong as they are large, and so flickers and
// moves with them. A fire with a lamp of the game's own beside it is left to that lamp.
//
// The particles are those of the frame before (this runs before the frame's effects are drawn). A fire out of the picture is not drawn, yet
// lights what is in the picture: it is kept as it was last seen. In the picture and no longer drawn, it is out (or behind a
// wall: a large fire that vanishes from one frame to the next is kept for a while, one that shrank first is not).
struct FireLights {
    enum { kMost = 24 };
    struct Fire { float at[3], area, now, tint[3], level; UINT64 seen, lampAt, first; UINT id; bool out; double born, last; float most; };   // born, last: when it was first and last drawn, ms; most: its largest area
    // An explosion: large and only just there. It flashes at once, reaches far, does not wait for the game's lamp to go, and is over when its fire is.
    static bool Blast(const Fire& f) { return f.most > 9000 && f.last - f.born < 2500; }
    std::vector<Fire> fires; UINT64 built = 0, said = 0; UINT nextId = 1; float strength = 1; UINT64 readAt = 0; double last = 0; int shown = 0;
};
static FireLights firel;
static bool FireTexture(const char* texture, float* tint)   // flames by the name of their picture; tint: the light they give, linear
{
    char low[96]; size_t i = 0; for (; texture[i] && i + 1 < sizeof low; ++i) low[i] = (char)tolower((unsigned char)texture[i]); low[i] = 0;
    const char* n = strrchr(low, '\\'); n = n ? n + 1 : low; if (!strstr(n, "fire") && !strstr(n, "flame")) return false; if (strstr(n, "smoke") || strstr(n, "glow")) return false;
    if (tint) { tint[0] = 1.0f; tint[1] = 0.40f; tint[2] = 0.11f; } return true;
}
static bool IsFlame(const PuffSystem& s) { return ((s.alphaFlags >> 5) & 15) == 0 && s.flame; }
static void FireLightsBuild(const float* eyeWorld)
{
    const UINT64 now = g_presentIndex + 1; if (firel.built == now) return; firel.built = now;
    if (!firel.readAt || now - firel.readAt >= 30) { firel.readAt = now; char e[16]; float k = f4opt::Env("F4RHI_FIRE_LIGHT", e, sizeof e) ? (float)atof(e) : 0.0f; firel.strength = k >= 0 && k <= 10 ? k : 0; }
    if (!(firel.strength > 0) || !ptc) { firel.fires.clear(); return; }
    const double t = NowMs(); const float dt = firel.last ? (float)(std::min)(0.1, (t - firel.last) * 0.001) : 0.016f; firel.last = t; const auto Toward = [dt](float secs) { return 1 - expf(-dt / secs); };
    const int side = (int)(g_presentIndex & 1); struct Group { float at[3], area, w; }; static std::vector<Group> groups; groups.clear();
    if (ptc->frame[side] == g_presentIndex) {
        const UINT n = (std::min)(ptc->systems[side].load(), (UINT)Particles::kSystems); static std::vector<const void*> seen; seen.clear();
        for (UINT i = 0; i < n; ++i) {
            const PuffSystem& s = ptc->system[side][i]; if (!s.count || !IsFlame(s) || std::find(seen.begin(), seen.end(), s.geo) != seen.end()) continue; seen.push_back(s.geo);
            for (UINT k = 0; k < s.count; ++k) {   // puffs into groups of one light each
                const Puff& p = ptc->puff[side][s.first + k]; const float lum = 0.3f * p.rgba[0] + 0.59f * p.rgba[1] + 0.11f * p.rgba[2], w = p.radius * p.radius * (std::min)(1.0f, p.rgba[3]) * (std::min)(1.5f, lum); if (!(w > 4) || !(p.radius < 2000)) continue;
                Group* best = nullptr; for (Group& g : groups) { float d2 = 0; for (int c = 0; c < 3; ++c) { const float d = g.at[c] / g.w - p.at[c]; d2 += d * d; } const float reach = 110 + p.radius; if (d2 < reach * reach) { best = &g; break; } }
                if (!best) { if (groups.size() >= 64) continue; groups.push_back({}); best = &groups.back(); }
                for (int c = 0; c < 3; ++c) best->at[c] += p.at[c] * w; best->w += w; best->area += w; } }
    }
    for (Group& g : groups) for (float& v : g.at) v /= g.w;
    for (FireLights::Fire& f : firel.fires) f.now = 0;
    for (const Group& g : groups) {
        FireLights::Fire* best = nullptr; float near2 = 160.0f * 160.0f; for (FireLights::Fire& f : firel.fires) { if (f.seen == now) continue; float d2 = 0; for (int c = 0; c < 3; ++c) d2 += (f.at[c] - g.at[c]) * (f.at[c] - g.at[c]); if (d2 < near2) { near2 = d2; best = &f; } }
        if (!best) { FireLights::Fire f = {}; memcpy(f.at, g.at, 12); f.area = g.area; f.first = now; f.born = t; f.level = g.area > 9000 ? 1.0f : 0.0f; f.id = firel.nextId++; f.tint[0] = 1; f.tint[1] = 0.40f; f.tint[2] = 0.11f; firel.fires.push_back(f); best = &firel.fires.back(); }
        best->seen = now; best->last = t; best->most = (std::max)(best->most, g.area); best->out = false; best->now = g.area; for (int c = 0; c < 3; ++c) best->at[c] += (g.at[c] - best->at[c]) * Toward(0.12f); best->area += (g.area - best->area) * Toward(g.area > best->area ? 0.05f : 0.6f);
    }
    // out of the picture, or out?
    CameraRead cam = {}; CameraPick pick = {}; float c2w[16]; double m44[16], w2c[16]; bool view = ReadCameraCache(&cam, &pick) && ClipToWorld(cam.viewProj, cam.viewDir, c2w, nullptr);
    if (view) { for (int i = 0; i < 16; ++i) m44[i] = c2w[i]; view = Invert4(m44, w2c); }
    for (auto it = firel.fires.begin(); it != firel.fires.end();) {
        FireLights::Fire& f = *it; const UINT64 gone = now - f.seen; float want = 1; float d2 = 0; for (int c = 0; c < 3; ++c) d2 += (f.at[c] - eyeWorld[c]) * (f.at[c] - eyeWorld[c]);
        if (gone > 2) {
            bool inside = false; if (view) { double r[4] = {}; for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) r[y] += w2c[y * 4 + x] * (x < 3 ? f.at[x] - cam.posAdjust[x] : 1.0); inside = r[3] > 1 && fabs(r[0]) < r[3] * 0.9 && fabs(r[1]) < r[3] * 0.9; }
            const bool brief = f.last - f.born < 2500; if (brief && (inside || FireLights::Blast(f))) { f.out = true; f.area = (std::min)(f.area, 600.0f); }   // (not kept as a fire behind a wall would be)
            if (inside && !f.out && gone > 20) f.out = true; if (f.out && !(f.area > 600 && gone < 900)) want = 0; if (!f.out && gone > 60 * 120) want = 0;
        }
        if (d2 > 6000.0f * 6000.0f) want = 0; if (f.lampAt && now - f.lampAt < 300 && !FireLights::Blast(f)) want = 0;
        f.level += (want - f.level) * Toward(want > f.level ? 0.15f : FireLights::Blast(f) ? 0.09f : 0.35f);
        if ((want == 0 && f.level < 0.01f && gone > 2 && !(f.lampAt && now - f.lampAt < 300)) || gone > 60 * 180) { if (FireLights::Blast(f)) { static int said = 0; if (said++ < 40) Log("fire: a blast, area %.0f at most, for %.2f s", f.most, (f.last - f.born) * 0.001); } it = firel.fires.erase(it); } else ++it;
    }
    if (firel.fires.size() > FireLights::kMost) std::nth_element(firel.fires.begin(), firel.fires.begin() + FireLights::kMost, firel.fires.end(), [&](const FireLights::Fire& a, const FireLights::Fire& b) { float x = 0, y = 0; for (int c = 0; c < 3; ++c) { x += (a.at[c] - eyeWorld[c]) * (a.at[c] - eyeWorld[c]); y += (b.at[c] - eyeWorld[c]) * (b.at[c] - eyeWorld[c]); } return x / (a.area + 1) < y / (b.area + 1); });
}
// Behind the n lights of the game in `lights` (relative to posAdjust); returns the new count. keys: as the lamp pass follows its lights.
static UINT FireLightsAppend(rtp::Light* lights, UINT n, UINT room, const float* posAdjust, const float* eyeWorld, std::vector<const void*>* keys)
{
    FireLightsBuild(eyeWorld); const UINT64 now = g_presentIndex + 1; const UINT game = n; int shown = 0;
    for (size_t i = 0; i < firel.fires.size() && i < FireLights::kMost && n < room; ++i) {
        FireLights::Fire& f = firel.fires[i]; const float size = sqrtf(f.area), reach = (std::min)(FireLights::Blast(f) ? 3200.0f : 1700.0f, (std::max)(140.0f, size * 8.5f));
        for (UINT k = 0; k < game; ++k) {   // has it a lamp of the game's?
            const rtp::Light& l = lights[k]; float d2 = 0; for (int c = 0; c < 3; ++c) { const float d = l.pos[c] + posAdjust[c] - f.at[c]; d2 += d * d; } const float near_ = 90 + size * 1.5f;
            if (d2 < near_ * near_ && l.radius > reach * 0.35f && l.color[0] > 0.02f && l.color[0] > l.color[2] * 1.15f) { f.lampAt = now; break; } }
        if (f.level < 0.01f) continue;
        const float flicker = f.now > 0 ? (std::min)(1.35f, (std::max)(0.7f, f.now / (std::max)(f.area, 1.0f))) : 1.0f, k = f.level * firel.strength * flicker * 2.1f;
        rtp::Light l = {}; for (int c = 0; c < 3; ++c) { l.pos[c] = f.at[c] - posAdjust[c]; l.color[c] = f.tint[c] * k; } l.radius = reach; l.atten[1] = l.atten[2] = 1; l.axis[0] = 1;
        l.flags = (UINT)(std::min)(15.0f, (std::max)(1.0f, size * 0.12f)) << 10 | (UINT)rtp::LC_FIXTURE << rtp::LIGHT_CLASS_SHIFT;   // the shadow rays stop short of it: the logs do not shut it in
        lights[n++] = l; ++shown; if (keys) keys->push_back(reinterpret_cast<const void*>((UINT_PTR)0x7f00000000000000ull + f.id));
    }
    if (keys) firel.shown = shown;
    if (now - firel.said >= 1200 && !firel.fires.empty()) { firel.said = now; const FireLights::Fire& f = firel.fires[0]; int lamps = 0; for (const auto& x : firel.fires) lamps += x.lampAt && now - x.lampAt < 300; Log("fire: %zu fires known, %d with a lamp of the game's, %d lights; the first at %.0f %.0f %.0f, area %.0f, level %.2f", firel.fires.size(), lamps, shown, f.at[0], f.at[1], f.at[2], f.area, f.level); }
    return n;
}
