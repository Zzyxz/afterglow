// Afterglow as a plugin of the Fallout 4 Script Extender (F4SE 0.6.23 with the game 1.10.163, F4SE 0.7 with 1.11.240). The game's program file is not changed.
//
// F4SE loads this DLL before the game's own start-up code runs. F4SEPlugin_Load then
//   1. starts the renderer module (rhi/f4rhi.cpp, F4Rhi_Start),
//   2. places the hooks of plugin/patches.cpp (plugin/sites.txt lists them): a jump at the start of a function or in place of an instruction,
//      in memory. The game's own code goes on running around them; none of it is contained in this DLL (rhi/ has a few hooks of its own).
// Other plugins: code somebody changed before us, or changes later, is named in the log (F4SE's messages PostPostLoad and GameLoaded).
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// F4SE's interface, as far as it is used (f4se/PluginAPI.h of F4SE 0.6.23)
struct F4SEInterface { uint32_t f4seVersion, runtimeVersion, editorVersion, isEditor; void* (*QueryInterface)(uint32_t id); uint32_t (*GetPluginHandle)(); uint32_t (*GetReleaseIndex)(); };
struct PluginInfo { uint32_t infoVersion; const char* name; uint32_t version; };
struct F4SEMessage { const char* sender; uint32_t type, dataLen; void* data; };
struct F4SEMessaging { uint32_t interfaceVersion; bool (*RegisterListener)(uint32_t listener, const char* sender, void (*handler)(F4SEMessage*)); bool (*Dispatch)(uint32_t, uint32_t, void*, uint32_t, const char*); void* (*GetEventDispatcher)(uint32_t); };
enum { kRuntime = 0x010A0A30, kRuntime240 = 0x010B0F00, kMessaging = 1, kPostPostLoad = 1, kGameLoaded = 9 };

#include "../rhi/options/community.h"
#include "../rhi/options/speedfix.h"
#include "hooks.h"
bool PatchesInstall();   // patches.cpp
void PluginLog(const char* format, ...);   // rhi/f4rhi.cpp
#define Log PluginLog
void F4Rhi_Start();

static void OnMessage(F4SEMessage* m)
{
    if (m->type == kPostPostLoad && community::S().installed && !GetModuleHandleA("FO4CommunityShaders.dll")) Log("community shaders: its file is there, but the script extender did not load it (see f4se.log); what it was given stays off until it is removed or works");
    if (const speedfix::State& sf = speedfix::S(); m->type == kPostPostLoad && !sf.on && sf.other && !GetModuleHandleA("HighFPSPhysicsFix.dll")) Log("game speed fix: the file of High FPS Physics Fix is there, but the script extender did not load it (see f4se.log): nothing keeps the game's speed right now. Remove or update that mod, or set the game speed fix to On");
    const char* when = m->type == kPostPostLoad ? "all plugins loaded" : m->type == kGameLoaded ? "game loaded" : nullptr; if (when) HooksLookForOthers(when);
}

// F4SE 0.7 reads this instead of calling F4SEPlugin_Query (F4SEPluginVersionData in its PluginAPI.h)
struct PluginVersion { uint32_t dataVersion, pluginVersion; char name[256], author[256]; uint32_t addressIndependence, structureIndependence, compatibleVersions[16], seVersionRequired, reservedNonBreaking, reservedBreaking; uint8_t reserved[512]; };
static_assert(sizeof(PluginVersion) == 1116, "F4SE's size");
extern "C" __declspec(dllexport) const PluginVersion F4SEPlugin_Version = { 1, 1, "Afterglow", "local-ai-demon", 0, 4, { kRuntime240 }, 0, 0, 0, {} };   // 4: the structures of 1.11

extern "C" __declspec(dllexport) bool F4SEPlugin_Query(const F4SEInterface* f4se, PluginInfo* info)
{
    info->infoVersion = 1; info->name = "Afterglow"; info->version = 1;
    return !f4se->isEditor && f4se->runtimeVersion == kRuntime;   // (F4SE 0.6 asks here, 0.7 has the table above)
}

extern "C" __declspec(dllexport) bool F4SEPlugin_Load(const F4SEInterface* f4se)
{
    g_exe = (char*)GetModuleHandleA(nullptr);
    if (f4se->runtimeVersion != (uint32_t)(GameIs() == kGame163 ? kRuntime : GameIs() == kGame240 ? kRuntime240 : 0)) return false;   // no address fits another program
    F4Rhi_Start();
    Log("plugin: F4SE %u.%u.%u, game at %p", f4se->f4seVersion >> 24, f4se->f4seVersion >> 16 & 255, f4se->f4seVersion >> 4 & 0xfff, g_exe);
    if (!community::S().device) SetProcessDPIAware();   // 3840 x 2160 is that many pixels whatever Windows' display scaling is (where Community Shaders has the device, the window is its business too)
    if (community::S().device) HooksOnly(",frametime,");   // the device, and all that draws, belongs to Community Shaders
    if (!speedfix::S().on) HooksLeaveOut("frametime");   // High FPS Physics Fix does it, or the player switched it off
    if (!PatchesInstall()) return false;
    auto* messages = (F4SEMessaging*)f4se->QueryInterface(kMessaging);
    if (!messages || !messages->RegisterListener(f4se->GetPluginHandle(), "F4SE", OnMessage)) Log("plugin: no messages from F4SE; changes by other plugins are not looked for");
    return true;
}
