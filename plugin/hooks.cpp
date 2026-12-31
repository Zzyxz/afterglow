// See hooks.h.
#include "hooks.h"
#include <initializer_list>
#include <intrin.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <windows.h>
#include <psapi.h>
void PluginLog(const char* format, ...);   // rhi/f4rhi.cpp

char* g_exe;
void* GameTls() { return ((char**)__readgsqword(0x58))[G<uint32_t>(AT(0x1467347b4))]; }

static const HookSite* g_sites; static int g_count;
struct Installed { bool on, told; unsigned char bytes[8]; uint8_t size; };
static Installed g_done[256];
static unsigned char *g_near, *g_nearEnd;

static uint32_t Crc(const unsigned char* p, size_t n, uint32_t c = ~0u) { while (n--) { c ^= *p++; for (int k = 0; k < 8; ++k) c = c >> 1 ^ (0xedb88320u & (0u - (c & 1))); } return c; }
static uint64_t Name(const HookSite& s) { return 0x140000000ull + s.rva; }
static bool Write(void* to, const void* from, size_t size)
{
    DWORD old; if (!VirtualProtect(to, size, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy(to, from, size); VirtualProtect(to, size, old, &old); FlushInstructionCache(GetCurrentProcess(), to, size); return true;
}

struct Emit {
    unsigned char* p;
    void b(std::initializer_list<int> l) { for (int v : l) *p++ = (unsigned char)v; }
    void d(int32_t v) { memcpy(p, &v, 4); p += 4; }
    void q(const void* v) { memcpy(p, &v, 8); p += 8; }
    void rel(const void* target) { d((int32_t)((const unsigned char*)target - (p + 4))); }
    void far_(const void* target) { b({ 0xff, 0x25 }); d(0); q(target); }                    // jmp [rip]: any distance
    // The game's instructions of the site, moved here: `parts` has two bytes for each: its length and where in it a distance is (0: none, 255: a short jump)
    void moved(const unsigned char* at, const unsigned char* parts)
    {
        for (; parts[0]; at += parts[0], parts += 2) {
            const int n = parts[0], o = parts[1];
            if (o == 255) { const unsigned char* target = at + 2 + (signed char)at[1]; if (at[0] == 0xeb) b({ 0xe9 }); else b({ 0x0f, at[0] + 0x10 }); rel(target); continue; }
            memcpy(p, at, n);
            if (o) { int32_t v; memcpy(&v, at + o, 4); v += (int32_t)(at - p); memcpy(p + o, &v, 4); }
            p += n;
        }
    }
};

static unsigned char* MidStub(Emit& e, const HookSite& s, unsigned char* at)
{
    unsigned char* start = e.p;
    e.b({ 0x6a, 0, 0x9c, 0x50, 0x51, 0x52, 0x53, 0x55, 0x56, 0x57, 0x41,0x50, 0x41,0x51, 0x41,0x52, 0x41,0x53, 0x41,0x54, 0x41,0x55, 0x41,0x56, 0x41,0x57 });   // push 0; pushfq; push rax rcx rdx rbx rbp rsi rdi r8..r15
    e.b({ 0x48,0x8d,0x64,0x24,0x80 });                                                       // lea rsp, [rsp-0x80]
    for (int i = 0; i < 8; ++i) e.b({ 0x0f,0x11,0x44 | i << 3,0x24,i * 16 });                // movups [rsp+16 i], xmm i
    e.b({ 0x48,0x89,0xe1, 0x48,0x89,0xe3, 0x48,0x83,0xe4,0xf0, 0x48,0x83,0xec,0x20, 0xfc, 0x48,0xb8 }); e.q(s.ours);   // mov rcx, rsp; mov rbx, rsp; and rsp, -16; sub rsp, 32; cld; mov rax, ours
    e.b({ 0xff,0xd0, 0x48,0x89,0xdc });                                                      // call rax; mov rsp, rbx
    for (int i = 0; i < 8; ++i) e.b({ 0x0f,0x10,0x44 | i << 3,0x24,i * 16 });
    e.b({ 0x48,0x8d,0xa4,0x24,0x80,0,0,0, 0x41,0x5f, 0x41,0x5e, 0x41,0x5d, 0x41,0x5c, 0x41,0x5b, 0x41,0x5a, 0x41,0x59, 0x41,0x58, 0x5f, 0x5e, 0x5d, 0x5b, 0x5a, 0x59, 0x58 });
    e.b({ 0x48,0x83,0x7c,0x24,0x08,0, 0x74,2, 0x9d, 0xc3, 0x9d, 0x48,0x8d,0x64,0x24,0x08 }); // cmp [rsp+8], 0; je +2; popfq; ret | popfq; lea rsp, [rsp+8]
    e.moved(at, s.parts); e.b({ 0xe9 }); e.rel(at + s.size);
    return start;
}

// What a call goes to now; null if this is no call any more
static void* CallTarget(const unsigned char* at)
{
    int32_t v; if (at[0] == 0xe8) { memcpy(&v, at + 1, 4); return (void*)(at + 5 + v); }
    if (at[0] == 0xff && at[1] == 0x15) { memcpy(&v, at + 2, 4); return *(void**)(at + 6 + v); }
    return nullptr;
}
static void* JumpTarget(const unsigned char* at)   // another plugin's hook at a function's start
{
    int32_t v; if (at[0] == 0xe9) { memcpy(&v, at + 1, 4); return (void*)(at + 5 + v); }
    if (at[0] == 0xff && at[1] == 0x25) { memcpy(&v, at + 2, 4); return *(void**)(at + 6 + v); }
    return nullptr;
}
static bool Fits(const HookSite& s)
{
    const unsigned char* at = (const unsigned char*)g_exe + s.rva;
    if (s.kind == kCall) return CallTarget(at) != nullptr;
    if (s.kind == kImm) return !memcmp(at, &s.from, s.size);
    return Crc(at, s.size) == s.crc || (s.kind == kWrap && JumpTarget(at));
}

static const char* g_off[64]; static int g_offCount;
static const char* g_only;   // the only groups placed, with commas around each; null: all
void HooksOnly(const char* groups) { g_only = groups; }
void HooksLeaveOut(const char* group) { if (g_offCount < 64) g_off[g_offCount++] = group; }
bool HookGroupOn(const char* group) { if (g_only) { char w[40]; sprintf_s(w, ",%s,", group); if (!strstr(g_only, w)) return false; } for (int i = 0; i < g_offCount; ++i) if (!strcmp(g_off[i], group)) return false; return true; }

bool HooksInstall(const HookSite* sites, int count)
{
    g_sites = sites; g_count = count; const size_t size = 0x10000;
    if (count > 256) { PluginLog("plugin: too many hooks"); return false; }
    for (size_t off = 0x10000; off < 0x70000000 && !g_near; off += 0x10000) g_near = (unsigned char*)VirtualAlloc(g_exe - off, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);   // within reach of a five-byte jump (2 GB)
    if (!g_near) { PluginLog("plugin: no memory near the game's program; nothing was changed"); return false; }
    char list[256]; char off[256] = {}; int n = GetEnvironmentVariableA("AFTERGLOW_HOOKS_OFF", list, sizeof list);     // groups to leave out, for finding a fault: a,b,c
    for (char* t = n > 0 && n < (int)sizeof list ? strtok(strcpy(off, list), ",") : nullptr; t && g_offCount < 64; t = strtok(nullptr, ",")) { g_off[g_offCount++] = _strdup(t); PluginLog("plugin: hooks '%s' left out (AFTERGLOW_HOOKS_OFF)", t); }
    for (int i = 0; i < count; ++i) if (HookGroupOn(sites[i].group) && !Fits(sites[i])) {
        const unsigned char* at = (const unsigned char*)g_exe + sites[i].rva;
        PluginLog("compatibility: %s (0x%llx) was changed by something else (%02x %02x %02x %02x %02x); Afterglow leaves out '%s'", sites[i].name, Name(sites[i]), at[0], at[1], at[2], at[3], at[4], sites[i].group);
        if (HookGroupOn(sites[i].group) && g_offCount < 64) g_off[g_offCount++] = sites[i].group;
    }
    Emit e{ g_near }; int on = 0, chained = 0;
    static unsigned char* stubs[256];
    for (int i = 0; i < count; ++i) {
        const HookSite& s = sites[i]; unsigned char* at = (unsigned char*)g_exe + s.rva; if (s.kind == kImm || !HookGroupOn(s.group)) continue;
        if (e.p + 512 > g_near + size) { PluginLog("plugin: no room for more hooks"); return false; }
        if (s.kind == kMid) { stubs[i] = MidStub(e, s, at); continue; }
        if (s.kind == kCall) *s.before = CallTarget(at);
        else if (Crc(at, s.size) != s.crc) { *s.before = JumpTarget(at); ++chained; }
        else { *s.before = e.p; e.moved(at, s.parts); e.b({ 0xe9 }); e.rel(at + s.size); }
        stubs[i] = e.p; e.far_(s.ours);
    }
    DWORD old; VirtualProtect(g_near, size, PAGE_EXECUTE_READ, &old); FlushInstructionCache(GetCurrentProcess(), g_near, size);
    for (int i = 0; i < count; ++i) {
        const HookSite& s = sites[i]; unsigned char* at = (unsigned char*)g_exe + s.rva; if (!HookGroupOn(s.group)) continue;
        Installed& d = g_done[i];
        if (s.kind == kImm) { memcpy(d.bytes, &s.to, d.size = (uint8_t)s.size); }
        else { Emit w{ d.bytes }; w.b({ s.kind == kCall ? 0xe8 : 0xe9 }); w.d((int32_t)(stubs[i] - (at + 5))); d.size = 5; if (s.kind == kCall && at[0] == 0xff) { w.b({ 0x90 }); d.size = 6; } }
        if (!Write(at, d.bytes, d.size)) { PluginLog("plugin: 0x%llx cannot be written (error %lu)", Name(s), GetLastError()); return false; }
        d.on = true; ++on;
    }
    PluginLog("plugin: %d of %d hooks in place, %d of them ahead of another plugin's; %d bytes of stubs", on, count, chained, (int)(e.p - g_near));
    return true;
}

// The names of the other plugins, and of a dxgi.dll or the like in the game's folder (ReShade, ENB): a report's log should say what else runs. Names only, no paths.
static void WhoElse()
{
    static bool done = false; if (done) return; done = true; HMODULE m[1024]; DWORD size = 0; if (!K32EnumProcessModules(GetCurrentProcess(), m, sizeof m, &size)) return;
    char game[MAX_PATH]; GetModuleFileNameA(nullptr, game, MAX_PATH); if (char* s = strrchr(game, '\\')) s[1] = 0; const size_t n = strlen(game);
    std::string plugins, beside; int count = 0;
    for (DWORD i = 0; i < size / sizeof(HMODULE) && i < 1024; ++i) {
        char p[MAX_PATH]; if (!GetModuleFileNameA(m[i], p, MAX_PATH)) continue; const char* const name = strrchr(p, '\\') ? strrchr(p, '\\') + 1 : p; std::string low(p); for (char& c : low) c = (char)tolower((unsigned char)c);
        if (low.find("\\f4se\\plugins\\") != std::string::npos) { if (low.find("\\plugins\\afterglow") == std::string::npos) { ++count; plugins += plugins.empty() ? "" : ", "; plugins += name; } }
        else if (!_strnicmp(p, game, n) && !strchr(p + n, '\\')) for (const char* d : { "dxgi.dll", "d3d11.dll", "d3d12.dll", "d3d9.dll", "dinput8.dll", "winmm.dll", "version.dll", "xinput1_3.dll", "d3dcompiler_46e.dll" }) if (!_stricmp(name, d)) { beside += beside.empty() ? "" : ", "; beside += name; }
    }
    for (size_t i = 0; i < plugins.size() || !i; i += 700) PluginLog("compatibility: %d other F4SE plugins loaded: %s", count, plugins.empty() ? "none" : plugins.substr(i, 700).c_str());
    if (!beside.empty()) PluginLog("compatibility: in the game's folder and loaded: %s (ReShade, ENB or a mod loader)", beside.c_str());
}
void HooksLookForOthers(const char* when)
{
    WhoElse();
    int found = 0;
    for (int i = 0; i < g_count; ++i) {
        const HookSite& s = g_sites[i]; Installed& d = g_done[i]; if (!d.on || d.told || !memcmp(g_exe + s.rva, d.bytes, d.size)) continue;
        d.told = true; ++found; PluginLog("compatibility: another plugin changed 0x%llx (%s) after Afterglow", Name(s), s.name);
    }
    PluginLog("compatibility: %s: %d new changes by other plugins at Afterglow's %d hooks", when, found, g_count);
}
