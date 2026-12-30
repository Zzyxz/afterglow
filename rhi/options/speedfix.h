// The repairs of the game's speed at high frame rates (F4RHI_FRAMETIME, the hooks of the group "frametime", JumpHook) beside High FPS
// Physics Fix (Nexus 44798), which does the same job and hooks some of the same places. F4RHI_SPEEDFIX: auto (on, unless that mod's DLL
// is beside ours), 1, 0. Decided once, at the start: when it is off none of those hooks is placed.
#pragma once
#include "options.h"

namespace speedfix {

struct State { bool other = false, on = true, asked = false; };   // other: High FPS Physics Fix is installed; asked: the player's own choice, not auto
inline State& S() { static State s; return s; }

// `folder`: Afterglow's own, with the last backslash: Data\F4SE\Plugins\. After f4opt::StartDefaults. `given`: F4RHI_FRAMETIME was set before it (tests): nothing is changed.
inline void Start(const char* folder, bool given)
{
    State& s = S(); char path[MAX_PATH + 32]; sprintf_s(path, "%sHighFPSPhysicsFix.dll", folder); s.other = GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
    char e[16]; const DWORD n = f4opt::Env("F4RHI_SPEEDFIX", e, sizeof e); const char v = n && n < sizeof e ? e[0] : 'a';
    s.asked = v == '0' || v == '1'; s.on = s.asked ? v == '1' : !s.other;
    if (given) { s.on = true; return; }
    if (!s.on) SetEnvironmentVariableA("F4RHI_FRAMETIME", "0");
}
}   // namespace speedfix
