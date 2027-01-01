# The engine itself: mouse, doors, saves, sound (0.9.0)

Code: `rhi/hitch/engine.inl`, `rhi/fg/own_start.inl`, `rhi/hitch/save_pack.h`. Measured on one PC (RX 7900 XTX, i9-13900KF, Linux, Proton), 2560 x 1440.

## The mouse

The game's loop is: Windows' messages, then the work of the frame, then Present. The low latency wait sits at Present, so what the mouse did during
the wait was picked up a frame later. `F4RHI_INPUT_LATE=2` (default) holds the job that reads the devices until the wait is over and then takes the
mouse messages that have come in since. 1: only takes the messages after the wait. 0: as the game has it. The wait for the gate ends by itself after
30 ms; after 20 such cases it is left off for the rest of the run.

Without frame generation the same wait is made by `own_start.inl` on any card: the next frame starts just in time for the card to be free.

Hand to finished picture, native resolution, median of 16 to 20 real mouse movements (`flick N` in the console list: SendInput, then the first Present
of a picture in which the player has turned):

| | 1.10.163 | 1.11.240 |
|---|---|---|
| low latency off | 39 ms | 35 ms |
| low latency on, as in 0.8.3 | 30 ms | 29 ms |
| low latency on, 0.9.0 | 12 to 15 ms | 15 ms |

No change in frame rate. What the display needs comes on top in every row.

## Doors

The game keeps the screen black for 1.5 s and fades for 1 s after every load door, whatever the loading took. `F4RHI_DOORS=1` (default; F10 >
Performance > Time at doors): 0.3 and 0.5 s. 2: no loading picture at all when the other side is still in memory, 0.1 and 0.35 s. 0: as the game has it.
Museum of Freedom, in and out: 3.3 s -> 1.6 s (1) -> 1.1 s (2).

## Saving

Most of the freeze is zlib setting itself up once for each of about 5,400 short records. `F4RHI_SAVEPACK=1` (default) packs records of 32 to 8,192
bytes with a small packer of our own that writes ordinary zlib streams; the game unpacks them itself, with or without Afterglow. The files are 1 to 12 %
larger. Longest frame while saving: 119 -> 71 ms (1.10.163), 115 -> 67 ms (1.11.240). 200,000 random records packed and unpacked without a difference
(`rhi/hitch/test/save_pack_test.cpp`).

## Smaller things

- `F4RHI_AUDIOSLEEP=8`: the sound thread looks for new sounds every 8 ms instead of 33.
- `F4RHI_GAME_LOADPOLL=5`: the loader looks every 5 ms whether it is done. Not measured apart from the doors.
- `F4RHI_SAO=auto`: the game's own ambient occlusion rests while the traced light has its own. No difference in speed or picture could be measured.

## Tried and left out

| Idea | Result |
|---|---|
| Spread the attaching of cells over frames (`F4RHI_CELLMS`, off) | longest step 4 to 6 ms downtown, with and without |
| More job threads | jobs take 0.1 ms or less; the drawing thread is the limit |
| Culling on several threads | slower: 10.9 instead of 9.0 ms |
| The rain's height map less often | 6.44 and 6.53 ms, no difference |
| Saving in the background | would win 3 to 6 ms at some risk |
