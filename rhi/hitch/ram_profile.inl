// ram_profile.inl: Unified 16 GB / 32 GB+ system memory telemetry and cache budgets (Phase 3).
// Part of f4rhi.cpp (included before hitch/load_hold.inl, fast_transition.inl, ba2_ahead.inl, ext_cell_cache.inl).
//
// Note on Windows WDDM 3.x memory accounting:
//   - D3D12 placed VRAM heaps (~2.5-3.5 GB) are charged to process PrivateUsage (commit), NOT physical WorkingSetSize.
//   - Windows Standby File Cache can lower ullAvailPhys below 1 GB during BA2 reads without real memory pressure.
//   - Therefore all guards evaluate WorkingSetSize (physical RAM), PrivateUsage (process commit), ullAvailPageFile
//     (OS-wide remaining commit), and dwMemoryLoad together.
namespace ramprof {

struct Snap {
    unsigned long long workingSet = 0;   // actual physical RAM in process working set
    unsigned long long commit = 0;       // process PrivateUsage (includes WDDM placed heap commit charge)
    unsigned long long totalPhys = 0;
    unsigned long long availPhys = 0;
    unsigned long long availCommit = 0;  // ms.ullAvailPageFile: system-wide commit remaining
    unsigned memoryLoad = 0;             // 0..100
};

static void Read(Snap* o)
{
    *o = Snap{};
    PROCESS_MEMORY_COUNTERS_EX pm = {};
    pm.cb = sizeof pm;
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pm), sizeof pm)) {
        o->workingSet = (unsigned long long)pm.WorkingSetSize;
        o->commit = pm.PrivateUsage ? (unsigned long long)pm.PrivateUsage : o->workingSet;   // (Wine says 0)
    }
    MEMORYSTATUSEX ms = {};
    ms.dwLength = sizeof ms;
    if (GlobalMemoryStatusEx(&ms)) {
        o->totalPhys = (unsigned long long)ms.ullTotalPhys;
        o->availPhys = (unsigned long long)ms.ullAvailPhys;
        o->availCommit = (unsigned long long)ms.ullAvailPageFile;
        o->memoryLoad = (unsigned)ms.dwMemoryLoad;
    }
}

struct Profile {
    unsigned tier = 16;                  // 16 or 32
    const char* modeName = "auto";
    unsigned long long totalPhys = 0;

    // ExtCache enter / hold caps (Windows Standby file cache from BA2 reads pushes dwMemoryLoad to 96-98%,
    // so memory safety is enforced via process WorkingSetSize, process PrivateUsage, and OS ullAvailPageFile!)
    unsigned long long extEnterWsMax          = 8500ULL << 20;
    unsigned long long extEnterCommitMax      = 13200ULL << 20;
    unsigned long long extEnterAvailCommitMin = 3072ULL << 20;
    unsigned extEnterLoadMax                  = 100;

    unsigned long long extHoldWsMax           = 9500ULL << 20;
    unsigned long long extHoldCommitMax       = 13800ULL << 20;
    unsigned long long extHoldAvailCommitMin  = 2304ULL << 20;
    unsigned extHoldLoadMax                   = 101;

    unsigned long long blasHoldMax            = 768ULL << 20;

};

static const Profile& Get()
{
    static const Profile p = [] {
        Profile v;
        MEMORYSTATUSEX ms = {};
        ms.dwLength = sizeof ms;
        if (GlobalMemoryStatusEx(&ms))
            v.totalPhys = (unsigned long long)ms.ullTotalPhys;

        char e[32] = "";
        const DWORD n = f4opt::Env("F4RHI_RAM_PROFILE", e, sizeof e);
        bool highTier = false;
        if (n && !_stricmp(e, "32")) {
            v.modeName = "32";
            highTier = true;
        } else if (n && !_stricmp(e, "16")) {
            v.modeName = "16";
            highTier = false;
        } else {
            v.modeName = "auto";
            highTier = (v.totalPhys >= (24ULL << 30));
        }

        if (highTier) {
            v.tier = 32;
            v.extEnterWsMax          = 20000ULL << 20;
            v.extEnterCommitMax      = 25000ULL << 20;
            v.extEnterAvailCommitMin = 4096ULL << 20;
            v.extEnterLoadMax        = 100;

            v.extHoldWsMax           = 22000ULL << 20;
            v.extHoldCommitMax       = 26500ULL << 20;
            v.extHoldAvailCommitMin  = 2560ULL << 20;
            v.extHoldLoadMax         = 101;

            v.blasHoldMax            = 1536ULL << 20;

        }
        return v;
    }();
    return p;
}

}   // namespace ramprof
