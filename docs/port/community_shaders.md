# Fallout 4 Community Shaders beside Afterglow

Checked with Community Shaders 0.6.0 (GPL-3.0, by northaxosky and others) on 1.10.163 and 1.11.240, 2026-12-29, on an AMD card under Proton.
No code of it is used here.

## What was wrong

- **Texture slots.** Our Direct3D 11 layer had 64 texture slots a shader stage; Direct3D 11 has 128, and Community Shaders binds up to t104.
  With enough of its features on, the shader that puts the lit picture together could not be made (`pipeline state -> 0x80070057`) and the
  world was grey fog. Now 128 (`ShaderInfo::kMaxSrv`, `srvMaskHigh`). The game's draw packets still use the first 64 only.
- **Direct3D 11.1.** It draws passes of its own inside `SwapDeviceContextState`. The layer answered `E_NOINTERFACE`, so Skylighting lost its
  batched occluders and two debug views. Now `ID3D11Device1` and `ID3D11DeviceContext1` are there: a swap exchanges the bindings with the
  state object's (`Context::Exchange`). Not there: `CreateBlendState1`, `CreateRasterizerState1`, shared resources, constant buffers from an
  offset (`CheckFeatureSupport` says so); each says so in the log when asked for. `ID3DUserDefinedAnnotation` is not provided.
- **Both at once.** Two kinds of indirect light, water and lamp shadows were computed on top of each other.
- **The device.** Its Upscaling, Frame Generation, HDR Display and RenderDoc make the device themselves, in a hook on the game's import of
  `D3D11CreateDeviceAndSwapChain`. Afterglow never called that import, so these features were silently ignored.

## What happens now (`rhi/options/community.h`)

At the start, before any switch is read: is `FO4CommunityShaders.dll` beside ours, and which `[features.X]` have `load = true` in its settings
file? Its DLL is loaded after ours (F4SE goes by name), so it cannot be asked.

- **A feature that needs the device:** `F4RHI_MODE=dx11`, and only the hook group `frametime` is placed (`HooksOnly`). The game calls its import,
  Community Shaders' hook runs, and nothing of ours draws.
- **Any other feature:** `kRules` holds our rival at a value (`Option::forced`), before the environment, the ini and the menus. Nothing is
  written to `Afterglow.ini`. The table for players is in [`plugin/README.md`](../../plugin/README.md#fallout-4-community-shaders).
- **`F4RHI_SUNCASCADES=0`** for Skylighting and Volumetric Shadows: both read the game's shadow maps, which ray-traced sun shadows otherwise
  leave out. The maps cost time again, and with them the game draws its own sun shafts and does not ask for ours, hence `F4RHI_GODRAYS=0`.
- **Left on together:** ray-traced sun shadows (Terrain Shadows and Cloud Shadows add to them), smoke, fire, motion vectors, upscaling.

`AFTERGLOW_COMMUNITY=0` (environment): as if it were not there, for tests.

## Checked

Sanctuary, the lake, the river bridge and Valentine's office, by screenshot: Community Shaders as installed; 19 shader features on; the water
features alone; the lighting features alone; Upscaling (FSR 3, Quality) with Frame Generation (FSR 3). Unified Water needs loose files enabled
in the game's ini (`[Archive]` `bInvalidateOlderFiles=1`, `sResourceDataDirsFinal=`); without that it reports `Failed to load Unified Water mesh`.

## True PBR (0.6.1-dev.373, checked 2026-12-31)

Its pixels are marked in the material target's alpha (class 128 to 131). On them the diffuse light target holds light with the surface's colour already
in it, and the composite does not multiply again. Whatever we add to that target has to carry the colour too: the bounced light does (`kAdd` in
`f4rhi.cpp`); our lamps would also need its metal and gloss, so `F4RHI_LIGHTSHADOWS` is held at 0. Without this the ground was bare light: one flat pale colour.
Checked at the Red Rocket with Fallout 4 Vanilla PBR - Landscape on both game versions, by day, at night and with path tracing. That mod's archive is
version 8, which 1.10.163 does not open by itself (purple ground without Afterglow's doing). Not checked: PBR objects, metal, lamps close to PBR ground.

Not checked: NVIDIA and Intel cards, Windows, HDR Display, RenderDoc, a long play session, and versions of Community Shaders after 0.6.0.
