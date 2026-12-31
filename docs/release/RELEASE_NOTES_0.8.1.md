# Afterglow 0.8.1 (hotfix)

**Choose the download for your game version**

| Fallout 4 | F4SE | Download |
|---|---|---|
| **1.10.163** | 0.6.23 | [Afterglow v0.8.1 - 1.10.163.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.8.1/Afterglow.v0.8.1.-.1.10.163.zip) |
| **1.11.240** | 0.7.9 | [Afterglow v0.8.1 - 1.11.240.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.8.1/Afterglow.v0.8.1.-.1.11.240.zip) |

**This is a hotfix for 0.8.0.** Three fixes by **[Zzyxz](https://github.com/Zzyxz)**, who found, fixed and tested them on an RX 9070 XT. Thank you!

### Fixed

- **Crash a few seconds after loading with some mod lists** ([#4](https://github.com/local-ai-demon/afterglow/pull/4)). The game sometimes writes to parts of a texture that do not exist. Direct3D 11 ignores that, but in Afterglow it could stop the graphics device (0x80070057, then 0x887a0001 in the log). Such writes are now left out and noted in the log. Zzyxz had this crash four times in one evening and not since. The new test for it fails on 0.8.0 and passes now.
- **Lamp glow flickers less at fences and on dark walls** ([#3](https://github.com/local-ai-demon/afterglow/pull/3)). The glow keeps its history when the picture shifts between a fence and what is behind it, and more shadow rays look for the light.
- **Reflections flicker around algae** ([#1](https://github.com/local-ai-demon/afterglow/pull/1)), for example at Swan's Pond. Zzyxz no longer sees it on an RX 9070 XT. It never showed on our RX 7900 XTX, so please tell us if it is gone for you.

### New setting: Lamp glow quality

F10 > Air and Water, below "Light in the air". It takes effect at once. Our test in Diamond City at night (Radeon RX 7900 XTX, 2560 x 1440, FSR Quality):

| Choice | Flicker compared with 0.8.0 | Cost a frame |
|---|---|---|
| 1 ray | 14% less | 0.19 ms, as in 0.8.0 |
| **2 rays (default)** | 24% less | 0.35 ms |
| 4 rays | 30% less | 0.65 ms |

### From 0.8.0

Path tracing and neural rendering are still **experimental** and off by default. What they do and which cards they need is in the [0.8.0 notes](https://github.com/local-ai-demon/afterglow/releases/tag/v0.8.0). [Where to put the neural rendering file](https://github.com/local-ai-demon/afterglow/blob/main/docs/neural_rendering.md).

**Install:** add the archive to your mod manager, or unpack it into the game's `Data` folder. Start the game with `f4se_loader.exe`. A graphics card with DXR 1.1 is needed. `Fallout4.exe` is never changed. Updating: replace the older version. If you use neural rendering and your mod manager empties the folder, put your `nvngx_dlssnr.dll` back in.

**Remove:** disable the mod, or delete `Data\F4SE\Plugins\Afterglow.dll` and the `Afterglow` folder beside it.

**Tested on** a Radeon RX 7900 XTX (Linux with Proton), on both game versions. **Not tested by us:** Windows, RX 9000, and NVIDIA and Intel cards. ENB and ReShade are not expected to work.

**Reporting a problem:** attach `Data\F4SE\Plugins\Afterglow\Afterglow.log` before starting the game again. Each start overwrites it. With Mod Organizer 2 it is in the "overwrite" folder. The log contains folder paths.

<sub>Neural rendering runs through Mochi (MIT) by mochizuki0323, RX 7000 version by mauri870. DLSS is by NVIDIA (NVIDIA RTX™), FSR by AMD; their licences are in the archives. Afterglow is not sponsored or endorsed by either.</sub>
