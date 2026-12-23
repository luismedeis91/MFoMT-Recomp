#!/usr/bin/env python3
"""Upscale the game portraits 4x with AI into graficos/retratos.hd.

  retratos.py --ia FOLDER [output]

FOLDER is the one of realesrgan-ncnn-vulkan (binary and models/), from
https://github.com/xinntao/Real-ESRGAN/releases. The output comes from your ROM:
use it on your PC, do not distribute it.
"""
import argparse
import hashlib
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

import gfx

ARCHIVE, PAD, SCALE = 0x4C4A44, 8, 4
MODELS = ('realesrgan-x4plus-anime', 'realesr-animevideov3')  # clean, faithful
REJECTED = {3}  # the clean model bent the eyes: use the faithful one for both


def fnv(data):
    h = 0xCBF29CE484222325
    for b in data:
        h = (h ^ b) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return h


def bleed(im):
    """Extend the edge color past the outline, or the model invents a halo."""
    c = Image.new('RGBA', (im.width + 2 * PAD, im.height + 2 * PAD))
    c.paste(im, (PAD, PAD))
    alpha, px = c.getchannel('A'), c.load()
    front = known = {(x, y) for x in range(c.width) for y in range(c.height) if px[x, y][3]}
    while front:
        new = {}
        for x, y in front:
            for q in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if 0 <= q[0] < c.width and 0 <= q[1] < c.height and q not in known and q not in new:
                    new[q] = px[x, y]
        for q, v in new.items():
            px[q] = v
        known = known | new.keys()
        front = new.keys()
    return c.convert('RGB'), alpha.convert('RGB')


def keep_colors(hd, original):
    """Give the portrait back the average colors of the original."""
    def soft(im): return np.asarray(im.filter(ImageFilter.GaussianBlur(3)), dtype=np.float32)
    drift = soft(original) - soft(hd.resize(original.size, Image.BOX))
    grown = [np.asarray(Image.fromarray(drift[..., i]).resize(hd.size, Image.BICUBIC)) for i in range(3)]
    return Image.fromarray(np.clip(np.asarray(hd, dtype=np.float32) + np.stack(grown, -1), 0, 255).astype(np.uint8))


def finish(folder, model, name, original):
    hd = keep_colors(Image.open(folder / model / f'{name}.png').convert('RGB'), original)
    edge = np.asarray(Image.open(folder / MODELS[0] / f'a_{name}.png').convert('L'), dtype=np.float32) / 255
    edge = np.clip((edge - 0.35) / 0.5, 0, 1)
    out = np.dstack([np.asarray(hd), (edge * 255).astype(np.uint8)])
    p = PAD * SCALE
    return out[p:-p, p:-p].copy()


def main():
    q = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    q.add_argument('--ia', type=Path, required=True)
    q.add_argument('--rom', type=Path, default=gfx.ROOT / 'rom/mfomt_us.gba')
    q.add_argument('--gpu', default='auto')
    q.add_argument('saida', nargs='?', type=Path, default=gfx.ROOT / 'graficos/retratos.hd')
    arg = q.parse_args()
    d = arg.rom.read_bytes()
    if hashlib.sha1(d).hexdigest() != gfx.SHA1:
        sys.exit('ROM differs from the original US one')
    a = gfx.archive(d, ARCHIVE)
    out = bytearray(b'MFHD' + struct.pack('<II', a['groups'][1], len(MODELS)))
    with tempfile.TemporaryDirectory() as t:
        t = Path(t)
        (t / 'in').mkdir()
        sources = {}
        for i in range(a['groups'][1]):
            im, _, x0, y0, _ = gfx.sprite_image(d, a, i)
            rgb, alpha = bleed(im)
            rgb.save(t / 'in' / f'{i:04d}.png')
            alpha.save(t / 'in' / f'a_{i:04d}.png')
            sources[i] = im, rgb, x0, y0
        for m in MODELS:
            (t / m).mkdir()
            print('upscaling with', m, flush=True)
            subprocess.run([str(arg.ia.resolve() / 'realesrgan-ncnn-vulkan'), '-i', str(t / 'in'), '-o', str(t / m),
                            '-n', m, '-s', str(SCALE), '-g', arg.gpu], cwd=arg.ia, check=True, stderr=subprocess.DEVNULL)
        for i, (im, rgb, x0, y0) in sources.items():
            n, first, tile_n, tile0, _, pal0, _, _ = struct.unpack_from('<8H', d, a['groups'][0] + 16 * i)
            parts = [struct.unpack_from('<3H', d, a['oam'][0] + 8 * (first + k)) for k in range(n)]
            tiles = d[a['tiles'][0] + 32 * tile0:][:32 * tile_n]
            w, h = gfx.SHAPES[parts[0][0] >> 14][parts[0][1] >> 14]
            start = 32 * (parts[0][2] & 1023)
            out += struct.pack('<HHhhHH', *im.size, x0, y0, n, tile_n)
            out += struct.pack('<QQ', fnv(tiles[start:start + w * h // 2]), fnv(tiles))
            out += d[a['pals'][0] + 32 * pal0:][:32]
            for p in parts:
                out += struct.pack('<3H', *p)
            for m in (MODELS[1:] * 2 if i in REJECTED else MODELS):
                data = zlib.compress(finish(t, m, f'{i:04d}', rgb).tobytes(), 9)
                out += struct.pack('<I', len(data)) + data
    arg.saida.parent.mkdir(parents=True, exist_ok=True)
    arg.saida.write_bytes(out)
    print(len(sources), 'portraits in', arg.saida, len(out) // 1024, 'KB')


if __name__ == '__main__':
    main()
