// The walk of the player's own shadow in first person (F4RHI_PLAYERSHADOW). Part of f4rhi.cpp, included after ReadPalette.
// In first person the game runs the behaviour of the arms alone (BSAnimationGraphManager::SetActiveGraph switches the body's off), so the hidden
// body that casts the shadow slides about in one stiff pose. Its legs and arms are set in motion here, by the way it covers over the ground, on the
// bone matrices the traced copy is skinned with. The game's own skeleton is only read. Bones: BSFlattenedBoneTree, count +0x140, table +0x148 of 0xa0
// bytes each: world transform +0x40, parent's number +0x80, name +0x90. A skeleton without the usual names stays as it is.
struct Gait {
    enum Role : unsigned char { kNone, kThigh, kCalf, kUpperArm, kForeArm }; enum { kMax = 512 };
    SRWLOCK lock = SRWLOCK_INIT; const char* root = nullptr; const char* tree = nullptr; const char* bones = nullptr; int count = 0, end[kMax] = {}; Role role[kMax] = {}; signed char side[kMax] = {}; short parent[kMax] = {}; bool known = false;
    float D[kMax][12]; UINT posed = ~0u;   // how each bone is moved in this frame of the game
    float at[3] = {}, speed = 0, phase = 0, weight = 0, go[2] = { 0, 1 }, face[2] = { 0, 1 }; double when = 0; bool armed = false, low = false, busy = false; float still = 0, breath = 0;   // still: how much he just stands there
};
static Gait g_gait;
static const char* GaitTree(const char* n, int depth)
{
    if (!n || depth < 0) return nullptr; const char* vt = *(const char* const*)n; const char* rtti = (*(const char* (*const*)(const void*))(vt + 0x10))(n); static const char* const want = (const char*)GetModuleHandleA(nullptr) + RVA(0x5c08f18); if (rtti == want) return n;
    if (!(*(void* (*const*)(const void*))(vt + 0x18))(n)) return nullptr; const char* const* kids = *(const char* const* const*)(n + 0x128); const int c = *(const unsigned short*)(n + 0x132); for (int i = 0; kids && i < c; ++i) if (const char* t = GaitTree(kids[i], depth - 1)) return t; return nullptr;
}
static void GaitLearn(Gait& G)   // which bones are the limbs
{
    G.known = false; G.count = *(const int*)(G.tree + 0x140); G.bones = *(const char* const*)(G.tree + 0x148); if (!G.bones || G.count < 8 || G.count > Gait::kMax) return; int thigh[2] = { -1, -1 }, calf[2] = { -1, -1 }, foot[2] = { -1, -1 }, upper[2] = { -1, -1 }, fore[2] = { -1, -1 }, hand[2] = { -1, -1 };
    for (int i = 0; i < G.count; ++i) {
        const char* b = G.bones + (size_t)i * 0xa0; G.parent[i] = *(const short*)(b + 0x80); G.role[i] = Gait::kNone; G.end[i] = -1; if (G.parent[i] >= i) return; char n[48]; if (!ReadName(b + 0x80, n, sizeof n)) continue;
        const int s = n[0] == 'L' ? 0 : n[0] == 'R' ? 1 : -1; if (s < 0) continue; const char* k = n + 1;
        if (!_stricmp(k, "Leg_Thigh")) thigh[s] = i; else if (!_stricmp(k, "Leg_Calf")) calf[s] = i; else if (!_stricmp(k, "Leg_Foot")) foot[s] = i; else if (!_stricmp(k, "Arm_UpperArm")) upper[s] = i; else if (!_stricmp(k, "Arm_ForeArm1")) fore[s] = i; else if (!_stricmp(k, "Arm_Hand")) hand[s] = i;
    }
    for (int s = 0; s < 2; ++s) {
        if (thigh[s] < 0 || calf[s] < 0 || foot[s] < 0) return; auto put = [&](int i, Gait::Role r, int to) { G.role[i] = r; G.end[i] = to; G.side[i] = s ? 1 : -1; }; put(thigh[s], Gait::kThigh, calf[s]); put(calf[s], Gait::kCalf, foot[s]);
        if (upper[s] >= 0 && fore[s] >= 0 && hand[s] >= 0) { put(upper[s], Gait::kUpperArm, fore[s]); put(fore[s], Gait::kForeArm, hand[s]); }
    }
    G.known = true;
}
// Once a frame, on the thread that reads the scene: how fast and which way he goes. body: his hidden third-person root, null when it is not hidden.
static void GaitStep(const char* body)
{
    Gait& G = g_gait; AcquireSRWLockExclusive(&G.lock);
    __try {
        if (!body) { G.root = G.tree = nullptr; G.known = false; G.weight = 0; }
        else {
            const char* const p = *reinterpret_cast<const char* const*>((const char*)GetModuleHandleA(nullptr) + RVA(0x5aa4388)); const char* tree = GaitTree(body, 3);
            if (tree != G.tree || body != G.root || (tree && (*(const int*)(tree + 0x140) != G.count || *(const char* const*)(tree + 0x148) != G.bones))) { G.root = body; G.tree = tree; G.known = false; if (tree) GaitLearn(G); static int said = 0; if (said++ < 6) Log("own shadow: %d bones, %s", tree ? G.count : 0, G.known ? "legs and arms known" : "no limbs of the usual names: it keeps the game's pose"); }
            if (p) {
                const float* q = (const float*)(p + 0xd0); const double t = NowMs(); const float dt = (float)((t - G.when) * 0.001), x = q[0] - G.at[0], y = q[1] - G.at[1], z = q[2] - G.at[2], way = sqrtf(x * x + y * y);
                if (dt > 0.0005f) {
                    G.when = t; memcpy(G.at, q, 12); const bool sane = dt < 0.25f && way < 1500 * dt + 4; const float v = sane ? way / dt : 0, k = 1 - expf(-dt / 0.09f); G.speed += (v - G.speed) * k; if (!sane) G.speed = 0;
                    if (sane && way > 0.01f) { G.go[0] += (x / way - G.go[0]) * k; G.go[1] += (y / way - G.go[1]) * k; } const float turn = *(const float*)(p + 0xc8); G.face[0] = sinf(turn); G.face[1] = cosf(turn);
                    const bool air = sane && fabsf(z) / dt > 260 && fabsf(z) > way * 0.9f; if (sane && !air) G.phase = fmodf(G.phase + way / (62 + 0.46f * G.speed) * 6.2831853f, 6.2831853f);
                    const float want = G.speed < 12 ? 0 : (std::min)(1.0f, (G.speed - 12) / 50); G.weight += (want - G.weight) * (1 - expf(-dt / 0.12f)); G.armed = (*(const unsigned*)(p + 0x134) >> 1 & 7) != 0; G.low = (*(const unsigned*)(p + 0x130) & 0x200) != 0; G.busy = (*(const unsigned*)(p + 0x134) >> 18 & 3) != 0;   // (in a chair or at a bench: the game's pose)
                    const float calm = G.armed || G.low || G.busy || fabsf(z) / dt > 60 ? 0.0f : 1.0f; G.still += (calm - G.still) * (1 - expf(-dt / 0.18f)); if (G.busy) G.weight *= 0.8f; G.breath = fmodf(G.breath + dt * 1.65f, 6.2831853f);
                }
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { G.known = false; G.tree = nullptr; }
    ReleaseSRWLockExclusive(&G.lock);
}
static void GaitTimes(const float* a, const float* b, float* o) { float r[12]; for (int i = 0; i < 3; ++i) for (int j = 0; j < 4; ++j) r[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + (j == 3 ? a[i * 4 + 3] : 0); memcpy(o, r, sizeof r); }
static void GaitPose(Gait& G)   // the lock is held: every bone's own movement, from where the bones are now
{
    const float w = G.weight, run = (std::min)(1.0f, (std::max)(0.0f, (G.speed - 130) / 260)), rad = 0.0174533f; float f[2] = { G.go[0], G.go[1] }; { const float n = sqrtf(f[0] * f[0] + f[1] * f[1]); if (n > 0.05f) { f[0] /= n; f[1] /= n; } else memcpy(f, G.face, sizeof f); }
    const float swing = (24 + 16 * run) * rad * (G.low ? 0.7f : 1), kneeUp = (50 + 42 * run) * rad, right[2] = { G.face[1], -G.face[0] }; auto unit = [](float* v) { const float n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (n > 1e-5f) for (int i = 0; i < 3; ++i) v[i] /= n; };
    float upperDir[2][3] = {}, thighDir[2][3] = {}; const float drop = -w * 55 * (1 - cosf(swing * 0.62f)) * (0.5f + 0.5f * cosf(2 * G.phase));
    for (int i = 0; i < G.count; ++i) {
        float* D = G.D[i]; const int up = G.parent[i]; if (up >= 0) memcpy(D, G.D[up], 48); else { memset(D, 0, 48); D[0] = D[5] = D[10] = 1; D[11] = drop; } const Gait::Role r = G.role[i]; if (r == Gait::kNone || (r >= Gait::kUpperArm && G.armed)) continue;
        const float* a = (const float*)(G.bones + (size_t)i * 0xa0 + 0x40) + 12; const float* b = (const float*)(G.bones + (size_t)G.end[i] * 0xa0 + 0x40) + 12; float P[3], cur[3]; for (int k = 0; k < 3; ++k) { P[k] = D[k * 4] * a[0] + D[k * 4 + 1] * a[1] + D[k * 4 + 2] * a[2] + D[k * 4 + 3]; cur[k] = D[k * 4] * (b[0] - a[0]) + D[k * 4 + 1] * (b[1] - a[1]) + D[k * 4 + 2] * (b[2] - a[2]); } unit(cur);
        const int s = G.side[i] > 0; const float ph = G.phase + (s ? 3.14159265f : 0), c = cosf(ph), rise = (std::max)(0.0f, -sinf(ph)), out = (float)G.side[i]; float to[3];
        auto bend = [&](const float* from, float angle, float forward) { float n[3] = { G.face[0] * forward, G.face[1] * forward, 0 }; const float d = n[0] * from[0] + n[1] * from[1]; for (int k = 0; k < 3; ++k) n[k] -= from[k] * d; unit(n); for (int k = 0; k < 3; ++k) to[k] = from[k] * cosf(angle) + n[k] * sinf(angle); };
        if (r == Gait::kThigh) { const float t = swing * c + (5 + 5 * run) * rad; to[0] = f[0] * sinf(t) + right[0] * out * 0.05f; to[1] = f[1] * sinf(t) + right[1] * out * 0.05f; to[2] = -cosf(t); if (G.low) for (int k = 0; k < 3; ++k) to[k] = cur[k] + (k < 2 ? f[k] * sinf(swing * c) : 0); unit(to); memcpy(thighDir[s], to, 12); }
        else if (r == Gait::kCalf) { if (G.low) bend(cur, 0.5f * kneeUp * rise, -1); else bend(thighDir[s], (7 + 8 * run) * rad + kneeUp * rise * sqrtf(rise), -1); }
        else if (r == Gait::kUpperArm) { const float t = -swing * (0.7f + 0.35f * run) * c - 6 * run * rad; to[0] = G.face[0] * sinf(t) + right[0] * out * 0.16f; to[1] = G.face[1] * sinf(t) + right[1] * out * 0.16f; to[2] = -cosf(t); unit(to); memcpy(upperDir[s], to, 12); }
        else bend(upperDir[s], (16 + 66 * run) * rad, 1);
        float rest[3]; memcpy(rest, cur, 12); if (G.still > 0) {   // standing: the arms hang, the weight is on both legs, and he breathes. (The game leaves him as stiff as the moment it stopped)
            const float sway = sinf(G.breath), a = r == Gait::kThigh ? (s ? 1.5f : -2.5f) * rad : r == Gait::kCalf ? (s ? -3.0f : -5.5f) * rad : r == Gait::kUpperArm ? (-3 + 0.8f * sway) * rad : (13 + 1.2f * sway + 3 * s) * rad, o = r == Gait::kThigh ? 0.075f : r == Gait::kCalf ? 0.05f : r == Gait::kUpperArm ? 0.12f + 0.012f * sway : 0.03f;
            float t[3] = { G.face[0] * sinf(a) + right[0] * out * o, G.face[1] * sinf(a) + right[1] * out * o, -cosf(a) }; unit(t); for (int k = 0; k < 3; ++k) rest[k] += (t[k] - cur[k]) * G.still; unit(rest); }
        for (int k = 0; k < 3; ++k) to[k] = rest[k] + (to[k] - rest[k]) * w; unit(to);
        const float v[3] = { cur[1] * to[2] - cur[2] * to[1], cur[2] * to[0] - cur[0] * to[2], cur[0] * to[1] - cur[1] * to[0] }, co = cur[0] * to[0] + cur[1] * to[1] + cur[2] * to[2]; if (co < -0.98f) continue; const float h = 1 / (1 + co);   // the shortest turn from where the limb points to where it should
        float R[12] = { co + v[0] * v[0] * h, v[0] * v[1] * h - v[2], v[0] * v[2] * h + v[1], 0, v[0] * v[1] * h + v[2], co + v[1] * v[1] * h, v[1] * v[2] * h - v[0], 0, v[0] * v[2] * h - v[1], v[1] * v[2] * h + v[0], co + v[2] * v[2] * h, 0 };
        for (int k = 0; k < 3; ++k) R[k * 4 + 3] = P[k] - (R[k * 4] * P[0] + R[k * 4 + 1] * P[1] + R[k * 4 + 2] * P[2]); GaitTimes(R, D, D);
    }
}
// The bone a node is, or hangs on (hands, the Pip-Boy and weapons have nodes of their own under the table's). -1: none of his.
static int GaitBone(const Gait& G, const char* n) { for (int up = 0; n && n != G.root && up < 12; ++up, n = *(const char* const*)(n + 0x28)) for (int i = 0; i < G.count; ++i) if (*(const char* const*)(G.bones + (size_t)i * 0xa0 + 0x88) == n) return i; return -1; }
static bool GaitHis(const Gait& G, const char* n) { for (int up = 0; n && up < 24; ++up, n = *(const char* const*)(n + 0x28)) if (n == G.root) return true; return false; }
static bool GaitReady(Gait& G) { if (!G.known || *(const char* const*)(G.tree + 0x148) != G.bones) return false; const UINT now = GameFrame(); if (G.posed != now) { G.posed = now; GaitPose(G); } return true; }
// After ReadPalette: M, the skin's matrices, takes the walk on if the shape is a part of him.
static void GaitApply(const char* geo, float* M, int n)
{
    Gait& G = g_gait; if (!G.known || (G.weight < 0.01f && G.still < 0.01f)) return; AcquireSRWLockExclusive(&G.lock);
    __try {
        if (GaitHis(G, geo) && GaitReady(G)) {
            const char* skin = *(const char* const*)(geo + 0x140); const float* const* world = *(const float* const* const*)(skin + 0x28); const char* const end = G.bones + (size_t)G.count * 0xa0;
            for (int b = 0; b < n; ++b) { const char* W = (const char*)world[b]; if (!W) continue; const int at = W >= G.bones && W < end ? (int)((W - G.bones) / 0xa0) : GaitBone(G, W - 0x70); if (at >= 0) GaitTimes(G.D[at], M + (size_t)b * 12, M + (size_t)b * 12); }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { G.known = false; }
    ReleaseSRWLockExclusive(&G.lock);
}
// The same for a stiff part of him (the Pip-Boy, a weapon). T: its place in the ray scene, `from` off the world's.
static void GaitRigid(const void* geo, float (&T)[3][4], const float* from)
{
    Gait& G = g_gait; if (!G.known || (G.weight < 0.01f && G.still < 0.01f)) return; AcquireSRWLockExclusive(&G.lock);
    __try { if (GaitReady(G)) { const int at = GaitBone(G, *(const char* const*)((const char*)geo + 0x28)); if (at >= 0) { for (int r = 0; r < 3; ++r) T[r][3] += from ? from[r] : 0; GaitTimes(G.D[at], &T[0][0], &T[0][0]); for (int r = 0; r < 3; ++r) T[r][3] -= from ? from[r] : 0; } } }
    __except (EXCEPTION_EXECUTE_HANDLER) { G.known = false; }
    ReleaseSRWLockExclusive(&G.lock);
}

// F4RHI_LOWSUN=DEGREES (live; 0 the game's own): how low the light of the sun and the moon may stand. The game's Sun::Update lifts it to at least fSunShadowMinAngle (30), which it needs for its
// shadow maps, so no shadow is longer than twice the height of what casts it. The setting is written only while it holds the game's 30 or our own number: another mod's value stays.
static void LowSunStep()
{
    static UINT64 readAt = 0; static float ask = 0, ours = 0; static bool stranger = false; const UINT64 now = g_presentIndex + 1; if (readAt && now - readAt < 30) return; readAt = now;
    char e[16]; const float v = f4opt::Env("F4RHI_LOWSUN", e, sizeof e) ? (float)atof(e) : 0, want = v >= 2 && v < 30 ? v : 0; float* const at = (float*)((char*)GetModuleHandleA(nullptr) + RVA(0x3719258));
    __try {
        if (*at != 30.0f && *at != ours) { if (!stranger) { stranger = true; Log("low sun: another mod has set fSunShadowMinAngle to %.1f, left alone", *at); } return; }
        const float put = want > 0 ? want : 30.0f; if (*at != put) *at = put; ours = put; if (want != ask) { ask = want; Log("low sun: the light may sink to %.0f degrees", put); }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
