# Afterglow as an F4SE plugin

Afterglow is one plugin for the [Fallout 4 Script Extender](https://f4se.silverlock.org) (F4SE). `Fallout4.exe` is not replaced or
edited: the changes are made in memory each time the game starts, and are gone when the plugin is.

## Needs

- Fallout 4 **1.10.163** with **F4SE 0.6.23**, or Fallout 4 **1.11.240** with **F4SE 0.7.9**. One DLL serves both. On any other
  version the plugin declines to load, and `f4se.log` says so. (Releases up to 0.2.0-beta: 1.10.163 only.)
- A graphics card with DXR 1.1 for the ray tracing.

## Install

| File | Where |
|---|---|
| `Afterglow.dll` | `Data\F4SE\Plugins\` |
| the graphics card maker's files: `amd_fidelityfx_*.dll` (AMD FSR, any card), `nvngx_dlss*.dll` (NVIDIA DLSS, RTX cards), `libxess.dll`, `libxess_fg.dll`, `libxell.dll` (Intel XeSS upscaling, frame generation and low latency, any card) | `Data\F4SE\Plugins\Afterglow\` |

`plugin/package.sh` makes an archive for a mod manager, one for each game version. An RTX card uses DLSS, an Intel card XeSS, every other card FSR.
F10 > *Upscaler* picks another one: FSR and XeSS run on cards of every maker. XeSS needs Microsoft's Visual C++ runtime 14.40 or newer. If the runtime or Intel's file is missing, FSR is used. DLSS frame generation needs an RTX 40 or newer; Intel cards use XeSS's, all others FSR's. F10 > *Frame generation by* picks another one.
NVIDIA Reflex needs no file of its own: it is part of the display driver (from Afterglow 0.6.0 on; *Low latency* in the settings). AMD's, NVIDIA's and Intel's files are in the download, so there is nothing else to fetch. Start the game with `f4se_loader.exe`. To remove Afterglow, delete the DLL and the folder.

Everything the plugin writes is in `Data\F4SE\Plugins\Afterglow\`: `Afterglow.ini` (the settings, changed in the game under
Settings > Display), `Afterglow.log`, and the caches. The optional `f4rhi_grass.bin` and `f4rhi_shaders.bin` go there too.

## Two common questions

**The picture looks washed out.** F10 > *Colour*: *Picture contrast* 30 to 50 is a good start; brightness and saturation are beside it. Menus are not changed.

**The game ends without a message, or the log says `memory: SHORT`.** Windows ran out of memory it can promise (RAM and page file together). Let Windows manage the
page file (System > Advanced system settings > Performance > Advanced > Virtual memory > *Automatically manage*), or make it larger, and leave room on that drive.

## Neural rendering (DLSS 5), experimental

Off by default. Everything is in the download except NVIDIA's `nvngx_dlssnr.dll` (version 310.9.16), which you add yourself:
`Data\F4SE\Plugins\Afterglow\nvngx_dlssnr.dll`. Then F10 > Neural Rendering. The steps, the supported cards and what to do when it does not work:
`NEURAL RENDERING - SETUP.txt` beside this file. **Path tracing** (F10 > Path Tracing) is experimental too, and needs no extra file.

## With other mods

Mods made of game files (textures, meshes, `.esp`, `.esl`, `.esm`) are not touched by any of this. For other F4SE plugins:

- Afterglow hooks the game at the places listed in [`sites.txt`](sites.txt) (about 120; for 1.11.240 [`sites_240.txt`](sites_240.txt)): some at the start of a function, some at one call or
  instruction inside. The game's own functions keep running, so other plugins' hooks on them and on what they call keep working.
- Before a place is touched, the game's code there is compared with a checksum. If another plugin changed it first, a hook at the start of a
  function or on a call is chained (both run); any other place is left alone together with the rest of its group, and that one feature is off.
- `Afterglow.log` names every such place (`plugin:`, `compatibility:`). Please report those.
- To find out whether Afterglow is at fault, single groups can be left out: the environment variable `AFTERGLOW_HOOKS_OFF=lights,packets`.
- **[Fallout 4 Community Shaders](https://www.nexusmods.com/fallout4/mods/109442) (0.6.0) works beside Afterglow, from 0.5.0 on.** Where both do the same
  thing, Community Shaders wins: see [below](#fallout-4-community-shaders).
- **High FPS Physics Fix** does the same as Afterglow's game speed fix. When its `HighFPSPhysicsFix.dll` is installed, Afterglow leaves the game's
  timing to it by itself (from 0.6.0 on). *Settings > Display > Game speed fix* (Auto, On, Off; after a restart) changes that. Choose Off only
  with that mod installed: without either, speed and physics go wrong at high frame rates.
- **[Addictol](https://www.nexusmods.com/fallout4/mods/84214) works beside Afterglow** (tested: 1.9.0 with its own settings, both game versions). The
  [adjusted settings](https://www.nexusmods.com/fallout4/mods/79804) for it and High FPS Physics Fix (1.6.0, "117 FPS") work too. Their
  `FixCPUThreads=false` for High FPS Physics Fix made loading about three times as long on the test machine, with Afterglow's features off as well; if loading is slow, set it to `true`
  in `HighFPSPhysicsFix_custom.ini`.
- Vertical sync, which High FPS Physics Fix switches on by default, is left out while Afterglow generates pictures: they are paced below the
  display's rate already, and a wait for each of them would cost half the frame rate (from 0.6.0 on).
- **Draw Calls Reducer** runs beside Afterglow on both game versions; nothing was missing from the picture. Do not expect more frames from it here: in
  Diamond City the frame rate stayed the same. Afterglow traces the sun's shadows, which is much of what that mod saves.
- ENB and ReShade replace the game's Direct3D 11, which Afterglow draws through Direct3D 12. They are untested and are not expected to work.
  Other mods that change the renderer (upscalers, frame generation, ray tracing) do the same job: use one of them.

### Mod Organizer 2 and Root Builder

Install Afterglow like any other mod: its archive holds an `F4SE` folder, which belongs in `Data`. Nothing of it goes into a `Root` folder, and
[Root Builder](https://kezyma.github.io/#/rootbuilder) leaves it alone. (This follows from Root Builder's rules; the two were not run together here.)

F4SE is another matter: its `f4se_loader.exe` and `f4se_*.dll` must reach the game's folder, or no F4SE plugin loads.

1. In F4SE's mod these files are in a folder named `Root`, with `Scripts` beside it. A folder `Data` inside `Root` makes Root Builder ignore the mod.
2. The game is started through Mod Organizer with `f4se_loader.exe`. On Linux, Root Builder's *Build* has to be pressed by hand before.
3. To check: `Documents\My Games\Fallout4\F4SE\f4se.log` must be new and name `Afterglow.dll`. If it is old or missing, F4SE did not start.
   Putting F4SE's files into the game's folder by hand always works.
4. After a game update, delete and make Root Builder's backup and cache again; otherwise it can bring back the old game files.
5. Game version 1.10.163, and `f4se.log` names no plugin at all: in Mod Organizer's list of programs, give F4SE the argument `-forcesteamloader`.
   Without it F4SE looked for its plugins before Mod Organizer's folders were there (seen with Mod Organizer 2.5.2 on Linux); 1.11.240 did not need it.

Tested with Mod Organizer 2.5.2 and both game versions. The first start prepares the shaders into `overwrite`; that file can grow to about 1.2 GB.

`Afterglow.log` is then in Mod Organizer's `overwrite` folder; `Documents\My Games\Fallout4\F4SE\Afterglow.log` says where.

### Fallout 4 Community Shaders

Nothing needs to be set. When the game starts, Afterglow reads which features are switched on in Community Shaders and steps aside for
them. Its own choices for those are held off for that session and are not shown in the game's settings; they come back when the feature is
switched off again or the mod is removed.

| On in Community Shaders | Afterglow leaves to it |
|---|---|
| Shader Fixes only (as it is installed) | nothing |
| Screen Space GI | indirect light, ambient occlusion |
| Skylighting | indirect light, sunbeams (the game's own come back) |
| Image Based Lighting | indirect light |
| Volumetric Shadows | sunbeams (the game's own come back) |
| Screen Space Shadows | contact shadows |
| Light Limit Fix | lamp shadows |
| Vanilla PBR | GGX lighting, metal surfaces, reflections |
| True PBR (development builds after 0.6.0; tested with 0.6.1-dev.373) | GGX lighting, metal surfaces, reflections, realistic skin and hair, lamp light and its ray-traced shadows |
| Hair Specular, Skin (after 0.6.0) | realistic hair, realistic skin |
| Wetness Effects (after 0.6.0) | wet ground and puddles |
| Dynamic Cubemaps | reflections |
| Subsurface Scattering | realistic skin |
| Water Effects, Unified Water | better water: reflections, waves, foam, depth |
| Performance Overlay | the frame counter |
| **Upscaling, Frame Generation, HDR Display, RenderDoc** | **the whole renderer** |

The last row: these need the graphics card's Direct3D 11 device to themselves, so with any of them on there is no ray tracing, no better
water and no upscaling from Afterglow. Only its repairs of the game's speed at high frame rates stay. For ray tracing together with
upscaling, leave those four off and use Afterglow's own Upscaling and Frame generation.

**No feature can be switched on?** Community Shaders shows its settings only through [Dear Modding UI](https://www.nexusmods.com/fallout4/mods/108874),
a mod of its own; without it nothing opens. With it: End, *Community Shaders > Advanced > Load on startup*, tick the feature, restart the game. All
20 features outside the last row were tested together with Afterglow, on both game versions.

`Afterglow.log` says what was found: the lines begin with `community shaders:`. How it works: [`docs/port/community_shaders.md`](../docs/port/community_shaders.md).

### Atmospheric Rendering Overhaul (ARO)

Nothing needs to be set. When `AtmosphereP0.dll` is installed, Afterglow leaves clouds, cloud shadows, rainbow, sunbeams, light in the air, fog, bounced light
and water to it for that session, and keeps sun shadows, lamps, reflections on metal, skin, wet ground, upscaling and frame generation. `Afterglow.log` says so
in a line that begins with `other mods:`. Tested outdoors by day with r1.0M1-beta on game version 1.10.163, the only one ARO supports.

### Another mod's upscaler

Set Afterglow's own Upscaling to Off (F10); two upscalers at once do not work. Tested with "FSR3 DLSS XeSS - Upscaling" 1.5.3 with FSR.

## How it is made

`sites.txt` lists the places; `sites.py <your Fallout4.exe>` measures them (length, checksum) into `sites.inc`, which holds no bytes of the
game. `hooks.cpp` puts a jump there when F4SE loads the plugin, and `patches*.cpp/.inl` is what runs. The renderer (`rhi/`) is linked into the
same DLL. Build: [`devtools/linux/README.md`](../devtools/linux/README.md).

Nothing under `src/` (the decompiled game) is compiled into the DLL.

DLSS is by NVIDIA (NVIDIA RTX™, NVIDIA DLSS SDK; `LICENSE-NVIDIA-DLSS.txt`; NvAPI for Reflex, MIT licence, `LICENSE-NVIDIA-NvAPI.txt`), FSR by AMD (`LICENSE-AMD-FidelityFX.md`), XeSS and
XeLL by Intel (`LICENSE-Intel-XeSS.txt`). Afterglow is not sponsored or endorsed by any of them.
