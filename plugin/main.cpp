// Afterglow as a plugin of the Fallout 4 Script Extender (F4SE 0.6.23, game 1.10.163). The game's program file is not changed.
//
// F4SE loads this DLL before the game's own start-up code runs. F4SEPlugin_Load then
//   1. fills in the table of the game's functions and variables that our copies of game functions use (plugin/game_code.py),
//   2. points each function of plugin/functions.txt at our copy: five bytes at its start, a jump. Nothing else of the game's code is written
//      here (rhi/ has a few hooks of its own: a call, a table entry),
//   3. starts the renderer module (rhi/f4rhi.cpp, F4Rhi_Start).
// Other plugins: a function somebody changed before us, or changes later, is named in the log (F4SE's messages PostPostLoad and
// GameLoaded), because a change inside the body of a function we replace no longer has an effect.
#include <windows.h>
#include <intrin.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// F4SE's interface, as far as it is used (f4se/PluginAPI.h of F4SE 0.6.23)
struct F4SEInterface { uint32_t f4seVersion, runtimeVersion, editorVersion, isEditor; void* (*QueryInterface)(uint32_t id); uint32_t (*GetPluginHandle)(); uint32_t (*GetReleaseIndex)(); };
struct PluginInfo { uint32_t infoVersion; const char* name; uint32_t version; };
struct F4SEMessage { const char* sender; uint32_t type, dataLen; void* data; };
struct F4SEMessaging { uint32_t interfaceVersion; bool (*RegisterListener)(uint32_t listener, const char* sender, void (*handler)(F4SEMessage*)); bool (*Dispatch)(uint32_t, uint32_t, void*, uint32_t, const char*); void* (*GetEventDispatcher)(uint32_t); };
enum { kRuntime = 0x010A0A30, kMessaging = 1, kPostPostLoad = 1, kGameLoaded = 9 };

#include "../rhi/where.h"
void PluginLog(const char* format, ...);   // rhi/f4rhi.cpp
#define Log PluginLog
void F4Rhi_Start();

struct GameEntry { uint64_t rva; void* ours; uint32_t size, crc; };
extern "C" {
extern uint64_t g_gameTable[], g_gameTableEnd[]; extern const GameEntry g_gameEntries[];

// What the game functions use of Windows by way of clang_compat.h: "f4rhi.dll" is this module.
void* __stdcall F4P_GetModuleHandleA(const char* name) { return name && !_stricmp(name, "f4rhi.dll") ? (void*)F4Self() : (void*)GetModuleHandleA(name); }
void* __stdcall F4P_LoadLibraryA(const char* name) { return name && !_stricmp(name, "f4rhi.dll") ? (void*)F4Self() : (void*)LoadLibraryA(name); }
void* __stdcall F4P_GetProcAddress(void* module, const char* name) { return (void*)GetProcAddress((HMODULE)module, name); }

// The game's thread-local variables: `at` bytes into its block of this thread. (0x1467347b4: the game's _tls_index)
void* F4P_Tls(uint32_t at)
{
    static const uint32_t* const index = (const uint32_t*)((const char*)GetModuleHandleA(nullptr) + 0x67347b4);
    return ((char**)__readgsqword(0x58))[*index] + at;
}
}

static uint32_t Crc(const unsigned char* p, size_t n, uint32_t c = ~0u) { while (n--) { c ^= *p++; for (int k = 0; k < 8; ++k) c = c >> 1 ^ (0xedb88320u & (0u - (c & 1))); } return c; }
static char* g_exe; static uint32_t g_after[128]; static unsigned char g_jump[128][5]; static bool g_told[128];

static bool Write(void* to, const void* from, size_t size)
{
    DWORD old; if (!VirtualProtect(to, size, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy(to, from, size); VirtualProtect(to, size, old, &old); FlushInstructionCache(GetCurrentProcess(), to, size); return true;
}

static bool TakeOver()
{
    int n = 0; while (g_gameEntries[n].rva) ++n;
    if (n > 128) { Log("plugin: too many functions"); return false; }
    unsigned char* near_ = nullptr;   // a page within a five-byte jump's reach (2 GB): the long jumps are there
    for (size_t off = 0x10000; off < 0x70000000 && !near_; off += 0x10000) near_ = (unsigned char*)VirtualAlloc(g_exe - off, 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!near_) { Log("plugin: no memory near the game's program; nothing was changed"); return false; }
    for (int i = 0; i < n; ++i) { static const unsigned char far_[6] = { 0xff, 0x25, 0, 0, 0, 0 }; memcpy(near_ + i * 16, far_, 6); memcpy(near_ + i * 16 + 6, &g_gameEntries[i].ours, 8); }
    DWORD old; VirtualProtect(near_, 0x1000, PAGE_EXECUTE_READ, &old); int before = 0;
    for (int i = 0; i < n; ++i) {
        const GameEntry& e = g_gameEntries[i]; unsigned char* at = (unsigned char*)g_exe + e.rva;
        if (Crc(at, e.size) != e.crc) { ++before; Log("plugin: 0x%llx was already changed by something else (it starts with %02x %02x %02x %02x %02x); Afterglow needs this function and takes it over", 0x140000000ull + e.rva, at[0], at[1], at[2], at[3], at[4]); }
        g_jump[i][0] = 0xe9; const int32_t to = (int32_t)(near_ + i * 16 - (at + 5)); memcpy(g_jump[i] + 1, &to, 4);
        if (!Write(at, g_jump[i], 5)) { Log("plugin: 0x%llx cannot be written (error %lu)", 0x140000000ull + e.rva, GetLastError()); return false; }
        g_after[i] = Crc(at, e.size);
    }
    Log("plugin: %d functions of the game replaced in memory, %d of them changed by something else before; %d names of the game linked", n, before, (int)(g_gameTableEnd - g_gameTable));
    return true;
}

static void LookForOthers(const char* when)
{
    int found = 0;
    for (int i = 0; g_gameEntries[i].rva; ++i) {
        const GameEntry& e = g_gameEntries[i]; const unsigned char* at = (const unsigned char*)g_exe + e.rva; if (g_told[i] || Crc(at, e.size) == g_after[i]) continue;
        g_told[i] = true; ++found;
        Log(memcmp(at, g_jump[i], 5) ? "compatibility: another plugin hooked 0x%llx after Afterglow; it is called first" : "compatibility: another plugin changed code inside 0x%llx, a function Afterglow replaces; that change has no effect", 0x140000000ull + e.rva);
    }
    Log("compatibility: %s: %d new changes by other plugins in the functions Afterglow replaces", when, found);
}
static void OnMessage(F4SEMessage* m) { if (m->type == kPostPostLoad) LookForOthers("all plugins loaded"); else if (m->type == kGameLoaded) LookForOthers("game loaded"); }

extern "C" __declspec(dllexport) bool F4SEPlugin_Query(const F4SEInterface* f4se, PluginInfo* info)
{
    info->infoVersion = 1; info->name = "Afterglow"; info->version = 1;
    return !f4se->isEditor && f4se->runtimeVersion == kRuntime;   // every address is of 1.10.163; F4SE's log says that the plugin declined
}

extern "C" __declspec(dllexport) bool F4SEPlugin_Load(const F4SEInterface* f4se)
{
    g_exe = (char*)GetModuleHandleA(nullptr);
    for (uint64_t* p = g_gameTable; p != g_gameTableEnd; ++p) *p += (uint64_t)g_exe;
    SetProcessDPIAware();   // 3840 x 2160 is that many pixels whatever Windows' display scaling is
    F4Rhi_Start();
    Log("plugin: F4SE %u.%u.%u, game at %p", f4se->f4seVersion >> 24, f4se->f4seVersion >> 16 & 255, f4se->f4seVersion >> 4 & 0xfff, g_exe);
    if (!TakeOver()) return false;
    auto* messages = (F4SEMessaging*)f4se->QueryInterface(kMessaging);
    if (!messages || !messages->RegisterListener(f4se->GetPluginHandle(), "F4SE", OnMessage)) Log("plugin: no messages from F4SE; changes by other plugins are not looked for");
    return true;
}
