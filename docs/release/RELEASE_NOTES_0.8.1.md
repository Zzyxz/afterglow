# Afterglow 0.8.1 (draft, not released)

**Fixed, thanks to Zzyxz (pull requests 1, 3 and 4)**

- **Crash a few seconds after loading with some mod lists.** The game sometimes writes to parts of a texture that do not exist. Direct3D 11 ignores that; in Afterglow it could stop the graphics device. Such writes are now left out.
- **Lamp glow flickers less** at fences and on dark walls. New in F10 > Air and Water: **Lamp glow quality**. Diamond City at night, RX 7900 XTX, 2560 x 1440, FSR Quality, compared with 0.8.0:

| Choice | Flicker | Cost a frame |
|---|---|---|
| 1 ray | 14 % less | 0.19 ms (as 0.8.0) |
| 2 rays (default) | 24 % less | 0.35 ms |
| 4 rays | 30 % less | 0.65 ms |

- **Water level with algae** (Swan's Pond) no longer flickers on an RX 9070 XT, as Zzyxz reports. We could not see the flicker on our card; the water looks as before there.
