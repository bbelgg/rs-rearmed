#!/usr/bin/env python3
"""An HDR frame, looked at where there is no HDR screen: its values as nits.

    python3 linux/test/hdr_look.py FRAME [--at X,Y ...] [--view OUT.png] [--map OUT.png]

FRAME is a picture of the window's values, as rs-rearmed's --picture and Learn & Play's RS_GL_SNAPSHOT_DIR save them with
RS_HDR=auto or glow (a 16-bit PPM whose comment says how the values are encoded), or a folder hdr_compositor.py kept a
frame in. It says the darkest and the brightest light, and how much of the picture is above ordinary white.

    --at X,Y   the light of a pixel, its three channels in nits (BT.709's; X and Y from the top left)
    --view     the picture as an ordinary screen shows it, with room above white: white at 60% of the light
    --map      what is above white in colour, dark red to yellow for white to the peak, over a grey picture
"""
import argparse
import json
import os
import struct
import sys
import zlib
from array import array

M1, M2, C1, C2, C3 = 2610 / 16384, 2523 / 4096 * 128, 3424 / 4096, 2413 / 4096 * 32, 2392 / 4096 * 32


def pq_nits(e):
    """SMPTE ST 2084: the light of the signal E (0 to 1)."""
    p = max(e, 0) ** (1 / M2)
    return 10000 * (max(p - C1, 0) / (C2 - C3 * p)) ** (1 / M1)


# BT.2020's light in BT.709's channels (the inverse of BT.2087's matrix)
TO_709 = ((1.660491, -0.587641, -0.072850), (-0.124550, 1.132900, -0.008349), (-0.018151, -0.100579, 1.118730))


class Frame:
    """w, h; white and peak in nits on the screen; nits(x, y) the light of a pixel there, in BT.709's channels."""

    def __init__(self, path):
        if os.path.isdir(path):
            self._kept(path)
        else:
            self._ppm(path)

    def _ppm(self, path):
        with open(path, "rb") as f:
            data = f.read()
        words, at, note = [], 0, ""
        while len(words) < 4:
            end = data.index(b"\n", at)
            line = data[at:end]
            at = end + 1
            if line.startswith(b"#"):
                note = line[1:].decode().strip()
            else:
                words += line.split()
        self.w, self.h, most = int(words[1]), int(words[2]), int(words[3])
        if most == 65535:
            v = array("H")
            v.frombytes(data[at:at + self.w * self.h * 6])
            if sys.byteorder == "little":
                v.byteswap()
        else:
            v = data[at:]
        self.values, self.most = v, most
        f = dict(zip(note.split()[2::2], note.split()[3::2])) if note.startswith("hdr ") else {}
        self.kind = note.split()[1] if f else "ordinary"
        self.white, self.peak = float(f.get("white", 100)), float(f.get("peak", 100))
        signal = float(f.get("signal-white", 203))
        if self.kind == "pq":  # (the desktop shows the signal's 203 nits as its own white)
            self.table = [pq_nits(k / most) * self.white / signal for k in range(most + 1)]
        else:
            top = float(f.get("end", self.peak)) if self.kind == "gamma" else self.white
            self.table = [(k / most) ** 2.2 * top for k in range(most + 1)]

    def _kept(self, path):
        with open(os.path.join(path, "last.json")) as f:
            j = json.load(f)
        with open(os.path.join(path, "last.raw"), "rb") as f:
            raw = f.read()
        self.w, self.h, stride, d = j["w"], j["h"], j["stride"], j["description"] or {}
        shifts = {"XB30": (0, 10, 20), "AB30": (0, 10, 20), "XR30": (20, 10, 0), "AR30": (20, 10, 0)}.get(j["format"],
                                                                                                    (16, 8, 0))
        self.most = 1023 if j["format"].endswith("30") else 255
        self.values = v = array("H", bytes(self.w * self.h * 6))
        o = 0
        for y in range(self.h):
            for p in struct.unpack_from("<%dI" % self.w, raw, y * stride):
                for s in shifts:
                    v[o] = p >> s & self.most
                    o += 1
        # The light the desktop makes of it: the description's white is shown at the screen's
        self.kind = "pq" if d.get("tf") == 11 else "gamma" if "luminances" in d else "ordinary"
        _, most, white = d.get("luminances", (50, 10000, 203) if self.kind == "pq" else (2000, 80, 80))
        self.white = float(j["white"] if j["hdr"] else 80)
        scale = self.white / white
        self.peak = (d["mastering"][1] if "mastering" in d else d.get("max_cll", most)) * scale
        self.table = [(pq_nits(k / self.most) if self.kind == "pq" else (k / self.most) ** 2.2 * most) * scale
                      for k in range(self.most + 1)]

    def nits(self, x, y):
        o = (y * self.w + x) * 3
        c = [self.table[self.values[o + k]] for k in range(3)]
        return [max(sum(m * v for m, v in zip(row, c)), 0) for row in TO_709] if self.kind == "pq" else c


def png(path, w, h, rgb):
    """An 8-bit RGB picture."""
    rows = b"".join(b"\0" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("frame")
    ap.add_argument("--at", action="append", default=[])
    ap.add_argument("--view")
    ap.add_argument("--map")
    a = ap.parse_args(argv)
    f = Frame(a.frame)
    view, above_map = bytearray(), bytearray()
    most, least, over, twice = 0.0, 1e9, 0, 0
    for y in range(f.h):
        for x in range(f.w):
            c = f.nits(x, y)
            m = max(c)
            most, least = max(most, m), min(least, m)
            over += m > f.white * 1.02
            twice += m > f.white * 2
            if a.view:
                view += bytes(min(255, int((v / f.white * 0.6) ** (1 / 2.2) * 255 + 0.5)) if v < f.white / 0.6 else 255 for v in c)
            if a.map:
                if m > f.white * 1.02:
                    t = min(1.0, (m / f.white - 1) / max(f.peak / f.white - 1, 0.01))
                    above_map += bytes((int(140 + 115 * min(1, 2 * t)), int(255 * t), 0))
                else:
                    g = int((m / f.white) ** (1 / 2.2) * 90)
                    above_map += bytes((g, g, g))
    n = f.w * f.h
    print("%dx%d, %s; white %.0f nits, peak %.0f: from %.2f to %.0f nits; above white %.2f%% of it, above twice white %.2f%%" %
          (f.w, f.h, f.kind, f.white, f.peak, least, most, 100 * over / n, 100 * twice / n))
    for at in a.at:
        x, y = (int(v) for v in at.split(","))
        print("%d,%d: %s nits" % (x, y, " ".join("%.1f" % v for v in f.nits(x, y))))
    if a.view:
        png(a.view, f.w, f.h, view)
    if a.map:
        png(a.map, f.w, f.h, above_map)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
