# Skin and hair (`F4RHI_SKIN`, `F4RHI_HAIR`)

Both are on in play, live (options window, Materials) and need the GGX lighting. Code: `rhi/lighting/skin_hair.hlsli`,
used by `df_light.hlsl` (sun and lamps), `df_composite.hlsl`, `rt_lights.hlsl` and `rt_shadow.hlsl`. The game marks both in
its material target: 5 is skin, 1 is hair.

**Skin.** Light wraps a little round the shadow edge, red furthest. The game's own blur of skin is replaced by one with 17
samples that spreads the light alone, not the texture, so pores and scars stay sharp. Behind the edge the ray-traced
shadow says how thick the skin is there (rays up to 6 units deep): ears and fingers glow with the light behind them.

**Hair.** Three paths of light through a strand: a white highlight, a coloured one a little further along, and a glow
from behind. The strand's direction is recovered from what the game stores.

With Community Shaders' Subsurface Scattering on, realistic skin is off by default (plugin/README.md).

Not measured on their own: the frame time did not change by more than the runs differ.
