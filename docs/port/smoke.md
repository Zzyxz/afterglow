# Volumetric smoke (F4RHI_SMOKE)

The game draws smoke as flat pictures that turn toward the camera. With `F4RHI_SMOKE=1` ("Volumetric smoke" in Settings >
Display, live) the same puffs are drawn as a volume: it has depth, things stand in it, the sun reaches it through the ray
tracing scene, and fires light it from below.

| Switch | Code | Play | |
|---|---|---|---|
| `F4RHI_SMOKE` | 0 | 1 | 0: the game's cards. 1: the volume. `never` (environment only): the hook is not put in |
| `F4RHI_SMOKE_DENSITY` | 1 | - | Thickness, 0 to 10, live |

- **Where the puffs come from:** the one call to `BSGraphics::Utility::PackDynamicParticleData` is redirected
  (`rhi/smoke/particles.inl`), so place, size, colour and opacity are the game's own, for whatever smoke the game makes.
- **Which systems:** alpha-blended, texture name with "smoke" or "steam", puffs of 20 units or more, within 9,000 units. The
  rest stay as they are. The cards of a system taken are left out while the volume is drawn.
- **Drawing:** `rhi/smoke/volume.inl`, `rhi/shaders/smoke.hlsl`: a quarter of the pixels inside the rectangle with smoke, 20
  steps, up to 4 sun rays a pixel, at most 256 puffs and 8 fires; before the upscaler. A view without smoke is not drawn.
- **Cost:** 0.4 to 0.5 ms on an RX 7900 XTX in front of a large fire (1440p, FSR Quality); 0.1 ms from across the street.
- **Needs** ray-traced indirect light (`F4RHI_GI`), whose sun and sky values it uses.
- **Seen in the game:** one large fire, by day and by night. **Not checked:** interiors, steam, gun smoke, explosions,
  several fires at once, other graphics cards.
