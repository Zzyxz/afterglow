# Shaders prepared at the first start

From Fallout4-RT 1.4.1 (`rhi/native/n11_plan.h`), with a picture, Esc and lists for both game versions.

`Data/F4SE/Plugins/Afterglow/shader-list.bin` names about 88,000 combinations of the game's shaders and drawing states: hashes and states, no
shader code. If it is there, the first start compiles them while `banner.jpg` and a bar are shown, for 60 seconds at most; what is left then, or
after Esc, is compiled behind the game. The result is kept in `pipelines.bin.plan` beside the list. A new graphics driver makes it start again.
`F4RHI_PSOPLAN=0` switches it off. With Community Shaders it is off by itself (`rhi/options/community.h`).

## Measured

RX 7900 XTX, Proton, 1440p with FSR Quality, 2026-12-30, driver cache empty. One run each; the second had the game's files in memory.

| 1.10.163 | without | with |
|---|---|---|
| first start waits | 0 s | 30 s |
| shader compiles over 20 ms while playing, in 100 s through four places | 8 (longest 364 ms) | 1 (31 ms) |
| longest frame in five stretches of 10 s, no loading screen in them | 348, 35, 131, 91, 194 ms | 48, 13, 58, 17, 91 ms |

1.11.240 with the list: 33 s, no compile over 20 ms. The average frame rate does not change.

Size of `pipelines.bin.plan`: 1.2 GB with the driver's own cache off, 9 MB with it on (Mesa). Upstream names 0.8 GB for an RTX 5090.
Not checked: Windows, NVIDIA and Intel cards.

## Making the lists

`devtools/pso_scan.py` reads the game's `Data` folder (materials, meshes, shader package); `devtools/psoscan/seen.tsv` adds combinations seen
while playing. The lists are not in this repository; `plugin/package.sh` takes them from `../toolchain/shader-lists/GAME.bin`.
