<p align="center"><img src="docs/images/banner.jpg" alt="Afterglow: Fallout 4, brought into the modern era" width="100%"></p>

<h1 align="center">Afterglow</h1>

<p align="center">
An ongoing modernisation of Fallout 4 (PC, 1.10.163): ray-traced lighting, frame generation, low latency<br>and fixes for running at high frame rates.
</p>

<p align="center">
<a href="#roadmap"><img alt="status: work in progress" src="https://img.shields.io/badge/status-work%20in%20progress-E8A33D?style=flat-square"></a>
<a href="#requirements"><img alt="game: Fallout 4 1.10.163" src="https://img.shields.io/badge/game-Fallout%204%201.10.163-3B6EA5?style=flat-square"></a>
<a href="#how-it-works"><img alt="renderer: Direct3D 12 + DXR 1.1" src="https://img.shields.io/badge/renderer-Direct3D%2012%20+%20DXR%201.1-3B6EA5?style=flat-square"></a>
<a href="#licence"><img alt="licence: MIT and CC0" src="https://img.shields.io/badge/licence-MIT%20and%20CC0-4C9A5B?style=flat-square"></a>
</p>

<p align="center">
<a href="#side-by-side"><b>Comparison</b></a> &nbsp;·&nbsp;
<a href="#features"><b>Features</b></a> &nbsp;·&nbsp;
<a href="#performance"><b>Performance</b></a> &nbsp;·&nbsp;
<a href="#getting-started"><b>Getting started</b></a> &nbsp;·&nbsp;
<a href="#troubleshooting"><b>Troubleshooting</b></a> &nbsp;·&nbsp;
<a href="#credits"><b>Credits</b></a>
</p>

> [!IMPORTANT]
> **Work in progress, source only:** there are no game files or finished downloads here, and you need your own copy of
> the game.

> [!NOTE]
> **Built on the work of others.** Afterglow continues
> [theSchizz92/Fallout4-RT](https://github.com/theSchizz92/Fallout4-RT), which made the Direct3D 12 renderer and the ray
> tracing, on top of [momusdigital/f4_decomp](https://github.com/momusdigital/f4_decomp), the decompilation of the game.
> Neither project is responsible for the changes made here. See [Credits](#credits) and [Licence](#licence).

## Side by side

<p align="center"><a href="https://github.com/local-ai-demon/afterglow/releases/download/comparison-video-1/afterglow-comparison.mp4"><img src="docs/images/comparison_preview.webp" alt="The same walk through Boston: vanilla on the left, Afterglow on the right" width="100%"></a></p>

<p align="center"><b><a href="https://github.com/local-ai-demon/afterglow/releases/download/comparison-video-1/afterglow-comparison.mp4">Watch the full video</a></b><br><sub>81 seconds, 1440p, 79 MB. Vanilla on the left, Afterglow on the right. <a href="docs/images/afterglow_comparison.jpg">Still picture</a></sub></p>

The same 70-second walk through Boston. Averages:

| | FPS | FPS with frame generation | Latency |
|---|---|---|---|
| **3840 x 2160** | | | |
| Vanilla (Direct3D 11, TAA, native 4K) | 163 | - | 7.7 ms |
| Afterglow, ray-traced lighting (FSR, 1440p to 4K) | 67 | **134** | 31.0 ms |
| **2560 x 1440** | | | |
| Vanilla (Direct3D 11, TAA) | 158 | - | 7.0 ms |
| Afterglow, ray-traced lighting | 115 | **230** | 16.8 ms |
| Afterglow, with extra bounces and reflections | 100 | **200** | 21.9 ms |

<sub>Radeon RX 7900 XTX, Core i9-13900KF, Linux with Proton. Afterglow uses FSR 4 upscaling (Quality), FSR frame generation and
Anti-Lag 2 here. Latency is the time from the start of a frame, when input is read, to the finished picture, without mouse and
monitor: ray tracing and frame generation both add to it. The vanilla side also has the game speed and loading fixes, so that the
two walks match. One run each, characters frozen, nothing recorded: recording costs frame rate, so the numbers in the 1440p video
above, measured while it was recorded, are 7 to 15% lower. Measured before volumetric smoke was added.</sub>

## Features

What Afterglow adds so far:

| Area | What it does |
|---|---|
| **Lighting** | ReSTIR indirect light, extra light bounces and ray-traced reflections with much less noise. |
| **Volumetric smoke** | Smoke from fires has depth and is lit by ray-traced sunlight and by the fire. Its own toggle in Settings > Display. [How it works](docs/port/smoke.md) |
| **Shade sliders** | "Bounced light strength" and "Shade brightness" set how dark shaded streets are, while playing. |
| **Smoother frames** | Scene building off the main thread, steadier shadows and a video memory limit, from Fallout4-RT 1.2. |
| **Frame generation** | AMD FSR, or NVIDIA DLSS on RTX 40 and newer when the build includes NVIDIA's SDK. Output is held just under the display's refresh rate. |
| **Low latency** | AMD Anti-Lag 2, NVIDIA Reflex (needs NVIDIA's SDK in the build) or Intel XeLL, by graphics card. |
| **Settings** | Frame generation and low latency are both toggles in the game's own Settings > Display and switch while playing. |
| **High frame rates** | Game speed and jump height no longer change with the frame rate. |
| **Card setup** | [`tools/get-gpu-files.sh`](tools/get-gpu-files.sh) finds the graphics card (Linux) and fetches the files its maker publishes for it. |

![The same fire with flat smoke (left) and volumetric smoke (right), by day and at night](docs/images/smoke.jpg)

### Roadmap

- [x] Ray-traced lighting
- [x] Frame generation and low latency
- [x] Volumetric smoke
- [ ] Volumetric explosions
- [ ] Better water
- [ ] Fewer loading screens
- [ ] 4K textures

> [!WARNING]
> **Tested on one machine only:** Radeon RX 7900 XTX, Linux with Proton. The NVIDIA and Intel paths have not been run on
> those cards.

> [!NOTE]
> The rest of this page comes from the base project; its frame rates were measured before Afterglow's changes.

## Performance

### Ray tracing off and on

Radeon RX 7900 XTX, Core i9-13900KF, Linux with Proton, 2560 x 1440. Average frames a second:

| View | RT off | RT off + FSR | RT on | RT on + FSR |
|---|---|---|---|---|
| Diamond City market, night | 137 | 133 | 49 | **84** |
| The Prydwen, main deck | 242 | 237 | 116 | **150** |
| Faneuil Hall street, day | 108 | 104 | 103 | **124** |
| Faneuil Hall courtyard, day | 127 | 131 | 95 | **145** |
| The Third Rail entrance, Goodneighbor | 573 | 545 | 152 | **227** |

FSR is the Quality mode (drawn at 1707 x 960); without it the game is drawn at full size. Each number is the average of two runs
of 8 seconds with a still camera and no frame cap; the two differed by 10% at most. Expect less in motion and in fights. With ray tracing
off the graphics card is not the limit in these views, so FSR gains little or nothing. "RT off" is this renderer with its ray tracing switched off,
not the original game.

### Gallery

Left: ray tracing off. Right: on, at the default settings. Both with FSR Quality. FSR Ray Regeneration is not shown: it needs an
RDNA 4 card and has never been run.

**Diamond City market, night**

![Diamond City market, night: ray tracing off (left) and on (right)](docs/images/rt_market.jpg)

**The Prydwen, main deck**

![The Prydwen, main deck: ray tracing off (left) and on (right)](docs/images/rt_prydwen.jpg)

<details>
<summary><b>Three more views: Faneuil Hall street, Faneuil Hall courtyard and the Third Rail</b></summary>
<br>

**Faneuil Hall street, day**

![Faneuil Hall street, day: ray tracing off (left) and on (right)](docs/images/rt_street.jpg)

**Faneuil Hall courtyard, day**

![Faneuil Hall courtyard, day: ray tracing off (left) and on (right)](docs/images/rt_square.jpg)

**The Third Rail entrance, Goodneighbor**

![The Third Rail entrance, Goodneighbor: ray tracing off (left) and on (right)](docs/images/rt_rail.jpg)

</details>

<sub>Screenshots are of Fallout 4, a game by Bethesda; all rights in it are its owners'.</sub>

### RDNA 4

<details>
<summary><b>What to expect on RDNA 4 (an estimate, not a measurement)</b></summary>
<br>

RDNA 4 cards (Radeon RX 9000) have faster ray tracing hardware than RDNA 3 and can run AMD's FSR Ray Regeneration, a denoiser RDNA 3
cards cannot use. **This project has not been run on one.** Estimated averages for a Radeon RX 9070 XT, same settings, RT on + FSR:

| View | RX 7900 XTX, measured | RX 9070 XT, estimated |
|---|---|---|
| Diamond City market, night | 84 | 85 to 105 |
| The Prydwen, main deck | 150 | 150 to 170 |
| Faneuil Hall street, day | 124 | 125 to 140 |
| Faneuil Hall courtyard, day | 145 | 145 to 175 |
| The Third Rail entrance, Goodneighbor | 227 | 225 to 265 |

That is from about the same speed to about 25% faster than the RX 7900 XTX, with the most to gain where ray tracing takes most of the frame. It is
worked out from the time the RX 7900 XTX spent on ray tracing in each view, taking the RX 9070 XT as 5% to 35% faster in that part and 0% to 7%
slower in the rest, the range of [TechSpot's comparison of the two cards](https://www.techspot.com/review/3191-radeon-9070-xt-vs-radeon-7900-xtx/)
in other games. Drivers, the processor and the scene can move it outside this range.

Ray Regeneration support is in the code as an option, off by default (`F4RHI_RTDENOISE=fsr`), and covers the indirect light only. Its inputs pass
their offline tests, but it has never been run, so its picture and its cost are unknown and not part of the estimate. Results from RDNA 4 owners are welcome.

</details>

## How it works

This tree is the [f4_decomp](https://github.com/momusdigital/f4_decomp) decompilation of Fallout 4 (at its commit
`00cee10bb6d00c76f442f3a86f49d6588ce77835`) with a new renderer back end. The game's Direct3D 11 calls are carried
out in Direct3D 12 by a module of our own (`f4rhi.dll`, source in [`rhi\`](rhi)), and on top of that:

- ray-traced sun shadows, lamp shadows, one bounce of indirect light and sun shafts (DXR 1.1 ray queries); metal
  reflections, which are off by default;
- DLSS Super Resolution and Ray Reconstruction, or AMD FSR upscaling, NVIDIA Reflex, HDR10 output;
- GGX highlights in the deferred lights;
- work against hitches: pooled video memory and acceleration structures, scene work off the main thread, a pipeline
  cache, shorter loads;
- fixes for running above 60 frames a second and under a render scale (timer, loading screens, Pip-Boy, pause menu,
  VATS, sun glare);
- our settings as rows in the game's own Settings > Display menu.

### Documentation

[`docs\port\CHANGES.md`](docs/port/CHANGES.md) describes every change: what, how and why. [`docs\release\RELEASE_NOTES_1.0.md`](docs/release/RELEASE_NOTES_1.0.md) is the short
form: what 1.0 is, how to install it, the Display rows, known issues, how to go back.

### State of the base project

The original was developed and measured on one machine (RTX 5090, 3840 x 2160, Windows 11). The changes for AMD
cards were developed and measured on a Radeon RX 7900 XTX under Linux. Other hardware has not been tried.

<details>
<summary><b>What changed against f4_decomp</b></summary>
<br>

| Part | What |
|---|---|
| [`rhi\`](rhi) | the renderer module and its offline tests (new) |
| [`devtools\`](devtools) | build, test and shader tools (new) |
| [`docs\`](docs) | the write-up and the design documents (new) |
| `include\f4rhi_*.h` | small headers the game side uses to reach the module (new) |
| [`src\`](src) | files of the game edited: each edit looks an export of `f4rhi.dll` up and does what the game did when the module or the export is missing |
| [`build\units\`](build/units) | unit lists: the addresses of the names those edits refer to |
| [`README.md`](README.md), [`LICENSE-f4rhi.md`](LICENSE-f4rhi.md), [`.gitignore`](.gitignore) | ours; upstream's README is [`README_f4_decomp.md`](README_f4_decomp.md), upstream's [`LICENSE`](LICENSE) is untouched |

With `f4rhi.dll` deleted from the game folder, the rebuilt executable is the game as it was, on Direct3D 11. The same
changes without the upstream source exist as a change set (made by [`devtools\make_patchset.ps1`](devtools/make_patchset.ps1); its `MANIFEST.txt`
lists every path).

</details>

## Getting started

> [!IMPORTANT]
> **Source only.** There are no game files, no executables, no shader bytecode and no third-party SDK files here. You
> need your own copy of the game, and you build your own executable from it. Read upstream's README
> ([`README_f4_decomp.md`](README_f4_decomp.md)) first: everything it says about what the decompilation is, and is not, applies here too.
> Read [`LICENSE-f4rhi.md`](LICENSE-f4rhi.md) for what is licensed and what is not.

### Requirements

<details>
<summary><b>What you need, where to get it and where it goes</b></summary>
<br>

Nothing in this list is supplied here; each is obtained from its owner under its own licence.

| What | Where from | Where it goes |
|---|---|---|
| **Fallout 4 for PC**, legally owned, and its **1.10.163 executable with plain code** | your own copy, as upstream's README describes. This repository does not supply the executable, any part of it, or any way to produce it. | the image is read by the build (`-Image`); it is never changed |
| **Windows 10 or 11, 64-bit**; a graphics card with DXR 1.1 for ray tracing; an NVIDIA RTX card for DLSS, Ray Reconstruction and Reflex; FSR upscaling for other cards. Minimum and recommended systems: [`docs\port\system_requirements.md`](docs/port/system_requirements.md) | | |
| **Visual Studio 2022** with the C++ x64 tools and a Windows SDK that has `dxc.exe` and `fxc.exe` | Microsoft | installed |
| **Python 3.10+**, **7-Zip**, **Git** | | on the path |
| **Visual C++ 2012 Update 5** (and 2010, 2008, 2005 for a few files) | Microsoft's own packages, unpacked by upstream's [`tools\get_vs2012.py`](tools/get_vs2012.py) and its siblings | anywhere; set `F4_MSVC_ROOT`, `F4_MSVC2010_ROOT`, `F4_MSVC2008_ROOT`, `F4_MSVC2005_ROOT` |
| **f4_decomp_exe** at commit `c0adbd16c1ca681fd4d9cc7bfd938c6441591c36` (builds the executable; a separate project under its own terms) | `git clone https://github.com/momusdigital/f4_decomp_exe f4_decomp_exe-main` in the root of this tree, then `git -C f4_decomp_exe-main checkout c0adbd16c1ca681fd4d9cc7bfd938c6441591c36` | `f4_decomp_exe-main\` (ignored by git here; its `decomp` submodule is not needed) |
| **NVIDIA DLSS SDK** (optional; not needed for an AMD or Intel card): headers and the `nvsdk_ngx` library for the build; `nvngx_dlss.dll` and `nvngx_dlssd.dll` to run | NVIDIA (github.com/NVIDIA/DLSS), under the DLSS SDK licence | SDK folder: `rhi\build.ps1 -Dlss <folder>`; the two DLLs: beside `Fallout4.exe`. `-NoDlss` builds without the SDK: no DLSS, Ray Reconstruction or frame generation, everything else as it is |
| **AMD FSR SDK 2.4** (optional; upscaling without an NVIDIA card) | AMD (github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK), under its licence | SDK folder: `rhi\build.ps1 -Fsr <folder>`; its loader and upscaler DLLs: beside `f4rhi.dll`. [`docs\port\fsr.md`](docs/port/fsr.md) |
| **NvAPI** (optional, for Reflex) | NVIDIA (github.com/NVIDIA/nvapi) | `rhi\build.ps1 -Nvapi <folder>`. Without it the module builds and reports Reflex unavailable. |
| **NRD** and **MathLib** (optional; an alternative denoiser that is off by default) | NVIDIA (github.com/NVIDIA-RTX) | `rhi\build.ps1 -Nrd -NrdSdk <folder> -NrdLib <folder>`; [`rhi\rt\nrd\prepare.ps1`](rhi/rt/nrd/prepare.ps1) says how |
| **Direct3D 12 Agility SDK** | **not needed.** The renderer uses nothing newer than DXR 1.1, which Windows' own Direct3D 12 has. [`devtools\add_d3d12_exports.py`](devtools/add_d3d12_exports.py) exists only to load the debug layer from `<game folder>\D3D12\` on a development machine; do not run it on an executable you play with. | - |

RTXDI is not used by the build (the ReSTIR pass here is our own code).

</details>

### Build

All commands from the root of the tree, in PowerShell. Several scripts have defaults that are the paths of the
machine they were written on; pass the parameters shown.

#### 1. The module

```powershell
.\rhi\build.ps1 -Dlss <DLSS SDK folder> -Nvapi <NvAPI folder>     # -> rhi\out\f4rhi.dll
```

The GGX step inside it ([`rhi\lighting\make_table.ps1`](rhi/lighting/make_table.ps1)) compiles our replacement shaders with `fxc` and needs no
game files.

#### 2. The executable

```powershell
powershell -File devtools\build_custom.ps1 -Image <your plain-code Fallout4.exe> -Worktree <a scratch folder that does not exist yet> -Base 00cee10bb6d00c76f442f3a86f49d6588ce77835
```

`-Base` names the unedited upstream source the edits are measured against (in this tree: the upstream commit, the
parent of the one commit that added our work). The scratch folder is reset and cleaned by the script every time:
never point it at a folder with work in it. The result is `f4_decomp_exe-main\.local\Fallout4_custom.exe`. 

> [!CAUTION]
> The result contains the game's code: **never share it.**

#### 3. Optional: the DXIL shader package

The game's shaders rebuilt with `dxc`; without it the game's own shaders are used and nothing else changes. How to make
it: [`devtools\shaders\README.md`](devtools/shaders/README.md). Its output is made from your game data and stays on
your machine.

#### 4. Optional, after installing: the grass file

This file is for the Display row "Grass distance" (without it the grass keeps the
game's own distance and nothing else changes). Close the game and run, once:

```powershell
powershell -File devtools\build_grass.ps1 -Folder <your Fallout 4 folder>
```

It opens the game in the background, visits the whole Commonwealth, writes `f4rhi_grass.bin` beside the executable
and closes the game: about 10 minutes, several hundred MB at most. It loads no save and makes none. One file serves
every distance in the menu; make it again only after installing a mod that changes grass or landscape. It is made
from your game data: do not share it.

### Install

Copy into your Fallout 4 folder (keep a copy of the original `Fallout4.exe`):

| File | From |
|---|---|
| `Fallout4.exe` | `f4_decomp_exe-main\.local\Fallout4_custom.exe`, renamed |
| `f4rhi.dll` | `rhi\out\` |
| `nvngx_dlss.dll`, `nvngx_dlssd.dll` | the DLSS SDK (NVIDIA cards) |
| `amd_fidelityfx_loader_dx12.dll`, `amd_fidelityfx_upscaler_dx12.dll` | the FSR SDK, `Kits\FidelityFX\signedbin` (other cards) |
| `f4rhi_shaders.bin` | step 3, if you made it |
| `f4rhi_grass.bin` | step 4 writes it there |

To go back: put the original `Fallout4.exe` back and delete `f4rhi.dll`.

### Run and settings

Start the game as usual (the launcher or `Fallout4.exe`). Nothing has to be set: the module starts in its play
configuration (native Direct3D 12, ray-traced shadows and lights, DLSS quality with Ray Reconstruction or, without DLSS, FSR quality, HDR where the
display has it on, Reflex). Ray-traced reflections are off; the Display row "Reflections" switches them on.

- **Settings > Display** in the game shows our rows. Rows marked "(restart)" take effect at the next start. Choices
  are saved in `f4rhi.ini` beside `f4rhi.dll`; delete the file to return to the defaults.
- Every setting is also an environment variable of the same name (`F4RHI_DLSS=balanced`), which wins over the file.
  [`docs\port\release_defaults.md`](docs/port/release_defaults.md) lists the defaults; [`docs\port\integration_switches.md`](docs/port/integration_switches.md) and section 4 of
  [`docs\port\CHANGES.md`](docs/port/CHANGES.md) list every switch.
- `F4RHI_DEFAULTS=0` starts with everything off; `F4RHI_MODE=dx11` runs the original renderer through the module.
- The first run compiles pipelines as things are first seen and stutters for it; they are kept in
  `f4rhi_pipelines.bin*` beside the executable for the next run.
- Set the game itself to borderless at your display's resolution.

## Troubleshooting

`f4rhi.log` beside `f4rhi.dll` is written anew at every start. Its first lines say which mode, adapter and options
are in effect, and every fallback says why in a sentence:

| Machine | What happens |
|---|---|
| No Direct3D 12 | one message box (shown once), then the original Direct3D 11 renderer; `native mode failed` in the log |
| Direct3D 12 without DXR 1.1 | the game's own shadows and lights; the log says the ray view could not be made |
| No DLSS (not an NVIDIA card, or the DLL missing) | FSR upscaling, `FSR ...` |
| Neither DLSS nor FSR | full resolution with the game's own anti-aliasing; `DLSS: ...` |
| No Ray Reconstruction DLL | DLSS Super Resolution with our own denoisers |
| Display without HDR, or HDR off in Windows | SDR; `HDR output: off: ...` |

Only a person can check the Pip-Boy, VATS, the pause menu, scopes and workbenches; no test of ours sends input to the
game. Section 5 of [`docs\port\CHANGES.md`](docs/port/CHANGES.md) lists what is known and open.

## Tests

Offline, without the game: [`rhi\test_native.ps1`](rhi/test_native.ps1) (the Direct3D 11 layer), `rhi\rt\test\build.ps1 -Run` (the
ray-traced passes), `rhi\rt\test\build_rr.ps1 -Run` (Ray Reconstruction), and one script per feature folder. Several
need an NVIDIA card; some need files made from your game data in `.local\`.

## Credits

- [theSchizz92/Fallout4-RT](https://github.com/theSchizz92/Fallout4-RT), by theSchizz92 and the f4rhi contributors: the
  Direct3D 12 renderer, the ray tracing and everything else this version starts from, up to version 1.2.
- [momusdigital/f4_decomp](https://github.com/momusdigital/f4_decomp), by momusdigital and the contributors named in
  [`CREDITS.md`](CREDITS.md): the decompiled source.
- StarMrGamer: the idea of one shared ray query for all rays of a shader (Fallout4-RT 1.3), used here in our own form.
- The changes for AMD cards were written with Claude Code.

## Licence

- Our work ([`rhi\`](rhi), [`devtools\`](devtools), [`docs\`](docs), `include\f4rhi_*.h`, our edits): MIT, [`LICENSE-f4rhi.md`](LICENSE-f4rhi.md). Read its NOTICE.
- The f4_decomp source and tools: CC0 1.0 ([`LICENSE`](LICENSE)), as upstream states and with the limits upstream states: CC0
  grants no rights in Fallout 4, its code, its data, the libraries linked into it, or any trademark.
- [`third_party\zlib-1.2.7`](third_party/zlib-1.2.7): the zlib licence.
- NVIDIA's SDKs, AMD's FSR SDK and its DLLs, Microsoft's compilers and SDKs, f4_decomp_exe: not included; theirs.

<sub>Fallout, Fallout 4, Bethesda and ZeniMax are trademarks of ZeniMax Media Inc. This project is not affiliated with or
endorsed by them. Takedown requests for the decompiled source go to upstream's contact in <a href="README_f4_decomp.md">README_f4_decomp.md</a>; for
what this project added, open an issue on the repository this tree is published in.</sub>
