// How long the card is at a whole frame, on every machine, for the log: a timestamp at the frame's first and last list. Read back when the card is past it, never waited for.
// span: from the first to the last piece of work, pauses for the processor included; idle: from there to the next frame's first. A card that sets the pace has next to no idle.
#pragma once
namespace n11 {
struct CardFrame {
    enum { kRing = 8 }; ComPtr<ID3D12QueryHeap> heap; ComPtr<ID3D12Resource> back; const UINT64* at = nullptr; UINT64 rate = 0, done[kRing] = {}; UINT now = 0, seen = 0; UINT64 lastEnd = 0; bool open = false, off = false; double span = 0, idle = 0, worst = 0, latest = 0; int count = 0, idles = 0;
    bool Ready(ID3D12Device* d, ID3D12CommandQueue* q)
    {
        if (at) return true; if (off) return false; D3D12_QUERY_HEAP_DESC h = {}; h.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP; h.Count = kRing * 2; D3D12_HEAP_PROPERTIES p = {}; p.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC b = {}; b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; b.Width = kRing * 16; b.Height = b.DepthOrArraySize = b.MipLevels = 1; b.SampleDesc.Count = 1; b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR; void* m = nullptr;
        if (FAILED(q->GetTimestampFrequency(&rate)) || !rate || FAILED(d->CreateQueryHeap(&h, IID_PPV_ARGS(&heap))) || FAILED(d->CreateCommittedResource(&p, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&back))) || FAILED(back->Map(0, nullptr, &m))) { off = true; return false; } at = (const UINT64*)m; return true;
    }
    void Begin(ID3D12GraphicsCommandList* l) { if (!at || open || now - seen >= kRing) return; l->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, (now % kRing) * 2); open = true; }
    bool End(ID3D12GraphicsCommandList* l) { if (!open) return false; const UINT i = now % kRing * 2; l->EndQuery(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i + 1); l->ResolveQueryData(heap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, i, 2, back.Get(), i * 8); return true; }
    void Sent(UINT64 fence) { done[now % kRing] = fence; ++now; open = false; }
    void Collect(UINT64 passed)
    {
        for (; seen != now && done[seen % kRing] <= passed; ++seen) { const UINT64 a = at[seen % kRing * 2], b = at[seen % kRing * 2 + 1]; if (b < a) { lastEnd = 0; continue; } const double ms = (b - a) * 1000.0 / rate; span += ms; latest = latest > 0 ? latest * 0.9 + ms * 0.1 : ms; if (ms > worst) worst = ms; ++count; if (lastEnd && a >= lastEnd) { idle += (a - lastEnd) * 1000.0 / rate; ++idles; } lastEnd = b; }
    }
    bool Report(double* s, double* i, double* w) { if (!count) return false; *s = span / count; *i = idles ? idle / idles : 0; *w = worst; span = idle = worst = 0; count = idles = 0; return true; }
};
}
