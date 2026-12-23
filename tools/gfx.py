#!/usr/bin/env python3
"""Edit the game's graphics as PNG.

  gfx.py exportar [folder]             extract sprites and maps from the ROM
  gfx.py montar [folder] [output.ips]  pack only what changed into an .ips patch; put it
                                       in the graficos/ folder next to the executable

Each PNG in sprites/ is one frame. mapas/ holds the tile sheet and a preview
(the preview does not go back into the game). Keep the image sizes. Colors come from
the palette of each PNG: a new color becomes the closest one. To change the colors
themselves, edit the .pal files (JASC format, opens in any pixel art editor).
"""
import argparse
import hashlib
import struct
import sys
from pathlib import Path

from PIL import Image

from thumb import Thumb

ROOT = Path(__file__).resolve().parent.parent
SHA1 = '3aa4d46cbbf152e440942acd5f5d37ddc7b05e1d'
BASE, UNPACK, MAPS, MAP_COUNT, FREE = 0x8000000, 0x80D8C54, 0x10EBB8, 72, 0x9D98D0
ARCHIVES = {
    0x4C4A44: 'retratos', 0x522C48: 'personagens', 0x607DDC: 'objetos',
}
SHAPES = (((8, 8), (16, 16), (32, 32), (64, 64)), ((16, 8), (32, 8), (32, 16), (64, 32)),
          ((8, 16), (8, 32), (16, 32), (32, 64)))


PAL_BASE = 1  # bank 0 belongs to the interface


def u16(d, o): return d[o] | d[o + 1] << 8
def u32(d, o): return int.from_bytes(d[o:o + 4], 'little')
def rgb(c): return tuple((c >> s & 31) * 255 // 31 for s in (0, 5, 10))
def bgr(p): return sum((min(255, v) * 31 + 127) // 255 << s for v, s in zip(p, (0, 5, 10)))


def write_pal(path, colors):
    path.write_text('JASC-PAL\n0100\n%d\n' % len(colors) + ''.join('%d %d %d\n' % rgb(c) for c in colors))


def read_pal(path, count):
    rows = [tuple(map(int, l.split()[:3])) for l in path.read_text().split('\n')[3:] if l.strip()]
    if len(rows) != count:
        sys.exit(f'{path}: needs {count} colors')
    return [bgr(r) for r in rows]


def archive(d, o):
    parts = []
    for size in (4, 16, 8, 32, 32, 8, 4):
        n = u32(d, o) if o + 4 <= len(d) else 1 << 16
        if n > 0xFFFF or (not n and len(parts) != 5):
            return None
        parts.append((o + 4, n))
        o += 4 + n * size
    seqs, groups, oam, tiles, pals, aux, entries = parts
    if o > len(d) or aux[1] or any(u16(d, seqs[0] + 4 * i) + u16(d, seqs[0] + 4 * i + 2) > entries[1] for i in range(seqs[1])):
        return None
    for i in range(groups[1]):
        g = struct.unpack_from('<8H', d, groups[0] + 16 * i)
        if g[0] + g[1] > oam[1] or g[2] + g[3] > tiles[1] or g[4] + g[5] > pals[1]:
            return None
    return {'groups': groups, 'oam': oam, 'tiles': tiles, 'pals': pals, 'end': o}


def archives(d):
    o = 0xF0000
    while o < FREE:
        a = archive(d, o)
        if a:
            yield o, a
            o = a['end'] + 3 & ~3
        else:
            o += 4


def sprite_pixels(d, a, index):
    """Owner of each visible pixel: {(x, y): (address, nibble or None, bank)}."""
    n, first, tile_n, tile0, pal_n, pal0, _, _ = struct.unpack_from('<8H', d, a['groups'][0] + 16 * index)
    out = {}
    for s in reversed(range(n)):
        a0, a1, a2, _ = struct.unpack_from('<4H', d, a['oam'][0] + 8 * (first + s))
        if a0 >> 14 == 3 or not pal_n:
            continue
        w, h = SHAPES[a0 >> 14][a1 >> 14]
        x0, y0 = (a1 & 511 ^ 256) - 256, (a0 & 255 ^ 128) - 128
        deep, step = a0 >> 13 & 1, 2 if a0 >> 13 & 1 else 1
        bank = 0 if deep else (a2 >> 12) % pal_n
        for y in range(h):
            for x in range(w):
                sx = w - 1 - x if a1 & 0x1000 and not a0 & 0x100 else x
                sy = h - 1 - y if a1 & 0x2000 and not a0 & 0x100 else y
                t = (a2 & 1023) + (sy // 8 * (w // 8) + sx // 8) * step
                if t >= tile_n:
                    continue
                at = a['tiles'][0] + 32 * (tile0 + t)
                at += sy % 8 * 8 + sx % 8 if deep else sy % 8 * 4 + sx % 8 // 2
                half = None if deep else sx & 1
                v = d[at] if deep else d[at] >> 4 * half & 15
                if v or (x0 + x, y0 + y) not in out:
                    out[x0 + x, y0 + y] = at, half, bank
    return out, pal0, pal_n


def value(d, at, half): return d[at] if half is None else d[at] >> 4 * half & 15


def sprite_image(d, a, index):
    pixels, pal0, pal_n = sprite_pixels(d, a, index)
    if not pixels:
        return None
    x0, y0 = min(p[0] for p in pixels), min(p[1] for p in pixels)
    size = max(p[0] for p in pixels) - x0 + 1, max(p[1] for p in pixels) - y0 + 1
    im = Image.new('RGBA', size)
    px = im.load()
    for (x, y), (at, half, bank) in pixels.items():
        v = value(d, at, half)
        if v:
            px[x - x0, y - y0] = *rgb(u16(d, a['pals'][0] + 32 * (pal0 + bank) + 2 * v)), 255
    return im, pixels, x0, y0, pal0


def nearest(colors, p):
    if p[3] < 128:
        return 0
    return min(range(1, len(colors)), key=lambda i: sum((s - t) ** 2 for s, t in zip(colors[i], p)))


def unpack(d, pointer):
    t = Thumb(d)
    return bytes(t.ram[:t.call(UNPACK, pointer, 0x2000000)])


def raw_stream(data):
    """Uncompressed stream that the game's own routine accepts (mode 4 = raw bytes)."""
    bits = '00000100' + ''.join(f'{b:08b}' for b in data)
    bits += '0' * (-len(bits) % 32)
    words = b''.join(struct.pack('<I', int(bits[i:i + 32], 2)) for i in range(0, len(bits), 32))
    return struct.pack('<I', len(data) << 8 | 0x70) + words


def maps(d):
    seen = set()
    for i in range(MAP_COUNT):
        p = struct.unpack_from('<8I', d, MAPS + 40 * i)
        if p[0] not in seen:
            seen.add(p[0])
            yield i, p, u16(d, MAPS + 40 * i + 32), u16(d, MAPS + 40 * i + 34)


def map_parts(d, p, w, h):
    tiles, pal = unpack(d, p[0]), unpack(d, p[1])
    layers = [unpack(d, x) if x else b'' for x in p[3:6]]
    colors = [u16(pal, 2 * i) for i in range(len(pal) // 2)]
    banks = {}
    for l in layers:
        for i in range(0, len(l) - 1, 2):
            e = u16(l, i)
            banks.setdefault(e & 1023, e >> 12)
    return tiles, colors, layers, banks


def tile_sheet(tiles, colors, banks):
    n = len(tiles) // 32
    im = Image.new('RGBA', (256, (n + 31) // 32 * 8))
    px = im.load()
    for t in range(n):
        for i in range(64):
            v = tiles[t * 32 + i // 2] >> 4 * (i & 1) & 15
            if v:
                px[t % 32 * 8 + i % 8, t // 32 * 8 + i // 8] = *rgb(palette_color(colors, banks.get(t, 0), v)), 255
    return im


def palette_color(colors, bank, v):
    i = (bank - PAL_BASE) * 16 + v
    return colors[i] if 0 <= i < len(colors) else 0x7C1F


def export(d, out, only=None):
    count = 0
    for o, a in archives(d) if only != 'mapas' else ():
        folder = out / 'sprites' / f'{o:06x}_{ARCHIVES.get(o, "sprites")}'
        folder.mkdir(parents=True, exist_ok=True)
        write_pal(folder / 'cores.pal', [u16(d, a['pals'][0] + 2 * i) for i in range(a['pals'][1] * 16)])
        for i in range(a['groups'][1]):
            r = sprite_image(d, a, i)
            if r:
                r[0].save(folder / f'{i:04d}.png')
                count += 1
    print(count, 'sprite frames')
    if only == 'sprites':
        return
    folder = out / 'mapas'
    folder.mkdir(parents=True, exist_ok=True)
    for i, p, w, h in maps(d):
        tiles, colors, layers, banks = map_parts(d, p, w, h)
        tile_sheet(tiles, colors, banks).save(folder / f'{i:02d}_tiles.png')
        write_pal(folder / f'{i:02d}_dia.pal', colors)
        write_pal(folder / f'{i:02d}_noite.pal', [u16(b, 2 * k) for b in [unpack(d, p[2])] for k in range(len(b) // 2)])
        im = Image.new('RGB', (w * 8, h * 8), rgb(colors[0]))
        px = im.load()
        for l in layers:
            for c in range(min(len(l) // 2, w * h)):
                e = u16(l, 2 * c)
                for k in range(64):
                    x, y = k % 8, k // 8
                    s = (7 - y if e & 2048 else y) * 8 + (7 - x if e & 1024 else x)
                    q = (e & 1023) * 32 + s // 2
                    v = tiles[q] >> 4 * (s & 1) & 15 if q < len(tiles) else 0
                    if v:
                        px[c % w * 8 + x, c // w * 8 + y] = rgb(palette_color(colors, e >> 12, v))
        im.save(folder / f'{i:02d}_previa.png')
        print('map', i, end='\r')
    print('done:', out, ' ' * 10)


def build(d, src, target):
    new, changed = bytearray(d), 0
    for o, a in archives(d):
        folder = src / 'sprites' / f'{o:06x}_{ARCHIVES.get(o, "sprites")}'
        if not folder.is_dir():
            continue
        n = a['pals'][1] * 16
        if (folder / 'cores.pal').is_file():
            for i, c in enumerate(read_pal(folder / 'cores.pal', n)):
                if c != u16(d, a['pals'][0] + 2 * i) & 0x7FFF:
                    struct.pack_into('<H', new, a['pals'][0] + 2 * i, c)
        for i in range(a['groups'][1]):
            path = folder / f'{i:04d}.png'
            if not path.is_file():
                continue
            old, pixels, x0, y0, pal0 = sprite_image(d, a, i)
            im = Image.open(path).convert('RGBA')
            if im.size != old.size:
                sys.exit(f'{path}: size must be {old.size[0]}x{old.size[1]}')
            if im.tobytes() == old.tobytes():
                continue
            changed += 1
            before, after = old.load(), im.load()
            for (x, y), (at, half, bank) in pixels.items():
                p = after[x - x0, y - y0]
                if p == before[x - x0, y - y0]:
                    continue
                base = a['pals'][0] + 32 * (pal0 + bank)
                v = nearest([rgb(u16(d, base + 2 * k)) for k in range(256 if half is None else 16)], p)
                new[at] = v if half is None else new[at] & 15 << 4 * (1 - half) | v << 4 * half
    free = FREE

    def place(data, old):
        nonlocal free
        stream, at = raw_stream(data), free
        new[at:at + len(stream)] = stream
        free = at + len(stream) + 3 & ~3
        for i in range(MAP_COUNT * 10):
            if i % 10 < 8 and u32(d, MAPS + 4 * i) == old:
                struct.pack_into('<I', new, MAPS + 4 * i, BASE + at)

    folder = src / 'mapas'
    for i, p, w, h in maps(d):
        for name, k in (('dia', 1), ('noite', 2)):
            path = folder / f'{i:02d}_{name}.pal'
            if path.is_file():
                data = unpack(d, p[k])
                colors = read_pal(path, len(data) // 2)
                if any(c != u16(data, 2 * j) & 0x7FFF for j, c in enumerate(colors)):
                    place(struct.pack(f'<{len(colors)}H', *colors), p[k])
                    changed += 1
        path = folder / f'{i:02d}_tiles.png'
        if not path.is_file():
            continue
        tiles, colors, _, banks = map_parts(d, p, w, h)
        old, im = tile_sheet(tiles, colors, banks), Image.open(path).convert('RGBA')
        if im.size != old.size:
            sys.exit(f'{path}: size must be {old.size[0]}x{old.size[1]}')
        if im.tobytes() == old.tobytes():
            continue
        changed += 1
        data, before, after = bytearray(tiles), old.load(), im.load()
        for t in range(len(tiles) // 32):
            choices = [rgb(palette_color(colors, banks.get(t, 0), v)) for v in range(16)]
            for k in range(64):
                xy = t % 32 * 8 + k % 8, t // 32 * 8 + k // 8
                if after[xy] != before[xy]:
                    q, s = t * 32 + k // 2, 4 * (k & 1)
                    data[q] = data[q] & 15 << 4 - s | nearest(choices, after[xy]) << s
        place(bytes(data), p[0])
    out, o = bytearray(b'PATCH'), 0
    while o < len(d):
        if new[o:o + 4096] == d[o:o + 4096]:
            o += 4096
            continue
        end = min(len(d), o + 4096)
        while o < end:
            if new[o] == d[o]:
                o += 1
                continue
            s = o
            while o < end and new[o:o + 8] != d[o:o + 8]:
                o += 1
            if s == 0x454F46:
                s -= 1
            out += s.to_bytes(3, 'big') + (o - s).to_bytes(2, 'big') + new[s:o]
    target.write_bytes(out + b'EOF')
    print(changed, 'changed images or palettes in', target, len(out), 'bytes')


if __name__ == '__main__':
    q = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    q.add_argument('acao', choices=('exportar', 'montar'))
    q.add_argument('pasta', nargs='?', type=Path, default=ROOT / 'graficos')
    q.add_argument('saida', nargs='?', type=Path, default=ROOT / 'graficos.ips')
    q.add_argument('--rom', type=Path, default=ROOT / 'rom/mfomt_us.gba')
    q.add_argument('--so', choices=('sprites', 'mapas'))
    a = q.parse_args()
    rom = a.rom.read_bytes()
    if hashlib.sha1(rom).hexdigest() != SHA1:
        sys.exit('ROM differs from the original US one')
    export(rom, a.pasta, a.so) if a.acao == 'exportar' else build(rom, a.pasta, a.saida)
