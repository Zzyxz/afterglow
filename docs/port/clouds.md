# Clouds as volumes (F4RHI_CLOUDS, F4RHI_CLOUDSHADOWS)

`rhi/sky/clouds.inl` (host), `rhi/sky/clouds.hlsli` (shaders, compiled at run time on a thread of their own), `rhi/sky/cloud_noise.h` (noise volumes, 0.5 s on four threads).

- **Three layers**: heaps or a closed sheet (1.3 to 2.9 km), fields of small ones (4.2 to 4.9 km), threads of ice (9 km).
- **A map of the sky, not a march per pixel.** A 2048 x 2048 map of the whole sky (3072 with "Fine") is marched a sixty-fourth at a time, at most 75 parts a second. Two finished maps are always there; each is shifted by how far wind and eye have gone since it was made, and the older gives way to the newer while a third is made. No noise, no dependence on resolution or upscaler. A whole map costs about 10 ms on an RX 7900 XTX, so a part 0.15 ms.
- The maps hold how much sunlight and skylight the clouds send, their distance and what gets through, not colours: those are worked out each frame.
- **Where it is drawn**: the plugin wraps `BSSkyShader::SetupGeometry` (0x14287b130 / 0x14221b020). At the first draw of a cloud sheet (property type 3) into the world's picture ours are laid in, behind everything with a depth; the game's own sheets then get a colour of zero. Sky, sun, moon and stars are drawn before them, smoke, rain and glass after.
- **Weather**: class flags of the current and the last weather (+0xa6c, byte 11), mixed by the sky's own percentage: cover of each layer, how closed the sheet is, how thick. Weathers of one class differ a little by their form id. Colours come from the colours the weather gives its own flat clouds at this hour, so weather mods keep their palette.
- Time that was slept away, a jump to another place or a sudden other weather makes three maps in 24 frames.
- **Shadows**: a second map (512 x 512, 9 km of cloud, 3.6 km of land) of what gets through toward the ground; multiplied into the sun's light where the traced mask is applied. Closed skies cast almost none: the weather has dimmed its sun already.
- One game unit is 2.5/70 m of cloud: from below it looks the same as full size, and a valley gets several shadows.
- With Community Shaders' "Cloud Shadows" on, both options are held off.
