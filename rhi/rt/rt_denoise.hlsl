// The denoiser for both the sun shadows and the indirect light (check R6): accumulation over frames along the game's
// motion vectors, then an edge-stopping atrous filter steered by each pixel's variance (the SVGF scheme, cut down:
// the history keeps the unfiltered accumulation, so filter blur never feeds back into it).
// Works at full resolution (shadows) or half (indirect): p_a is the ratio between the game's pixels and this pass's.
//
// temporal: t_a this frame's noisy signal, t_b last frame's accumulation (rgb, a = frames accumulated), t_c last
//   frame's moments (mean and mean square of luma), t_geo / t_geoPrev this and last frame's geometry at this pass's
//   resolution, t_motion the game's motion vectors (full resolution).
//   u_0 new accumulation, u_1 new moments, u_2 the atrous filter's first input (rgb, a = variance of the accumulated value).
//   p_b most frames to accumulate; p_c (float) how many standard deviations of this frame's 5x5 neighbourhood the
//   history may differ from its mean before it is clamped (0: no clamp) - this is what stops ghosting when the light
//   changes without the surface moving (a character's shadow leaving a wall). With p_d bit 1 (indirect light) p_c
//   counts standard errors of the neighbourhood's mean instead, against the history's own mean there (see below).
//   With p_d bit 4 (16) the signal is t_a's alpha (the local lights' specular share, rt_lights.hlsl). (Bit 2 is the à-trous step's "skip flat"; bit 3 is read by Passes::Dispatch alone.)
// atrous: t_a input (rgb, a = variance), u_0 output likewise. p_b step in pixels (1, 2, 4, ...), p_c (float) how many
//   standard deviations of luma difference a neighbour may have. A negative variance (p_d bit 7): the pixel is scatter; the sign is passed on.
// temporal, p_d bit 6 (64, indirect light): t_a comes from spots_take and its alpha is the sample's brightness as traced; t_d the blocks of "change", if somebody keeps them.
// temporal, p_d bit 7 (128, indirect light and lamps): small scattered things are told apart and u_2's alpha is negative there.
//
// Scatter: grass, twigs, wires, rubble, railings far away. Next to no neighbour faces the way the pixel does, and with the
// projection's jitter another blade is seen there each frame: every test below for "the same surface" fails, nothing is
// averaged over space or time, and the one ray a pixel stands there raw, black to white, new every frame. The light that
// falls on such a tangle is much the same all over it, so there the tests ask for a like distance alone.
#include "rt_common.hlsli"

#define CHANGE 8          // pixels across a block of "change"
#define CHANGE_NEW 0.25   // the share of the newest frame in it

uint2 PassSize() { return (uint2(g_size) + p_a - 1) / p_a; }
// scene-space position of this pass's pixel q, given its distance from the camera
float3 PosAt(int2 q, float dist) { return g_cameraPos + ViewDir(float2(q * p_a) + 0.5) * dist; }
float3 Signal(int2 q) { float4 v = t_a.Load(int3(q, 0)); return (p_d & 16) ? v.aaa : v.rgb; }

// The group's 8 x 8 pixels and two around them, read once for all 64 (each pixel looks at 5 x 5): rgb the signal, a = 1 on
// a surface, 0 on the sky and outside the picture. (The lamps' shares with p_d bit 5: a = the unshadowed lamp light there, t_d.
// Where no lamp reaches, the share says 1 and multiplies nothing; it must not tell a dark neighbour that it is lit.)
#define TW 12
groupshared float4 gs_tap[TW * TW]; groupshared float4 gs_geo[TW * TW]; groupshared float gs_sq[TW * TW];
// The mean square of a ray's brightness at a pixel, after spots_take has handed the surplus e of the bright ones round (after: with what it got, lum: as traced):
// the 25 that share it are told of e * e / 25 each. They all got the same, so by their own spread they look like a light that has come on, and that is what the
// history took them for: a faint square of 5 x 5, a dot in a dark room.
float Square(float after, float lum) { const float moved = after - lum, e = moved > 0 ? moved * 25 : moved * (-25.0 / 24), low = min(after, lum); return low * low + e * e / 25; }
[numthreads(8, 8, 1)]
void temporal(uint3 id : SV_DispatchThreadID, uint3 inGroup : SV_GroupThreadID, uint me : SV_GroupIndex)
{
    { int2 from = int2(id.xy - inGroup.xy) - 2, all = PassSize();
      for (uint i = me; i < TW * TW; i += 64) { int2 q = from + int2(i % TW, i / TW); float4 gg = !any(q < 0) && !any(q >= all) ? t_geo.Load(int3(q, 0)) : 0; bool on = gg.w > 0; gs_geo[i] = gg; gs_tap[i] = on ? float4(Signal(q), (p_d & 40) == 40 ? Luma(t_d.Load(int3(q * p_a, 0)).rgb) + 1e-6 : 1) : 0; gs_sq[i] = on && (p_d & 64) ? Square(Luma(gs_tap[i].rgb), t_a.Load(int3(q, 0)).a) : 0; } }
    GroupMemoryBarrierWithGroupSync();
    int2 px = id.xy; int2 size = PassSize(); if (px.x >= size.x || px.y >= size.y) return;
    float4 geo = t_geo.Load(int3(px, 0)); float3 raw = Signal(px);
    if (geo.w <= 0) { u_0[px] = float4(raw, 0); u_1[px] = 0; u_2[px] = float4(raw, 0); return; }

    // p_d bit 8, the lamps' shares where no lamp reaches, here or two pixels around: 1, and it multiplies nothing. Nothing to average; a lamp that is
    // switched on starts from its own rays.
    if (p_d & 256) {
        bool lit = false;
        for (int k = 0; k < 25 && !lit; ++k) { const float4 c = gs_tap[(inGroup.y + k / 5) * TW + inGroup.x + k % 5]; lit = c.a > 0 && (c.a > 2e-6 || any(abs(c.rgb - 1) > 0.002)); }
        if (!lit) { u_0[px] = 1; u_1[px] = float4(1, 1, 0, 0); u_2[px] = float4(1, 1, 1, 0); return; }
    }

    // this frame's neighbourhood: mean and spread, of the colour (for the clamp) and of the luma (variance while the history is short)
    float3 m1 = 0, m2 = 0; float n = 0, alike = 0, sq = 0;   // alike: at the pixel's distance and facing the same way (the pixel itself counts)
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {
        const uint at = (inGroup.y + 2 + y) * TW + inGroup.x + 2 + x; float4 c = gs_tap[at]; if (c.a <= 0) continue;
        const float4 gq = gs_geo[at]; if (abs(gq.w - geo.w) < 0.06 * geo.w && dot(gq.xyz, geo.xyz) > 0.85) alike += 1;
        m1 += c.rgb; m2 += c.rgb * c.rgb; sq += gs_sq[at]; n += 1;
    }
    const bool scatter = (p_d & 128) && alike < 0.5 * n;   // (beside a straight edge it is 15 of 25)
    // p_d bits 3 and 5 together (the lamps' shares): in deep shadow one ray in dozens reaches a lamp and says "all of its light",
    // up to four times over. Where the 24 around it agree on next to nothing it is held near what they say; in a penumbra
    // they differ among themselves and it passes. What is lost is a share of a few hundredths.
    if ((p_d & 40) == 40 && n > 8) {
        float3 mo = 0, so = 0; float wo = 0;
        for (int oy = -2; oy <= 2; ++oy) for (int ox = -2; ox <= 2; ++ox) {
            if (!ox && !oy) continue;
            float4 c = gs_tap[(inGroup.y + 2 + oy) * TW + inGroup.x + 2 + ox]; if (c.a <= 0) continue;
            mo += c.rgb * c.a; so += c.rgb * c.rgb * c.a; wo += c.a;
        }
        mo /= wo; so = sqrt(max(0, so / wo - mo * mo)); float3 held = min(raw, mo + 2 * so + 0.1);
        m1 += held - raw; m2 += held * held - raw * raw; raw = held;
    }
    m1 /= n; m2 /= n; float3 sd = sqrt(max(0, m2 - m1 * m1));
    if (p_d & 64) { const float l1 = Luma(m1); sd = max(sd, sqrt(max(0, sq / n - l1 * l1)) * m1 / max(l1, 1e-4)); }

    // where this surface was last frame
    // The motion vector is the surface point's previous position minus its present one, both without the projection's
    // jitter. The history is fetched at pixel + motion: with nothing moving that is the same pixel, so a still picture
    // accumulates pixel by pixel and is never resampled (the jitter's sub-pixel wobble averages out in the history).
    // RT_FLAG_JITTER_EXACT fetches where the point was actually drawn last frame instead (one bilinear fetch more a
    // frame for a still picture: softer). Where the point truly was, jitter taken out, is what the moving-surface
    // test below needs.
    int2 fpx = px * p_a;
    float2 prevUv = (fpx + 0.5) * g_invSize + t_motion.Load(int3(fpx, 0));
    float2 prevUvTrue = prevUv - g_jitter * g_invSize;
    float2 pp = (prevUv * g_size - 0.5) / p_a;
    if (g_flags & RT_FLAG_JITTER_EXACT) pp += (g_prevJitter - g_jitter) / p_a;
    int2 ip = int2(floor(pp)); float2 f = pp - ip;
    float3 view = ViewDir(fpx + 0.5), pos = g_cameraPos + view * geo.w;
    float expect = length(pos - g_prevCameraPos);
    float tol = expect * (0.01 + 2.0 * p_a * g_invSize.y / max(abs(dot(geo.xyz, view)), 0.02));   // looser on surfaces seen edge-on, whose depth changes fast across a pixel
    // A surface that moves by itself (a character, a door): where a still surface at this point would have been last
    // frame differs from where the game's motion vector says this one was. The distance test above assumes it stood
    // still, and would throw its history away every frame it moves toward or away from the camera faster than the
    // tolerance; for such pixels the test only asks for last frame's surface there to be at a like distance (10 %),
    // which still rejects the background a moving thing uncovers.
    if (!(g_flags & RT_FLAG_STATIC_HISTORY)) {
        float4 sc = mul(g_worldToPrevClip, float4(pos, 1));
        if (sc.w > 0) { float2 still = float2(sc.x / sc.w * 0.5 + 0.5, 0.5 - sc.y / sc.w * 0.5);
                        if (length((prevUvTrue - still) * g_size) > 0.75) tol = max(tol, 0.1 * expect); }
    }
    if (scatter) tol = max(tol, 0.2 * expect);
    const float facing = scatter ? -2 : 0.85;   // (scatter: any way will do)
    float4 hist = 0; float2 mom = 0; float w = 0;
    for (int j = 0; j < 4 && !(p_d & 1); ++j) {   // p_d bit 0: there is no last frame (first frame, or after a cut)
        int2 o = int2(j & 1, j >> 1), q = ip + o; if (any(q < 0) || any(q >= size)) continue;
        float4 gp = t_geoPrev.Load(int3(q, 0));
        if (gp.w <= 0 || abs(gp.w - expect) > tol || dot(gp.xyz, geo.xyz) < facing) continue;
        float wj = (o.x ? f.x : 1 - f.x) * (o.y ? f.y : 1 - f.y);
        hist += t_b.Load(int3(q, 0)) * wj; mom += t_c.Load(int3(q, 0)).xy * wj; w += wj;
    }
    // No tap passed: with a jittered projection the pixel on a silhouette (and every pixel of foliage) shows one surface
    // this frame and another the next, so the surface seen now was drawn a pixel away last frame, not here. Its history
    // is looked for in the 3x3 pixels around the reprojected position before it is given up; without this such pixels
    // start again from one sample every time the jitter flips them and never settle.
    bool rescued = false;
    if (w <= 0.01 && !(p_d & 1) && !(g_flags & RT_FLAG_NO_RESCUE)) {
        rescued = true;
        hist = 0; mom = 0; w = 0; int2 c0 = int2(floor(pp + 0.5));
        for (int ry = -1; ry <= 1; ++ry) for (int rx = -1; rx <= 1; ++rx) {
            int2 q = c0 + int2(rx, ry); if (any(q < 0) || any(q >= size)) continue;
            float4 gp = t_geoPrev.Load(int3(q, 0));
            if (gp.w <= 0 || abs(gp.w - expect) > tol || dot(gp.xyz, geo.xyz) < facing) continue;
            float2 dq = float2(q) - pp; float wj = 1 / (0.25 + dot(dq, dq));
            hist += t_b.Load(int3(q, 0)) * wj; mom += t_c.Load(int3(q, 0)).xy * wj; w += wj;
        }
    }
    float len = 0; const float lum = (p_d & 64) ? t_a.Load(int3(px, 0)).a : Luma(raw); float2 seen = 0;   // seen: what this frame's ray brought more than the history has, and what that has
    float3 color = raw; float2 moments = float2(lum, lum * lum);
    if (w <= 0.01 && (p_d & 32)) {
        // p_d bit 5: a pixel without history does not start from its one ray (a lucky one is a bright dot, which the filter
        // spreads and the history keeps) but from the mean of the rays around it as far away as it is, and counts as several frames. Those that face
        // another way count less, not nothing: a blade of grass or a splinter has next to no neighbour of its own.
        float3 s1 = 0, topC = 0; float s2 = 0, sn = 0, sw = 0, top = 0, second = 0;
        for (int sy = -2; sy <= 2; ++sy) for (int sx = -2; sx <= 2; ++sx) {
            float4 tap = gs_tap[(inGroup.y + 2 + sy) * TW + inGroup.x + 2 + sx]; if (tap.a <= 0) continue;
            float4 gs = t_geo.Load(int3(px + int2(sx, sy), 0)); if (abs(gs.w - geo.w) > max(tol, 0.03 * geo.w + 2)) continue;
            if (p_d & 8) tap.rgb = saturate(tap.rgb);
            float ls = Luma(tap.rgb), kn = dot(gs.xyz, geo.xyz) < 0.7 ? 0.3 : 1; sn += kn; kn *= tap.a; s1 += tap.rgb * kn; s2 += ls * ls * kn; sw += kn;
            if (ls * kn > top) { second = top; top = ls * kn; topC = tap.rgb * kn; } else second = max(second, ls * kn);
        }
        if (top > 2 * second) s1 -= topC * (1 - 2 * second / top);   // (one lucky ray among them does not speak for all)
        if (sn > 1) { color = max(s1, 0) / sw; moments = float2(Luma(color), s2 / sw); len = min(sn * 0.5, 6) - 1; len = max(len, 0); }
    }
    if (w > 0.01) {
        hist /= w; mom /= w; len = hist.a; seen = float2(lum - Luma(hist.rgb), Luma(hist.rgb));
        // (history found a pixel away while the picture moves is a neighbour's, uncovered ground more often than not: it counts for a few frames, enough to start from, not for a settled one)
        if (rescued && length((prevUv - (fpx + 0.5) * g_invSize) * g_size) > 0.25) len = min(len, 6);
        float k = asfloat(p_c);
        if (k > 0 && (p_d & 2)) {
            // p_d bit 1 (indirect light): one ray a pixel is far too noisy for the clamp below (the spread of single
            // samples is several times the signal), so a lamp switched off would linger for the whole history. Compared
            // instead: the mean of this frame's 5x5 samples against the mean of the HISTORY over the same 5x5 (detail
            // inside the block cancels). Where they differ by more than k standard errors of the first, the light has
            // changed: the history is moved by the excess and counts for less.
            float3 hm = 0; float2 hv = 0; float hn = 0; int2 c0 = int2(floor(pp + 0.5));
            for (int y2 = -2; y2 <= 2; ++y2) for (int x2 = -2; x2 <= 2; ++x2) {
                int2 q = c0 + int2(x2, y2); if (any(q < 0) || any(q >= size)) continue;
                if (t_geoPrev.Load(int3(q, 0)).w <= 0) continue;
                hm += t_b.Load(int3(q, 0)).rgb; hv += t_c.Load(int3(q, 0)).xy; hn += 1;
            }
            if (hn > 12 && n > 12) {
                hm /= hn; hv /= hn;
                float3 delta = m1 - hm, slack = 0.03 * (m1 + hm) + 0.002, band = k * sd / sqrt(n) + slack;
                float3 excess = sign(delta) * max(abs(delta) - band, 0);
                // 25 rays that all miss the few bright spots have no spread and look like a light that went out, and nothing ever makes up for what is taken away
                // then: until 29 Dec 2026 that cost a seventh of the bounced light on open ground and half of it under trees. So a change has to be seen by more
                // of them: by the 24 x 24 pixels around (t_d, "change" below), whose light went the same way over the last few frames by more than three standard
                // errors, or right here by more than the spread the history has known.
                float3 s = 0; const int2 b0 = px / CHANGE, last = (size + CHANGE - 1) / CHANGE - 1;
                for (int j2 = 0; j2 < 9; ++j2) { const int2 q = b0 + int2(j2 % 3, j2 / 3) - 1; if (all(q >= 0) && all(q <= last)) s += t_d.Load(int3(q, 0)).xyz; }
                if (s.y > 0) {   // (nothing there yet, or nobody keeps it: every excess counts)
                    const float3 spread = max(sd, sqrt(max(0, hv.y - hv.x * hv.x)) * hm / max(Luma(hm), 1e-4));
                    if (!any(abs(delta) > k * spread / sqrt(n) + slack))
                        excess = abs(s.x) > 3 * sqrt(s.z * (CHANGE_NEW / (2 - CHANGE_NEW)) / (CHANGE * CHANGE)) + 0.04 * s.y ? (s.x < 0 ? min(excess, 0) : max(excess, 0)) : 0;
                }
                if (any(excess != 0)) { float3 z3 = abs(delta) / band; float z = max(z3.x, max(z3.y, z3.z)); len = min(len, max(2, len / (z * z))); hist.rgb = max(hist.rgb + excess, 0); mom = float2(Luma(hist.rgb), Luma(hist.rgb) * Luma(hist.rgb) + max(0, mom.y - mom.x * mom.x)); }
            }
        } else if (k > 0) { float3 slack = k * sd + 0.05 * (m1 + 0.2);   // (the slack: 25 one-ray samples at the faint end of a penumbra can all read "lit")
                     float3 lo = m1 - slack, hi = m1 + slack; float3 c = clamp(hist.rgb, lo, hi);
                     if (any(c != hist.rgb)) len = min(len, 3); hist.rgb = c; }   // the light changed here: start trusting new frames again
        float a = 1 / (len + 1);
        color = lerp(hist.rgb, raw, a); moments = lerp(mom, moments, a);
    }
    len = min(len + 1, float(p_b));
    float var = max(0, moments.y - moments.x * moments.x);
    if (len < 4) var = max(var, Luma(sd * sd));
    u_0[px] = float4(color, len); u_1[px] = float4(moments, seen);
    u_2[px] = float4(color, scatter ? -max(var / len, 1e-6) : var / len);
}

// White spots. One ray in a hundred of the indirect light finds something very bright, and that sample is a white spot for as long as the history is short.
// What a sample has above so many times the mean of its neighbours on the same surface (p_b, in quarters) is taken off it and shared out in equal parts over
// them and itself. The light stays: each pixel gets from a neighbour exactly what that one gives away. Cutting it off would darken the picture.
// The idea is StarMrGamer's (pull request 13).
// spots_give: t_a the rays' light. u_0 (32 bits a channel) what the pixel gives to each receiver, a: who they are, a bit for each of the 24 places around it.
// spots_take: t_a the same, t_b spots_give's. u_0 the light after the exchange, a: the sample's brightness before it (what the filter calls noise is that one's).
float2 Spot(int i) { return float2(i % 5, i / 5) - 2; }   // 0 .. 24, 12 the pixel itself
[numthreads(8, 8, 1)]
void spots_give(uint3 id : SV_DispatchThreadID)
{
    const int2 px = id.xy, size = PassSize(); if (any(px >= size)) return;
    u_0[px] = 0; const float4 geo = t_geo.Load(int3(px, 0)); const float3 raw = t_a.Load(int3(px, 0)).rgb; const float lum = Luma(raw); if (geo.w <= 0 || lum <= 1e-4) return;
    const float slope = max(abs(dot(geo.xyz, ViewDir(float2(px * p_a) + 0.5))), 0.05), tol = geo.w * (0.01 + 6.0 * p_a * g_invSize.y / slope);
    float sum = 0, cnt = 0, sumAll = 0, cntAll = 0; uint to = 0, toAll = 0, bit = 1;
    for (int i = 0; i < 25; ++i) {
        if (i == 12) continue;
        const int2 q = px + int2(Spot(i)); const float4 gq = all(q >= 0) && all(q < size) ? t_geo.Load(int3(q, 0)) : 0;
        if (gq.w > 0) {
            const float l = Luma(t_a.Load(int3(q, 0)).rgb); toAll |= bit; sumAll += l; cntAll += 1;
            if (dot(gq.xyz, geo.xyz) >= 0.8 && abs(gq.w - geo.w) <= tol) { to |= bit; sum += l; cnt += 1; }
        }
        bit <<= 1;
    }
    if (cnt < 6) { to = toAll; sum = sumAll; cnt = cntAll; }   // (a blade of grass, a twig: hardly any neighbours of its own, so whatever is around it)
    const float limit = p_b * 0.25 * sum / max(cnt, 1) + 1e-4; if (cnt < 3 || lum <= limit) return;
    u_0[px] = float4(raw * ((1 - limit / lum) / (cnt + 1)), float(to));   // (24 bits: a float holds them all)
}
[numthreads(8, 8, 1)]
void spots_take(uint3 id : SV_DispatchThreadID)
{
    const int2 px = id.xy, size = PassSize(); if (any(px >= size)) return;
    const float3 raw = t_a.Load(int3(px, 0)).rgb; const float4 own = t_b.Load(int3(px, 0)); float3 sum = raw - own.rgb * countbits(uint(own.a)); uint bit = 1u << 23;
    for (int i = 0; i < 25; ++i) {   // (the neighbour at place i sees this pixel at place 24 - i)
        if (i == 12) continue;
        const int2 q = px + int2(Spot(i)); const float4 g = all(q >= 0) && all(q < size) ? t_b.Load(int3(q, 0)) : 0;
        if (uint(g.a) & bit) sum += g.rgb;
        bit >>= 1;
    }
    u_0[px] = float4(max(sum, 0), Luma(raw));
}

// Has the bounced light changed? Over blocks of CHANGE pixels, a running mean of what the new rays bring more than the history has (x), of what that has (y)
// and of the variance of single rays (z). t_a: this frame's moments (z, w: "seen" above), t_b: last frame's blocks. p_d bit 0: there are none.
[numthreads(8, 8, 1)]
void change(uint3 id : SV_DispatchThreadID)
{
    const int2 size = PassSize(), at = int2(id.xy) * CHANGE; if (any(at >= size)) return;
    float3 s = 0;
    for (int y = 0; y < CHANGE; ++y) for (int x = 0; x < CHANGE; ++x) {
        const int2 q = at + int2(x, y); if (any(q >= size) || t_geo.Load(int3(q, 0)).w <= 0) continue;
        const float4 m = t_a.Load(int3(q, 0)); if (m.w > 0) s += float3(m.z, m.w, max(0, m.y - m.x * m.x));
    }
    s /= CHANGE * CHANGE; u_0[id.xy] = float4((p_d & 1) ? s : lerp(t_b.Load(int3(id.xy, 0)).xyz, s, CHANGE_NEW), 0);
}

static const float kTap[3] = { 3.0 / 8, 1.0 / 4, 1.0 / 16 };   // the B3 spline's 5 taps
[numthreads(8, 8, 1)]
void atrous(uint3 id : SV_DispatchThreadID)
{
    int2 px = id.xy; int2 size = PassSize(); if (px.x >= size.x || px.y >= size.y) return;
    float4 c = t_a.Load(int3(px, 0)); float4 geo = t_geo.Load(int3(px, 0));
    if (geo.w <= 0) { u_0[px] = c; return; }
    const bool scatter = c.a < 0; c.a = abs(c.a);
    // the variance itself is noisy: a 3x3 Gaussian of it steers the luma weight
    float var = 0, vw = 0;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        int2 q = px + int2(x, y); if (any(q < 0) || any(q >= size)) continue;
        float k = (x ? 1 : 2) * (y ? 1 : 2); var += abs(t_a.Load(int3(q, 0)).a) * k; vw += k;
    }
    // p_d bit 2: where nothing around is uncertain (fully lit, fully dark: most of a shadow picture) the luma weight
    // below lets no differing neighbour in anyway; the pixel is passed through and the 24 taps are saved.
    if ((p_d & 4) && var <= 0) { u_0[px] = c; return; }
    float lumScale = 1 / (asfloat(p_c) * sqrt(max(var / vw, 0)) + 1e-3);
    // the direction through a pixel is linear in the pixel before it is normalised (the far plane is a plane): three
    // unprojections here instead of one a tap
    float3 ray0 = Unproject(NdcOf(0.5), 1) - g_cameraPos, rayX = (Unproject(NdcOf(float2(1.5, 0.5)), 1) - g_cameraPos - ray0) * p_a, rayY = (Unproject(NdcOf(float2(0.5, 1.5)), 1) - g_cameraPos - ray0) * p_a;
    float3 pos = normalize(ray0 + rayX * px.x + rayY * px.y) * geo.w; float lum = Luma(c.rgb);   // (relative to the camera)
    float3 sum = c.rgb * (kTap[0] * kTap[0]); float varSum = c.a * (kTap[0] * kTap[0]) * (kTap[0] * kTap[0]), wSum = kTap[0] * kTap[0];
    // p_d bit 1: 3 x 3 taps instead of 5 x 5, for the rounds after the first: each starts from what the round before has averaged. Scatter (grass, twigs) keeps
    // all of them: few of its neighbours count.
    const int R = (p_d & 2) && !scatter ? 1 : 2;
    for (int dy = -R; dy <= R; ++dy) for (int dx = -R; dx <= R; ++dx) {
        if (!dx && !dy) continue;
        int2 q = px + int2(dx, dy) * (int)p_b; if (any(q < 0) || any(q >= size)) continue;
        float4 gq = t_geo.Load(int3(q, 0)); if (gq.w <= 0) continue;
        float4 cq = t_a.Load(int3(q, 0)); const bool tangle = cq.a < 0; cq.a = abs(cq.a);
        float3 off = normalize(ray0 + rayX * q.x + rayY * q.y) * gq.w - pos;
        // same plane: the neighbour lies in the surface's plane (to within a slope, since the normals may be bump-mapped ones)
        float nn = saturate(dot(geo.xyz, gq.xyz)); nn *= nn; nn *= nn; nn *= nn; nn *= nn; nn *= nn;   // to the 32nd power
        float w = kTap[abs(dx)] * kTap[abs(dy)], apart = abs(Luma(cq.rgb) - lum) * lumScale;
        // scatter: like distance; other scatter in full, a plain surface behind or below it a little unless it faces the same way. The first two rounds
        // average whatever they find (the spread of single rays says nothing yet), the wider ones keep to the like in brightness.
        if (scatter) w *= max(tangle ? 1 : 0.15, nn) * exp(-abs(gq.w - geo.w) / (0.12 * geo.w) - (p_b >= 4 ? apart : 0));   // (from the eye, blades side by side in a tuft are a tenth or two of the way apart)
        else w *= nn * exp(-abs(dot(geo.xyz, off)) / (0.25 * length(off) + 0.001 * geo.w) - apart);
        sum += cq.rgb * w; varSum += cq.a * w * w; wSum += w;
    }
    float v = varSum / (wSum * wSum); u_0[px] = float4(sum / wSum, scatter ? -max(v, 1e-6) : v);
}
