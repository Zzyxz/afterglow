# AMD FSR and Intel XeSS beside NVIDIA DLSS (`F4RHI_UPSCALER`)

The upscaler's place in the frame can be taken by any of three: NVIDIA's DLSS, AMD's FSR or Intel's XeSS. The setting *Upscaler* (F10 > Upscaling)
chooses which, *Upscaling* (`F4RHI_DLSS`) the mode for all of them. Both need a restart. Native mode (Direct3D 12) only.

| | NVIDIA RTX | AMD | Intel | What it is there |
|---|---|---|---|---|
| DLSS | yes | no | no | with Ray Reconstruction, which also denoises the traced light |
| FSR | yes | yes | yes | AMD's library picks: its machine-learning model where the card has one, version 3.1 elsewhere |
| XeSS | yes | yes (shader model 6.4) | yes | Intel's own path on Intel cards, a general one elsewhere |

*Auto*: DLSS where it runs, else XeSS on an Intel card, else FSR. One that cannot run (its file is missing, the card or the driver refuses) gives way to
one that can. The log says which and why (`upscaler:`, `XeSS:` and `FSR:` lines). With FSR or XeSS the traced light goes through our own denoiser.

## How it is built

- `rhi/fsr/f4fsr.*`: AMD ([fsr.md](fsr.md)). `rhi/xess/f4xess.*`: Intel. Both are filled from the same `f4dlss::Inputs` as DLSS, so jitter, motion-vector
  scale, render rectangle and history resets are described in one place. `ChooseUpscaler` and `FsrNative` in `rhi/f4rhi.cpp` pick one and record the frame's call.
- `rhi/xess/convert.hlsl`: XeSS wants linear light and the game's colour is display-encoded where the upscaler sits: decoded before, encoded after. Depth and
  motion go in as they are.
- Render sizes: 1.5, 1.7 and 2 a side for quality, balanced and performance with all three. Intel's newer names mean 1.7, 2 and 2.3; the older table is asked for.
- The libraries are loaded at run time from Afterglow's own folder, never from elsewhere; nothing of the SDKs is linked. Without an SDK's headers the build
  works all the same (`F4FSR_OFF`, `F4XESS_OFF`).
- `F4RHI_XESS_CHECK=1` (diagnostic): Intel's own messages at every level, in the log.

The XeSS part is after Fallout4-RT's `rhi/upscale` (theSchizz92, CC0).

## Files

| File | From | Size |
|---|---|---|
| `amd_fidelityfx_loader_dx12.dll`, `amd_fidelityfx_upscaler_dx12.dll` | FidelityFX SDK 2.4.0, `Kits/FidelityFX/signedbin` | 0.04 + 57.7 MB |
| `libxess.dll`, `libxell.dll` | XeSS SDK 3.0.2, `bin` | 77.8 + 0.4 MB |

Both licences allow passing these files on unchanged, with the maker's notice and terms beside them. They are not in this repository.

## Measured

Radeon RX 7900 XTX, Linux with Proton, 2560 x 1440, Quality, Sanctuary at 10:00, 2026-12-31:

| | FSR 4.1.1 | XeSS 2.0.2 (SDK 3.0.2) |
|---|---|---|
| The upscaler on the card | 1.07 ms | 0.78 ms |
| Frame, average | 9.47 ms | 9.16 ms |
| Set up at the start | | 35 to 105 ms |
| Fine detail, standing (Sanctuary) | 17.7 | 15.4 |

Checked on game version 1.10.163 (quality, performance, native, HDR10 output) and 1.11.240 (balanced, with frame generation), standing, turning and walking.
Even areas against the same view without an upscaler: pavement 2 % darker (FSR 4 %), road the same, sky's red 6 % less and its blue the same (FSR 7 % and 2 % less).

## Not covered

- No Intel card has run this. Intel's own path is therefore not seen here, nor XeLL.
- XeSS Frame Generation: it is a swap chain of its own that also times the presents, and wants XeLL switched on. Ours makes and times pictures itself (`rhi/fg`),
  so it would be a second way of presenting, not another maker behind the same one.
- Neural rendering (Mochi) runs with FSR only.
- No reactive mask is given to FSR 3.1 or XeSS: smoke, fire and leaves in the wind can leave a short trail.
