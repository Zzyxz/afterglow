// Fallout 4 Community Shaders beside Afterglow (docs/port/community_shaders.md). Where the two do the same thing, Community
// Shaders wins: the options below are held at the given value for the session, whatever f4rhi.ini or a menu says, and menus
// do not offer them. Nothing is written to a file: without Community Shaders the player's own choices are back.
//
// Its settings are read once, before anything else reads a switch. Script extender plugins load in the order of their names,
// so its DLL is not in memory yet: the file beside ours says that it is installed. Its features are chosen at the start of
// the game (`load = true` under [features.X] of its settings file), which is also when they can change here.
#pragma once
#include "options.h"

namespace community {

struct Rule { const char* feature; const char* option; const char* value; };
// Feature names as in the headings of FO4CommunityShaders.toml (0.6.0). An option not in the table of options.h is a plain switch.
inline const Rule kRules[] = {
    { "ScreenSpaceGI", "F4RHI_GI", "0" }, { "ScreenSpaceGI", "F4RHI_AO", "0" },
    { "Skylighting", "F4RHI_GI", "0" }, { "ImageBasedLighting", "F4RHI_GI", "0" },               // the light in the shade: theirs
    { "Skylighting", "F4RHI_SUNCASCADES", "0" }, { "Skylighting", "F4RHI_UMBRA_NOSHADOW", "0" },    // both read the game's own shadow maps, which ray-traced sun shadows leave out
    { "VolumetricShadows", "F4RHI_SUNCASCADES", "0" }, { "VolumetricShadows", "F4RHI_UMBRA_NOSHADOW", "0" },
    { "Skylighting", "F4RHI_GODRAYS", "0" }, { "VolumetricShadows", "F4RHI_GODRAYS", "0" },         // with those maps the game draws its own sun shafts and never asks for ours (F4RHI_SunShadows, stage 2)
    { "CloudShadows", "F4RHI_CLOUDS", "0" }, { "CloudShadows", "F4RHI_CLOUDSHADOWS", "0" },   // theirs are the shadows of the game's own clouds
    { "SubsurfaceScattering", "F4RHI_SKIN", "0" },
    { "ScreenSpaceShadows", "F4RHI_CONTACTSHADOWS", "0" },
    { "LightLimitFix", "F4RHI_LIGHTSHADOWS", "0" },
    { "VanillaPBR", "F4RHI_GGX", "0" }, { "VanillaPBR", "F4RHI_METAL", "0" }, { "VanillaPBR", "F4RHI_RTREFLECT", "0" },
    { "TruePBR", "F4RHI_GGX", "0" }, { "TruePBR", "F4RHI_METAL", "0" }, { "TruePBR", "F4RHI_RTREFLECT", "0" }, { "TruePBR", "F4RHI_SKIN", "0" }, { "TruePBR", "F4RHI_HAIR", "0" },   // (0.6.1) its own surface data in the G-buffer and its own light shaders
    { "TruePBR", "F4RHI_LIGHTSHADOWS", "0" },   // our lamps know neither its metal nor its gloss: a PBR surface would lose its highlights under them. Bounced light takes its surface colour: f4rhi.cpp, kAdd
    { "DynamicCubemaps", "F4RHI_RTREFLECT", "0" },
    { "HairSpecular", "F4RHI_HAIR", "0" }, { "Skin", "F4RHI_SKIN", "0" }, { "WetnessEffects", "F4RHI_WETGROUND", "0" },   // (0.6.1)
    { "WaterEffects", "F4RHI_RTREFLECT_WATER", "0" }, { "WaterEffects", "F4RHI_WAVES", "0" }, { "WaterEffects", "F4RHI_FOAM", "0" }, { "WaterEffects", "F4RHI_WATER_COLOUR", "0" },
    { "UnifiedWater", "F4RHI_RTREFLECT_WATER", "0" }, { "UnifiedWater", "F4RHI_WAVES", "0" }, { "UnifiedWater", "F4RHI_FOAM", "0" }, { "UnifiedWater", "F4RHI_WATER_COLOUR", "0" },
    { "PerformanceOverlay", "F4RHI_COUNTER", "0" },
};
// These replace the graphics device or the swap chain with their own, on a real Direct3D 11 device: there is no renderer of ours then.
inline const char* const kDevice[] = { "Upscaling", "FrameGeneration", "HDRDisplay", "RenderDoc", "PathTracing" };

// The shader list (rhi\native\n11_plan.h) names the game's own shaders. With Community Shaders' in their place about one combination in five came
// from it (1.10.163, 0.6.0), so half a minute at the first start and up to 1.2 GB would be for nothing. F4RHI_PSOPLAN=1 prepares them all the same.
inline void NoPlan() { if (!GetEnvironmentVariableA("F4RHI_PSOPLAN", nullptr, 0)) SetEnvironmentVariableA("F4RHI_PSOPLAN", "0"); }

// Other mods that draw the same things, known by the DLL beside ours. As above: theirs wins, for the session, and the log says so.
struct Mod { const char* dll; const char* name; Rule rules[20]; };
inline const Mod kMods[] = {
    { "AtmosphereP0.dll", "Atmospheric Rendering Overhaul (ARO)", {   // its own sky, clouds, fog, light in the air, bounced light and water reflections; its fog and soft shadows read the game's shadow maps
        { "", "F4RHI_CLOUDS", "0" }, { "", "F4RHI_CLOUDSHADOWS", "0" }, { "", "F4RHI_RAINBOW", "0" }, { "", "F4RHI_GODRAYS", "0" }, { "", "F4RHI_LAMPAIR", "0" }, { "", "F4RHI_AIR", "0" }, { "", "F4RHI_FOG_BRIGHT", "1" }, { "", "F4RHI_FOG_FAR", "1" },
        { "", "F4RHI_GI", "0" }, { "", "F4RHI_RTREFLECT_WATER", "0" }, { "", "F4RHI_WAVES", "0" }, { "", "F4RHI_FOAM", "0" }, { "", "F4RHI_WATER_COLOUR", "0" }, { "", "F4RHI_SUNCASCADES", "0" }, { "", "F4RHI_UMBRA_NOSHADOW", "0" } } },
};

struct State { bool installed = false, shaders = true, device = false; char dll[MAX_PATH] = ""; char on[512] = ""; char held[512] = ""; };
inline State& S() { static State s; return s; }

inline void Add(char* list, size_t size, const char* word) { if (strlen(list) + strlen(word) + 3 < size) { if (*list) strcat_s(list, size, ", "); strcat_s(list, size, word); } }
inline void Hold(const char* option, const char* value)
{
    f4opt::Option* o = f4opt::T().Find(option);
    char t[80]; sprintf_s(t, "%s=%s", option, value); if (strstr(S().held, t)) return;   // (named by another rule as well: every rule for an option has the same value)
    if (o) { o->forced = value; o->offer = ""; } else SetEnvironmentVariableA(option, value);
    Add(S().held, sizeof S().held, t);
}
inline void Feature(const char* name)
{
    Add(S().on, sizeof S().on, name);
    for (const char* d : kDevice) if (!strcmp(d, name)) S().device = true;
}

// A feature of Community Shaders that is on, by its name (after Start()).
inline bool On(const char* name)
{
    if (!S().shaders) return false;
    char list[sizeof S().on + 2], word[64]; sprintf_s(list, "%s, ", S().on); sprintf_s(word, "%s, ", name); const char* at = strstr(list, word); return at && (at == list || at[-1] == ' ');
}

// Before Start(). AFTERGLOW_MODS=0: as if none were there (tests). `found`: their names, `gave`: what was held for them.
inline char* Found() { static char s[256]; return s; }
inline char* Gave() { static char s[512]; return s; }
inline void Mods(const char* folder)
{
    char e[8]; if (GetEnvironmentVariableA("AFTERGLOW_MODS", e, sizeof e) && e[0] == '0') return;
    for (const Mod& m : kMods) {
        char path[MAX_PATH + 64]; sprintf_s(path, "%s%s", folder, m.dll); if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) continue;
        Add(Found(), 256, m.name); for (const Rule& r : m.rules) if (r.option) Hold(r.option, r.value);
    }
    strcpy_s(Gave(), 512, S().held); S().held[0] = 0;
}

// `folder`: Afterglow's own, with the last backslash: Data\F4SE\Plugins\. AFTERGLOW_COMMUNITY=0: as if it were not there (tests).
inline void Start(const char* folder)
{
    State& s = S(); char e[8]; if (GetEnvironmentVariableA("AFTERGLOW_COMMUNITY", e, sizeof e) && e[0] == '0') return;
    sprintf_s(s.dll, "%sFO4CommunityShaders.dll", folder); if (GetFileAttributesA(s.dll) == INVALID_FILE_ATTRIBUTES) return;
    s.installed = true;
    char path[MAX_PATH + 64]; sprintf_s(path, "%sFO4CommunityShaders\\FO4CommunityShaders.toml", folder);
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr); if (f == INVALID_HANDLE_VALUE) { NoPlan(); return; }   // (never started yet: every feature is off)
    const DWORD size = GetFileSize(f, nullptr); char* text = size && size < 4u << 20 ? (char*)malloc(size + 1) : nullptr; DWORD got = 0;
    if (text && !ReadFile(f, text, size, &got, nullptr)) got = 0; CloseHandle(f); if (!text) { NoPlan(); return; } text[got] = 0;
    char feature[64] = "", section[64] = "";
    for (char *line = text, *next; line; line = next) {
        next = strchr(line, '\n'); if (next) *next++ = 0;
        char t[128]; size_t n = 0; for (const char* p = line; *p && *p != '#' && n < sizeof t - 1; ++p) if (*p != ' ' && *p != '\t' && *p != '\r') t[n++] = *p; t[n] = 0;
        if (t[0] == '[') { feature[0] = 0; char* end = strchr(t, ']'); if (end) *end = 0; strncpy_s(section, t + 1, _TRUNCATE); if (!strncmp(section, "features.", 9) && !strchr(section + 9, '.')) strcpy_s(feature, section + 9); continue; }
        if (feature[0] && !strcmp(t, "load=true")) Feature(feature);
        if (!strcmp(section, "shader_ownership") && !strcmp(t, "enable_shaders=false")) s.shaders = false;
    }
    free(text);
    if (s.device) { SetEnvironmentVariableA("F4RHI_MODE", "dx11"); return; }   // (StartDefaults then switches nothing on)
    if (!s.shaders) return;   // its features draw nothing: ours stay
    NoPlan();
    for (const Rule& r : kRules) if (On(r.feature)) Hold(r.option, r.value);
}
}   // namespace community
