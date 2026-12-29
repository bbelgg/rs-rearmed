#!/usr/bin/env python3
"""Makes a small Bink 2 video out of nothing: random macroblocks, vectors and coefficients in the bitstream's own
syntax, and random sound, for tests of a decoder (no picture was ever there to compress).

    make_bk2.py OUT.bk2 [--kind f|g|j] [--size WxH] [--frames N] [--seed N] [--flags HEX] [--outside N] [--alpha]
                     [--sound]

The syntax is what FFmpeg's bink demuxer, third_party/ffmpeg-bink2.patch and binkaudio read; KB2j's is KB2g's with other
slices and what its frames' flags change. The vectors stay inside the picture, unless --outside lets them point up to N
samples away wherever that is. made_up.py has the videos the tests decode.

The code tables below (F_QUANT to G_MV) are that patch's, and so under its licence, the LGPL 2.1 or later."""
import argparse
import random
import struct

INTRA, SKIP, MOTION, RESIDUE = range(4)
LUMA_AT = (0, 1, 4, 5, 2, 3, 6, 7, 8, 9, 12, 13, 10, 11, 14, 15)

F_QUANT = ((1, 2, 4, 8, 16, 0x30, 0x50, 0x70, 0, 0x20, 0x40, 0x60, 0x80, 0xA0, 0xC0, 0xE0),
           (1, 2, 3, 4, 7, 7, 7, 7, 8, 8, 8, 8, 8, 8, 8, 8))
F_VAL = (((4, 1, 2, 0, 8, 0x18, 0xF8, 0x178, 0x138, 0x38, 0x1B8, 0x78, 0xB8), (3, 1, 2, 4, 5, 6, 8, 9, 9, 9, 9, 9, 9)),
         ((0xA, 1, 4, 8, 6, 0, 2, 0x1A, 0x2A, 0x16A, 0x1EA, 0x6A, 0xEA), (6, 1, 3, 4, 3, 4, 4, 5, 7, 9, 9, 9, 9)))
F_SKIP = (((0, 1, 0xD, 0x15, 0x45, 0x85, 0xA5, 0x165, 0x65, 0x1E5, 0xE5, 0x25, 3, 5), (1, 3, 4, 5, 7, 8, 8, 9, 9, 9, 9, 8, 2, 8)),
          ((0, 1, 3, 7, 0x1F, 0x1B, 0xF, 0x2F, 0x5B, 0xDB, 0x1DB, 0x3B, 5, 0xB), (1, 3, 4, 4, 5, 7, 6, 6, 8, 9, 9, 6, 3, 5)))
G_SKIP = (((1, 0, 4, 0x2C, 0x6C, 0xC, 0x4C, 0xAC, 0xEC, 0x12C, 0x16C, 0x1AC, 2, 0x1C), (1, 3, 4, 9, 9, 7, 7, 9, 8, 9, 9, 9, 2, 5)),
          ((1, 4, 0, 8, 2, 0x32, 0xA, 0x12, 0x3A, 0x7A, 0xFA, 0x72, 6, 0x1A), (1, 3, 4, 4, 5, 7, 5, 6, 7, 8, 8, 7, 3, 6)))
G_MV = ((1, 6, 0xC, 0x1C, 0x18, 0x38, 0x58, 0x78, 0x68, 0x48, 0x28, 8, 0x14, 4, 2, 0), (1, 3, 5, 5, 7, 7, 7, 7, 7, 7, 7, 7, 5, 5, 3, 4))
F_DC_BITS = (1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 3, 3, 4, 4, 5, 6)
G_CHROMA = (0, 0, 0, 15, 0, 15, 15, 15, 0, 15, 15, 15, 15, 15, 15, 15)
J_SLICES = (2, 3, 4, 8)
SKIPS, FULL_DC = 0x10000, 0x40000   # a frame's flags: it says which edges aren't smoothed; KB2j's
END = 12        # the skip symbol that ends a block; 13: the next seven values follow without a skip


class Bits:
    """Bits from the lowest of each byte up."""

    def __init__(self):
        self.v = self.n = 0

    def put(self, value, n):
        self.v |= (value & ((1 << n) - 1)) << self.n
        self.n += n

    def code(self, table, k):
        self.put(table[0][k], table[1][k])

    def zeros(self, k, most):
        """k zeros and the one after them, which k = most leaves out."""
        self.put(0, k)
        if k < most:
            self.put(1, 1)

    def ones(self, k, most):
        self.put((1 << k) - 1, k)
        if k < most:
            self.put(0, 1)

    def bytes(self):
        n = (self.n + 31) // 32 * 4
        return self.v.to_bytes(n, "little")


def mid(a, b, c):
    return sorted((a, b, c))[1]


class Video:
    def __init__(self, kind, width, height, seed, outside=0, alpha=False):
        self.kind, self.form = ("g" if kind == "j" else kind), kind     # (the syntax, and the letter in the file)
        self.w, self.h, self.r, self.outside, self.flags = width, height, random.Random(seed), outside, 0
        self.mbw, self.mbh = (width + 31) // 32, (height + 31) // 32
        self.header = 0x10      # Y, Cr and Cb use all of 0 to 255, as in the game's videos
        if alpha:               # (which have none)
            self.header |= 0x100000
        self.planes = (0, 1, 2, 3) if alpha else (0, 1, 2)

    # --- what a test may choose (random here) -------------------------------------------------------------------
    def type(self, x, y):
        return self.r.choices((INTRA, SKIP, MOTION, RESIDUE), (2, 2, 2, 5))[0]

    def vectors(self, x, y):
        """Half pixels, for each quarter of the macroblock; the filters read from 2 pixels before a block to 3 after
        it, and what they read is inside the picture."""
        r, one = self.r, self.r.random() < 0.5
        if self.outside:
            out = [tuple(r.randint(-2 * self.outside, 2 * self.outside) for _ in (0, 1)) for _ in range(1 if one else 4)]
            return out * 4 if one else out
        out = []
        for k in range(4):
            v = []
            for at, size in ((x * 32, self.mbw * 32), (y * 32, self.mbh * 32)):
                n, at = (32, at) if one else (16, at + 16 * (k & 1 if not v else k >> 1))
                lo, hi = -2 * max(at - 2, 0), 2 * max(size - n - 3 - at, 0)
                if self.r.random() < 0.3 or lo > hi:
                    v.append(0)
                    continue
                near = r.choice((3, 40, 400))
                e = r.randint(-near, near)
                if at < 2:
                    e = abs(e) + 4
                if at > size - n - 3:
                    e = -abs(e) - 6
                v.append(e if lo <= e <= hi else 0)
            out.append(tuple(v))
        return out[:1] * 4 if one else out

    def quant(self, q, top):
        return min(max(q + self.r.choice((0, 0, 0, 1, -1, 2, -3)), 0), top)

    def coded(self, n):
        return self.r.choice((0, 0, self.r.getrandbits(n), (1 << n) - 1))

    def dcs(self, n, q):
        r = self.r
        if r.random() < 0.3:
            return [0] * n
        most = r.choice((1, 3, 12)) if q < (20 if self.kind == "g" else 10) else 1
        return [r.randint(-most, most) for _ in range(n)]

    def levels(self, q):
        """(position in scan order, value) of a block's coefficients."""
        r = self.r
        at, out, most = 1, [], 6 if q < (16 if self.kind == "g" else 9) else 1
        while at < 64 and len(out) < r.choice((1, 2, 4, 6, 9, 20)):
            v = r.randint(1, most)
            out.append((at, -v if r.random() < 0.5 else v))
            at += r.choice((1, 1, 1, 2, 3, 8, 20))
        return out

    # --- the syntax -----------------------------------------------------------------------------------------------
    def predict_vectors(self, x, first, want):
        """The four differences that give want, one at a time, as each is predicted from those before it."""
        zero = [(0, 0)] * 4
        up, left = self.up_mv[x], self.row_mv[x - 1] if x else zero
        corner = self.up_mv[x - 1] if x else zero
        f = self.kind == "f"
        c, out = [None] * 4, [None] * 4
        for k in ((0, 2, 1, 3) if first and x else (0, 1, 2, 3)):
            p = []
            for i in (0, 1):
                if first and not x:
                    p.append(0 if f or k == 0 else c[0][i] if k < 3 else mid(c[0][i], c[1][i], c[2][i]))
                    continue
                if k == 3:
                    p.append(mid(c[0][i], c[1][i], c[2][i]))
                elif first:
                    p.append({0: lambda: mid(left[0][i], left[1][i], left[3][i]),
                              2: lambda: mid(left[1][i], left[3][i], c[0][i]),
                              1: lambda: mid(left[1][i], c[0][i], c[2][i])}[k]())
                elif not x:
                    p.append({0: lambda: mid(up[0][i], up[2][i], up[3][i]), 1: lambda: mid(up[2][i], up[3][i], c[0][i]),
                              2: lambda: mid(up[2][i], c[0][i], c[1][i])}[k]())
                else:
                    p.append({0: lambda: mid(up[2][i], corner[3][i], left[1][i]),
                              1: lambda: mid(up[2][i], up[3][i], c[0][i]),
                              2: lambda: mid(up[2][i], c[0][i], c[1][i]) if f else mid(left[1][i], left[3][i], c[0][i])}[k]())
            c[k] = want[k]
            out[k] = (want[k][0] - p[0], want[k][1] - p[1])
        self.row_mv[x] = c
        return out

    def no_vectors(self, x, first):
        """A macroblock that has none still leaves its prediction for its neighbours."""
        zero = [(0, 0)] * 4
        up, left = self.up_mv[x], self.row_mv[x - 1] if x else zero
        corner = self.up_mv[x - 1] if x else zero
        c = [None] * 4
        f = self.kind == "f"
        for k in ((0, 2, 1, 3) if first and x else (0, 1, 2, 3)):
            v = []
            for i in (0, 1):
                if first and not x:
                    v.append(0)
                elif k == 3:
                    v.append(mid(c[0][i], c[1][i], c[2][i]))
                elif first:
                    v.append(mid(left[0][i], left[1][i], left[3][i]) if k == 0 else
                             mid(left[1][i], left[3][i], c[0][i]) if k == 2 else
                             mid(left[1 if f else 3][i], c[0][i], c[2][i]))
                elif not x:
                    v.append(mid(up[0][i], up[2][i], up[3][i]) if k == 0 else
                             mid(up[2][i], up[3][i], c[0][i]) if k == 1 else mid(up[2][i], c[0][i], c[1][i]))
                else:
                    v.append(mid(up[2][i], corner[3][i], left[1][i]) if k == 0 else
                             mid(up[2][i], up[3][i], c[0][i]) if k == 1 else
                             mid(up[2][i], c[0][i], c[1][i]) if f else mid(left[1][i], left[3][i], c[0][i]))
            c[k] = tuple(v)
        self.row_mv[x] = c

    def put_vectors(self, b, x, y, first):
        want = self.vectors(x, y)
        if self.kind == "f":
            d = self.predict_vectors(x, first, want)
            for i in (0, 1):
                v = [e[i] for e in d]
                n = max(abs(e) for e in v).bit_length()
                b.put(min(n, 7), 3)
                if n >= 7:
                    b.put(n - 7, 2)
                if n:
                    for e in v:
                        b.put(abs(e), n)
                    for e in v:
                        if e:
                            b.put(e < 0, 1)
                if first and not x:
                    b.put(0, 5)
            return
        one = len(set(want)) == 1
        if one:     # one difference from the first block's prediction, for all four
            d = self.predict_vectors(x, first, want)[:1]
        else:
            d = self.predict_vectors(x, first, want)
        b.put(one, 1)
        for i in (0, 1):
            for e in d:
                e = e[i]
                if -8 < e < 8:
                    b.code(G_MV, e if e >= 0 else e + 15)
                    continue
                b.code(G_MV, 15)
                z = 2 * e if e >= 0 else -2 * e - 1
                n = (z + 1).bit_length() - 1
                b.zeros(n - 4, 12)
                b.put(z + 1 - (1 << n), n)

    def sign(self, b, v):
        if v:
            b.put(v < 0, 1)

    def put_dc_g(self, b, dcs):
        b.put(any(dcs), 1)
        if any(dcs):
            for v in dcs:
                a = abs(v)
                if a <= 3:
                    b.ones(a, 12)
                else:
                    n = (a - 2).bit_length() - 1
                    b.ones(n + 3, 12)
                    b.put(a - 2 - (1 << n), n)
                self.sign(b, v)

    def put_dc_f(self, b, dcs, q, base):
        n = max(abs(v) for v in dcs).bit_length()
        b.put(min(n, 7), 3)
        if n >= 7:
            b.put(n - 7, 2)
        if n:
            for k in range(0, len(dcs), 4):
                for v in dcs[k:k + 4]:
                    b.put(abs(v), n)
                for v in dcs[k:k + 4]:
                    self.sign(b, v)
        if base and F_DC_BITS[q] + n < 10:
            b.put(0, 10 - F_DC_BITS[q] - n)

    def put_ac(self, b, cbp, q):
        """A group of four blocks: those with a bit in cbp's low half."""
        for k in range(4):
            if not cbp >> k & 1:
                continue
            f = self.kind == "f"
            table = cbp >> (k + 16) & 1 if f else int(cbp >> 16 != 0)
            skips = (F_SKIP if f else G_SKIP)[table]
            want = dict(self.levels(q))
            at, run = 1, 0
            if f:
                while at < 64:
                    v = want.pop(at, 0)
                    a = abs(v)
                    if a <= 3:
                        b.code(F_VAL[table], a)
                    else:
                        n = (a - 2).bit_length() - 1
                        b.code(F_VAL[table], n + 3)
                        b.put(a - 2 - (1 << n), n)
                    self.sign(b, v)
                    if at > 62:
                        break
                    at += 1
                    run -= 1
                    if run < 1:
                        at, run = self.put_skip(b, skips, at, want, END)
                continue
            while at < 64:
                run -= 1
                if run < 1:
                    at, run = self.put_skip(b, skips, at, want, END)
                    if at >= 64:
                        break
                v = want.pop(at, 0) or 1
                a = abs(v) - 1
                if a < 3:
                    b.ones(a, 12)
                else:
                    a += 1
                    n = (a - 2).bit_length() - 1
                    b.ones(n + 2, 12)
                    b.put(a - 2 - (1 << n), n)
                b.put(v < 0, 1)
                at += 1

    def put_skip(self, b, table, at, want, end):
        if not want:
            b.code(table, end)
            return 64 + at, 0
        gap = min(want) - at
        if gap == 0 and len(want) > 7 and self.r.random() < 0.5:
            b.code(table, 13)
            return at, 7
        if gap <= 10:
            b.code(table, gap)
        else:
            b.code(table, 11)
            b.put(gap, 6)
        return at + gap, 0

    def put_cbp_f(self, b, luma, prev):
        n = 16 if luma else 4
        low = self.coded(n)
        high = low & self.coded(n)
        if luma:
            b.put(0, 1)
            last = prev >> 4 & 15
            for k in range(4):
                g = low >> 4 * k & 15
                b.put(g == last, 1)
                if g != last:
                    b.put(g, 4)
                last = g
            for k in range(4):
                g, h = low >> 4 * k & 15, high >> 4 * k & 15
                if g:
                    if g & (g - 1):
                        b.put(0, 1)
                    for j in range(4):
                        if g >> j & 1:
                            b.put(h >> j, 1)
        else:
            b.put(0, 1)
            b.put(low, 4)
            if low:
                if low & (low - 1):
                    b.put(0, 1)
                for j in range(4):
                    if low >> j & 1:
                        b.put(high >> j, 1)
        return low | high << 16

    def put_cbp_g(self, b, luma, prev):
        high = self.r.getrandbits(1)
        if not luma:
            if self.r.random() < 0.3:
                b.put(1, 1)
                return prev & 0xF0000 | G_CHROMA[prev & 15]
            low = self.coded(4)
            b.put(0, 1)
            b.put(low, 4)
            b.put(high, 1)
            return low | (low << 16 if high else 0)
        ones, mask = bin(prev & 0xFFFF).count("1"), 0
        if ones > 7:
            ones, mask = 16 - ones, 0xFFFF
        low = self.coded(16)
        v = low ^ mask
        if v == 0:
            b.put(1, 1)
        else:
            b.put(0, 1)
            if ones < 4:
                for k in range(0, 16, 4):
                    g = v >> k & 15
                    b.put(g == 0, 1)
                    if g:
                        b.put(g, 4)
            else:
                b.put(v, 16)
        if low or not self.flags & FULL_DC:
            b.put(high, 1)
        return low | (low << 16 if high else 0)

    def put_dq_g(self, b, d):
        a = abs(d)
        if a < 3:
            b.zeros(a, 4)
        elif a < 5:
            b.zeros(3, 4)
            b.put(a - 3, 1)
        else:
            b.zeros(4, 4)
            b.put(a - 5, 5)
        self.sign(b, d)

    def planes_f(self, b, x, first, kind):
        for comp in self.planes:
            luma = comp in (0, 3)
            key = (kind, comp)
            cbp = self.cbp[key] = self.put_cbp_f(b, luma, self.cbp.get(key, 0))
            q0 = self.q.get(key, 8)
            q = self.quant(q0, 15)
            b.code(F_QUANT, abs(q - q0))
            self.sign(b, q - q0)
            self.q[key] = q
            self.put_dc_f(b, self.dcs(16 if luma else 4, q), q, kind == INTRA and first and not x)
            for g in range(4 if luma else 1):
                self.put_ac(b, (cbp >> 4 * g) & 0xF000F, q)

    def q_from(self, x, first, i):
        if first and not x:
            return 16
        if first:
            return self.row_q[x - 1][i]
        if not x:
            return self.up_q[x][i]
        return mid(self.up_q[x][i], self.row_q[x - 1][i], self.up_q[x - 1][i])

    def planes_g(self, b, x, first, kind):
        i = int(kind == RESIDUE)
        qs = [self.q_from(x, first, 0), self.q_from(x, first, 1)]
        q = self.quant(qs[i], 36)
        self.put_dq_g(b, q - qs[i])
        qs[i] = q
        self.row_q[x] = tuple(qs)
        has = True
        for comp in self.planes:
            luma = comp in (0, 3)
            key = (kind, comp)
            if comp == 1 and kind == RESIDUE:
                has = self.r.random() < 0.7
                b.put(has, 1)
                if not has:
                    self.cbp[kind, 1] = self.cbp[kind, 2] = 0
            if not luma and not has:
                continue
            cbp = self.cbp[key] = self.put_cbp_g(b, luma, self.cbp.get(key, 0))
            self.put_dc_g(b, self.dcs(16 if luma else 4, q))
            for g in range(4 if luma else 1):
                self.put_ac(b, cbp >> 4 * g & (0xFFFFFFFF if luma else 0xF000F), q)

    def slice(self, top, bottom, key, b):
        self.up_mv = [[(0, 0)] * 4 for _ in range(self.mbw)]
        self.up_q = [(0, 0)] * self.mbw
        for y in range(top, bottom):
            first = y == top
            self.row_mv = [[(0, 0)] * 4 for _ in range(self.mbw)]
            self.row_q = [(0, 0)] * self.mbw
            self.cbp, self.q, lru = {}, {}, [MOTION, RESIDUE, SKIP, INTRA]
            for x in range(self.mbw):
                kind = INTRA if key else self.type(x, y)
                if not key:
                    if self.kind == "f":
                        b.put(kind, 2)
                    else:
                        k = lru.index(kind)
                        b.zeros({0: 0, 1: 1, 3: 2, 2: 3}[k], 3)
                        if k:
                            s = {1: (0, 1), 3: (2, 3), 2: (1, 2)}[k]
                            lru[s[0]], lru[s[1]] = lru[s[1]], lru[s[0]]
                self.row_q[x] = (self.q_from(x, first, 0), self.q_from(x, first, 1))
                if kind in (MOTION, RESIDUE):
                    self.put_vectors(b, x, y, first)
                elif kind == INTRA:
                    self.no_vectors(x, first)
                if kind in (INTRA, RESIDUE):
                    (self.planes_f if self.kind == "f" else self.planes_g)(b, x, first, kind)
            self.up_mv, self.up_q = self.row_mv, self.row_q
        return b.bytes()

    def rows(self):
        """Where the slices begin and the last one ends."""
        if self.form == "j":
            n = J_SLICES[self.header & 3]
            start, end, rows = 0, 32 * self.mbh + 32 * n - 1, [0]
            for k in range(n - 1):
                start += ((end - start) // (n - k)) & ~31
                end -= 32
                rows.append(start // 32)
            return rows + [self.mbh]
        if self.kind == "f" or self.mbh * 32 >= 128:
            return [0, ((self.h // 2 + 16) & ~31) // 32, self.mbh]
        return [0, self.mbh]

    def frame(self, key, flags):
        self.flags = flags
        first = Bits()
        if flags & SKIPS:       # a bit for each edge between blocks that isn't smoothed, but for the picture's own
            for off, n in ((0x8000, ((self.h + 15) & ~15) // 8 - 1), (0x4000, ((self.w + 31) & ~31) // 8 - 1)):
                if not flags & off:
                    first.put(0, 1)
                    first.put(self.r.getrandbits(n) & self.r.getrandbits(n), n)
        rows = self.rows()
        parts = [self.slice(a, z, key, Bits() if a else first) for a, z in zip(rows, rows[1:])]
        head = struct.pack("<I", flags)
        end = 4 * len(parts)
        for p in parts[:-1]:
            end += len(p)
            head += struct.pack("<I", end)
        return head + b"".join(parts)

    # --- the sound: 48,000 Hz, two channels, in blocks of 1,920 samples of each (2,048 with the cross-fade) ----------
    BANDS, COEFFICIENTS, BLOCK = 25, 2048, 7680

    def sound_block(self):
        b, r = Bits(), self.r
        b.put(0, 2)
        for _ in range(2):
            for _ in range(2):                              # the first two, as floats: exponent, mantissa, sign
                b.put(r.randint(4, 12), 5)
                b.put(r.getrandbits(23), 23)
                b.put(r.getrandbits(1), 1)
            for _ in range(self.BANDS):
                b.put(r.randint(10, 45), 8)
            at = 2
            while at < self.COEFFICIENTS:
                b.put(0, 1)                                  # a run of eight with one width
                width = r.choice((0, 2, 4)) if at < 400 else 0
                b.put(width, 4)
                for _ in range(min(8, self.COEFFICIENTS - at) if width else 0):
                    v = r.getrandbits(width)
                    b.put(v, width)
                    if v:
                        b.put(r.getrandbits(1), 1)
                at += 8
        return b.bytes()

    def sound(self, k, frames):
        """Frame k's packet: the bytes of samples in it, then its blocks. The first frame has most of them, as Bink
        reads ahead, and the last one ends inside a block."""
        n = 6 if k == 0 else 1
        size = n * self.BLOCK if k < frames - 1 else 1000 * 4
        self.most = max(getattr(self, "most", 0), size)
        d = struct.pack("<I", size) + b"".join(self.sound_block() for _ in range(n))
        return struct.pack("<I", len(d)) + d

    def file(self, frames, sound=False):
        """frames: (is a key frame, its flags) each."""
        data = [(self.sound(k, len(frames)) if sound else b"") + self.frame(*f) for k, f in enumerate(frames)]
        track = b"\0\x10\7\2" if self.form == "j" else b""      # (what those of the game have there)
        track += struct.pack("<III", self.most, 0x70000000 | 48000, 0) if sound else b""
        at = 44 + len(track) + 4 * (len(data) + 1)
        index, body = [], b""
        for (key, _), d in zip(frames, data):
            index.append(at | int(key))
            body += d
            at += len(d)
        index.append(at)
        return (b"KB2" + self.form.encode() +
                struct.pack("<10I", at - 8, len(data), max(map(len, data)), len(data), self.w, self.h, 24, 1, self.header, int(sound)) + track +
                struct.pack("<%dI" % len(index), *index) + body)


def main():
    p = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    p.add_argument("out")
    p.add_argument("--kind", choices="fgj", default="g")
    p.add_argument("--size", default="256x192")
    p.add_argument("--frames", type=int, default=8)
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--flags", default=None, help="the frames' flags (default: the game's videos')")
    p.add_argument("--outside", type=int, default=0, metavar="N")
    p.add_argument("--alpha", action="store_true")
    p.add_argument("--sound", action="store_true")
    a = p.parse_args()
    w, h = map(int, a.size.split("x"))
    flags = int(a.flags, 16) if a.flags else {"g": 0x2018, "f": 0x20, "j": 0x72018}[a.kind]
    with open(a.out, "wb") as f:
        f.write(Video(a.kind, w, h, a.seed, a.outside, a.alpha).file([(k == 0, flags) for k in range(a.frames)], a.sound))


if __name__ == "__main__":
    main()
