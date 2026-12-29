# Afterglow as an F4SE plugin

Afterglow is one plugin for the [Fallout 4 Script Extender](https://f4se.silverlock.org) (F4SE). `Fallout4.exe` is not replaced or
edited: the changes are made in memory each time the game starts, and are gone when the plugin is.

## Needs

- Fallout 4 **1.10.163** with **F4SE 0.6.23**, or Fallout 4 **1.11.240** (Steam) with **F4SE 0.7.9**. One DLL serves both. On any other
  version the plugin declines to load, and `f4se.log` says so. (Releases up to 0.2.0-beta: 1.10.163 only.)
- A graphics card with DXR 1.1 for the ray tracing.

## Install

| File | Where |
|---|---|
| `Afterglow.dll` | `Data\F4SE\Plugins\` |
| the graphics card maker's files: `amd_fidelityfx_*.dll` (AMD FSR, any card), `nvngx_dlss*.dll` (NVIDIA DLSS, RTX cards), `libxell.dll` (Intel) | `Data\F4SE\Plugins\Afterglow\` |

`plugin/package.sh` makes an archive for a mod manager, one for each game version. An RTX card uses DLSS, every other card FSR;
`F4RHI_UPSCALER=fsr` in `Afterglow.ini` picks FSR on an RTX card too. DLSS frame generation needs an RTX 40 or newer; other cards use FSR's.
NVIDIA Reflex is not in the builds. `get-gpu-files.sh <game>/Data/F4SE/Plugins/Afterglow` fetches the maker's files
(Linux). Start the game with `f4se_loader.exe`. To remove Afterglow, delete the DLL and the folder.

Everything the plugin writes is in `Data\F4SE\Plugins\Afterglow\`: `Afterglow.ini` (the settings, changed in the game under
Settings > Display), `Afterglow.log`, and the caches. The optional `f4rhi_grass.bin` and `f4rhi_shaders.bin` go there too.

## With other mods

Mods made of game files (textures, meshes, `.esp`, `.esl`, `.esm`) are not touched by any of this. For other F4SE plugins:

- Afterglow hooks the game at the 110 places listed in [`sites.txt`](sites.txt) (113 in 1.11.240, [`sites_240.txt`](sites_240.txt)): some at the start of a function, some at one call or
  instruction inside. The game's own functions keep running, so other plugins' hooks on them and on what they call keep working.
- Before a place is touched, the game's code there is compared with a checksum. If another plugin changed it first, a hook at the start of a
  function or on a call is chained (both run); any other place is left alone together with the rest of its group, and that one feature is off.
- `Afterglow.log` names every such place (`plugin:`, `compatibility:`). Please report those.
- To find out whether Afterglow is at fault, single groups can be left out: the environment variable `AFTERGLOW_HOOKS_OFF=lights,packets`.
- ENB and ReShade replace the game's Direct3D 11, which Afterglow draws through Direct3D 12. They are untested and are not expected to work.
  Other mods that change the renderer (upscalers, frame generation, ray tracing) do the same job: use one of them.

## How it is made

`sites.txt` lists the places; `sites.py <your Fallout4.exe>` measures them (length, checksum) into `sites.inc`, which holds no bytes of the
game. `hooks.cpp` puts a jump there when F4SE loads the plugin, and `patches*.cpp/.inl` is what runs. The renderer (`rhi/`) is linked into the
same DLL. Build: [`devtools/linux/README.md`](../devtools/linux/README.md).

Nothing under `src/` (the decompiled game) is compiled into the DLL.

DLSS is by NVIDIA (NVIDIA RTX™, NVIDIA DLSS SDK; `LICENSE-NVIDIA-DLSS.txt`), FSR by AMD (`LICENSE-AMD-FidelityFX.md`). Afterglow is not sponsored or
endorsed by either.
