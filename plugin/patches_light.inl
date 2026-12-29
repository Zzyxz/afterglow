// The deferred lights, the game's 0x1428529b0: it draws the sun, the ambient light and the lamps one after another. At these places the ray
// tracing takes over what it computes itself. Included by patches.cpp. All of it runs on the main thread, once or twice a frame.
extern "C" {
void __cdecl F4RHI_CullMark(unsigned what);
int __cdecl F4RHI_SunShadows(int stage, void* rendererData, void* renderTargetManager, int secondTarget);
int __cdecl F4RHI_LightShadows(int stage, void* light, unsigned technique, void* rendererData, void* renderTargetManager, int secondTarget);
int __cdecl F4RHI_Ambient(int stage, void* rendererData, void* renderTargetManager, int secondTarget);
}
enum { kSunNoDraw = 1, kSunNoAccumulate = 2, kSunNoGodrays = 4, kSunWithFocus = 16 };        // F4RHI_SunShadows, stage 2: what of the sun's shadow maps is not needed
enum { kLampsOn = 1, kLampsNoMapDraw = 2, kLampsNoMapAccumulate = 4 };                        // F4RHI_LightShadows, stage 0
static struct { int sun, lamps; bool shadows, traceAmbient, ambientOn, lampTaken; } s_light;

static int Second() { return G<bool>(AT(0x146721bc7)) ? 1 : 0; }                                 // a second light target (specular) is bound
static bool ShadowMaps() { return G<bool>(AT(0x1438c938c)); }
static void Flush() { Fn<void(void*)>(AT(0x141d0b760))(&G<char>(AT(0x1461e0900))); }
static void EndPass() { Fn<void()>(AT(0x14287fbb0))(); }
static bool Godrays(char* light) { return G<bool>(AT(0x1467232cd)) && Fn<bool(void*)>(AT(0x1428c9aa0))(light) && Fn<float(void*)>(AT(0x1428c9ac0))(light) > 0.01f && G<float>(AT(0x1467232c8)) > 0.01f; }
static void DropCasters(char* light)   // the passes collected for a light's shadow maps that are not drawn after all (drawing empties the lists otherwise)
{
    char* maps = *(char**)(light + 0x198);
    for (unsigned i = 0, n = *(unsigned*)(light + 0x190); i < n; ++i)
        if (void* list = *(void**)(maps + i * 0xf0 + 0x48)) { Fn<void(void*, bool)>(AT(0x14282f080))(list, true); Fn<void(void*, void*)>(AT(0x14282f200))(list, nullptr); }
}

WRAP(Lights, void, ()) { memset(&s_light, 0, sizeof s_light); F4RHI_CullMark(1); o_Lights(); }

// The sun. esi: whether it is drawn; r14: the light
MID(SunPlan)
{
    if (!(unsigned char)VER(c.rsi, c.rbx) || !ShadowMaps() || Fn<bool()>(AT(0x141ccb850))()) return;
    int plan = F4RHI_SunShadows(2, nullptr, nullptr, 0); if (plan < 0 || !(plan & kSunNoDraw)) return;
    if (G<int>(AT(0x1467231d0)) && !(plan & kSunWithFocus)) return;
    char* sun = GameNew() ? *(char**)(c.rax + 0x208) : (char*)c.r14;
    if (Godrays(sun)) {   // its light shafts read the maps: ours take over, or the maps stay
        if (!(plan & kSunNoGodrays)) return;
        const char* light = *(char**)(sun + 0xb8); const float* colour = (const float*)(light + 0x12c); const float scale = Fn<float(void*)>(AT(0x1428c9ac0))(sun) * *(const float*)(light + 0x144);
        float p[16] = { colour[0] * scale, colour[1] * scale, colour[2] * scale, G<float>(AT(0x1467232c8)) }; memcpy(p + 4, &G<float>(AT(0x1467239e0)), 11 * sizeof(float));   // the medium: three colours, two phases
        F4RHI_SunGodrays(0, p, nullptr);
    }
    s_light.sun = plan & (kSunNoDraw | kSunNoAccumulate | kSunNoGodrays);
}
MID(SunCasters) { if (s_light.sun & kSunNoAccumulate) c.Goto(AT(0x1428537fe)); }
MID(SunCascades) { if (!s_light.sun) return; if (!(s_light.sun & kSunNoAccumulate)) DropCasters((char*)c.r14); c.Goto(AT(0x1428538b3)); }
MID(SunAsk)   // r12b: the game's tiled lighting has the ambient light already
{
    s_light.shadows = (unsigned char)VER(c.rsi, c.rbx) && ShadowMaps() && F4RHI_SunShadows(0, Renderer(), Targets(), 0) != 0;
    s_light.traceAmbient = !(unsigned char)VER(c.r12, c.r13) && F4RHI_Ambient(0, Renderer(), Targets(), 0) != 0;
}
MID(SunShadowKind) { if (s_light.shadows || s_light.sun) { VER(c.rsi, c.rbx) = 0x201; c.Goto(AT(0x142853990)); } }       // drawn without the shadow maps
MID(SunWithAmbient) { if (s_light.shadows || s_light.traceAmbient) c.Goto(AT(0x1428539c0)); }                // the ambient light not in the same pass
MID(SunGodrayMask) { if (s_light.shadows || s_light.sun) c.Goto(AT(0x142853e90)); }
static void SunShadowed() { if (s_light.shadows) F4RHI_SunShadows(1, Renderer(), Targets(), Second()); } // the traced shadows onto the sun's light
MID(SunDrawnOutside) { SunShadowed(); }
MID(SunDrawn) { SunShadowed(); }

// The ambient light: into targets of its own while the ray tracing replaces or darkens it
MID(AmbientNeeded) { if (s_light.shadows || s_light.traceAmbient) c.Goto(AT(0x1428547a3)); }
MID(AmbientBegin) { if (s_light.traceAmbient) { Flush(); s_light.ambientOn = F4RHI_Ambient(1, Renderer(), Targets(), Second()) != 0; } }
MID(AmbientEnd) { if (s_light.ambientOn) { s_light.ambientOn = false; EndPass(); Flush(); F4RHI_Ambient(2, Renderer(), Targets(), Second()); } }

// The lamps
static void Flare(char* lamp) { if (*(void**)(lamp + 0x188)) Fn<void(void*)>(AT(0x142859790))(lamp); }
static bool Take(char* lamp, unsigned technique) { return F4RHI_LightShadows(1, lamp, technique, Renderer(), Targets(), Second()) != 0; }
MID(LampsBegin)
{
    const char* scene = G<char*>(AT(0x1467231b0)); if (!*(int*)(scene + 0x148) && !*(int*)(scene + 0x14c)) return;
    const int plan = F4RHI_LightShadows(0, nullptr, 0, Renderer(), Targets(), Second()); s_light.lamps = plan > 0 && plan & kLampsOn ? plan : 0;
}
MID(LampDraw) { char* lamp = (char*)VER(c.rcx, c.rdx); if (s_light.lamps && Take(lamp, (unsigned)c.rax)) { Flare(VER(c.sp<char*>(0x40), lamp)); c.Goto(AT(0x142855453)); } }
MID(ShadowLampMaps)   // rsi: a lamp with shadow maps, about to collect its casters
{
    s_light.lampTaken = false; char* lamp = (char*)VER(c.rsi, c.r14); if (!s_light.lamps || *(int*)(*(char**)(lamp + 0x198) + 0x54) == -1) return;
    const bool spot = Virtual<bool>(lamp, 0x28); unsigned technique = spot ? 0x400 : 4;
    if (lamp[0x179]) technique |= 0x800; else if (lamp[0x178]) technique |= 0x200;
    if (lamp[0x17a]) technique |= 0x4000;
    if (lamp[0x17b]) technique |= 0x8000;
    if (*(void**)(lamp + 0x158)) technique |= 0x1000;
    s_light.lampTaken = Take(lamp, technique | 0x80000000u);
    if (!s_light.lampTaken || !(s_light.lamps & kLampsNoMapDraw) || (spot && (lamp[0x1d4] || Godrays(lamp)))) return;   // (its shafts and its cone of dust read the maps)
    if (!(s_light.lamps & kLampsNoMapAccumulate)) { (*(void (***)(void*, void*))lamp)[0x48 / 8](lamp, &G<char>(AT(0x1467233c0))); DropCasters(lamp); }
    Flare(lamp); c.Goto(AT(0x142855c9c));
}
MID(ShadowLampDraw) { if (s_light.lampTaken) c.Goto(AT(0x142855999)); }                                      // its maps are drawn, its light is ours
MID(LampsEnd) { if (s_light.lamps) { s_light.lamps = 0; EndPass(); Flush(); F4RHI_LightShadows(2, nullptr, 0, Renderer(), Targets(), Second()); } }
