# AMD FSR: upscaling and Ray Regeneration

Code: `rhi\fsr\f4fsr.h`, `f4fsr.cpp`; called from `rhi\f4rhi.cpp` (`ChooseUpscaler`, `FsrNative`, `startRegen`).
Measured on 2026-12-27 on a Radeon RX 7900 XTX (RDNA 3) under Linux, Proton and vkd3d-proton.

## What it needs

- To build: the FSR SDK 2.4 (`rhi\build.ps1 -Fsr <SDK folder>`; `-NoFsr` builds without it). Nothing of it is in this tree.
- To run, beside `f4rhi.dll`: `amd_fidelityfx_loader_dx12.dll` and `amd_fidelityfx_upscaler_dx12.dll`, and for Ray
  Regeneration `amd_fidelityfx_denoiser_dx12.dll`, all from the SDK's `Kits\FidelityFX\signedbin`.

## Upscaling

| Switch | Default | Meaning |
|---|---|---|
| `F4RHI_UPSCALER` (Display menu: "Upscaler", restart) | `auto` | `auto`: DLSS where it runs, else FSR. `dlss`, `fsr`: that one or none |
| `F4RHI_DLSS` (Display menu: "Upscaling") | `quality` in the play configuration | the mode, for either upscaler; `dlaa` is "Native" |
| `F4RHI_FSR_VERSION` | unset | the start of a version's name (`4`, `3.1`): that one first. Unset: AMD's order for the card |
| `F4RHI_FSR_CHECK` | 0 | 1: AMD's own checker, into `f4rhi.log` |

The library offers several versions for a card. The first that can be created is used; one that fails is passed over.
FSR 4 refuses a version number newer than the driver's (here Proton's) library, so it is tried again with its own.
When none is left, the picture is drawn at full size with the game's anti-aliasing and the log says why.

FSR gets the same description of the frame as DLSS (`rhi\dlss\f4dlss_inputs.h`): motion vectors without jitter, the jitter
in render pixels. The sign was settled by measurement: a still pavement is 34.5 dB from the native picture, 28.6 dB with
the sign turned round. Ray Reconstruction does not run with FSR; the passes' own denoisers do.

At 2560x1440 from 1707x960 (Quality), Sanctuary, before the ray tracing changes of `amd_rt.md`:

| | Frame | Upscale |
|---|---|---|
| full size | 18.3 ms | |
| FSR 4.1.1 | 10.4 ms | 1.08 ms |
| FSR 3.1.6 | 9.5 ms | 0.34 ms |

Balanced (1507x847) and Performance (1280x720) each ran once in the game without errors.

Not run: HDR output, `F4RHI_DLSS_HDR=1`, RDNA 4, NVIDIA cards, the other modes.

## Ray Regeneration (`F4RHI_RTDENOISE=fsr`)

**Never seen running.** It needs a Radeon RX 9000 (RDNA 4) or later. It is off unless asked for, and is not in the menu.

It denoises the indirect light (`F4RHI_GI=1`) at half resolution, in place of the passes' own filter. The sun's and the
lamps' shadows keep their own denoisers. Inputs: `rhi\rt\rt_regen.hlsl`. Limits of the present form:

- motion's third part (the change of depth) takes every point as standing still; the screen motion is the game's;
- the denoiser is given white for the surface colour, since the light it filters has none in it, and roughness 1;
- the jitter includes a quarter of a pixel, because texel q of the half-size picture is the game's pixel 2 q.
  The sign follows AMD's documentation and has not been confirmed on a picture.

Tested on the RX 7900 XTX:

- `rt_test` (`RegenTests`; alone with `RT_PACKED_ONLY=1`) checks depth, motion, normals, matrices and light against the
  scene, that the denoiser's picture is the one used, and that declining gives the own filter's picture;
- in the game, with and without AMD's library, the log says why it is not available and the own denoiser runs.

To check on RDNA 4: the log line "FSR Ray Regeneration ... denoises the indirect light"; `F4RHI_FSR_CHECK=1` for AMD's
validation; a still and a turning view against `F4RHI_RTDENOISE=1`; "gi denoise (fsr)" in the "gpu time" line.
