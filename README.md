# MFoMT Recomp

**Harvest Moon: More Friends of Mineral Town, running as a native Linux and Windows program.**

![Summer in Mineral Town with the HD-2D diorama camera](docs/hero.jpg)

The game code is translated from the original ROM to C++ and compiled for your PC. There is no ROM in this repository. You bring your own copy of the US version, and the build reads it.

## HD-2D mode

An optional mode that lights the original pixel art. It is off by default.

![The same street with HD-2D off, with light and shadow, and with the diorama camera](docs/modes.jpg)

- **Light and shadow** keeps the original camera and adds a sun that follows the game clock, long shadows, soft focus and glow.
- **Diorama** adds a tilted camera. Houses, trees and people stand up from the ground. Indoors the camera stays straight.

No new art is involved. The game already stores ground, standing objects and roofs on separate layers, so the port works out the height of each pixel from them.

![The same street in spring, summer, autumn and winter](docs/seasons.jpg)

## Features

| | |
|---|---|
| **Picture** | 3:2, 16:10, 16:9, 21:9 or fit to window. Smooth xBR filter or original pixels. Translucent dialogue box. |
| **Motion** | Optional interpolation at your monitor's refresh rate, with original pixels and HD-2D off. |
| **Controls** | Keyboard, mouse, and Xbox, PlayStation, Switch and generic pads, several at once. Remapping, turbo, always run, vibration. |
| **Comfort** | Nine save state slots, rewind, fast forward. |
| **Pace** | Optional clock speed, stamina, fatigue and minimum money settings. All off by default. |
| **Modding** | Export sprites and maps to PNG, edit them, and pack the changes into an `.ips` patch. |

The launcher is in English. The options that this port adds are in Brazilian Portuguese for now.

## Build

You need Linux, Python 3.12 or newer, CMake, Ninja, a C++ compiler, SDL2 and about 3 GB of free disk. The Windows version is cross-compiled from Linux, and the script downloads that toolchain.

```sh
git clone --recurse-submodules https://github.com/luismedeis91/MFoMT-Recomp.git
cd MFoMT-Recomp
mkdir rom && cp /path/to/your/rom.gba rom/mfomt_us.gba
python3 build.py linux      # or: windows, all
./dist/linux/MFoMTRecomp
```

The script checks the ROM before it starts. The expected SHA-1 is `3aa4d46cbbf152e440942acd5f5d37ddc7b05e1d`. No BIOS file is needed.

Do not share the `dist/` folder: it contains your ROM.

## Controls

| Action | Keyboard | Mouse |
|---|---|---|
| Walk | Arrow keys | Hold left button |
| A, B | X, Z | Left click, right click |
| L, R | C, V | |
| Start, Select | Enter, right Shift | Middle click (Start) |
| Change tool, item | | Wheel, Shift + wheel |
| Options menu | Esc | |
| Save, load state | Shift + F1 to F9, F1 to F9 | |
| Fast forward, rewind | Tab, 1 | |
| Full screen | F11 | |

On a pad, Select + Start opens the options menu.

## Edit the graphics

These tools need Pillow.

```sh
python3 tools/gfx.py exportar   # writes PNG files to graficos/
python3 tools/gfx.py montar     # packs what changed into graficos.ips
```

Put the `.ips` file in a `graficos/` folder next to the executable. Remove it to go back to the original. `tools/retratos.py` upscales the character portraits with [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN) on your own machine. Both outputs come from your ROM, so keep them to yourself.

## Tests

`tests/run.py` plays the game without a window and fails if something breaks. It checks that:

- turning HD-2D off draws the same frames as an older build
- game memory and dialogue text are identical in the three modes
- saving and loading does not change the game
- the game holds 60 fps
- a five-minute session does not crash
- all 72 maps load

It needs save states made from your own ROM. The header of the file explains which ones.

## Status

Tested on Linux with an AMD integrated GPU. The Windows build compiles but has not been tested on a real Windows machine yet. Reports are welcome in [Issues](https://github.com/luismedeis91/MFoMT-Recomp/issues).

## Credits

Built on [gbarecomp](https://github.com/mstan/gbarecomp) and [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui). Their changes for this port are in `patches/`. gbarecomp uses the PolyForm Noncommercial license, so this project is noncommercial too.

This is an unofficial fan project. It is not affiliated with or endorsed by Marvelous, Natsume or Nintendo. Harvest Moon and its characters belong to their owners.
