# HDR display output (`F4RHI_HDR`)

HDR10 output for displays with HDR switched on. In the plugin from 0.6.0 on, for game versions 1.10.163 and 1.11.240.
Rows "HDR output" (from the next start), "HDR brightness of white", "HDR peak" and "HDR colour match" (at once) in the options
window. With HDR off, in Windows or in the options, nothing is different from before. Windows' own setting is never changed.

None of the game's shaders is replaced. The game, and mods that change its weathers, image spaces or colour tables, make their
picture as always; Afterglow raises what is brighter than white.

## How it works

1. **Start.** `N11_SetHdr` asks for an HDR swap chain (`rhi/native/n11_hdr.h`). If the display the window is on reports colour space
   12, the real buffers are R10G10B10A2 with ST.2084 and BT.2020, and the "back buffer" the game draws into is a 16-bit float
   texture. Otherwise a line in the log, and the normal picture.
2. **At the tone map's draw** (`HdrOutTone`). The game's two tone maps are recognised by a hash of their bytecode when they are made
   (`rhi/hdr/hdr_hook.h`; each game version has its own two). Their inputs are copied: the scene's light, the light the eye is used
   to, and the exposure settings of the place. In 1.10.163 the scene is t1 and its glow t0, in 1.11.240 the other way round: the
   wider of the two is the scene.
3. **After the game's last effect, before the 3D interface and the menus** (`HdrOutLift`, `kHdrLift`). Exposure is
   `clamp(aim / light, least, most)`. For exposed light x, `Wanted(x)` is how bright a place should be on this display and `Shown(x)`
   how bright a picture that ends at white shows it; the picture is multiplied by their ratio. Under the knee
   (`F4RHI_HDR_SHOULDER`, half of white) the ratio is 1.
   - Nine samples, as a tent, averaged as a ratio: the copy of the scene is not anti-aliased and the picture is.
   - Only where the picture itself is bright (0.12 to 0.55 of white): not on smoke in front of a lamp, not in a fade to black.
   - The hue is the picture's (`F4RHI_HDR_COLOUR` 100); lower values mix in the scene's own.
   - A little noise where it raises: the game's picture has 8 bits.
4. **At Present** (`kHdrEncode`). Interface white is `F4RHI_HDR_UI` nits; the display's peak is the limit. What the menus drew is held
   to interface white (`F4RHI_HDR_UICLAMP`).

If a mod replaces the tone map, its shader has another hash: the picture is then shown in the HDR signal without raised highlights.

## Switches

| Switch | Default | Meaning |
|---|---|---|
| `F4RHI_HDR` | 0 | `1`: HDR10. `scrgb`: the same picture in scRGB. `force`, `forcescrgb`: tests, the display's report is ignored |
| `F4RHI_HDR_PAPERWHITE` | 200 | nits of the game's white; live |
| `F4RHI_HDR_PEAK` | as the display reports, 1000 if it does not | nits the highlights end at; live |
| `F4RHI_HDR_UI` | paper white | nits of the interface's white |
| `F4RHI_HDR_SHOULDER` | 0.5 | where raising begins, of paper white, linear |
| `F4RHI_HDR_COLOUR` | 100 | percent of the picture's own hue a highlight keeps; live |
| `F4RHI_HDR_GAMUT` | 0 | 0 to 1: share of the colour read as BT.2020 |
| `F4RHI_HDR_GAMMA` | 2.2 power | `srgb`: what Windows does to SDR windows on an HDR desktop (lifted shadows) |
| `F4RHI_HDR_TONEMAP` | 1 | `0`: nothing is raised: the SDR picture in the HDR signal |
| `F4RHI_HDR_UICLAMP` | 1 | `0`: additive interface drawing is not held to interface white (saves a copy) |
| `F4RHI_HDR_DEBUG` | 0 | `hdrdebug N` in the `F4RHI_CONSOLE` list: 1 luminance in steps, 2 grey with everything over white in orange, 3 the interface only, 4 nothing above white, 5 how much is raised |
| `F4RHI_HDR_SHOTFLOAT` | 0 | `1`: screenshots also as `.pfm`, linear, in nits |

## Measured (RX 7900 XTX, Linux, 2560x1440 with FSR Quality, display peak 1499 nits)

- **Same picture under half of white.** 1.10.163, Sanctuary by day, HDR against HDR off, blocks of 20x20 pixels: brightness within 1 to
  5 % and saturation within 0.006 in every step up to 0.7 of white. At 0.7 to 0.9 of white 1.28 times as bright, above 1.78 times.
- Highest values: 1.10.163 day street 433 nits, towards the sun 973, a lamp in the Third Rail 941. 1.11.240: 366 and 810.
- With frame generation on (FSR), both versions: the same highlights, no failed frames.

Not run: an NVIDIA card (DLSS, DLSS frame generation), Windows. Not raised: the world behind full-screen menus, an 8-bit copy of the game's.

## On Linux

Proton needs `DXVK_HDR=1` and `PROTON_ENABLE_HDR=1`, gamescope `--hdr-enabled` and `ENABLE_GAMESCOPE_WSI=1`. gamescope 3.16.31 inside GNOME 51
shows such a picture without HDR, washed out, because it wants colour features of the desktop that GNOME does not have (mastering data, extended
volume, Windows scRGB); its log then says `bExposeHDRSupport: false`.
