# Afterglow 0.9.0

**Choose the download for your game version**

| Fallout 4 | F4SE | Download |
|---|---|---|
| **1.10.163** | 0.6.23 | [Afterglow v0.9.0 - 1.10.163.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.9.0/Afterglow.v0.9.0.-.1.10.163.zip) |
| **1.11.240** | 0.7.9 | [Afterglow v0.9.0 - 1.11.240.zip](https://github.com/local-ai-demon/afterglow/releases/download/v0.9.0/Afterglow.v0.9.0.-.1.11.240.zip) |

### New

- **Much less mouse delay.** From moving the mouse to the finished picture: 15 ms instead of 35 to 39 ms with low latency off, or 29 to 30 ms with it on, at the same frame rate. It works with and without frame generation, on every make of card.
- **Low latency on cards and drivers that bring none of their own.** Afterglow then times the frames itself, also without frame generation. In our test it did as well as AMD Anti-Lag 2.
- **Doors take half the time.** The game keeps the screen black for 1.5 s and fades for another second after every door, however fast it loaded. F10, *Performance*, *Time at doors*: about 1.6 s instead of 3.3 s, or 1.1 s with the fastest choice.
- **Saving freezes the game for a shorter time**: about 70 ms instead of 115 to 120 ms. Saves work without Afterglow as before.
- **Neural rendering (DLSS 5) on NVIDIA cards (experimental, not tested by us).** With DLSS on, NVIDIA's own software runs its own network, on the cards NVIDIA allows. F10 says so if it does not run on yours. You add NVIDIA's file yourself, as on AMD cards. If you have such a card, please tell us how it goes.
- **Highlights** (F10, *Reflections*): switch to the game's own highlights. All metal then looks exactly as the game and your mods draw it.

### Tested with

- **An NVIDIA RTX 3070 Ti laptop** (8 GB, Windows 11, driver 616.92, 1.10.163, 2560 x 1440, DLSS Quality, HDR) with a test version: DLSS, Ray Reconstruction and path tracing, no crawling light and no flickering hand, where 0.7.0 showed both in the same spot. NVIDIA's neural rendering asks for a newer card and was refused there.
- The collection **Vault Boy 101 Total Overhaul** (517 of its 521 mods; four files were refused by Nexus Mods) on 1.10.163: all 131 hooks in place, no crash with the finished build; streets, rooms, saving and loading, the Pip-Boy and F10 tried.
- **A StoryWealth** (Nexus collection, 965 files, 735 plugins, 77 other script extender plugins, game 1.10.163): doors, saves, Pip-Boy, a tour through the city and its rooms.
- Addictol, High FPS Physics Fix, Buffout 4, X-Cell, Draw Calls Reducer, Community Shaders with Vanilla PBR.
- Apart from the laptop, everything on one PC with an AMD card under Linux. Collections under Linux need Microsoft's Visual C++ runtime in the game's Proton folder, or some of their mods end the game.

### Fixed

- **Great fires no longer fill a whole square with orange fog** (Faneuil Hall at night). The glow of lamps and fires in the air now thins with the distance from them; close to a lamp it is as before.
- **Shadows and bounced light of leaves, vines, fences and grates with large textures.** The ray-traced scene kept a small copy of each texture, drawn once. When the game brought the real texture in later, which it does with most 2K and 4K texture mods, the copy stayed wrong: in one large mod list 231 see-through textures and 947 surface colours, and in 1.11.240 without any mods 55 and 185. Some vines and trees cast the shadow of a solid sheet because of it or because of the small versions inside a texture. They are now drawn again when the game swaps a texture.
- **Finer see-through shadows.** What lets light through is now kept at 512 x 512 for each texture instead of 128 x 128, so thin twigs and wires keep their shape. It takes 32 MB of video memory.
- **DLSS Ray Reconstruction with ReSTIR: no more crawling grain on walls.** ReSTIR keeps good rays over several frames and shares them between neighbours, which our own denoiser is made for; NVIDIA's model took the repeated rays for detail. With Ray Reconstruction on, plain rays, one for every pixel, now take ReSTIR's place. Path tracing with Ray Reconstruction drops its ray reuse for the same reason. ReSTIR stays as it is with every other upscaler and denoiser.
- **DLSS Ray Reconstruction: the flickering dots on your hands and weapon in dark rooms are gone**, with ray-traced bounced light and with path tracing. The brightness is unchanged. Hands and weapon also darken themselves now where they lie close together. Checked on an RTX 3070 Ti laptop.
- **Metal from mods looked wrong**, above all on 1.11.240 since 0.8.3, such as dpillari's power armors and weapons and PrincessAries' Mechanist armor.
  - Reflections had lost the strength their authors gave them and looked dull, even with *Metal surfaces* off. They are back.
  - With *Metal surfaces* on, patinated armor turned nearly white. Armor, weapons, robots and everything from mods now shine as much as their own textures say, and keep their colour.
  - Under path tracing such metal was brightened twice, which could turn weapons white.
- **Rooms lit by lighting mods** such as *Enhanced Lights and FX* (found with the collection *A StoryWealth*):
  - A bright lamp far above the roof, which such mods use as a sun, filled the whole room with white fog.
  - The helper lights these mods build their rooms from were dimmed and shadowed, so the dark side went nearly black. Lights placed by mods now shine as their authors made them; *Fill-light level* still moves them.
  - Thin white lines stood on edges that mirror a lamp behind a wall. This could happen in the plain game too.
- *Full size after upscaling* stood on the Reflections page; it is on Neural Rendering.
