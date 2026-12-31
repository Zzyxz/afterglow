# Path tracing (F4RHI_PATHTRACE)

Off by default. F10 > Path Tracing; every setting works while playing. It needs "Indirect light".

## What it does

The surfaces you see come from the game's own G-buffer. Sun and lamps on them are traced by the same passes as without path
tracing (`rt_shadow.hlsl`, `rt_lights.hlsl`). Everything else that reaches them comes from light paths: a ray leaves the surface,
and at each surface it meets the glow, the sun (one shadow ray) and 1 to 4 lamps (one shadow ray each) are added before it goes
on in a random direction (`rt_path.hlsli`). Reflections light what they meet the same way. It takes the place of the indirect
light pass, so that one costs nothing meanwhile.

So this is a path tracer behind a rasterised first surface. Glass is passed through, and smoke and fog are not part of the paths.

- `rt_path_gi.hlsl`: the sampling pass of ReSTIR GI (`rt_restir_gi.hlsl`) with whole paths as samples
- `rt_path_reflect.hlsl`: the trace of the reflections with paths at the hits
- `rt_path_game.inl`: the settings, read again every 15 frames
- `PathRender` in `f4rhi.cpp`: the pass in the frame

## Cost

RX 7900 XTX, 2560 x 1440, FSR Quality, a frame in ms:

| Place | Off | On (Half) | On (Full) |
|---|---|---|---|
| Sanctuary, morning | 9.6 | 11.3 | 19.2 |
| Museum of Freedom | 9.1 | 13.1 | |
| Diamond City, night | 8.9 | 11.0 | |

Textures take 123 MB at Half and 408 MB at Full, and are made when it is first switched on.

## With other mods

When Community Shaders provides the indirect light it wins, and path tracing does nothing.
