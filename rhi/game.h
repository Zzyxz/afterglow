// The game's program: Afterglow runs in two versions of it, 1.10.163 and 1.11.240 (Steam). The source names every place by its address in
// 1.10.163; game_table.inc has the same place in 1.11.240 (devtools/port writes it). A place that is missing there does not compile.
#pragma once
#include <windows.h>
#include <stdint.h>
struct GamePlace { uint32_t was, now; };
constexpr GamePlace kGamePlaces[] = {
#include "game_table.inc"
};
constexpr uint32_t GameNow(uint32_t was)
{
    unsigned lo = 0, hi = sizeof kGamePlaces / sizeof *kGamePlaces;
    while (lo < hi) { const unsigned m = (lo + hi) / 2; if (kGamePlaces[m].was < was) lo = m + 1; else hi = m; }
    return kGamePlaces[lo].was == was ? kGamePlaces[lo].now : throw "not in game_table.inc";
}
enum GameVersion { kGameNotAsked, kGameUnknown, kGame163, kGame240 };
inline GameVersion GameFind()
{
    const char* exe = (const char*)GetModuleHandleW(nullptr); const auto* nt = (const IMAGE_NT_HEADERS64*)(exe + ((const IMAGE_DOS_HEADER*)exe)->e_lfanew);
    const uint32_t size = nt->OptionalHeader.SizeOfImage; return size == 0x425a000 ? kGame240 : size >= 0x6a90000 && size < 0x6e00000 ? kGame163 : kGameUnknown;
}
inline GameVersion g_game = kGameNotAsked;      // found at the first question: constants of other files are set before any order of theirs is certain
inline GameVersion GameIs() { if (g_game == kGameNotAsked) g_game = GameFind(); return g_game; }
inline bool GameNew() { return GameIs() == kGame240; }
inline bool GameKnown() { return GameIs() != kGameUnknown; }
#define RVA(was) (GameNew() ? [] { constexpr uint32_t v = GameNow(was); return (size_t)v; }() : (size_t)(was))
#define VER(was, now) (GameNew() ? (now) : (was))      // a field, a register or a number that differs between the two
