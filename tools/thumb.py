"""Minimal Thumb interpreter: runs a pure ROM routine outside the game."""
M = 0xFFFFFFFF


class Thumb:
    def __init__(self, rom, ram=0x40000):
        self.rom, self.ram = rom, bytearray(ram)

    def _at(self, a):
        return (self.rom, a & 0x1FFFFFF) if a >> 27 == 1 else (self.ram, a & 0x3FFFF)

    def load(self, a, n):
        m, o = self._at(a)
        return int.from_bytes(m[o:o + n], 'little')

    def store(self, a, n, v):
        o = a & 0x3FFFF
        self.ram[o:o + n] = (v & ((1 << 8 * n) - 1)).to_bytes(n, 'little')

    def call(self, entry, *args):
        r = [0] * 16
        r[:len(args)] = args
        r[13], r[14], pc = 0x0203FF00, 1, entry & ~1
        n = z = c = v = 0
        load, store, rom = self.load, self.store, self.rom
        while pc:
            o = pc & 0x1FFFFFF
            h = rom[o] | rom[o + 1] << 8
            at, pc = pc, pc + 2
            top = h >> 11
            if top < 3:
                x, k, d = r[h >> 3 & 7], h >> 6 & 31, h & 7
                if top == 0:
                    if k: c = x >> (32 - k) & 1
                    x = x << k & M
                elif top == 1:
                    k = k or 32
                    c, x = x >> (k - 1) & 1, x >> k
                else:
                    k = k or 32
                    s = x - (x >> 31 << 32)
                    c, x = s >> (k - 1) & 1, s >> k & M
                r[d], n, z = x, x >> 31, x == 0
            elif top < 8:
                if top == 3:
                    a, d = r[h >> 3 & 7], h & 7
                    b = h >> 6 & 7
                    if not h >> 10 & 1: b = r[b]
                    sub = h >> 9 & 1
                    keep = True
                else:
                    d, b = h >> 8 & 7, h & 255
                    a, sub, keep = r[d], top & 1, top != 5
                    if top == 4:
                        r[d], n, z = b, 0, b == 0
                        continue
                x = a - b if sub else a + b
                c = a >= b if sub else x > M
                x &= M
                v = ((a ^ b) & (a ^ x) if sub else ~(a ^ b) & (a ^ x)) >> 31 & 1
                n, z = x >> 31, x == 0
                if keep: r[d] = x
            elif h >> 10 == 16:
                op, d = h >> 6 & 15, h & 7
                a, b = r[d], r[h >> 3 & 7]
                keep = op not in (8, 10, 11)
                if op in (0, 8): x = a & b
                elif op == 1: x = a ^ b
                elif op in (2, 3, 4, 7):
                    k, x = b & 255, a
                    if k:
                        if op == 2: c, x = (a >> (32 - k) & 1 if k <= 32 else 0), a << k & M
                        elif op == 3: c, x = a >> (k - 1) & 1, a >> k
                        elif op == 4:
                            s = a - (a >> 31 << 32)
                            c, x = s >> (min(k, 32) - 1) & 1, s >> min(k, 32) & M
                        else:
                            k &= 31
                            x = (a >> k | a << (32 - k)) & M
                            c = x >> 31
                elif op in (5, 6, 9, 10, 11):
                    if op == 9: a = 0
                    b, i = (b, c) if op in (5, 11) else (~b & M, c if op == 6 else 1)
                    if op == 11: i = 0
                    s = a + b + i
                    x, c = s & M, s > M
                    v = ~(a ^ b) & (a ^ x) >> 31 & 1
                elif op == 12: x = a | b
                elif op == 13: x = a * b & M
                elif op == 14: x = a & ~b
                else: x = ~b & M
                n, z = x >> 31, x == 0
                if keep: r[d] = x
            elif h >> 10 == 17:
                op, d, s = h >> 8 & 3, h & 7 | h >> 4 & 8, h >> 3 & 15
                b = at + 4 if s == 15 else r[s]
                if op == 3: pc = b & ~1
                elif op == 0:
                    x = (at + 4 if d == 15 else r[d]) + b & M
                    if d == 15: pc = x & ~1
                    else: r[d] = x
                elif op == 2:
                    if d == 15: pc = b & ~1
                    else: r[d] = b
                else:
                    a, s = r[d], r[d] - b
                    x = s & M
                    c, v, n, z = s >= 0, (a ^ b) & (a ^ x) >> 31 & 1, x >> 31, x == 0
            elif top == 9:
                r[h >> 8 & 7] = load((at + 4 & ~3) + (h & 255) * 4, 4)
            elif h >> 12 == 5:
                a, d, op = r[h >> 3 & 7] + r[h >> 6 & 7] & M, h & 7, h >> 9 & 7
                if op < 3: store(a, (4, 2, 1)[op], r[d])
                else:
                    size = (1, 4, 2, 1, 2)[op - 3]
                    x = load(a, size)
                    if op in (3, 7) and x >> (8 * size - 1): x |= M << 8 * size & M
                    r[d] = x
            elif 12 <= top < 18:
                size = {6: 4, 7: 1, 8: 2}[top >> 1]
                a, d = r[h >> 3 & 7] + (h >> 6 & 31) * size, h & 7
                if top & 1: r[d] = load(a, size)
                else: store(a, size, r[d])
            elif top in (18, 19):
                a, d = r[13] + (h & 255) * 4, h >> 8 & 7
                if top == 19: r[d] = load(a, 4)
                else: store(a, 4, r[d])
            elif top in (20, 21):
                r[h >> 8 & 7] = (r[13] if top == 21 else at + 4 & ~3) + (h & 255) * 4
            elif h >> 8 == 0xB0:
                r[13] += (h & 127) * (-4 if h & 128 else 4)
            elif h >> 9 == 0x5A:
                regs = [i for i in range(8) if h >> i & 1] + ([14] if h & 256 else [])
                r[13] -= 4 * len(regs)
                for i, g in enumerate(regs): store(r[13] + 4 * i, 4, r[g])
            elif h >> 9 == 0x5E:
                for i in range(8):
                    if h >> i & 1:
                        r[i] = load(r[13], 4)
                        r[13] += 4
                if h & 256:
                    pc = load(r[13], 4) & ~1
                    r[13] += 4
            elif top in (24, 25):
                b = h >> 8 & 7
                a, hit = r[b], h >> b & 1
                for i in range(8):
                    if h >> i & 1:
                        if top == 25: r[i] = load(a, 4)
                        else: store(a, 4, r[i])
                        a += 4
                if not (top == 25 and hit): r[b] = a
            elif h >> 12 == 13:
                f = h >> 9 & 7
                t = (z, c, n, v, c and not z, n == v, n == v and not z)[f]
                if bool(t) != bool(h >> 8 & 1):
                    pc = at + 4 + ((h & 255) - ((h & 128) << 1)) * 2
            elif top == 28:
                pc = at + 4 + ((h & 0x7FF) - ((h & 0x400) << 1)) * 2
            elif top == 30:
                l = rom[o + 2] | rom[o + 3] << 8
                k = (h & 0x7FF) << 12 | (l & 0x7FF) << 1
                r[14] = at + 5
                pc = at + 4 + k - ((k & 0x400000) << 1)
            else:
                raise ValueError(f'instruction {h:04x} at {at:08x}')
        return r[0]
