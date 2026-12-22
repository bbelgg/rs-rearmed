#!/usr/bin/env python3
"""Tests of cab.py with cabinets made here: stored, MSZIP, and LZX streams written by a small encoder below (a
verbatim block of literals and matches, an aligned one, a stored one, across frames, with the x86 CALL
translation), in a cabinet and in a program with cabinets in it. Microsoft's own cabinets are read on Linux by
the Learn & Play setup's run on the box, checked by their SHA-256 (docs/linux/TESTING.md).

    python3 win-x86/install/test_cab.py
"""
import os
import random
import shutil
import struct
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cab  # noqa: E402


class BitWriter:
    """LZX's bit order: 16-bit little-endian words, most significant bit first."""

    def __init__(self):
        self.words, self.acc, self.n = bytearray(), 0, 0

    def put(self, value, n):
        for i in range(n - 1, -1, -1):
            self.acc = self.acc << 1 | (value >> i) & 1
            self.n += 1
            if self.n == 16:
                self.words += struct.pack("<H", self.acc)
                self.acc = self.n = 0

    def align(self):
        if self.n:
            self.put(0, 16 - self.n)

    def raw(self, data):
        self.words += data


def lzx_encode(data, window_bits=15, aligned=False, stored_from=None, e8_filesize=0):
    """DATA as an LZX stream: literals, and matches of 3..20 bytes found at offsets 1..64 (and the repeated
    offset); a stored block from STORED_FROM on. Every code is a fixed length, sent through the pretree."""
    slots = cab.POSITION_SLOTS[window_bits]
    main_n = cab.NUM_CHARS + slots * 8
    w = BitWriter()
    w.put(1 if e8_filesize else 0, 1)
    if e8_filesize:
        w.put(e8_filesize >> 16, 16)
        w.put(e8_filesize & 0xFFFF, 16)
    old_main, old_len = [0] * main_n, [0] * cab.SECONDARY_LENGTHS

    def lengths(old, new):
        for k in range(cab.PRETREE):
            w.put(5, 4)
        for i, n in enumerate(new):
            w.put((old[i] - n) % 17, 5)  # pretree code of symbol z is z: all 20 are 5 bits long
    end = len(data) if stored_from is None else stored_from
    w.put(cab.BLOCK_ALIGNED if aligned else cab.BLOCK_VERBATIM, 3)
    w.put(end >> 8, 16)
    w.put(end & 0xFF, 8)
    if aligned:
        for _ in range(cab.ALIGNED):
            w.put(3, 3)  # aligned code k is k, 3 bits
    main_lens, len_lens = [10] * main_n, [8] * cab.SECONDARY_LENGTHS
    lengths(old_main[:256], main_lens[:256])
    lengths(old_main[256:], main_lens[256:])
    lengths(old_len, len_lens)
    pos, r0 = 0, 1
    while pos < end:
        frame_end = min((pos // cab.FRAME + 1) * cab.FRAME, end)
        best = (0, 0)
        for off in [r0] + list(range(1, 65)):
            if off > pos:
                continue
            n = 0
            while n < 20 and pos + n < frame_end and data[pos + n] == data[pos + n - off]:
                n += 1
            if n > best[0]:
                best = (n, off)
        n, off = best
        if n >= 3:
            header = min(n - 2, 7)
            if off == r0:
                slot, value = 0, None
            elif off == 1:
                slot, value, r0 = 3, None, 1
            else:
                v = off + 2
                slot = max(s for s in range(4, slots) if cab.POSITION_BASE[s] <= v)
                value = v - cab.POSITION_BASE[slot]
                r0 = off
            w.put(cab.NUM_CHARS + slot * 8 + header, 10)
            if header == 7:
                w.put(n - 2 - 7, 8)
            if value is not None:
                extra = cab.EXTRA_BITS[slot]
                if aligned and extra >= 3:
                    w.put(value >> 3, extra - 3)
                    w.put(value & 7, 3)
                elif extra:
                    w.put(value, extra)
            pos += n
        else:
            w.put(data[pos], 10)
            pos += 1
        if pos % cab.FRAME == 0 or pos == len(data):
            w.align()
    if stored_from is not None:
        rest = data[stored_from:]
        w.put(cab.BLOCK_UNCOMPRESSED, 3)
        w.put(len(rest) >> 8, 16)
        w.put(len(rest) & 0xFF, 8)
        w.align() if w.n else w.put(0, 16)
        w.raw(struct.pack("<III", r0, 1, 1) + rest + (b"\0" if len(rest) & 1 else b""))
    w.align()
    return bytes(w.words)


def e8_forward(data, filesize):
    """The compressor's side of the CALL translation, frame by frame (relative targets made absolute)."""
    out = bytearray(data)
    for start in range(0, len(out), cab.FRAME):
        frame = out[start:start + cab.FRAME]
        if len(frame) <= 10:
            break
        i = 0
        while i < len(frame) - 10:
            if frame[i] == 0xE8:
                cur = start + i
                rel = struct.unpack_from("<i", frame, i + 1)[0]
                if -cur <= rel < filesize:
                    absolute = rel + cur if rel < filesize - cur else rel - filesize
                    struct.pack_into("<i", frame, i + 1, absolute)
                i += 5
            else:
                i += 1
        out[start:start + cab.FRAME] = frame
    return bytes(out)


def cabinet(files, kind="lzx", **kw):
    """A one-folder cabinet of files [(name, bytes)]: stored, MSZIP or LZX (window 2^15)."""
    blob = b"".join(d for _, d in files)
    if kind == "lzx":
        stream = lzx_encode(blob, **kw)
        # cut anywhere: cab.py reads a folder's blocks as one stream, as libmspack does
        k = max(len(stream) // 30000 + 1, len(blob) // 30000 + 1)
        cut = [len(stream) * i // k // 2 * 2 for i in range(k + 1)]
        blocks = [(stream[cut[i]:cut[i + 1]], len(blob) * (i + 1) // k - len(blob) * i // k) for i in range(k)]
        ctype = 0x0F03
    else:
        blocks = []
        for i in range(0, max(len(blob), 1), 32768):
            chunk = blob[i:i + 32768]
            if kind == "mszip":
                c = zlib.compressobj(9, zlib.DEFLATED, -15, zdict=blob[max(0, i - 32768):i]) if i else \
                    zlib.compressobj(9, zlib.DEFLATED, -15)
                blocks.append((b"CK" + c.compress(chunk) + c.flush(), len(chunk)))
            else:
                blocks.append((chunk, len(chunk)))
        ctype = 1 if kind == "mszip" else 0
    entries, off = b"", 0
    for name, d in files:
        entries += struct.pack("<IIHHHH", len(d), off, 0, 0x5021, 0, 0x20) + name.encode() + b"\0"
        off += len(d)
    coff_files = 36 + 8
    data_start = coff_files + len(entries)
    body = b"".join(struct.pack("<IHH", 0, len(b), u) + b for b, u in blocks)
    header = b"MSCF" + struct.pack("<IIIIIBBHHHHH", 0, data_start + len(body), 0, coff_files, 0, 3, 1, 1,
                                   len(files), 0, 1, 0)
    return header + struct.pack("<IHH", data_start, len(blocks), ctype) + entries + body


def text(n, seed=1):
    """N bytes with repeats in them, as a program's are."""
    rnd = random.Random(seed)
    words = [bytes(rnd.randrange(256) for _ in range(rnd.randrange(2, 12))) for _ in range(40)]
    out = bytearray()
    while len(out) < n:
        out += rnd.choice(words)
    return bytes(out[:n])


class TestCab(unittest.TestCase):
    def setUp(self):
        self.top = tempfile.mkdtemp(prefix="cab-")

    def tearDown(self):
        shutil.rmtree(self.top, ignore_errors=True)

    def archive(self, data, name="a.cab"):
        p = os.path.join(self.top, name)
        with open(p, "wb") as f:
            f.write(data)
        return p

    def roundtrip(self, files, kind, **kw):
        p = self.archive(cabinet(files, kind, **kw))
        got = cab.extract(p, os.path.join(self.top, "out"), [n.upper() for n, _ in files])
        for name, data in files:
            with open(got[name.lower()], "rb") as f:
                self.assertEqual(f.read(), data, name)

    def test_stored(self):
        self.roundtrip([("a.dll", text(70000)), ("b.inf", b"inf")], "stored")

    def test_mszip_across_blocks(self):
        self.roundtrip([("a.dll", text(100000)), ("b.inf", b"inf")], "mszip")

    def test_lzx_verbatim_across_frames(self):
        self.roundtrip([("d3dx9_42.dll", text(80000)), ("x.inf", text(500, 2))], "lzx")

    def test_lzx_aligned(self):
        self.roundtrip([("a.dll", text(40000, 3))], "lzx", aligned=True)

    def test_lzx_stored_block_after_a_verbatim_one(self):
        self.roundtrip([("a.dll", text(33001, 4)), ("b", bytes(range(256)) * 9 + b"odd")], "lzx", stored_from=33001)

    def test_lzx_call_translation(self):
        rnd = random.Random(5)
        data = bytearray(text(70000, 6))
        for i in range(0, len(data) - 20, 97):
            data[i] = 0xE8
            struct.pack_into("<i", data, i + 1, rnd.randrange(-i, 60000))
        data = bytes(data)
        size = 12000000
        stream = lzx_encode(e8_forward(data, size), e8_filesize=size)
        self.assertEqual(cab.Lzx(15).decode(stream, len(data)), data)

    def test_lzx_decodes_only_as_far_as_asked(self):
        data = text(90000, 7)
        self.assertEqual(cab.Lzx(15).decode(lzx_encode(data), len(data), 1000), data[:1000])

    def test_in_a_program_and_a_cabinet_in_a_cabinet(self):
        inner = cabinet([("F_CENTRAL_msvcr100_x86", text(5000, 8)), ("F_CENTRAL_atl100_x86", b"atl")], "lzx")
        exe = b"MZ" + b"\0" * 0x3e + b"\x90" * 3000 + cabinet([("_sfx_manifest_", b"m"), ("vc_red.cab", inner)],
                                                              "lzx")
        p = self.archive(exe, "vcredist_x86.exe")
        got = cab.extract(p, os.path.join(self.top, "x"), ["VC_RED.CAB"])
        got = cab.extract(got["vc_red.cab"], os.path.join(self.top, "vc"), ["F_CENTRAL_msvcr100_x86"])
        with open(got["f_central_msvcr100_x86"], "rb") as f:
            self.assertEqual(f.read(), text(5000, 8))

    def test_names_with_folders_stay_under_dest(self):
        p = self.archive(cabinet([("..\\..\\up.dll", b"x"), (".\\a\\b.dll", b"y")], "stored"))
        got = cab.extract(p, os.path.join(self.top, "o"), ["up.dll", "b.dll"])
        for path in got.values():
            self.assertTrue(os.path.realpath(path).startswith(os.path.realpath(os.path.join(self.top, "o"))))

    def test_not_a_cabinet(self):
        p = self.archive(b"MZ" + b"MSCF\0\0\0\0" + b"\xff" * 64)
        self.assertEqual(cab.extract(p, self.top, ["a"]), {})

    def test_quantum_is_refused(self):
        data = bytearray(cabinet([("a", b"x" * 10)], "stored"))
        struct.pack_into("<H", data, 36 + 6, 2)
        with self.assertRaises(cab.CabError):
            cab.extract(self.archive(bytes(data)), self.top, ["a"])


if __name__ == "__main__":
    unittest.main()
