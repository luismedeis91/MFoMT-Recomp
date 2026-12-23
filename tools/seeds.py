#!/usr/bin/env python3
"""Generate symbols/seeds.toml: Thumb entries that the ROM references by pointer or BL,
plus the return points of `mov lr, pc; bx rN`.

Targets are 4-aligned and preceded by the end of a function. A BL target must start with
PUSH {..., lr}. A pointer target may also be a leaf method, ending in `bx lr` without PUSH.
"""
import struct, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BASE, START, END = 0x08000000, 0xC0, 0xF0B60
rom = (ROOT / 'rom/mfomt_us.gba').read_bytes()
half = lambda o: struct.unpack_from('<H', rom, o)[0]
word = lambda o: struct.unpack_from('<I', rom, o)[0]


def pool_words():
    out = set()
    for o in range(START, END, 2):
        h = half(o)
        if h >> 11 == 0b01001:
            out.add(((o + 4) & ~3) + (h & 0xFF) * 4)
    return out


def ends_before(o, pools):
    if half(o - 2) == 0:
        o -= 2
    if o - 4 in pools or o - 2 in pools:
        return True
    h = half(o - 2)
    return h & 0xFF87 == 0x4700 or h & 0xFF00 == 0xBD00 or h >> 11 == 0b11100


def entry(o, pools):
    return START < o < END and o % 4 == 0 and half(o) & 0xFF00 == 0xB500 and ends_before(o, pools)


def leaf(o, pools):
    if not (START < o < END and o % 4 == 0 and ends_before(o, pools)):
        return False
    for p in range(o, min(o + 128, END), 2):
        if p in pools:
            return False
        if half(p) == 0x4770:
            return True
    return False


pools = pool_words()
pointers, calls = set(), set()
for o in range(START, len(rom) - 3, 4):
    v = word(o)
    if v & 1 and (entry(v - 1 - BASE, pools) or leaf(v - 1 - BASE, pools)):
        pointers.add(v - 1)
for o in range(START, END, 2):
    a, b = half(o), half(o + 2)
    if a >> 11 == 0b11110 and b >> 11 == 0b11111:
        d = (a & 0x7FF) << 12 | (b & 0x7FF) << 1
        t = o + 4 + (d - 0x800000 if d & 0x400000 else d)
        if entry(t, pools):
            calls.add(BASE + t)
returns = {BASE + o + 4 for o in range(START, END, 2)
           if half(o) == 0x46FE and half(o + 2) & 0xFF87 == 0x4700}
seeds = sorted(pointers | calls)
print(f'pointers={len(pointers)} bl={len(calls)} returns={len(returns)}', file=sys.stderr)
out = ROOT / 'symbols/seeds.toml'
out.write_text(''.join(f'[[extra_func]]\naddr = 0x{a:08X}\nmode = "thumb"\n\n' for a in seeds)
               + ''.join(f'[[extra_func]]\naddr = 0x{a:08X}\nmode = "thumb"\nresume = true\n\n' for a in sorted(returns - set(seeds))))
