#!/usr/bin/env python3
"""Find the plants of the outdoor maps: python3 tools/plants.py > src/plants.h

Summer and winter maps share one layout, so the green cells of the summer map also mark
the bare and snowy trees. The output holds only positions (8x8 cells), no game art.
"""
import argparse
import struct
from pathlib import Path

from PIL import Image

from gfx import MAPS, ROOT, map_parts, palette_color, rgb, u16

OUTDOOR = (0, 2, 4, 6, 10, 12, 14)  # the beach (8) has none
# Green things that are not plants, in pixels: a hut, a slope, a barn roof.
NOT_PLANTS = {14: ((380, 396, 470, 480), (750, 310, 818, 390)), 6: ((1100, 150, 1210, 235),)}


def cells(d, i, p, w, h):
    tiles, colors, layers, _ = map_parts(d, p, w, h)
    grid = [[0] * w for _ in range(h)]
    leaves = [[False] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            green = wood = solid = 0
            for layer in layers[1:3]:
                if len(layer) < 2 * w * h:
                    continue
                t = u16(layer, 2 * (y * w + x))
                art = tiles[(t & 1023) * 32:(t & 1023) * 32 + 32]
                for b in art:
                    for v in (b & 15, b >> 4):
                        if v:
                            r, g, l = rgb(palette_color(colors, t >> 12, v))
                            solid += 1
                            green += g > r + 12 and g > l * 1.35
                            wood += r > g + 24
            skip = any(a <= x * 8 < c and b <= y * 8 < e for a, b, c, e in NOT_PLANTS.get(i, ()))
            fence = wood * 4 > solid
            grid[y][x] = int(solid >= 4 and green * 2 >= solid and not skip and not fence)
            leaves[y][x] = bool(green) and not skip and not fence
    # Strips one cell thin are river banks and moss. A plant fills at least 2x2 cells.
    out = [[0] * w for _ in range(h)]
    for y in range(h - 1):
        for x in range(w - 1):
            if grid[y][x] and grid[y][x + 1] and grid[y + 1][x] and grid[y + 1][x + 1]:
                out[y][x] = out[y][x + 1] = out[y + 1][x] = out[y + 1][x + 1] = 1
    # The ragged edge of a crown moves with it.
    core = [row[:] for row in out]
    for y in range(1, h - 1):
        for x in range(1, w - 1):
            if leaves[y][x] and (core[y][x - 1] or core[y][x + 1] or core[y - 1][x] or core[y + 1][x]):
                out[y][x] = 1
    return out


def rects(grid):
    h, w, out = len(grid), len(grid[0]), []
    grid = [row[:] for row in grid]
    for y in range(h):
        for x in range(w):
            if not grid[y][x]:
                continue
            x1 = x
            while x1 < w and grid[y][x1]:
                x1 += 1
            y1 = y
            while y1 < h and all(grid[y1][x:x1]):
                grid[y1][x:x1] = [0] * (x1 - x)
                y1 += 1
            out.append((x, y, x1, y1))
    return out


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--rom', type=Path, default=ROOT / 'rom/mfomt_us.gba')
    p.add_argument('--preview', type=Path)
    a = p.parse_args()
    d = a.rom.read_bytes()
    print('#pragma once\n// Made by tools/plants.py. Plants of each outdoor map: map, then x0, y0, x1, y1 in 8x8 cells.')
    print('struct PlantBox { unsigned char map, x0, y0, x1, y1; };\nconstexpr PlantBox kPlants[] = {')
    for i in OUTDOOR:
        *parts, w, h = struct.unpack_from('<8I2H', d, MAPS + 40 * i)
        grid = cells(d, i, parts, w, h)
        found = rects(grid)
        for k in range(0, len(found), 8):
            print('    ' + ' '.join('{%d,%d,%d,%d,%d},' % (i, *r) for r in found[k:k + 8]))
        if a.preview:
            picture = ROOT / f'graficos/mapas/{i:02}_previa.png'
            im = Image.open(picture).convert('RGB') if picture.exists() else Image.new('RGB', (w * 8, h * 8))
            red = Image.new('RGB', (8, 8), (255, 0, 80))
            for y in range(h):
                for x in range(w):
                    if grid[y][x]:
                        im.paste(Image.blend(im.crop((x * 8, y * 8, x * 8 + 8, y * 8 + 8)), red, .55), (x * 8, y * 8))
            im.save(a.preview / f'plants{i}.png')
    print('};')
