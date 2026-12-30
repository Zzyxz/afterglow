// Hooks into the player's own copy of the game (1.10.163 or 1.11.240: rhi/game.h). Nothing of the game's code is part of Afterglow: plugin/sites.txt and sites_240.txt name the places,
// plugin/sites.py measures them (lengths and checksums only: sites.inc, sites_240.inc), and what a hook has to move out of the way is copied from the running game.
//   WRAP(name, ret, (args))   the function at the site calls ours; o_name(...) is the game's own (or that of the plugin that hooked it before us)
//   CALL(name, ret, (args))   one call instruction calls ours; o_name(...) is what it called before
//   MID(name)                 ours runs before the instruction at the site: c holds the registers and can change them; Goto() continues elsewhere
// A site that does not look as expected switches off its group (sites.txt) and is named in the log.
#pragma once
#include <windows.h>
#include <stdint.h>
#include <xmmintrin.h>
#include "../rhi/game.h"

extern char* g_exe;
#define AT(address) (0x140000000ull + RVA((address) - 0x140000000ull))                                                 // the source's 1.10.163 address in the version that runs
template <class T> inline T& G(uint64_t address) { return *(T*)(g_exe + (address - 0x140000000ull)); }              // a variable of the game
template <class F> inline F* Fn(uint64_t address) { return (F*)(g_exe + (address - 0x140000000ull)); }              // a function of the game
void* GameTls();                                                                                                    // this thread's block of the game's thread-local variables

struct Ctx {   // the order in which the stub saves them (hooks.cpp)
    __m128 x[8]; uint64_t r15, r14, r13, r12, r11, r10, r9, r8, rdi, rsi, rbp, rbx, rdx, rcx, rax, flags, rip;
    char* rsp() { return (char*)(&rip + 1); }
    template <class T = uint64_t> T& sp(int at) { return *(T*)(rsp() + at); }
    template <class T = uint64_t> T& bp(int at) { return *(T*)((char*)rbp + at); }
    float& f(int i) { return ((float*)&x[i])[0]; }
    void Goto(uint64_t address) { rip = (uint64_t)g_exe + (address - 0x140000000ull); }
};
#define WRAP(name, ret, args) static ret (*o_##name) args; static ret h_##name args
#define CALL(name, ret, args) static ret (*o_##name) args; static ret h_##name args
#define MID(name) static void h_##name(Ctx& c)

enum HookKind : uint8_t { kWrap, kCall, kMid, kImm };
struct HookSite { HookKind kind; const char* name; const char* group; uint32_t rva, size, crc; const unsigned char* parts; void* ours; void** before; uint32_t from, to; };
void HooksLeaveOut(const char* group);                       // before HooksInstall: not this group
void HooksOnly(const char* groups);                         // before HooksInstall: only these groups (",a,b,")
bool HooksInstall(const HookSite* sites, int count);        // false: nothing could be written
bool HookGroupOn(const char* group);
void HooksLookForOthers(const char* when);                  // names what other plugins changed after us
