# Afterglow as an F4SE plugin

Afterglow is one plugin for the [Fallout 4 Script Extender](https://f4se.silverlock.org) (F4SE). `Fallout4.exe` is not replaced or
edited: the changes are made in memory each time the game starts, and are gone when the plugin is.

## Needs

- Fallout 4 **1.10.163**. On any other version the plugin declines to load, and `f4se.log` says so.
- **F4SE 0.6.23**, the version for that game.
- A graphics card with DXR 1.1 for the ray tracing.

## Install

| File | Where |
|---|---|
| `Afterglow.dll` | `Data\F4SE\Plugins\` |
| the graphics card maker's files: `amd_fidelityfx_*.dll` (AMD FSR, any card), `libxell.dll` (Intel) | `Data\F4SE\Plugins\Afterglow\` |

`plugin/package.sh` makes an archive for a mod manager. `get-gpu-files.sh <game>/Data/F4SE/Plugins/Afterglow` fetches the maker's files
(Linux). Start the game with `f4se_loader.exe`. To remove Afterglow, delete the DLL and the folder.

Everything the plugin writes is in `Data\F4SE\Plugins\Afterglow\`: `Afterglow.ini` (the settings, changed in the game under
Settings > Display), `Afterglow.log`, and the caches. The optional `f4rhi_grass.bin` and `f4rhi_shaders.bin` go there too.

## With other mods

Mods made of game files (textures, meshes, `.esp`, `.esl`, `.esm`) are not touched by any of this. For other F4SE plugins:

- Afterglow replaces the 59 game functions listed in [`functions.txt`](functions.txt). None of them is an address F4SE itself uses.
- A plugin that hooks the start of one of them *after* Afterglow works: it is called first, then Afterglow.
- A plugin that hooked one *before* Afterglow, or that changes code inside one, loses that change. `Afterglow.log` names the
  address in both cases (`already changed`, `compatibility:`). Please report those.
- Calls out of the replaced functions go to the game's own functions, so hooks on those keep working.
- ENB and ReShade replace the game's Direct3D 11, which Afterglow draws through Direct3D 12. They are untested and are not expected to work.
  Other mods that change the renderer (upscalers, frame generation, ray tracing) do the same job: use one of them.

## How it is made

`game_code.py` takes our versions of those functions from `src/`, compiles each with clang, and turns every name of the game they use into an
entry of a table of offsets. `main.cpp` fills the table in when F4SE loads the plugin and writes a five-byte jump at the start of each
function. The renderer (`rhi/`) is linked into the same DLL. Build: [`devtools/linux/README.md`](../devtools/linux/README.md).

The built DLL contains code compiled from the decompiled game. Treat it like the rebuilt program before it: for your own machine only.
