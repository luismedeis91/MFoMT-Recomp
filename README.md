# MFoMT Recomp

**Harvest Moon: More Friends of Mineral Town, running as a native Linux and Windows program.**

![Mineral Town in summer, seen by the diorama camera](docs/hero.jpg)

A tool translates the machine code of the ROM to C++, and a compiler turns that into a program for your PC. This repository has no ROM. You need your own copy of the US version, and the build reads it.

## HD-2D mode

HD-2D adds light and depth to the original pixel art. It is off until you choose it in the launcher.

![The same street with HD-2D off, with light and shadow, and with the diorama camera](docs/modes.jpg)

- **Light and shadow** keeps the original camera. The sun follows the game clock and casts long shadows.
- **Diorama** pulls the camera back and tilts it, so you see far across the map. Houses, trees and people stand up from the ground. Rooms and the mountain top keep the straight camera.

In the diorama, wind bends the trees, the weeds and the crops from the root. Gusts cross the grass and push the trees as they pass, and each row of trees keeps its own pace. Water ripples and window flowers nod. Butterflies stay near green ground, dragonflies dart around in summer and autumn, and a small flock flies over now and then. Petals fall in spring, leaves in autumn and snow in winter, and fireflies come out on summer nights. Outlines are antialiased and nothing is blurred. Neighbors are drawn as soon as the camera can see them, also outside the original screen.

All the art comes from the game. It keeps the ground, the objects and the roofs on separate layers, and the port works out the height of each pixel from them.

![The same street in spring, summer, autumn and winter](docs/seasons.jpg)

## Features

| | |
|---|---|
| **Picture** | 3:2, 16:10, 16:9, 21:9 or fit to window. Smooth xBR filter or original pixels. Translucent dialogue box. |
| **Motion** | Pictures at your monitor's refresh rate, up to 360 Hz, in every picture mode. The game itself still runs 60 steps per second. Turn it on in Mods. |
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
- the game keeps 60 steps per second in every mode
- at 144 Hz every picture is new, and the ground moves by even steps
- a five-minute session does not crash
- all 72 maps load

You need save states made from your own ROM. The header of the file explains which ones.

## Status

Tested on Linux with an AMD integrated GPU. The Windows build compiles but has not been tested on a real Windows machine yet. Reports are welcome in [Issues](https://github.com/luismedeis91/MFoMT-Recomp/issues).

## Credits

Built on [gbarecomp](https://github.com/mstan/gbarecomp) and [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui). Their changes for this port are in `patches/`. gbarecomp uses the PolyForm Noncommercial license, so this project is noncommercial too.

This is an unofficial fan project. It is not affiliated with or endorsed by Marvelous, Natsume or Nintendo. Harvest Moon and its characters belong to their owners.
