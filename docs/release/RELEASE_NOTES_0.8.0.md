# Afterglow 0.8.0

**Choose the download for your game version**

| Fallout 4 | F4SE | Download |
|---|---|---|
| **1.10.163** | 0.6.23 | [Afterglow v0.8.0 - 1.10.163.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.8.0/Afterglow.v0.8.0.-.1.10.163.zip) |
| **1.11.240** | 0.7.9 | [Afterglow v0.8.0 - 1.11.240.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.8.0/Afterglow.v0.8.0.-.1.11.240.zip) |

**Path tracing and neural rendering are experimental**

Both are off by default. They are heavy, can show noise or glitches, and may change in later versions. If something looks wrong, switch them off first and say in your report whether they were on.

### Path tracing (experimental), F10 > Path Tracing

- Light is followed over up to 8 bounces (3 at first) instead of one, in rooms, streets and reflections.
- Surfaces that light bounces off, and what reflections show, keep their own texture, bumps and shine. This uses 256 MB of video memory.
- Neon signs, lit screens and other glowing surfaces light up what is around them. "Neon beside lamps" adds this where the game already has a lamp (off at first).
- 31 settings, all without a restart: resolution, paths, bounces, strength of sun, sky and lamps, softness of shadows, reflections and noise clean-up.
- The picture gets finer while you stand still, for screenshots.
- Cost: about 2 to 4 ms a frame at 2560 x 1440 with FSR Quality on a Radeon RX 7900 XTX. Some noise is still visible.

### DLSS 5 neural rendering on AMD cards (experimental), F10 > Neural Rendering

- A neural network redraws light, skin, hair and materials on the finished picture. It runs through Mochi, which is in the download.
- **Cards:** Radeon RX 7000 and RX 9000 on Linux, RX 9000 on Windows. NVIDIA and Intel cards are not supported. **Tested on an RX 7900 XTX on Linux only.** If you try it on an RX 9000 or on Windows, please tell us how it went and attach the log.
- You add one file from NVIDIA yourself, `nvngx_dlssnr.dll` 310.9.16. No script and nothing to convert. **[Where to put the file](https://github.com/local-ai-demon/afterglow/blob/main/docs/neural_rendering.md)**
- It needs upscaling on and HDR output off. If something is missing, F10 tells you what. After a crash while it starts, it stays off at the next start.
- 24 settings, such as network resolution (25 to 100 %), strength, style, 1 to 3 passes, and how much it may change skin.
- **Fast passes:** nearly the look of two passes for the price of one, 15.6 ms a frame instead of 20.4 in our test.
- **Network: Full** uses the larger network. It changes the picture more and is slower: 33.4 ms a frame instead of 23.3 at 100 % resolution.
- **Neutral colours** takes the blue or green tint out of overcast days and brightens them before the network works. Nights hardly change. Off at first.

### Also new

- **New F10 window** in the colours of the Afterglow banner, with pages at the side, scrolling, and a page each for path tracing and neural rendering.
- **Rain stays outside:** the ground is dry under roofs, and roofs, walls, cars and people get wet only where the rain can reach them.

### Fixed

- **Dark dots** on leaves and in small gaps in front of a lamp's haze. Gone on our AMD card. NVIDIA players, please tell us if you still see them.
- **Lag spikes with frame generation**, reported on an RX 9070 XT. When frames get stuck, Low latency (Anti-Lag 2) switches off for that session, or frame generation pauses and tries again later. We could only simulate this, so please report back.
- Puddles no longer mirror everything twice when Reflections is on.
- Distant land takes effect at once when you change it.

### Faster

- Cleaning up lamp light takes 0.18 ms instead of 0.42 by day in Sanctuary (RX 7900 XTX, 2560 x 1440). The picture is the same.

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
