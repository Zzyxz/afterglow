// A game that stands still writes down where (F4RHI_HANGWATCH, seconds, default 60; 0: off). A player's game stayed on the loading screen with
// no crash and no log to send (Nexus, 2026-12-29). A thread of our own looks every two seconds whether the game's main thread has presented;
// after a minute without it says so in the log, with where every thread of the process stands (file and offset, no names needed).
// Nothing is changed by it, and a slow load only leaves some lines behind. Three times a run at most.
namespace hangwatch {
static std::atomic<UINT64> g_beat{ 0 }, g_any{ 0 };   // GetTickCount64 of the last present by the main thread; by any thread
static void Beat(bool mainThread) { const UINT64 t = GetTickCount64(); g_any.store(t, std::memory_order_relaxed); if (mainThread) g_beat.store(t, std::memory_order_relaxed); }
struct Stack { DWORD id; int n; DWORD64 at[24]; };
static void Walk(HANDLE thread, Stack* s)   // the thread is suspended: nothing here may allocate or write to the log
{
    CONTEXT c = {}; c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER; if (!GetThreadContext(thread, &c)) return;
    __try {
        while (s->n < 24 && c.Rip) {
            s->at[s->n++] = c.Rip; DWORD64 base = 0; const PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
            if (!f) { if (s->n > 1) break; c.Rip = *reinterpret_cast<DWORD64*>(c.Rsp); c.Rsp += 8; continue; }
            void* data = nullptr; DWORD64 frame = 0; RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, nullptr);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static void Report(double seconds, bool presents)
{
    static Stack s[96]; int n = 0; const DWORD me = GetCurrentThreadId(), mainId = g_gameWindow ? GetWindowThreadProcessId(g_gameWindow, nullptr) : 0;
    std::vector<DWORD> ids; HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); if (snap == INVALID_HANDLE_VALUE) return;
    THREADENTRY32 e = { sizeof e }; for (BOOL ok = Thread32First(snap, &e); ok; ok = Thread32Next(snap, &e)) if (e.th32OwnerProcessID == GetCurrentProcessId() && e.th32ThreadID != me) ids.push_back(e.th32ThreadID); CloseHandle(snap);
    std::stable_sort(ids.begin(), ids.end(), [&](DWORD a, DWORD b) { return (a == mainId) > (b == mainId); });
    for (DWORD id : ids) { if (n == 96) break; HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, id); if (!t) continue;
        s[n].id = id; s[n].n = 0; if (SuspendThread(t) != (DWORD)-1) { Walk(t, &s[n]); ResumeThread(t); ++n; } CloseHandle(t); }
    Log("hang watch: the game's main thread has shown no picture for %.0f s (%s); presents so far %llu. Where its %d threads stand:", seconds, presents ? "a loading screen is still being shown" : "no thread shows any", (unsigned long long)g_presentIndex, n);
    for (int i = 0; i < n; ++i) {
        char line[1400]; int at = sprintf_s(line, "hang watch: %s%lu:", s[i].id == mainId ? "MAIN " : "", s[i].id);
        for (int k = 0; k < s[i].n && at < 1300; ++k) { HMODULE m = nullptr; char file[MAX_PATH] = "?"; const char* name = file;
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)s[i].at[k], &m) && GetModuleFileNameA(m, file, sizeof file)) { if (const char* p = strrchr(file, '\\')) name = p + 1; }
            at += sprintf_s(line + at, sizeof line - at, " %.40s+%llx", name, (unsigned long long)(s[i].at[k] - (DWORD64)m)); }
        Log("%s", line);
    }
}
static DWORD WINAPI Thread(void*)
{
    char v[16]; double limit = GetEnvironmentVariableA("F4RHI_HANGWATCH", v, sizeof v) ? atof(v) : 60; if (!(limit > 0)) return 0; if (limit < 5) limit = 5;
    UINT64 said = 0; int times = 0; const UINT64 begun = GetTickCount64();
    while (times < 3) {
        Sleep(2000); const UINT64 now = GetTickCount64(), beat = (std::max)(g_beat.load(), begun);
        if (g_gameWindow && IsIconic(g_gameWindow)) { said = beat; continue; }   // (minimised: it may stand still)
        if (now - beat < limit * 1000 || beat == said) continue;
        said = beat; ++times; Report((now - beat) / 1000.0, now - g_any.load() < 3000);
    }
    return 0;
}
static void Start() { if (HANDLE t = CreateThread(nullptr, 0, Thread, nullptr, 0, nullptr)) CloseHandle(t); }
}   // namespace hangwatch
