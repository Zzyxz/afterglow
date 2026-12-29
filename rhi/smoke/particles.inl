// Particles as the game draws them, seen from the DLL (the first part of volumetric smoke, F4RHI_SMOKE). Part of f4rhi.cpp.
//
// Every particle system passes through BSGraphics::Utility::PackDynamicParticleData (0x141d24ad0: count, NiParticles*, where the
// 64 bytes a particle go), called from one place, the draw of a pass (0x14287eeb8 in DrawPass 0x14287ede0). The executable is
// not built here, so that one call is pointed at ParticlesPacked below, through a jump placed within its reach. The game's own
// function runs first, unchanged. What is read (src\f4global\f4g_141d24ad0.cpp):
//   NiParticles      world transform +0x70 (rotation, 3 rows of 4; translation +0xa0, scale +0xac), alpha property +0x130,
//                    shader property +0x138, data +0x160
//   NiParticlesData  positions +0x38, colours +0x40, radii +0x48, sizes +0x50 (radius of a card: size x radius x scale)
// A puff is kept with its place in the world, so the volume can be filled where the smoke is. It is called on whichever thread
// records the draw: slots are taken with an atomic counter.
struct Puff { float at[3], radius, rgba[4]; };
struct PuffSystem { const void* geo; UINT first, count; unsigned short alphaFlags; bool taken, flame; char texture[96], palette[96]; };   // taken: drawn as a volume (volume.inl), its cards left out
struct Particles {
    enum { kPuffs = 32768, kSystems = 1024 };
    Puff puff[2][kPuffs]; PuffSystem system[2][kSystems]; std::atomic<UINT> puffs[2] = {}, systems[2] = {}; UINT64 frame[2] = {}; std::mutex turn;
    bool hooked = false; long long calls = 0;
};
static Particles* ptc = nullptr;
// Between this and volume.inl. The light is noted where the indirect light reads it (f4rhi.cpp).
static std::atomic<int> g_smokeMode{ 0 }; static std::atomic<UINT64> g_smokeDrawnAt{ 0 }; static std::atomic<float> g_smokeEye[3];
typedef void (*PackParticles_t)(unsigned count, char* geo, void* dest);
static PackParticles_t g_packParticles = nullptr;
static bool FireTexture(const char* texture, float* tint);   // fire/firelight.inl
static std::atomic<ID3D11RenderTargetView*> g_fireHeat{ nullptr };   // fire/flames.inl: where the flames are drawn instead, while it colours them
static std::atomic<long> g_fireDraws{ 0 };

// The puffs of the frame being recorded; the side of the frame before is kept until the next but one starts.
static int ParticlesSide()
{
    const UINT64 f = g_presentIndex + 1; const int side = (int)(f & 1);
    if (ptc->frame[side] != f) { std::lock_guard<std::mutex> hold(ptc->turn); if (ptc->frame[side] != f) { ptc->puffs[side] = 0; ptc->systems[side] = 0; ptc->frame[side] = f; } }
    return side;
}
static void ParticleTexture(const char* geo, char* name, size_t size, size_t at = 0x58)   // the effect material's base texture by its name; "" when it cannot be read
{
    *name = 0;
    __try {
        const char* prop = *(const char* const*)(geo + 0x138); if (!prop || *(const char* const*)prop != g_effectPropertyVtable) return;
        const char* mat = *(const char* const*)(prop + 0x58), *tex = mat ? *(const char* const*)(mat + at) : nullptr, *entry = tex ? *(const char* const*)(tex + 0x10) : nullptr; if (!entry) return;
        const char* s = entry + 0x18; size_t i = 0;   // BSFixedString's entry: the text behind a head of 0x18 bytes
        for (; i + 1 < size && s[i] >= 32 && s[i] < 127; ++i) name[i] = s[i]; name[i] = 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { *name = 0; }
}
static bool ParticlesRead(unsigned count, const char* geo, Puff* out)
{
    __try {
        const float* m = (const float*)(geo + 0x70); const float scale = m[15]; const char* d = *(const char* const*)(geo + 0x160); if (!d) return false;
        const float* p = *(const float* const*)(d + 0x38), *c = *(const float* const*)(d + 0x40), *r = *(const float* const*)(d + 0x48), *s = *(const float* const*)(d + 0x50); if (!p || !r || !s) return false;
        for (unsigned i = 0; i < count; ++i, p += 3) { Puff& q = out[i];
            for (int k = 0; k < 3; ++k) q.at[k] = (p[0] * m[k] + p[1] * m[4 + k] + p[2] * m[8 + k]) * scale + m[12 + k];
            q.radius = r[i] * s[i] * scale; for (int k = 0; k < 4; ++k) q.rgba[k] = c ? c[i * 4 + k] : 1.0f; }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static bool SmokeTakes(const PuffSystem& s, const Puff* p)   // smoke and steam in sight of the volume; blended, not added; large enough to be a cloud; the far ones stay cards
{
    if (((s.alphaFlags >> 5) & 15) != 7 || g_presentIndex + 1 - g_smokeDrawnAt.load() > 2 || !g_smokeMode.load()) return false;
    char low[96]; size_t i = 0; for (; s.texture[i]; ++i) low[i] = (char)tolower((unsigned char)s.texture[i]); low[i] = 0; if (!strstr(low, "smoke") && !strstr(low, "steam")) return false;
    { char pal[96]; for (i = 0; s.palette[i]; ++i) pal[i] = (char)tolower((unsigned char)s.palette[i]); pal[i] = 0; const char* n = strrchr(pal, '\\'); n = n ? n + 1 : pal; if (strstr(n, "fire") || strstr(n, "nuke")) return false; }   // the smoke of a fireball glows through its colour table: a volume would make it dark
    float large = 0, near2 = 1e30f; for (UINT k = 0; k < s.count; ++k) { if (p[k].radius > large) large = p[k].radius; float d2 = 0; for (int c = 0; c < 3; ++c) { const float d = p[k].at[c] - g_smokeEye[c].load(std::memory_order_relaxed); d2 += d * d; } if (d2 < near2) near2 = d2; }
    return large >= 20 && near2 < 9000.0f * 9000.0f;
}
static void ParticlesPacked(unsigned count, char* geo, void* dest)
{
    g_packParticles(count, geo, dest);
    if (!ptc || !count || count > 4096) return;
    const int side = ParticlesSide(); const UINT first = ptc->puffs[side].fetch_add(count), n = ptc->systems[side].fetch_add(1);
    if (first + count > Particles::kPuffs || n >= Particles::kSystems) return;
    PuffSystem& s = ptc->system[side][n]; s.geo = geo; s.first = first; s.count = 0; s.alphaFlags = 0; s.taken = s.flame = false;
    if (!ParticlesRead(count, geo, &ptc->puff[side][first])) return;
    const char* alpha = *(const char* const*)(geo + 0x130); s.alphaFlags = alpha ? *(const unsigned short*)(alpha + 0x28) : 0;
    ParticleTexture(geo, s.texture, sizeof s.texture); ParticleTexture(geo, s.palette, sizeof s.palette, 0x60); s.flame = FireTexture(s.texture, nullptr); s.count = count;
    if (SmokeTakes(s, &ptc->puff[side][first])) { s.taken = true; memset(dest, 0, (size_t)count * 64); }   // corners all in one place: nothing is drawn
    else if (((s.alphaFlags >> 5) & 15) == 0 && s.flame) { if (ID3D11RenderTargetView* v = g_fireHeat.load(std::memory_order_acquire)) { N11_DrawInto(v); ++g_fireDraws; } }   // the draw of this system follows on this thread
}
static void ParticlesHook()   // by DllMain, before the game runs
{
    if (EnvIs("F4RHI_SMOKE", "never")) return;   // (the switch itself is live: volume.inl)
    unsigned char* exe = (unsigned char*)GetModuleHandleA(nullptr); const auto* dos = (const IMAGE_DOS_HEADER*)exe;
    if (!GameKnown()) return;   // another program (the tests)
    unsigned char* call = exe + RVA(0x287eeb8), *to = exe + RVA(0x1d24ad0); int rel; memcpy(&rel, call + 1, 4);
    if (*call != 0xe8 || call + 5 + rel != to) { Log("smoke: the particle call is not where it was expected; the game's own particles stay"); return; }
    unsigned char* jump = nullptr;   // within 2 GB of the call: a free page near the executable
    for (size_t off = 0x10000; off < 0x70000000 && !jump; off += 0x10000) jump = (unsigned char*)VirtualAlloc(exe - off, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    if (!jump) { Log("smoke: no memory near the executable"); return; }
    ptc = new Particles; g_packParticles = (PackParticles_t)to; void* target = (void*)&ParticlesPacked;
    jump[0] = 0x48; jump[1] = 0xb8; memcpy(jump + 2, &target, 8); jump[10] = 0xff; jump[11] = 0xe0;   // mov rax, target; jmp rax
    DWORD old; VirtualProtect(jump, 0x1000, PAGE_EXECUTE_READ, &old); const int to2 = (int)(jump - (call + 5));
    if (VirtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &old)) { memcpy(call + 1, &to2, 4); VirtualProtect(call, 5, old, &old); FlushInstructionCache(GetCurrentProcess(), call, 5); ptc->hooked = true; Log("smoke: the game's particles are read as they are drawn"); }
}
// "particles" in the console list: the systems of the last whole frame, one line each texture and blend: how many systems and puffs, their sizes, the nearest.
static void ParticlesList()
{
    if (!ptc) { Log("particles: the hook is not in"); return; }
    const int side = (int)(g_presentIndex & 1); const UINT n = ptc->systems[side].load() < Particles::kSystems ? ptc->systems[side].load() : (UINT)Particles::kSystems;
    struct Row { int systems = 0; UINT puffs = 0; float low = 1e9f, high = 0, alpha = 0, colour[3] = {}, at[3] = {}; }; std::map<std::string, Row> rows;
    for (UINT i = 0; i < n; ++i) { const PuffSystem& s = ptc->system[side][i]; if (!s.count) continue; char key[260]; const char* pal = strrchr(s.palette, '\\'); sprintf_s(key, "src %d dst %d %s [%s]%s", (s.alphaFlags >> 1) & 15, (s.alphaFlags >> 5) & 15, s.texture, pal ? pal + 1 : s.palette, s.taken ? " volume" : "");
        Row& r = rows[key]; ++r.systems; r.puffs += s.count; for (UINT k = 0; k < s.count; ++k) { const Puff& p = ptc->puff[side][s.first + k]; if (p.radius < r.low) r.low = p.radius; if (p.radius > r.high) r.high = p.radius; r.alpha += p.rgba[3]; for (int c = 0; c < 3; ++c) { r.colour[c] += p.rgba[c]; r.at[c] = p.at[c]; } } }
    Log("particles: %u systems, %u puffs", n, ptc->puffs[side].load());
    for (auto& e : rows) { const Row& r = e.second; const float k = 1.0f / r.puffs; Log("particles: %-70s %3d systems %5u puffs, radius %.0f to %.0f, mean alpha %.2f, colour %.2f %.2f %.2f, one at %.0f %.0f %.0f", e.first.c_str(), r.systems, r.puffs, r.low, r.high, r.alpha * k, r.colour[0] * k, r.colour[1] * k, r.colour[2] * k, r.at[0], r.at[1], r.at[2]); }
}
