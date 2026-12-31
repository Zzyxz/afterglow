// Native mode: pipelines compiled from a plan at the first launch (on when a plan file is there; F4RHI_PSOPLAN=0: off). docs/port/CHANGES.md 3.12; dev notes pso_precompile.md
//
// A pipeline state the driver has not seen is compiled in the draw that first needs it (n11_cache.h). The cache file
// only knows what an earlier run drew. The plan is the other side: a list, made outside the game by
// devtools\pso_scan.py from the game's shader package and a scan of its meshes and materials, of every pipeline the
// engine can ask for as far as its source and its data say: shaders by the hash of their original bytecode, input
// layout, states and formats, in the cache file's own description (StoredPipeline). No bytecode is in it.
//
// What happens with the switch on:
//   - when the game has created no shader for two seconds (Device::PsoPlanKick, at a present) the plan file is read
//     (shader-list.bin in the plugin's folder, or F4RHI_PSOPLAN_FILE). When it is missing, or was made for other
//     game data (the fingerprint in its header: names, sizes and times of the archives and plugins under Data), the
//     command line in F4RHI_PSOPLAN_CMD is run first, if there is one, and the file read again;
//   - every entry whose shaders are live is turned into the pipeline a draw would ask for (the replacement shaders when
//     every stage has one, as Context::Pipeline decides; a pixel or compute shader the lighting hook replaces is the
//     replacement, N11_PsoAlias) and, unless the cache file or the store already has it, compiled on worker threads:
//     all logical processors but two while the picture is held, a quarter of them at low priority afterwards;
//   - what the driver returns (GetCachedBlob) goes to the store, <cache file>.plan with an index beside it
//     (.plan.idx). The pipeline itself is let go of: tens of thousands of live pipelines are not kept. A draw that
//     needs one the cache file lacks asks the store (Take: one read of a few KB), creates it from the stored form
//     and hands it to the cache file, which creates it ahead from the next run on;
//   - while that runs the first time, Present holds the picture (SwapChain::PlanHold): the frame the game last drew
//     with a progress bar and the count over it, presented by the layer until the plan is through. No time limit by
//     default; F4RHI_PSOPLAN_HOLD=<seconds> sets one (the rest is compiled behind the game), 0 never holds;
//   - a draw whose pipeline neither file had is logged with the part of it the plan lacked, and its description is
//     appended to <cache file>.plan.miss in the plan's own form (devtools\pso_scan.py misses reads it).
// A later launch finds every entry in the store or the cache file and compiles nothing (the entries are hashed again,
// a fraction of a second of the worker threads). A new driver, adapter or shader package starts the store again,
// as it does the cache file (the same header).
#pragma once
#include "n11_cache.h"
#include <thread>
#include <algorithm>
#include <psapi.h>
#include <dxgi1_4.h>

namespace n11 {

struct PsoPlan {
    struct Live { const unsigned char* bytes; UINT32 size; const unsigned char* dxil; UINT32 dxilSize; };
    struct Slot { UINT64 check, offset; UINT32 size, sum; };
    struct IndexRow { UINT64 key, check, offset; UINT32 size, sum; };
    struct FileHead { char magic[8]; UINT32 version, count; UINT64 fingerprint, bodyHash; };
    enum { kIdle = 0, kRunning = 1, kDone = 2 };

    // ---- switches (read in Open) ----
    bool on = false; double capS = 0; bool holdOn = true; UINT layerMask = 7, threadsHold = 1, threadsBack = 1; size_t sliceFrom = 0, sliceCount = 0, sliceStep = 1; bool keep = false; std::mutex keptLock; std::vector<ComPtr<ID3D12PipelineState>> keptLive;   // keep: F4RHI_PSOPLAN_KEEP=1, a measurement (what that many live pipelines hold)
    std::wstring planPath, storePath, command, dataDir;
    // ---- the store ----
    std::mutex storeLock; HANDLE data = INVALID_HANDLE_VALUE, index = INVALID_HANDLE_VALUE; UINT64 dataEnd = 0, indexEnd = 0;
    std::unordered_map<UINT64, Slot> slots; PipelineCache::Header header = {};
    // ---- the plan and its threads ----
    ID3D12Device* d12 = nullptr; ID3D12RootSignature* roots[2] = {}; bool dxilOn = false;
    std::vector<unsigned char> file; std::vector<UINT32> at; std::vector<unsigned char> stateOf;   // stateOf: 0 to look at, 1 looked at, 2 a shader of it is not live
    std::unordered_map<UINT64, Live> live; std::unordered_set<UINT64> fileKeys;                   // fileKeys: what the cache file had when it was read
    std::mutex aliasLock; std::unordered_map<UINT64, UINT64> alias, aliasNow;                     // N11_PsoAlias: original -> the bytecode created in its place
    std::unordered_set<UINT64> idFull, idLayout, idSet, idShader; std::atomic<bool> idsReady{ false };
    std::atomic<size_t> next{ 0 }; std::atomic<long> made{ 0 }, had{ 0 }, failed{ 0 }, dxilRefused{ 0 }, notLive{ 0 }, examined{ 0 }, total{ 0 }, runs{ 0 }; std::atomic<long long> threadUs{ 0 }, bytesStored{ 0 };
    std::atomic<int> state{ kIdle }; std::atomic<bool> stop{ false }, background{ false };
    std::thread manager; unsigned long long liveAtKick = 0, startTick = 0; bool planRead = false, firstRun = true;
    // ---- draws (the device's pipeline lock) ----
    long hits = 0, refused = 0, miss[6] = {}, missSaid = 0; double hitMs = 0; HANDLE missFile = INVALID_HANDLE_VALUE;

    static bool ReadAt(HANDLE h, UINT64 offset, void* to, DWORD size) { OVERLAPPED o = {}; o.Offset = (DWORD)offset; o.OffsetHigh = (DWORD)(offset >> 32); DWORD n = 0; return ReadFile(h, to, size, &n, &o) && n == size; }
    static bool WriteAt(HANDLE h, UINT64 offset, const void* from, DWORD size) { OVERLAPPED o = {}; o.Offset = (DWORD)offset; o.OffsetHigh = (DWORD)(offset >> 32); DWORD n = 0; return WriteFile(h, from, size, &n, &o) && n == size; }
    static void Cut(HANDLE h, UINT64 size) { LARGE_INTEGER to; to.QuadPart = (LONGLONG)size; SetFilePointerEx(h, to, nullptr, FILE_BEGIN); SetEndOfFile(h); }
    static std::wstring EnvW(const wchar_t* name) { wchar_t b[2048]; DWORD n = GetEnvironmentVariableW(name, b, 2048); return n && n < 2048 ? std::wstring(b, n) : std::wstring(); }
    static std::wstring ExeDir() { wchar_t b[MAX_PATH + 1]; DWORD n = F4WhereW(nullptr, b, MAX_PATH); if (n >= MAX_PATH) n = 0; while (n && b[n - 1] != L'\\') --n; return std::wstring(b, n); }

    // The game data the plan was made for: FNV-1a over "name|size|seconds\n" of the files right under Data whose names
    // end in .ba2, .esm, .esp or .esl, lower case, in name order (devtools\psoscan\scan.py fingerprint does the same).
    static UINT64 DataFingerprint(const std::wstring& dir)
    {
        std::vector<std::pair<std::wstring, std::pair<UINT64, UINT64>>> found; WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &f); if (h == INVALID_HANDLE_VALUE) return 0;
        do {
            if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue; std::wstring name = f.cFileName; if (name.size() < 4) continue; CharLowerBuffW(&name[0], (DWORD)name.size());
            const std::wstring ext = name.substr(name.size() - 4); if (ext != L".ba2" && ext != L".esm" && ext != L".esp" && ext != L".esl") continue;
            found.push_back({ name, { (UINT64)f.nFileSizeHigh << 32 | f.nFileSizeLow, ((UINT64)f.ftLastWriteTime.dwHighDateTime << 32 | f.ftLastWriteTime.dwLowDateTime) / 10000000ull } });
        } while (FindNextFileW(h, &f));
        FindClose(h); std::sort(found.begin(), found.end()); std::string text;
        for (auto& e : found) { char name[1024]; int n = WideCharToMultiByte(CP_UTF8, 0, e.first.c_str(), (int)e.first.size(), name, sizeof name, nullptr, nullptr); text.append(name, n > 0 ? n : 0); char rest[64]; snprintf(rest, sizeof rest, "|%llu|%llu\n", e.second.first, e.second.second); text += rest; }
        return HashBytes(text.data(), text.size());
    }

    // ---- the store ---------------------------------------------------------------------------------------------------
    void CloseStore() { std::lock_guard<std::mutex> hold(storeLock); if (data != INVALID_HANDLE_VALUE) CloseHandle(data); if (index != INVALID_HANDLE_VALUE) CloseHandle(index); if (missFile != INVALID_HANDLE_VALUE) CloseHandle(missFile); data = index = missFile = INVALID_HANDLE_VALUE; slots.clear(); dataEnd = indexEnd = 0; }
    void StartStoreAgain()   // storeLock
    {
        slots.clear(); Cut(data, 0); Cut(index, 0); WriteAt(data, 0, &header, sizeof header); WriteAt(index, 0, &header, sizeof header); dataEnd = indexEnd = sizeof header;
    }
    bool OpenStore()
    {
        LARGE_INTEGER t0, t1, f; QueryPerformanceCounter(&t0); std::lock_guard<std::mutex> hold(storeLock);
        data = CreateFileW(storePath.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS, nullptr);
        index = data == INVALID_HANDLE_VALUE ? INVALID_HANDLE_VALUE : CreateFileW((storePath + L".idx").c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (index == INVALID_HANDLE_VALUE) { Log("native: pso plan: the store %ls cannot be opened for writing (error %lu): off for this run", storePath.c_str(), GetLastError()); if (data != INVALID_HANDLE_VALUE) CloseHandle(data); data = INVALID_HANDLE_VALUE; return false; }
        LARGE_INTEGER dataSize = {}, indexSize = {}; GetFileSizeEx(data, &dataSize); GetFileSizeEx(index, &indexSize); const char* said = "new";
        PipelineCache::Header a = {}, b = {}; std::vector<IndexRow> rows;
        if (dataSize.QuadPart >= (LONGLONG)sizeof a && indexSize.QuadPart >= (LONGLONG)sizeof b && ReadAt(data, 0, &a, sizeof a) && ReadAt(index, 0, &b, sizeof b) && !memcmp(&a, &header, sizeof a) && !memcmp(&b, &header, sizeof b)) {
            rows.resize((size_t)((indexSize.QuadPart - sizeof b) / sizeof(IndexRow))); size_t got = 0; const size_t want = rows.size() * sizeof(IndexRow);
            while (got < want) { const DWORD n = (DWORD)(want - got < (32u << 20) ? want - got : (32u << 20)); if (!ReadAt(index, sizeof b + got, (char*)rows.data() + got, n)) break; got += n; }
            rows.resize(got / sizeof(IndexRow)); dataEnd = sizeof a; indexEnd = sizeof b + rows.size() * sizeof(IndexRow); said = "read";
            for (const IndexRow& r : rows) { if (!r.size || r.offset < sizeof a || r.offset + r.size > (UINT64)dataSize.QuadPart) continue; slots[r.key] = { r.check, r.offset, r.size, r.sum }; const UINT64 end = r.offset + AlignUp(r.size, 8); if (end > dataEnd) dataEnd = end; }
        } else { if (dataSize.QuadPart || indexSize.QuadPart) said = "written for another adapter, driver, shader package or version: started again"; StartStoreAgain(); }
        QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&f);
        Log("native: pso plan: store %ls: %s; %zu pipelines in their compiled form, %.1f MB, index read in %.1f ms", storePath.c_str(), said, slots.size(), dataEnd / 1048576.0, (t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart);
        return true;
    }
    bool Has(const UINT64 key[2]) { if (!on) return false; std::lock_guard<std::mutex> hold(storeLock); auto it = slots.find(key[0]); return it != slots.end() && it->second.check == key[1]; }
    // The stored form of a pipeline, for the draw that needs it.
    bool Take(const UINT64 key[2], std::vector<unsigned char>& out)
    {
        if (!on) return false; std::lock_guard<std::mutex> hold(storeLock); auto it = slots.find(key[0]); if (it == slots.end() || it->second.check != key[1]) return false;
        out.resize(it->second.size);
        if (!ReadAt(data, it->second.offset, out.data(), it->second.size) || (UINT32)HashBytes(out.data(), out.size()) != it->second.sum) { slots.erase(it); out.clear(); return false; }
        return true;
    }
    void Append(const UINT64 key[2], const void* bytes, size_t size)
    {
        if (!size || size > 0x7fffffffu) return; std::lock_guard<std::mutex> hold(storeLock); if (data == INVALID_HANDLE_VALUE || slots.count(key[0])) return;
        IndexRow r = { key[0], key[1], dataEnd, (UINT32)size, (UINT32)HashBytes(bytes, size) };
        if (!WriteAt(data, r.offset, bytes, (DWORD)size) || !WriteAt(index, indexEnd, &r, sizeof r)) { static bool said = false; if (!said) { said = true; Log("native: pso plan: writing the store failed (error %lu); what is compiled from here on is not kept", GetLastError()); } return; }
        dataEnd += AlignUp(size, 8); indexEnd += sizeof r; slots[r.key] = { r.check, r.offset, r.size, r.sum }; bytesStored += (long long)size;
    }
    // The driver would not take a stored form: nothing in the store is trusted any more.
    void Refused(HRESULT hr)
    {
        std::lock_guard<std::mutex> hold(storeLock); ++refused; if (data == INVALID_HANDLE_VALUE) return;
        Log("native: pso plan: the driver refused a stored pipeline (0x%08lx); the store is started again (the plan is compiled again at the next launch)", (unsigned long)hr); StartStoreAgain();
    }

    // ---- what a pipeline is, apart from the bytes of its shaders -------------------------------------------------------
    // Three hashes of a description with each shader named by the hash of its original bytecode: all of it, shaders and
    // input layout, shaders alone. The plan's entries and a draw's pipeline are hashed the same way, so a miss can be
    // said to lack a state, a layout or a set of shaders.
    static void Ids(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& from, const UINT64 names[5], UINT64 out[3])
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p = from; D3D12_SHADER_BYTECODE* to[5] = { &p.VS, &p.PS, &p.HS, &p.DS, &p.GS }; UINT64 k[2];
        for (int i = 0; i < 5; ++i) { to[i]->pShaderBytecode = names[i] ? &names[i] : nullptr; to[i]->BytecodeLength = names[i] ? 8 : 0; }
        p.CachedPSO = {}; StableKey(p, k); out[0] = k[0];
        D3D12_GRAPHICS_PIPELINE_STATE_DESC q = {}; q.VS = p.VS; q.PS = p.PS; q.HS = p.HS; q.DS = p.DS; q.GS = p.GS; q.InputLayout = p.InputLayout; StableKey(q, k); out[1] = k[0];
        q.InputLayout = {}; StableKey(q, k); out[2] = k[0];
    }
    // A stored description as Direct3D 12 wants it (shaders left empty). `elements` and `kept` are the caller's, 64 each.
    static bool Unpack(const unsigned char* desc, UINT32 size, StoredPipeline& s, D3D12_GRAPHICS_PIPELINE_STATE_DESC& p, D3D12_INPUT_ELEMENT_DESC* elements, StoredElement* kept)
    {
        if (size < sizeof s) return false; memcpy(&s, desc, sizeof s); if (s.elements > 64 || size < sizeof s + (size_t)s.elements * sizeof(StoredElement)) return false;
        if (s.elements) memcpy(kept, desc + sizeof s, (size_t)s.elements * sizeof(StoredElement));
        for (UINT i = 0; i < s.elements; ++i) {
            kept[i].name[sizeof kept[i].name - 1] = 0; D3D12_INPUT_ELEMENT_DESC& x = elements[i]; x.SemanticName = kept[i].name; x.SemanticIndex = kept[i].semanticIndex; x.Format = (DXGI_FORMAT)kept[i].format;
            x.InputSlot = kept[i].slot; x.AlignedByteOffset = kept[i].offset; x.InputSlotClass = (D3D12_INPUT_CLASSIFICATION)kept[i].slotClass; x.InstanceDataStepRate = kept[i].stepRate;
        }
        p = {}; p.BlendState = s.blend; p.SampleMask = s.sampleMask; p.RasterizerState = s.raster; p.DepthStencilState = s.depth; TieBias(p);
        if (s.elements) { p.InputLayout.pInputElementDescs = elements; p.InputLayout.NumElements = s.elements; }
        p.IBStripCutValue = (D3D12_INDEX_BUFFER_STRIP_CUT_VALUE)s.stripCut; p.PrimitiveTopologyType = (D3D12_PRIMITIVE_TOPOLOGY_TYPE)s.topologyType; p.NumRenderTargets = s.targets > 8 ? 8 : s.targets;
        for (int i = 0; i < 8; ++i) p.RTVFormats[i] = (DXGI_FORMAT)s.rtvFormats[i]; p.DSVFormat = (DXGI_FORMAT)s.dsvFormat; p.SampleDesc.Count = s.sampleCount ? s.sampleCount : 1; p.SampleDesc.Quality = s.sampleQuality;
        return true;
    }

    // ---- a driver that crashes on an entry ---------------------------------------------------------------------------
    // A compile inside a driver can end the whole process, and it would at every start. Each thread writes down which entry it is at, in a file that is mapped, so that it survives
    // the process: <cache file>.plan.now. Entries found there at the next start were being compiled when the process
    // died: they are left out from then on, and the rest goes on. After three such ends while the picture was held the plan
    // stays off. A new driver starts the file again, as it does the store.
    struct Now { char magic[8]; UINT64 driver; UINT32 ends, skips; UINT64 at[64], skip[512]; };
    HANDLE nowFile = INVALID_HANDLE_VALUE, nowMap = nullptr; Now* now = nullptr; std::unordered_set<UINT64> skip;
    static UINT64 NameOf(const unsigned char* entry, UINT32 size) { const UINT64 h = HashBytes(entry, size); return h ? h : 1; }
    void CloseNow() { if (now) UnmapViewOfFile(now); if (nowMap) CloseHandle(nowMap); if (nowFile != INVALID_HANDLE_VALUE) CloseHandle(nowFile); now = nullptr; nowMap = nullptr; nowFile = INVALID_HANDLE_VALUE; skip.clear(); }
    bool OpenNow()   // false: the plan is to stay off
    {
        CloseNow(); nowFile = CreateFileW((storePath + L".now").c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); if (nowFile == INVALID_HANDLE_VALUE) return true;
        nowMap = CreateFileMappingW(nowFile, nullptr, PAGE_READWRITE, 0, sizeof(Now), nullptr); now = nowMap ? (Now*)MapViewOfFile(nowMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Now)) : nullptr; if (!now) { CloseNow(); return true; }
        const UINT64 driver = HashBytes(&header, sizeof header);
        if (memcmp(now->magic, "F4PSNOW1", 8) || now->driver != driver) { memset(now, 0, sizeof *now); memcpy(now->magic, "F4PSNOW1", 8); now->driver = driver; }
        UINT32 found = 0; for (UINT64& a : now->at) if (a) { if (now->skips < 512) now->skip[now->skips++] = a; a = 0; ++found; } if (now->skips > 512) now->skips = 512;
        if (found) Log("native: pso plan: the last run ended while %u entries were being compiled: they are left out from now on (%u in all; %u such ends)", found, now->skips, now->ends);
        for (UINT32 i = 0; i < now->skips; ++i) skip.insert(now->skip[i]);
        if (now->ends >= 3) { Log("native: pso plan: three runs ended while the plan was compiled: it stays off (delete %ls.now to try again)", storePath.c_str()); return false; }
        return true;
    }

    // ---- lifetime ----------------------------------------------------------------------------------------------------
    // After the cache file was opened (the device's pipeline lock held). `cache` is only read here.
    void Open(const PipelineCache& cache, ID3D12Device* device, ID3D12RootSignature* graphics, ID3D12RootSignature* compute, bool dxil)
    {
        Stop(); char e[64]; on = false;
        planPath = EnvW(L"F4RHI_PSOPLAN_FILE"); if (planPath.empty()) planPath = ExeDir() + L"shader-list.bin";
        if (GetEnvironmentVariableA("F4RHI_PSOPLAN", e, sizeof e) ? atoi(e) <= 0 : GetFileAttributesW(planPath.c_str()) == INVALID_FILE_ATTRIBUTES) return;   // not set: on when the setup made a plan (rhi\setup\setup.ps1)
        if (!cache.active) { Log("native: pso plan: F4RHI_PSOPLAN is set but there is no pipeline cache file (F4RHI_PSOCACHE=0): off"); return; }
        d12 = device; roots[0] = graphics; roots[1] = compute; dxilOn = dxil; header = cache.header; storePath = cache.path + L".plan";
        dataDir = EnvW(L"F4RHI_PSOPLAN_DATA"); if (dataDir.empty()) dataDir = ExeDir() + L"Data";
        command = EnvW(L"F4RHI_PSOPLAN_CMD");
        layerMask = GetEnvironmentVariableA("F4RHI_PSOPLAN_LAYERS", e, sizeof e) ? (UINT)atoi(e) : 7u; if (!layerMask) layerMask = 7;
        holdOn = true; capS = 60; if (GetEnvironmentVariableA("F4RHI_PSOPLAN_HOLD", e, sizeof e)) { const double v = atof(e); if (v <= 0) holdOn = false; else capS = v > 1 ? v : 0; }   // 1: no limit
        SYSTEM_INFO si; GetSystemInfo(&si); threadsHold = si.dwNumberOfProcessors > 3 ? si.dwNumberOfProcessors - 2 : 1; threadsBack = si.dwNumberOfProcessors / 4 ? si.dwNumberOfProcessors / 4 : 1;
        if (GetEnvironmentVariableA("F4RHI_PSOPLAN_THREADS", e, sizeof e) && atoi(e) > 0) threadsHold = (UINT)atoi(e) > 64 ? 64 : (UINT)atoi(e);
        if (GetEnvironmentVariableA("F4RHI_PSOPLAN_BG", e, sizeof e) && atoi(e) > 0) threadsBack = (UINT)atoi(e) > 64 ? 64 : (UINT)atoi(e);
        if (threadsBack > threadsHold) threadsBack = threadsHold;
        keep = GetEnvironmentVariableA("F4RHI_PSOPLAN_KEEP", e, sizeof e) && e[0] == '1'; times = GetEnvironmentVariableA("F4RHI_PSOPLAN_TIMES", e, sizeof e) && e[0] == '1';
        sliceFrom = sliceCount = 0; sliceStep = 1; if (GetEnvironmentVariableA("F4RHI_PSOPLAN_SLICE", e, sizeof e)) { unsigned a = 0, b = 0, c = 1; sscanf_s(e, "%u,%u,%u", &a, &b, &c); sliceFrom = a; sliceCount = b; sliceStep = c ? c : 1; }   // measurements: entries from,count[,every]
        fileKeys.clear(); for (auto& r : cache.index) fileKeys.insert(r.first);
        if (!OpenStore()) return; if (!OpenNow()) { CloseNow(); CloseStore(); return; }
        missFile = CreateFileW((storePath + L".miss").c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        on = true; state = kIdle; planRead = false; firstRun = true; idsReady = false; background = !holdOn;
        Log("native: pso plan on (F4RHI_PSOPLAN): plan %ls, layers 0x%x, %u threads while the picture is held, %u behind the game; %s", planPath.c_str(), layerMask, threadsHold, threadsBack,
            !holdOn ? "the picture is never held (F4RHI_PSOPLAN_HOLD=0)" : capS > 0 ? "the picture is held for F4RHI_PSOPLAN_HOLD seconds at most" : "the picture is held until the plan is through");
    }
    void Stop()
    {
        stop = true; if (manager.joinable()) manager.join(); stop = false;
        if (on) Summary("at its end"); keptLive.clear(); CloseStore(); CloseNow(); on = false; { std::lock_guard<std::mutex> hold(readyLock); ready.clear(); } tried.clear(); state = kIdle; file.clear(); at.clear(); stateOf.clear(); live.clear(); idsReady = false; idFull.clear(); idLayout.clear(); idSet.clear(); idShader.clear();
    }
    void Summary(const char* when)
    {
        Log("native: pso plan %s: %ld entries, %ld compiled this run (%.1f s of threads' time, %.1f MB stored), %ld the store or the cache file had, %ld with a shader the game has not created, %ld the driver refused; draws: %ld pipelines came from the store (%.0f ms creating them), %ld were kept ready, misses: %ld planned but not there yet, %ld a state the plan lacks, %ld an input layout the plan lacks, %ld shaders the plan never puts together, %ld a shader the plan does not know, %ld before the plan was read",
            when, total.load(), made.load(), threadUs.load() / 1e6, bytesStored.load() / 1048576.0, had.load(), notLive.load(), failed.load(), hits, hitMs, readyUsed, miss[0], miss[1], miss[2], miss[3], miss[4], miss[5]);
    }
    bool Holding() const { return on && holdOn && firstRun && state.load(std::memory_order_relaxed) == kRunning && !background.load(std::memory_order_relaxed); }

    // ---- the run -----------------------------------------------------------------------------------------------------
    // Called at a present when the game's shaders are there (`shaders`: every live one by the hash of its original
    // bytecode). Again later when shaders were created after the last run and entries were left for want of them.
    void Run(std::unordered_map<UINT64, Live>&& shaders, unsigned long long liveAt)
    {
        if (!on || state.load() == kRunning) return; if (manager.joinable()) manager.join();
        live = std::move(shaders); liveAtKick = liveAt; { std::lock_guard<std::mutex> hold(aliasLock); aliasNow = alias; }
        firstRun = runs.load() == 0; ++runs; if (!firstRun) background = true;
        state = kRunning; startTick = GetTickCount64(); manager = std::thread([this] { Manage(); });
    }
    bool ReadPlan()
    {
        file.clear(); HANDLE h = CreateFileW(planPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size = {}; GetFileSizeEx(h, &size); if (size.QuadPart < (LONGLONG)sizeof(FileHead) || size.QuadPart > (1ll << 31)) { CloseHandle(h); return false; }
        file.resize((size_t)size.QuadPart); size_t got = 0; while (got < file.size()) { DWORD n = 0; if (!ReadFile(h, file.data() + got, (DWORD)(file.size() - got < (64u << 20) ? file.size() - got : (64u << 20)), &n, nullptr) || !n) break; got += n; }
        CloseHandle(h); if (got != file.size() || memcmp(file.data(), "F4PSOPL1", 8) != 0) { file.clear(); return false; }
        FileHead head; memcpy(&head, file.data(), sizeof head); if (head.version != 1) { file.clear(); return false; }
        return true;
    }
    void RunCommand()
    {
        std::vector<wchar_t> line(command.begin(), command.end()); line.push_back(0); STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi = {}; const ULONGLONG t0 = GetTickCount64();
        if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi)) { Log("native: pso plan: F4RHI_PSOPLAN_CMD could not be started (error %lu)", GetLastError()); return; }
        DWORD code = STILL_ACTIVE; while (WaitForSingleObject(pi.hProcess, 200) == WAIT_TIMEOUT && !stop && GetTickCount64() - t0 < 1800000) {}
        GetExitCodeProcess(pi.hProcess, &code); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        Log("native: pso plan: F4RHI_PSOPLAN_CMD ran for %.1f s and ended with %lu%s", (GetTickCount64() - t0) / 1000.0, code, code == STILL_ACTIVE ? " (still running: not waited for any longer)" : "");
    }
    // The process's committed memory and the video memory it holds on the plan's adapter, in MB.
    void MemoryNow(double out[2]) const
    {
        out[0] = out[1] = 0; PROCESS_MEMORY_COUNTERS_EX pm = {}; pm.cb = sizeof pm; if (K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&pm, sizeof pm)) out[0] = pm.PrivateUsage / 1048576.0;
        ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter3> adapter; DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
        if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumAdapterByLuid(d12->GetAdapterLuid(), IID_PPV_ARGS(&adapter))) && SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) out[1] = info.CurrentUsage / 1048576.0;
    }
    void Manage()
    {
        if (!planRead) {
            planRead = true; const UINT64 fingerprint = DataFingerprint(dataDir); bool have = ReadPlan(); FileHead head = {}; if (have) memcpy(&head, file.data(), sizeof head);
            if ((!have || head.fingerprint != fingerprint) && !command.empty()) {
                Log("native: pso plan: %ls %s; running F4RHI_PSOPLAN_CMD", planPath.c_str(), have ? "was made for other game data" : "is not there or not a plan");
                RunCommand(); have = ReadPlan(); if (have) memcpy(&head, file.data(), sizeof head);
            }
            if (!have) { Log("native: pso plan: no plan file (%ls; devtools\\pso_scan.py auto <Data> <file> makes it): nothing is compiled ahead", planPath.c_str()); total = 0; state = kDone; return; }
            size_t p = sizeof head; long skipped = 0;
            while (p + 8 <= file.size()) {
                UINT32 size, layer; memcpy(&size, file.data() + p, 4); memcpy(&layer, file.data() + p + 4, 4); if (size < sizeof(StoredPipeline) || (size & 7) || p + 8 + size > file.size()) break;
                if (layer >= 1 && layer <= 32 && (layerMask >> (layer - 1) & 1)) at.push_back((UINT32)p); else ++skipped; p += 8 + (size_t)size;
            }
            if (sliceCount) { const size_t from = sliceFrom < at.size() ? sliceFrom : at.size(), to = from + sliceCount < at.size() ? from + sliceCount : at.size(); std::vector<UINT32> part; for (size_t i = from; i < to; i += sliceStep) part.push_back(at[i]); at.swap(part); }   // (F4RHI_PSOPLAN_SLICE, for measurements)
            stateOf.assign(at.size(), 0); total = (long)at.size();
            // what the plan holds, for the miss log
            for (UINT32 o : at) {
                UINT32 size; memcpy(&size, file.data() + o, 4); StoredPipeline s; D3D12_GRAPHICS_PIPELINE_STATE_DESC d; D3D12_INPUT_ELEMENT_DESC el[64]; StoredElement kept[64];
                if (!Unpack(file.data() + o + 8, size, s, d, el, kept) || s.compute) continue;
                UINT64 names[5], id[3]; for (int v = 0; v < 2; ++v) {   // as the game's shaders, and with the replaced ones
                    bool differs = false; for (int i = 0; i < 5; ++i) { names[i] = s.shader[i][0]; if (v) { auto a = aliasNow.find(names[i]); if (a != aliasNow.end()) { names[i] = a->second; differs = true; } } idShader.insert(names[i]); }
                    if (v && !differs) break; Ids(d, names, id); idFull.insert(id[0]); idLayout.insert(id[1]); idSet.insert(id[2]);
                }
            }
            idsReady = true; size_t swapped = 0; { std::unordered_set<UINT64> from; for (UINT32 o : at) { StoredPipeline s; memcpy(&s, file.data() + o + 8, sizeof s); for (int i = 0; i < 5; ++i) if (s.shader[i][0]) from.insert(s.shader[i][0]); } for (auto& a : aliasNow) swapped += from.count(a.first); }
            Log("native: pso plan: %ls: %ld entries (%ld of layers switched off), made for game data %016llx%s; %zu sets of shaders, %zu with an input layout; %zu shaders live, %zu replaced by our own, %zu of those in the plan",
                planPath.c_str(), total.load(), skipped, head.fingerprint, head.fingerprint == fingerprint ? "" : fingerprint ? ", which is NOT the data in place: the plan is used as it is (stale)" : " (no Data folder found to compare)", idSet.size(), idLayout.size(), live.size(), aliasNow.size(), swapped);
        } else { long again = 0; for (unsigned char& s : stateOf) if (s == 2) { s = 0; ++again; } notLive = 0; examined -= again; Log("native: pso plan: shaders were created since the last run: %ld entries looked at again", again); }
        next = 0; const long made0 = made.load(), failed0 = failed.load(); const ULONGLONG t0 = GetTickCount64(); double memory0[2], memory1[2]; MemoryNow(memory0);
        if (now && Holding()) ++now->ends;   // taken back below: what stays is an end in between
        std::vector<std::thread> workers; for (UINT w = 0; w < threadsHold; ++w) workers.emplace_back([this, w] { Work(w); });
        for (auto& t : workers) t.join(); if (now) now->ends = 0;
        const double seconds = (GetTickCount64() - t0) / 1000.0;
        Log("native: pso plan: run %ld through in %.1f s%s: %ld pipelines compiled (%.1f a second; %.1f ms each on its thread), %ld refused by Direct3D 12 (%ld so far refused with the replacement shaders and then tried with the game's own), %ld left for want of a live shader; the store holds %zu, %.1f MB",
            runs.load(), seconds, stop ? " (stopped)" : "", made.load() - made0, seconds > 0 ? (made.load() - made0) / seconds : 0.0, made.load() > 0 ? threadUs.load() / 1000.0 / made.load() : 0.0, failed.load() - failed0, dxilRefused.load(), notLive.load(), slots.size(), dataEnd / 1048576.0);
        if (keep) { MemoryNow(memory1); Log("native: pso plan: F4RHI_PSOPLAN_KEEP: %zu pipelines kept alive: the process's committed memory went from %.0f to %.0f MB, its video memory from %.0f to %.0f MB", keptLive.size(), memory0[0], memory1[0], memory0[1], memory1[1]); }
        if (times) SayTimes(); if (!stop) KeepSlow();
        state = kDone;
    }
    // F4RHI_PSOPLAN_TIMES=1, a measurement: every entry the store has is created from its stored form; how long by size.
    struct Timed { UINT32 size; float ms; }; std::mutex timedLock; std::vector<Timed> timed; bool times = false;
    void TimeStored(const UINT64 key[2], const StoredPipeline& s, D3D12_GRAPHICS_PIPELINE_STATE_DESC p, D3D12_COMPUTE_PIPELINE_STATE_DESC c, const LARGE_INTEGER& f)
    {
        std::vector<unsigned char> blob; if (!Take(key, blob)) return; ComPtr<ID3D12PipelineState> pso; LARGE_INTEGER t0, t1; p.CachedPSO.pCachedBlob = c.CachedPSO.pCachedBlob = blob.data(); p.CachedPSO.CachedBlobSizeInBytes = c.CachedPSO.CachedBlobSizeInBytes = blob.size();
        QueryPerformanceCounter(&t0); const HRESULT hr = s.compute ? d12->CreateComputePipelineState(&c, IID_PPV_ARGS(&pso)) : d12->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso)); QueryPerformanceCounter(&t1); if (FAILED(hr)) return;
        const float ms = (float)((t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart); std::lock_guard<std::mutex> hold(timedLock); timed.push_back({ (UINT32)blob.size(), ms }); if (keep) keptLive.push_back(pso);
        if (ms > 4) Log("native: pso plan: slow from its stored form: %.1f ms, %.1f KB, key %016llx, vs %016llx ps %016llx hs %016llx ds %016llx", ms, blob.size() / 1024.0, key[0], s.shader[0][0], s.shader[1][0], s.shader[2][0], s.shader[3][0]);
    }
    void SayTimes()
    {
        static const UINT32 edge[] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 96, 4096 };
        for (int i = 0; i + 1 < (int)(sizeof edge / sizeof edge[0]); ++i) {
            std::vector<float> t; for (const Timed& x : timed) if (x.size >= edge[i] * 1024 && x.size < edge[i + 1] * 1024) t.push_back(x.ms); if (t.empty()) continue;
            std::sort(t.begin(), t.end()); double sum = 0; for (float v : t) sum += v; Log("native: pso plan: from the stored form, %u to %u KB: %zu pipelines, %.2f ms on average, median %.2f, 95 %% %.2f, longest %.2f", edge[i], edge[i + 1], t.size(), sum / t.size(), t[t.size() / 2], t[t.size() * 95 / 100], t.back());
        }
        timed.clear();
    }
    // ---- kept ready --------------------------------------------------------------------------------------------------
    // Some pipelines the driver compiles again although it is given its own stored form (NVIDIA 621.47: the water's
    // pixel shaders, 11 to 17 ms each time; all others load in 0.3 to 0.6 ms). So each set of shaders is tried once with
    // its stored form, and every entry of a set that took longer than kSlowMs is created here and held for its draw.
    static constexpr float kSlowMs = 4; static constexpr size_t kReadyMost = 1500;
    std::mutex readyLock; std::unordered_map<UINT64, std::pair<UINT64, ComPtr<ID3D12PipelineState>>> ready; std::unordered_set<UINT64> tried; std::atomic<long> readyMade{ 0 }; long readyUsed = 0;
    ComPtr<ID3D12PipelineState> TakeReady(const UINT64 key[2])
    {
        ComPtr<ID3D12PipelineState> got; if (!on) return got; std::lock_guard<std::mutex> hold(readyLock); auto it = ready.find(key[0]); if (it == ready.end() || it->second.first != key[1]) return got;
        got.Swap(it->second.second); ready.erase(it); ++readyUsed; return got;
    }
    // Entry i from its stored form; how long the driver took, in ms, or less than 0 (not in the store, or refused: the draw sorts that out).
    float FromStore(size_t i, UINT64 key[2], ComPtr<ID3D12PipelineState>& pso)
    {
        UINT32 size; memcpy(&size, file.data() + at[i], 4); StoredPipeline s; D3D12_GRAPHICS_PIPELINE_STATE_DESC p; D3D12_INPUT_ELEMENT_DESC el[64]; StoredElement kept[64]; if (!Unpack(file.data() + at[i] + 8, size, s, p, el, kept) || s.compute) return -1;
        const Live* ls[5] = {}; bool allDxil = dxilOn; for (int k = 0; k < 5; ++k) if (s.shader[k][0]) { ls[k] = Resolve(s.shader[k][0]); if (!ls[k]) return -1; if (!ls[k]->dxil) allDxil = false; }
        for (int originals = allDxil ? 0 : 1; originals < 2; ++originals) {
            D3D12_SHADER_BYTECODE code[5] = {}; for (int k = 0; k < 5; ++k) if (ls[k]) { code[k].pShaderBytecode = originals ? ls[k]->bytes : ls[k]->dxil; code[k].BytecodeLength = originals ? ls[k]->size : ls[k]->dxilSize; }
            p.pRootSignature = roots[0]; p.VS = code[0]; p.PS = code[1]; p.HS = code[2]; p.DS = code[3]; p.GS = code[4]; StableKey(p, key); std::vector<unsigned char> blob; if (fileKeys.count(key[0])) return -1; if (!Take(key, blob)) continue;
            p.CachedPSO.pCachedBlob = blob.data(); p.CachedPSO.CachedBlobSizeInBytes = blob.size(); LARGE_INTEGER t0, t1, f; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0); const HRESULT hr = d12->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso)); QueryPerformanceCounter(&t1);
            return FAILED(hr) ? -1 : (float)((t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart);
        }
        return -1;
    }
    template <class F> void OnThreads(size_t count, UINT most, F each)
    {
        std::atomic<size_t> take{ 0 }; std::vector<std::thread> t; UINT n = background.load() ? threadsBack : threadsHold; if (n > most) n = most;
        for (UINT w = 0; w < n; ++w) t.emplace_back([&] { if (background.load()) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); for (size_t i; !stop.load(std::memory_order_relaxed) && (i = take++) < count;) each(i); });
        for (auto& x : t) x.join();
    }
    void KeepSlow()
    {
        const ULONGLONG t0 = GetTickCount64(); double m0[2], m1[2]; MemoryNow(m0); std::unordered_map<UINT64, std::vector<UINT32>> sets; std::vector<UINT64> order;
        for (size_t i = 0; i < at.size(); ++i) {
            if (stateOf[i] != 1) continue; StoredPipeline s; memcpy(&s, file.data() + at[i] + 8, sizeof s); if (s.compute) continue; KeyHash h; for (int k = 0; k < 5; ++k) h.Add(s.shader[k][0]);
            if (tried.count(h.a)) continue; auto& v = sets[h.a]; if (v.empty()) order.push_back(h.a); v.push_back((UINT32)i);
        }
        std::vector<float> took(order.size(), -1.0f); std::vector<UINT32> make;
        auto one = [&](size_t n) { float best = -1; for (UINT32 i : sets[order[n]]) { UINT64 key[2]; ComPtr<ID3D12PipelineState> pso; best = FromStore(i, key, pso); if (best >= 0) break; } return best; };
        OnThreads(order.size(), 64, [&](size_t n) { took[n] = one(n); });
        // (with every core busy a quick one is sometimes slow as well: those over the mark are tried again, up to twice, two at a time)
        for (int again = 0; again < 2; ++again) { std::vector<size_t> over; for (size_t n = 0; n < order.size(); ++n) if (took[n] > kSlowMs) over.push_back(n); OnThreads(over.size(), 2, [&](size_t k) { const float t = one(over[k]); if (t >= 0 && t < took[over[k]]) took[over[k]] = t; }); }
        size_t slow = 0; float longest = 0; for (size_t n = 0; n < order.size(); ++n) { tried.insert(order[n]); if (took[n] <= kSlowMs) continue; ++slow; if (took[n] > longest) longest = took[n]; auto& v = sets[order[n]]; make.insert(make.end(), v.begin(), v.end()); }
        size_t have; { std::lock_guard<std::mutex> hold(readyLock); have = ready.size(); } const size_t wanted = make.size(); if (make.size() + have > kReadyMost) make.resize(kReadyMost > have ? kReadyMost - have : 0);
        const double tried_s = (GetTickCount64() - t0) / 1000.0; const long made0 = readyMade.load(); OnThreads(make.size(), 64, [&](size_t n) { UINT64 key[2]; ComPtr<ID3D12PipelineState> pso; if (FromStore(make[n], key, pso) < 0) return; ++readyMade; std::lock_guard<std::mutex> hold(readyLock); ready[key[0]] = { key[1], pso }; });
        MemoryNow(m1); if (order.size()) Log("native: pso plan: %zu sets of shaders tried from their stored form: %zu took over %.0f ms (the longest %.0f), so their %zu pipelines are kept ready: %ld made; %.1f s to try, %.1f s in all, %.0f MB of memory", order.size(), slow, kSlowMs, longest, wanted, readyMade.load() - made0, tried_s, (GetTickCount64() - t0) / 1000.0, m1[0] - m0[0]);
    }
    const Live* Resolve(UINT64 name) const
    {
        auto a = aliasNow.find(name); if (a != aliasNow.end()) { auto it = live.find(a->second); if (it != live.end()) return &it->second; }
        auto it = live.find(name); return it == live.end() ? nullptr : &it->second;
    }
    void Work(UINT w)
    {
        bool lowered = false; LARGE_INTEGER f; QueryPerformanceFrequency(&f);
        for (;;) {
            if (now && w < 64) now->at[w] = 0;
            if (stop.load(std::memory_order_relaxed)) break;
            if (background.load(std::memory_order_relaxed)) { if (now && now->ends) now->ends = 0; if (w >= threadsBack) break; if (!lowered) { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); lowered = true; } }
            const size_t i = next++; if (i >= at.size()) break; if (stateOf[i]) continue;
            UINT32 size; memcpy(&size, file.data() + at[i], 4); StoredPipeline s; D3D12_GRAPHICS_PIPELINE_STATE_DESC p; D3D12_INPUT_ELEMENT_DESC el[64]; StoredElement kept[64];
            if (!Unpack(file.data() + at[i] + 8, size, s, p, el, kept)) { stateOf[i] = 1; ++examined; ++failed; continue; }
            const UINT64 name = NameOf(file.data() + at[i] + 8, size); if (skip.count(name)) { stateOf[i] = 1; ++examined; ++failed; continue; }
            const Live* ls[5] = {}; bool all = true, allDxil = dxilOn;
            for (int k = 0; k < 5 && all; ++k) if (s.shader[k][0]) { ls[k] = Resolve(s.shader[k][0]); if (!ls[k]) all = false; else if (!ls[k]->dxil) allDxil = false; }
            if (!all || !ls[0]) { stateOf[i] = 2; ++notLive; ++examined; continue; }
            UINT64 key[2]; ComPtr<ID3D12PipelineState> pso; HRESULT hr = E_FAIL; LARGE_INTEGER t0, t1; D3D12_COMPUTE_PIPELINE_STATE_DESC c = {}; bool known = false;
            stateOf[i] = 1; ++examined;
            for (int originals = allDxil ? 0 : 1; originals < 2; ++originals) {   // as a draw does it: the replacements first; if Direct3D 12 refuses that pipeline, the game's own bytecode
                D3D12_SHADER_BYTECODE code[5] = {}; for (int k = 0; k < 5; ++k) if (ls[k]) { code[k].pShaderBytecode = originals ? ls[k]->bytes : ls[k]->dxil; code[k].BytecodeLength = originals ? ls[k]->size : ls[k]->dxilSize; }
                if (s.compute) { c.pRootSignature = roots[1]; c.CS = code[0]; StableKey(c, key); }
                else { p.pRootSignature = roots[0]; p.VS = code[0]; p.PS = code[1]; p.HS = code[2]; p.DS = code[3]; p.GS = code[4]; StableKey(p, key); }
                if (fileKeys.count(key[0]) || Has(key)) { known = true; break; }
                if (now && w < 64) now->at[w] = name;
                QueryPerformanceCounter(&t0);
                hr = s.compute ? d12->CreateComputePipelineState(&c, IID_PPV_ARGS(&pso)) : d12->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pso));
                QueryPerformanceCounter(&t1); threadUs += (t1.QuadPart - t0.QuadPart) * 1000000 / f.QuadPart;
                if (SUCCEEDED(hr) || IsLoss(hr)) break;
                if (!originals) ++dxilRefused;
            }
            if (known) { ++had; if (times) TimeStored(key, s, p, c, f); continue; }
            if (FAILED(hr)) {
                if (failed++ < 24) Log("native: pso plan: an entry's pipeline -> 0x%08lx (%s; original hashes vs %016llx ps %016llx hs %016llx ds %016llx; %u elements, %u targets format %u, depth format %u)", hr, allDxil ? "with the replacement shaders and with the game's own" : "the game's own shaders", s.shader[0][0], s.shader[1][0], s.shader[2][0], s.shader[3][0], s.elements, s.targets, s.rtvFormats[0], s.dsvFormat);
                if (IsLoss(hr)) { stop = true; break; } continue;
            }
            ComPtr<ID3DBlob> blob; if (SUCCEEDED(pso->GetCachedBlob(&blob)) && blob && blob->GetBufferSize()) Append(key, blob->GetBufferPointer(), blob->GetBufferSize());
            if (keep) { std::lock_guard<std::mutex> k(keptLock); keptLive.push_back(pso); }
            const long n = ++made; if ((n % 5000) == 0) Log("native: pso plan: %ld pipelines compiled, %ld of %ld entries looked at, %.0f s after the start", n, examined.load(), total.load(), (GetTickCount64() - startTick) / 1000.0);
        }
    }

    // ---- draws -------------------------------------------------------------------------------------------------------
    // A draw needed a pipeline that neither the cache file nor the store had (the device's pipeline lock). `names`: the
    // hashes of the original bytecode of the shaders bound.
    void Miss(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& p, const UINT64 names[5], const UINT64 key[2])
    {
        if (!on) return; int why = 5; static const char* const text[6] = { "planned, but not compiled when the draw came (or its shaders were not live then, or the driver refused it)", "a state the plan does not have for these shaders and this input layout", "an input layout the plan does not have for these shaders", "shaders the plan never puts together", "a shader the plan does not know (not one of the game's package)", "before the plan was read" };
        if (idsReady.load()) { UINT64 id[3]; Ids(p, names, id); if (idFull.count(id[0])) why = 0; else if (idLayout.count(id[1])) why = 1; else if (idSet.count(id[2])) why = 2; else { why = 3; for (int i = 0; i < 5; ++i) if (names[i] && !idShader.count(names[i])) why = 4; } }
        ++miss[why];
        if (missSaid++ < 600) Log("native: pso plan: miss %016llx: %s (original hashes vs %016llx ps %016llx hs %016llx ds %016llx; %u elements; %u targets format %d, depth format %d; blend %d %d>%d; depth %d write %d func %d, stencil %d; cull %d bias %d; topology %d)", key[0], text[why], names[0], names[1], names[2], names[3],
            p.InputLayout.NumElements, p.NumRenderTargets, (int)p.RTVFormats[0], (int)p.DSVFormat, (int)p.BlendState.RenderTarget[0].BlendEnable, (int)p.BlendState.RenderTarget[0].SrcBlend, (int)p.BlendState.RenderTarget[0].DestBlend,
            (int)p.DepthStencilState.DepthEnable, (int)p.DepthStencilState.DepthWriteMask, (int)p.DepthStencilState.DepthFunc, (int)p.DepthStencilState.StencilEnable, (int)p.RasterizerState.CullMode, (int)p.RasterizerState.DepthBias, (int)p.PrimitiveTopologyType);
        std::vector<unsigned char> d; if (missFile == INVALID_HANDLE_VALUE || !PipelineCache::Describe(p, d)) return;
        StoredPipeline s; memcpy(&s, d.data(), sizeof s); for (int i = 0; i < 5; ++i) { s.shader[i][0] = names[i]; s.shader[i][1] = 0; } memcpy(d.data(), &s, sizeof s);
        const UINT32 head[2] = { (UINT32)d.size(), (UINT32)why }; DWORD n; WriteFile(missFile, head, sizeof head, &n, nullptr); WriteFile(missFile, d.data(), (DWORD)d.size(), &n, nullptr);
    }
};

}   // namespace n11
