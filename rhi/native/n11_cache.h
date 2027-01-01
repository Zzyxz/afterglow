// Native mode: pipeline states kept on disk between runs. See n11_core.h.
//
// Creating a pipeline state the driver has not seen costs milliseconds, in the middle of the draw that first needs it.
// With a cache file (N11_SetPipelineCache) every pipeline state made is also written to disk in the driver's own
// serialized form (ID3D12PipelineState::GetCachedBlob), and the next run hands that form back at creation.
//
// The file: a header naming the adapter and its driver version, then records, appended. A pipeline record is
// { key, check, size, sum, kind, descSize } + description + blob; it is found by a hash of what the pipeline is made of
// (shader bytecode checksums, input layout, the three state descriptions, formats), never of numbers handed out during a
// run. The description (StoredPipeline) says the same in full, naming each shader by a hash of its bytecode, and each
// shader's bytecode is in the file once, in a record of its own ahead of the first pipeline that uses it. The file is read
// once, whole, when the device is created. A file written for another adapter or driver, or one the driver refuses a
// blob of, is dropped and started again; a record cut short by the end of the process ends the reading there and is
// overwritten. All writing happens on a thread of its own: a draw never waits for the disk.
//
// Created ahead (Prebuild): with description and bytecode in the file a pipeline can be made without the game's shader
// objects. Right after the file is read, a few threads create every pipeline in it; the draw that first needs one then
// finds it made (TakeAhead) instead of paying for the creation, about 0.1 ms each even from a stored blob. A pipeline the
// caller asks for before a thread got to it is made by the caller as before, and the threads leave it alone.
#pragma once
#include "n11_core.h"
#include <unordered_set>

namespace n11 {

// Changes with the file layout and with anything every pipeline depends on that is not in its key (the root signatures).
enum { kPipelineCacheVersion = 4 };   // 3: the graphics root signature has the pixel shader's unordered-access views as parameter 31. 4: records carry descriptions, shaders have records

struct KeyHash {
    UINT64 a = 0x9e3779b97f4a7c15ull, b = 0xc2b2ae3d27d4eb4full;
    void Add(UINT64 v) { a = (a ^ v) * 0xff51afd7ed558ccdull; a ^= a >> 32; b = (b ^ v) * 0xc4ceb9fe1a85ec53ull; b ^= b >> 29; }
    void AddBytes(const void* p, size_t n) { const unsigned char* c = static_cast<const unsigned char*>(p); Add(n); for (size_t i = 0; i < n; i += 8) { UINT64 v = 0; memcpy(&v, c + i, n - i < 8 ? n - i : 8); Add(v); } }
    // Bytecode: a DXBC container carries a 128-bit checksum of its contents. A container with a DXIL part (a replacement
    // shader, n11_dxil.h) has the same magic, but what stands in that field is the validator's hash, which is zero or a
    // fixed value for a blob that was not signed: every byte of such a container is hashed.
    static bool HasDxil(const unsigned char* c, SIZE_T n)
    {
        if (n < 32) return false; UINT chunks; memcpy(&chunks, c + 28, 4);
        for (UINT i = 0; i < chunks && 32 + ((SIZE_T)i + 1) * 4 <= n; ++i) { UINT off; memcpy(&off, c + 32 + (SIZE_T)i * 4, 4); if ((SIZE_T)off + 8 <= n && memcmp(c + off, "DXIL", 4) == 0) return true; }
        return false;
    }
    void AddShader(const D3D12_SHADER_BYTECODE& s)
    {
        const unsigned char* c = static_cast<const unsigned char*>(s.pShaderBytecode); Add(s.BytecodeLength);
        if (c && s.BytecodeLength >= 20 && memcmp(c, "DXBC", 4) == 0 && !HasDxil(c, s.BytecodeLength)) AddBytes(c + 4, 16); else if (c) AddBytes(c, s.BytecodeLength);
    }
};
// What a graphics pipeline is made of, as two independent 64-bit hashes (the second one is checked when a record is found).
// A see-through layer drawn exactly on a surface that is there already (a tattoo of LooksMenu on the skin: the same mesh once more) passes the depth test by a tie. Two vertex shaders,
// or one compiled into two pipelines, may put the same point a last digit apart, and then whole triangles and 8 x 8 tiles of the layer are lost, others at every angle. Such a layer is
// moved towards the eye by a few of the depth buffer's last digits: at 200 units from the eye 0.003 of a unit. F4RHI_TIEBIAS=0: not.
inline void TieBias(D3D12_GRAPHICS_PIPELINE_STATE_DESC& p)
{
    static const bool on = [] { char e[4]; return !(GetEnvironmentVariableA("F4RHI_TIEBIAS", e, sizeof e) && e[0] == '0'); }();
    if (on && p.BlendState.RenderTarget[0].BlendEnable && p.DepthStencilState.DepthEnable && p.DepthStencilState.DepthFunc == D3D12_COMPARISON_FUNC_LESS_EQUAL && !p.RasterizerState.DepthBias && p.RasterizerState.SlopeScaledDepthBias == 0) {
        p.RasterizerState.DepthBias = -16; p.RasterizerState.SlopeScaledDepthBias = -0.01f; }
}
inline void StableKey(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& p, UINT64 out[2])
{
    KeyHash h; h.Add(kPipelineCacheVersion); h.AddShader(p.VS); h.AddShader(p.PS); h.AddShader(p.HS); h.AddShader(p.DS); h.AddShader(p.GS);
    h.Add(p.InputLayout.NumElements);
    for (UINT i = 0; i < p.InputLayout.NumElements; ++i) {
        const D3D12_INPUT_ELEMENT_DESC& e = p.InputLayout.pInputElementDescs[i]; h.AddBytes(e.SemanticName, e.SemanticName ? strlen(e.SemanticName) : 0);
        h.Add(e.SemanticIndex); h.Add((UINT64)e.Format); h.Add(e.InputSlot); h.Add(e.AlignedByteOffset); h.Add((UINT64)e.InputSlotClass); h.Add(e.InstanceDataStepRate);
    }
    h.Add((UINT64)p.BlendState.AlphaToCoverageEnable | (UINT64)p.BlendState.IndependentBlendEnable << 1);
    for (const D3D12_RENDER_TARGET_BLEND_DESC& t : p.BlendState.RenderTarget) {
        h.Add((UINT64)t.BlendEnable | (UINT64)t.LogicOpEnable << 1 | (UINT64)t.SrcBlend << 8 | (UINT64)t.DestBlend << 16 | (UINT64)t.BlendOp << 24 | (UINT64)t.SrcBlendAlpha << 32 | (UINT64)t.DestBlendAlpha << 40 | (UINT64)t.BlendOpAlpha << 48 | (UINT64)t.LogicOp << 56);
        h.Add(t.RenderTargetWriteMask);
    }
    h.Add(p.SampleMask);
    const D3D12_RASTERIZER_DESC& r = p.RasterizerState; UINT bits[2]; memcpy(&bits[0], &r.DepthBiasClamp, 4); memcpy(&bits[1], &r.SlopeScaledDepthBias, 4);
    h.Add((UINT64)r.FillMode | (UINT64)r.CullMode << 8 | (UINT64)r.FrontCounterClockwise << 16 | (UINT64)r.DepthClipEnable << 17 | (UINT64)r.MultisampleEnable << 18 | (UINT64)r.AntialiasedLineEnable << 19 | (UINT64)r.ConservativeRaster << 20 | (UINT64)r.ForcedSampleCount << 32);
    h.Add((UINT64)(UINT)r.DepthBias); h.Add((UINT64)bits[0] | (UINT64)bits[1] << 32);
    const D3D12_DEPTH_STENCIL_DESC& d = p.DepthStencilState;
    h.Add((UINT64)d.DepthEnable | (UINT64)d.DepthWriteMask << 1 | (UINT64)d.DepthFunc << 8 | (UINT64)d.StencilEnable << 16 | (UINT64)d.StencilReadMask << 24 | (UINT64)d.StencilWriteMask << 32);
    for (const D3D12_DEPTH_STENCILOP_DESC* f : { &d.FrontFace, &d.BackFace }) h.Add((UINT64)f->StencilFailOp | (UINT64)f->StencilDepthFailOp << 8 | (UINT64)f->StencilPassOp << 16 | (UINT64)f->StencilFunc << 24);
    h.Add((UINT64)p.IBStripCutValue | (UINT64)p.PrimitiveTopologyType << 8 | (UINT64)p.NumRenderTargets << 16 | (UINT64)p.SampleDesc.Count << 24 | (UINT64)p.SampleDesc.Quality << 32);
    for (DXGI_FORMAT f : p.RTVFormats) h.Add((UINT64)f);
    h.Add((UINT64)p.DSVFormat);
    out[0] = h.a; out[1] = h.b;
}
inline void StableKey(const D3D12_COMPUTE_PIPELINE_STATE_DESC& p, UINT64 out[2]) { KeyHash h; h.Add(kPipelineCacheVersion); h.Add(0x636f6d70757465ull); h.AddShader(p.CS); out[0] = h.a; out[1] = h.b; }

// A shader in the file: two independent hashes of its bytecode (both zero: no shader).
inline void ShaderKeyOf(const D3D12_SHADER_BYTECODE& s, UINT64 out[2]) { out[0] = out[1] = 0; if (!s.pShaderBytecode || !s.BytecodeLength) return; KeyHash h; h.Add(0x736861646572ull); h.AddShader(s); out[0] = h.a; out[1] = h.b; if (!out[0]) out[0] = 1; }
// What a pipeline is made of, as stored: enough to create it again with nothing but the shader records.
struct StoredElement { char name[32]; UINT32 semanticIndex, format, slot, offset, slotClass, stepRate; };
struct StoredPipeline {
    UINT32 compute, elements;                 // compute: 1 for a compute pipeline (only shader[0] is used). Then `elements` StoredElement follow
    UINT64 shader[5][2];                      // vertex, pixel, hull, domain, geometry
    UINT32 sampleMask, stripCut, topologyType, targets, dsvFormat, sampleCount, sampleQuality, reserved;
    UINT32 rtvFormats[8];
    D3D12_BLEND_DESC blend; D3D12_RASTERIZER_DESC raster; D3D12_DEPTH_STENCIL_DESC depth;
};
static_assert(sizeof(StoredPipeline) % 8 == 0 && sizeof(StoredElement) % 8 == 0, "records are padded to 8 bytes");

struct PipelineCache {
    struct Header { char magic[8]; UINT32 version, vendor, device, subsystem, revision, reserved; UINT64 driver; };
    enum { kPipelineRecord = 1, kShaderRecord = 2 };
    struct Record { UINT64 key, check; UINT32 size, sum, kind, descSize; };   // then `descSize` bytes (a multiple of 8), then `size` bytes padded with zeros to a multiple of 8; sum covers both
    struct Entry { UINT64 check; const unsigned char* bytes; UINT32 size; const unsigned char* desc; UINT32 descSize; };
    struct StoredShader { UINT64 key[2]; std::vector<unsigned char> bytes; };
    struct Pending { UINT64 key, check; ComPtr<ID3D12PipelineState> pso; std::vector<unsigned char> desc; std::vector<StoredShader> shaders; };   // shaders: those the file does not have yet
    // Open / Close / Find / Reject / Add are called with the device's pipeline lock held. `lock` is for what the writer
    // thread shares: the queue and the flags.
    bool active = false; std::wstring path; Header header = {};
    std::vector<unsigned char> file; std::unordered_map<UINT64, Entry> index;   // the file as read, and where each record's blob is in it
    std::mutex lock; std::vector<Pending> queue; UINT64 validEnd = 0; bool restart = false, stop = false, flushing = false;   // validEnd: where the next record goes; restart: start the file again
    HANDLE wake = nullptr, idle = nullptr, thread = nullptr;
    long loaded = 0, stored = 0; double loadedMs = 0;   // pipelines made from the file (and the time that took), records written
    std::unordered_map<UINT64, Entry> shaders;          // the shader records of the file as read
    std::unordered_map<UINT64, UINT64> shaderKnown;     // shaders the file has or will have (queued), key -> check
    // ---- pipelines created ahead ----
    // One entry per pipeline record that has a description; the table itself does not change once the threads run.
    // state: 0 nobody has started on it, 1 a thread is creating it, 2 created (pso), 3 not to be created ahead (the
    // caller took it or made it itself, a shader record is missing, or the driver refused it).
    struct Ahead { ComPtr<ID3D12PipelineState> pso; int state = 0; };
    std::mutex aheadLock; std::unordered_map<UINT64, Ahead> ahead; std::vector<UINT64> aheadOrder; std::atomic<size_t> aheadNext{ 0 }; std::atomic<bool> aheadStop{ false };
    std::vector<HANDLE> aheadThreads; std::atomic<long> aheadRunning{ 0 }; ID3D12Device* aheadDevice = nullptr; ID3D12RootSignature* aheadRoots[2] = {};
    mutable std::atomic<long> aheadOld{ 0 };   // described by another version of this DLL: nobody asks for them
    long aheadMade = 0, aheadFailed = 0, aheadUsed = 0; LARGE_INTEGER aheadStart = {};   // (aheadLock)
    // ---- hitch: pipelines created on speculation (F4RHI_PSOSPEC=N, docs/port/hitches.md) ----
    // After the file's own pipelines the same threads create up to N that no run has asked for: a set of shaders and
    // input layout the file has, with a state (blend, rasterizer, depth, formats, topology) the file has only with
    // other shaders of the same family (the same vertex shader, or the same pixel shader). The draw that first needs
    // one finds it made (TakeSpec) and it goes to the file like any other. One never asked for costs its compile time
    // on a below-normal thread and its memory until the device goes; it is not written to the file.
    struct Spec { ComPtr<ID3D12PipelineState> pso; };
    struct SpecPlan { std::vector<unsigned char> desc; UINT32 weight; };
    // What the plan was made from, kept to say why a draw's pipeline was not foreseen (WhyMissed) and to plan the
    // pairs of live shaders (SpeculatePairs). Device's pipeline lock.
    struct SpecSet { const unsigned char* desc = nullptr; UINT32 descSize = 0; std::unordered_set<UINT64> states; UINT64 family[2] = {}; };
    struct SpecState { const unsigned char* desc = nullptr; UINT32 count = 0; };
    bool specOn = false; size_t specMost = 0;
    std::unordered_map<UINT64, SpecSet> specSets; std::unordered_map<UINT64, std::unordered_map<UINT64, SpecState>> specFamilies; std::unordered_set<UINT64> specPlanned;
    std::unordered_map<UINT64, std::vector<const unsigned char*>> specLayouts;   // vertex shader's family -> one description for each input layout it was seen with
    std::unordered_map<UINT64, Entry> specShaders;                               // bytecode of live shaders the file has no record of (the pairs' threads only)
    std::vector<SpecPlan> pairPlan; std::atomic<size_t> pairNext{ 0 }; std::vector<HANDLE> pairThreads; std::atomic<long> pairRunning{ 0 }; LARGE_INTEGER pairStart = {};
    long missWhy[5] = {}, missSaid = 0;
    struct LiveShader { UINT64 key[2]; const unsigned char* bytes; UINT32 size; };
    struct LivePair { LiveShader s[5]; };   // vertex, pixel, hull, domain, geometry as a pipeline would hold them (key 0: none)
    void SpeculatePairs(const std::vector<LivePair>& pairs);
    static DWORD WINAPI PairWorker(void* p);
    void SpecRun(std::vector<SpecPlan>& plan, std::atomic<size_t>& next, bool live, LARGE_INTEGER start);
    static bool SpecSplit(const unsigned char* desc, UINT32 size, UINT64* shadersKey, UINT64* stateKey, UINT64 family[2], UINT64* layoutKey = nullptr)
    {
        StoredPipeline s; memcpy(&s, desc, sizeof s); if (s.compute || s.elements > 64 || size < sizeof s + (size_t)s.elements * sizeof(StoredElement)) return false;
        KeyHash a; a.AddBytes(s.shader, sizeof s.shader); a.AddBytes(desc + sizeof s, (size_t)s.elements * sizeof(StoredElement)); *shadersKey = a.a;
        if (layoutKey) { KeyHash l; l.AddBytes(desc + sizeof s, (size_t)s.elements * sizeof(StoredElement)); *layoutKey = l.a; }
        family[0] = s.shader[0][0] ^ 0x7673ull; family[1] = s.shader[1][0] ? s.shader[1][0] ^ 0x7073ull : 0;
        memset(s.shader, 0, sizeof s.shader); s.elements = 0; KeyHash b; b.AddBytes(&s, sizeof s); *stateKey = b.a; return true;
    }
    // A draw needed a pipeline that neither the file nor a speculation had: which part of it was not foreseen.
    // 0 planned but not made yet (the order, the cap or the time), 1 its state is new to the shaders' family (the state
    // rules or a scan of the game's data would have to give it), 2 its shaders were never seen together (the pair list),
    // 3 its vertex shader was never seen: no input layout known (a scan of the meshes), 4 not a pipeline that is described.
    int WhyMissed(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& p)
    {
        std::vector<unsigned char> d; UINT64 sk, xk, fam[2]; if (!Describe(p, d) || !SpecSplit(d.data(), (UINT32)d.size(), &sk, &xk, fam)) return 4;
        if (specPlanned.count(sk * 0x9e3779b97f4a7c15ull ^ xk)) return 0;
        if (specSets.count(sk)) return 1;
        return specFamilies.count(fam[0]) ? 2 : 3;
    }
    std::vector<SpecPlan> specPlan; std::atomic<size_t> specNext{ 0 }; std::atomic<long> specLeft{ 0 }, aheadLeft{ 0 }, aheadPhase{ 0 };   // specLeft / aheadLeft: not yet looked at by a thread
    std::unordered_map<UINT64, std::pair<UINT64, Spec>> spec;   // key -> (check, pipeline); aheadLock
    long specMade = 0, specFailed = 0, specTwice = 0, specUsed = 0, specMissed = 0; double specMs = 0, specCapMs = 0;   // specMissed: pipelines of this run that neither the file nor a speculation had (aheadLock)
    void Speculate(size_t most);
    bool CreateSpec(const std::vector<unsigned char>& desc, ID3D12PipelineState** out, UINT64 key[2], bool live) const;
    bool SpecOn() const { return specOn; }
    ComPtr<ID3D12PipelineState> TakeSpec(const UINT64 key[2])
    {
        ComPtr<ID3D12PipelineState> got; if (!specOn) return got;
        std::lock_guard<std::mutex> hold(aheadLock); auto it = spec.find(key[0]);
        if (it != spec.end() && it->second.first == key[1] && it->second.second.pso) { got.Swap(it->second.second.pso); ++specUsed; }
        return got;
    }
    bool SpecReady(const UINT64 key[2]) { if (!specOn) return false; std::lock_guard<std::mutex> hold(aheadLock); auto it = spec.find(key[0]); return it != spec.end() && it->second.first == key[1] && it->second.second.pso; }
    void SpecMiss(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& p, const UINT64 key[2])
    {
        if (!specOn) return; const int why = WhyMissed(p); static const char* const text[5] = { "planned, not made yet", "state new to its shaders' family", "shaders never seen together", "vertex shader never seen (no input layout known)", "not described" };
        { std::lock_guard<std::mutex> hold(aheadLock); ++specMissed; ++missWhy[why]; }
        if (missSaid++ < 200) Log("native: pipeline cache: miss %016llx: %s", key[0], text[why]);
    }
    // What the threads still have to look at: the file's own pipelines (not the speculative ones).
    long AheadLeft() const { return aheadThreads.empty() ? 0 : aheadLeft.load(std::memory_order_relaxed); }

    void Open(const wchar_t* file_, IDXGIAdapter* adapter, UINT32 tag = 0);   // tag: Header::reserved (the shader package the file belongs to; 0: none)
    void Close();
    // Right after Open of a file with nothing in it: takes over the descriptions and shaders (not the blobs) of another cache
    // file of this adapter and driver, one made with another root signature or shader package. Prebuild then compiles them on
    // its threads and they go to this file, so that a changed package does not bring the first run's hitches back.
    void Inherit(const wchar_t* from);
    bool inherited = false; std::unordered_set<UINT64> inheritedShaders;   // the second: written to this file already (aheadLock)
    void Prebuild(ID3D12Device* device, ID3D12RootSignature* graphics, ID3D12RootSignature* compute);
    void StopAhead();
    static DWORD WINAPI AheadWorker(void* p);
    bool CreateStored(const Entry& e, ID3D12PipelineState** out) const;
    // The pipeline with this key if a thread has created it; otherwise null, and no thread will create it from now on.
    ComPtr<ID3D12PipelineState> TakeAhead(const UINT64 key[2])
    {
        ComPtr<ID3D12PipelineState> got; if (ahead.empty()) return got;
        auto e = index.find(key[0]); if (e == index.end() || e->second.check != key[1]) return got;
        std::lock_guard<std::mutex> hold(aheadLock); auto it = ahead.find(key[0]); if (it == ahead.end()) return got;
        if (it->second.state == 2) { got.Swap(it->second.pso); ++aheadUsed; }
        it->second.state = 3; return got;
    }
    bool Find(const UINT64 key[2], D3D12_CACHED_PIPELINE_STATE* out) const
    {
        auto it = index.find(key[0]); if (it == index.end() || it->second.check != key[1] || !it->second.size) return false;   // (no size: inherited, there is no blob)
        out->pCachedBlob = it->second.bytes; out->CachedBlobSizeInBytes = it->second.size; return true;
    }
    // The driver would not take a blob from the file: nothing in it is trusted any more.
    void Reject(HRESULT hr)
    {
        Log("native: pipeline cache: the driver refused a stored pipeline (0x%08lx); the file is started again", (unsigned long)hr);
        StopAhead();   // the threads read the file's memory
        index.clear(); shaders.clear(); shaderKnown.clear(); file.clear(); file.shrink_to_fit(); std::lock_guard<std::mutex> hold(lock); restart = true; queue.clear(); if (wake) SetEvent(wake);
    }
    static bool Describe(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& p, std::vector<unsigned char>& out);
    // One of `graphics` and `compute` is the description the pipeline was created from.
    void Add(const UINT64 key[2], ID3D12PipelineState* pso, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* graphics, const D3D12_COMPUTE_PIPELINE_STATE_DESC* compute)
    {
        if (!thread) return;
        Pending p; p.key = key[0]; p.check = key[1]; p.pso = pso; D3D12_SHADER_BYTECODE code[5] = {}; bool described;
        if (graphics) { code[0] = graphics->VS; code[1] = graphics->PS; code[2] = graphics->HS; code[3] = graphics->DS; code[4] = graphics->GS; described = Describe(*graphics, p.desc); }
        else { code[0] = compute->CS; StoredPipeline s; memset(&s, 0, sizeof s); s.compute = 1; ShaderKeyOf(compute->CS, s.shader[0]); p.desc.assign((const unsigned char*)&s, (const unsigned char*)&s + sizeof s); described = true; }
        if (described) for (const D3D12_SHADER_BYTECODE& c : code) {   // a shader goes to the file with the first pipeline that uses it
            UINT64 k[2]; ShaderKeyOf(c, k); if (!k[0] || shaderKnown.count(k[0])) continue;
            shaderKnown[k[0]] = k[1]; StoredShader s; s.key[0] = k[0]; s.key[1] = k[1]; s.bytes.assign((const unsigned char*)c.pShaderBytecode, (const unsigned char*)c.pShaderBytecode + c.BytecodeLength); p.shaders.push_back(std::move(s));
        }
        std::lock_guard<std::mutex> hold(lock);
        queue.push_back(std::move(p)); ResetEvent(idle); if (queue.size() >= 16) SetEvent(wake);   // otherwise the writer looks every two seconds
    }
    // Has everything queued written now; waits for that at most `waitMs`.
    void Flush(DWORD waitMs)
    {
        { std::lock_guard<std::mutex> hold(lock); if (!thread) return; flushing = true; SetEvent(wake); }
        WaitForSingleObject(idle, waitMs);
    }
    static DWORD WINAPI Writer(void* p);
};
inline void PipelineCache::Open(const wchar_t* file_, IDXGIAdapter* adapter, UINT32 tag)
{
    Close(); if (!file_ || !*file_) return;
    path = file_; LARGE_INTEGER t0, t1, f; QueryPerformanceCounter(&t0);
    header = {}; memcpy(header.magic, "N11PSO\0", 8); header.version = kPipelineCacheVersion; header.reserved = tag;
    if (adapter) { DXGI_ADAPTER_DESC d = {}; adapter->GetDesc(&d); header.vendor = d.VendorId; header.device = d.DeviceId; header.subsystem = d.SubSysId; header.revision = d.Revision; LARGE_INTEGER v = {}; if (SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &v))) header.driver = (UINT64)v.QuadPart; }
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    const char* state = "no file yet"; restart = false; validEnd = 0;
    if (h != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER size = {}; GetFileSizeEx(h, &size); state = "read";
        if (size.QuadPart > (3ll << 30)) { state = "over 3 GB: started again"; restart = true; }
        else {
            file.resize((size_t)size.QuadPart); size_t got = 0;
            while (got < file.size()) { DWORD n = 0, want = (DWORD)(file.size() - got < (64u << 20) ? file.size() - got : (64u << 20)); if (!ReadFile(h, file.data() + got, want, &n, nullptr) || !n) break; got += n; }
            file.resize(got);
            if (got < sizeof(Header)) { if (got) { state = "no header: started again"; restart = true; } else state = "empty"; }
            else if (memcmp(file.data(), &header, sizeof header) != 0) { state = "written for another adapter, driver or version: started again"; restart = true; }
            else {
                size_t at = sizeof(Header);
                while (at + sizeof(Record) <= got) {
                    Record r; memcpy(&r, file.data() + at, sizeof r); const size_t padded = (size_t)r.descSize + (size_t)AlignUp(r.size, 8); const unsigned char* body = file.data() + at + sizeof r;
                    if (!r.size || (r.descSize & 7) || (r.kind != kPipelineRecord && r.kind != kShaderRecord) || at + sizeof r + padded > got || (UINT32)HashWords(body, padded) != r.sum) break;   // cut short or damaged: the rest is not used
                    if (r.kind == kShaderRecord) { shaders[r.key] = { r.check, body, r.size, nullptr, 0 }; shaderKnown[r.key] = r.check; }
                    else index[r.key] = { r.check, body + r.descSize, r.size, r.descSize ? body : nullptr, r.descSize };
                    at += sizeof r + padded;
                }
                validEnd = at;
            }
        }
        CloseHandle(h);
    }
    if (restart) { file.clear(); file.shrink_to_fit(); index.clear(); shaders.clear(); shaderKnown.clear(); }
    wake = CreateEventA(nullptr, FALSE, FALSE, nullptr); idle = CreateEventA(nullptr, TRUE, TRUE, nullptr); stop = flushing = false; loaded = stored = 0; loadedMs = 0;
    thread = CreateThread(nullptr, 0, Writer, this, 0, nullptr); active = thread != nullptr;
    QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&f);
    Log("native: pipeline cache %ls: %s; %zu pipelines, %zu shaders, %.1f MB, %.1f ms", path.c_str(), state, index.size(), shaders.size(), file.size() / 1048576.0, (t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart);
}
inline void PipelineCache::Inherit(const wchar_t* from)
{
    if (!active || !index.empty() || !from || !*from) return;
    HANDLE h = CreateFileW(from, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr); if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size = {}; GetFileSizeEx(h, &size); size_t got = 0;
    if (size.QuadPart > (LONGLONG)sizeof(Header) && size.QuadPart < (1ll << 30)) { file.resize((size_t)size.QuadPart); while (got < file.size()) { DWORD n = 0; if (!ReadFile(h, file.data() + got, (DWORD)(file.size() - got), &n, nullptr) || !n) break; got += n; } }
    CloseHandle(h); Header theirs = {}; if (got > sizeof theirs) memcpy(&theirs, file.data(), sizeof theirs); theirs.reserved = header.reserved;   // (whatever package it was)
    if (got <= sizeof theirs || memcmp(&theirs, &header, sizeof header) != 0) { file.clear(); return; }
    for (size_t at = sizeof(Header); at + sizeof(Record) <= got;) {
        Record r; memcpy(&r, file.data() + at, sizeof r); const size_t padded = (size_t)r.descSize + (size_t)AlignUp(r.size, 8); const unsigned char* body = file.data() + at + sizeof r;
        if (!r.size || (r.descSize & 7) || (r.kind != kPipelineRecord && r.kind != kShaderRecord) || at + sizeof r + padded > got || (UINT32)HashWords(body, padded) != r.sum) break;
        if (r.kind == kShaderRecord) shaders[r.key] = { r.check, body, r.size, nullptr, 0 };      // (not in shaderKnown: this file does not have them)
        else if (r.descSize >= sizeof(StoredPipeline)) index[r.key] = { r.check, body + r.descSize, 0, body, r.descSize };
        at += sizeof r + padded;
    }
    inherited = !index.empty(); Log("native: pipeline cache: %zu descriptions and %zu shaders taken over from %ls, to be compiled ahead", index.size(), shaders.size(), from);
}
inline void PipelineCache::Close()
{
    StopAhead();
    if (thread) { { std::lock_guard<std::mutex> hold(lock); stop = true; SetEvent(wake); } WaitForSingleObject(thread, 10000); CloseHandle(thread); thread = nullptr; }
    if (wake) { CloseHandle(wake); wake = nullptr; } if (idle) { CloseHandle(idle); idle = nullptr; }
    active = inherited = false; inheritedShaders.clear(); index.clear(); shaders.clear(); shaderKnown.clear(); file.clear(); queue.clear(); path.clear();
}
// The only code that writes the file. Appends what Add queued: when 16 are waiting, every two seconds, and on Flush.
inline DWORD WINAPI PipelineCache::Writer(void* p)
{
    PipelineCache& c = *static_cast<PipelineCache*>(p); HANDLE f = INVALID_HANDLE_VALUE; bool failed = false, positioned = false; std::vector<unsigned char> out;
    for (;;) {
        WaitForSingleObject(c.wake, 2000);
        for (;;) {
            std::vector<Pending> take; bool again = false, quit;
            { std::lock_guard<std::mutex> hold(c.lock); take.swap(c.queue); again = c.restart; c.restart = false; quit = c.stop; }
            if ((!take.empty() || again) && !failed) {
                if (f == INVALID_HANDLE_VALUE) {
                    f = CreateFileW(c.path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);   // one writer: a second process using the same file only reads it
                    if (f == INVALID_HANDLE_VALUE) { failed = true; Log("native: pipeline cache: %ls cannot be written (error %lu); nothing is stored this run", c.path.c_str(), GetLastError()); }
                }
                if (f != INVALID_HANDLE_VALUE) {
                    out.clear();
                    if (again || !positioned) {   // cut the file where the good records end (at nothing, to start again) and go on from there
                        LARGE_INTEGER to; to.QuadPart = again ? 0 : (LONGLONG)c.validEnd; SetFilePointerEx(f, to, nullptr, FILE_BEGIN); SetEndOfFile(f); positioned = true;
                        if (!to.QuadPart) out.insert(out.end(), (const unsigned char*)&c.header, (const unsigned char*)&c.header + sizeof c.header);
                    }
                    long wrote = 0;
                    auto append = [&](UINT64 key, UINT64 check, UINT32 kind, const void* desc, size_t descSize, const void* bytes, size_t size) {
                        Record r; r.key = key; r.check = check; r.size = (UINT32)size; r.kind = kind; r.descSize = (UINT32)descSize; const size_t padded = descSize + (size_t)AlignUp(size, 8), at = out.size();
                        out.resize(at + sizeof r + padded, 0); if (descSize) memcpy(out.data() + at + sizeof r, desc, descSize); memcpy(out.data() + at + sizeof r + descSize, bytes, size);
                        r.sum = (UINT32)HashWords(out.data() + at + sizeof r, padded); memcpy(out.data() + at, &r, sizeof r);
                    };
                    for (Pending& e : take) {
                        for (StoredShader& s : e.shaders) if (!s.bytes.empty() && s.bytes.size() < 0x7fffffffu) append(s.key[0], s.key[1], kShaderRecord, nullptr, 0, s.bytes.data(), s.bytes.size());   // also when the pipeline's blob cannot be had: later pipelines count on the shader being there
                        ComPtr<ID3DBlob> blob; if (FAILED(e.pso->GetCachedBlob(&blob)) || !blob || !blob->GetBufferSize() || blob->GetBufferSize() > 0x7fffffffu) continue;
                        append(e.key, e.check, kPipelineRecord, e.desc.data(), e.desc.size() & ~(size_t)7, blob->GetBufferPointer(), blob->GetBufferSize()); ++wrote;
                    }
                    size_t done = 0; DWORD error = 0;
                    while (done < out.size()) { DWORD n = 0, want = (DWORD)(out.size() - done < (64u << 20) ? out.size() - done : (64u << 20)); if (!WriteFile(f, out.data() + done, want, &n, nullptr) || !n) { error = GetLastError(); break; } done += n; }
                    if (done != out.size()) { SetLastError(error); failed = true; Log("native: pipeline cache: writing %ls failed (error %lu); nothing more is stored this run", c.path.c_str(), GetLastError()); }
                    else { std::lock_guard<std::mutex> hold(c.lock); c.stored += wrote; }
                }
            }
            take.clear();   // the pipeline references go here, not under the lock
            std::lock_guard<std::mutex> hold(c.lock);
            if (!c.queue.empty() && (c.flushing || c.stop)) continue;
            if (c.queue.empty()) { c.flushing = false; SetEvent(c.idle); }
            if (quit && c.queue.empty()) { if (f != INVALID_HANDLE_VALUE) CloseHandle(f); return 0; }
            break;
        }
    }
}
// The stored form of a graphics pipeline's description. False: it cannot be stored (a semantic name of 32 characters or
// more), and the pipeline is then kept without one (found again, but not created ahead).
inline bool PipelineCache::Describe(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& p, std::vector<unsigned char>& out)
{
    const UINT n = p.InputLayout.NumElements; out.assign(sizeof(StoredPipeline) + (size_t)n * sizeof(StoredElement), 0);
    StoredPipeline s; memset(&s, 0, sizeof s); s.elements = n;
    ShaderKeyOf(p.VS, s.shader[0]); ShaderKeyOf(p.PS, s.shader[1]); ShaderKeyOf(p.HS, s.shader[2]); ShaderKeyOf(p.DS, s.shader[3]); ShaderKeyOf(p.GS, s.shader[4]);
    s.sampleMask = p.SampleMask; s.stripCut = (UINT32)p.IBStripCutValue; s.topologyType = (UINT32)p.PrimitiveTopologyType; s.targets = p.NumRenderTargets; s.dsvFormat = (UINT32)p.DSVFormat; s.sampleCount = p.SampleDesc.Count; s.sampleQuality = p.SampleDesc.Quality;
    for (int i = 0; i < 8; ++i) s.rtvFormats[i] = (UINT32)p.RTVFormats[i];
    s.blend = p.BlendState; s.raster = p.RasterizerState; s.depth = p.DepthStencilState; memcpy(out.data(), &s, sizeof s);
    for (UINT i = 0; i < n; ++i) {
        const D3D12_INPUT_ELEMENT_DESC& e = p.InputLayout.pInputElementDescs[i]; StoredElement x; memset(&x, 0, sizeof x);
        const size_t len = e.SemanticName ? strlen(e.SemanticName) : 0; if (len >= sizeof x.name) { out.clear(); return false; } if (len) memcpy(x.name, e.SemanticName, len);
        x.semanticIndex = e.SemanticIndex; x.format = (UINT32)e.Format; x.slot = e.InputSlot; x.offset = e.AlignedByteOffset; x.slotClass = (UINT32)e.InputSlotClass; x.stepRate = e.InstanceDataStepRate;
        memcpy(out.data() + sizeof s + (size_t)i * sizeof x, &x, sizeof x);
    }
    return true;
}
// Creates the pipeline of one record from its description, the shader records and its blob. False: it cannot be (no
// description, a shader record missing, the driver refuses); the caller's own creation then decides what that means.
inline bool PipelineCache::CreateStored(const Entry& e, ID3D12PipelineState** out) const
{
    if (!e.desc || e.descSize < sizeof(StoredPipeline)) return false;
    StoredPipeline s; memcpy(&s, e.desc, sizeof s); if (e.descSize < sizeof s + (size_t)s.elements * sizeof(StoredElement) || s.elements > 64) return false;
    D3D12_SHADER_BYTECODE code[5] = {};
    for (int i = 0; i < 5; ++i) if (s.shader[i][0]) { auto it = shaders.find(s.shader[i][0]); if (it == shaders.end() || it->second.check != s.shader[i][1]) return false; code[i].pShaderBytecode = it->second.bytes; code[i].BytecodeLength = it->second.size; }
    if (!code[0].pShaderBytecode) return false;
    if (s.compute) {
        D3D12_COMPUTE_PIPELINE_STATE_DESC d = {}; d.pRootSignature = aheadRoots[1]; d.CS = code[0]; if (e.size) { d.CachedPSO.pCachedBlob = e.bytes; d.CachedPSO.CachedBlobSizeInBytes = e.size; }
        return SUCCEEDED(aheadDevice->CreateComputePipelineState(&d, IID_PPV_ARGS(out)));
    }
    D3D12_INPUT_ELEMENT_DESC elements[64]; StoredElement kept[64]; if (s.elements) memcpy(kept, e.desc + sizeof s, (size_t)s.elements * sizeof(StoredElement));
    for (UINT i = 0; i < s.elements; ++i) {
        kept[i].name[sizeof kept[i].name - 1] = 0; D3D12_INPUT_ELEMENT_DESC& x = elements[i]; x.SemanticName = kept[i].name; x.SemanticIndex = kept[i].semanticIndex; x.Format = (DXGI_FORMAT)kept[i].format;
        x.InputSlot = kept[i].slot; x.AlignedByteOffset = kept[i].offset; x.InputSlotClass = (D3D12_INPUT_CLASSIFICATION)kept[i].slotClass; x.InstanceDataStepRate = kept[i].stepRate;
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p = {}; p.pRootSignature = aheadRoots[0]; p.VS = code[0]; p.PS = code[1]; p.HS = code[2]; p.DS = code[3]; p.GS = code[4];
    p.BlendState = s.blend; p.SampleMask = s.sampleMask; p.RasterizerState = s.raster; p.DepthStencilState = s.depth; TieBias(p);
    if (s.elements) { p.InputLayout.pInputElementDescs = elements; p.InputLayout.NumElements = s.elements; }
    p.IBStripCutValue = (D3D12_INDEX_BUFFER_STRIP_CUT_VALUE)s.stripCut; p.PrimitiveTopologyType = (D3D12_PRIMITIVE_TOPOLOGY_TYPE)s.topologyType; p.NumRenderTargets = s.targets > 8 ? 8 : s.targets;
    for (int i = 0; i < 8; ++i) p.RTVFormats[i] = (DXGI_FORMAT)s.rtvFormats[i]; p.DSVFormat = (DXGI_FORMAT)s.dsvFormat; p.SampleDesc.Count = s.sampleCount; p.SampleDesc.Quality = s.sampleQuality;
    if (e.size) { p.CachedPSO.pCachedBlob = e.bytes; p.CachedPSO.CachedBlobSizeInBytes = e.size; }
    UINT64 key[2]; StableKey(p, key);   // the record must be the one this description hashes to (a damaged or foreign description is not used)
    auto self = index.find(key[0]); if (self == index.end() || self->second.bytes != e.bytes || self->second.check != key[1]) { ++aheadOld; return false; }
    return SUCCEEDED(aheadDevice->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(out)));
}
// Starts the threads that create every pipeline of the file (those with a description). Called with the device's
// pipeline lock held, after Open. The threads read `index`, `shaders` and `file`, which stay as they are until StopAhead
// (Close and Reject call it first), and share only `ahead` with the caller, under aheadLock.
inline void PipelineCache::Prebuild(ID3D12Device* device, ID3D12RootSignature* graphics, ID3D12RootSignature* compute)
{
    StopAhead(); if (!active) return;
    for (auto& e : index) if (e.second.desc) { ahead[e.first]; aheadOrder.push_back(e.first); }
    if (aheadOrder.empty()) return;
    aheadLeft = (long)aheadOrder.size();
    { char e[16]; const int most = GetEnvironmentVariableA("F4RHI_PSOSPEC", e, sizeof e) ? atoi(e) : 0; aheadDevice = device; aheadRoots[0] = graphics; aheadRoots[1] = compute; if (most > 0) Speculate((size_t)(most > 20000 ? 20000 : most));   // hitch
      specCapMs = GetEnvironmentVariableA("F4RHI_PSOSPEC_MS", e, sizeof e) ? atof(e) : 60000; }
    aheadDevice = device; aheadRoots[0] = graphics; aheadRoots[1] = compute; aheadNext = 0; aheadStop = false; aheadMade = aheadFailed = aheadUsed = 0; aheadOld = 0; QueryPerformanceCounter(&aheadStart);
    SYSTEM_INFO si; GetSystemInfo(&si); UINT threads = si.dwNumberOfProcessors / 2; if (threads > 8) threads = 8; if (threads < 1 || aheadOrder.size() < 32) threads = 1;
    aheadRunning = (long)threads; aheadPhase = (long)threads;
    for (UINT i = 0; i < threads; ++i) { HANDLE h = CreateThread(nullptr, 0, AheadWorker, this, 0, nullptr); if (h) { SetThreadPriority(h, THREAD_PRIORITY_BELOW_NORMAL); aheadThreads.push_back(h); } else --aheadRunning; }
}
inline void PipelineCache::StopAhead()
{
    aheadStop = true;
    for (HANDLE h : aheadThreads) { WaitForSingleObject(h, INFINITE); CloseHandle(h); }
    aheadThreads.clear();
    for (HANDLE h : pairThreads) { WaitForSingleObject(h, INFINITE); CloseHandle(h); } pairThreads.clear(); pairPlan.clear(); pairNext = 0; specShaders.clear();   // hitch
    specSets.clear(); specFamilies.clear(); specPlanned.clear(); specLayouts.clear();
    std::lock_guard<std::mutex> hold(aheadLock); ahead.clear(); aheadOrder.clear(); aheadLeft = 0;
    if (specOn) Log("native: pipeline cache: speculation at its end: %ld made, %ld used by a draw, %ld draws' pipelines neither the file nor a speculation had (%ld planned but not made yet, %ld a state new to the family, %ld shaders never seen together, %ld vertex shader never seen, %ld other)", specMade, specUsed, specMissed, missWhy[0], missWhy[1], missWhy[2], missWhy[3], missWhy[4]);   // hitch
    spec.clear(); specPlan.clear(); specNext = 0; specLeft = 0; specOn = false;
}
inline DWORD WINAPI PipelineCache::AheadWorker(void* p)
{
    PipelineCache& c = *static_cast<PipelineCache*>(p);
    while (!c.aheadStop.load(std::memory_order_relaxed)) {
        const size_t i = c.aheadNext++; if (i >= c.aheadOrder.size()) break; const UINT64 key = c.aheadOrder[i];
        struct Looked { PipelineCache& c; ~Looked() { --c.aheadLeft; } } looked{ c };   // hitch
        { std::lock_guard<std::mutex> hold(c.aheadLock); Ahead& a = c.ahead.find(key)->second; if (a.state != 0) continue; a.state = 1; }
        ComPtr<ID3D12PipelineState> made; const bool ok = c.CreateStored(c.index.find(key)->second, &made);
        std::lock_guard<std::mutex> hold(c.aheadLock); Ahead& a = c.ahead.find(key)->second;
        if (!ok) { a.state = 3; ++c.aheadFailed; } else if (a.state == 1) {
            a.pso = made; a.state = 2; ++c.aheadMade;
            if (c.inherited) {   // compiled from another file's description: into this one, with the shaders it does not have yet
                const Entry& e = c.index.find(key)->second; StoredPipeline s; memcpy(&s, e.desc, sizeof s); Pending w; w.key = key; w.check = e.check; w.pso = made; w.desc.assign(e.desc, e.desc + e.descSize);
                for (auto& k : s.shader) if (k[0] && c.inheritedShaders.insert(k[0]).second) { auto it = c.shaders.find(k[0]); if (it != c.shaders.end()) { StoredShader x; x.key[0] = k[0]; x.key[1] = k[1]; x.bytes.assign(it->second.bytes, it->second.bytes + it->second.size); w.shaders.push_back(std::move(x)); } }
                std::lock_guard<std::mutex> q(c.lock); c.queue.push_back(std::move(w)); ResetEvent(c.idle);
            }
        }   // (state 3: the caller made it itself meanwhile; this one is dropped)
    }
    if (--c.aheadPhase == 0 && !c.aheadStop) {   // hitch: was aheadRunning (the threads go on to the speculative ones)
        LARGE_INTEGER t1, f; QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&f); std::lock_guard<std::mutex> hold(c.aheadLock);
        Log("native: pipeline cache: %ld pipelines created ahead in %.0f ms (%ld could not be, %ld of them written by another version and not needed; %zu in the file with a description)", c.aheadMade, (t1.QuadPart - c.aheadStart.QuadPart) * 1000.0 / f.QuadPart, c.aheadFailed, c.aheadOld.load(), c.aheadOrder.size());
    }
    // hitch: F4RHI_PSOSPEC, the speculative ones, in the order of their weight, until the time cap
    LARGE_INTEGER f; QueryPerformanceFrequency(&f);
    c.SpecRun(c.specPlan, c.specNext, false, c.aheadStart);
    if (--c.aheadRunning == 0 && !c.aheadStop && !c.specPlan.empty()) {
        LARGE_INTEGER t1; QueryPerformanceCounter(&t1); std::lock_guard<std::mutex> hold(c.aheadLock);
        Log("native: pipeline cache: %ld pipelines created on speculation (F4RHI_PSOSPEC) of %zu planned, %.0f ms after the start, %.0f ms of threads' time (%ld the driver refused, %ld the file already had); %ld used so far", c.specMade, c.specPlan.size(), (t1.QuadPart - c.aheadStart.QuadPart) * 1000.0 / f.QuadPart, c.specMs, c.specFailed, c.specTwice, c.specUsed);
    }
    return 0;
}
// hitch: F4RHI_PSOSPEC. The plan: for every set of shaders and input layout among the file's graphics pipelines, the
// states its family has and it has not, the most common in the family first.
inline void PipelineCache::Speculate(size_t most)
{
    auto& sets = specSets; auto& families = specFamilies; specOn = true; specMost = most; std::unordered_map<UINT64, std::unordered_set<UINT64>> layoutsSeen;
    for (auto& e : index) {
        if (!e.second.desc || e.second.descSize < sizeof(StoredPipeline)) continue; UINT64 sk, xk, fam[2], lk; if (!SpecSplit(e.second.desc, e.second.descSize, &sk, &xk, fam, &lk)) continue;
        SpecSet& s = sets[sk]; if (!s.desc) { s.desc = e.second.desc; s.descSize = e.second.descSize; s.family[0] = fam[0]; s.family[1] = fam[1]; } s.states.insert(xk);
        for (UINT64 f : fam) if (f) { SpecState& x = families[f][xk]; if (!x.desc) x.desc = e.second.desc; ++x.count; }
        if (layoutsSeen[fam[0]].insert(lk).second) specLayouts[fam[0]].push_back(e.second.desc);
    }
    std::unordered_map<UINT64, size_t> planned;   // (shaders, state) -> its place in the plan
    for (auto& e : sets) for (UINT64 f : e.second.family) if (f) for (auto& x : families[f]) {
        if (e.second.states.count(x.first)) continue;
        const UINT64 both = e.first * 0x9e3779b97f4a7c15ull ^ x.first; auto was = planned.find(both); if (was != planned.end()) { specPlan[was->second].weight += x.second.count; continue; }
        StoredPipeline mine, theirs; memcpy(&mine, e.second.desc, sizeof mine); memcpy(&theirs, x.second.desc, sizeof theirs);
        memcpy(theirs.shader, mine.shader, sizeof mine.shader); theirs.elements = mine.elements;
        SpecPlan p; p.weight = x.second.count; p.desc.assign(e.second.desc, e.second.desc + sizeof mine + (size_t)mine.elements * sizeof(StoredElement)); memcpy(p.desc.data(), &theirs, sizeof theirs);
        planned[both] = specPlan.size(); specPlan.push_back(std::move(p));
    }
    const size_t possible = specPlan.size();
    if (possible <= most) for (auto& e : planned) specPlanned.insert(e.first);   // (with a cut plan, which ones stayed is not kept: a miss then reads "state new to the family")
    std::stable_sort(specPlan.begin(), specPlan.end(), [](const SpecPlan& a, const SpecPlan& b) { return a.weight > b.weight; });
    if (specPlan.size() > most) specPlan.resize(most);
    specNext = 0; specLeft = (long)specPlan.size(); specMade = specFailed = specTwice = specUsed = specMissed = 0; specMs = 0; for (long& w : missWhy) w = 0; missSaid = 0;
    Log("native: pipeline cache: speculation (F4RHI_PSOSPEC=%zu): %zu sets of shaders in the file, %zu combinations with a state of their family they were not seen with, %zu planned", most, sets.size(), possible, specPlan.size());
}
// One planned pipeline, without a stored form. False with key set: the file has that pipeline after all (its threads make it).
inline bool PipelineCache::CreateSpec(const std::vector<unsigned char>& desc, ID3D12PipelineState** out, UINT64 key[2], bool live) const
{
    StoredPipeline s; memcpy(&s, desc.data(), sizeof s); D3D12_SHADER_BYTECODE code[5] = {};
    for (int i = 0; i < 5; ++i) if (s.shader[i][0]) { auto it = shaders.find(s.shader[i][0]); if (it == shaders.end()) { if (!live) return false; it = specShaders.find(s.shader[i][0]); if (it == specShaders.end()) return false; } if (it->second.check != s.shader[i][1]) return false; code[i].pShaderBytecode = it->second.bytes; code[i].BytecodeLength = it->second.size; }
    if (!code[0].pShaderBytecode) return false;
    D3D12_INPUT_ELEMENT_DESC elements[64]; StoredElement kept[64]; if (s.elements) memcpy(kept, desc.data() + sizeof s, (size_t)s.elements * sizeof(StoredElement));
    for (UINT i = 0; i < s.elements; ++i) {
        kept[i].name[sizeof kept[i].name - 1] = 0; D3D12_INPUT_ELEMENT_DESC& x = elements[i]; x.SemanticName = kept[i].name; x.SemanticIndex = kept[i].semanticIndex; x.Format = (DXGI_FORMAT)kept[i].format;
        x.InputSlot = kept[i].slot; x.AlignedByteOffset = kept[i].offset; x.InputSlotClass = (D3D12_INPUT_CLASSIFICATION)kept[i].slotClass; x.InstanceDataStepRate = kept[i].stepRate;
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p = {}; p.pRootSignature = aheadRoots[0]; p.VS = code[0]; p.PS = code[1]; p.HS = code[2]; p.DS = code[3]; p.GS = code[4];
    p.BlendState = s.blend; p.SampleMask = s.sampleMask; p.RasterizerState = s.raster; p.DepthStencilState = s.depth; TieBias(p);
    if (s.elements) { p.InputLayout.pInputElementDescs = elements; p.InputLayout.NumElements = s.elements; }
    p.IBStripCutValue = (D3D12_INDEX_BUFFER_STRIP_CUT_VALUE)s.stripCut; p.PrimitiveTopologyType = (D3D12_PRIMITIVE_TOPOLOGY_TYPE)s.topologyType; p.NumRenderTargets = s.targets > 8 ? 8 : s.targets;
    for (int i = 0; i < 8; ++i) p.RTVFormats[i] = (DXGI_FORMAT)s.rtvFormats[i]; p.DSVFormat = (DXGI_FORMAT)s.dsvFormat; p.SampleDesc.Count = s.sampleCount; p.SampleDesc.Quality = s.sampleQuality;
    StableKey(p, key); auto have = index.find(key[0]); if (have != index.end() && have->second.check == key[1]) return false;
    if (FAILED(aheadDevice->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(out)))) { key[0] = key[1] = 0; return false; }
    return true;
}
// The loop of a thread over a plan: each pipeline created and kept for the draw that asks for it.
inline void PipelineCache::SpecRun(std::vector<SpecPlan>& plan, std::atomic<size_t>& next, bool live, LARGE_INTEGER start)
{
    LARGE_INTEGER f; QueryPerformanceFrequency(&f);
    while (!aheadStop.load(std::memory_order_relaxed)) {
        const size_t i = next++; if (i >= plan.size()) break; --specLeft;
        LARGE_INTEGER t0, t1; QueryPerformanceCounter(&t0); if (specCapMs > 0 && (t0.QuadPart - start.QuadPart) * 1000.0 / f.QuadPart > specCapMs) break;
        ComPtr<ID3D12PipelineState> made; UINT64 key[2] = {}; const bool ok = CreateSpec(plan[i].desc, &made, key, live); QueryPerformanceCounter(&t1);
        std::lock_guard<std::mutex> hold(aheadLock); specMs += (t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart;
        if (!ok) { if (key[0]) ++specTwice; else ++specFailed; continue; }
        if (!spec.count(key[0])) { spec[key[0]] = { key[1], Spec{ made } }; ++specMade; } else ++specTwice;
        if (live && (specMade % 500) == 0) Log("native: pipeline cache: %ld pipelines made on speculation so far, %zu of the pair list's plan left", specMade, plan.size() - (i < plan.size() ? i : plan.size()));
    }
}
// hitch: the pairs of shaders the game can put together (the pair list, n11_draw.h PsoPairs) that the file has never
// seen together: each with every input layout its vertex shader was seen with and every state of its vertex or pixel
// shader's family. Called once, with the device's pipeline lock held, when the game has created its shaders; the
// bytecode `pairs` points to stays until StopAhead.
inline void PipelineCache::SpeculatePairs(const std::vector<LivePair>& pairs)
{
    if (!specOn || !pairThreads.empty() || !aheadDevice) return;
    long noLayout = 0, known = 0, fresh = 0; std::unordered_set<UINT64> done;
    for (const LivePair& lp : pairs) {
        const UINT64 fam[2] = { lp.s[0].key[0] ^ 0x7673ull, lp.s[1].key[0] ? lp.s[1].key[0] ^ 0x7073ull : 0 };
        auto layouts = specLayouts.find(fam[0]); if (layouts == specLayouts.end()) { ++noLayout; continue; }
        bool any = false;
        for (const unsigned char* from : layouts->second) {
            StoredPipeline mine; memcpy(&mine, from, sizeof mine); const size_t elementBytes = (size_t)mine.elements * sizeof(StoredElement);
            for (int i = 0; i < 5; ++i) { mine.shader[i][0] = lp.s[i].key[0]; mine.shader[i][1] = lp.s[i].key[1]; }
            KeyHash a; a.AddBytes(mine.shader, sizeof mine.shader); a.AddBytes(from + sizeof mine, elementBytes); const UINT64 sk = a.a;
            if (specSets.count(sk)) { ++known; continue; }   // seen together: the first plan has its states
            for (UINT64 f : fam) if (f) { auto states = specFamilies.find(f); if (states == specFamilies.end()) continue; for (auto& x : states->second) {
                const UINT64 both = sk * 0x9e3779b97f4a7c15ull ^ x.first; if (!done.insert(both).second) continue;
                StoredPipeline theirs; memcpy(&theirs, x.second.desc, sizeof theirs); memcpy(theirs.shader, mine.shader, sizeof mine.shader); theirs.elements = mine.elements;
                SpecPlan p; p.weight = x.second.count; p.desc.resize(sizeof theirs + elementBytes); memcpy(p.desc.data(), &theirs, sizeof theirs); if (elementBytes) memcpy(p.desc.data() + sizeof theirs, from + sizeof mine, elementBytes);
                pairPlan.push_back(std::move(p)); specPlanned.insert(both); any = true;
            } }
        }
        if (any) { ++fresh; for (const LiveShader& s : lp.s) if (s.key[0] && !shaders.count(s.key[0])) specShaders[s.key[0]] = { s.key[1], s.bytes, s.size, nullptr, 0 }; }
    }
    std::stable_sort(pairPlan.begin(), pairPlan.end(), [](const SpecPlan& a, const SpecPlan& b) { return a.weight > b.weight; });
    const size_t possible = pairPlan.size(); if (pairPlan.size() > specMost) pairPlan.resize(specMost);
    Log("native: pipeline cache: the pair list: %zu pairs of live shaders; %ld the file has together, %ld new with %zu combinations of layout and state (%zu planned), %ld whose vertex shader the file has no input layout for", pairs.size(), known, fresh, possible, pairPlan.size(), noLayout);
    if (pairPlan.empty()) return;
    pairNext = 0; specLeft += (long)pairPlan.size(); QueryPerformanceCounter(&pairStart);
    SYSTEM_INFO si; GetSystemInfo(&si); UINT threads = si.dwNumberOfProcessors > 9 ? si.dwNumberOfProcessors - 8 : 1; if (threads > 12) threads = 12;
    pairRunning = (long)threads;
    for (UINT i = 0; i < threads; ++i) { HANDLE h = CreateThread(nullptr, 0, PairWorker, this, 0, nullptr); if (h) { SetThreadPriority(h, THREAD_PRIORITY_BELOW_NORMAL); pairThreads.push_back(h); } else --pairRunning; }
}
inline DWORD WINAPI PipelineCache::PairWorker(void* p)
{
    PipelineCache& c = *static_cast<PipelineCache*>(p); c.SpecRun(c.pairPlan, c.pairNext, true, c.pairStart);
    if (--c.pairRunning == 0 && !c.aheadStop) { LARGE_INTEGER t1, f; QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&f); std::lock_guard<std::mutex> hold(c.aheadLock); Log("native: pipeline cache: the pair list's plan is through %.0f ms after it began: %ld pipelines made on speculation in all (%ld the driver refused)", (t1.QuadPart - c.pairStart.QuadPart) * 1000.0 / f.QuadPart, c.specMade, c.specFailed); }
    return 0;
}
}   // namespace n11