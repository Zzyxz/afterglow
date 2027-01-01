// own_start.inl: the low latency of our own without frame generation, for cards and drivers that offer none (lowLat.kind OWN). Part of f4rhi.cpp.
// Nothing limits how many finished frames wait for the card: up to three, each a frame of delay. Here a frame starts when the card has begun the
// one before it, at the earliest so that it is ready just as the card is free. A thread of its own notes when the card is done with each frame.
extern "C" unsigned long long N11_FrameFence(ID3D12Fence** fence);   // what the layer signalled last
namespace ownstart {
struct Item { UINT64 value; double presented; };
static std::mutex lock; static std::condition_variable came, done; static std::deque<Item> items; static UINT64 doneValue = 0; static double doneAt = 0, drawnSum = 0; static int drawnN = 0;   // (under lock)
static UINT64 last = 0, before = 0; static double lead = 0, waited = 0; static int frames = 0; static bool up = false;   // the game's thread alone
static void Watch()
{
    HANDLE e = CreateEventW(nullptr, FALSE, FALSE, nullptr); SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    for (;;) {
        Item i; { std::unique_lock<std::mutex> h(lock); came.wait(h, [] { return !items.empty(); }); i = items.front(); items.pop_front(); }
        ID3D12Fence* f = nullptr; N11_FrameFence(&f); if (!f) return;
        if (f->GetCompletedValue() < i.value && SUCCEEDED(f->SetEventOnCompletion(i.value, e))) WaitForSingleObject(e, 1000);
        const double t = NowMs(); { std::lock_guard<std::mutex> h(lock); doneValue = i.value; doneAt = t; drawnSum += t - i.presented; ++drawnN; } done.notify_all();
    }
}
// After every Present of the game's thread.
static void Presented(double start)
{
    if (g.mode != 3) return; const UINT64 v = N11_FrameFence(nullptr); if (!v || v == last) return; before = last; last = v; const double t = NowMs();
    if (start > 0 && t - start < 100) lead = lead > 0 ? lead + (t - start - lead) / 8 : t - start;
    if (!up) { up = true; std::thread(Watch).detach(); } { std::lock_guard<std::mutex> h(lock); if (items.size() < 64) items.push_back({ v, t }); } came.notify_one();
}
static void Start(double cardMs)
{
    if (!before) return; const double t = NowMs(); double due = 0;
    { std::unique_lock<std::mutex> h(lock); done.wait_for(h, std::chrono::milliseconds(100), [] { return doneValue >= before; }); if (doneValue < last && cardMs > 0) due = doneAt + cardMs - lead - 1.5; }
    if (due > NowMs() + 0.2 && due < t + 50) { static HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /* high resolution */, TIMER_ALL_ACCESS); LARGE_INTEGER w; w.QuadPart = -(LONGLONG)((due - NowMs() - 0.3) * 10000);
        if (timer && w.QuadPart < 0 && SetWaitableTimer(timer, &w, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, 50); while (NowMs() < due) YieldProcessor(); }
    waited += NowMs() - t; ++frames;
}
static double Drawn() { std::lock_guard<std::mutex> h(lock); const double r = drawnN ? drawnSum / drawnN : 0; drawnSum = 0; drawnN = 0; return r; }   // ms from a Present to the card being done with that frame, since the last call
}
