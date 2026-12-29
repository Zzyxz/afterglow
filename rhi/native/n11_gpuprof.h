// Native mode: GPU time per pass (F4RHI_GPUPROF; docs/port/CHANGES.md 3.12; dev notes gpu_cost_4k.md). See n11_core.h.
//
// F4RHI_GPUPROF=1 (or 2), read when the device is created; unset or 0: Context::prof is null and every site below is one
// test of that pointer.
//
// What is measured. The immediate context writes a Direct3D 12 timestamp query into its command list whenever the
// "pass" changes, and the time between two timestamps is added to the pass that was current between them. A pass is:
//   stage     a name the host sets (N11_GpuProfStage: "world", "lights", "post", "ui"; "frame" if it never does)
//   kind      draw | compute | clear | copy | present | between lists
//   target    the texture of the first bound render target (or, with none, of the depth view), the number of targets,
//             the depth texture; for a compute pass the texture of the first unordered-access view; for a clear or a
//             copy the texture written
//   shader    =2 only: for draws of at most 6 vertices or indices (full-screen triangles and quads: the image-space
//             effects) the pixel shader's key; always for compute passes
// Textures carry the label the host gave them (N11_GpuProfLabel: "RT26", "DS1") or, without one, their address.
//
// "between lists": the time from the end of one command list of this context to the start of its next one that is not
// spent in lists recorded on worker threads (those are counted to the pass they belong to). It is the GPU waiting for
// the CPU *and* whatever Direct3D 12 work other code put on the queue in between (the ray-traced passes, DLSS, frame
// generation: they flush this context first and execute a list of their own). The stage tells which: "lights / between
// lists" is the traced sun, local lights and ambient passes, "post / between lists" DLSS and the god rays.
//
// A frame's timestamps are resolved into a readback buffer by the list open at the next Present and read, without
// waiting, once the fence of that list has passed (8 frames may be outstanding; a frame that finds none free is not
// measured). Every F4RHI_GPUPROF_FRAMES presents (default 600) one table goes to the log: milliseconds a frame per
// pass: mean, median and "low" (the value a tenth of the measured frames stay under), largest mean first. (The GPU's
// clock runs on while another program has the GPU: the median leaves out a minority of such frames, "low" a majority.)
#pragma once
#include "n11_objects.h"

namespace n11 {

struct GpuProf {
    enum { kRing = 8, kSlots = 8192, kBuckets = 768, kStageNames = 16, kRows = 64 };
    enum Kind : UINT { kDraw, kCompute, kClear, kCopy, kPresent, kGap, kKinds };
    struct Key { const void* target; const void* depth; UINT64 shader; UINT kind, stage, count, pad; };
    struct Bucket { Key key; char label[20], depthLabel[12]; UINT w, h, format, depthFormat, vpW, vpH; UINT64 ticks, draws, marks, frame; std::vector<UINT> samples; UINT idle; };   // frame: the ticks of the frame being added up; samples: ticks of each measured frame since the last table (empty until the pass is first seen)
    struct Batch { UINT count = 0; UINT64 fence = 0; bool pending = false; std::vector<unsigned short> bucket; };

    int mode = 1; UINT every = 600;
    ComPtr<ID3D12QueryHeap> heap; ComPtr<ID3D12Resource> read; const UINT64* cpu = nullptr; UINT64 freq = 0;
    Batch ring[kRing]; int at = -1;                       // at: the batch being filled (-1: this frame is not measured)
    std::vector<Bucket> buckets; UINT cur = 0;            // cur: the pass the open list is in (bucket 0: anything not classified)
    Key curKey = {}; UINT stage = 0; const char* stageNames[kStageNames] = { "frame" }; UINT stageCount = 1;
    UINT64 lastDraws = 0; UINT frames = 0, measured = 0, skipped = 0, overflow = 0; std::vector<UINT> totals;   // totals: the ticks of each measured frame
    struct Label { const void* core; char text[20]; }; std::vector<Label> labels; std::mutex labelLock;

    static GpuProf* Create(Device* dev)
    {
        char e[16]; DWORD n = GetEnvironmentVariableA("F4RHI_GPUPROF", e, sizeof e); if (!n || n >= sizeof e) return nullptr;
        const int mode = atoi(e); if (mode < 1) return nullptr;
        auto p = std::make_unique<GpuProf>(); p->mode = mode > 2 ? 2 : mode;
        n = GetEnvironmentVariableA("F4RHI_GPUPROF_FRAMES", e, sizeof e); if (n && n < sizeof e && atoi(e) > 0) p->every = (UINT)atoi(e);
        D3D12_QUERY_HEAP_DESC qh = {}; qh.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP; qh.Count = kRing * kSlots;
        D3D12_HEAP_PROPERTIES hp = {}; hp.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC d = {}; d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; d.Width = (UINT64)kRing * kSlots * 8; d.Height = 1; d.DepthOrArraySize = 1; d.MipLevels = 1; d.SampleDesc.Count = 1; d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        void* cpu = nullptr;
        if (FAILED(dev->d12->CreateQueryHeap(&qh, IID_PPV_ARGS(&p->heap))) || FAILED(dev->queue->GetTimestampFrequency(&p->freq)) || !p->freq ||
            FAILED(dev->d12->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&p->read))) || FAILED(p->read->Map(0, nullptr, &cpu))) {
            Log("native: F4RHI_GPUPROF: timestamp queries could not be set up; no GPU profile"); return nullptr;
        }
        p->cpu = static_cast<const UINT64*>(cpu); for (Batch& b : p->ring) b.bucket.resize(kSlots);
        p->buckets.reserve(kBuckets); Bucket other = {}; other.key.kind = kKinds; strcpy_s(other.label, "(not classified)"); p->buckets.push_back(other);
        p->at = 0;
        Log("native: GPU time per pass is measured (F4RHI_GPUPROF=%d): a table every %u presents; timestamps tick %llu times a second", p->mode, p->every, (unsigned long long)p->freq);
        return p.release();
    }
    UINT Stage(const char* name)
    {
        for (UINT i = 0; i < stageCount; ++i) if (stageNames[i] == name || !strcmp(stageNames[i], name)) return i;
        if (stageCount == kStageNames) return 0;
        stageNames[stageCount] = name; return stageCount++;
    }
    void SetLabel(const void* core, const char* text)
    {
        std::lock_guard<std::mutex> hold(labelLock);
        for (Label& l : labels) if (l.core == core) { strncpy_s(l.text, text, _TRUNCATE); return; }
        Label l; l.core = core; strncpy_s(l.text, text, _TRUNCATE); labels.push_back(l);
    }
    void LabelOf(const void* core, char* out, size_t size)
    {
        { std::lock_guard<std::mutex> hold(labelLock); for (const Label& l : labels) if (l.core == core) { strncpy_s(out, size, l.text, _TRUNCATE); return; } }
        if (core) sprintf_s(out, size, "tex@%05x", (unsigned)(((UINT_PTR)core >> 4) & 0xfffff)); else strcpy_s(out, size, "-");
    }
    // The bucket of a key, made at its first use. core / depthCore: the textures the key names (null: none).
    UINT Find(const Key& k, const ResourceCore* core, const ResourceCore* depthCore)
    {
        for (UINT i = (UINT)buckets.size(); i-- > 1;) if (!memcmp(&buckets[i].key, &k, sizeof k)) return i;
        if (buckets.size() >= kBuckets) {   // full (every texture uploaded while the world loads is a pass of its own): one that the whole last table did not see is given up
            for (UINT i = 1; i < buckets.size(); ++i) {
                Bucket& o = buckets[i]; if (!o.idle || i == cur || o.ticks || o.draws || o.marks || o.frame) continue;
                std::vector<UINT> keep = std::move(o.samples); std::fill(keep.begin(), keep.end(), 0u); o = Bucket(); o.samples = std::move(keep); Name(o, k, core, depthCore); return i;
            }
            return 0;
        }
        Bucket b = {}; Name(b, k, core, depthCore); buckets.push_back(b); return (UINT)buckets.size() - 1;
    }
    void Name(Bucket& b, const Key& k, const ResourceCore* core, const ResourceCore* depthCore)
    {
        b.key = k; LabelOf(core, b.label, sizeof b.label); LabelOf(depthCore, b.depthLabel, sizeof b.depthLabel);
        if (core) { b.w = core->width; b.h = core->height; b.format = (UINT)core->format; } if (depthCore) b.depthFormat = (UINT)depthCore->format;
    }
    // A timestamp in `list`; the time from it to the next one belongs to `bucket`.
    void Stamp(ID3D12GraphicsCommandList* list, UINT bucket)
    {
        if (at < 0) return; Batch& b = ring[at];
        if (b.count + 2 > kSlots) { ++overflow; return; }   // (one slot is kept for the frame's last timestamp)
        list->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, (UINT)at * kSlots + b.count); b.bucket[b.count++] = (unsigned short)bucket; ++buckets[bucket].marks;
    }
    // Batches whose list the GPU has finished: their intervals are added up.
    void Collect(UINT64 completed)
    {
        for (int i = 0; i < kRing; ++i) {
            Batch& b = ring[i]; if (!b.pending || b.fence > completed) continue;
            const UINT64* t = cpu + (size_t)i * kSlots;
            UINT64 total = 0;
            for (UINT k = 0; k < b.count; ++k) if (t[k + 1] > t[k]) { buckets[b.bucket[k]].frame += t[k + 1] - t[k]; total += t[k + 1] - t[k]; }
            for (Bucket& x : buckets) if (x.frame) { x.ticks += x.frame; if (x.samples.empty()) x.samples.assign(every + kRing, 0); if (measured < x.samples.size()) x.samples[measured] = (UINT)(x.frame > 0xffffffffull ? 0xffffffffull : x.frame); x.frame = 0; }
            if (totals.empty()) totals.assign(every + kRing, 0); if (measured < totals.size()) totals[measured] = (UINT)(total > 0xffffffffull ? 0xffffffffull : total);
            b.pending = false; b.count = 0; ++measured;
        }
    }
    void Report();
};

inline void GpuProf::Report()
{
    static const char* kinds[] = { "draw", "compute", "clear", "copy", "present", "between lists", "other" };
    const double perFrame = measured ? 1000.0 / (double)freq / measured : 0, toMs = 1000.0 / (double)freq; UINT64 total = 0, gaps = 0;
    // the median over the measured frames: what a frame costs when nothing else (another program on the GPU, a hitch) got in the way
    // and the tenth lowest in a hundred ("low"): the figure to read when another program keeps the GPU busy most of the time
    auto quantile = [&](std::vector<UINT>& v, size_t per100) { if (v.empty() || !measured) return 0.0; const size_t n = measured < v.size() ? measured : v.size(), k = n * per100 / 100; std::nth_element(v.begin(), v.begin() + k, v.begin() + n); return v[k] * toMs; };
    auto median = [&](std::vector<UINT>& v) { return quantile(v, 50); };
    std::vector<UINT> order; for (UINT i = 0; i < buckets.size(); ++i) { total += buckets[i].ticks; if (buckets[i].key.kind == kGap) gaps += buckets[i].ticks; if (buckets[i].ticks || buckets[i].draws) order.push_back(i); }
    std::sort(order.begin(), order.end(), [&](UINT a, UINT b) { return buckets[a].ticks > buckets[b].ticks; });
    Log("gpuprof: %u frames measured of the last %u (%u found no free slot); %.3f ms a frame on the GPU's clock (median %.3f, low %.3f), of which %.3f ms between this context's lists (GPU idle, or Direct3D 12 work of other code: ray tracing, DLSS); %zu passes%s",
        measured, frames, skipped, total * perFrame, median(totals), quantile(totals, 10), gaps * perFrame, order.size(), overflow ? "; SOME FRAMES HAD MORE PASS CHANGES THAN SLOTS (the last pass of those frames is too long)" : "");
    Log("gpuprof:      ms  median     low      %%  stage    kind           draws  marks  target (size, format) x count, depth, last viewport, shader");
    UINT64 rest = 0; UINT shown = 0;
    for (UINT i : order) {
        const Bucket& b = buckets[i]; if (shown >= kRows) { rest += b.ticks; continue; } ++shown;
        char shader[32] = ""; if (b.key.shader) sprintf_s(shader, "  sh %016llx", (unsigned long long)b.key.shader);
        char size[48] = ""; if (b.w) sprintf_s(size, " %ux%u f%u", b.w, b.h, b.format);
        char depth[40] = ""; if (b.key.depth) sprintf_s(depth, " +%s f%u", b.depthLabel, b.depthFormat);
        char vp[32] = ""; if (b.vpW) sprintf_s(vp, "  vp %ux%u", b.vpW, b.vpH);
        Log("gpuprof: %7.3f %7.3f %7.3f %6.2f  %-8.8s %-13s %6.1f %6.1f  %s%s x%u%s%s%s", b.ticks * perFrame, median(buckets[i].samples), quantile(buckets[i].samples, 10), total ? 100.0 * b.ticks / total : 0, b.key.stage < stageCount ? stageNames[b.key.stage] : "?", kinds[b.key.kind < kKinds ? b.key.kind : kKinds],
            frames ? (double)b.draws / frames : 0, measured ? (double)b.marks / measured : 0, b.label, size, b.key.count, depth, vp, shader);
    }
    if (rest) Log("gpuprof: %7.3f       -       - %6.2f  (the %zu smaller passes not listed)", rest * perFrame, total ? 100.0 * rest / total : 0, order.size() - shown);
    for (Bucket& b : buckets) { b.idle = b.ticks || b.draws || b.marks ? 0 : 1; b.ticks = b.draws = b.marks = 0; std::fill(b.samples.begin(), b.samples.end(), 0u); } std::fill(totals.begin(), totals.end(), 0u);
    frames = measured = skipped = overflow = 0;
}

}   // namespace n11
