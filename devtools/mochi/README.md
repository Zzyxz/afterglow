# Mochi neural rendering for Afterglow

Experimental source patch for Afterglow `cb968a6e90a572159613dd895b33f0aadb796ae8`.
The Afterglow side is built in and tested with the companion missing: it keeps FSR and says so in the options window.
The `proton-rdna3` companion is built by `build.sh` and has run on a Radeon RX 7900 XTX under Proton with both game versions.
The `proton-rdna4` and `windows` companions build (`build.sh ... rdna4|windows`) but have not run on such a card. The Windows one was loaded under Proton
(`F4RHI_MOCHI_ROUTE=windows`, `NR_BRIDGE=1`): on the RX 7900 XTX it declines, as it needs FP8, and the game goes on.
For players: [docs/neural_rendering.md](../../docs/neural_rendering.md). `plugin/package.sh` puts the companions into the download (its 4th argument);
the model is made on the player's machine from their own `nvngx_dlssnr.dll` (`extract.cpp`, called from `rhi/mochi/mochi.inl`).

## Scope

Afterglow passes the upscaled SDR world image, active render rectangle, normalized motion vectors, depth
and camera cuts to the companion. The pass runs before the usual HUD and frame generation. A separate
full-resolution texture keeps the FSR result available if the pass declines or warms up. This costs two
copies on successful frames, plus the network and its resources. Lower model resolution reduces network
work but does not shrink this texture.

The first version handles native D3D12 with FSR, including FSR native resolution. DLSS, HDR, the separate
Pip-Boy screen pass and menu-only upscales bypass it. It cannot remove UI baked into the world image.
There is no NVIDIA backend. No changes are made to DLSS, path tracing, frame generation or the swap chain.
The pass runs on real frames only. No neural frame reuse is requested.

## Companion targets

The folder is relative to `Data/F4SE/Plugins/Afterglow/Mochi/`. Afterglow selects one target by adapter
PCI ID and the presence of the Wine version export. The runtime never looks for an arbitrary DLL on PATH.

| Folder | Target | Mochi sources | Define | Local model under dlssnr-amd/ |
|---|---|---|---|---|
| windows | Native Windows, RDNA 4 or experimental RDNA 3 | upstream windows | AG_MOCHI_WINDOWS | dlssnr-small.bin |
| proton-rdna4 | Proton, RDNA 4 | upstream linux | AG_MOCHI_PROTON4 | dlssnr-small.bin |
| proton-rdna3 | Proton, RDNA 3 | RDNA3 fork linux | AG_MOCHI_PROTON3 | dlssnr-small.bin |

- [Upstream revision abefa73](https://gitlab.com/mochizuki0323/DLSSNR-AMD/-/tree/abefa733b86ade1a494f1a1d333a01c81adf4720) supplies the Windows and Proton RDNA 4 targets.
- [RDNA3 fork revision a2b4ede](https://github.com/mauri870/DLSSNR-RDNA3/tree/a2b4edebcd236c8c6d189b340542ce0bf0c3d673) supplies the older Proton RDNA 3 interface.
- The initial allowlist covers AMD device IDs 744c, 747e and 7480 for RDNA 3, and 7550, 7551 and 7590 for RDNA 4. Unknown adapters keep the existing output.
- The Windows route uses Mochi's Vulkan bridge, which can split and track D3D12 command lists. It needs
  compatible Vulkan drivers and the matching ACO data on RDNA 3. Validate queue ordering and the first list
  reset, including with the Afterglow submit thread enabled. The optional AMD native passthrough is outside
  this patch. On Proton the session records through vkd3d-proton interop.

## Building the companions

`build.sh MOCHI_TREE OUT rdna3|rdna4|windows` where MinGW, Python 3 and git are; its first lines say what the tree needs. Copy the folders in `OUT` to `Data/F4SE/Plugins/Afterglow/Mochi/`.
Never share a folder in which the game has run: it then holds NVIDIA's model.

## Linking a companion by hand

For each target use a separate, clean copy of the pinned Mochi tree with its documented dependencies.
Use the target's x64 `linux/build/build_asi.sh` or `windows/build/build_asi.sh` object set and flags.
For the RDNA3 fork select `NR_GPU=rdna3` throughout, including shader generation. Use the same
`NR_INT4` definition on all translation units. The standard upstream ASI by itself lacks the private export.

1. Compile the absolute path to this directory's `bridge.cpp` as one additional translation unit with
   the same MinGW compiler, defines and include paths used for `nr_asi_main.cpp`. Keep its relative
   include of `../../rhi/mochi/abi.h` intact.
2. Link that extra object with the same objects and libraries as the final ASI link, including the generated
   Vulkan thunks and the original entry unit. Name this separate output `AfterglowMochi.dll`. Confirm the
   undecorated export `AfterglowMochiRecordV2`. Afterglow calls this export directly, never `InitializeASI`.
   No OptiScaler or ReShade installation is needed by this design.
3. Put the companion inside the target folder. Keep its matching `dlssnr-amd/` data tree there, including
   the shaders, runtime, temporal, wilsjo2 and architecture data from that same revision. Never mix the
   two Proton packages. No modified game executable or proxy DLL is part of this integration.
4. Use only assets licensed for the intended use. No weights, model conversion utilities, third-party
   binaries or external code are supplied here. Preserve Mochi's MIT notice and all applicable third-party
   notices if distributing compiled code. The MIT grant excludes NVIDIA model rights. Confirm permission
   for the model and intended hardware before using or distributing it.

## The look, and the settings it starts with

One pass changes a landscape little, whatever the strength; two give the strong local contrast and texture known from pictures of DLSS 5.
Two real passes at 100 % leave a grid of dots in dark places (none at 75 %). Fast passes (`F4RHI_MOCHI_FAST`) stretch one pass to the strength of
two: the same look, no dots, 15.6 ms a frame against 20.4 (1440p, network at 60 %, 9.7 ms without the network), 23.5 ms at full size.
Left to itself the network greys coloured light and darkens the night. With colour kept at 0.3 and local light and shade at 0.4 Goodneighbor at night keeps
its brightness (38.4 against 38.3) and colour (16.2 against 16.9; 12.0 before) with 17 % more fine detail.
The defaults: 60 %, strength 100, 2 fast passes (Stretched), highlight guard 4. The companion and Afterglow must come from the same build (the frame record grew).

"Neutral colours" (`F4RHI_MOCHI_NEUTRAL`, 0 to 100, off at first; `rhi/mochi/neutral.hlsl`): the network keeps the colours it is given, and the game's
overcast picture is dark and blue. This takes the tint out and lifts dull days before the network. Sanctuary at 100: overcast 96.7 to 128.2 mean brightness
and blue over red from 26.6 to 11.5; night 32.2 to 32.0; clear day 135.0 to 135.6. No cost that could be measured (14.7 against 14.8 ms a frame).
"Network" (`F4RHI_MOCHI_NETWORK`): Fast is `dlssnr-small.bin`, Full is `dlssnr.bin`; both come from the 310.9.16 file. At 100 % 33.4 ms a frame against 23.3.

## What was measured (RX 7900 XTX, Proton, 2560x1440, FSR Quality, network at 50 %)

- Sanctuary: 9.5 ms a frame without, 14.3 ms with one pass, 18.8 with two, 22.8 with three. At 75 % in Diamond City about 20.5 ms against 16.5 at 50 %.
- Every setting switched live, path tracing and Mochi together, 50 to 75 % and back: no error, no device lost.
- The network is made at startup beside the shaders (`agmochi::Prepare`, `N11_SetAlsoPrepare`), also with Mochi off, where the companion is installed and FSR in use, with
  its own bar and Esc to skip. With nothing cached 21 to 43 s in all; from the second start about a second. Switched on in
  play, or with another window size, it is made in the background and frames pass through until then.
- Known: where new sky comes into the picture during a turn, a very faint weave shows for a moment.
- With frame generation (2x, Sanctuary): 15.4 ms a rendered frame against 10.6 without Mochi, no failed present.
- "Full size after upscaling" (F4RHI_MOCHI_FULL): the network at 2560 x 1440, one pass: 23.7 ms a frame in Sanctuary on 1.10.163, 26.1 on 1.11.240 (about 14.3 GB of
  video memory in use on the card). `whole_networks.py` is needed for it: without it, going from 60 % to full size ran 312 ms a frame for good (1.11.240).
- The cut-off: four frames in a row over 200 ms with the network at work (F4RHI_MOCHI_CUT sets the limit) and it rests until its size or passes change or it is
  switched off and on. Seen at work at 60 and at 200 ms.
- Not tried: Community Shaders together with Mochi, close-ups of faces, HDR (bypassed).

## Controls and validation

The default is off. Look under F10 > Neural rendering, which has twenty settings. The main Afterglow.ini keys are

```ini
F4RHI_MOCHI=0
F4RHI_MOCHI_SCALE=50
F4RHI_MOCHI_STRENGTH=50
F4RHI_MOCHI_SKIN=0
```

The others are named in `rhi/options/options.h` (F4RHI_MOCHI_*) and handed over in `Frame` (`rhi/mochi/abi.h`).

Scale is 25, 37.5, 50, 75 or 100 percent of each display dimension. Strength is 0 to 100.
Skin protection uses a colour heuristic. It can affect similarly coloured materials.
Switching the pass off stops new work. The session and scratch allocation stay resident until process exit.
Restart after changing companion files or a permanent error. Search Afterglow.log for `Mochi:` and
the selected folder for `dlssnr-amd.log`.

Before shipping, validate each supported GPU and OS pair separately.

- Run the options tests. Confirm the controls persist and are live. With Mochi off, verify zero
  companion loads. With it on and missing files, verify the log and ordinary FSR output.
- Verify that mismatched DLLs and unknown GPUs bypass the effect. Check both game versions.
- Start at 50 percent scale with frame generation off. Compare strength 0 and 50 on the same scene.
  Confirm there is a recorded frame after initialization and that UI text stays unchanged.
- Test camera cuts, dialogue, loading screens, Pip-Boy, scale changes, turning the pass off and on,
  and display resizing. Check for ghosting, stale history, GPU validation errors and frame-time spikes.
- Repeat with frame generation enabled. Test native Windows list splitting and Proton queue synchronization.
  A GPU fault or driver crash cannot be recovered by the ordinary skipped-frame fallback.
