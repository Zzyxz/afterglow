// How the measurements of the light at the player (rt_player.inl) become the two numbers the game gets. No Direct3D and
// nothing of the game in here: rhi\rt\test\player_test.inl runs it too.
#pragma once
#include <cmath>
#include <algorithm>
#include "rt_lightclass.h"
namespace playerlight {
enum { kLamps = 48, kSamples = 6 };
struct Lamp { const void* light; float at[3], value, radius; bool shadow, counted; unsigned char cls, skip; };
// One question of the game's: what it has just added up at the player's torso. off: what it takes off for the kind of place.
struct Ask { unsigned number; const void* cell; const void* world; bool interior; float at[3], feet, lamps, room, direct, off; unsigned count, more; Lamp lamp[kLamps]; };
// One measurement. through: how much of the lamp gets to him, and how bright the picture shows such a lamp. light, open: what
// comes in from all around, and what would without anything in the way (linear); once: without the further bounces.
struct Through { const void* light; float at[3], through; };
struct Sample { double at = -1e9; const void* cell = nullptr; const void* world = nullptr; bool interior = false, lampsToo = false, roomToo = false; float pos[3] = {}, once = 0, light = 0, open = 0; unsigned count = 0; Through lamp[kLamps]; };
struct Answer { float lamps = 0, room = 0; unsigned used = 0; float newest = 0; };
// What the last answer made of the game's numbers, for a question that finds the lights being changed. from.at: when it was measured.
struct Share { Sample from; float lamps = 1, room = 1; };
static const double kWindow = 600, kHold = 1500;   // ms: the game asks every half second; a measurement this old still counts when there is none younger
static bool SamplePlace(const Sample& s, const Ask& a)
{
    float d = 0; for (int k = 0; k < 3; ++k) d += (s.pos[k] - a.at[k]) * (s.pos[k] - a.at[k]);
    return s.interior == a.interior && (a.interior ? s.cell == a.cell : s.world == a.world) && d < 400.0f * 400.0f;
}
// Linear light in the measure of the game's stored colours, which `room` is in. Where nothing stands in the way (light = open)
// it is `room`; what is more or less than that counts in the ratio of the two measures, which goes to 1 where there is next
// to no ambient to take it from.
static float RoomLight(float room, float light, float open)
{
    if (!(light >= 0) || !(open >= 0)) return room;
    const float free = std::pow(open, 1 / 2.2f), least = 0.02f;
    return (std::max)(room + (std::pow(light, 1 / 2.2f) - free) * (room + least) / (free + least), 0.0f);
}
// How the picture takes a lamp, from its class and the stop its shade gave it: rt_lightclass.h, ApplyLightFill. stop: how far
// before the lamp its rays end (below 0: a soft fill's), share: how bright it is shown, bare: it throws no shadows.
struct Way { float stop, share; bool bare; };
static Way LampWay(bool fill, unsigned skip, float radius, int mode, float scale, float fillNear, float fillSize)
{
    Way w = { skip * 4.0f, 1, false }; if (!fill) return w;
    if (mode == 1) w.bare = true;
    if (mode == 2 || mode == 4) w.share = std::pow((std::max)(scale, 0.0f), 1 / 2.2f);
    if (mode == 3) w.share = 0;
    if (mode == 4) { const unsigned stop = (std::min)((unsigned)((rtp::LightFillNear(radius, fillNear) + 3.999f) / 4), 63u); w.stop = -((std::max)(stop, skip) * 4.0f + fillSize); }
    return w;
}
static Answer Judge(const Ask& a, const Sample* s, unsigned n, double now)
{
    const Sample* use[kSamples]; unsigned m = 0; const Sample* last = nullptr; Answer r; r.lamps = a.lamps; r.room = a.room;
    for (unsigned i = 0; i < n; ++i) { const double age = now - s[i].at; if (age < 0 || age > kHold || !SamplePlace(s[i], a)) continue; if (!last || s[i].at > last->at) last = &s[i]; if (age <= kWindow && m < kSamples) use[m++] = &s[i]; }
    if (!last) return r;
    if (!m) use[m++] = last;
    r.used = m; r.newest = (float)(now - last->at);
    float light = 0, open = 0; unsigned rooms = 0, lamps = 0;
    for (unsigned i = 0; i < m; ++i) { if (use[i]->roomToo) { light += use[i]->light; open += use[i]->open; ++rooms; } lamps += use[i]->lampsToo; }
    if (rooms) r.room = RoomLight(a.room, light / rooms, open / rooms);
    if (!lamps) return r;
    for (unsigned i = 0; i < a.count; ++i) {
        const Lamp& l = a.lamp[i]; float sum = 0; unsigned k = 0;
        for (unsigned j = 0; j < m; ++j) if (use[j]->lampsToo) for (unsigned q = 0; q < use[j]->count; ++q) { const Through& t = use[j]->lamp[q]; if (t.light != l.light) continue;
            float d = 0; for (int x = 0; x < 3; ++x) d += (t.at[x] - l.at[x]) * (t.at[x] - l.at[x]);
            if (d < 64.0f * 64.0f) { sum += t.through; ++k; } break; }   // (another lamp may have got the same address)
        if (k) r.lamps += l.value * (sum / k - (l.counted ? 1.0f : 0.0f));   // (all that has not been measured stays as the game counts it)
    }
    r.lamps = (std::max)(r.lamps, 0.0f);
    return r;
}
static Share Remember(const Ask& a, const Answer& r, double now)
{
    Share s; if (!r.used) return s;
    s.from.at = now - r.newest; s.from.cell = a.cell; s.from.world = a.world; s.from.interior = a.interior; for (int k = 0; k < 3; ++k) s.from.pos[k] = a.at[k];
    s.lamps = a.lamps > 1e-4f ? (std::min)(r.lamps / a.lamps, 1.0f) : 1; s.room = a.room > 1e-4f ? r.room / a.room : 1; return s;
}
static Answer Again(const Ask& a, const Share& s, double now)
{
    Answer r; const bool use = now - s.from.at < kHold && SamplePlace(s.from, a); r.lamps = a.lamps * (use ? s.lamps : 1); r.room = a.room * (use ? s.room : 1); return r;
}
}
