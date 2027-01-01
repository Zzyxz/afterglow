# Afterglow 0.8.3

**Choose the download for your game version**

| Fallout 4 | F4SE | Download |
|---|---|---|
| **1.10.163** | 0.6.23 | [Afterglow v0.8.3 - 1.10.163.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.8.3/Afterglow.v0.8.3.-.1.10.163.zip) |
| **1.11.240** | 0.7.9 | [Afterglow v0.8.3 - 1.11.240.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.8.3/Afterglow.v0.8.3.-.1.11.240.zip) |

**If you play 1.11.240, this is the one to get:** nearly all of Afterglow's own light shaders were missing there until now. Eight of the changes below were found, written and sent in by **[Zzyxz](https://github.com/Zzyxz)**.

### The big one: our lighting on 1.11.240

- **Afterglow's light shaders now run on game version 1.11.240** ([#15](https://github.com/local-ai-demon/afterglow/pull/15)). The newer game's own shaders differ from those of 1.10.163, and Afterglow only knew the older ones. So on 1.11.240 it replaced 2 of 193 and left the rest to the game, without an error. Now it is 193 of 193, as on 1.10.163.
- What that brings to 1.11.240, for the sun and the game's own lights: the softer, more natural highlights of **GGX lighting**, **Realistic skin**, **Realistic hair** and **Metal surfaces**. These settings were on in F10 before but did next to nothing there.
- It costs no measurable frame time: Diamond City's market 11.9 ms at night before and after, 12.5 ms by day before and after.
- On 1.10.163 the picture stays as it was.

### New setting

- **RT Light Level** ([#12](https://github.com/local-ai-demon/afterglow/pull/12)), F10, *Ray tracing*. **Off at first, because it changes how stealth plays.** The game works out by itself how brightly you are lit, and enemies use that number to see you. It counts most lamps through walls and knows nothing of the light Afterglow draws. With this on, rays measure the light that reaches you, so a spot that looks dark is dark for enemies too. In our test behind a wall in The Third Rail the game counted 29.8, and the rays found 4.6.
  - Sunlight and muzzle flashes stay as the game has them. Other people are not affected.
  - It can be switched while playing and costs about 0.02 ms a frame. It needs ray-traced indirect light and lamp shadows.
  - To see it work, type `player.getlightlevel` in the console with it on and off.

### Fixed

- **Crash while the game closes.** If somebody near you had just been speaking when you quit, the game could crash on its way out. Nothing was lost, but crash windows and logs appeared. There were two such places, both in the game's own code; Afterglow now guards both, on both game versions. We could repeat the crash every time before and no longer can.
- **Outdoor haze too thick and too bright over the sea**, best seen in the evening from the shore ([#8](https://github.com/local-ai-demon/afterglow/pull/8)). The haze did not know how high the water is and filled everything down to height 0.
- **Puddles missing with "Better water" and "Reflections" both off** ([#13](https://github.com/local-ai-demon/afterglow/pull/13)). "Wet streets" still did its work and took its time, but the result never reached the picture.
- **"Fill-light level" set to 1 while playing did nothing for lights already in view** ([#10](https://github.com/local-ai-demon/afterglow/pull/10)). Rooms could end up with a mix of old and new brightness. Values near 1 get there faster now too.
- **"Bounced light colour" hardly changed anything on AMD cards** ([#11](https://github.com/local-ai-demon/afterglow/pull/11)). The faster way of tracing that Radeon cards use left the setting out, and so did ReSTIR and the new "Half the bounced rays". At 100 %, the default, the picture stays the same.
- **Path tracing could hang with "Clean-up strength" at 1** once the camera stood still for a moment ([#9](https://github.com/local-ai-demon/afterglow/pull/9)). The filter was told to run about four billion times.
- **Hair shone in lights that have no highlights** with "Realistic hair" on ([#14](https://github.com/local-ai-demon/afterglow/pull/14)).
- **Some materials lost the light that shines through them from behind** with "Metal surfaces" off (#14).
- **Close-up faces are cheaper to draw with "Realistic skin" off**: two skin filters ran for every pixel, and one result was thrown away (#14).

### New since 0.8.1, if you skipped 0.8.2

0.8.2 came out on GitHub only, a few hours earlier. All of it is in here:

- **Intel XeSS**: upscaling (XeSS-SR), frame generation (XeSS-FG) and low latency (XeLL). "Auto" takes them on Intel Arc; you can pick them on other cards.
- **Frame generation looked uneven and many pictures never reached the screen.** Of 100 pictures a second 97 to 98 are shown now, instead of 70.
- **Leaving a building loads much faster**: 0.7 s instead of about 3 s in our test.
- **Fixed**: the crash when the Pip-Boy opens with upscaling on, the 60 FPS hold on 120 to 240 Hz displays, crashes when Windows runs short of memory, faint dots in dark rooms, and the view jumping at door sills.
- **Works beside** other upscaling mods, Atmospheric Rendering Overhaul and Community Shaders' True PBR.
- **New settings**: picture brightness, contrast and saturation; half the bounced rays; FSR version.

Every detail and number is in the [0.8.2 notes](https://github.com/local-ai-demon/afterglow/releases/tag/v0.8.2).

### Thanks

**Zzyxz**, for eight pull requests in one day, each with a clear explanation of what was wrong and how it was checked.

### Good to know

Path tracing and neural rendering are still **experimental** and off by default. What they do and which cards they need is in the [0.8.0 notes](https://github.com/local-ai-demon/afterglow/releases/tag/v0.8.0).

**Install:** add the archive to your mod manager, or unpack it into the game's `Data` folder. Start the game with `f4se_loader.exe`. A graphics card with DXR 1.1 is needed. `Fallout4.exe` is never changed. Updating: replace the older version. If you use neural rendering and your mod manager empties the folder, put your `nvngx_dlssnr.dll` back in.

**Remove:** disable the mod, or delete `Data\F4SE\Plugins\Afterglow.dll` and the `Afterglow` folder beside it.

**Tested on** a Radeon RX 7900 XTX (Linux with Proton), on both game versions, and beside Community Shaders 0.6.0 on 1.11.240. Zzyxz checked these changes on 1.11.240. **Not tested by us:** Windows, RX 9000, and NVIDIA and Intel cards. ENB and ReShade are not expected to work.

**Reporting a problem:** attach `Data\F4SE\Plugins\Afterglow\Afterglow.log` before starting the game again. Each start overwrites it. With Mod Organizer 2 it is in the "overwrite" folder. The log contains folder paths.

<sub>Neural rendering runs through Mochi (MIT) by mochizuki0323, RX 7000 version by mauri870. DLSS is by NVIDIA (NVIDIA RTX™), FSR by AMD, XeSS by Intel; their licences are in the archives. Afterglow is not sponsored or endorsed by any of them.</sub>
