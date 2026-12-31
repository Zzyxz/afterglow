# Afterglow 0.8.2 (hotfix)

**Choose the download for your game version**

| Fallout 4 | F4SE | Download |
|---|---|---|
| **1.10.163** | 0.6.23 | [Afterglow v0.8.2 - 1.10.163.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.8.2/Afterglow.v0.8.2.-.1.10.163.zip) |
| **1.11.240** | 0.7.9 | [Afterglow v0.8.2 - 1.11.240.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.8.2/Afterglow.v0.8.2.-.1.11.240.zip) |

### Fixed

- **Crash when the Pip-Boy opens with upscaling on** ([#6](https://github.com/local-ai-demon/afterglow/pull/6)). Found by a player, fixed by **[Zzyxz](https://github.com/Zzyxz)**. The Pip-Boy opened and closed without trouble in our tests on both game versions.
- **Another mod's upscaler beside Afterglow.** Shadows and bounced light lay in the wrong place, shade turned black, and the picture could be enlarged from its upper left corner. Afterglow now follows the other mod's render size and leaves its finished picture alone. Two functions of Direct3D 11 that such mods use were missing and are there now. Tested with "FSR3 DLSS XeSS - Upscaling" 1.5.3 (FSR). Set Afterglow's own Upscaling to Off when you use another one.
- **Held at 60 FPS on 120, 144 and 240 Hz displays.** With VSync on, the game asked for every second to fourth refresh. It now gets every one: 188 FPS instead of 60 in our test at 240 Hz.
- **Crashes when Windows runs short of memory.** A player's log ended with less than 1 GB left of RAM and page file together. Afterglow now holds textures back before that, and the log says so with advice ("memory: SHORT"). If you see it, let Windows manage the page file or make it larger.
- **Overlays on skin, such as tattoos, losing patches at most angles.** A layer drawn exactly on a surface no longer loses that tie. We could not reproduce the report, so please tell us if it is gone.
- **Faint square dots in dark rooms**, best seen in Vault 111 (also in 0.8.1). A single bright bounced ray could pass for a change of light and showed as a dot for a moment. In our test in Vault 111 the dots fell by 85%, to the level without bounced light. Real changes of light are followed as fast as before.
- **The view no longer jumps at door sills** in first person.
- **Invalid texture views are refused** as Direct3D 11 does, instead of reaching the graphics driver.
- **Frame generation looked uneven, and many pictures never reached the screen.** They waited behind the next frame's work and arrived in pairs, so one of two was lost. In our test at 100 pictures a second only 70 were seen; now it is 97 to 98, evenly spaced. At full speed the monitor showed 157 different pictures a second instead of 95. Measured with FSR on a Radeon under Linux. NVIDIA's DLSS frame generation uses the same part, but we could not test it.

### Works together

- **Atmospheric Rendering Overhaul (ARO)** is recognised at the start. Afterglow leaves the sky, clouds, fog, sunbeams, bounced light and water to it and keeps sun shadows, lamps, wet ground and upscaling. Nothing to set, and your choices return when ARO is removed. Tested outdoors by day with r1.0M1-beta.
- **True PBR of Community Shaders** (its development builds after 0.6.0): PBR ground showed one flat pale colour, with only its relief left. Bounced light now takes the surface's own colour there. While True PBR is on, Afterglow leaves gloss, metal, reflections, skin, hair and lamp light to it. Tested with build 0.6.1-dev.373 and Fallout 4 Vanilla PBR - Landscape on both game versions.
- **Newer features of Community Shaders**: Afterglow leaves hair to Hair Specular, skin to Skin, and wet ground to Wetness Effects when they are on.
- **Walking over bright, shiny floors with upscaling on**: the upscaler follows the floor's own pattern now where that is most of what you see, not the reflection in it. A player reported textures that shift while walking; this is a possible cause, not a confirmed one.
- The log now names the other F4SE plugins, and a `dxgi.dll` or `d3d11.dll` in the game's folder.

### New: Intel XeSS

- **XeSS upscaling (XeSS-SR)**, asked for by an Arc B580 player. F10, *Upscaler*: "Auto" now takes XeSS on Intel cards, and it can be picked on any card with shader model 6.4. It has the same modes as DLSS and FSR: Quality, Balanced, Performance and Native. Changing it needs a restart. On our Radeon it takes 0.8 ms a frame (FSR 4: 1.1 ms, FSR 3.1: 0.3 ms) and looks a little softer than FSR 4, with calmer branches and grass. If it cannot run, Afterglow uses FSR and says why in the log.
- **XeSS frame generation (XeSS-FG)**, together with Intel's low latency (XeLL). F10, *Frame generation by*: "Auto" takes it on Intel cards, and it can be picked on any card with shader model 6.4. On our Radeon every real frame got a generated one: 90 real frames shown as 181 a second. FSR is faster there (99 shown as 198), so "Auto" stays with FSR on Radeon cards. While XeSS makes the pictures, XeLL replaces the low latency of your card's maker.
- **Intel's low latency file (XeLL) is in the download now.** It was missing, so *Low latency* could not use it on Intel cards.
- **Not tested on an Intel card.** We have none: everything of Intel's was tested on a Radeon. If you play on Arc, please tell us how it runs. If something is wrong, set *Upscaler* and *Frame generation by* to AMD FSR.

### New settings (F10)

- **Picture brightness, contrast and saturation** (Colour). For a picture that looks washed out, try contrast 30 to 50. Menus are not changed. Off at first.
- **Half the bounced rays** (off at first): saves 0.4 ms a frame in Sanctuary by day and 0.6 ms in Diamond City at night.
- **FSR version**: FSR 3.1 takes 0.3 ms a frame where FSR 4 takes 1.1 ms. For Radeon cards that run FSR 4; needs a restart.

### Faster and better looking

- **Leaving a building loads much faster.** The world outside stays in memory while you are indoors. Leaving Faneuil Hall took 0.7 s of loading screen instead of 3.3 s on game version 1.10.163, and 0.7 s instead of 3.0 s on 1.11.240. The first visit to a place takes as long as before. With little free memory Afterglow leaves it out by itself. On at first; F10, "Keep the outdoors in memory", needs a restart.
- Indoors, where the sun gives no light, its shadows are no longer traced: 4.1 instead of 4.6 ms in Vault 111.
- The filters for lamps and bounced light are narrower: 0.13 ms less in Diamond City, and a little sharper.
- Metal on weapons reflects like metal.

(All times: Radeon RX 7900 XTX, 2560 x 1440, FSR Quality.)

### Known

- **The game can crash while it is closing** if somebody near you has just been speaking. It happens after you quit, so nothing is lost. 0.8.1 does the same; it is on the list for the next version.

### Thanks

Zzyxz for the Pip-Boy fix, and the player who sent the crash report. Several changes follow **[Fallout4-RT 1.4.4](https://github.com/theSchizz92/Fallout4-RT)** by theSchizz92 and its contributors warny and StarMrGamer, and the faster way out of buildings comes from iowispy's pull request 35 there. The XeSS part follows Fallout4-RT too.

### From 0.8.0

Path tracing and neural rendering are still **experimental** and off by default. What they do and which cards they need is in the [0.8.0 notes](https://github.com/local-ai-demon/afterglow/releases/tag/v0.8.0).

**Install:** add the archive to your mod manager, or unpack it into the game's `Data` folder. Start the game with `f4se_loader.exe`. A graphics card with DXR 1.1 is needed. `Fallout4.exe` is never changed. Updating: replace the older version. If you use neural rendering and your mod manager empties the folder, put your `nvngx_dlssnr.dll` back in.

**Remove:** disable the mod, or delete `Data\F4SE\Plugins\Afterglow.dll` and the `Afterglow` folder beside it.

**Tested on** a Radeon RX 7900 XTX (Linux with Proton), on both game versions. **Not tested by us:** Windows, RX 9000, and NVIDIA and Intel cards. ENB and ReShade are not expected to work.

**Reporting a problem:** attach `Data\F4SE\Plugins\Afterglow\Afterglow.log` before starting the game again. Each start overwrites it. With Mod Organizer 2 it is in the "overwrite" folder. The log contains folder paths.

<sub>Neural rendering runs through Mochi (MIT) by mochizuki0323, RX 7000 version by mauri870. DLSS is by NVIDIA (NVIDIA RTX™), FSR by AMD, XeSS by Intel; their licences are in the archives. Afterglow is not sponsored or endorsed by any of them.</sub>
