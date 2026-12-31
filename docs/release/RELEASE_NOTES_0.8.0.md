# Afterglow 0.8.0 (draft, not released)

The same text serves the GitHub release and the Nexus page. Do not link to NVIDIA's file on Nexus: its rules forbid links to files that cannot be hosted there.

## Experimental features

**Path tracing and neural rendering are experimental.** Both are off by default. They are heavy, can show noise or glitches, and may change in later
versions. If something looks wrong, switch them off first (F10) and say in your report whether they were on.

- **Path tracing (experimental)**: light is followed over up to eight bounces. F10 > Path Tracing.
- **Neural rendering (experimental)**: DLSS 5 neural rendering on AMD cards, through Mochi, which is in the download. Linux: Radeon RX 7000 and RX 9000.
  Windows: Radeon RX 9000. Tested on an RX 7900 XTX on Linux only so far. You add one file from NVIDIA yourself: see `docs/neural_rendering.md`. F10 > Neural Rendering.

## Text for the Nexus page (BBCode)

```
[size=5][b]Experimental features[/b][/size]
[b]Path tracing and neural rendering are experimental.[/b] Both are off by default. They are heavy and can show noise or glitches. If something looks wrong, switch them off first (F10) and tell me in your report whether they were on.

[size=5][b]Neural rendering (DLSS 5): where to put the file[/b][/size]
Afterglow's download has everything except one file that belongs to NVIDIA. You add your own copy. No installer, no script, nothing to convert.

[b]You need[/b]
[list]
[*][b]Linux (Proton):[/b] Radeon RX 7000 or RX 9000. [b]Windows:[/b] Radeon RX 9000. NVIDIA and Intel cards are not supported.
[*]Tested so far: RX 7900 XTX on Linux. RX 9000 and Windows are built but [b]not tested yet[/b]: reports are welcome.
[*]Upscaling on, HDR output off
[*][b]nvngx_dlssnr.dll[/b], version [b]310.9.16[/b]. Games with DLSS 5 usually have it beside their .exe. Copy it, do not move it.
[/list]
[b]1. Check the file.[/b] Right-click > Properties > Details: File version 310.9.16.0. Size: 266,424,944 bytes. If you have a .zip, take the .dll out first. Do not rename it.

[b]2. Put it here:[/b]
[code]Fallout 4\Data\F4SE\Plugins\Afterglow\nvngx_dlssnr.dll[/code]
It lies beside nvngx_dlss.dll, nvngx_dlssd.dll and nvngx_dlssg.dll, which come with Afterglow. Leave those and the Mochi folder as they are.
[list]
[*][b]By hand or Vortex:[/b] in Steam right-click Fallout 4 > Manage > Browse local files, then follow the path above.
[*][b]Mod Organizer 2:[/b] right-click Afterglow > Open in Explorer, then F4SE\Plugins\Afterglow.
[/list]
[b]3. Start the game[/b] with f4se_loader.exe. Afterglow prepares the network by itself, once. Then press [b]F10 > Neural Rendering[/b] and switch it on. The first time it can take up to a minute until the picture changes.

[b]Good first settings:[/b] Network resolution 60 %, Passes 2, Fast passes Stretched. For bright, less blue overcast days set Neutral colours to 100. Too slow? Lower Network resolution first.

[b]It does not work?[/b] Choose the Neural rendering row in F10 and switch it on: the reason stands in the box below. The most common ones: the file is in the wrong folder, or it is another version. After swapping the file, switch the row off and on; no restart is needed. More: "NEURAL RENDERING - SETUP.txt" in the Afterglow folder.

[b]Credits:[/b] Mochi by mochizuki0323, RX 7000 version by mauri870 (MIT). The network is NVIDIA's. Afterglow is not made, sponsored or endorsed by NVIDIA or AMD.
```
