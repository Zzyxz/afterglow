// Native mode: the heap pool (F4RHI_PLACED=2; off in the code, on in the play configuration; docs\port\CHANGES.md 3.12; dev notes resource_creation.md).
//
// A committed resource is one allocation of the system's each: 0.3 to 0.9 ms to create as a rule, tens of milliseconds
// now and then, and in the game 100 to 200 ms were seen for one 5 MB texture on the resource-creator thread while the
// main thread waited for that thread. A resource placed in a heap that is already there costs 0.03 ms whatever else the
// GPU or the system is doing. So with the pool on, a create call of the game never makes a heap as a rule:
//
//   - buffers, sampled textures up to 8 MB and sampled textures up to 64 MB are placed in heaps of three kinds (64 MB,
//     64 MB, 128 MB), WITH OR WITHOUT initial data: what comes without data is filled with zeros by a copy from a page
//     of zeros (Direct3D 11 hands such resources out zeroed; a reused range is not). The game's streamed textures are of
//     this sort: the new mips come as data, the ones the old texture already has do not;
//   - a range is a run of 64 KB units. The free runs of a kind are kept by size (best fit: the smallest run that is
//     large enough, an exact fit first, which is the rule for the game's textures: few sizes, each many times) and
//     per heap by place, so a freed range joins its free neighbours at once;
//   - a worker thread of the pool's keeps one empty heap of each kind in use ahead (F4RHI_PLACED_AHEAD=0: not), so the
//     heap a create call finds full was replaced before; only when the worker has not kept up is a heap made on the
//     calling thread (counted: `inline`);
//   - heaps are made with D3D12_HEAP_FLAG_CREATE_NOT_ZEROED (F4RHI_PLACED_ZEROED=1: zeroed): everything placed is
//     written in full before it can be read;
//   - a heap that has been empty for F4RHI_PLACED_TRIMSEC seconds (20; 0: never) is released by the worker, one per half
//     second, the spare one per kind excepted; the heaps' total is capped so that ALL video memory of the process stays
//     under a ceiling (CeilingMb: by the card, 16 GB at most; F4RHI_PLACED_MB=<MB> caps the heaps alone), above it resources are
//     committed as before.
// Render targets, depth buffers, unordered-access, multisampled, dynamic, staging and shared textures, and anything
// larger than its kind allows stay committed.
//
// Lifetime. A range is given back in one place, Hold::Release, after the Direct3D 12 resource in it has been released
// for good. The Hold is what the dying Direct3D 11 object buries (Device::Bury) instead of the resource. So a range is
// free again only when (1) the caller and the layer hold the Direct3D 11 object no more, (2) a submit of the immediate
// context that came after that has been finished by the GPU (Device::limbo: the object's destructor runs then), and
// (3) the fence value of two submits after the burial has been passed (Device::graveyard). Command lists recorded on
// deferred contexts pin the objects they name until they have run. Nothing in the pool is reused or released on any
// other path; a heap is released only when all of it is one free run, which says every resource placed in it is gone.
#pragma once
#include "n11_core.h"
#include "../options/options.h"   // f4opt::Env: F4RHI_PLACED may come from f4rhi.ini

namespace n11 {

struct HeapPool {
    enum { kUnit = 65536, kBuffers = 0, kTextures = 1, kLarge = 2, kKinds = 3, kZeroBytes = 32 << 20 };
    struct Heap { ComPtr<ID3D12Heap> heap; UINT units = 0, freeUnits = 0, id = 0; std::map<UINT, UINT> runs; /* free runs: first unit -> units */ ULONGLONG emptySince = 0; };
    struct Run { UINT units, heapId, first; Heap* heap; bool operator<(const Run& o) const { return units != o.units ? units < o.units : heapId != o.heapId ? heapId < o.heapId : first < o.first; } };   // (of equal runs the one in the oldest heap: the newest heaps empty first)
    struct Kind { std::vector<std::unique_ptr<Heap>> heaps; std::set<Run> bySize; UINT heapUnits = 1024, maxUnits = 128, nextId = 0; bool used = false; };
    Kind kinds[kKinds]; std::mutex lock; ID3D12Device* device = nullptr; UploadPool* upload = nullptr;
    int level = -1; bool ahead = true, zeroed = false, noData = true, uploadAhead = true; UINT64 budget = 8192ull << 20, commitFloor = 3072ull << 20; ULONGLONG trimMs = 20000;
    // The system's commit: every heap is charged to it when made, like a committed resource. Nothing is made ahead
    // while less than commitFloor is left (F4RHI_PLACED_COMMITMB, 3072), empty heaps then go after 2 s and the spare
    // ones with them, and a create call makes a heap only if 1 GB would still be left after it (else the resource is
    // committed: the same charge, but only for what it needs).
    static UINT64 CommitLeft() { MEMORYSTATUSEX m = {}; m.dwLength = sizeof m; return GlobalMemoryStatusEx(&m) ? m.ullAvailPageFile : ~0ull; }
    std::atomic<UINT64> commitShy{ 0 };
    std::atomic<UINT64> placedNow{ 0 }, placedEver{ 0 }, unitsNow{ 0 }, heapBytes{ 0 }, heapsNow{ 0 }, heapsMade{ 0 }, heapsInline{ 0 }, heapsReleased{ 0 }, overBudget{ 0 }, zeroFilled{ 0 }, tooLarge{ 0 }, badFree{ 0 };
    // a page of zeros in upload memory: the source of the copies that fill what came without data (made by the worker at the start)
    ComPtr<ID3D12Resource> zeroPage; std::atomic<UINT64> zeroBytes{ 0 };
    // the worker
    std::thread worker; std::mutex workLock; std::condition_variable wake; bool stop = false, poked = false;

    static int EnvInt(const char* name, int otherwise) { char e[32]; return f4opt::Env(name, e, sizeof e) && e[0] ? atoi(e) : otherwise; }
    // The ceiling for this card: what Windows gives this program at the start less 6 %, never over 16 GB, however large the card
    // (F4RHI_VRAM_MB lowers it). It is for ALL video memory of the process. The renderer says every few frames how much is in use
    // outside the pool (Outside, below), and a heap is made only while that and the heaps together stay under it.
    enum { kMostMb = 16384 };
    static int CeilingMb(double cardMb) { const int asked = EnvInt("F4RHI_VRAM_MB", 0), most = asked >= 2048 && asked < kMostMb ? asked : kMostMb, card = (int)(cardMb * 0.94); return cardMb > 0 && card < most ? card : most; }
    std::atomic<UINT64> outside{ 0 }, ceiling{ ~0ull }; std::atomic<bool> tight{ false }; std::atomic<UINT64> overCeiling{ 0 };
    void Outside(UINT64 usage, UINT64 most, bool nearIt) { const UINT64 mine = heapBytes.load(); outside = usage > mine ? usage - mine : 0; ceiling = most; if (nearIt != tight.exchange(nearIt) && nearIt) Poke(); }
    double cardMb = 0;
    int AutoMb()
    {
        ComPtr<IDXGIFactory4> factory; ComPtr<IDXGIAdapter3> adapter; DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
        if (device && SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter))) &&
            SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) cardMb = info.Budget / 1048576.0;
        return CeilingMb(cardMb);
    }
    // 0: off. 1: the first form (n11_place.h: only resources created with all their contents, heaps made under the lock,
    // never released). 2: this pool.
    int Level()
    {
        if (level < 0) {
            level = EnvInt("F4RHI_PLACED", 0); if (level < 0 || level > 2) level = 0;
            if (level == 2) {
                ahead = EnvInt("F4RHI_PLACED_AHEAD", 1) != 0; zeroed = EnvInt("F4RHI_PLACED_ZEROED", 0) != 0; noData = EnvInt("F4RHI_PLACED_NODATA", 1) != 0; uploadAhead = EnvInt("F4RHI_PLACED_UPLOAD", 1) != 0;
                const int asked = EnvInt("F4RHI_PLACED_MB", 0), mb = asked > 0 ? asked : AutoMb(); budget = (UINT64)(mb < 256 ? 256 : mb) << 20; commitFloor = (UINT64)(unsigned)EnvInt("F4RHI_PLACED_COMMITMB", 3072) << 20; const int trim = EnvInt("F4RHI_PLACED_TRIMSEC", 20); trimMs = trim <= 0 ? 0 : (ULONGLONG)trim * 1000;
                kinds[kLarge].heapUnits = 2048; kinds[kLarge].maxUnits = 1024;
                Log("native: buffers and sampled textures are placed in pooled heaps (F4RHI_PLACED=2): heaps %s, %s; resources without data %s; upload pages %s; at most %llu MB of heaps (%s, %.0f MB); nothing ahead while the system has less than %llu MB of commit left (now %llu MB); empty heaps released after %s",
                    ahead ? "kept one ahead by a worker" : "made when needed (F4RHI_PLACED_AHEAD=0)", zeroed ? "zeroed (F4RHI_PLACED_ZEROED=1)" : "not zeroed", noData ? "placed and zero-filled" : "committed (F4RHI_PLACED_NODATA=0)",
                    uploadAhead ? "made outside the lock and ahead" : "as before (F4RHI_PLACED_UPLOAD=0)", budget >> 20, asked > 0 ? "F4RHI_PLACED_MB; card not asked" : "by the video memory this program may use", cardMb, commitFloor >> 20, CommitLeft() >> 20, trimMs ? "the F4RHI_PLACED_TRIMSEC seconds" : "never (F4RHI_PLACED_TRIMSEC=0)");
            }
        }
        return level;
    }
    bool On() { return Level() == 2; }

    // ---- ranges (lock held) -------------------------------------------------------------------------------------------
    Heap* AllocLocked(Kind& k, UINT units, UINT& first)
    {
        auto it = k.bySize.lower_bound(Run{ units, 0, 0, nullptr }); if (it == k.bySize.end()) return nullptr;
        const Run r = *it; k.bySize.erase(it); Heap* h = r.heap; h->runs.erase(r.first);
        if (r.units > units) { h->runs[r.first + units] = r.units - units; k.bySize.insert(Run{ r.units - units, h->id, r.first + units, h }); }
        h->freeUnits -= units; first = r.first; return h;
    }
    void AddHeapLocked(Kind& k, std::unique_ptr<Heap> h) { h->id = k.nextId++; h->runs[0] = h->units; k.bySize.insert(Run{ h->units, h->id, 0, h.get() }); k.heaps.push_back(std::move(h)); }
    bool HasEmptyLocked(const Kind& k) const { for (auto& h : k.heaps) if (h->freeUnits == h->units) return true; return false; }
    void Free(UINT kind, Heap* h, UINT first, UINT units)
    {
        std::lock_guard<std::mutex> hold(lock); Kind& k = kinds[kind];
        auto next = h->runs.lower_bound(first); bool bad = first + units > h->units || (next != h->runs.end() && next->first < first + units);
        if (!bad && next != h->runs.begin()) { auto prev = std::prev(next); if (prev->first + prev->second > first) bad = true; }
        if (bad) { if (badFree++ < 4) Log("native: heap pool: a range was given back that was not taken (kind %u, %u units at %u)", kind, units, first); return; }
        UINT start = first, count = units;
        if (next != h->runs.end() && next->first == first + units) { count += next->second; k.bySize.erase(Run{ next->second, h->id, next->first, h }); next = h->runs.erase(next); }
        if (next != h->runs.begin()) { auto prev = std::prev(next); if (prev->first + prev->second == first) { start = prev->first; count += prev->second; k.bySize.erase(Run{ prev->second, h->id, prev->first, h }); h->runs.erase(prev); } }
        h->runs[start] = count; k.bySize.insert(Run{ count, h->id, start, h });
        h->freeUnits += units; if (h->freeUnits == h->units) h->emptySince = GetTickCount64(); --placedNow; unitsNow -= units;
    }    struct Hold final : IUnknown {
        std::atomic<ULONG> refs{ 1 }; HeapPool* pool; ComPtr<ID3D12Resource> res; Heap* heap; UINT kind, first, units;
        Hold(HeapPool* p, UINT k, Heap* h, UINT f, UINT u) : pool(p), heap(h), kind(k), first(f), units(u) {}
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override { if (!out) return E_POINTER; if (riid == __uuidof(IUnknown)) { *out = this; AddRef(); return S_OK; } *out = nullptr; return E_NOINTERFACE; }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
        ULONG STDMETHODCALLTYPE Release() override { ULONG r = --refs; if (!r) { res.Reset(); pool->Free(kind, heap, first, units); delete this; } return r; }   // the resource first, then its memory
    };

    // ---- heaps ----------------------------------------------------------------------------------------------------------
    std::unique_ptr<Heap> MakeHeap(UINT kind)
    {
        const Kind& k = kinds[kind]; const UINT64 bytes = (UINT64)k.heapUnits * kUnit;
        if (heapBytes.load() + bytes > budget) { if (!overBudget++) Log("native: heap pool: %llu MB of heaps are in use, the limit (F4RHI_PLACED_MB); resources are committed until some are released", heapBytes.load() >> 20); return nullptr; }
        if (outside.load() + heapBytes.load() + bytes > ceiling.load()) { if (!overCeiling++) Log("native: heap pool: %llu MB of heaps and %llu MB outside them: another heap would pass the ceiling of %llu MB; resources are committed until there is room", heapBytes.load() >> 20, outside.load() >> 20, ceiling.load() >> 20); return nullptr; }
        D3D12_HEAP_DESC d = {}; d.SizeInBytes = bytes; d.Properties.Type = D3D12_HEAP_TYPE_DEFAULT; d.Alignment = kUnit;
        d.Flags = (kind == kBuffers ? D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS : D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES) | (zeroed ? D3D12_HEAP_FLAG_NONE : D3D12_HEAP_FLAG_CREATE_NOT_ZEROED);
        auto h = std::make_unique<Heap>(); HRESULT hr;
        { CreateTimed t(kCsHeap, bytes); hr = device->CreateHeap(&d, IID_PPV_ARGS(&h->heap)); }
        if (FAILED(hr) && !zeroed) { d.Flags &= ~D3D12_HEAP_FLAG_CREATE_NOT_ZEROED; hr = device->CreateHeap(&d, IID_PPV_ARGS(&h->heap)); if (SUCCEEDED(hr)) { zeroed = true; Log("native: heap pool: this system refuses heaps that are not zeroed; zeroed ones are made"); } }
        if (FAILED(hr)) { static std::atomic<int> said{ 0 }; if (said++ < 4) Log("native: heap pool: a heap of %llu MB could not be made (0x%08lx): committed resources are used", bytes >> 20, hr); return nullptr; }
        h->units = h->freeUnits = k.heapUnits; h->emptySince = GetTickCount64(); heapBytes += bytes; ++heapsNow; ++heapsMade; return h;
    }
    void Poke() { { std::lock_guard<std::mutex> hold(workLock); poked = true; } wake.notify_one(); }
    void Start()   // (Device::Init, when the pool is on)
    {
        if (worker.joinable()) return;
        worker = std::thread([this] { t_layerWorker = true; if (HMODULE k = GetModuleHandleA("kernel32.dll")) if (auto name = reinterpret_cast<HRESULT (WINAPI*)(HANDLE, PCWSTR)>(GetProcAddress(k, "SetThreadDescription"))) name(GetCurrentThread(), L"f4rhi heap pool"); Work(); });
    }
    void Stop()
    {
        if (!worker.joinable()) return;
        { std::lock_guard<std::mutex> hold(workLock); stop = true; } wake.notify_all(); worker.join();
    }
    ~HeapPool() { Stop(); }
    void Work()
    {
        {   // the page of zeros
            D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_UPLOAD; D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = kZeroBytes; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if (noData) { if (SUCCEEDED(device->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&zeroPage)))) zeroBytes = kZeroBytes; else Log("native: heap pool: no page of zeros could be made; resources created without data are committed"); }
        }
        for (;;) {
            const bool roomy = CommitLeft() >= commitFloor;   // (else: nothing ahead, and what is empty goes soon)
            if (ahead && roomy) for (UINT kind = 0; kind < kKinds; ++kind) {
                bool want; { std::lock_guard<std::mutex> hold(lock); want = (kind != kLarge || kinds[kind].used) && !HasEmptyLocked(kinds[kind]); }   // (large textures: from the first one on)
                if (want) if (auto h = MakeHeap(kind)) { std::lock_guard<std::mutex> hold(lock); AddHeapLocked(kinds[kind], std::move(h)); }
            }
            if (upload && uploadAhead) upload->Ahead(roomy);
            if (trimMs) {   // one empty heap a pass: the one empty longest, never a kind's only empty one while heaps are kept ahead
                std::unique_ptr<Heap> go; const ULONGLONG now = GetTickCount64();
                { std::lock_guard<std::mutex> hold(lock);
                  for (UINT kind = 0; kind < kKinds && !go; ++kind) { Kind& k = kinds[kind]; int empty = 0, oldest = -1;
                      for (size_t i = 0; i < k.heaps.size(); ++i) if (k.heaps[i]->freeUnits == k.heaps[i]->units) { ++empty; if (oldest < 0 || k.heaps[i]->emptySince < k.heaps[(size_t)oldest]->emptySince) oldest = (int)i; }
                      if (empty > (ahead && roomy ? 1 : 0) && now - k.heaps[(size_t)oldest]->emptySince >= (roomy && !tight.load() ? trimMs : 2000)) { go = std::move(k.heaps[(size_t)oldest]); k.heaps.erase(k.heaps.begin() + oldest); k.bySize.erase(Run{ go->units, go->id, 0, go.get() }); } } }
                if (go) { const UINT64 bytes = (UINT64)go->units * kUnit; { CreateTimed t(kCsHeapRelease, bytes); go.reset(); } heapBytes -= bytes; --heapsNow; ++heapsReleased; }
            }
            std::unique_lock<std::mutex> l(workLock); wake.wait_for(l, std::chrono::milliseconds(tight.load() ? 60 : 500), [this] { return stop || poked; }); if (stop) return; poked = false;
        }
    }

    // S_OK: `res` is a placed resource and `placed` owns its range. S_FALSE: not placed (off, too large, an alignment
    // other than 64 KB, over the limit, no heap to be had): the caller creates a committed resource as before. Otherwise
    // the error of CreatePlacedResource. `kind`: kBuffers or kTextures (a texture too large for that kind goes to kLarge).
    HRESULT Create(UINT kind, const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state, ComPtr<ID3D12Resource>& res, ComPtr<IUnknown>& placed)
    {
        UINT64 bytes;
        if (desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) bytes = desc.Width;
        else { const D3D12_RESOURCE_ALLOCATION_INFO info = device->GetResourceAllocationInfo(0, 1, &desc); if (info.SizeInBytes == ~0ull || info.Alignment > kUnit) return S_FALSE; bytes = info.SizeInBytes; }
        if (!bytes) return S_FALSE;
        const UINT64 unitsWide = (bytes + kUnit - 1) / kUnit;
        if (kind == kTextures && unitsWide > kinds[kTextures].maxUnits) kind = kLarge;
        if (unitsWide > kinds[kind].maxUnits) { ++tooLarge; return S_FALSE; }
        const UINT units = (UINT)unitsWide; UINT first = 0; Heap* heap = nullptr; Kind& k = kinds[kind]; bool poke = false;
        { CreateGuard<std::mutex> hold(lock, hitch::kLockUpload); k.used = true; heap = AllocLocked(k, units, first); poke = ahead && (!heap || !HasEmptyLocked(k)); }
        if (!heap) {   // nothing ahead (the worker has not kept up, or F4RHI_PLACED_AHEAD=0): a heap made here
            if (CommitLeft() < (UINT64)k.heapUnits * kUnit + (1024ull << 20)) { if (!commitShy++) Log("native: heap pool: the system has %llu MB of commit left; no heap is made on a create call, resources are committed until there is more", CommitLeft() >> 20); return S_FALSE; }
            std::unique_ptr<Heap> made = MakeHeap(kind); if (!made) return S_FALSE; ++heapsInline;
            CreateGuard<std::mutex> hold(lock, hitch::kLockUpload); AddHeapLocked(k, std::move(made)); heap = AllocLocked(k, units, first); if (!heap) return S_FALSE;
        }
        if (poke) Poke();
        ++placedNow; ++placedEver; unitsNow += units;
        Hold* h = new Hold(this, kind, heap, first, units); HRESULT hr;
        { CreateTimed t(kCsPlaced, (UINT64)units * kUnit); hr = device->CreatePlacedResource(heap->heap.Get(), (UINT64)first * kUnit, &desc, state, nullptr, IID_PPV_ARGS(&h->res)); }
        if (FAILED(hr)) { h->Release(); return hr; }   // (gives the range back)
        res = h->res; placed.Attach(h); LoadAdd(kLsPlaced); return S_OK;
    }
    // "heaps 5 (384 MB, 61% used), 1,234 placed, ..." for logs and test programs
    std::string Line()
    {
        if (!On()) return "heap pool off"; char b[900]; const UINT64 hb = heapBytes.load(); UINT64 n[kKinds], used[kKinds], all[kKinds];
        { std::lock_guard<std::mutex> hold(lock); for (int k = 0; k < kKinds; ++k) { n[k] = kinds[k].heaps.size(); used[k] = all[k] = 0; for (auto& h : kinds[k].heaps) { all[k] += h->units; used[k] += h->units - h->freeUnits; } } }
        snprintf(b, sizeof b, "heap pool: %llu heaps (%llu MB, %.0f%% in use; buffers %llu: %llu of %llu MB, textures %llu: %llu of %llu MB, large textures %llu: %llu of %llu MB), %llu resources placed now, %llu ever; heaps made %llu (%llu on a calling thread), released %llu; zero-filled %llu; too large %llu; over the limit %llu, the ceiling %llu; short of commit %llu (%llu MB left); bad frees %llu",
                 heapsNow.load(), hb >> 20, hb ? 100.0 * unitsNow.load() * kUnit / hb : 0.0, n[0], used[0] >> 4, all[0] >> 4, n[1], used[1] >> 4, all[1] >> 4, n[2], used[2] >> 4, all[2] >> 4,
                 placedNow.load(), placedEver.load(), heapsMade.load(), heapsInline.load(), heapsReleased.load(), zeroFilled.load(), tooLarge.load(), overBudget.load(), overCeiling.load(), commitShy.load(), CommitLeft() >> 20, badFree.load());
        return b;
    }
};

}   // namespace n11
