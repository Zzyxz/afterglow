# Intel XeSS Frame Generation (`F4RHI_FGMAKER=xess`)

Intel's frame generation (XeSS-FG 1.3.1, XeSS SDK 3.0.2) beside NVIDIA's and AMD's. F10 > *Frame generation by*; a restart applies it. *Auto*: NVIDIA DLSS on
RTX 40 and newer, XeSS on Intel cards, else AMD FSR. FSR and XeSS run on cards of every maker (shader model 6.4). One that cannot run gives way to the next, and the log says why.

## How it differs

DLSS and FSR hand over a generated picture, and our own thread presents it (`rhi/fg/f4fg.*`). XeSS-FG **is a swap chain**: it makes the pictures inside
`Present` and times them itself, on Intel cards through their driver. It works only together with XeLL, Intel's low latency, which gets the same frame numbers.

- `rhi/fg/f4xefg.*`: Intel's library behind a small interface. `rhi/fg/xess_fg.inl`: the game's side.
- `SwapChain::Replace` (`rhi/native/n11_device.h`) lets go of the real swap chain and puts Intel's in its place. The layer goes on copying its picture into the
  current back buffer and presenting. If that fails, an ordinary swap chain is made again and FSR is tried. It is refused while somebody else (an overlay) holds the old one.
- `XePresentHook`, before each of those presents: frame number, depth, motion, the picture without the interface, camera. Menus, loading screens and pause: switched off.
- `LowLatencyStart`: XeLL's sleep at each frame's start. It also keeps the pictures shown just under the display's rate (`minimumIntervalUs`; generated ones count).
  The card maker's own low latency is off meanwhile and comes back when frame generation is switched off.
- Displays below 130 Hz follow the same rules as our own frame generation (`XeRoom`).
- The interface is moved by the network with the rest, as Intel advises. In a quick turn small moving marks on the compass bend a little.

| Switch | Default | |
|---|---|---|
| `F4RHI_FGMAKER` | `auto` | `auto`, `dlss`, `fsr`, `xess` |
| `F4RHI_XEFG_UI=1` | off | the interface is taken from the finished picture and laid over the generated one instead |
| `F4RHI_XEFG_SHOW` | 0 | tests: 1 shows only generated pictures, 2 marks them, 3 both |
| `F4RHI_XESS_CHECK=1` | off | Intel's own messages at every level, in the log |

## Measured

Radeon RX 7900 XTX, Proton, 2560 x 1440 at 240 Hz, Quality, Sanctuary at 10:00, 2026-12-31:

| | Real frames a second | Pictures sent a second |
|---|---|---|
| without frame generation (XeSS upscaling) | 109 | 109 |
| FSR frame generation (FSR upscaling) | 99 | 198 |
| XeSS-FG (XeSS upscaling) | 90 | 181 |

Checked: both game versions, standing, turning, walking, doors and loading screens, HDR10, beside Community Shaders 0.6.0, switched off and on in play,
switched on in a game that started without it, without Intel's file, quitting.

**Not checked: any Intel card.** There up to three pictures between two are possible (`F4RHI_FG=3` or `4`; F10 offers 2x) and the driver does the timing. Not checked either: Windows, NVIDIA cards.

## The presenting thread's own queue

Comparing the two on the monitor showed a fault in our own: `f4fg` sent out 100 evenly spaced pictures a second and **70** reached the screen. They were presented on
the game's queue, behind the work of the next frame, and arrived in pairs, 3 ms and 17 ms apart; of two that come together only the later one is seen. Now the swap
chain is on a high priority queue of its own (`N11_SwapChainOn`), and a picture is copied into the back buffer as soon as it is ready.

| Seen on the monitor (gamescope, 240 Hz) | Before | Now |
|---|---|---|
| FSR frame generation, 100 pictures sent a second | 70 | 97 to 98 |
| of them for the even 2 or 3 refreshes | 4 % | 87 % |
| FSR frame generation at full speed, while recorded | 95 | 157 |

DLSS frame generation goes through the same thread; it could not be tried here. `F4RHI_FG_QUEUE=0`: as before.
