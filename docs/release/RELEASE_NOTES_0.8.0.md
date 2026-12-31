# Afterglow 0.8.0

**Choose the download for your game version**

| Fallout 4 | F4SE | Download |
|---|---|---|
| **1.10.163** | 0.6.23 | [Afterglow v0.8.0 - 1.10.163.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.8.0/Afterglow.v0.8.0.-.1.10.163.zip) |
| **1.11.240** | 0.7.9 | [Afterglow v0.8.0 - 1.11.240.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.8.0/Afterglow.v0.8.0.-.1.11.240.zip) |

**Experimental: path tracing and neural rendering**

Both are off by default. They are heavy, can show noise or glitches, and may change in later versions. If something looks wrong, switch them off first and say in your report whether they were on.

- **Path tracing (experimental):** light is followed over up to eight bounces, in rooms, streets and reflections. 28 settings under F10 > Path Tracing. About 2 to 4 ms a frame at 2560 x 1440 with FSR Quality on a Radeon RX 7900 XTX.
- **DLSS 5 neural rendering on AMD cards (experimental):** a neural network redraws light and materials on the finished picture. Linux: Radeon RX 7000 and RX 9000. Windows: Radeon RX 9000. NVIDIA and Intel cards are not supported. You add one file from NVIDIA yourself, `nvngx_dlssnr.dll` 310.9.16; everything else is in the download. **[Where to put the file](https://github.com/local-ai-demon/afterglow/blob/main/docs/neural_rendering.md)**
  **RX 9000 cards and Windows are untested for this.** If you try it there, please tell us how it went and attach the log.
- **Neutral colours** (F10 > Neural Rendering): takes the blue tint out of overcast days and brightens them.

**New**

- **New settings window** (F10): pages for path tracing and neural rendering, a new look, and every change is saved as you make it.
- **Rain stays outside:** the ground is dry under roofs, and walls and roofs get wet only where the rain reaches them.

**Fixed, from your reports**

- **Dark dots** on leaves and in gaps in front of a lamp's haze. The fix works on our AMD card; NVIDIA players, please confirm.
- **Lag spikes with frame generation** (seen on an RX 9070 XT on Windows): when Low latency blocks the picture, Afterglow now switches it off by itself and goes on. We could only simulate this, so please tell us whether it is gone.
- Lamp light costs a little less where no lamp shines.

**Install:** add the archive to your mod manager, or unpack it into the game's `Data` folder. Start the game with `f4se_loader.exe`. A graphics card with DXR 1.1 is needed. `Fallout4.exe` is never changed. Updating: replace the older version.

**Remove:** disable the mod, or delete `Data\F4SE\Plugins\Afterglow.dll` and the `Afterglow` folder beside it.

**Tested on** a Radeon RX 7900 XTX (Linux with Proton), on both game versions. **Not tested by us:** Windows, RX 9000, and NVIDIA and Intel cards. ENB and ReShade are not expected to work.

**Reporting a problem:** attach `Data\F4SE\Plugins\Afterglow\Afterglow.log` before starting the game again. Each start overwrites it. With Mod Organizer 2 it is in the "overwrite" folder. The log contains folder paths.

<sub>Neural rendering runs through Mochi (MIT) by mochizuki0323, RX 7000 version by mauri870. DLSS is by NVIDIA (NVIDIA RTX™), FSR by AMD; their licences are in the archives. Afterglow is not sponsored or endorsed by either.</sub>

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
