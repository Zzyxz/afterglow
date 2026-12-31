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
- `rt_mat_game.inl`: the surfaces' materials (next section)
- `rt_path_game.inl`: the settings, read again every 15 frames
- `PathRender` in `f4rhi.cpp`: the pass in the frame

## Materials at the hits (F4RHI_PT_MATERIALS, on)

What a ray meets has its own texture, bumps, shine and metal, in place of one mean colour a material and one flat normal a triangle.
Each material is drawn once into a 128 x 128 tile of two sheets (2,048 tiles, 256 MB): colour and metal; normal, specular strength and
gloss. Solid meshes carry texture coordinates and a tangent a triangle for it. Light goes on by shine or by body colour, drawn by how
much each sends on; after a bounce shine is never sharper than a roughness of 0.35 (0.12 at what a reflection shows).

- Cut-outs (leaves, fences, walls with holes) keep their atlas texture and have no bumps or shine. Skinned meshes stay plain.
- Meshes from before it was switched on are built again. The old structure and its pool ranges are held until no list in flight
  names them (`BlasPool::Free` with hold, `PoolHold`). Without that the GPU read freed memory and the device was lost at a load.
- Checked 2026-12-30: 95 % of the bumped pixels in the Museum lie nearer to the game's own normals than the flat triangle does;
  no scene check violations in four places. Frame time: -0.4 to +0.8 ms. In still pictures the difference is within the
  noise between two shots: bounced light averages a texture out. It is meant for reflections, which were not compared by themselves.
- `F4RHI_PT_MATDEBUG`: 1 logs addresses, 2 draws no tile, 4 uses no tile, 8 gives no mesh coordinates, 16 builds none again.

## Glowing surfaces as light sources (F4RHI_PT_GLOWAIM, on; F4RHI_PT_NEON, off)

A ray's direction is drawn from a mix of the cosine and of cones around up to 24 balls that hold the nearest and strongest glowing things;
what it meets counts by the cosine's density over the mix's (`rt_glow.hlsli`). No ray is added and nothing counts twice: switched on
and off in turn, the mean picture is the same. Measured in Vault 111 (raw, no reuse or denoiser): about 2 % less noise, +0.5 ms;
no difference in frame time in Goodneighbor.

Neon signs and lit screens (additive `BSEffectShaderProperty` shapes with a sign, screen, neon or plain texture) are in the ray scene for the
path tracer's rays alone (`MASK_PARTICLE`, taken out of every other shader's mask). They give light only where the game has no lamp beside
them; nearly every sign has one, so by default little changes. `F4RHI_PT_NEON=1` lets them light their surroundings beside their lamps too.
Tubes nearer to a wall than a ray's start offset (2 to 5 units) do not light that wall right behind them.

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
