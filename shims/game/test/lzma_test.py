#!/usr/bin/env python3
"""Streams for lzma_test (lzma_test.c): made-up data packed by Python's lzma module as raw LZMA and LZMA2, with every
literal and position setting and small and large dictionaries. (They have an end mark; the games' archives, whose streams
have none, are the other tests': linux/test/crypto_test.c, win-x86/test/natives_compare.c.)

    lzma_test.py PROGRAM     write the cases to a file of its own and run PROGRAM on them; exit with its status
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

try:
    import lzma
except ImportError:  # a Python built without liblzma
    lzma = None

rng = random.Random(7)


def data(kind, n):
    if kind == 0:
        return b"".join(rng.choice([b"SongName", b"Tuning", b'":"', b"0.0", b"e_flat", b", ", b"\n"]) for _ in range(n // 4))[:n]
    if kind == 1:
        return bytes(rng.getrandbits(8) for _ in range(n))
    if kind == 2:
        return (b"\0" * 300 + b"\x7f\1\2\3") * (n // 304 + 1)
    if kind == 3:  # an array of floats, as a mesh's
        return b"".join(struct.pack("<f", rng.gauss(0, 1) if k % 3 else k / 7) for k in range(n // 4))
    block = bytes(rng.getrandbits(8) for _ in range(5000))
    return b"".join(block[rng.randrange(4000):][:rng.randrange(1, 900)] for _ in range(n // 400 + 1))


def cases():
    settings = [(lc, lp, pb) for lc in range(9) for lp in range(5) for pb in range(5) if lc + lp <= 4]
    for k in range(400):
        lc, lp, pb = settings[k % len(settings)] if k % 2 else (3, 0, 2)
        n = k if k < 30 else rng.randrange(1, 3000) if k % 5 else rng.randrange(1, 300000)
        raw = data(k % 5, n)
        size = 1 << rng.randrange(12, 23)
        lzma2 = k % 4 == 3
        f = {"id": lzma.FILTER_LZMA2 if lzma2 else lzma.FILTER_LZMA1, "lc": lc, "lp": lp, "pb": pb, "dict_size": size,
             "preset": rng.randrange(10)}
        packed = lzma.compress(raw, lzma.FORMAT_RAW, filters=[f])  # (raw LZMA with its end mark)
        if lzma2:
            prop = next(p for p in range(41) if (2 | p & 1) << (p // 2 + 11) >= size)
            yield 0x21, bytes([prop, 0, 0, 0, 0]), packed, raw
        else:
            yield 0x30101, struct.pack("<BI", (pb * 5 + lp) * 9 + lc, size), packed, raw


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    if not lzma:
        return print("LZMA test: skipped: this Python has no lzma module")
    with tempfile.TemporaryDirectory() as tmp:
        path = os.path.join(tmp, "cases")
        with open(path, "wb") as f:
            for method, props, packed, raw in cases():
                f.write(struct.pack("<III", method, len(packed), len(raw)) + props + packed + raw)
        sys.exit(subprocess.call([os.path.abspath(sys.argv[1]), path]))


if __name__ == "__main__":
    main()
