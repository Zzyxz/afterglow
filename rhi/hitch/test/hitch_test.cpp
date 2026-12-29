// hitch_test.cpp: a cell change replayed through f4rhi.dll without the game (docs\port\hitches.md, "The offline test").
//
// The DLL is loaded as the game loads it (native mode, one Direct3D 12 device) and driven through the exports the game
// calls: F4RHI_GeometryLife (a geometry made or destroyed), F4RHI_Geometry (a view registers it), F4RHI_MergeShape (a
// merge-instanced shape to flatten), and Direct3D 11 calls for buffers, textures, draws and Present. The geometries
// are blocks of memory laid out as the DLL reads the game's (BSGeometry: parent +0x28, world transform +0x70, flags
// +0x108, model bound +0x120, shader property +0x138, shape +0x148, vertex descriptor +0x150, type +0x158, triangles
// +0x160, vertices +0x164; BSGraphics::TriShape: vertex buffer +8, index buffer +0x10; buffer: CPU data +8). The scene
// build itself is called through F4RHI_HitchTest (rhi\hitch\hitch_test.inl): the same RayViewBuild the passes call.
//
//   hitch_test burst  [-old 8000] [-new 12000] [-frames 900]     a cell change: the old cell's geometries destroyed and their
//                                                                buffers and textures released in one frame, the new cell's made
//                                                                over four frames (one in twenty a merge-instanced shape),
//                                                                300 textures and 100 first-seen pipelines after it
//   hitch_test steady [-n 15000] [-frames 600]                   a standing scene: main-thread time of the scene build
//   hitch_test cull   [-n 25000]                                 F4RHI_CASTERCULL against the full scene: counts, and no caster a
//                                                                visible point needs may be missing (camera turns included)
//   hitch_test same   [-n 6000]                                  prints hashes of the instance records at fixed frames (the
//                                                                script compares F4RHI_SCENEJOBS on and off)
//   hitch_test stress [-n 6000] [-volatile 3000] [-frames 1500]  a second thread destroys geometries no view registers, overwrites
//                                                                their memory and makes them again, as fast as it can, while the
//                                                                frames run: no read of ours may land in a destroyed one (hitch-s1b)
//   hitch_test notes                                             registrations noted now and looked at later (F4RHI_SCENEDEFER): the
//                                                                geometry destroyed, or made again at its address, in every order round
//                                                                the scan that takes the list of the destroyed; no old note may be read,
//                                                                no new one may be lost
//   hitch_test moved  [-n 4000] [-frames 300]                    the padding floats of every world transform rewritten each frame:
//                                                                instances dropped as "moved" (F4RHI_MOVEDTOL)
//   hitch_test hold   [-new 12000]                               the new cell built behind the loading screen (F4RHI_LOADHOLD)
// Switches are the DLL's environment variables; build.ps1 runs the configurations and prints the table.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <vector>
#include <algorithm>
#include <unordered_set>
#include <string>
#include "../../hitch.h"

typedef HRESULT __stdcall Create_t(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT, const DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);
typedef void __cdecl Geometry_t(void*, void*, void*, unsigned, int, unsigned);
typedef void __cdecl Life_t(void*, int);
typedef void __cdecl Merge_t(void*, const void*, unsigned, unsigned long long, unsigned, const void*, unsigned, const void*, unsigned, const void*, unsigned, unsigned);
typedef int __cdecl Test_t(int, void*, void*);
typedef int __cdecl Ready_t(void);
struct BuildArgs { float viewProj[16]; float viewDir[3]; float toSun[3]; float posAdjust[3]; };
struct BuildOut { double ms; unsigned listed, top, meshes, waiting; };

static Geometry_t* F_Geometry; static Life_t* F_Life; static Merge_t* F_Merge; static Test_t* F_Test; static Ready_t* F_Ready;
static ID3D11Device* dev; static ID3D11DeviceContext* imm; static IDXGISwapChain* sc;
static double NowMs() { static LARGE_INTEGER f; if (!f.QuadPart) QueryPerformanceFrequency(&f); LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart * 1000.0 / f.QuadPart; }
static void Pump() { MSG m; while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); } }
static unsigned g_seed = 12345; static unsigned Rnd() { g_seed = g_seed * 1664525u + 1013904223u; return g_seed >> 8; }
static float Rnd01() { return (Rnd() & 0xffff) / 65536.0f; }

// ---- the fake world ---------------------------------------------------------------------------------------------------
static char* g_arena; static size_t g_arenaUsed, g_arenaSize = 768u << 20;
static char* Take(size_t bytes) { bytes = (bytes + 15) & ~(size_t)15; if (g_arenaUsed + bytes > g_arenaSize) { printf("arena full\n"); exit(3); } char* p = g_arena + g_arenaUsed; g_arenaUsed += bytes; return p; }
struct Proto { float* v; unsigned short* idx; unsigned verts, tris; float radius; char* vb; char* ib; };
static std::vector<Proto> g_protos;
static char* g_root; static char* g_prop; static char* g_propGlow /* a shader property whose surface gives off light: the light classes' glowing shapes */; static const void* g_vtable; static const void* g_mergeVtableFake;
static Proto MakeSphere(int rings, int segs, float radius)
{
    Proto p = {}; p.verts = (unsigned)((rings + 1) * (segs + 1)); p.tris = (unsigned)(rings * segs * 2); p.radius = radius;
    p.v = (float*)Take(p.verts * 12); p.idx = (unsigned short*)Take(p.tris * 6);
    unsigned n = 0;
    for (int r = 0; r <= rings; ++r) for (int s = 0; s <= segs; ++s) {
        const float a = 3.14159265f * r / rings, b = 6.2831853f * s / segs, bump = 1 + 0.08f * sinf(b * 5) * sinf(a * 3);
        p.v[n++] = radius * bump * sinf(a) * cosf(b); p.v[n++] = radius * bump * sinf(a) * sinf(b); p.v[n++] = radius * bump * cosf(a);
    }
    n = 0;
    for (int r = 0; r < rings; ++r) for (int s = 0; s < segs; ++s) {
        const unsigned short i0 = (unsigned short)(r * (segs + 1) + s), i1 = i0 + 1, i2 = (unsigned short)(i0 + segs + 1), i3 = i2 + 1;
        p.idx[n++] = i0; p.idx[n++] = i2; p.idx[n++] = i1; p.idx[n++] = i1; p.idx[n++] = i2; p.idx[n++] = i3;
    }
    p.vb = Take(0x50); p.ib = Take(0x50); memset(p.vb, 0, 0x50); memset(p.ib, 0, 0x50);
    *(const void**)(p.vb + 8) = p.v; *(unsigned*)(p.vb + 0x34) = p.verts * 12; *(const void**)(p.ib + 8) = p.idx; *(unsigned*)(p.ib + 0x34) = p.tris * 6;
    return p;
}
struct Obj { char* geo; float pos[3]; float radius; int proto; bool merged, inView, moving, alive; };
static std::vector<Obj> g_objs;
static void WriteXf(char* geo, const float* pos) { float xf[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, pos[0], pos[1], pos[2], 1 }; memcpy(geo + 0x70, xf, 64); }
static const float kCam[3] = { 1000, 2000, 300 };
static int g_glowEvery = 0;   // every n-th plain object glows (0: none): phase "same"
// A geometry at a random place of a disc around the camera. merged: a merge-instanced shape of 8 copies of a small mesh.
static size_t MakeObj(float discRadius, bool merged, bool announce)
{
    Obj o = {}; o.merged = merged; o.alive = true;
    const float a = Rnd01() * 6.2831853f, d = sqrtf(Rnd01()) * discRadius; o.pos[0] = kCam[0] + cosf(a) * d; o.pos[1] = kCam[1] + sinf(a) * d; o.pos[2] = kCam[2] - 200 + Rnd01() * 600;
    const unsigned pick = Rnd() % 100; o.proto = merged ? 1 : pick < 58 ? 0 : pick < 60 ? 4 : pick < 90 ? 1 : pick < 99 ? 2 : 3;   // (4: a mesh with no CPU copy, read back from its GPU buffers)
    const Proto& p = g_protos[o.proto]; o.radius = merged ? p.radius * 6 : p.radius * 1.1f;
    o.inView = Rnd() % 100 < 35; o.moving = !merged && Rnd() % 100 < 2;
    o.geo = Take(0x190); memset(o.geo, 0, 0x190); char* shape = Take(0x20); memset(shape, 0, 0x20);
    *(const void**)o.geo = merged ? g_mergeVtableFake : g_vtable; *(const void**)(o.geo + 0x28) = g_root; WriteXf(o.geo, o.pos);
    const float bound[4] = { 0, 0, 0, o.radius }; memcpy(o.geo + 0x120, bound, 16); const float wb[4] = { o.pos[0], o.pos[1], o.pos[2], o.radius }; memcpy(o.geo + 0xf0, wb, 16);
    *(const void**)(o.geo + 0x138) = !merged && g_glowEvery && g_objs.size() % (size_t)g_glowEvery == 3 ? g_propGlow : g_prop; *(const void**)(o.geo + 0x148) = shape;
    *(const void**)(shape + 8) = p.vb; *(const void**)(shape + 0x10) = p.ib;
    *(unsigned long long*)(o.geo + 0x150) = 3ull | (1ull << 44) | (1ull << 54); *(unsigned char*)(o.geo + 0x158) = 3;
    *(unsigned*)(o.geo + 0x160) = p.tris; *(unsigned short*)(o.geo + 0x164) = (unsigned short)p.verts;
    if (announce) F_Life(o.geo, 1);
    if (merged) {   // the hook's call: 8 copies around the object, one block of triangles each
        static std::vector<unsigned short> idx, ids; static std::vector<float> datas; const unsigned copies = 8, tris = p.tris * copies;
        idx.resize(tris * 3); ids.resize(copies); datas.assign(copies * 20, 0.0f);
        for (unsigned c = 0; c < copies; ++c) { memcpy(&idx[(size_t)c * p.tris * 3], p.idx, p.tris * 6); ids[c] = (unsigned short)c; float* x = &datas[c * 20]; x[0] = x[5] = x[10] = 1; x[12] = cosf(c * 0.785f) * p.radius * 4; x[13] = sinf(c * 0.785f) * p.radius * 4; x[14] = 0; x[15] = 1; }
        F_Merge(o.geo, p.v, 12, 3ull | (1ull << 44) | (1ull << 54), p.verts, idx.data(), tris * 3, ids.data(), p.tris, datas.data(), copies, tris);
    }
    g_objs.push_back(o); return g_objs.size() - 1;
}
static void KillObj(Obj& o) { if (!o.alive) return; o.alive = false; F_Life(o.geo, 0); memset(o.geo, 0, 0x190); }
static char g_acc[16];
// What the game's views do in a frame: every object in view is registered (the moving ones moved first).
static void RegisterViews(int frame)
{
    for (Obj& o : g_objs) {
        if (!o.alive) continue;
        if (o.moving) { float p[3] = { o.pos[0] + 40 * sinf(frame * 0.05f), o.pos[1], o.pos[2] }; WriteXf(o.geo, p); }
        if (o.inView || o.moving) F_Geometry(g_acc, o.geo, g_acc, 0, o.merged ? 1 : 0, 1u << 25);
    }
}
static BuildArgs g_view;
static void SetView(float yaw, float sunElevation, float sunAzimuth)
{
    const float f[3] = { cosf(yaw), sinf(yaw), 0 }, r[3] = { sinf(yaw), -cosf(yaw), 0 }, u[3] = { 0, 0, 1 };
    const float n = 10, fa = 30000, ys = 1 / tanf(0.6f), xs = ys * 9 / 16;   // 69 degrees up and down, 16:9
    float v[16] = { r[0], u[0], f[0], 0, r[1], u[1], f[1], 0, r[2], u[2], f[2], 0, 0, 0, 0, 1 };
    float p[16] = { xs, 0, 0, 0, 0, ys, 0, 0, 0, 0, fa / (fa - n), 1, 0, 0, -n * fa / (fa - n), 0 };
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) { float s = 0; for (int k = 0; k < 4; ++k) s += v[i * 4 + k] * p[k * 4 + j]; g_view.viewProj[i * 4 + j] = s; }
    memcpy(g_view.viewDir, f, 12); memcpy(g_view.posAdjust, kCam, 12);
    g_view.toSun[0] = cosf(sunElevation) * cosf(sunAzimuth); g_view.toSun[1] = cosf(sunElevation) * sinf(sunAzimuth); g_view.toSun[2] = sinf(sunElevation);
}
// hitch-s1c: a watchdog. A scene build (or anything else between two of them) that takes 30 s is a hang: the program says where it was and ends with code 9.
static volatile LONG g_beat = 0; static volatile LONG g_inBuild = 0;
static DWORD WINAPI Watchdog(void*) { LONG was = -1; int still = 0; for (;;) { Sleep(1000); const LONG now = g_beat; if (now != was) { was = now; still = 0; continue; } if (++still >= 30) { printf("RESULT watchdog: HUNG: nothing has moved for 30 s, %s scene build %ld\n", g_inBuild ? "inside" : "after", (long)now); fflush(stdout); ExitProcess(9); } } }
static BuildOut Build() { InterlockedIncrement(&g_beat); InterlockedExchange(&g_inBuild, 1); struct Out { ~Out() { InterlockedExchange(&g_inBuild, 0); InterlockedIncrement(&g_beat); } } out; BuildOut o = {}; if (F_Test(2, &g_view, &o) != 1) { printf("scene build failed\n"); exit(4); } return o; }

// ---- Direct3D 11 work of the stand-in game ----------------------------------------------------------------------------
static ID3D11RenderTargetView* g_rtv; static ID3D11DepthStencilView* g_dsv; static ID3D11VertexShader* g_vs; static ID3D11InputLayout* g_layout; static ID3D11Buffer* g_tri;
static std::vector<ID3D11PixelShader*> g_ps; static std::vector<ID3D11BlendState*> g_blend;
static unsigned long long Fnv(const void* p, size_t n) { unsigned long long h = 1469598103934665603ull; const unsigned char* b = (const unsigned char*)p; for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; } return h; }   // the layer's hash of a shader's bytecode (n11_core.h HashBytes)
static unsigned long long g_vsKey = 0; static std::vector<unsigned long long> g_psKeys;
static bool MakeDrawState(int shaders)
{
    static const char* vsSrc = "float4 main(float3 p : POSITION) : SV_Position { return float4(p, 1); }";
    ID3DBlob* b = 0; if (FAILED(D3DCompile(vsSrc, strlen(vsSrc), 0, 0, 0, "main", "vs_5_0", 0, 0, &b, 0))) return false;
    dev->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), 0, &g_vs); g_vsKey = Fnv(b->GetBufferPointer(), b->GetBufferSize());
    D3D11_INPUT_ELEMENT_DESC el = { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }; dev->CreateInputLayout(&el, 1, b->GetBufferPointer(), b->GetBufferSize(), &g_layout); b->Release();
    for (int i = 0; i < shaders; ++i) {   // each a different shader, with some work in it for the compiler of the driver
        char src[1200]; snprintf(src, sizeof src, "float4 main(float4 p : SV_Position) : SV_Target { float3 c = float3(%d.0 / 16, 0.3, 0.5); for (int i = 0; i < %d; ++i) c = frac(c * 1.7 + sin(c.zxy * (p.x + i)) * cos(p.y * %d.5)); return float4(pow(abs(c), 2.2), 1); }", i, 6 + i % 5, i + 1);
        if (FAILED(D3DCompile(src, strlen(src), 0, 0, 0, "main", "ps_5_0", 0, 0, &b, 0))) return false;
        ID3D11PixelShader* ps = 0; dev->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), 0, &ps); g_psKeys.push_back(Fnv(b->GetBufferPointer(), b->GetBufferSize())); b->Release(); g_ps.push_back(ps);
    }
    for (int i = 0; i < 10; ++i) { D3D11_BLEND_DESC d = {}; d.RenderTarget[0].RenderTargetWriteMask = 15; d.RenderTarget[0].BlendEnable = i > 0; d.RenderTarget[0].SrcBlend = (D3D11_BLEND)(2 + i % 5); d.RenderTarget[0].DestBlend = (D3D11_BLEND)(2 + i / 5 * 2);
        d.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD; d.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; d.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO; d.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD; ID3D11BlendState* s = 0; dev->CreateBlendState(&d, &s); g_blend.push_back(s); }
    const float tri[9] = { -0.01f, -0.01f, 0.5f, 0.01f, -0.01f, 0.5f, 0, 0.01f, 0.5f }; D3D11_BUFFER_DESC bd = {}; bd.ByteWidth = sizeof tri; bd.BindFlags = D3D11_BIND_VERTEX_BUFFER; D3D11_SUBRESOURCE_DATA sd = { tri };
    dev->CreateBuffer(&bd, &sd, &g_tri);
    D3D11_TEXTURE2D_DESC td = {}; td.Width = 256; td.Height = 256; td.MipLevels = 1; td.ArraySize = 1; td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1; td.BindFlags = D3D11_BIND_RENDER_TARGET;
    ID3D11Texture2D* t = 0; dev->CreateTexture2D(&td, 0, &t); dev->CreateRenderTargetView(t, 0, &g_rtv); t->Release();
    td.Format = DXGI_FORMAT_R24G8_TYPELESS; td.BindFlags = D3D11_BIND_DEPTH_STENCIL; dev->CreateTexture2D(&td, 0, &t);
    D3D11_DEPTH_STENCIL_VIEW_DESC vd = {}; vd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT; vd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D; dev->CreateDepthStencilView(t, &vd, &g_dsv); t->Release();
    return g_vs && g_layout && g_rtv && g_dsv;
}
static void DrawWith(int pipeline)   // pipeline n: shader n / 10, blend state n % 10
{
    D3D11_VIEWPORT vp = { 0, 0, 256, 256, 0, 1 }; UINT stride = 12, offset = 0; const float bf[4] = {};
    imm->OMSetRenderTargets(1, &g_rtv, g_dsv); imm->RSSetViewports(1, &vp); imm->IASetInputLayout(g_layout); imm->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    imm->IASetVertexBuffers(0, 1, &g_tri, &stride, &offset); imm->VSSetShader(g_vs, 0, 0); imm->PSSetShader(g_ps[(pipeline / 10) % g_ps.size()], 0, 0); imm->OMSetBlendState(g_blend[pipeline % 10], bf, ~0u); imm->Draw(3, 0);
}
static std::vector<ID3D11Buffer*> g_buffers; static std::vector<ID3D11Texture2D*> g_textures;
static void MakeBuffers(int count) { static std::vector<char> data(16384, 7); for (int i = 0; i < count; ++i) { D3D11_BUFFER_DESC d = {}; d.ByteWidth = 16384; d.BindFlags = D3D11_BIND_VERTEX_BUFFER; D3D11_SUBRESOURCE_DATA s = { data.data() }; ID3D11Buffer* b = 0; if (SUCCEEDED(dev->CreateBuffer(&d, &s, &b))) g_buffers.push_back(b); } }
static void MakeTextures(int count, int size) { static std::vector<char> data; data.assign((size_t)size * size * 4, 90); for (int i = 0; i < count; ++i) { D3D11_TEXTURE2D_DESC d = {}; d.Width = d.Height = size; d.MipLevels = 1; d.ArraySize = 1; d.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA s = { data.data(), (UINT)size * 4 }; ID3D11Texture2D* t = 0; if (SUCCEEDED(dev->CreateTexture2D(&d, &s, &t))) g_textures.push_back(t); } }

// ---- measurements -----------------------------------------------------------------------------------------------------
struct Series { std::vector<double> v; void Add(double x) { v.push_back(x); } double Max() const { double m = 0; for (double x : v) if (x > m) m = x; return m; } double Mean() const { double s = 0; for (double x : v) s += x; return v.empty() ? 0 : s / v.size(); }
    double Pct(double p) const { if (v.empty()) return 0; std::vector<double> s = v; std::sort(s.begin(), s.end()); return s[(size_t)((s.size() - 1) * p)]; } int Over(double t) const { int n = 0; for (double x : v) if (x >= t) ++n; return n; } };
static void PrintBuckets(const char* label)
{
    double b[hitch::kCount + 2] = {}; F_Test(5, 0, b); const double frames = b[hitch::kCount + 1]; if (frames < 1) { printf("  %s: F4RHI_HITCH is off, no buckets\n", label); return; }
    printf("  %s, main thread ms a frame by bucket over %.0f frames:", label, frames);
    int order[hitch::kCount]; for (int i = 0; i < hitch::kCount; ++i) order[i] = i; std::sort(order, order + hitch::kCount, [&](int x, int y) { return b[x] > b[y]; });
    for (int k = 0; k < hitch::kCount; ++k) { const int i = order[k]; if (b[i] / frames < 0.005) break; printf(" %s %.3f", hitch::kNames[i], b[i] / frames); }
    printf("\n");
    double scene = 0; for (int i = hitch::kRtReadback; i <= hitch::kRtTlas; ++i) scene += b[i]; scene += b[hitch::kRtPass];
    printf("  %s: SCENE BUILD %.3f ms a frame on the main thread (rt-* buckets of the build), WAITS in it %.3f (wait-rtlist %.3f, lock-scene %.3f); registrations %.3f\n", label, scene / frames,
        (b[hitch::kWaitRtList] + b[hitch::kLockScene]) / frames, b[hitch::kWaitRtList] / frames, b[hitch::kLockScene] / frames, b[hitch::kRtRegister] / frames);
}
static int ArgInt(int argc, char** argv, const char* name, int fallback) { for (int i = 2; i + 1 < argc; ++i) if (!strcmp(argv[i], name)) return atoi(argv[i + 1]); return fallback; }
static void Frame(int) { F_Test(1, 0, 0); }   // the frame mark (in the game: F4RHI_Frame at the present)
// The frame's present; returns the time the swap chain's own Present took (the desktop holds a windowed present for
// several ms; a frame's time is given without it).
static double PresentMs() { sc->Present(0, 0); double ms = 0; F_Test(10, 0, &ms); return ms; }
// Frames until the scene holds everything: `want` instances in the top-level structure and nothing waiting.
// hitch-s1b: what F4RHI_SCENECHECK found and what F4RHI_GEOCHECK refused (F4RHI_HitchTest op 16). Returns the violations.
static unsigned long long PrintChecks(const char* phase)
{
    unsigned long long c[12] = {}; F_Test(16, 0, c); char on[8] = "";
    const bool checked = GetEnvironmentVariableA("F4RHI_SCENECHECK", on, sizeof on) && on[0] == '1';
    printf("RESULT %s checks: scene check %s: %llu top-level builds checked, %llu VIOLATIONS%s; refused before any build: %llu meshes for a position, %llu as random positions, %llu skinned poses, %llu instance records for their transform; builds that waited for the oldest buffer set %llu, resources waiting for the GPU at the end %llu; buffers not taken because the game had let go of them %llu\n",
        phase, checked ? "on" : "off", c[1], c[0], checked ? (c[0] ? " -> FAILED" : " -> PASS") : "", c[2], c[3], c[4], c[5], c[6], c[7], c[8]);
    return c[0];
}
typedef int __stdcall RayViewFn(ID3D11Texture2D*, ID3D11Texture2D*, const float*, const float*); static RayViewFn* g_rayView = 0; static ID3D11Texture2D* g_depth0 = 0;   // hitch-s1d: the ray view's draw (it traces the scene), for the skin phase
static int Settle(unsigned want, int most, int* frame)
{
    int n = 0, same = 0; unsigned was = 0;
    for (; n < most; ++n) { Frame((*frame)++); RegisterViews(*frame); BuildOut o = Build(); if (o.top >= want && !o.waiting) break; same = o.top == was && !o.waiting ? same + 1 : 0; was = o.top; if (same >= 40) break; }   // (40 builds without a change: the feed has been round)
    return n;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, 0, _IONBF, 0);
    const char* phase = argc > 1 ? argv[1] : "burst";
    CloseHandle(CreateThread(0, 0, Watchdog, 0, 0, 0));   // hitch-s1c
    SetProcessDPIAware();
    if (!GetEnvironmentVariableA("F4RHI_DEFAULTS", 0, 0)) SetEnvironmentVariableA("F4RHI_DEFAULTS", "0");   // every configuration here is defined by what is set; a switch left out must be off, not at the play configuration's value (options\options.h StartDefaults)
    if (!GetEnvironmentVariableA("F4RHI_MODE", 0, 0)) SetEnvironmentVariableA("F4RHI_MODE", "native");
    SetEnvironmentVariableA("F4RHI_CASTERS", "1"); SetEnvironmentVariableA("F4RHI_PLAYERSHADOW", "0");
    if (!strcmp(phase, "same")) {   // the light classes on (rt_lightclass.h), so that the scene build collects the glowing shapes: they must be the same on every path
        SetEnvironmentVariableA("F4RHI_LIGHTSHADOWS", "1"); SetEnvironmentVariableA("F4RHI_LIGHTCLASS", "1"); SetEnvironmentVariableA("F4RHI_LIGHTCLASS_FILE", "NUL"); g_glowEvery = 9;
    }
    if (!GetEnvironmentVariableA("F4RHI_BLASPOOL", 0, 0)) SetEnvironmentVariableA("F4RHI_BLASPOOL", "1");
    if (!GetEnvironmentVariableA("F4RHI_CASTER_RANGE", 0, 0)) SetEnvironmentVariableA("F4RHI_CASTER_RANGE", "16000");
    if (!GetEnvironmentVariableA("F4RHI_HITCH", 0, 0)) SetEnvironmentVariableA("F4RHI_HITCH", "25");
    // the two places of the executable the caster feed reads: the scene root's pointer and the lighting property's vtable (only compared)
    char* exe = (char*)GetModuleHandleA(0);
    char* page = (char*)VirtualAlloc(exe + 0x6721000, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!page) { printf("could not map the page of the scene root pointer (%lu)\n", GetLastError()); return 2; }
    g_arena = (char*)VirtualAlloc((void*)0x200000000000ull, g_arenaSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);   // a fixed address: the same instance IDs in every run
    if (!g_arena) { printf("arena not mapped\n"); return 2; }
    g_root = Take(0x190); memset(g_root, 0, 0x190); *(char**)(exe + 0x6721b70) = g_root;
    g_prop = Take(0xd0); memset(g_prop, 0, 0xd0); *(const void**)g_prop = exe + 0x30859f8; *(unsigned long long*)(g_prop + 0x30) = 1ull << 9;   // "cast shadows"
    {   // the same, glowing: emissive colour (+0xb8 -> float[3]) and its scale (+0xc8), as the DLL's ReadSurface reads them
        g_propGlow = Take(0xd0); memcpy(g_propGlow, g_prop, 0xd0); float* colour = (float*)Take(16); colour[0] = 1.0f; colour[1] = 0.8f; colour[2] = 0.5f; colour[3] = 0;
        *(const float**)(g_propGlow + 0xb8) = colour; *(float*)(g_propGlow + 0xc8) = 1.0f;
    }
    g_vtable = Take(16); g_mergeVtableFake = Take(16);
    g_protos.push_back(MakeSphere(6, 8, 60)); g_protos.push_back(MakeSphere(12, 20, 120)); g_protos.push_back(MakeSphere(24, 40, 200)); g_protos.push_back(MakeSphere(70, 140, 320));   // 96, 480, 1920, 19600 triangles

    WNDCLASSA wc = {}; wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(0); wc.lpszClassName = "f4rhi_hitch_test"; RegisterClassA(&wc);
    HWND w = CreateWindowA("f4rhi_hitch_test", "f4rhi hitch test", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 656, 399, 0, 0, wc.hInstance, 0); Pump();
    HMODULE dll = LoadLibraryA("f4rhi.dll"); if (!dll) { printf("f4rhi.dll not loaded (%lu)\n", GetLastError()); return 2; }
    Create_t* create = (Create_t*)GetProcAddress(dll, "F4RHI_CreateDeviceAndSwapChain");
    F_Geometry = (Geometry_t*)GetProcAddress(dll, "F4RHI_Geometry"); F_Life = (Life_t*)GetProcAddress(dll, "F4RHI_GeometryLife"); F_Merge = (Merge_t*)GetProcAddress(dll, "F4RHI_MergeShape");
    F_Test = (Test_t*)GetProcAddress(dll, "F4RHI_HitchTest"); F_Ready = (Ready_t*)GetProcAddress(dll, "F4RHI_LoadReady");
    if (!create || !F_Geometry || !F_Life || !F_Merge || !F_Test || !F_Ready) { printf("exports missing\n"); return 2; }
    IDXGIFactory1* factory = 0; CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void**)&factory); IDXGIAdapter* adapter = 0; char want[64] = ""; GetEnvironmentVariableA("N11_TEST_ADAPTER", want, sizeof want); char picked[128] = "?";
    for (UINT i = 0; ; ++i) { IDXGIAdapter* a = 0; if (factory->EnumAdapters(i, &a) != S_OK) break; DXGI_ADAPTER_DESC d; a->GetDesc(&d); char name[128]; WideCharToMultiByte(CP_ACP, 0, d.Description, -1, name, sizeof name, 0, 0);
        if (!adapter && (!want[0] || strstr(name, want))) { adapter = a; strcpy(picked, name); } else a->Release(); }
    if (!adapter) { printf("no adapter named %s\n", want); return 2; }
    DXGI_SWAP_CHAIN_DESC d = {}; d.BufferCount = 2; d.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM; d.BufferDesc.Width = 640; d.BufferDesc.Height = 360; d.BufferDesc.RefreshRate.Numerator = 60; d.BufferDesc.RefreshRate.Denominator = 1;
    d.BufferUsage = 0x430; d.OutputWindow = w; d.SampleDesc.Count = 1; d.Windowed = 1; d.SwapEffect = DXGI_SWAP_EFFECT_DISCARD; d.Flags = 2;
    D3D_FEATURE_LEVEL level = (D3D_FEATURE_LEVEL)0x9100;
    if (FAILED(create(adapter, (D3D_DRIVER_TYPE)0, 0, 0, 0, 0, 7, &d, &sc, &dev, &level, &imm))) { printf("device not created\n"); return 2; }
    printf("hitch_test %s on %s\n", phase, picked);
    {   // a mesh the game keeps only on the GPU: the scene reads its buffers back (a read-back for each object that uses it)
        Proto p = g_protos[1]; p.vb = Take(0x50); p.ib = Take(0x50); memset(p.vb, 0, 0x50); memset(p.ib, 0, 0x50);
        D3D11_BUFFER_DESC bd = {}; bd.ByteWidth = p.verts * 12; bd.BindFlags = D3D11_BIND_VERTEX_BUFFER; D3D11_SUBRESOURCE_DATA sd = { p.v }; ID3D11Buffer* vb = 0; ID3D11Buffer* ib = 0; dev->CreateBuffer(&bd, &sd, &vb);
        bd.ByteWidth = p.tris * 6; bd.BindFlags = D3D11_BIND_INDEX_BUFFER; sd.pSysMem = p.idx; dev->CreateBuffer(&bd, &sd, &ib);
        *(void**)p.vb = vb; *(unsigned*)(p.vb + 0x34) = p.verts * 12; *(void**)p.ib = ib; *(unsigned*)(p.ib + 0x34) = p.tris * 6;
        g_protos.push_back(p);
    }
    float cam[3] = { kCam[0], kCam[1], kCam[2] }; F_Test(0, cam, 0);
    if (!MakeDrawState(30)) { printf("draw state not made\n"); return 2; }
    {   // the DLL's views are set up by their first use: one ray view on a depth buffer made as the game makes its own
        typedef int __stdcall RayView_t(ID3D11Texture2D*, ID3D11Texture2D*, const float*, const float*); RayView_t* rayView = (RayView_t*)GetProcAddress(dll, "F4RHI_RayView");
        D3D11_TEXTURE2D_DESC dd = {}; dd.Width = 640; dd.Height = 360; dd.MipLevels = 1; dd.ArraySize = 1; dd.Format = DXGI_FORMAT_R24G8_TYPELESS; dd.SampleDesc.Count = 1; dd.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        ID3D11Texture2D* depth = 0; ID3D11Texture2D* bb = 0; dev->CreateTexture2D(&dd, 0, &depth);
        // with HDR output (F4RHI_HDR) the back buffer the program sees is R16G16B16A16 float, onto which the DLL's debug views do not draw: the view is then
        // set up on an 8-bit texture of the program's own (the game's passes draw into its light targets and are not concerned)
        char hdr[16] = {}; const bool hdrOn = GetEnvironmentVariableA("F4RHI_HDR", hdr, sizeof hdr) && hdr[0] && strcmp(hdr, "0");
        if (hdrOn) { D3D11_TEXTURE2D_DESC cd = dd; cd.Format = DXGI_FORMAT_R8G8B8A8_UNORM; cd.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE; dev->CreateTexture2D(&cd, 0, &bb); }
        else sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb);
        const float ident[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }, forward[3] = { 0, 0, 1 };
        if (!rayView || !depth || !bb || rayView(depth, bb, ident, forward) != 1) { printf("the ray view could not be set up\n"); return 2; }
        g_rayView = rayView; g_depth0 = depth; bb->Release(); sc->Present(0, 0);
    }
    printf("  frame times are the main thread's work in a frame: the swap chain's own Present (held by the desktop for a windowed program) is left out\n");
    SetView(0, 0.6f, 1.0f);
    int frame = 0;

    if (!strcmp(phase, "burst") || !strcmp(phase, "hold")) {
        const bool hold = !strcmp(phase, "hold");
        const int nOld = ArgInt(argc, argv, "-old", 8000), nNew = ArgInt(argc, argv, "-new", 12000), frames = ArgInt(argc, argv, "-frames", 900);
        for (int i = 0; i < nOld; ++i) MakeObj(12000, i % 20 == 0, true);
        MakeBuffers(nOld); MakeTextures(300, 256);
        for (int p = 0; p < 20; ++p) DrawWith(p);   // the old cell's pipelines
        printf("  the old cell: %d geometries; settling\n", nOld);
        unsigned inScene = 0; { const int n = Settle(0xffffffffu, 400, &frame); BuildOut o = Build(); inScene = o.top; printf("  settled after %d frames: %u instances in the top-level structure, %u meshes\n", n, o.top, o.meshes); }
        for (int i = 0; i < 120; ++i) { Frame(frame++); RegisterViews(frame); Build(); }
        F_Test(8, 0, 0); F_Test(6, 0, 0);
        { int lag = ArgInt(argc, argv, "-lag", 0); if (lag > 0) { F_Test(17, &lag, 0); printf("  every build's list ends with %d copies of 64 MB: the GPU is kept behind the processor\n", lag); } }   // hitch-s1b
        Series all, build; int settled = -1; double settledMs = 0, burstStart = 0; unsigned topEnd = 0; const size_t firstNew = g_objs.size();
        double holdMs = 0; unsigned long long builtInHold = 0;
        for (int i = 0; i < frames; ++i) {
            const double t0 = NowMs(); if (i == 0) burstStart = t0;
            Frame(frame++);
            if (i == 0) {   // the old cell goes: its geometries destroyed, its buffers and textures released
                for (size_t k = 0; k < firstNew; ++k) KillObj(g_objs[k]);
                for (ID3D11Buffer* b : g_buffers) b->Release(); g_buffers.clear(); for (ID3D11Texture2D* t : g_textures) t->Release(); g_textures.clear();
            }
            if (i < 4) { for (int k = 0; k < nNew / 4; ++k) MakeObj(16000, k % 20 == 0, true); }   // the new cell, over four frames
            if (hold && i == 3) {   // the loading screen is still up: its thread presents and the game asks until the DLL says ready
                const double h0 = NowMs(); unsigned long long c0[8], c1[8]; F_Test(9, 0, c0);
                struct Ctx { volatile bool stop; } ctx = { false };
                HANDLE th = CreateThread(0, 0, [](void* p) -> DWORD { double ms = 12; while (!((Ctx*)p)->stop) { F_Test(7, &ms, 0); Sleep(8); } return 0; }, &ctx, 0, 0);
                int asks = 0; while (!F_Ready() && asks < 4000) { Sleep(8); ++asks; }
                ctx.stop = true; WaitForSingleObject(th, INFINITE); CloseHandle(th); F_Test(9, 0, c1);
                holdMs = NowMs() - h0; builtInHold = c1[0] - c0[0]; printf("  loading screen held %.2f s (%d questions): %llu structures built behind it\n", holdMs / 1000, asks, builtInHold);
                continue;   // (not a frame of the main thread)
            }
            if (i >= 4 && i < 34) MakeTextures(10, 512);   // 300 textures over half a second
            RegisterViews(frame);
            if (i >= 4 && i < 54) { DrawWith(100 + (i - 4) * 2); DrawWith(101 + (i - 4) * 2); }   // 100 pipelines first seen, two a frame
            for (int p = 0; p < 20; ++p) DrawWith(p);
            BuildOut o = Build(); build.Add(o.ms);
            const double pm = PresentMs(); Pump();
            const double ms = NowMs() - t0 - pm; all.Add(ms); topEnd = o.top;
            if (settled < 0 && i > 8 && !o.waiting && o.meshes >= (unsigned)nNew * 9 / 10) { unsigned long long c[8]; F_Test(9, 0, c); if (!c[3] && !c[4] && !c[5]) { settled = i; settledMs = NowMs() - burstStart; } }
        }
        size_t aliveNow = 0; for (Obj& o : g_objs) if (o.alive) ++aliveNow;
        printf("RESULT %s: %d frames after the cell change: longest %.1f ms, 99th percentile %.1f ms, median %.2f ms, %d frames of 25 ms or more (%d of 50 or more); every structure built after %d frames, %.2f s%s; scene build on the main thread: mean %.2f ms, longest %.1f ms; %u of %zu instances in the top-level structure at the end (%u before)\n",
            phase, (int)all.v.size(), all.Max(), all.Pct(0.99), all.Pct(0.5), all.Over(25), all.Over(50), settled, settledMs / 1000, settled < 0 ? " (NOT within the run)" : "", build.Mean(), build.Max(), topEnd, aliveNow, inScene);
        if (hold) printf("RESULT hold: the loading screen stayed %.2f s longer and %llu structures were built behind it\n", holdMs / 1000, builtInHold);
        printf("  the ten longest frames (ms): "); { std::vector<std::pair<double, int>> s; for (size_t i = 0; i < all.v.size(); ++i) s.push_back({ all.v[i], (int)i }); std::sort(s.begin(), s.end(), [](auto& a, auto& b) { return a.first > b.first; }); for (int i = 0; i < 10 && i < (int)s.size(); ++i) printf("%.1f (frame %d) ", s[i].first, s[i].second); } printf("\n");
        PrintBuckets(phase);
        { int none = 0; F_Test(17, &none, 0); F_Test(8, 0, 0); if (PrintChecks(phase)) return 1; }   // hitch-s1b
    }
    else if (!strcmp(phase, "garbage")) {
        // hitch-s1b: what a read through a freed or reused object can hand the scene, made on purpose: meshes of random
        // bytes, meshes of random (finite) positions with good indices, objects whose world transform is not one.
        const int n = ArgInt(argc, argv, "-n", 3000), bad = ArgInt(argc, argv, "-bad", 40), frames = ArgInt(argc, argv, "-frames", 120);
        for (int i = 0; i < n; ++i) MakeObj(12000, false, true);
        for (Obj& ob : g_objs) { ob.moving = false; ob.inView = true; }
        const int took = Settle(0xffffffffu, 600, &frame); BuildOut o = Build(); const unsigned full = o.top; printf("  %d geometries, settled after %d frames: %u in the top-level structure\n", n, took, full);
        const Proto base = g_protos[2];   // 1920 triangles
        auto withPositions = [&](int kind) {   // a prototype of its own: the same indices, other positions
            Proto p = base; p.v = (float*)Take(p.verts * 12); p.vb = Take(0x50); memset(p.vb, 0, 0x50); *(const void**)(p.vb + 8) = p.v; *(unsigned*)(p.vb + 0x34) = p.verts * 12;
            if (kind == 0) { unsigned* w = (unsigned*)p.v; for (unsigned i = 0; i < p.verts * 3; ++i) w[i] = Rnd() << 8 ^ Rnd(); }   // random bits: numbers of every size, some not numbers
            else for (unsigned i = 0; i < p.verts * 3; ++i) p.v[i] = (Rnd01() - 0.5f) * 20000;                                 // finite, each vertex anywhere in 20,000 units
            g_protos.push_back(p); return (int)g_protos.size() - 1; };
        auto place = [&](int proto) { const size_t k = MakeObj(3000, false, false); Obj& ob = g_objs[k]; ob.proto = proto; ob.inView = true; ob.moving = false;
            char* shape = *(char**)(ob.geo + 0x148); const Proto& p = g_protos[proto]; *(const void**)(shape + 8) = p.vb; *(const void**)(shape + 0x10) = p.ib; *(unsigned*)(ob.geo + 0x160) = p.tris; *(unsigned short*)(ob.geo + 0x164) = (unsigned short)p.verts; return k; };
        for (int i = 0; i < bad; ++i) { F_Life(g_objs[place(withPositions(0))].geo, 1); F_Life(g_objs[place(withPositions(1))].geo, 1); }
        for (int i = 0; i < bad; ++i) {   // a good mesh under a transform that is none: not a number, a scale of 1e30, rotation rows of 1e12
            const size_t k = place(2); float xf[16]; memcpy(xf, g_objs[k].geo + 0x70, 64);
            if (i % 3 == 0) { unsigned nan = 0x7fc00000u; memcpy(&xf[13], &nan, 4); } else if (i % 3 == 1) xf[15] = 1e30f; else { xf[0] = xf[5] = xf[10] = 1e12f; }
            memcpy(g_objs[k].geo + 0x70, xf, 64); F_Life(g_objs[k].geo, 1);
        }
        for (int i = 0; i < bad; ++i) {   // meshes kept only on the GPU whose buffers the game has released (their deletion is queued in the layer), or whose buffer pointer is no object at all
            Proto p = g_protos[1]; p.vb = Take(0x50); p.ib = Take(0x50); memset(p.vb, 0, 0x50); memset(p.ib, 0, 0x50);
            D3D11_BUFFER_DESC bd = {}; bd.ByteWidth = p.verts * 12; bd.BindFlags = D3D11_BIND_VERTEX_BUFFER; D3D11_SUBRESOURCE_DATA sd = { p.v }; ID3D11Buffer* vb = 0; ID3D11Buffer* ib = 0; dev->CreateBuffer(&bd, &sd, &vb);
            bd.ByteWidth = p.tris * 6; bd.BindFlags = D3D11_BIND_INDEX_BUFFER; sd.pSysMem = p.idx; dev->CreateBuffer(&bd, &sd, &ib);
            *(void**)p.vb = i & 1 ? (void*)Take(0x200) : (void*)vb; *(unsigned*)(p.vb + 0x34) = p.verts * 12; *(void**)p.ib = ib; *(unsigned*)(p.ib + 0x34) = p.tris * 6;
            if (vb) vb->Release(); if (ib) ib->Release();   // the game is done with them; the pointers stay in its object a moment longer
            g_protos.push_back(p); F_Life(g_objs[place((int)g_protos.size() - 1)].geo, 1);
        }
        unsigned topMax = 0; for (int i = 0; i < frames; ++i) { Frame(frame++); RegisterViews(frame); o = Build(); PresentMs(); if (o.top > topMax) topMax = o.top; }
        unsigned long long c[12] = {}; F_Test(16, 0, c); char lv[8] = "1"; GetEnvironmentVariableA("F4RHI_GEOCHECK", lv, sizeof lv); const int level = atoi(lv);
        const unsigned long long wantPos = level ? (unsigned long long)bad : 0, wantSoup = level >= 2 ? (unsigned long long)bad : 0; const unsigned mostTop = full + (level >= 2 ? 0 : level == 1 ? bad : bad * 3);
        const bool pass = c[8] >= (unsigned long long)bad && c[2] >= wantPos && c[3] >= wantSoup && (level ? c[5] > 0 : true) && topMax <= mostTop && (level < 2 || topMax == full);
        printf("RESULT garbage (F4RHI_GEOCHECK=%d): %d meshes of random bits, %d of random positions, %d objects under a transform that is none, registered for %d frames: refused for a position %llu, as random positions %llu, instance records left out %llu; %d meshes whose GPU buffers the game had released: not taken %llu times; most instances in the top-level structure %u (%u before the garbage) -> %s\n",
            level, bad, bad, bad, frames, c[2], c[3], c[5], bad, c[8], topMax, full, level == 0 ? "nothing refused, as expected with the check off" : pass ? (level >= 2 ? "PASS, none of it entered" : "PASS (level 1 lets finite random positions in; level 2 refuses them)") : "FAILED");
        if (PrintChecks(phase) || (level && !pass)) return 1;
    }
    else if (!strcmp(phase, "stress")) {
        const int n = ArgInt(argc, argv, "-n", 6000), nv = ArgInt(argc, argv, "-volatile", 3000), frames = ArgInt(argc, argv, "-frames", 1500);
        for (int i = 0; i < n; ++i) MakeObj(14000, i % 20 == 0, true);
        const size_t firstV = g_objs.size();
        for (int i = 0; i < nv; ++i) { const size_t k = MakeObj(14000, false, true); g_objs[k].inView = false; g_objs[k].moving = false; }   // only the feed and the scene's own keeping ever look at these
        const int took = Settle(0xffffffffu, 600, &frame); BuildOut o = Build(); printf("  %d geometries and %d that will come and go, settled after %d frames: %u in the top-level structure\n", n, nv, took, o.top);
        struct Ctx { volatile bool stop; size_t first; int count; unsigned long long cycles; } ctx = { false, firstV, nv, 0 };
        HANDLE th = CreateThread(0, 0, [](void* p) -> DWORD {
            Ctx& c = *(Ctx*)p; unsigned k = 0; char keep[0x190];
            while (!c.stop) {
                for (int b = 0; b < 200 && !c.stop; ++b, ++k) {
                    Obj& ob = g_objs[c.first + k % c.count]; memcpy(keep, ob.geo, 0x190);
                    F_Life(ob.geo, 0);                   // the destructor's first step: from here on nobody may read it
                    memset(ob.geo, 0xff, 0x190);          // freed and written over: a read now follows pointers to nowhere
                    for (volatile int spin = 0; spin < 200; ++spin) {}
                    memcpy(ob.geo + 8, keep + 8, 0x188); *(const void**)ob.geo = *(const void**)keep;   // the same kind of object made again at the address
                    F_Life(ob.geo, 1); ++c.cycles;
                }
                Sleep(1);
            }
            return 0; }, &ctx, 0, 0);
        Series all; unsigned topMin = ~0u, topMax = 0;
        for (int i = 0; i < frames; ++i) { const double t0 = NowMs(); Frame(frame++); RegisterViews(frame); o = Build(); const double pm = PresentMs(); Pump(); all.Add(NowMs() - t0 - pm); if (o.top < topMin) topMin = o.top; if (o.top > topMax) topMax = o.top; }
        ctx.stop = true; WaitForSingleObject(th, INFINITE); CloseHandle(th);
        unsigned long long g[6] = {}; F_Test(15, 0, g);
        printf("RESULT stress (guard %s): %d frames while another thread destroyed and remade geometries %llu times: reads left out because the geometry was destroyed %llu, destructors that waited for a reader %llu, guarded reads that FAULTED %llu; %u to %u instances in the top-level structure; longest frame %.1f ms, median %.2f ms -> %s\n",
            g[5] ? "on" : "OFF", frames, ctx.cycles, g[0], g[1], g[2], topMin, topMax, all.Max(), all.Pct(0.5), g[2] == 0 ? "PASS" : g[5] ? "FAILED" : "faults, as expected without the guard");
        if (PrintChecks(phase)) return 1;
        if (g[2] && g[5]) return 1;
    }
    else if (!strcmp(phase, "notes")) {
        for (int i = 0; i < 400; ++i) MakeObj(3000, false, true);
        const int took = Settle(0xffffffffu, 200, &frame);
        // n noted, d destroyed and written over, b made again there, t the feed's scan, T the same without the feed, x thrown away at a present, r the notes gone through; how many notes may be read
        static const struct { const char* steps; int read; } cases[] = { { "nr", 1 }, { "ntr", 1 }, { "ndr", 0 }, { "ndtr", 0 }, { "ndTr", 0 }, { "ndttr", 0 }, { "ndbr", 0 }, { "ndbtr", 0 }, { "ndbTr", 0 }, { "ndtbr", 0 }, { "ndtbtr", 0 }, { "ndtbdr", 0 }, { "ndtbdtr", 0 },
            { "ndbnr", 1 }, { "ndbntr", 1 }, { "ndbnTr", 1 }, { "ndtbnr", 1 }, { "ndTbnr", 1 }, { "ndtbntr", 1 }, { "nndtbnnr", 2 }, { "ndtbndbnr", 1 }, { "ndtbndtbntr", 1 }, { "ndtxbnr", 1 }, { "ndtrbnr", 1 }, { "ndbnrnr", 2 } };
        int bad = 0; std::string wrong;
        for (const auto& c : cases) {
            const size_t k = MakeObj(3000, false, true); g_objs[k].inView = g_objs[k].moving = false; char keep[0x190]; memcpy(keep, g_objs[k].geo, sizeof keep); void* q[2] = { g_objs[k].geo, keep };
            const int got = F_Test(22, (void*)c.steps, q); if (got != c.read) { ++bad; char t[80]; sprintf(t, " %s: %s%d instead of %d;", c.steps, got == -2 ? "A READ FAULTED, " : got == -1 ? "not on, " : "", got, c.read); wrong += t; } if (g_objs[k].geo[8] == (char)0xff) g_objs[k].alive = false;
            Frame(frame++); RegisterViews(frame); Build(); PresentMs(); Pump();
        }
        printf("RESULT notes: %zu orders of noting, destroying, making again, the scan and the reading, after %d frames: %d wrong%s%s -> %s\n", std::size(cases), took, bad, bad ? ":" : "", wrong.c_str(), bad ? "FAILED" : "PASS");
        if (PrintChecks(phase) || bad) return 1;
    }
    else if (!strcmp(phase, "moved")) {
        const int n = ArgInt(argc, argv, "-n", 4000), frames = ArgInt(argc, argv, "-frames", 300);
        for (int i = 0; i < n; ++i) MakeObj(14000, false, true);
        for (Obj& ob : g_objs) ob.moving = false;
        const int took = Settle(0xffffffffu, 600, &frame); BuildOut o = Build(); const unsigned full = o.top; printf("  %d geometries, settled after %d frames: %u in the top-level structure\n", n, took, full);
        unsigned long long g0[6] = {}, g1[6] = {}; F_Test(15, 0, g0); unsigned topMin = ~0u;
        for (int i = 0; i < frames; ++i) {
            for (Obj& ob : g_objs) { const float pad = (float)(i + 1); memcpy(ob.geo + 0x70 + 12, &pad, 4); memcpy(ob.geo + 0x70 + 28, &pad, 4); memcpy(ob.geo + 0x70 + 44, &pad, 4); }   // the three floats of a NiTransform nothing reads
            Frame(frame++); RegisterViews(frame); o = Build(); PresentMs(); if (o.top < topMin) topMin = o.top;
        }
        F_Test(15, 0, g1);
        printf("RESULT moved: %d frames with the padding of every world transform rewritten: %llu instances dropped as moved; fewest instances in the top-level structure %u of %u -> %s\n", frames, g1[3] - g0[3], topMin, full, g1[3] == g0[3] && topMin == full ? "PASS, none" : "dropped");
    }
    else if (!strcmp(phase, "skin")) {
        // hitch-s1d: skinned stand-ins given a new pose every frame (a refit in place each, a full build now and then),
        // beside statics that come and go (batched builds in the same list), and the scene traced every frame.
        // -change 1: a stand-in's vertex and index counts change under its key every 16 frames, as a re-made mesh's do.
        // -gaps 1: a fifth of them miss a few frames at a time. F4RHI_HitchTest op 19.
        const int n = ArgInt(argc, argv, "-n", 4000), frames = ArgInt(argc, argv, "-frames", 1500), skinned = ArgInt(argc, argv, "-skinned", 200), grid = ArgInt(argc, argv, "-grid", 24);
        const int churn = ArgInt(argc, argv, "-churn", 24), trace = ArgInt(argc, argv, "-trace", 1); const unsigned flags = (ArgInt(argc, argv, "-change", 1) ? 1u : 0u) | (ArgInt(argc, argv, "-gaps", 1) ? 2u : 0u);
        for (int i = 0; i < n; ++i) MakeObj(14000, i % 20 == 0, true);
        const int took = Settle(0xffffffffu, 600, &frame); BuildOut o = Build(); printf("  %d geometries, settled after %d frames: %u in the top-level structure\n", n, took, o.top);
        int failed = 0, traced = 0, traceFailed = 0; unsigned topMax = 0; size_t next = 0; const double t0 = NowMs();
        for (int i = 0; i < frames; ++i) {
            Frame(frame++);
            for (int k = 0; k < churn && next < g_objs.size(); ++k) KillObj(g_objs[next++]);
            for (int k = 0; k < churn; ++k) MakeObj(14000, k % 20 == 0, true);
            unsigned sk[4] = { (unsigned)skinned, (unsigned)grid, flags, (unsigned)i }; F_Test(19, sk, g_view.posAdjust);
            RegisterViews(frame); o = Build(); if (!o.top) ++failed; if (o.top > topMax) topMax = o.top;
            if (trace && g_rayView && g_depth0) { ID3D11Texture2D* bb = 0; sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb); if (bb) { ++traced; if (g_rayView(g_depth0, bb, g_view.viewProj, g_view.viewDir) != 1) ++traceFailed; bb->Release(); } }
            PresentMs(); Pump();
            if (dev->GetDeviceRemovedReason() != S_OK) { printf("RESULT skin: DEVICE LOST at frame %d (0x%08lx) -> FAILED\n", i, (unsigned long)dev->GetDeviceRemovedReason()); return 1; }
        }
        F_Test(8, 0, 0); unsigned long long c[8] = {}; F_Test(9, 0, c);
        printf("RESULT skin: %d frames in %.1f s, %d skinned stand-ins of %dx%d vertices (flags %u), %d statics made and %d destroyed a frame: builds without a top-level structure %d, traces %d (failed %d), most instances %u, structures built so far %llu; device %s\n",
            frames, (NowMs() - t0) / 1000, skinned, grid, grid, flags, churn, churn, failed, traced, traceFailed, topMax, c[0], dev->GetDeviceRemovedReason() == S_OK ? "alive -> PASS" : "LOST -> FAILED");
        if (PrintChecks(phase)) return 1;
        if (dev->GetDeviceRemovedReason() != S_OK) return 1;
    }
    else if (!strcmp(phase, "steady")) {
        const int n = ArgInt(argc, argv, "-n", 15000), frames = ArgInt(argc, argv, "-frames", 600);
        for (int i = 0; i < n; ++i) MakeObj(16000, i % 20 == 0, true);
        const int took = Settle(0xffffffffu, 600, &frame); BuildOut o = Build(); printf("  %d geometries, settled after %d frames: %u listed, %u in the top-level structure, %u meshes, %u waiting\n", n, took, o.listed, o.top, o.meshes, o.waiting);
        for (int i = 0; i < 200; ++i) { Frame(frame++); RegisterViews(frame); Build(); PresentMs(); }
        F_Test(6, 0, 0); Series build, all; unsigned top = 0; double pool[3] = {}; F_Test(11, 0, pool);
        for (int i = 0; i < frames; ++i) { const double t0 = NowMs(); Frame(frame++); RegisterViews(frame); o = Build(); build.Add(o.ms); top = o.top; const double pm = PresentMs(); Pump(); all.Add(NowMs() - t0 - pm); }
        printf("RESULT steady %d: %u instances in the top-level structure (%u listed): scene build call %.3f ms mean, %.3f median, %.3f 99th percentile, longest %.2f; whole frame of the stand-in game without the present %.2f ms mean\n", n, top, o.listed, build.Mean(), build.Pct(0.5), build.Pct(0.99), build.Max(), all.Mean());
        PrintBuckets("steady"); F_Test(11, 0, pool);
        printf("  steady: POOL %.0f helper thread(s): %.3f ms a frame inside the pool's chunks on all threads together (the main thread's share is in its buckets), %.3f ms a frame helpers spun waiting for a pass\n", pool[2], pool[0] / frames, pool[1] / frames);
    }
    else if (!strcmp(phase, "pso")) {
        // The pipeline cache across two runs. -part 1: 30 shaders x 10 blend states, two thirds of the combinations drawn
        // (the file then has them). -part 2: what the cache's threads make ahead, then EVERY combination drawn, one new
        // one a frame: how many did a draw still have to create, and what did the longest frame cost.
        // Shaders 25 to 29 are never drawn in part 1: only a pair list (-pairs 1 writes one, as devtools\pso_pairs.py
        // does from the game's package) can foresee their pipelines.
        const int part = ArgInt(argc, argv, "-part", 1); unsigned long long s[8] = {};
        if (ArgInt(argc, argv, "-pairs", 0)) { if (FILE* f = fopen("f4rhi_pso_pairs.txt", "wb")) { fprintf(f, "# hitch_test\n"); for (unsigned long long k : g_psKeys) fprintf(f, "%016llx %016llx\n", g_vsKey, k); fprintf(f, "%016llx %016llx\nnot a line\n", 0x1234ull, 0x5678ull); fclose(f); } } else remove("f4rhi_pso_pairs.txt");
        if (part == 2) { const bool spec = GetEnvironmentVariableA("F4RHI_PSOSPEC", 0, 0) != 0; const double w0 = NowMs();
            for (int i = 0; i < 3000; ++i) { PresentMs(); F_Test(12, 0, s); if (!s[6] && !s[7] && (!spec || i >= 300)) break; Sleep(10); }
            F_Test(12, 0, s); printf("  before the first draw: waited %.1f s; %llu made on speculation, %llu of the file's still to make\n", (NowMs() - w0) / 1000, s[3], s[7]); }
        Series all; int drawn = 0;
        for (int p = 0; p < 300; ++p) {
            if (part == 1 && ((p / 10 + p % 10) % 3 == 0 || p >= 250)) continue;
            const double t0 = NowMs(); Frame(frame++); DrawWith(p); ++drawn; const double pm = PresentMs(); all.Add(NowMs() - t0 - pm);
        }
        F_Test(12, 0, s);
        printf("RESULT pso part %d: %d pipelines drawn for the first time, one a frame: %llu created in a draw (%llu of them from the file's stored form), %llu taken ready from the file's threads, %llu taken from speculation (%llu made, %llu misses); longest frame %.1f ms, mean %.2f ms\n",
            part, drawn, s[0], s[1], s[2], s[4], s[3], s[5], all.Max(), all.Mean());
        Sleep(2600);   // (the cache's writer looks every two seconds)
    }
    else if (!strcmp(phase, "plan")) {
        // The first-launch pipeline plan (F4RHI_PSOPLAN, rhi\native\n11_plan.h).
        //  -part 1  (switch off) every test pipeline is drawn, so that the cache file describes it; the file is then
        //           written again as a plan (f4rhi_pso_plan.bin: the same descriptions, each shader by the hash of
        //           its bytecode). The caller deletes the cache file before part 2.
        //  -part 2  (switch on) presents until the plan is through (the present holds the picture meanwhile), then every
        //           pipeline is drawn: each must come from the plan's store, none may be a miss.
        //  -part 3  the same in a new process: nothing is left to compile.
        //  -shaders <file>  (part 2) the shaders of devtools\pso_scan.py testblob are created first, as the game creates
        //           its package at start-up, and nothing is drawn: the measurement with a real plan (F4RHI_PSOPLAN_FILE).
        const int part = ArgInt(argc, argv, "-part", 1); const char* blob = nullptr; for (int i = 2; i + 1 < argc; ++i) if (!strcmp(argv[i], "-shaders")) blob = argv[i + 1];
        if (part == 1) {
            for (int p = 0; p < 300; ++p) { Frame(frame++); DrawWith(p); PresentMs(); }
            Sleep(2600);   // (the cache's writer looks every two seconds)
            struct Rec { unsigned long long key, check; unsigned size, sum, kind, descSize; }; std::vector<unsigned char> file;
            if (FILE* f = fopen("f4rhi_pipelines.bin", "rb")) { fseek(f, 0, SEEK_END); file.resize((size_t)ftell(f)); fseek(f, 0, SEEK_SET); if (fread(file.data(), 1, file.size(), f) != file.size()) file.clear(); fclose(f); }
            std::vector<std::pair<unsigned long long, unsigned long long>> names; std::vector<unsigned char> body; unsigned count = 0;
            for (int pass = 0; pass < 2; ++pass) for (size_t at = 40; at + sizeof(Rec) <= file.size();) {
                Rec r; memcpy(&r, file.data() + at, sizeof r); const size_t padded = (size_t)r.descSize + ((r.size + 7) & ~7u); if (!r.size || at + sizeof r + padded > file.size()) break; unsigned char* b = file.data() + at + sizeof r;
                if (!pass && r.kind == 2) names.push_back({ r.key, Fnv(b, r.size) });
                if (pass && r.kind == 1 && r.descSize >= 576) {
                    for (int i = 0; i < 5; ++i) { unsigned long long k[2]; memcpy(k, b + 8 + 16 * i, 16); for (auto& n : names) if (k[0] && n.first == k[0]) { k[0] = n.second; break; } k[1] = 0; memcpy(b + 8 + 16 * i, k, 16); }
                    const unsigned head[2] = { r.descSize, 1 }; body.insert(body.end(), (const unsigned char*)head, (const unsigned char*)head + 8); body.insert(body.end(), b, b + r.descSize); ++count;
                }
                at += sizeof r + padded;
            }
            if (FILE* f = fopen("f4rhi_pso_plan.bin", "wb")) { const unsigned head[2] = { 1, count }; const unsigned long long zero[2] = {}; fwrite("F4PSOPL1", 1, 8, f); fwrite(head, 1, 8, f); fwrite(zero, 1, 16, f); fwrite(body.data(), 1, body.size(), f); fclose(f); }
            printf("RESULT plan part 1: %u pipelines of the cache file written as a plan (%zu shaders)\n", count, names.size());
            if (count < 200) { printf("FAIL: the cache file did not describe the pipelines drawn\n"); return 3; }
        } else {
            unsigned made = 0; const double c0 = NowMs();
            if (blob) {
                std::vector<unsigned char> all; if (FILE* f = fopen(blob, "rb")) { fseek(f, 0, SEEK_END); all.resize((size_t)ftell(f)); fseek(f, 0, SEEK_SET); if (fread(all.data(), 1, all.size(), f) != all.size()) all.clear(); fclose(f); }
                if (all.size() < 12 || memcmp(all.data(), "F4SHDRS1", 8)) { printf("%s is not a file of devtools\\pso_scan.py testblob\n", blob); return 2; }
                for (size_t at = 12; at + 8 <= all.size();) {
                    unsigned stage, size; memcpy(&stage, all.data() + at, 4); memcpy(&size, all.data() + at + 4, 4); const unsigned char* b = all.data() + at + 8; if (at + 8 + size > all.size()) break; at += 8 + (size_t)size; HRESULT hr = E_FAIL;
                    if (stage == 0) { ID3D11VertexShader* s = 0; hr = dev->CreateVertexShader(b, size, 0, &s); } else if (stage == 1) { ID3D11PixelShader* s = 0; hr = dev->CreatePixelShader(b, size, 0, &s); }
                    else if (stage == 2) { ID3D11HullShader* s = 0; hr = dev->CreateHullShader(b, size, 0, &s); } else if (stage == 3) { ID3D11DomainShader* s = 0; hr = dev->CreateDomainShader(b, size, 0, &s); }
                    else if (stage == 4) { ID3D11ComputeShader* s = 0; hr = dev->CreateComputeShader(b, size, 0, &s); }
                    if (SUCCEEDED(hr)) ++made;   // (kept until the process ends, as the game keeps its shaders)
                }
                printf("  %u shaders of the game's package created in %.1f s\n", made, (NowMs() - c0) / 1000);
            }
            unsigned long long s[8] = {}; const double w0 = NowMs(); double longest = 0; int presents = 0;
            for (;;) { const double p0 = NowMs(); sc->Present(0, 0); Pump(); const double took = NowMs() - p0; if (took > longest) longest = took; ++presents; F_Test(13, 0, s); if (s[6] && !s[0]) break; if (!s[6] && NowMs() - w0 > 20000) break; Sleep(10); }
            const double waited = (NowMs() - w0) / 1000;
            printf("  the plan: %llu entries; %llu compiled, %llu already there; %.1f s from the first present to its end (%d presents by the test, the longest %.1f s: the hold)\n", s[2], s[3], s[7], waited, presents, longest / 1000);
            if (!s[6]) { printf("FAIL: the plan never ran (F4RHI_PSOPLAN=1? a plan file?)\n"); return 3; }
            if (!blob) {
                Series all; for (int p = 0; p < 300; ++p) { const double t0 = NowMs(); Frame(frame++); DrawWith(p); const double pm = PresentMs(); all.Add(NowMs() - t0 - pm); }
                unsigned long long c[8] = {}; F_Test(13, 0, s); F_Test(12, 0, c);
                printf("RESULT plan part %d: %llu entries, %llu compiled ahead, %llu already in the store or the cache file; 300 draws of pipelines not drawn before in this run: %llu created from the plan's stored form, %llu taken ready from the cache file's threads, %llu misses; longest frame %.1f ms, mean %.2f ms\n",
                    part, s[2], s[3], s[7], s[4], c[2], s[5], all.Max(), all.Mean());
                const bool ok = part == 2 ? (s[3] == s[2] && s[4] == 300 && s[5] + 300 <= s[2]) : (s[3] == 0 && s[7] == s[2] && !s[5] && s[4] + c[2] >= 300);   // (part 2: a miss only for what was drawn before the plan was read, the start-up pipeline)
                printf("%s\n", ok ? "PASS" : "FAIL"); Sleep(2600); if (!ok) return 3;
            } else printf("RESULT plan real: %u shaders live; %llu entries, %llu compiled, %llu already there, %.1f s (see f4rhi.log for the rates)\n", made, s[2], s[3], s[7], waited);
        }
    }
    else if (!strcmp(phase, "same")) {
        const int n = ArgInt(argc, argv, "-n", 6000);
        for (int i = 0; i < n; ++i) MakeObj(14000, i % 20 == 0, true);
        for (int i = 1; i <= 400; ++i) {
            Frame(frame++); RegisterViews(frame);
            if (i == 250) { for (int k = 0; k < n / 4; ++k) KillObj(g_objs[k * 3]); for (int k = 0; k < n / 4; ++k) MakeObj(14000, k % 20 == 0, true); }
            BuildOut o = Build(); F_Test(8, 0, 0);
            {   // F4RHI_EMISSIVE_LIGHTS=1 (the script's "emit" configurations): the lights made of the glowing shapes, every frame (they come up over 45), with a light of the game beside every 11th object
                static std::vector<float> lamps; lamps.clear(); for (size_t k = 0; k < g_objs.size() && lamps.size() < 512 * 4; k += 11) { lamps.push_back(g_objs[k].pos[0] + 150); lamps.push_back(g_objs[k].pos[1]); lamps.push_back(g_objs[k].pos[2]); lamps.push_back(300); }
                unsigned long long in[3] = { lamps.size() / 4, (unsigned long long)(size_t)lamps.data(), (unsigned long long)i }, e[8] = {}; static unsigned long long worstNs = 0, sumNs = 0;
                if (F_Test(21, in, e) || e[1]) { if (i > 100) { sumNs += e[6]; if (e[6] > worstNs) worstNs = e[6]; }
                    if (i % 50 == 0) printf("EMISSIVE frame %d: %llu lights (%llu one-sided) of %llu shapes remembered, %llu with a lamp, %llu instances left out at hits, the lights as a set %016llx; EMISSIVETIME build %.4f ms mean, %.4f ms worst since frame 100\n", i, e[0], e[3], e[1], e[4], e[5], e[2], i > 100 ? sumNs / 1e6 / (i - 100) : 0.0, worstNs / 1e6); } }
            if (i % 50 == 0) { unsigned long long h[2] = {}; const int c = F_Test(4, 0, h); printf("SAME frame %d: %d instances, listed %u, meshes %u, records as a set %016llx, in their order %016llx\n", i, c, o.listed, o.meshes, h[0], h[1]);
                // the light classes: the glowing shapes the build collected, and 512 bare lights classed from them (one beside every 11th object, radius 300)
                static std::vector<float> probes; probes.clear(); for (size_t k = 0; k < g_objs.size() && probes.size() < 512 * 4; k += 11) { probes.push_back(g_objs[k].pos[0] + 150); probes.push_back(g_objs[k].pos[1]); probes.push_back(g_objs[k].pos[2]); probes.push_back(300); }
                unsigned long long in[2] = { probes.size() / 4, (unsigned long long)(size_t)probes.data() }, g[8] = {}; F_Test(20, in, g);
                printf("GLOW frame %d: %llu glowing shapes (known %llu), as a set %016llx; %llu bare lights: %llu fixture, %llu fill, %llu unknown, %llu effect, classes %016llx\n", i, g[0], g[1], g[2], in[0], g[5], g[7], g[4], g[6], g[3]); }
        }
    }
    else if (!strcmp(phase, "cull")) {
        const int n = ArgInt(argc, argv, "-n", 25000); const bool culling = GetEnvironmentVariableA("F4RHI_CASTERCULL", 0, 0) != 0;
        for (int i = 0; i < n; ++i) MakeObj(16000, false, true);
        for (Obj& o : g_objs) { o.moving = false; }
        const int took = Settle((unsigned)n, 900, &frame); BuildOut o = Build(); printf("  %d geometries, settled after %d frames: %u in the top-level structure, %u meshes\n", n, took, o.top, o.meshes);
        const unsigned full = o.top; std::vector<UINT> ids(n + 16); int missTotal = 0, reachMissTotal = 0; const float reach = 4000;
        std::vector<UINT> idOf(g_objs.size()); for (size_t k = 0; k < g_objs.size(); ++k) idOf[k] = (UINT)(((size_t)g_objs[k].geo >> 4) * 2654435761u) & 0xffffff;
        const float elev[4] = { 0.175f, 0.52f, 1.05f, 1.48f };   // 10, 30, 60, 85 degrees
        for (int e = 0; e < 4; ++e) {
            unsigned keptSum = 0; int miss = 0, reachMiss = 0, need = 0; Series ms;
            for (int y = 0; y < 8; ++y) {
                const float yaw = y * 0.785f; SetView(yaw, elev[e], 1.0f + e);
                Frame(frame++); RegisterViews(frame); o = Build(); F_Test(8, 0, 0);   // ONE build after the turn: what the first frame of a new direction holds
                UINT cap = (UINT)ids.size(); const int c = F_Test(3, &cap, ids.data()); std::unordered_set<UINT> in(ids.begin(), ids.begin() + c); keptSum += (unsigned)c;
                // visible points: inside the frustum, up to 20,000 units out. For each, the casters a ray toward the sun meets (by their bounds: more than the triangles would) and the casters within `reach`
                const float f[3] = { cosf(yaw), sinf(yaw), 0 }, r[3] = { sinf(yaw), -cosf(yaw), 0 }, ty = tanf(0.6f), tx = ty * 16 / 9;
                for (int s = 0; s < 1500; ++s) {
                    const float nx = Rnd01() * 2 - 1, ny = Rnd01() * 2 - 1, t = 10 + Rnd01() * Rnd01() * 20000;
                    const float p[3] = { kCam[0] + (f[0] + r[0] * nx * tx) * t, kCam[1] + (f[1] + r[1] * nx * tx) * t, kCam[2] + ny * ty * t };
                    for (size_t k = 0; k < g_objs.size(); ++k) {
                        const Obj& ob = g_objs[k]; const float d[3] = { ob.pos[0] - p[0], ob.pos[1] - p[1], ob.pos[2] - p[2] }; const float along = d[0] * g_view.toSun[0] + d[1] * g_view.toSun[1] + d[2] * g_view.toSun[2];
                        const float d2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], perp2 = d2 - along * along; const float rr = ob.radius * 0.9f;   // (the mesh's own bound: the sphere's radius less the bumps)
                        const bool shadows = along > -rr && perp2 < rr * rr, close = d2 < (reach * 0.9f) * (reach * 0.9f);
                        if (!shadows && !close) continue; ++need;
                        if (in.find(idOf[k]) == in.end()) { if (shadows) ++miss; else ++reachMiss; }
                    }
                }
                for (int k = 0; k < 12; ++k) { Frame(frame++); RegisterViews(frame); BuildOut b = Build(); ms.Add(b.ms); }
            }
            printf("RESULT cull, sun %2.0f degrees up: %u of %u instances in the top-level structure on average over 8 directions (%.0f%%); casters a visible point needs for the sun but not there: %d, within %0.f units but not there: %d (of %d needed); scene build call %.3f ms mean\n",
                elev[e] * 57.2958f, keptSum / 8, full, 100.0 * keptSum / 8 / full, miss, reach, reachMiss, need, ms.Mean());
            missTotal += miss; reachMissTotal += reachMiss;
        }
        printf("RESULT cull %s: %s\n", culling ? "on" : "off (the full scene: the reference)", missTotal + reachMissTotal == 0 ? "PASS, nothing needed was missing" : "FAILED");
        PrintBuckets("cull");
        if (missTotal + reachMissTotal) return 1;
    }
    else { printf("unknown phase %s\n", phase); return 2; }
    F_Test(8, 0, 0);
    printf("done\n");
    TerminateProcess(GetCurrentProcess(), 0);   // (no teardown: the worker threads of the DLL are not joined by this test)
    return 0;
}
