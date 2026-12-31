// The path tracer's side in f4rhi.cpp (F4RHI_PATHTRACE, off by default; docs/port/rt_path.md): its settings, all of them live.
// What it is: the visible surfaces come from the game's own G-buffer; the sun and the lamps on them are traced by the passes that do
// it without the path tracer too (rt_shadow.hlsl, rt_lights.hlsl), and everything else that reaches them comes from whole light paths
// (rt_path.hlsli) through a second rtp::RestirGi, rn.path. Reflections light what the camera does not see the same way.
// It replaces the indirect light, so it needs F4RHI_GI (the scene with its colours exists only then).
struct PathTune {
    std::atomic<int> on{ 0 }, reflect{ 0 }, materials{ 0 }, aim{ 0 };   // read by RtNextFlags from any thread; the rest by the render thread alone
    UINT ratio = 2, paths = 1, bounces = 3, lamps = 1, sunRays = 1, reuse = 2, history = 8, neighbours = 3, filter = 5, smooth = 24, reflBounces = 2, view = 0;
    float sun = 1, sky = 1, lamp = 1, glow = 1, room = 0.25f, colour = 1, sunSize = 0.27f, lampSize = -1, firefly = 8, gloss = 0.3f;
    bool neonAll = false, roulette = true, tail = true, denoise = true, still = true;
    UINT64 readAt = 0; int told = -1;
    UINT madeW = 0, madeH = 0, madeRatio = 0; bool failed = false, matBound = false; UINT stillFrames = 0; float eye[3] = {}, dir[3] = {};   // what rn.path was made for; how long the camera has stood
};
static PathTune pathTune;
static bool PathOn() { return pathTune.on.load(std::memory_order_relaxed) != 0; }
static int RtNextFlags();
static bool PathWish() { return (RtNextFlags() & 2) != 0; }   // it can be switched on while playing: what a mesh is asked for then is kept from the start
static bool PathReflect() { return PathOn() && pathTune.reflect.load(std::memory_order_relaxed) != 0; }
static void PathRead(UINT64 now)   // four times a second at 60 frames
{
    PathTune& p = pathTune; if (p.readAt && now + 1 - p.readAt < 15) return; p.readAt = now + 1; char e[f4opt::VALUE];
    const auto num = [&](const char* name, double none, double lo, double hi) { double v = f4opt::Env(name, e, sizeof e) ? atof(e) : none; return v >= lo && v <= hi ? v : none; };
    p.ratio = num("F4RHI_PT_RES", 2, 1, 2) < 1.5 ? 1 : 2; p.paths = (UINT)num("F4RHI_PT_PATHS", 1, 1, 8); p.bounces = (UINT)num("F4RHI_PT_BOUNCES", 3, 1, 8); p.lamps = (UINT)num("F4RHI_PT_LAMPS", 1, 1, 4);
    p.roulette = num("F4RHI_PT_ROULETTE", 1, 0, 1) != 0; p.tail = num("F4RHI_PT_TAIL", 1, 0, 1) != 0;
    p.sun = (float)num("F4RHI_PT_SUN", 1, 0, 4); p.sky = (float)num("F4RHI_PT_SKY", 1, 0, 4); p.lamp = (float)num("F4RHI_PT_LAMP", 1, 0, 4); p.glow = (float)num("F4RHI_PT_GLOW", 1, 0, 4); p.room = (float)num("F4RHI_PT_ROOM", 0.25, 0, 1); p.colour = (float)num("F4RHI_PT_COLOUR", 100, 0, 100) / 100;
    p.sunRays = (UINT)num("F4RHI_PT_SUNRAYS", 1, 1, 4); p.sunSize = (float)num("F4RHI_PT_SUNSIZE", 0.27, 0, 3); p.lampSize = (float)num("F4RHI_PT_LAMPSIZE", 3, 0, 20);
    p.reuse = (UINT)num("F4RHI_PT_REUSE", 2, 0, 2); p.history = (UINT)num("F4RHI_PT_HISTORY", 8, 1, 60); p.neighbours = (UINT)num("F4RHI_PT_NEIGHBOURS", 3, 1, 8);
    p.denoise = num("F4RHI_PT_DENOISE", 1, 0, 1) != 0; p.filter = (UINT)num("F4RHI_PT_FILTER", 5, 1, 5); p.smooth = (UINT)num("F4RHI_PT_SMOOTH", 24, 1, 120); p.firefly = (float)num("F4RHI_PT_FIREFLY", 8, 1, 60); p.still = num("F4RHI_PT_STILL", 1, 0, 1) != 0;
    p.reflBounces = (UINT)num("F4RHI_PT_REFLECT_BOUNCES", 2, 1, 4); p.gloss = (float)num("F4RHI_PT_REFLECT_GLOSS", 0.3, 0.05, 0.9); p.view = (UINT)num("F4RHI_PT_VIEW", 0, 0, 4);
    const int on = num("F4RHI_PATHTRACE", 0, 0, 1) != 0 && !p.failed; p.neonAll = num("F4RHI_PT_NEON", 0, 0, 1) != 0; p.aim.store(num("F4RHI_PT_GLOWAIM", 1, 0, 1) != 0, std::memory_order_relaxed); p.materials.store(num("F4RHI_PT_MATERIALS", 1, 0, 1) != 0, std::memory_order_relaxed); p.reflect.store(num("F4RHI_PT_REFLECT", 1, 0, 1) != 0, std::memory_order_relaxed); p.on.store(on, std::memory_order_relaxed);
    if (on != p.told) { if (on || p.told > 0) Log("path tracing (F4RHI_PATHTRACE): %s", on ? "on" : "off"); p.told = on; }
}
