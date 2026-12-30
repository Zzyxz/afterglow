# Ray tracing on AMD cards

What was changed for RDNA 3, measured on 2026-12-27 on a Radeon RX 7900 XTX (Linux, Proton, vkd3d-proton) at 2560x1440 with
FSR Quality (1707x960). Not measured on RDNA 4, NVIDIA or Intel, or under Windows.

| GPU ms | Sanctuary before | now | Boston before | now |
|---|---|---|---|---|
| indirect light, trace | 4.39 | 1.89 | 4.10 | 1.62 |
| indirect light, denoise | 0.23 | 0.20 | 0.31 | 0.26 |
| sun shadows, denoise | 0.60 | 0.50 | 0.77 | 0.19 |
| lamps, denoise | 0.39 | 0.35 | 0.52 | 0.45 |
| all our passes | 8.9 | 6.25 | 8.5 | 5.3 |

## The changes

- **Packed shadow rays** (`F4RHI_GI_PACK`; unset: on for AMD, off for others). Each ray query loop compiled into a shader is dear
  on RDNA, and few pixels of a group need a lamp's ray. `tracePacked` in `rt_gi.hlsl` shades an 8x8 group without shadow
  rays, gathers the rays it needs into one list, and traces that list in a single loop. The rays are the same, and so is the
  picture: offline, at most 1 of 2,073,600 pixels differs by more than 1 %.
- **Flat pixels skipped** (`F4RHI_RTSKIPFLAT`; unset: on for AMD, off for others). The shadow filter passes fully lit and
  fully dark pixels through.
- **Shared samples in the temporal pass** (all cards). `rt_denoise.hlsl` reads a 12x12 block once for an 8x8 group.
- **One loop in ReSTIR GI's trace** (`RT_GI_ONE_LOOP`, all cards; that pass is off by default).

Tried without gain: 32-wide waves, a scene structure built for fast tracing, other formats for the cut-out textures, and
sorting the packed rays by direction (slower).

## Measuring

`F4RHI_CONSOLE` takes two more commands. `rttune BITS` turns a choice the other way round within a run (512
`F4RHI_GI_PACK`, 1024 `F4RHI_RTSKIPFLAT`) and starts a new window; `gputime NAME` logs the passes' times since then.

## Solid things first (`F4RHI_RTSOLIDFIRST`)

A sun ray stops at the first thing it meets, and which box it opens first is luck of the driver's top-level structure. In
Diamond City's market the same view cost 9.9 or 13.2 ms from one start of the game to the next: in the dear case rays waded
through cloth, fences and people before they reached the stadium wall. Where a ray is likely to be stopped (deep shadow in the last frame,
or two shaded points in a row for sun shafts), solid things are now tried alone first, then the cut-outs. Each kind of
instance has a mask bit of its own (`rtp::KindMask`). The dear case costs 11.8 ms now; the cheap one is unchanged.
