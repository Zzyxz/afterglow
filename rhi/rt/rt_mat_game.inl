// What the path tracer's rays see of a solid surface (F4RHI_PT_MATERIALS; docs/port/rt_path.md): its own texture, bumps and shine in place
// of one mean colour and one flat normal a triangle. Two sheets of 64 x 32 tiles of 128 x 128, one tile a material, drawn once by Direct3D 11
// from the game's own views (as the cut-outs' atlas): [0] colour (a palette's colours looked up already), alpha: metal (F4RHI_METAL's mark);
// [1] the normal map's x and y, specular strength, gloss. Made when first needed: 256 MB. A tile unseen for 2,000 frames is given to another.
// Meshes get texture coordinates and a tangent a triangle for it (MeshCpu::mat); those built before it was switched on are built again, a few a
// frame. Offsets of BSLightingShaderMaterialBase: src/f4global/f4g_142820e60.cpp and f4g_142826cb0.cpp (both versions of the game share them).
struct MatSheets {
    enum { TILE = 128, ACROSS = 64, DOWN = 32, TILES = ACROSS * DOWN };
    struct Tile { UINT64 key = 0; std::atomic<UINT64> seen{ 0 }; std::atomic<unsigned char> ready{ 0 }; };
    struct Request { UINT tile; ID3D11ShaderResourceView* srv[4]; float c[4]; };
    SRWLOCK lock = SRWLOCK_INIT; std::unordered_map<UINT64, UINT> index; Tile tiles[TILES]; UINT used = 0, hand = 0; std::vector<Request> requests;   // under lock (tiles' atomics apart)
    ComPtr<ID3D11Texture2D> t11[2]; ComPtr<ID3D12Resource> t12[2]; ComPtr<ID3D11RenderTargetView> rtv[2]; ComPtr<ID3D11PixelShader> ps;            // frame thread
    bool made = false, failed = false; long drawn = 0, given = 0, instances = 0; std::atomic<long> full{ 0 }, noView{ 0 }, remade{ 0 }, miss[6] = {}; long missed[6] = {};   // miss: this frame's instances without their material, by reason (MatLog)
};
static MatSheets g_mat;
static bool MatOn() { return PathOn() && pathTune.materials.load(std::memory_order_relaxed) != 0; }
static int MatDebug();
static bool MatReady(UINT m) { return MatOn() && !(MatDebug() & 4) && m && m <= MatSheets::TILES && g_mat.tiles[m - 1].ready.load(std::memory_order_acquire); }
struct MatRead { const void* name[4]; void* gtex[4]; float c[4]; };   // colour, normal, shine, palette; c: specular scale, gloss scale, the palette's row, metal
static bool ReadMat(const char* geo, UINT64 flags, MatRead* o)
{
    memset(o, 0, sizeof *o);
    __try {
        const char* prop = *(const char* const*)(geo + 0x138); if (!prop || *(const char* const*)prop != g_lightingPropertyVtable) return false;
        const char* mat = *(const char* const*)(prop + 0x58); if (!mat) return false;
        static const int at[4] = { 0x48, 0x50, 0x60, 0x68 };
        for (int k = 0; k < 4; ++k) {
            if (k == 3 && !(flags >> 4 & 1)) break;   // shader flag 4: the colour is a row of a palette, picked by the texture's green
            const char* tex = *(const char* const*)(mat + at[k]); if (!tex) continue;
            o->gtex[k] = *(void* const*)(tex + 0x38); const void* name = *(const void* const*)(tex + 0x10); o->name[k] = name ? name : tex;
        }
        const float* sc = (const float*)(mat + 0x38); const float lum = sc[0] * 0.2126f + sc[1] * 0.7152f + sc[2] * 0.0722f, spec = *(const float*)(mat + 0x8c) * lum, gloss = *(const float*)(mat + 0x88), row = *(const float*)(mat + 0xb8), back = *(const float*)(mat + 0xb4) * 255;
        o->c[0] = spec >= 0 && spec < 100 ? spec : 0; o->c[1] = gloss >= 0 && gloss <= 1 ? gloss : 0.5f; o->c[2] = row >= 0 && row <= 1 ? row : 1; o->c[3] = back > 223.5f && back < 235.5f ? 1.0f : 0.0f;
        return o->gtex[0] != nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// 1 + the tile of a shape's material, asked to be drawn at first sight; 0: none to be had. Any thread.
static UINT MaterialFor(const void* geometry, UINT64 flags)
{
    if (g_mat.failed || (MatDebug() & 8)) return 0; MatRead m; if (!ReadMat(static_cast<const char*>(geometry), flags, &m)) return 0;
    UINT64 key = 1469598103934665603ull; { const auto mix = [&](UINT64 v) { key = (key ^ v) * 1099511628211ull; key ^= key >> 29; }; for (int k = 0; k < 4; ++k) mix((UINT64)(size_t)m.name[k]); UINT w[4]; memcpy(w, m.c, 16); mix(w[0] | (UINT64)w[1] << 32); mix(w[2] | (UINT64)w[3] << 32); }
    const UINT64 now = scene.frameNow; const auto look = [&]() -> UINT { auto it = g_mat.index.find(key); if (it == g_mat.index.end()) return ~0u; if (it->second == ~0u) return 0; g_mat.tiles[it->second].seen.store(now, std::memory_order_relaxed); return it->second + 1; };
    AcquireSRWLockShared(&g_mat.lock); UINT got = look(); ReleaseSRWLockShared(&g_mat.lock); if (got != ~0u) return got;
    MatSheets::Request r = {}; memcpy(r.c, m.c, sizeof r.c); for (int k = 0; k < 4; ++k) if (m.gtex[k]) r.srv[k] = FindSrv(m.gtex[k]);   // (outside the lock)
    AcquireSRWLockExclusive(&g_mat.lock); got = look();
    if (got == ~0u) {
        got = 0; UINT t = ~0u;
        if (!r.srv[0]) { g_mat.index[key] = ~0u; ++g_mat.noView; }
        else if (g_mat.used < MatSheets::TILES) t = g_mat.used++;
        else for (int n = 0; n < 64 && t == ~0u; ++n) { const UINT h = g_mat.hand; g_mat.hand = (h + 1) % MatSheets::TILES; MatSheets::Tile& o = g_mat.tiles[h]; if (o.ready && o.seen + 2000 < now) { g_mat.index.erase(o.key); t = h; ++g_mat.given; } }
        if (t != ~0u) { MatSheets::Tile& o = g_mat.tiles[t]; o.ready = 0; o.key = key; o.seen = now; g_mat.index[key] = t; r.tile = t; g_mat.requests.push_back(r); got = t + 1; memset(r.srv, 0, sizeof r.srv); }
        else if (r.srv[0]) ++g_mat.full;
    }
    ReleaseSRWLockExclusive(&g_mat.lock);
    for (auto* v : r.srv) if (v) v->Release();
    return got;
}
// May a mesh that is in the scene without coordinates be copied again with them now? 200 a frame.
static bool MatRemake()
{
    if (MatDebug() & 16) return false; static std::atomic<UINT64> frame{ 0 }; static std::atomic<int> left{ 0 }; const UINT64 now = scene.frameNow;
    if (frame.exchange(now) != now) left = 200;
    if (left.fetch_sub(1) <= 0) return false; ++g_mat.remade; return true;
}
// A tangent a triangle (the way the texture's u runs, in the mesh's own space), kept where a cut-out's corner alphas are kept: one word,
// bit 0 set when v runs along normal x tangent, else against it; 0: the coordinates say nothing.
static void MeshTangents(MeshCpu& m)
{
    const bool indexed = !m.indices.empty(), full = m.format == DXGI_FORMAT_R32G32B32_FLOAT; const size_t tris = m.triUv.size() / 3, take = full ? 12 : 6; m.triAlpha.assign(tris, 0);
    for (size_t t = 0; t < tris; ++t) {
        float p[3][3], u[3][2]; bool ok = !indexed || t * 3 + 2 < m.indices.size();
        for (int k = 0; k < 3 && ok; ++k) {
            const size_t at = (indexed ? m.indices[t * 3 + k] : t * 3 + k) * (size_t)m.stride; if (at + take > m.positions.size()) { ok = false; break; }
            const unsigned char* s = m.positions.data() + at; if (full) memcpy(p[k], s, 12); else { unsigned short h[3]; memcpy(h, s, 6); for (int c = 0; c < 3; ++c) p[k][c] = HalfToFloat(h[c]); }
            const UINT w = m.triUv[t * 3 + k]; u[k][0] = HalfToFloat((unsigned short)w); u[k][1] = HalfToFloat((unsigned short)(w >> 16));
        }
        if (!ok) continue;
        float a[3], b[3], T[3], B[3]; for (int c = 0; c < 3; ++c) { a[c] = p[1][c] - p[0][c]; b[c] = p[2][c] - p[0][c]; }
        const float u1 = u[1][0] - u[0][0], v1 = u[1][1] - u[0][1], u2 = u[2][0] - u[0][0], v2 = u[2][1] - u[0][1], det = u1 * v2 - u2 * v1; if (!(fabsf(det) > 1e-12f)) continue;
        for (int c = 0; c < 3; ++c) { T[c] = (a[c] * v2 - b[c] * v1) / det; B[c] = (b[c] * u1 - a[c] * u2) / det; }
        const float l = sqrtf(T[0] * T[0] + T[1] * T[1] + T[2] * T[2]); if (!(l > 1e-9f && l < 1e18f)) continue; for (float& c : T) c /= l;
        const float n[3] = { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
        const float side = (n[1] * T[2] - n[2] * T[1]) * B[0] + (n[2] * T[0] - n[0] * T[2]) * B[1] + (n[0] * T[1] - n[1] * T[0]) * B[2];
        const UINT w = (OctEncode(T) & ~1u) | (side > 0 ? 1u : 0u); m.triAlpha[t] = w ? w : 2u;
    }
}
static int MatDebug() { static const int v = [] { char e[16]; return GetEnvironmentVariableA("F4RHI_PT_MATDEBUG", e, sizeof e) ? atoi(e) : 0; }(); return v; }   // 1: log addresses; 2: no tile is drawn; 4: no surface uses its tile; 8: no mesh gets coordinates; 16: none is built again for them
// Frame thread: makes the sheets when first wanted and draws the tiles asked for, 24 a frame.
static void MatService()
{
    if (!MatOn() || g_mat.failed || !scene.ok || !g.device11 || !dv.deferred) return;
    if (!g_mat.made) {
        D3D11_TEXTURE2D_DESC s = {}; s.Width = MatSheets::TILE * MatSheets::ACROSS; s.Height = MatSheets::TILE * MatSheets::DOWN; s.MipLevels = 1; s.ArraySize = 1; s.SampleDesc.Count = 1; s.Usage = D3D11_USAGE_DEFAULT; s.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        s.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; s.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
        static const char kPs[] = "Texture2D<float4> d : register(t0), n : register(t1), g : register(t2), p : register(t3); SamplerState w : register(s0);\n"
            "cbuffer C : register(b0) { float4 c; uint4 has; }\n"
            "void ps(float4 pos : SV_Position, out float4 a : SV_Target0, out float4 b : SV_Target1) { float2 uv = pos.xy / 128.0; float4 t = d.Sample(w, uv);\n"
            "  float2 m = n.Sample(w, uv).xy, s = g.Sample(w, uv).xy; float3 row = p.SampleLevel(w, clamp(float2(t.g, c.z), 0.004, 0.996), 0).rgb;\n"
            "  a = float4(has.w ? row : t.rgb, c.w); b = float4(has.x == 0 ? float2(0.5, 0.5) : has.x == 2 ? m * 0.5 + 0.5 : m, has.y ? saturate(s * c.xy) : float2(0, 0)); }\n";
        ComPtr<ID3DBlob> code, err; HRESULT hr = S_OK;
        for (int k = 0; k < 2 && SUCCEEDED(hr); ++k) { hr = ShareAs(s, g_mat.t11[k], g_mat.t12[k]); if (SUCCEEDED(hr)) hr = g.device11->CreateRenderTargetView(g_mat.t11[k].Get(), nullptr, &g_mat.rtv[k]); }
        if (SUCCEEDED(hr)) hr = D3DCompile(kPs, sizeof kPs - 1, "material", nullptr, nullptr, "ps", "ps_5_0", 0, 0, &code, &err);
        if (SUCCEEDED(hr)) hr = g.device11->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &g_mat.ps);
        if (FAILED(hr)) { g_mat.failed = true; for (int k = 0; k < 2; ++k) { g_mat.rtv[k].Reset(); g_mat.t12[k].Reset(); g_mat.t11[k].Reset(); } Log("path tracing: no material sheets (0x%08x %s); surfaces keep their mean colour", (unsigned)hr, err ? (const char*)err->GetBufferPointer() : ""); return; }
        g_mat.made = true; Log("path tracing: material sheets made, %d tiles, 256 MB", (int)MatSheets::TILES);
    }
    std::vector<MatSheets::Request> todo;
    AcquireSRWLockExclusive(&g_mat.lock); { const size_t n = g_mat.requests.size() < 24 ? g_mat.requests.size() : 24; todo.assign(g_mat.requests.begin(), g_mat.requests.begin() + n); g_mat.requests.erase(g_mat.requests.begin(), g_mat.requests.begin() + n); } ReleaseSRWLockExclusive(&g_mat.lock);
    if (MatDebug() & 2) { for (auto& q : todo) for (auto* s : q.srv) if (s) s->Release(); return; }
    if (todo.empty()) return;
    ID3D11DeviceContext* c = dv.deferred.Get(); ID3D11RenderTargetView* rt[2] = { g_mat.rtv[0].Get(), g_mat.rtv[1].Get() }; ID3D11SamplerState* sm = scene.atlasSampler.Get();
    c->OMSetRenderTargets(2, rt, nullptr); c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); c->VSSetShader(dv.vs11.Get(), nullptr, 0); c->PSSetShader(g_mat.ps.Get(), nullptr, 0); c->PSSetSamplers(0, 1, &sm);
    std::vector<ComPtr<ID3D11Buffer>> keep; std::vector<UINT> done;
    for (auto& q : todo) {
        struct { float c[4]; UINT has[4]; } cb = {}; memcpy(cb.c, q.c, sizeof cb.c); bool flat = false;
        for (int k = 0; k < 4; ++k) if (q.srv[k]) { D3D11_SHADER_RESOURCE_VIEW_DESC vd = {}; q.srv[k]->GetDesc(&vd); if (vd.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) { q.srv[k]->Release(); q.srv[k] = nullptr; if (!k) flat = true; continue; }
            const bool sn = vd.Format == DXGI_FORMAT_BC5_SNORM || vd.Format == DXGI_FORMAT_R8G8_SNORM || vd.Format == DXGI_FORMAT_R8G8B8A8_SNORM; if (k == 1) cb.has[0] = sn ? 2 : 1; else if (k == 2) cb.has[1] = 1; else if (k == 3) cb.has[3] = 1; }
        D3D11_BUFFER_DESC bd = { sizeof cb, D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 }; D3D11_SUBRESOURCE_DATA sd = { &cb, 0, 0 }; ComPtr<ID3D11Buffer> b;
        if (flat || FAILED(g.device11->CreateBuffer(&bd, &sd, &b))) continue;
        D3D11_VIEWPORT v = { (float)(q.tile % MatSheets::ACROSS * MatSheets::TILE), (float)(q.tile / MatSheets::ACROSS * MatSheets::TILE), (float)MatSheets::TILE, (float)MatSheets::TILE, 0, 1 };
        c->RSSetViewports(1, &v); c->PSSetConstantBuffers(0, 1, b.GetAddressOf()); c->PSSetShaderResources(0, 4, q.srv); c->Draw(3, 0); keep.push_back(b); done.push_back(q.tile); ++g_mat.drawn;
    }
    ComPtr<ID3D11CommandList> cl; if (SUCCEEDED(c->FinishCommandList(FALSE, &cl))) { g.context11->ExecuteCommandList(cl.Get(), TRUE); for (UINT t : done) g_mat.tiles[t].ready.store(1, std::memory_order_release); }
    for (auto& q : todo) for (auto* s : q.srv) if (s) s->Release();
}
static void MatCount() { g_mat.instances = 0; for (int k = 0; k < 6; ++k) g_mat.missed[k] = g_mat.miss[k].exchange(0); }
static void MatLog() { if (g_mat.made) Log("path tracing: materials: without theirs in a frame: %ld no colour, %ld cut-outs, %ld never registered with one, %ld merged and %ld plain meshes without coordinates, %ld tiles not ready", g_mat.missed[0], g_mat.missed[1], g_mat.missed[2], g_mat.missed[3], g_mat.missed[4], g_mat.missed[5]); if (g_mat.made) Log("path tracing: materials: %u tiles in use of %d, %ld drawn, %ld given to another, %ld without a view, %ld refused (full), %zu waiting; %ld instances with theirs; %ld meshes built again for it", g_mat.used, (int)MatSheets::TILES, g_mat.drawn, g_mat.given, g_mat.noView.load(), g_mat.full.load(), g_mat.requests.size(), g_mat.instances, g_mat.remade.load()); }
