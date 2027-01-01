# Ray tracing, next steps: soft shadows and denoising (R6), transparency (R8), indirect light (R10)

Written 2026-12-24 on branch `wk-rt`. Checks referred to are in `BASELINE_CHECKS.md`.

**Status.** The shaders and the object that drives them are built and pass a standalone test on the RTX 5090
(`rhi\rt\`, section 6). **None of it has run in the game**: `rhi\f4rhi.cpp` does not call it yet (another change
was in progress in that file), and section 7 lists exactly what it has to call. Engine facts below are from reading
the decompiled source and `f4rhi.cpp`; each is marked **S** (the source or the code says so), **I** (inferred) or
**G** (seen in the running game, per the dated notes in `BASELINE_CHECKS.md`). Line numbers in `f4rhi.cpp` are those
of commit `3409ba96`.

**Later (branch `w2-gi`, 2026-12-24): section 9** records what was added to finish R10 offline (surface colour from a
colour table, emissive surfaces, local lights, interiors, last frame's lit picture, sun on back-facing surfaces, the
sun's image-space scale, history for moving things) and corrects sections 4.2 to 4.4 where they were guesses. Still
nothing run in the game.

Render scale, camera jitter, the noise they caused and the passes' GPU time: `docs\port\rt_scale.md` (branch
`w3-rtscale`, 2026-12-24).

## 1. What exists today (read from `rhi\f4rhi.cpp`)

| Piece | Where | What it does |
|---|---|---|
| Scene capture | `SceneGeometry`, :1283 | Called for every geometry the main view and the sun's shadow views (render modes 13, 15, 16, 17) register. Copies positions and indices once per mesh; lists an instance per registration. |
| What is left out | :1301, :1320-1322, :1560 | Distant LOD (shader flags 33, 34); **blended surfaces** (`NiAlphaProperty` flag bit 0) unless also alpha-tested; geometry types other than 3, 5, 8 (plus 4 through the skinned path); and, while `scene.depthWritersOnly` is on (the default), **everything without a depth pre-pass hint (25, 26)**, which is what keeps water, effect meshes and particles out. |
| Cut-outs | `ReadCutout` :937, `TileFor` :989, `rhi\shaders\cutout.hlsli` | Alpha-tested static meshes get the instance flag `FORCE_NON_OPAQUE`, a 128-pixel tile of their diffuse texture in a 4096² atlas (drawn by Direct3D 11 from the game's view, found by `FindSrv` :959), three texture coordinates a triangle in `scene.uvPool`, and a 16-byte record a instance in `scene.infoBuffer` (:1573). Not skinned meshes. |
| Top-level structure | :1549-1653 | Rebuilt every frame in camera-relative space (world minus `PosAdjust`). **Every instance has mask `0xff`** (:1570, :1622). `InstanceID` is a hash of the object's address, not an index. |
| Sun shadows | `F4RHI_SunShadows` :2316, `rhi\shaders\rayview.hlsl` mode 2 | One ray a pixel toward the sun's centre from the depth buffer's surface; the result is multiplied into light targets 33 and 34 right after the game drew the sun unshadowed. Hard edges. |
| Ambient occlusion | `F4RHI_Ambient` :2684, `TracePass` :2625, `rhi\shaders\ao.hlsl` | The game's ambient is drawn into scratch targets and added to 33/34 times the traced occlusion. This is the hook indirect light replaces (section 4.6). |
| Inputs | :489, :587-606, :2289, :2329 | Depth copied to a Direct3D 12 texture (`dv.depth12`); normals (target 27) and motion vectors (target 32) have shared copies (`extra12[0]`, `extra12[1]`) made for the debug views; camera from the camera cache; sun direction by `ReadSun`. |
| DLSS | `F4RHI_DlssGame` :2955 on | Super Resolution after the game's own temporal pass (image-space effect 18): input is the tone-mapped colour, depth, target 32 as motion (previous UV minus current UV, so times the size it is pixels the way DLSS wants), jitter from `DAT_146541ef4/ef8`. |

The G-buffer conventions the new passes are written against: depth not reversed, world in 0.01..1 (**G**, R4 note);
normals in view space, two channels, Lambert azimuthal (`docs\lighting_model.md` section 3, **S** from the compiled
shaders); motion = previous UV minus current UV without jitter, zero on sky, transparent surfaces and particles
(**S**, D1 note 2026-12-24; sign settled in game for DLSS, **G**).

## 2. R6: soft sun shadows and the denoiser

### 2.1 Sampling

`rhi\rt\rt_shadow.hlsl`. From the depth buffer's surface, pushed off along the G-buffer normal (as the local-light
pass does; R4 note), one ray a pixel toward a point of the sun's disc: `toSun + tan(radius) * disc(u)`. The two
random numbers are a 64 x 64 blue-noise texture (void-and-cluster, generated at start-up by `rtp::MakeBlueNoise`, no
asset) read at a per-dimension offset, advanced each frame by a low-discrepancy step, so the error is high-frequency
in space and different every frame: what a temporal filter and DLSS remove best. A pixel facing away from the sun
gets 0 with no ray.

The sun's angular radius is a look setting: the real 0.27 degrees gives penumbras DLSS alone nearly hides; the test
uses 1.0 degree. The result is **rgb**, not one channel, because glass tints it (section 3).

### 2.2 Denoiser

`rhi\rt\rt_denoise.hlsl`, the SVGF scheme cut down. Two entry points, used for both shadows (full resolution) and
indirect light (half):

1. **`temporal`**: reprojects last frame's accumulation with the game's motion vector (4 bilinear taps). A tap counts
   only if last frame's surface there is the same one: its distance from last frame's camera within a tolerance
   that widens for surfaces seen edge-on, and its normal within about 30 degrees. Accumulates colour and the first
   two moments of luma, up to 24 frames (shadows) or 48 (indirect). Before blending, the history is clamped to this
   frame's 5x5 neighbourhood mean plus or minus k standard deviations; where the clamp bites, the history length
   drops to 3. That is the anti-ghosting step: when a character's shadow leaves a wall the surface has not moved, so
   reprojection alone would keep the old shadow for 24 frames.
2. **`atrous`** (3 iterations for shadows, 4 for indirect; steps 1, 2, 4, 8): 5x5 B-spline taps weighted by plane
   distance, normal, and luma difference scaled by the pixel's variance (variance of the accumulated value:
   moment variance over history length; a 3x3 Gaussian of it). Where the signal is certain (fully lit, fully dark)
   the variance is 0 and nothing is blurred; only penumbras and noisy indirect light are.

The history keeps the *unfiltered* accumulation, so spatial blur never accumulates. Geometry for both steps comes
from `rt_prep.hlsl`, which once a frame turns depth and target 27 into one texture (scene-space normal, distance)
and keeps last frame's.

Why not something simpler, from the test (section 6): accumulation without the clamp leaves 36 % of a moved
shadow's darkness behind after one frame and 27 % after eight (1.7 % and 0.7 % with it); the filter without
history (the first frame) leaves 0.062 mean error in penumbras against 0.012 with history.

### 2.3 Interaction with temporal anti-aliasing and DLSS

- The G-buffer is jittered (Halton 2,3 over 8 frames), the motion vectors are not. The denoiser works on the jittered
  grid and reprojects with unjittered vectors, which is the usual arrangement: the sub-pixel wobble is absorbed by the
  bilinear history fetch. Nothing in the passes needs the jitter value.
- The shadow result is multiplied into the light targets **before** composite, tone mapping and the game's temporal
  pass or DLSS, so whatever noise is left gets a second temporal filter. The settings in `rtp::Settings` are chosen to
  leave a little noise rather than blur: DLSS sharpens what it is given.
- With `F4RHI_RENDERSCALE` the passes cover the rendered rectangle (`RtCb.size` is that rectangle, as `RenderW`,
  `RenderH` in `TracePass`); cost falls with the pixel count.
- **DLSS Ray Reconstruction: the installed SDK has it.** `<toolchain folder>\DLSS\include` contains
  `nvsdk_ngx_defs_dlssd.h`, `nvsdk_ngx_helpers_dlssd_d3d.h` (`NGX_D3D12_CREATE_DLSSD_EXT`,
  `NGX_D3D12_EVALUATE_DLSSD_EXT`, also Direct3D 11 variants) and the feature id `NVSDK_NGX_Feature_RayReconstruction`;
  `lib\Windows_x86_64\rel\nvngx_dlssd.dll` is version 310.9.16, the same as `nvngx_dlss.dll`. It is not the right
  next step here, for three reasons. Its evaluate structure (`NVSDK_NGX_D3D12_DLSSD_Eval_Params`) takes, besides
  colour, depth and motion, guide textures for diffuse albedo, **specular albedo, normals and roughness**; the last
  three in the form it wants need the material mapping of L2, which does not exist yet (which of them are
  mandatory is in `doc\DLSS-RR Integration Guide.pdf`, on disk but not read: no PDF reader on this machine's
  tool path). It is meant to be given the noisy picture in HDR before tone mapping, while the game's chain hands
  DLSS the tone-mapped picture (open point in D1) (**I**, from how the feature is used elsewhere, not from the guide).
  And it replaces Super Resolution and denoises the composited picture, so it can only be judged once the lighting
  it would denoise is all there. Recommendation: ship the denoiser above, revisit Ray
  Reconstruction (D5) after the GGX work and after DLSS has moved in front of tone mapping; at that point the passes
  run with `settings.denoise = false` and the noisy light is composited as is.
  **Later the same day (branch `w3-rr`): done, behind `F4RHI_DLSS_RR=1`, see `dlss_rr.md`.** The guide has been
  read: the four guide textures are mandatory and are derived from targets 26, 27 and 30 with the GGX mapping;
  the tone-mapping point was real (measured: 24 grey levels of error) and is worked around until the hook moves.

## 3. R8: transparency

### 3.1 Which engine draws are what

How a geometry is routed (**S**, `BSShaderAccumulator::RegisterObject_Standard` 0x14282d000,
`src\f4staging\f4blk_142820000_d_o2.cpp`:328-502): it asks the shader property for its render passes and files each
by the pass's accumulation hint; it does not look at alpha itself.

| Surface | Shader (type id at `BSShader`+0x18) | Routed to | Depth / motion written | In the traced scene today |
|---|---|---|---|---|
| Opaque world | `BSLightingShader` (8) | hint 25 depth pre-pass, then G-buffer | yes / yes | yes |
| Alpha-tested (leaves, fences, **hair cards**: flag 18, technique 0x20000 **S**; drawn in the G-buffer **I**) | 8, technique bit 0x100 (**S**, `BSLightingShaderProperty::GetRenderPasses` 0x1427cd790 :580) | hint 26 | yes / yes | static: yes, cut out by texture. Skinned (hair): as solid cards, or left out when also blended (:1320) |
| Blended lighting-shader surface, not a decal | 8 | **gets no deferred passes at all** (**S**, 0x1427cd790 :443-447: the pass list is cleared when the alpha property blends); drawn in the forward pass | no / no | no (`SKIP_ALPHA`, :1321) |
| Window glass, smoke and fire meshes, fog cards | `BSEffectShader` (0) (**I** for glass: the lighting shader drops blended surfaces) | hint 1, the sorted alpha list (**S**, `BSEffectShaderProperty::GetRenderPasses` 0x1427cae10) | no / no (**I**) | no |
| Particles (`NiParticleSystem`, geometry type 1: CPU-built quads) | 0 | hint 1 | no / no | no (type, and no depth hint) |
| Rain, snow | `BSParticleShader` (3) (**I**) | own pass | no / no | no |
| Water | `BSWaterShader` (10), `BSWaterShaderProperty::GetRenderPasses` 0x142831b10 | hints 13, 27, 28 (groups 10, 21), depth variant 29 (group 22) | colour passes test depth only (**S**, 0x14288c020) | no (no depth pre-pass hint) |
| Decals | 8 | hints 2, 3 | no | no (not wanted: they lie on surfaces) |

Where the blended draws happen in the frame (**S**, `docs\port\renderer_layer.md`:1023-1067 and the functions
named): depth pre-pass 0x142850cb0, decals 0x142852590, ambient occlusion, **deferred lights
`DrawWorld::DeferredLightsImpl` 0x1428529b0**, composite 0x142855e60, **forward 0x142856b70**, refraction
0x142856fa0, god rays, image space 0x142857110. Inside forward (`f4blk_142850000_6_o2.cpp`:241-289): opaque forward
groups first; then 0x1428568b0 binds only colour target 1 and depth 1 and calls 0x14282de60
(`f4blk_142820000_d_o2.cpp`:1455-1492): scene colour copied to target 13, water (group 10), groups 12, 13, 7, then
`BSShaderAccumulator::RenderAlphaGeometry` 0x14282f2e0, back to front, depth test only. The draws go through
`BSBatchRenderer` to `BSShader::Draw` 0x14287ede0 (geometry types there: 0 plain, 1 particles, 3 tri-shape, 4
dynamic, 5 LOD, 7 multi-index, 8 sub-index, 10 grass instances, 14 debris).

How they are lit today (corrected by `rt_forward.md` section 1: the cascade lookup of the first bullet is not
reached in the main view, so no forward surface is shadowed from the sun in the vanilla game):

- A forward-lit **lighting-shader** surface samples the **cascade shadow map** itself: 
  `BSLightingShader::GeometrySetupConstantDirectionalLight` 0x14289eaf0 binds the depth map at pixel-shader slots 14
  and 8 with the matrices in constant 16 (**S**). There is no screen-space shadow mask in this engine for them.
- A **`BSEffectShader`** surface (glass, particles) binds no shadow map: with effect lighting it takes the first
  light's ambient colour and up to four point lights (**S**, `SetupGeometry` 0x142886600). It has never had a sun
  shadow.

### 3.2 Instance masks

One bit a class, set where the instance is written (:1570, :1622); constants in `rt_common.hlsli` and `rt_passes.h`:

| Mask | Class | Instance flag | Shadow rays | Indirect and occlusion rays |
|---|---|---|---|---|
| `0x01` opaque | everything solid | none | stop | stop, shaded |
| `0x02` cut-out | alpha-tested | `FORCE_NON_OPAQUE` | stop where texture alpha passes the test | same |
| `0x04` glass | blended, standard blend | `FORCE_NON_OPAQUE` | **tint, never stop** | not traced (mask 0x03): light passes untinted |
| `0x08` particle | reserved | | not traced | not traced |

Shadow rays use mask `0x07`, the rest `0x03`. Splitting the masks costs nothing and removes the per-candidate
material read for the rays that do not need it.

### 3.3 Shadows through and onto transparent things

**Casting.** Implemented in `Visibility()` (`rt_common.hlsli`): the query runs with accept-first-hit; for each
non-opaque candidate it reads the instance's record; a cut-out commits where alpha passes; glass multiplies the
running transmission by `lerp(1, colour, opacity)` and is never committed; an opaque triangle ends it with 0. Glass
is order-independent for a shadow ray, so no sorting is needed, but a triangle must not be reported twice: the
bottom-level geometry of glass needs `D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION` (`BuildBlas`
:803 sets only `OPAQUE` today).

To put glass in the scene, `SceneGeometry` has to stop skipping it: accept a blended static mesh when its property is
a `BSEffectShaderProperty` or a blended `BSLightingShaderProperty`, its blend is the standard one
(`NiAlphaProperty` flags: source in bits 1-4, destination in bits 5-8, **S**; additive surfaces are glow, not
occluders), and it is not a particle type. It will not have a depth hint, so the `depthWritersOnly` filter must let
that class through. Colour and opacity (**S**, offsets from the material set-up functions; to be checked in game):
`BSEffectShaderMaterial` base colour RGBA +0x48, base texture +0x58, colour scale +0x84 (the shader uses
pow(colour x scale, 2.2)); `BSLightingShaderMaterialBase` diffuse texture +0x48, alpha +0x80.

Recommended treatment by class:

- **Glass**: coloured transmission as above. Default opacity for the tint: the material's alpha.
- **Water**: left out of the scene (stage 1). The bed stays sunlit as in the vanilla game; depth tint can come later
  as a "glass" instance with the water's colour.
- **Particles, smoke, fire, fog cards, rain**: never in the scene. They are CPU-built every frame, mostly additive,
  and a hard-edged quad's shadow is worse than none.
- **Hair**: alpha-tested, so a cut-out; needs texture coordinates kept for skinned meshes (they do not change with
  the pose, so `SkinSource` can hold them once). Until then hair cards cast as solid cards.

**Receiving.** Three ways for forward-lit transparent surfaces to get the traced sun shadow:

1. *Screen-space lookup of the denoised shadow buffer.* The buffer holds the shadow of the opaque surface **behind**
   the glass, at that surface's depth. Right only when the two are close; wrong for a window with a sunlit street
   behind it. And nothing reads it: the lighting shader samples a cascade map, the effect shader samples nothing, so
   this needs the same shader replacement as 2 for a worse answer. Not recommended.
2. *A ray query in their own pixel shaders.* Correct, and cheap (few pixels). Needs the forward variants of
   `BSLightingShader` (and `BSEffectShader` if glass is to be shadowed at all) rebuilt with dxc, and since a pipeline
   cannot mix an fxc vertex shader with a dxc pixel shader (R groundwork note), their vertex shaders too. That is
   the shader work of track L (L6), and it needs the draws to be on the Direct3D 12 device (native mode).
3. *Leave them on the cascade maps.* What happens today: the game's cascades still render and forward-lit lighting
   surfaces use them (R4 note).

Recommendation: 3 now, stated as the defined behaviour for R8 (forward-lit lighting-shader surfaces: cascade-map
shadows; effect-shader surfaces: unshadowed, as vanilla); 2 with the GGX track. Hair is not part of this problem:
it is alpha-tested into the G-buffer (**I**) and receives the traced shadow like any opaque surface.

## 4. R10: ray-traced indirect light

### 4.1 What is traced

`rhi\rt\rt_gi.hlsl`, entry `trace`, at half resolution: from the surface at each second pixel, one
cosine-weighted ray. The output is the cosine-weighted mean of the radiance arriving, which is exactly the quantity
the game's ambient term `amb(N)` is (surface colour times it is the reflected light), so it can replace that term
one for one (4.6).

At a hit the shader needs the surface's colour, its glow, and the light arriving there:

| Term | Source | State |
|---|---|---|
| Colour | per-instance record: flat colour, or texture x colour | shader built; the table is not yet filled by `f4rhi.cpp` |
| Glow | per-instance record | shader built |
| Sun | shadow ray into the sun's disc, `sunColor x N.L x visibility` | built |
| Local lights | one light picked at random, shadow ray, falloff | built; needs the light list (4.4) |
| Further bounces | last frame's indirect light at the hit, if the hit was on screen | built (`RT_FLAG_FEEDBACK`) |
| Miss | the game's directional ambient for the ray's direction | built |

### 4.2 The per-instance table

`RtInstance` (64 bytes, `rt_common.hlsli`; `rtp::Instance`), one a instance of the top-level structure in instance
order, replacing today's 16-byte record at :1573:

```
attrBase   where the mesh's triangles start in the attribute pool (today's uvBase)
tex        index of a texture in the material table, or none
alphaRef   cut-out threshold; for glass its opacity
flags      cut-out, glass, has texture coordinates
uvRect     which part of the texture (an atlas tile); zero size = one fixed texel
albedo     colour, multiplies the texture
emissive   radiance given off
```

**Colour without texture coordinates.** Indirect light blurs everything it reflects, so a hit only needs the
object's **average** colour. Recommended for the two-device (bridged) mode, where the game's textures live on the
Direct3D 11 device and cannot be bound to a Direct3D 12 ray query: a 256 x 256 "colour table" texture, one texel a
diffuse texture, each drawn once by Direct3D 11 as a one-pixel quad sampling the texture's last mip (the same
mechanism as the cut-out atlas at `TileFor` :989, without the 1,024-texture limit: 65,536 entries). The instance's
`tex` is the table and `uvRect` the texel with zero size; `Material()` then needs no texture coordinates. Cut-outs
keep their atlas tile and coordinates as today (alpha needs position). In native mode (the game's textures are
Direct3D 12 resources) the table can be a real bindless array (`g_matTex[]`, unbounded, already in the root
signature) with `uvRect` = whole texture; that only buys sharper bounced colour and is not needed.

Where the texture hangs (**S**, as `ReadCutout` :937 already walks it): geometry +0x138 shader property (a
`BSLightingShaderProperty` by vtable), +0x58 material, +0x48 diffuse `NiTexture`, +0x38 renderer texture, view at
+0 (**G**, R8 note). Landscape uses a layered material: its first layer, or a fixed earth colour, is good enough.
Vertex colours (flag 37) are ignored.

**Vertex formats and attributes at a hit.** An inline ray query gives the instance, the triangle index and the
barycentrics, nothing else, so attributes are fetched from a pool by triangle. The game's vertex descriptor
(`BSGeometry` +0x150, **S** `docs\port\renderer_layer.md`:1184-1204, and :1325, :1334 here): bits 0-3 stride/4;
offsets/4 of texture coordinates in bits 8-11, second set 12-15, normal 16-19, tangent 20-23, colour 24-27, skin
28-31; presence flags 44 position, 45 texture coordinates, 47 normal, 48 tangent, 49 colour, 50 skin; bit 54 full
float positions, otherwise halves. Texture coordinates are two halves; normals and colours four bytes.

The pool (`g_triAttr`, today's `uvPool`): per triangle, **one uint: the triangle's own normal**, octahedral, in
object space, computed from the positions at the moment the mesh is copied (`CopyMesh` :922, the merged shapes
:1230); for meshes that need texture coordinates (cut-outs), four uints: three coordinates as today (`CopyUv` :972),
then the normal. 4 bytes a triangle for the whole scene: about 10 MB for the 2.3 million triangles of merged shapes
measured in R4. A geometric normal is right for bounced light and avoids reading the game's compressed vertex
normals. Skinned meshes: no pool entry (`attrBase` none); the shader then shades the hit as facing the ray, which is
adequate for characters as reflectors.

**Glow.** `BSLightingShaderProperty` emissive colour pointer +0xb8 and scale +0xc8 (**S**, 0x142863c20; a
neighbouring field in another function disagrees by 8 bytes, so **check in game**), used as pow(colour x scale,
2.2); flag bits 38 (glow map), 29 (external emittance), 22 (own emit, **I**). **(Corrected in 9.2: +0xb8 and +0xc8 are
right and no 8-byte disagreement exists; bit 22 means the property owns the colour's memory, not that it glows.)** `BSEffectShaderMaterial` base colour
+0x48 x scale +0x84 for additive effect meshes if they are ever added. Stage 1 takes glow only from lighting-shader
objects with the own-emit flag; most light in the game comes from light objects, not from surfaces.

### 4.3 Sun and sky

- Sun direction: `ReadSun` as now. Colour: `NiDirectionalLight` diffuse +0x12c (= `Sky` colour 4), dimmer +0x144;
  the shader colour is pow(diffuse, 2.2) x dimmer x the image-space scale at `DAT_1467220e8`+0x98 (**S**,
  `BSDFLightShader::SetupGeometry`, `f4blk_1428c0000_0_f2`:862-873). The composite multiplies the diffuse light target
  by 3 (4.6), so `sunColor` for the passes is whatever the sun's draw puts in target 33 for N.L = 1, times 3: read it
  from the same constants and settle the factor with one in-game number (stage 4's check). **(Settled from the
  shaders in 9.5: every light shader divides by 3 and the composite multiplies by 3, so `sunColor` is the shader's
  colour itself, image-space scale included, with no further factor.)**
- Miss radiance: the game's directional ambient, `NiTransform` at **`DAT_146721c30`** (`BSShaderManager::State`
  0x146721b70 +0xc0; written by 0x1427d64e0; fed by `Sky::SetDirectionalAmbientBlend` 0x140652f40 outdoors and by
  the cell's lighting template indoors, **S**). The shader evaluates it as the game's ambient shader does:
  `pow(max(0, T + d.x r0 + d.y r1 + d.z r2), 2.2)` (**I** for the world-space form; the deferred shader uses the
  view-space transpose). `RtCb.ambX/Y/Z/T` take the three rows and the translation; `RT_FLAG_AMB_GAMMA` applies the
  power. Using the ambient rather than the sky dome's colours (`Sky` +0xa8, `DAT_1467329d8`) has a property worth
  having: **on open ground with nothing overhead, traced indirect light equals the vanilla ambient**, so the outdoor
  look is kept and only occluded places change.

### 4.4 Local lights and interiors

The light list (**S**): `ShadowSceneNode` (`DAT_146721b70[0]`; the deferred pass uses `DAT_1467231b0`), arrays of
`BSLight*` (data +0, count +0x10) at **+0x158 all lights, +0x170 shadow-casting lights, +0x188 ambient lights**; sun
+0x1f8. `BSLight`: `NiLight` +0xb8, fade +0x10, cull state +0x18, shape +0x180 (2 point, 3 hemisphere, 5 box, 6
cone), spot exponent +0xa0, cosine of the outer angle +0xa4. `NiLight`: position +0xa0, rotation +0x70 (row 0 the
spot axis), diffuse +0x12c, radius +0x138, dimmer +0x144, falloff a0..a2 +0x170..+0x178. Colour = pow(diffuse, 2.2) x
fade x dimmer; falloff (1 - sat(a0 + a1 sat(d/r)^a2))^2.2. `ReadLight` :2369 reads only position and radius today. **(Corrected in 9.3: +0x158 holds only the lights drawn
without shadows; the lists are disjoint and both are read.)**
For indirect light the arrays must be read directly, ignoring the cull state: the lists `F4RHI_LocalLights` receives
are culled to the view, and a lamp behind the camera still lights what the camera sees.

`RtLight` (position, radius, colour) carries point lights; the shader picks one at random a hit. Spot cones and the
per-light falloff exponents are not in the shader yet (it uses the common shape); with more than about 16 lights in
range one random pick becomes noisy.

**A cheaper and more exact source for on-screen hits**, recommended as the second step indoors: when the hit point
was on screen last frame, read the game's own lit colour there (target 1 before the interface, or diffuse light
target 33 x 3 x albedo) instead of re-lighting it. That brings every light the game drew, with its exact falloff,
cone, gobo and shadow, for one texture read, and leaves the explicit light list for off-screen hits only. The
feedback path in `Shade()` already does the reprojection and the same-surface test; it reads last frame's indirect
light today and would read last frame's total diffuse light instead (one more input texture).

**Indoor behaviour** (ray tracing indoors is wanted). How to tell: byte `DAT_146721bc4` (interior), or
`TES` (`DAT_145aa4288`) +0x58 the interior cell; sky mode from 0x1400f8ef0: 1 plain interior, 2 interior showing
sky, 3 exterior or interior lit as one (**S**). Indoors:

- The "sun" still exists: it carries the cell's directional colour, with shadows switched off (`DAT_1438c938c`).
  It is a fill light, not a light source with a position: `RT_FLAG_SUN` off in mode 1, so hits are not lit by it
  through walls.
- A closed room has no misses, so all indirect light comes from lamps, glow and bounces: darker and more
  contrasted than vanilla, whose ambient is a constant the level designers tuned. Two controls: the miss radiance
  indoors is the cell's ambient (it reaches the room only through gaps and unloaded geometry), and
  `offscreenBounce` gives hits that have no last-frame light a fraction of the ambient, as a floor. Start with the
  floor at 0.5 indoors and judge by eye; R4's note already records that fully shadowed interiors read darker.
- Lights that were placed to fake bounce (fill lights without shadows) now add to real bounce. That is a look
  decision per the R4 note; the switch is whether unshadowed fill lights are in the light list.

### 4.5 Accumulation: which method

| Method | For | Against here |
|---|---|---|
| **Temporal accumulation + atrous (built)** | No world-space data; shares the shadow denoiser; 0.42 ms at 1440p in the test; within 4.2 % of a 256-ray reference there | Noise on disocclusion for a few frames; one ray a pixel is thin where light comes from a few small bright sources (interiors) |
| ReSTIR GI | Reuses neighbours' and last frame's *paths*, so interiors with small bright sources converge several times faster at the same ray count; same inputs and buffers | Reservoir buffers and validation rays (+0.5 to 1 ms), bias at edges unless handled, more to get wrong; needs the simple path working first to compare against |
| Irradiance probes (DDGI) | Gives light off screen and for transparent and forward-lit things; stable | Leaks through the game's thin walls and floors (single-sided, unsealed interiors) unless probes are placed with care; the world streams, so probes must follow the camera in cascades; slow to react to doors and lamps; low detail, so contact darkening still needs occlusion rays |

Recommendation for an RTX 5090 at 1440p to 4K: **what is built**, with last frame's lit picture as the light at
on-screen hits (4.4). The machine has far more ray budget than this needs, so the first response to noise is 2 rays
a pixel or full-resolution tracing, not a cleverer estimator. ReSTIR GI is the upgrade if interiors stay noisy at 2
rays; a small camera-following probe volume is worth adding later for one purpose only: lighting what the screen
cannot (off-screen second bounce, and transparent surfaces in section 3).

Budget, GPU time. The denoiser figures are measured (section 6) and do not depend on the scene; the trace figures in
the test are for 9 objects and mean nothing for the game, so the game column scales the one in-game measurement
there is (ambient occlusion, 6 rays a pixel: 0.9 to 1.6 ms indoors, 3 to 3.5 ms outdoors at 2560 x 1440, R5 note:
0.15 to 0.6 ms a ray-per-pixel):

| | 2560 x 1440 | 3840 x 2160 (x2.25) |
|---|---|---|
| Shadow trace, 1 ray | 0.15 - 0.6 ms (estimate) | 0.35 - 1.3 ms |
| Shadow denoise (prep, temporal, 3 atrous) | 0.9 ms (measured) | 2.0 ms |
| Indirect trace, half resolution, about 2.5 rays a traced pixel with the shadow rays, plus material reads | 0.15 - 0.5 ms (estimate) | 0.3 - 1.1 ms |
| Indirect denoise and upsample | 0.36 ms (measured) | 0.8 ms |
| **Total** | **1.6 - 2.4 ms** | **3.5 - 5.2 ms** |

With DLSS quality mode the passes run on 44 % of the pixels. The traced occlusion pass (R5, 1 to 3.5 ms) is no
longer needed for the diffuse term when indirect light is on, which pays for most of this.

### 4.6 Where it goes into the frame, so that it replaces the ambient

The game's deferred pass (**S**, `DrawWorld::DeferredLightsImpl` 0x1428529b0, technique 0x20000 of
`BSDFLightShader`; equations from `docs\lighting_model.md`:313-321, 467) adds, into diffuse light target 33,
`amb(N) / 3`, and into specular target 34, `amb(R) x 0.25 x fresnel x gloss`; the composite (0x1428766f0) then
shows `albedo x 3 x target33 + target34 + emissive`, times the game's screen-space occlusion (targets 37/39) if on.

`F4RHI_Ambient` (:2684) already isolates the ambient: stage 1 sends the game's ambient draws to scratch targets,
stage 2 adds scratch x traced occlusion into 33/34 (and while it is on, the ambient is kept out of the sun's draw
and tiled lighting is off). Indirect light takes that place:

- stage 1: run `passes.Gi` (the scene is already built for the shadows).
- stage 2's adding shader: **diffuse: `indirect / 3` instead of `scratch x occlusion`** (the traced light already
  contains the occlusion and the bounce); **specular: `scratch x min(1, luma(indirect) / luma(scratch x 3))`**, so
  ambient specular dims where the diffuse says the place is enclosed, until reflections are traced (L5).
- Where the pass has no answer (sky, the first frame after a cut) the scratch is used as is.
- The game's screen-space occlusion should be off while this is on; it would darken the traced light a second time.

A blend factor between vanilla ambient and traced light in that shader gives the player a slider and gives the first
in-game check a side-by-side.

## 5. Build plan, one in-game check a stage

Each stage is switched by an environment variable, off by default, and checked with `devtools\run_game_test.ps1`
(A/B frames as in the R4 note).

| # | Stage | Check in game |
|---|---|---|
| 1 | Wire `rtp::Passes` for sun shadows with `denoise` off and the sun radius 0: shared normal and motion copies fed every frame, `Begin`/`Shadow`/`End`, result copied to the mask texture | A/B against today's mask at the R4 street scene: more than 99 % of pixels equal (same rays, new plumbing). Debug view of `rt_prep`'s normals: walls and ground plausible, steady under camera rotation (this is the first in-game use of target 27's decoding and of the view-to-world matrix) |
| 2 | Sun radius on, denoiser on (R6) | Still camera: shadow edge of a pole widens with height; no visible noise at 1 ray. Walking: no trails behind edges. A character crossing a sunlit wall: the old shadow is gone within a few frames (the R6 criterion). Saved raw and denoised masks side by side |
| 3 | Instance masks; glass in the scene with tint (R8) | View 9 shows windows as objects; sunlight through a tinted window colours the floor; frame time unchanged. Sanctuary foliage unchanged (cut-outs still work through the new record) |
| 4 | Instance table with colour (colour table texture), triangle normals; a debug view that shows the hit colour and hit normal of one primary ray | View: the traced scene in its average colours, recognisable; normals face outward. One number: sun colour constant against target 33 on a sunlit wall |
| 5 | Indirect light outdoors, replacing the ambient through `F4RHI_Ambient` (R10) | Open ground at noon: within a few percent of vanilla (misses return the game's ambient). Under a roof and in an alley: darker than vanilla, tinted by what is around; A/B frames. No flicker standing still; settle time after a fast turn |
| 6 | Indoors: light list, last frame's lit picture at on-screen hits, indoor floor setting | Valentine's office and the Museum lobby (the R4 scenes): lamps light the room by bounce, colour from walls visible, brightness judged by eye against vanilla; noise at 1 and 2 rays |
| 7 | Hair and other skinned cut-outs; water decision; forward-lit surfaces documented as on cascade maps | Third person: hair's shadow has gaps. R8 written up as tested behaviour |
| 8 | Timing in fullscreen (A6): every pass, 1440p and 4K, with and without DLSS scale | Numbers against the budget table |

## 6. The code and its test

```
rhi\rt\rt_common.hlsli   inputs, constants (RtCb), instance record, random numbers, Visibility(), Closest()
rhi\rt\rt_prep.hlsl      depth + target 27 -> scene-space normal and distance, full and half resolution
rhi\rt\rt_shadow.hlsl    soft sun shadow rays
rhi\rt\rt_gi.hlsl        indirect light: trace, upsample
rhi\rt\rt_denoise.hlsl   temporal, atrous
rhi\rt\rt_passes.h/.cpp  rtp::Passes: pipelines, textures, history, blue noise; Begin / Shadow / Gi / End
rhi\rt\test\             rt_test.cpp, rt_test.hlsl (stand-in G-buffer and composite), build.ps1
```

`powershell -File rhi\rt\test\build.ps1 -Run` builds into `rhi\out\rt\` and runs; pictures and `log.txt` go to
`.local\rt_test\` (not committed). The test draws its G-buffer **in the game's conventions** (depth 0.01..1 not
reversed, target 27's normal encoding in view space, motion as previous UV minus current UV), so the passes are
exercised against the formats they will meet. Scene: a box open to the sky, red left wall, green right wall, a roof
over the back, a slanted bar, a card whose texture cuts round holes, a pane of tinted glass, a glowing box.

Results on the RTX 5090, 2560 x 1440 (19 checks, all pass):

| Check | Result |
|---|---|
| Shadows against a 256-ray reference, mean absolute difference | all pixels 0.0006; in penumbras 0.012 (one raw ray: 0.23; first denoised frame: 0.062; 8 frames: 0.020) |
| Frame-to-frame change of the denoised shadow, still scene | 0.00009 overall, 0.004 in penumbras |
| Penumbra width (10 % to 90 %) at 77, 150, 223, 287 units from the occluder | geometry 2.19, 4.29, 6.38, 8.22; reference 1.67, 3.73, 5.83, 7.66; denoised 1.47, 3.51, 5.47, 7.39 |
| Card's shadow: light let through | reference 0.326, denoised 0.324, expected from the texture 0.341; holes keep their contrast after denoising (0.467 against 0.466) |
| Glass pane's shadow colour | 0.250 0.749 0.899 for a tint of 0.25 0.75 0.90 |
| Indirect light against a 256-ray reference (relative error) | denoised 0.042, upsampled 0.042 (one raw ray: 0.93) |
| Colour bleed on the floor | by the sunlit red wall the light's red/green is 2.16 x the mid-floor's; by the green wall green/red is 1.20 x |
| Local light | bounced light under the roof 0.179 to 0.473 with the lamp on |
| Further bounces | 1.19 x the one-bounce light (bound 3.9), settled to 0.15 % between frames 120 and 160 |
| Furnace (white sky 1, every surface 0.8, no sun) | maximum 0.886 (must not exceed 1), mean 0.52 against 0.36 for one bounce |
| Moving camera, 24 frames | penumbra error 0.013 against 0.057 without history |
| Occluder jumps 70 units | darkness left behind 0.017 after one frame, 0.007 after eight (with the history clamp off: 0.360 and 0.270) |
| Eye position from `clipToWorld` | third column over its last component gives the eye exactly |

GPU time per pass (timestamp queries, mean of 60 frames): prep 0.03 ms; shadow trace 0.08 (trivial scene), temporal
0.15, atrous 3 x 0.23 to 0.25; indirect trace 0.05 (trivial scene), temporal 0.05, atrous 4 x 0.065, upsample 0.05.
Shadows 0.94 ms, indirect light 0.42 ms, everything 1.39 ms.

What the pictures show: `shadow_1spp_raw` has grainy penumbras that widen along the bar's shadow and along the
far wall's long shadow, round holes in the card's shadow, and a light blue patch where the sun comes through the
glass; `shadow_denoised` is the same picture with smooth penumbras of the same widths and the holes intact.
`gi_1spp_raw` is salt-and-pepper noise in which only the red tint on the left of the floor can be made out;
`gi_denoised_upsampled` matches `gi_reference_256spp`: red spilling from the sunlit wall across the floor, a warm
halo around the glowing box on the floor and wall, darker creases in the corners and under the bar, slightly
blotchier than the reference around the glowing box. `final` is the composite: checkered floor, coloured walls, soft
shadows, the glass as a blue pane with its blue shadow.

Not covered by the test: real scene scale and instance counts, skinned geometry, normal-mapped G-buffer normals,
jittered input, the atlas-tile path of `uvRect`, the two-device hand-over.

## 7. What `rhi\f4rhi.cpp` has to call

**As integrated (branch `integ`, 2026-12-24; compiled and run through the offline tests, not in the game).** The
calls of this section are in `rhi\f4rhi.cpp` behind `F4RHI_SOFTSHADOWS=1`, `F4RHI_GI=1` and `F4RHI_RTGLASS=1`
(all off by default; with all three off none of the data below is created and the older passes run as before).
Switches, test recipe and pass criteria: `docs\port\integration_switches.md` 3.2. What differs from the text:

- The 64-byte instance records and the per-triangle attribute pool are built beside the 16-byte records and the
  uv pool of the older passes, not in place of them.
- Instance masks: glass gets 0x04 and is non-opaque; everything else keeps 0xff (the opaque / cut-out split into
  1 and 2 is not made). The older shaders (`ao.hlsl`, `lightmask.hlsl`, `rayview.hlsl`) trace with 0xfb so that
  they never see glass.
- Surface colour at a hit is one flat value (`F4RHI_GI_ALBEDO`, 0.5), except cut-outs (their atlas tile) and glass
  (its tint). No colour table, no emissive, no local lights (`lightCount` 0), no image-space sun scale.
- Glass is recognised by blend state (source alpha, inverse source alpha) on effect-shader and lighting-shader
  geometry; tint and opacity are read at offsets taken from the source (effect material +0x58: colour +0x48,
  scale +0x84; lighting property alpha +0x80). Not compared with the game.
- The view matrix (camera cache entry +0x50), the unjittered view-projection (+0x110), the sun's colour
  (NiLight +0x12c, dimmer +0x144), the directional ambient (0x146721c30) and the interior flag (0x146721bc4) are
  read under `__try`; a failed read drops that pass for the frame and the older mask or the game's ambient is used.
- Native mode is the tested-offline target. Two-device mode runs the same code through the shared-texture path
  of the older passes and has not been run at all.
Build: add the six `dxc -T cs_6_5` lines of `rhi\rt\test\build.ps1` to `rhi\build.ps1` (headers into a folder on
the include path) and `rt\rt_passes.cpp` to the `cl` line.

Once, after the Direct3D 12 device and the depth view's size are known:

```cpp
static rtp::Passes g_rtp;
g_rtp.Init(rt.device.Get(), dv.width, dv.height, /*material textures*/ 16);
g_rtp.SetMaterialTexture(0, scene.atlas12.Get());       // cut-out atlas; 1 = the colour table when it exists
```

Every frame, inside the Direct3D 12 part of a trace pass (the body of `TracePass` :2645-2662, after
`RayViewBuild(ray)` has built the scene), in place of the draw:

```cpp
// Direct3D 11 side, before the fence signal: bring the normal and motion copies up to date, as the depth is
//   (the debug views do this through extra11/extra12 at :587; it has to happen every frame now)
// Direct3D 12 side:
Transition(dv.depth12, COMMON -> NON_PIXEL_SHADER_RESOURCE); same for extra12[0] (normals), extra12[1] (motion)
rtp::Frame f;
f.depth = dv.depth12.Get(); f.normal = extra12[0].Get(); f.motion = extra12[1].Get();
f.tlas = scene.tlasAddress;
f.instances = scene.infoBuffer->GetGPUVirtualAddress();   // must hold rtp::Instance (64 bytes) for EVERY instance, zero-initialised ones with tex = attrBase = ~0 and albedo set
f.triAttr   = scene.uvPool->GetGPUVirtualAddress();        // 4 uints a triangle for INST_UV meshes (3 coordinates + normal), 1 otherwise
f.lights    = light buffer or 0;
fill f.c (rtp::Constants):
    clipToWorld      = ray.clipToWorld (as the existing shaders get it)
    viewToWorld      = the camera's rotation, view axes in scene space (columns): to be confirmed by stage 1's normal view
    cameraPos        = the eye in scene space: (m[2], m[6], m[10]) / m[14] of clipToWorld (its third column over the last
                       component; checked in the test). It must be the centre of projection, not a point on the near plane
    worldToPrevClip, prevCameraPos = last frame's unjittered view-projection and eye, moved into this frame's
                       scene space (add last PosAdjust, subtract this one); keep them from the previous call
    depthMin         = GameDepthMin(); frame = a counter; toSun = ray.toSun; sunTanRadius = tan(radius)
    size, invSize    = RenderW(), RenderH() and their inverses
    shadowSpp = giSpp = 1; rayBias = 2; shadowRayLength = giRayLength = 1e6; giClamp = 8 or so
    sunColor, amb*   = section 4.3; flags = FLAG_SUN (outdoors) | FLAG_FEEDBACK | FLAG_AMB_GAMMA | FLAG_TEX_GAMMA
g_rtp.Begin(g.list.Get(), f);
g_rtp.Shadow(g.list.Get());            // in F4RHI_SunShadows' pass
g_rtp.Gi(g.list.Get());                // only when indirect light is on; the result is read in F4RHI_Ambient stage 2
g_rtp.End(g.list.Get());
copy g_rtp.ShadowResult() (R16G16B16A16_FLOAT, NON_PIXEL_SHADER_RESOURCE) into the shared mask texture the
    Direct3D 11 multiply pass reads (make that texture the same format, or draw it across); likewise GiResult()
set f4rhi's own descriptor heap and root signature again before any further draw on the list
```

`g_rtp.ResetHistory()` when the picture is not a continuation of the last one: the world coming into view
(the "world: in view" line), a cell change, a jump of `PosAdjust` beyond a few thousand units, a change of render
size (which needs a new `Init`).

Scene changes needed for the passes to be right (none made yet):

1. `InstanceMask`: 1 for solid, 2 for cut-outs (where `FORCE_NON_OPAQUE` is set today), 4 for glass (:1570, :1622).
   Today's `0xff` contains all three bits, so the new shaders' rays (masks 7 and 3) already hit everything: stage 1
   needs no change here. The split matters once glass is in the scene.
2. The instance record grows from 16 to 64 bytes and is written for every instance, not only cut-outs (:1573).
   With today's buffer as it is, the new shaders would read garbage for cut-outs: **stage 1 must either write the new
   record or run with `F4RHI_CUTOUTS=0`**.
3. The attribute pool gets a normal a triangle (4.2); cut-out entries go from 3 to 4 uints a triangle.
4. Glass accepted in `SceneGeometry`; `NO_DUPLICATE_ANYHIT_INVOCATION` on bottom-level geometry (the three places
   a geometry description is filled: `BuildBlas` :803, the static-mesh loop before :1521, skinned :1595).

## 8. Risks and open points

- **Nothing here has run in the game.** The first run of stage 1 tests three things at once that have only been
  read from disassembly: the decoding of target 27, the view-to-world rotation, and motion vectors being valid at the
  moment of the deferred pass (they are written by the G-buffer pass, so they should be).
- The normals are bump-mapped shading normals. Rays start along them and the plane weight in the filter uses them;
  the filter's plane tolerance is relative to allow for that, but strongly bumped surfaces may under-filter. A
  geometric normal from depth (as `ao.hlsl` derives) is the fallback.
- History is rejected on anything moving faster than the depth tolerance allows (the test assumes a static world
  for "where was this point last frame"); moving characters will be noisier than walls, not ghosted. If it shows,
  the test should use the motion vector's length to widen the tolerance.
- The history clamp trades lag against bias at the faint end of penumbras; its strength (`shadowClamp`, `giClamp`)
  has only been tuned on the test scene.
- Half-float storage of distance (10 bits of mantissa) is used only for edge tests, never for ray origins; beyond
  60,000 units it saturates.
- Two-device mode: the passes add no new waits, but they do add two texture copies a frame on the Direct3D 11
  side (normals, motion) before the fence.
- Indirect light's brightness against vanilla depends on two factors not yet pinned by a measurement: the 3 in the
  composite, and the sun colour's scale (4.3).
- Light picked at random a hit does not scale past a few tens of lights; the on-screen shortcut (4.4) is expected to
  carry interiors.
- `BSEffectShader` glass identification and the material offsets for tint and glow are from source reading.
- Memory: the passes' own textures at 2560 x 1440 are about 330 MB (eight full-resolution and eight
  half-resolution four-channel 16-bit float targets, and four two-channel ones); at 3840 x 2160 about 750 MB. Formats can be narrowed (shadows to R11G11B10, moments to
  R16G16 already) if that matters.

## 9. R10 completed offline (branch `w2-gi`, 2026-12-24)

Everything here is built, compiled into `f4rhi.dll` and exercised by `rhi\rt\test` (35 checks, all pass) and
`rhi\test_native.ps1` (112, both ways). **None of it has run in the game.** Each game-memory offset below was read
in the decompiled source (S) and, where marked B, also in the instruction bytes of an executable rebuilt at the
original addresses (`<worktrees>\cpu\f4_decomp_exe-main\.local\Fallout4_custom.exe`); none has been compared with live
memory.

### 9.1 Surface colour: the colour table

`f4rhi.cpp` `ReadSurface`, `ColorFor`, `TableService`; shader `Material()` unchanged. A 256 x 256 RGBA8 texture shared
between the devices (material texture 1), one texel a diffuse texture, keyed by the texture's name entry as the
cut-out tiles are. Each texel is drawn once by Direct3D 11 from the game's own view of the texture (`FindSrv`, the
view at `BSGraphics::Texture` +0): 16 taps of the mip that is about 4 x 4 texels, averaged as light (pow 2.2),
weighted by alpha, stored gamma-encoded. 64 new texels a frame at most; 65,536 entries, no eviction. An instance
whose texel is drawn gets `tex` = 1 and a zero-size `uvRect` on that texel; until then, and for surfaces without a
lighting-shader material or a readable view, the flat colour `F4RHI_GI_ALBEDO` (0.5). Cut-outs keep their atlas tile.
Skinned meshes keep the flat colour (their instances carry no registration data yet).

Per-instance texture + UV at the hit was considered and not built: in two-device mode the game's textures are on the
other device, and in native mode it would need the layer to hand out its Direct3D 12 resources and texture
coordinates in the pool for every mesh (16 bytes a triangle instead of 4). The test shows what the average costs:
the 256-ray reference with table colours differs from the one with the real textures by 1.3 % (a checkered floor
and a striped wall), and the red/green ratio of light on the floor by the striped wall is the same (1.122 against
1.123 times the mid-floor's).

Offsets: geometry +0x138 shader property, `BSLightingShaderProperty` vtable exe+0x30859f8 (S+B); property +0x58
material (S+B); `BSLightingShaderMaterialBase` +0x48 diffuse `NiTexture` (S+B: property virtual 57 returns
`[[this+58]+48]`); `NiTexture` +0x10 name entry, +0x38 `BSGraphics::Texture`, which may be null (S+B).
**Landscape**: `BSLightingShaderMaterialLandscape` (vtable exe+0x3096408) keeps layer 0's diffuse in the same base
field, so terrain takes its first layer's mean colour; the other layers are at +0x110[3] (count +0x10c) and are not
blended in. Shader flag 36 (two-sided, S+B) sets `RT_INST_TWOSIDED`.

### 9.2 Emissive surfaces

`BSLightingShaderProperty` +0xb8 is a **pointer** to three floats and +0xc8 the scale (S+B; a dozen functions agree:
constructor 0x1427cc880, BGSM apply 0x1427be6f0, `GeometrySetupConstantEmit` 0x14289fb40 and the prepass set-up
0x142863c20 among them). The "disagreement by 8 bytes" of section 4.2 does not exist: the other field was
`BSEffectShaderProperty`'s own external colour pointer at +0x78. The shader constant is `pow(colour x scale, 2.2)`
per channel, which is what `ReadSurface` computes (scale and product bounded; the colour is copied on the spot, never
the pointer: after `ReplaceEmitColor` 0x1427d02f0 it is not the property's memory). Flag 22 is "owns the colour's
memory" and is set by the constructor on nearly everything, so it is **not** a test for glow; the test is
colour x scale > 0 (a material with emit off gets the colour at `DAT_145c0a048`, believed black, not verified).
Glow map: flag 38 with a `BSLightingShaderMaterialGlowmap` (vtable exe+0x3095fa8), texture at +0xc0 (S+B); the
instance then carries that texture's table texel and the shader multiplies the emissive by its mean. **How the game's
shader combines the two was not read** (a multiply is assumed), and an object whose glow texel is not drawn yet
gives off nothing rather than its whole colour. `F4RHI_GI_EMISSIVE` scales it (0: off); the 600-frame log line
counts instances giving off light, which is the first thing to look at in the game.

### 9.3 Local lights

Read each frame by `ReadLights` from `ShadowSceneNode` (pointer at 0x146721b70): `BSTArray<BSLight*>` at **+0x158
(lights drawn without shadows) and +0x170 (shadow-casting lights)**, data +0, count +0x10; the lists are disjoint
(`AddQueuedLight` 0x14280f950 sorts into one of them or into the ambient list +0x188, which is left out). The cull
state is ignored (a lamp behind the camera lights what the camera sees). The game changes the lists under the
`BSSpinLock` at +0x1d0 (count at +4), once a frame in `DrawWorld::LightUpdate` 0x14284ddd0 on the render path and at
cell load; `ReadLights` writes nothing: it reads the lock's count before and after and keeps last frame's list if
the lock was held (counted in the log), everything under `__try`.

A light is taken when its `NiLight` (+0xb8) is not switched off (flags +0x108 bit 0), it is not occluded (`BSLight`
+0x17c) nor ambient (+0x171), its diffuse (+0x12c) is not negative or black, and its shape (+0x180) is 2 sphere, 3
hemisphere or 6 cone; **box lights (5) are counted and left out** (their box is at +0x60 / +0xa0; not built).
Colour: `pow(diffuse, 2.2) x fade x dimmer` (dimmer +0x144; `BSDFLightShader::SetupGeometry` 0x1428c0780), where the
fade (`BSLight` +0x10) counts only for lights in view (+0x18 == 0): the game leaves it stale when it culls. Radius
+0x138, falloff a0..a2 at `NiLight` +0x170, used as the deferred shader does: `(1 - sat(a0 + a1 sat(d/r)^a2))^2.2`,
nothing under 0.001. Cone: axis = row 0 of the world rotation (+0x70), exponent `BSLight` +0xa0, cosine of the half
angle +0xa4: `min(1, sat(1 - (1 - c)/(1 - cosOuter))^e)` (no inner angle). Hemisphere: the half space of the axis
(**I**: the game gets it from the drawn volume). Attenuation-only lights (+0x179): no N.L. Gobos are ignored.
No wrap or back light: those are the sun's alone.

**One shadow ray a hit whatever the number of lights.** `rtp::BuildLightGrid` (CPU, each frame): a grid of at most
32 x 32 x 16 cells over the lights within 6,000 units of the eye, a light listed in every cell its sphere touches
(cells doubled until the lists fit half a million entries). At a hit `LocalLights()` takes the cell's list, weighs up
to 8 of it (one from each of 8 stretches of the list) by what each would give unshadowed, draws one (three quarters
by weight, a quarter evenly, so that a bright lamp behind a wall does not take every ray) and divides by its chance.
Test, 4 / 64 / 512 lamps in the room (every fifth a spot): denoised error against a ray-to-every-light reference
3.2 %, 4.6 %, 7.2 %; trace 0.067, 0.110, 0.161 ms (a ray to every light of the cell: 0.086, 0.336, 0.756).
`F4RHI_GI_LIGHTS`: 0 none, 1 shadow-casting only, 2 all with shadow rays (default: a fill light then no longer
shines through walls), 3 all, the game's unshadowed ones without a ray (as the game draws them). At most 1,024
lights.

### 9.4 Interiors

- The sun stays off at hits in interiors (byte 0x146721bc4, written only by `BSShaderManager::SetInterior`
  0x1427d6100; it does not tell interiors that show sky: `F4RHI_GI_SUN=1` for those).
- What the game's interior ambient is: the directional ambient at 0x146721c30 (from the room's or cell's lighting
  template through `Sky::UpdateColors` 0x14064ea90), drawn by the deferred ambient pass as `amb(N) / 3` into target
  33 and `amb(R) x 0.25 x fresnel x gloss` into 34; the composite shows `albedo x 3 x target33 + target34 +
  emissive`. `F4RHI_Ambient`'s adding shader puts `traced / 3` in place of the first and scales the second by
  min(1, traced / ambient), as before. No dimmer and no sunlight scale apply to the ambient. In a closed room the
  traced light is then lamps, glow and their bounces only; misses (gaps, unloaded geometry) return the cell's
  ambient, and hits that have no light from last frame get `F4RHI_GI_FLOOR` of it (default now 0.25 indoors, was
  0.5, since lamps and glow are there).
- **Last frame's lit picture** (`RT_FLAG_LIT`, `F4RHI_GI_LIT=1`): a hit that was on screen last frame (same test as
  the feedback path) returns `emissive + albedo x 3 x target33(last frame)` and costs no ray: every light the game
  drew with its own shadows and gobos, plus the indirect light, so each frame adds a bounce. Off-screen hits are lit
  explicitly (9.3). The copy is made at Present (`RtNextEndOfFrame`, from `F4RHI_Frame`): there is **no hook after
  all deferred lights** (the game draws its local lights after the ambient stage: `DeferredLightsImpl` 0x1428529b0
  steps 8 and 9), and whether target 33 still holds the frame's light at Present has to be seen in the game, which
  is why the switch is off by default. Without it on-screen hits are lit explicitly and take last frame's indirect
  light, which the test shows to give the same light. Test: the closed room's light with the lit picture is within
  0.04 % of lighting every hit again, all bounces are 1.77 x one bounce (bound 4), settled to 0.9 % between frames
  200 and 300, 0.09 % change frame to frame.
- **Leaks.** Ray starts are offset along the G-buffer normal by `rayBias x min(1 + distance x 0.002, biasMax)`
  (2 units, cap `F4RHI_RTBIASMAX` 16: the growth is for the depth buffer's coarseness far away and was uncapped);
  shadow rays to a lamp stop 16 units short of it (a quarter of the distance if nearer), so a lamp closer than that
  behind a wall would leak; the on-screen test rejects the far side of a thin wall by its normal; the filters weigh
  by plane and normal. Test: a lamp of six times the room lamp's strength 46 units behind an 8-unit wall adds
  0.000 % to the room's reference light (it would add 221 % without the wall); after one-light sampling and
  denoising the pictures with and without it differ by 0.6 % (worst 16 x 16 block 3.1 %), which is noise from the
  rays spent on it. `F4RHI_GI_BACKFACE=1` makes a ray that meets the back of a one-sided surface see darkness
  (the view from outside the world); off by default because the triangle winding the game uses has not been seen,
  and with the wrong sense everything would go dark.

### 9.5 Sun: back-facing surfaces, scale, GGX

- The game's sun shader lights surfaces facing away (`docs\lighting_model.md` 297-300): `back = albedo x albedo.a x
  sat(-N.L)` and a wrap term with `k = target30.z x 100`; that is the G-buffer's marking (albedo alpha and target
  30's third channel), not a flag bit, and local lights have neither. `rt_shadow.hlsl` used to write 0 there, which
  removed both. With `RT_FLAG_BACKSUN` (default with `F4RHI_SOFTSHADOWS`; `F4RHI_BACKSUN=0` restores the old
  behaviour) the ray starts on the **sunward** side of such a pixel: a thin sheet gets the sun its front gets, a
  solid body still shadows itself, and where the game's shader has no back term the mask multiplies nothing. Test:
  the card seen from behind 0.000 -> 1.000; the solid bar's pixels 0.705 either way. Cost: a ray for pixels that had
  none.
- **Changed 2026-12-26:** a single sheet let the sun through to its back whatever it was made of, walls included (the
  game's walls often are one sheet, and their materials carry back-light too: albedo x albedo, so a yellow wall's shaded
  side leaned to orange). The ray now starts on the side the pixel is seen from and passes over cut-outs alone (and what
  `F4RHI_RTTRANSMIT` calls thin) for its first stretch; anything solid stops it, as in the game's shadow map.
  `F4RHI_BACKSUN=2` (`RT_FLAG_BACK_SHEETS`) is the older way. Test: the back of the red wall 0.0000, with the flag 1.000.
- **The colour of bounced light** (`F4RHI_GI_COLOUR`, percent, 50, live; "Bounced light colour" in the menu). The game
  lights what the sun does not reach with its ambient, outdoors a blue sky. Traced bounces are as bright there (measured
  at one wall 0.139 against 0.145) but white, or the colour of what they come from, so shaded paint shows its own hue:
  green / red of the light on an ochre wall 0.95 against the ambient's 1.61. Below 100 % the colour of the surface a ray
  hits is drawn towards its grey (`Thrown`) and the sun's part of the light there towards the ambient's hue at the same
  luminance (`SunTint`, `rt_gi.hlsl`). Lamps, fires and glowing things keep theirs. 100: true to the light; 0: the
  game's hue in the shade. Test (`rt_test`): at 0 the light on the floor has the ambient's red / green within 5 % beside
  the red wall too, and 0.985 to 0.995 of the luminance.
- Sun colour at hits = `pow(diffuse, 2.2) x dimmer x sunlightScale`, the last from the image-space manager
  (pointer at 0x1467220e8, +0x98; applied by the shader to the sun only, not to local lights or the ambient). Units:
  every light shader writes light / 3 and the composite multiplies by 3, so no other factor. `F4RHI_GI_SUNSCALE`
  remains as a look control.
- `F4RHI_GGX=1`: the replacement shaders keep the units (`a x C` for a surface facing the light, / 3 in target 33,
  `docs\port\lighting_ggx.md` 233-246) and scale diffuse by their energy coupling, so direct light is slightly lower
  than the hits assume; the lit picture carries whatever the shaders wrote. Nothing structural changes.

### 9.6 Denoiser changes

- **Moving things.** Where the motion vector differs from what a still surface would have by more than 0.75 pixel,
  the history's distance test is relaxed to 10 % (it assumed a still world and dropped the history of anything moving
  toward or away from the camera). Test: the bar moving 9 units a frame keeps 21.2 frames of history against 10.8.
- **Lights that change.** One ray a pixel is too noisy for the neighbourhood clamp, so a lamp switched off lingered
  for the whole 48-frame history (23 % of its light left after 16 frames). The indirect light's temporal pass now
  compares the 5 x 5 mean of this frame's samples with the 5 x 5 mean of the history and moves the history by what
  exceeds `giClamp` (4) standard errors. After: 45 % at 4 frames, 18 % at 8, 4.8 % at 16, 0.5 % at 64; still-view
  error went from 4.2 % to 4.0 % outdoors and 6.1 % to 4.6 % in the interior.
- One or two rays: interior error 4.6 % at one ray, 3.9 % at two (raw one-ray 89 %). ReSTIR was not built: the
  simple accumulation meets the reference in the interior scene; the noisiest case is hundreds of lights (7.2 %).

### 9.7 Test results (RTX 5090; the machine was shared with other work, times vary by a quarter between runs)

| | 2560 x 1440 | 3840 x 2160 |
|---|---|---|
| prep | 0.03 ms | 0.06 |
| shadows: trace / temporal / 3 atrous | 0.07-0.11 / 0.12 / 0.60 | 0.15-0.25 / 0.27 / 1.8-1.9 |
| indirect: trace, open box | 0.06 | 0.14 |
| indirect: trace, interior with 64 lamps: lit picture / lighting every hit / 2 rays | 0.14 / 0.21 / 0.31 | 0.33 / 0.40 / 0.55 |
| indirect: temporal / 4 atrous / upsample | 0.05 / 0.22 / 0.04 | 0.12 / 0.50 / 0.09 |
| all passes, interior | 1.33 ms | 3.55 ms |

The traces are of a dozen boxes and say nothing about the game's scene; the denoiser's times do not depend on it.

Pictures (`.local\rt_test\`): `interior_gi_denoised` matches `interior_gi_reference_256spp` (warm light from the
lamp on the ceiling, a green pool round the glowing box on floor and wall, red on the floor by the striped wall,
daylight spilling in at the doorway, the thin wall on the right evenly lit with no bright seam at its foot), a little
blotchier in the green; `interior_final` is the composite; `interior_lamp_off_frame8` shows the room mid-fade,
blotchy; `interior_512_lights_denoised` is saturated at the picture's gain.

### 9.8 Not verified, and risks

- Every offset above in live memory; the lists' stability while read (a torn read is caught only by the lock count
  and `__try`).
- That emit colours are black on things that do not glow, and the glow map's combination.
- Target 33 at Present (9.4), the triangle winding (9.4), hemisphere and box lights, gobos.
- The table's draw from the game's texture views in native mode (the cut-out atlas uses the same route and has run
  in two-device mode only).
- Brightness indoors against vanilla: the floor, `F4RHI_GI_LIGHTS`, and whether unshadowed fill lights now double
  the bounce are look decisions.
- Per registration `ReadSurface` adds a pointer walk and a shared-lock lookup on the registering threads (only with
  `F4RHI_GI=1`); not measured.
- Two-device mode is untested as before.

## Cut-out textures: drawn anew, and a fine mask (0.9.0)

Found with the Vault Boy 101 collection (517 mods, 2027-01-01).

- A tile of the atlas and an entry of the colour table were drawn once, at first sight, and keyed by the texture's name entry. The game puts another view in the texture's place when the large one has loaded; the tile kept the stand-in. `Scene::TexSeen` remembers the view a tile was drawn from. It is drawn again 2 and 10 seconds later, and whenever the view has changed (looked at every 32 to 47 frames). In two places of the collection 231 tiles and 947 colours came from another texture than at first; in Sanctuary without mods 0 and 6. `F4RHI_TILEAGAIN=0`: as before.
- The registering threads hold scene.lock shared on the usual path: they only ask `TileDue` there; `TileFor` writes with the lock to itself. (A first version wrote under the shared lock: a view released twice, crash while loading.)
- The fine mask: 32 x 32 tiles of 64 x 128 texels, each texel 8 x 4 yes-or-no bits, 32 MB, g_matTex 5, drawn with the atlas tile. `CutBit` in rt_common.hlsli, RT_INST_MASK. `Material` returns 0 at a hole without reading the colour. `F4RHI_CUTMASK=0`, console `rttune 524288`: the coarse tiles. The smaller mips of some texture mods are all but solid (NFMossVines01_d: the vine over Concord's road cast the shadow of its bare polygons), so the mask reads the first mip. Instances are written in two places, RayViewBuild and FillChunk (hitch/scene_jobs.inl, the one that runs in play): a new flag belongs in both. Cost at 1440p Quality: Sanctuary without mods 9.46 against 9.59 ms, Concord with the collection 13.7 against 13.5, its pine forest in Sanctuary 19.6 against 18.9 (light goes through the gaps now, and the rays with it). The tiles' own alpha now keeps the share of the texture that passes the test (`F4RHI_CUTCOVER=0`: plain average).
- Tests: `shot picksunNAME` with F4RHI_PICK="x,y;..." lists what lies between a point of the picture and the sun and saves both sheets as pictures; `env F4RHI_SKIPLOG=DISTANCE,REASON` names what the ray scene leaves out.

