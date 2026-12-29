// The game keeps its draws as a list of commands and turns each into nine or more Direct3D 11 calls (AT(0x141d13a10)). In native Direct3D 12 mode
// the renderer module takes one packet for each instead (rhi/native/f4geo.h), and leaves the context as those calls would have left it.
// Included by patches.cpp. The offsets are those of the game's command list.
#include "../rhi/native/f4geo.h"
extern "C" { int __cdecl F4RHI_GeoBegin(const F4GeoRun* run); void __cdecl F4RHI_GeoDraw(const F4GeoDraw* draw); void __cdecl F4RHI_GeoEnd(void); }
namespace packets {
template <class T> T& At(void* p, size_t at) { return *(T*)((char*)p + at); }
struct Command {
    unsigned geometryBytes; unsigned char draws, textures, buffers, stencil; unsigned pixelBytes; int raster, depth; unsigned start[10], count[10], unused;
    char* dynamic; char* indices; void* more[2]; char data[1];
};
struct TextureUse { unsigned slot; void*** texture; void** samplers; };
struct BufferUse { char* buffer; unsigned char slot, stage, view; };
struct State { void* layout; char* vertices; char* indices; char* pixelConstants; void* blend; unsigned stride; };
static_assert(offsetof(Command, dynamic) == 0x68 && offsetof(Command, data) == 0x88 && sizeof(TextureUse) == 0x18 && sizeof(BufferUse) == 0x10, "the game's layout");

static void Wait(char* event) { WaitForSingleObjectEx(*(HANDLE*)event, INFINITE, FALSE); }
// A buffer another thread may still be filling: its request is moved forward, a pending copy carried out, and then waited for
static char* Ready(char* b, void* context)
{
    if (!b) return b;
    void* creator = At<void*>(Renderer(), 8); volatile unsigned& requests = At<volatile unsigned>(b, 0x44);
    if (requests) Fn<void(void*, void*, int)>(AT(0x141d48fb0))(creator, b, 0);
    while (At<volatile bool>(b, 0x4e)) Fn<void(void*, void*)>(AT(0x141d49f40))(creator, context);
    if (requests) Wait(At<char*>(b, 0x28));
    return b;
}
static void* View(const BufferUse& u, void* context)
{
    if (u.view == 1) return At<void*>(Ready(u.buffer, context), 0x18);
    if (u.view) return nullptr;
    volatile unsigned& requests = At<volatile unsigned>(u.buffer, 0x30);                      // a structured buffer
    if (requests) Fn<void(void*, void*, int)>(AT(0x141d48fb0))(At<void*>(Renderer(), 8), u.buffer, 1);
    if (requests) Wait(At<char*>(u.buffer, 0x28));
    return At<void*>(u.buffer, 8);
}
static void Clear(F4GeoDraw& p) { memset(&p, 0, offsetof(F4GeoDraw, res)); }

struct Run { char* state; void* context; char* thread; bool bones, geometry, indexed; int raster, depth; unsigned stencil; void* layout; void* blend; };

static void One(Run& r, Command& k)
{
    int drawn = 0; for (int i = 0; i < k.draws; ++i) drawn |= k.count[i]; if (!drawn) return;
    char* geometry = k.data + k.pixelBytes; auto* t = (TextureUse*)(geometry + k.geometryBytes); auto* b = (BufferUse*)(t + k.textures); State& s = *(State*)(b + k.buffers);
    F4GeoDraw p; Clear(p);
    if (r.bones) {   // half of the data are this frame's bones, half last frame's
        void*& bound = At<void*>(r.thread, 0x1b50); bound = At<void*>(r.thread, 8 + (k.pixelBytes >> 5) * 8);
        p.boneBytes = k.pixelBytes >> 1; p.bonesCur = k.data; p.bonesPrev = k.data + p.boneBytes; p.bonesPrevBuffer = (decltype(p.bonesPrevBuffer))bound;
    }
    if (r.geometry) { p.vsGeom = geometry; p.vsGeomBytes = k.geometryBytes; }
    if (s.pixelConstants) { if (At<volatile unsigned>(s.pixelConstants, 0x18)) Wait(At<char*>(s.pixelConstants, 0x10)); p.psGeom = At<decltype(p.psGeom)>(s.pixelConstants, 0); p.set |= F4GEO_SET_PS_B2; }
    for (int i = 0; i < k.textures; ++i) {
        if (p.texCount == 16) { F4RHI_GeoDraw(&p); Clear(p); }                                // more than one packet holds: a packet without draws goes ahead
        void** texture = *t[i].texture; auto& u = p.tex[p.texCount++]; u.slot = t[i].slot; u.srv = (decltype(u.srv))texture[0]; u.sampler = (decltype(u.sampler))t[i].samplers[At<unsigned char>(texture, 0x3c)];
    }
    for (int i = 0; i < k.buffers; ++i) {
        void* view = View(b[i], r.context); if (b[i].stage > 1) continue;
        if (p.resCount == 8) { F4RHI_GeoDraw(&p); Clear(p); }
        auto& u = p.res[p.resCount++]; u.srv = (decltype(u.srv))view; u.stage = b[i].stage; u.slot = b[i].slot;
    }
    if (s.blend != r.blend) { r.blend = s.blend; p.blend = (decltype(p.blend))s.blend; p.set |= F4GEO_SET_BLEND; }
    if (k.raster != r.raster) {
        r.raster = k.raster; p.set |= F4GEO_SET_RASTER;
        p.raster = (decltype(p.raster))(&G<void*>(AT(0x14609c8c0)))[((At<int>(r.state, 0xb8) * 3 + k.raster) * 9 + At<int>(r.state, 0xc0)) * 2 + At<int>(r.state, 0xc4)];
    }
    if (k.depth != r.depth || k.stencil != r.stencil) {
        r.depth = k.depth; r.stencil = k.stencil; p.stencilRef = k.stencil; p.set |= F4GEO_SET_DEPTH;
        p.depthStencil = (decltype(p.depthStencil))(&G<void*>(AT(0x14609bfb0)))[At<int>(r.state, 0xa8) * 39 + k.depth];
    }
    if (char* d = k.dynamic) {   // a shape the processor writes each frame: positions from a buffer of the frame, the rest from its own
        At<unsigned>(d, 0x174) = G<unsigned>(AT(0x146541f88)); char* shape = At<char*>(d, 0x148); char* frame = d + 0x1a0; const unsigned bytes = At<unsigned>(d, 0x170);
        void* to = Fn<void*(void*, void*, void*, void*, unsigned)>(AT(0x141d0c960))(&G<char>(AT(0x1461e0900)), d, shape, frame, 0);
        memcpy(to, Fn<const void*(void*)>(AT(0x141bc3460))(d), bytes); Fn<void(void*)>(AT(0x141bc3490))(d);
        void* moving = At<void*>(frame, 0); (*(void (***)(void*, void*, unsigned))r.context)[0x78 / 8](r.context, moving, 0);   // Unmap
        char* fixed = Ready(At<char*>(shape, 8), r.context); const uint64_t layout = At<uint64_t>(shape, 0);
        p.vb0 = At<decltype(p.vb0)>(fixed, 0); p.vbStride0 = (unsigned)(layout << 2) & 0x3c; p.vbOffset0 = At<unsigned>(fixed, 0x48);
        p.vb1 = (decltype(p.vb1))moving; p.vbStride1 = (unsigned)(layout >> 2) & 0x3c; p.vbOffset1 = At<unsigned>(frame, 8);
    } else if (r.indexed) { char* v = Ready(s.vertices, r.context); p.vb0 = At<decltype(p.vb0)>(v, 0); p.vbStride0 = s.stride; p.vbOffset0 = At<unsigned>(v, 0x48); }
    if (r.indexed) {
        if (s.layout != r.layout) { r.layout = s.layout; p.inputLayout = (decltype(p.inputLayout))s.layout; p.set |= F4GEO_SET_LAYOUT; }
        char* i = k.indices ? k.indices : Ready(s.indices, r.context);
        p.ib = At<decltype(p.ib)>(i, 0); p.ibFormat = 57 /* DXGI_FORMAT_R16_UINT */; p.ibOffset = At<unsigned>(i, 0x48); p.set |= F4GEO_SET_IB; p.startIndex = k.start;
    } else { r.layout = nullptr; p.set |= F4GEO_SET_IB | F4GEO_SET_LAYOUT; }                   // neither: the empty pointers
    p.drawCount = k.draws; p.indexCount = k.count;
    F4RHI_GeoDraw(&p);
}
}   // namespace packets

static const float kBlendFactor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
MID(DrawCommands)   // before the game's loop. rsi: the renderer's state; r15: the first command (1.11.240: r15 and rsi)
{
    using namespace packets; char* tls = (char*)GameTls(); char* state = (char*)VER(c.rsi, c.r15);
    Run r = { state, At<void*>(tls, 0xb18), At<char*>(tls, 0xb20), c.sp<void*>(0x38) != nullptr, c.sp<void*>(VER(0x50, 0x48)) != nullptr, At<bool>(state, 0x2a), At<int>(state, 0xbc), At<int>(state, 0xac), At<unsigned>(state, 0xb4), nullptr, nullptr };
    F4GeoRun run; run.version = 1; run.indexed = r.indexed ? 1 : 0; run.context = (decltype(run.context))r.context; run.blendFactor = kBlendFactor;
    if (!F4RHI_GeoBegin(&run)) return;                                                         // not in this mode: the game's own loop
    Command** list = c.bp<Command**>(VER(0xa8, 0xb8)); for (Command* k = *list; k; k = *++list) { _mm_prefetch((const char*)list[1], _MM_HINT_T0); One(r, *k); }
    F4RHI_GeoEnd();
    c.bp<int>(VER(0xb0, 0xc0)) = r.raster; c.bp<int>(VER(0xb8, 0xc8)) = r.depth; c.sp<unsigned>(0x30) = r.stencil; VER(c.r15, c.rsi) = 0; c.Goto(AT(0x141d143a3));   // where the loop ends
}
