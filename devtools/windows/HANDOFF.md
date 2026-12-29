# Handoff: test Afterglow on Windows with an RTX 3070 Ti

You are Claude on a Windows laptop. Test Afterglow, an F4SE plugin for Fallout 4 that adds ray-traced lighting, on this machine and report
what works and what does not. Two copies of the game are installed: GOG and Steam. **Afterglow has never been run on Windows or on an NVIDIA
card.** Everything so far was tested on one Linux PC (Proton, Radeon RX 7900 XTX), so a failure here is a useful result, not a mistake of yours.

You are testing, not developing: do not change the source. The script has not been run on Windows either. If the script itself is wrong, fix it
and say what you changed.

## What there is to test

| Build | Game version | Where from |
|---|---|---|
| **A: v0.2.0-beta** | 1.10.163 only | [the release on GitHub](https://github.com/local-ai-demon/afterglow/releases/tag/v0.2.0-beta), `Afterglow.zip`, 59 MB, SHA-256 `ea9ce2d9af85aceb560e4da283e847cfd63a8b0900f301fb3af415ebc511a47d` |
| **B: v0.4.0** | one archive for each | [the release on GitHub](https://github.com/local-ai-demon/afterglow/releases/tag/v0.4.0): `Afterglow v0.4.0 - 1.10.163.zip` and `Afterglow v0.4.0 - 1.11.240.zip`. New: fire, explosions, water, DLSS |

- There is no way to build the plugin on Windows yet: use the archives. GitHub writes dots for the spaces in their names; that is fine.
- **Build B contains DLSS; build A does not** (there the card uses AMD's FSR, and "no DLSS" is not a fault). DLSS could not be tried on the AMD machine
  at all: this laptop is its first test. An RTX 30 card has no DLSS frame generation, so FSR's is right for it. Neither build has Reflex.

## Rules

- Ask the user before you download anything, and before you post anything (GitHub issues included).
- Ask whether the laptop is free: each run opens the game for one to five minutes. Never close a game you did not start.
- Never edit `Fallout4.exe`. Never delete saves. The script copies `Documents\My Games\Fallout4` before the first install; check that the copy is
  there before the first run. Both copies of the game may share that folder.
- One run at a time, on mains power, with the laptop's performance mode on. Say in the report if it ran on battery.

## Steps

Put `afterglow-test.ps1` and the archives in one folder outside the game folders, and open PowerShell there. If scripts are blocked, start them with
`powershell -ExecutionPolicy Bypass -File .\afterglow-test.ps1 ...`, which changes no setting.

1. **Find both games.** Steam: the libraries in `steamapps\libraryfolders.vdf`, then `common\Fallout 4`. GOG: ask, or look under
   `HKLM:\SOFTWARE\WOW6432Node\GOG.com\Games`. Go by the version `check` prints, not by the shop: 1.10.163 and 1.11.240 are supported.
2. **Check both.** `.\afterglow-test.ps1 check -Game "<folder>"`. Each needs its own F4SE from <https://f4se.silverlock.org>: **0.6.23** for 1.10.163,
   **0.7.9** for 1.11.240. If one is missing, ask the user to install it. If the game has another version, stop with that copy and report it.
3. **Install and run**, for each build on each game version it supports:

   ```powershell
   .\afterglow-test.ps1 install -Game "<folder>" -Zip ".\Afterglow v0.4.0 - 1.10.163.zip"
   .\afterglow-test.ps1 run -Game "<folder>" -Test quick
   ```

   Do `quick` first. If it fails, find out why before you run the rest. For Steam's version, Steam must be running and signed in.

   | Test | What it does | Builds |
   |---|---|---|
   | `quick` | Sanctuary at noon and at night, frame times | A, B |
   | `quick` with `-Set F4RHI_UPSCALER=fsr` | the same with FSR: compare picture and speed with DLSS | B |
   | `quick` with `-Set F4RHI_DLSS_RR=0` | DLSS without Ray Reconstruction | B |
   | `plain` | the same with ray tracing, smoke and fire off: what ray tracing costs | A, B |
   | `boston` | Boston Common, the heavy place | A, B |
   | `framegen` | frame generation and low latency on | A, B |
   | `fire` | four fires, night and day, new fire off (`fire0`) and on (`fire1`) | B |
   | `missile` | a real missile at the road, in slow motion | B |
   | `nuke` | a real mini nuke, in slow motion | B |

4. **Look at every picture** in the results folder. The numbers do not show a broken picture.
5. **Try it by hand with the user** (nothing can stand in for this): start `f4se_loader.exe` normally, load a save, look around with the mouse, open
   the pause menu and the Pip-Boy, press F10 for Afterglow's options, go through a door, Alt+Tab out and back.
6. **Clean up** if the user wants it: `.\afterglow-test.ps1 uninstall -Game "<folder>"`.

## What good looks like

In `summary.txt`:

- `finished`, and `suspicious lines: 0`. Explain every suspicious line that is there.
- `110 of 110 hooks in place` on 1.10.163, `113 of 113` on 1.11.240. Fewer: another plugin was first, or the program differs from the one known.
- `adapter (NVIDIA GeForce RTX 3070 Ti Laptop GPU ...) taken`. **If it names the graphics built into the processor, that is a serious finding.**
  Test again with `-Set F4RHI_ADAPTER=3070`.
- `raytracing tier: 11`.
- Build B: `DLSS: available 1` and `upscaler: DLSS`, and Ray Reconstruction not reported as missing. If DLSS is not available, the `DLSS:` lines give the
  reason (a driver that is too old is named there); quote them. Build A: `upscaler: FSR ...`, version 3.1 or 2.3.

In the pictures:

- `noon`, `night`: sharp, no black or missing areas, no crawling noise or speckles in the shade, shadows attached to things.
- `fire1`: solid flames with a yellow core, the road and grass around them lit, nothing burnt out to plain white. `fire0` is thinner and redder.
- `missile`: at least one of `t040`, `t045` and `t060` shows a fireball with houses and kerbs lit orange (the missile's flight varies, so the first
  may come before the hit). `t150` and `t300`: **dark again**; an orange street with no fire is a fault.
- `nuke` `t08` to `t26`: a flash, a glowing fireball, a mushroom cloud. White for a moment is right.

Frame times for comparison, RX 7900 XTX at 2560x1440 with FSR Quality, build B: Sanctuary about 8.5 ms, with four fires about 10.5 ms. Expect the
3070 Ti to be clearly slower: it is a smaller card with 8 GB. Report the resolution with every number. If memory runs short (long hitches, frame
times that keep rising), run again at 1920x1080.

## If it fails

- **No `Afterglow.log`:** F4SE did not load the plugin. `f4se.log` in the results says why.
- **The game starts but nothing scripted happens:** the switches did not reach the game, most likely because Steam started it again by itself.
  Say so, and test that version by hand.
- **A crash:** keep the results folder. `Afterglow.log` names the module and the offset (`access violation at ...`). Run `quick` once more to see
  whether it repeats, then narrow it down: `-Set F4RHI_GI=1`, `-Set F4RHI_GI=0`, then `-Set F4RHI_UPSCALER=fsr`, then `-Test plain`. For hooks, `-Set AFTERGLOW_HOOKS_OFF=lights`
  leaves out one group (names: the last column of `plugin/sites.txt`).
- **Device removed or hung** (`0x887a...`): note the driver version, and Windows' event log around that time.

## The report

One table: a row for each build, game version and test, with result, average and 1% low frame time, and anything seen in the pictures. Then the faults, worst
first, each with its results folder and whether it repeats. Then what you could not test. Give the user the report and the `results` folder to take
back to the developing machine. Logs contain folder paths, which can include the Windows user name: say so before anything is made public.
