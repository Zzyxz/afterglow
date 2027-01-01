# Neural rendering (DLSS 5): where to put the file

**Experimental and off by default.** It is heavy and can show glitches. Afterglow's download already has everything except one file from NVIDIA.
That file is NVIDIA's property and is not in the download. You add your own copy: no installer, no script, nothing to convert.

## What you need

| | |
|---|---|
| AMD card | **Linux (Proton):** Radeon RX 7000 or RX 9000. **Windows:** Radeon RX 9000. Runs through Mochi. |
| NVIDIA card (new in 0.9.0) | NVIDIA's own software runs it, on the cards NVIDIA allows. NVIDIA announced it for the RTX 50 series. A current driver is needed. |
| Tested so far | RX 7900 XTX on Linux. **RX 9000, RTX 50 and Windows are built but not tested yet.** An RTX 3070 Ti was refused by NVIDIA's software, as expected. |
| Not supported | Intel cards, and RX 7000 on Windows |
| Upscaling | On, any quality level: FSR on AMD cards, DLSS on NVIDIA cards (each uses it by itself) |
| Picture | SDR. It does nothing while HDR output is active. |
| File | `nvngx_dlssnr.dll`, version **310.9.16** |
| Free disk space | about 530 MB (the file, and the two networks made from it) |

## 1. Check the file

Games with DLSS 5 usually have `nvngx_dlssnr.dll` beside their own `.exe`. Copy it; do not move it.

- Windows: right-click it > Properties > Details. *File version* must be **310.9.16.0**.
- Size: 266,424,944 bytes. SHA-256: `2bc19bc09a7b89dd44f73e2ac0108fcc586e2154bdd0830f242f4f040e28789f`
- If you have a `.zip`, take the `.dll` out first. Do not rename it.
- `nvngx_dlss.dll`, `nvngx_dlssd.dll` and `nvngx_dlssg.dll` are other files. They come with Afterglow. Leave them as they are.

## 2. Put it here

```
Fallout 4\Data\F4SE\Plugins\Afterglow\nvngx_dlssnr.dll
```

It lies beside the other `nvngx_` files, like this:

```
Fallout 4
  Data
    F4SE
      Plugins
        Afterglow.dll
        Afterglow
          nvngx_dlss.dll          (comes with Afterglow)
          nvngx_dlssd.dll         (comes with Afterglow)
          nvngx_dlssg.dll         (comes with Afterglow)
          nvngx_dlssnr.dll        <-- your file goes here
          Mochi                   (comes with Afterglow, leave it alone)
```

- **By hand or with Vortex:** open the game's folder (Steam: right-click Fallout 4 > Manage > Browse local files) and follow the path above.
- **Mod Organizer 2:** right-click Afterglow > Open in Explorer, then `F4SE\Plugins\Afterglow`. The game's own `Data` folder works too. The files made
  from it may appear in `overwrite`; leave them there.

## 3. Start the game

1. Start it with `f4se_loader.exe` as always. Afterglow finds the file and prepares the network once. That takes a few seconds, plus up to a
   minute for your graphics card's driver the first time. On Windows this happens when you switch it on, not at the start.
2. In the game press **F10 > Neural Rendering** and switch **Neural rendering** on.
3. The picture changes once it is ready. Until then it looks as before.

**Good first settings:** Network resolution 60 %, Passes 2, Fast passes Stretched. For bright, less blue overcast days set Neutral colours to 100.
Too slow? Lower Network resolution first.

You can leave the file where it is. After an update of Afterglow the network is made from it again if needed.

## If it does not work

Choose the *Neural rendering* row in F10 and switch it on: the reason stands in the box below. `Afterglow.log` has the details in the lines with `Mochi:` (AMD) or `neural rendering:` (NVIDIA).

| F10 says | What to do |
|---|---|
| Put nvngx_dlssnr.dll 310.9.16 into ... | The file is not in the folder above, or has another name. |
| Your nvngx_dlssnr.dll is not the right one | Another version, or a damaged file. Check version and size. |
| Could not save the network | The game's folder is write-protected. Move the game out of `Program Files`, or allow writing to `Data\F4SE\Plugins\Afterglow`. |
| Afterglow's Mochi folder is missing or incomplete | Install the Afterglow download again. |
| It works on a normal (SDR) picture only | Switch HDR output off (F10 > Picture) and restart. |
| This graphics card is not one Mochi supports | See *What you need*. |
| On Windows this needs an RX 9000 card so far | RX 7000 works on Linux only for now. |
| NVIDIA's software does not run this network on your graphics card | NVIDIA decides which cards may run it. Afterglow does not work around that. |
| NVIDIA's software asks for a newer graphics driver | Update the NVIDIA driver. |
| NVIDIA's software could not start the network | See `Afterglow.log`; please send it to us. |
| Put NVIDIA's nvngx_dlssnr.dll into ... and start the game again | NVIDIA cards: the file must be there when the game starts. |
| The game ended while this was starting last time | Afterglow left it off to be safe. Switch it off and on to try again. |
| Too heavy for this card | Choose a lower Network resolution or fewer Passes. |

After you have swapped the file, switch the row off and on. No restart is needed.

**To remove it:** delete `nvngx_dlssnr.dll`, and in `Mochi` every `dlssnr.bin` and `dlssnr-small.bin`.

## Credits

Neural rendering runs through [Mochi](https://gitlab.com/mochizuki0323/DLSSNR-AMD) by mochizuki0323 and its [RX 7000 version](https://github.com/mauri870/DLSSNR-RDNA3)
by mauri870 (MIT). Licences: `Afterglow\Mochi\LICENSES.txt`. The network is NVIDIA's. Afterglow is not made, sponsored or endorsed by NVIDIA or AMD.
