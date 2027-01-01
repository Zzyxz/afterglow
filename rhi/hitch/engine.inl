// engine.inl: small changes to the game's own machinery, each with a switch of its own, read again while the game runs. Part of f4rhi.cpp (after
// hitch/game_load.inl). Follows the findings of the user's paper "engine performance opportunities" (docs/port/engine_findings.md).
//   F4RHI_INPUT_LATE=1    mouse and keyboard are looked at once more after the low latency wait: the game takes them in before it (F4RHI_ReflexMark)
//   F4RHI_SAO=auto        the game's own ambient occlusion rests while traced indirect light is on; 0: always; 1: the game's setting
//   F4RHI_CELLMS=0        1: a cell that comes into range is attached in the game's three steps until so many ms of the frame are used. Off: one step has nearly all the work, the longest stayed at 4 to 6 ms downtown
//   F4RHI_SAVEPACK=1      short records of a saved game are packed by save_pack.h (the same format)
//   F4RHI_AUDIOSLEEP=8    the sound thread looks for new sounds every so many ms in play; the game's own figure is 33; 0: that
//   F4RHI_DOORS=1         after a load the game holds the screen black for 1.5 s and fades in for 1 s, to hide what is still appearing; loadhold.inl has waited for
//                         that already: 0.3 and 0.5 s (the eye gets used to a room in about 0.6). 2: besides, no loading picture where the other side is in memory (as the game's own lifts do); 0: as the game
#include "save_pack.h"
namespace engine {
static float Value(const char* key, float fallback, float lo, float hi) { char e[f4opt::VALUE]; const DWORD n = f4opt::Env(key, e, sizeof e); if (!n || n >= sizeof e) return fallback; const float v = (float)atof(e); return v >= lo && v <= hi ? v : fallback; }
static std::atomic<float> g_cellMs{ 0 }; static std::atomic<bool> g_late{ false }, g_pack{ false }; static std::atomic<int> g_sao{ 1 };
static bool Named(const char* exe, unsigned value, const char* name) { __try { return !strcmp(*(const char* const*)(exe + value + 8), name); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }

// --- the age of a mouse movement when its picture goes to the card: taken in during frame N, shown in frame N + 1
static struct { double loop = 0, cut = 0, loopWas = 0, cutWas = 0, sumLoop = 0, sumCut = 0, polled = 0, sumPoll = 0, sumWait = 0; int n = 0, polls = 0; long taken = 0; } age;
static void InputBefore() { age.loopWas = age.loop; age.cutWas = age.cut; age.loop = age.cut = NowMs(); }   // the game's message loop has just ended
static void InputAfter()
{
    age.sumWait += NowMs() - age.loop; if (!g_late.load(std::memory_order_relaxed)) return;
    MSG m; for (int i = 0; i < 4096 && PeekMessageA(&m, nullptr, WM_INPUT, WM_INPUT, PM_REMOVE); ++i) { DispatchMessageA(&m); ++age.taken; }
    age.cut = NowMs();
}
static void InputShown()
{
    if (!age.cutWas) return; const double now = NowMs(); age.sumLoop += now - age.loopWas; age.sumCut += now - age.cutWas;
    if (!g_worldInViewMs || ++age.n % 600) return;
    Log("input: a mouse movement is at least %.2f ms old when its picture goes to the card (%.2f without the second look), which has drawn it %.2f ms later; %.2f ms waited at the start of a frame, %.2f messages taken after it; the game reads its devices %.2f ms after the second look",
        age.sumCut / 600, age.sumLoop / 600, ownstart::Drawn(), age.sumWait / 600, age.taken / 600.0, age.polls ? age.sumPoll / age.polls : 0.0);
    age.sumCut = age.sumLoop = age.sumWait = age.sumPoll = 0; age.taken = 0; age.polls = 0;
}

static void Sao()
{
    static int own = -1; static bool held = false; unsigned char* const sao = (unsigned char*)GetModuleHandleA(nullptr) + RVA(0x38c9b28); if (!Bridged() || BadRead(sao, 1)) return;
    const int mode = g_sao.load(std::memory_order_relaxed); const bool rest = mode == 0 || (mode == 2 && (RtNextFlags() & 2));
    if (rest) { if (*sao) { own = *sao; *sao = 0; } if (!held && own > 0) { held = true; Log("ambient occlusion: the game's own rests%s", mode == 2 ? ": the traced light has its own" : " (F4RHI_SAO=0)"); } }
    else if (held) { held = false; if (own > 0) *sao = (unsigned char)own; Log("ambient occlusion: the game's own is back"); }
}
static void Audio()
{
    static unsigned* at = nullptr; static unsigned own = 0; static bool looked = false; char* const exe = (char*)GetModuleHandleA(nullptr);
    if (!looked) { looked = true; unsigned* const v = (unsigned*)(exe + RVA(0x3787e48)); if (Named(exe, RVA(0x3787e48), "uAudioThreadSleepTimeGameMode:Audio")) { at = v; own = *v; } }
    if (!at) return; const unsigned want = (unsigned)Value("F4RHI_AUDIOSLEEP", 0, 0, 50), to = want && want < own ? want : own; if (*at != to) { Log("sound: new sounds are looked for every %u ms (the game: %u)", to, own); *at = to; }
}
// --- doors
static std::atomic<int> g_doors{ 0 }; static struct { double asked = 0, hidden = 0; bool near_ = false, skipped = false; } trip;   // the move is a job of its own: one thread at a time
static void SaveSaid();
static void Frame()
{
    static UINT64 at = 0; if (at && g_presentIndex - at < 30) return; at = g_presentIndex + 1;
    char e[f4opt::VALUE] = {}; const DWORD n = f4opt::Env("F4RHI_SAO", e, sizeof e); g_sao = !n ? 1 : e[0] == '0' ? 0 : e[0] == 'a' ? 2 : 1;
    g_late = Value("F4RHI_INPUT_LATE", 0, 0, 1) > 0; g_pack = Value("F4RHI_SAVEPACK", 0, 0, 1) > 0; g_cellMs = Value("F4RHI_CELLMS", 0, 0, 20); g_doors = (int)Value("F4RHI_DOORS", 0, 0, 2); Sao(); Audio(); SaveSaid();
}

// --- saving: how long, and of what
static struct { double pack = 0, write = 0; unsigned packed = 0, ours = 0, writes = 0; unsigned long long in = 0, out = 0, written = 0; } save;
static double Ms() { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return (double)t.QuadPart * 1000 / (double)f.QuadPart; }

static void SaveSaid() { const auto s = save; if (!s.packed) return; save = {}; Log("save: %u records packed in %.1f ms (%u by us; %.0f KB to %.0f KB), %u writes in %.1f ms (%.0f KB)", s.packed, s.pack, s.ours, s.in / 1024.0, s.out / 1024.0, s.writes, s.write, s.written / 1024.0); }

// --- cells
struct Cells { unsigned long long cells = 0, steps = 0, frames = 0; double longest = 0, sum = 0; }; static Cells cells;
static void CellStep(void* grid, bool all, void (*own)(void*, bool))
{
    gameload::CellQueue* const q = (gameload::CellQueue*)((char*)grid + 0x28); static int good = -1; char* const exe = (char*)GetModuleHandleA(nullptr); unsigned char* const flag = (unsigned char*)exe + RVA(0x36d9b90);
    if (good < 0) { good = Named(exe, RVA(0x36d9b90), "bProgressiveCellAttach:General") && *flag == 0; if (!good) Log("cells: the game's setting is not as expected; attached as the game does"); }
    const float budget = g_cellMs.load(std::memory_order_relaxed); const unsigned was = q[0].size; const bool busy = was || q[1].size; const double t = busy ? Ms() : 0;
    if (good && was && (!all ? budget > 0 || q[0].item[0].state : q[0].item[0].state != 0)) {
        *flag = 1;
        if (all) for (int i = 0; i < 3 && q[0].size && q[0].item[0].state; ++i) { own(grid, false); ++cells.steps; }   // a cell part of the way in is finished first: the game would begin it again
        else do { own(grid, false); ++cells.steps; } while (q[0].size && Ms() - t < budget);
        *flag = 0; if (all) own(grid, true);
    } else own(grid, all);
    if (!busy) return; const double ms = Ms() - t; cells.cells += was - (q[0].size < was ? q[0].size : was); ++cells.frames; cells.sum += ms; if (ms > cells.longest) cells.longest = ms;
    if (!q[0].size && !q[1].size) { if (cells.longest > 2 || SceneReports()) Log("cells: %llu attached in %llu frames (%llu steps), %.1f ms in all, the longest %.2f ms", cells.cells, cells.frames, cells.steps, cells.sum, cells.longest); cells = {}; }
}
}   // namespace engine
// The player's move to another place (PlayerCharacter::HandlePositionPlayerRequest 0x140e9ac60) is about to open the loading menu. there: the cells he comes to are in memory. 1: without it
extern "C" int __cdecl F4RHI_DoorMenu(int there)
{
    auto& t = engine::trip; t = {}; t.asked = NowMs(); t.near_ = there != 0; t.skipped = there && engine::g_doors.load(std::memory_order_relaxed) == 2; return t.skipped;
}
// TES::HideLoadingMenu 0x1400fb360 fades the picture in: how long it stays black first, and the fade. Never longer than asked for
extern "C" void __cdecl F4RHI_DoorFade(float* black, float* fade)
{
    auto& t = engine::trip; const int mode = engine::g_doors.load(std::memory_order_relaxed); const float was = *black, wasFade = *fade;
    if (mode) { const float b = t.skipped ? 0.1f : 0.3f, f = t.skipped ? 0.35f : 0.5f; if (*black > b) *black = b; if (*fade > f) *fade = f; }
    if (t.asked) Log("door: the move took %.2f s (%s%s); black for %.2f s and a fade of %.2f s after it (the game: %.2f and %.2f)", (NowMs() - t.asked) / 1000, t.near_ ? "the other side was in memory" : "the other side was loaded", t.skipped ? ", no loading picture" : "", *black, *fade, was, wasFade);
    t.asked = 0;
}
extern "C" void __cdecl F4RHI_CellStep(void* grid, int all, void (*own)(void*, bool)) { engine::CellStep(grid, all != 0, own); }
extern "C" void __cdecl F4RHI_InputPolled(void) { if (engine::age.cut) { engine::age.sumPoll += NowMs() - engine::age.cut; ++engine::age.polls; } }
// BGSSaveLoadUtilities::CompressBuffer 0x140cff640. 1: done here, *size bytes (0: the game saves the record as it is).
extern "C" unsigned __cdecl F4RHI_SavePack(const void* in, unsigned n, void* out, unsigned room, unsigned (*own)(const void*, unsigned, void*, unsigned))
{
    const double t = engine::Ms(); auto& s = engine::save; unsigned r;
    if (engine::g_pack.load(std::memory_order_relaxed) && n >= savepack::kLeast && n <= savepack::kMost) { r = savepack::Pack((const unsigned char*)in, n, (unsigned char*)out, room < n - 1 ? room : n - 1); ++s.ours; } else r = own(in, n, out, room);
    s.pack += engine::Ms() - t; ++s.packed; s.in += n; s.out += r ? r : n; return r;
}
extern "C" unsigned long long __cdecl F4RHI_SaveWrite(void* file, const void* p, unsigned long long n, unsigned long long (*own)(void*, const void*, unsigned long long))
{
    const double t = engine::Ms(); const unsigned long long r = own(file, p, n); engine::save.write += engine::Ms() - t; ++engine::save.writes; engine::save.written += n; return r;
}
extern "C" void __cdecl F4RHI_SaveTasks(void* self, void (*own)(void*))
{
    const double t = engine::Ms(); own(self); const double ms = engine::Ms() - t; if (ms > 3) { Log("save: the game's save tasks took %.1f ms of a frame", ms); engine::SaveSaid(); }
}
