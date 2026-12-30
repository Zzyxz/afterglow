# Handoff: test Afterglow 0.6.0 on Windows with an RTX 3070 Ti

You are Claude on a Windows laptop. Test Afterglow, an F4SE plugin for Fallout 4 with ray-traced lighting, on this machine and report what works and
what does not. Two copies of the game are installed: GOG and Steam. **0.6.0 is not released: your report decides whether it can be.** All of it was tested
on one Linux PC (Proton, Radeon RX 7900 XTX) only. Nothing new in it has run on Windows or on an NVIDIA card, so a failure is a useful result.

You are testing, not developing: do not change the plugin's source. The script has not been run on Windows either (its lists of game commands have been, on
Linux). If the script itself is wrong, fix it and say what you changed.

## What there is to test

| Archive (beside this file) | SHA-256 |
|---|---|
| `Afterglow v0.6.0-test - 1.10.163.zip` | `299d589aa905bfdb24e9126fc06a7f6e78e08593891fffe358c3c64836228dfc` |
| `Afterglow v0.6.0-test - 1.11.240.zip` | `e4cf360e658d6818d697c1da279999c38cca7f3b6dca185dd37d48d564491b50` |

Check both sums first. They hold DLSS and FSR. Do not pass them on. To compare with the released version, ask the user before you download 0.5.0 from
[GitHub](https://github.com/local-ai-demon/afterglow/releases/tag/v0.5.0).

New since 0.5.0: clouds with volume and their shadows, ground fog and light shafts, your own shadow, wet streets with puddles, rainbows, HDR10, NVIDIA Reflex,
and fixes for three reports by players: a load that never ended, very few frames with frame generation, a grainy picture on an RTX card.

## Rules

- Ask the user before you download anything, and before you post anything (GitHub issues and Nexus included).
- Ask whether the laptop is free: each run opens the game for one to five minutes. Never close a game you did not start.
- Never edit `Fallout4.exe`. Never delete saves. The script copies `Documents\My Games\Fallout4` before the first install; check that the copy is there
  before the first run. Both copies of the game may share that folder.
- One run at a time, on mains power, with the laptop's performance mode on. Say in the report if it ran on battery.

## Steps

Keep this folder outside the game folders and open PowerShell in it. If scripts are blocked, start them with
`powershell -ExecutionPolicy Bypass -File .\afterglow-test.ps1 ...`, which changes no setting.

1. **Find both games.** Steam: the libraries in `steamapps\libraryfolders.vdf`, then `common\Fallout 4`. GOG: ask, or look under
   `HKLM:\SOFTWARE\WOW6432Node\GOG.com\Games`. Go by the version `check` prints, not by the shop: 1.10.163 and 1.11.240 are supported.
2. **Check both.** `.\afterglow-test.ps1 check -Game "<folder>"`. Each needs its own F4SE from <https://f4se.silverlock.org>: **0.6.23** for 1.10.163,
   **0.7.9** for 1.11.240. If one is missing, ask the user to install it. If the game has another version, stop with that copy and report it.
   Note the other F4SE plugins it lists. Note the display's refresh rate too, and whether the picture goes to the laptop's own screen.
3. **Install and run**, first on one game version, then on the other:

   ```powershell
   .\afterglow-test.ps1 install -Game "<folder>" -Zip ".\Afterglow v0.6.0-test - 1.10.163.zip"
   .\afterglow-test.ps1 run -Game "<folder>" -Test quick
   ```

   Do `quick` first. If it fails, find out why before you run the rest. For Steam's version, Steam must be running and signed in.
   The first start compiles pipelines and can take minutes; use `-Seconds 600` for it.

   | Test | What it does | On |
   |---|---|---|
   | `quick` | Sanctuary at noon and at night, frame times | both |
   | `fresh` | the same with nothing chosen: what a new player gets, frame generation included | both |
   | `loads` | ten loads one after another | both |
   | `rain` | rain on Boston Common: puddles grow, then dry; the same street without them | both |
   | `sky` | clear (with our clouds and the game's), overcast, foggy, evening, night | both |
   | `shadow` | your own shadow at 17:00, looking down | both |
   | `lake` | clouds and shore in the water | both |
   | `framegen` | frame generation and Reflex on | both |
   | `fgsync` | the same with vertical sync asked for | both |
   | `boston` | the heavy place | both |
   | `quick -Set F4RHI_DLSS_RR=0` | DLSS without Ray Reconstruction | one |
   | `quick -Set F4RHI_UPSCALER=fsr` | FSR on this card | one |
   | `plain` | ray tracing and the new features off: what they cost together | one |
   | `fire`, `missile`, `nuke` | as in 0.4.0; only to see that nothing broke | one |
   | `hdr` | HDR10; only if the user has an HDR display and has switched HDR on in Windows | one |

   Runs marked "one" may be done on either version.
4. **Look at every picture** in the results folder. The numbers do not show a broken picture.
5. **Try it by hand with the user** (nothing can stand in for this). Start `f4se_loader.exe` normally and:
   - load a save, look around, open the pause menu and the Pip-Boy, go through a door, Alt+Tab out and back;
   - press F10 for Afterglow's options, and open them under Settings > Display too (a player said F10 did nothing);
   - walk through rain (`fw 1ca7e4` in the console), sleep or wait an hour, look at the puddles again: jumps, flicker, crawling;
   - turn quickly with frame generation on: tearing, ghosts, mouse delay. Then "Low latency" off and on: can the user feel a difference?
   - HDR, if there is such a display: does the picture look right to the user, or washed out?
6. **Other mods, only if the user wants it:** Community Shaders, High FPS Physics Fix and Addictol are meant to work beside it. Run `quick`, `rain` and `fgsync`
   again with what is installed. Do not install mods yourself.
7. **Clean up** if the user wants it: `.\afterglow-test.ps1 uninstall -Game "<folder>"`.

## What good looks like

In `summary.txt`:

- `finished`, and `suspicious lines: 0`. Explain every suspicious line that is there.
- `111 of 111 hooks in place` on 1.10.163, `114 of 114` on 1.11.240. With High FPS Physics Fix fewer: ours for the game's speed stay out (94 of 111 with it on 1.10.163).
- `adapter (NVIDIA GeForce RTX 3070 Ti Laptop GPU ...) taken`. **If it names the graphics built into the processor, that is a serious finding.**
  Test again with `-Set F4RHI_ADAPTER=3070`.
- `raytracing tier: 11`, `DLSS: available 1`, `upscaler: DLSS`, and Ray Reconstruction in use. If one is missing, quote the `DLSS` lines: they give the reason.
- `loads`: `finished`. **`TIME OUT` here is the fault a player reported**: say after which `coc` the log stops.
- `framegen`: an RTX 30 card has no DLSS frame generation, so FSR's is right. The low latency and Reflex lines say that NVIDIA Reflex is on, without an error code.
- `framegen` and `fgsync`: compare the two. The rendered interval should be about the same, and `inside the system's Present` well under a millisecond in both.
  **Many milliseconds there is the few-frames fault.** On a display below 134 Hz most frames have no generated picture: that is meant, and the log says so.
- `the card's whole frame`: put these lines of every test in the report. They say whether the card or the processor sets the pace.

In the pictures:

- `noon`, `night`: sharp, no black or missing areas, no crawling noise or speckles in the shade. **Grain in `fresh` matters most: a player with an RTX 4070 Ti Super
  called the picture "super grainy / pixelated".** Look at both at full size and compare with `F4RHI_DLSS_RR=0` and FSR.
- `rain1` to `rain2`: more water on the ground, rings from drops. `rain_off`: the game's own dull ground. `after`: puddles mirror sky and buildings, no rings.
  `dry`: the puddles are gone (they dry 18 times as fast in this test as in play).
- `clear`: soft clouds with depth, no blocks or stripes; `clear_off` is the game's own sky. `foggy`: dense, white, no bands. `night`: stars, dark clouds.
- `look1`: two legs' shadow ahead of you, in one piece. `look2` looks the other way: no shadow is right.
- `lake`: clouds and trees in the water, no white edge along the shore.
- `fire1`: solid flames with a yellow core. `missile` `t150`, `t300`: dark again. `nuke` `t08` to `t26`: a flash, a fireball, a mushroom cloud.

Frame times for comparison, RX 7900 XTX at 2560x1440, FSR Quality: Sanctuary about 8.5 ms, rain in Boston about 10 ms or a little more. Expect the 3070 Ti to be
clearly slower: it is a smaller card with 8 GB. Report the resolution with every number. If memory runs short (long hitches, frame times that keep
rising), run again at 1920x1080. Single features can be switched off to find an expensive one: `-Set F4RHI_WETGROUND=0`, `F4RHI_CLOUDS=0`, `F4RHI_GI=1`.

## If it fails

- **No `Afterglow.log`:** F4SE did not load the plugin. `f4se.log` in the results says why.
- **The game starts but nothing scripted happens:** the switches did not reach the game, most likely because Steam started it again by itself.
  Say so, and test that version by hand.
- **A crash:** keep the results folder. `Afterglow.log` names the module and the offset (`access violation at ...`). Run the test once more to see whether it
  repeats, then narrow it down: `-Set F4RHI_LOWLATENCY=0`, `-Set F4RHI_DLSS_RR=0`, `-Set F4RHI_UPSCALER=fsr`, `-Set F4RHI_GI=1`, then `-Test plain`. For
  hooks, `-Set AFTERGLOW_HOOKS_OFF=lights` leaves out one group (names: the last column of `plugin/sites.txt` in the source).
- **Device removed or hung** (`0x887a...`): note the driver version, and Windows' event log around that time.

## The report

Write `REPORT.md` in this folder. One table: a row for each game version and test, with result, average and 1% low frame time, and anything seen in the
pictures. Then the faults, worst first, each with its results folder and whether it repeats. Then what you could not test. End with one line: ready to
release, or not, and why. The user takes `REPORT.md` and the `results` folder back to the developing machine. Logs contain folder paths, which can include
the Windows user name: say so before anything is made public.
