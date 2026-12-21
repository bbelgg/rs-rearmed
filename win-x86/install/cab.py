#!/usr/bin/env python3
"""Microsoft cabinets read in Python: the files Learn & Play needs from the redistributables, where there is no
bsdtar to read them (Linux: GNU tar can't, and cabextract is not on every system).

    cab.py list ARCHIVE                  the files in ARCHIVE's cabinets
    cab.py extract ARCHIVE DEST NAME...  the files named (case-insensitive, by their base names) into DEST

ARCHIVE is a cabinet (.cab) or a program with cabinets in it (a self-extracting redistributable: vcredist_x86.exe,
directx_Jun2010_redist.exe), whose cabinets are found by their signature as bsdtar finds them. The three kinds of
data a cabinet of Microsoft's has are read: stored, MSZIP (zlib) and LZX (here, after libmspack's lzxd.c and
Microsoft's LZX DELTA specification, [MS-PATCH]). Quantum, which no redistributable uses, is not. A folder is
decoded only as far as the last file wanted in it. Nothing is checked here: the caller checks each file's SHA-256
(lp_install.py's Redist), as it does what tar extracts.

Standard library only.
"""
import os
import struct
import sys
import zlib

SIGNATURE = b"MSCF\0\0\0\0"


class CabError(Exception):
    pass


class Cabinet:
    """One cabinet at OFFSET in DATA: its folders [(data offset, blocks, compression)] and files [(name, size,
    offset in the folder's data, folder)]."""

    def __init__(self, data, offset=0):
        if data[offset:offset + 8] != SIGNATURE:
            raise CabError("not a cabinet")
        self.data, self.base = data, offset
        (self.size, coff_files, minor, major, nfolders, nfiles, flags) = struct.unpack_from("<I4xI4xBBHHH", data,
                                                                                            offset + 8)
        if major != 1 or not nfolders or self.size < 36 or offset + self.size > len(data):
            raise CabError("not a cabinet")
        p = offset + 36
        folder_reserve = data_reserve = 0
        if flags & 4:
            header_reserve, folder_reserve, data_reserve = struct.unpack_from("<HBB", data, p)
            p += 4 + header_reserve
        for flag in (1, 2):  # the previous and next cabinet's names: two strings each
            if flags & flag:
                for _ in range(2):
                    p = data.index(b"\0", p) + 1
        self.data_reserve = data_reserve
        self.folders = []
        for _ in range(nfolders):
            start, blocks, kind = struct.unpack_from("<IHH", data, p)
            self.folders.append((offset + start, blocks, kind))
            p += 8 + folder_reserve
        self.files = []
        p = offset + coff_files
        for _ in range(nfiles):
            size, at, folder = struct.unpack_from("<IIH", data, p)
            end = data.index(b"\0", p + 16)
            name = data[p + 16:end].decode("utf-8" if struct.unpack_from("<H", data, p + 14)[0] & 0x80 else "latin-1")
            self.files.append((name.replace("\\", "/"), size, at, folder))
            p = end + 1

    def blocks(self, folder):
        """The folder's data blocks: [(compressed bytes, uncompressed size)]."""
        p, count, _ = self.folders[folder]
        out = []
        for _ in range(count):
            size, usize = struct.unpack_from("<HH", self.data, p + 4)
            p += 8 + self.data_reserve
            out.append((self.data[p:p + size], usize))
            p += size
        return out

    def folder_data(self, folder, upto):
        """The folder's uncompressed data, at least its first UPTO bytes."""
        kind = self.folders[folder][2]
        blocks = self.blocks(folder)
        if kind & 0xF == 0:
            return b"".join(b for b, _ in blocks)
        if kind & 0xF == 1:
            return mszip(blocks, upto)
        if kind & 0xF == 3:
            return Lzx((kind >> 8) & 0x1F).decode(b"".join(b for b, _ in blocks), sum(u for _, u in blocks), upto)
        raise CabError("compression %#x is not read here" % kind)


def cabinets(data):
    """The cabinets in DATA: a cabinet, or a program with cabinets in it (each found by its signature)."""
    out, at = [], 0
    while True:
        i = data.find(SIGNATURE, at)
        if i < 0:
            return out
        try:
            cab = Cabinet(data, i)
        except (CabError, struct.error, ValueError, IndexError):
            at = i + 1
            continue
        out.append(cab)
        at = i + cab.size


def mszip(blocks, upto):
    """MSZIP: each block "CK" and raw deflate, with the 32 KB before it as its dictionary."""
    out = bytearray()
    for data, _ in blocks:
        if data[:2] != b"CK":
            raise CabError("an MSZIP block without its CK")
        z = zlib.decompressobj(-15, zdict=bytes(out[-32768:])) if out else zlib.decompressobj(-15)
        out += z.decompress(data[2:]) + z.flush()
        if len(out) >= upto:
            break
    return bytes(out)


# --- LZX ------------------------------------------------------------------------------------------------------

FRAME = 32768
MIN_MATCH = 2
NUM_CHARS = 256
PRIMARY_LENGTHS = 7
SECONDARY_LENGTHS = 249
PRETREE = 20
ALIGNED = 8
BLOCK_VERBATIM, BLOCK_ALIGNED, BLOCK_UNCOMPRESSED = 1, 2, 3
POSITION_SLOTS = {15: 30, 16: 32, 17: 34, 18: 36, 19: 38, 20: 42, 21: 50}

EXTRA_BITS, POSITION_BASE = [], []
_j = 0
for _i in range(0, 52, 2):
    EXTRA_BITS += [_j, _j]
    if _i and _j < 17:
        _j += 1
_j = 0
for _i in range(52):
    POSITION_BASE.append(_j)
    _j += 1 << EXTRA_BITS[_i]
del _i, _j


def huffman_table(lengths):
    """A table of 2^16 entries for codes of LENGTHS (canonical, read most significant bit first): the entry of the
    next 16 bits is symbol << 5 | the code's length. 0 where no code starts (an empty tree)."""
    table = [0] * 65536
    code = 0
    for n in range(1, 17):
        span = 1 << (16 - n)
        for sym, length in enumerate(lengths):
            if length == n:
                start = code * span
                if start + span > 65536:
                    raise CabError("an LZX code table that does not fit")
                table[start:start + span] = [sym << 5 | n] * span
                code += 1
        code <<= 1
    return table


class Bits:
    """LZX's bit stream: 16-bit little-endian words, each read from its most significant bit; zeros past the end."""

    def __init__(self, data):
        self.data, self.pos, self.buf, self.left = data, 0, 0, 0

    def ensure(self, n):
        while self.left < n:
            word = self.data[self.pos:self.pos + 2]
            self.pos += 2
            self.buf = (self.buf << 16) | (int.from_bytes(word.ljust(2, b"\0"), "little"))
            self.left += 16

    def peek(self, n):
        self.ensure(n)
        return (self.buf >> (self.left - n)) & ((1 << n) - 1)

    def drop(self, n):
        self.left -= n
        self.buf &= (1 << self.left) - 1

    def read(self, n):
        if not n:
            return 0
        v = self.peek(n)
        self.drop(n)
        return v

    def symbol(self, table):
        e = table[self.peek(16)]
        if not e:
            raise CabError("an LZX code that is in no table")
        self.drop(e & 31)
        return e >> 5

    def byte(self):
        b = self.data[self.pos] if self.pos < len(self.data) else 0
        self.pos += 1
        return b


class Lzx:
    def __init__(self, window_bits):
        if window_bits not in POSITION_SLOTS:
            raise CabError("an LZX window of 2^%d bytes" % window_bits)
        self.window_size = 1 << window_bits
        self.main_elements = NUM_CHARS + POSITION_SLOTS[window_bits] * 8

    def read_lengths(self, bits, lens, first, last):
        pre = huffman_table([bits.read(4) for _ in range(PRETREE)])
        x = first
        while x < last:
            z = bits.symbol(pre)
            if z == 17:
                n = min(bits.read(4) + 4, last - x)  # (a run past the end, which a good stream has not)
                lens[x:x + n] = [0] * n
                x += n
            elif z == 18:
                n = min(bits.read(5) + 20, last - x)
                lens[x:x + n] = [0] * n
                x += n
            elif z == 19:
                n = min(bits.read(1) + 4, last - x)
                z = (lens[x] - bits.symbol(pre)) % 17
                lens[x:x + n] = [z] * n
                x += n
            else:
                lens[x] = (lens[x] - z) % 17
                x += 1

    def decode(self, data, length, upto=None):
        """The first UPTO bytes (default: all LENGTH) of the stream DATA, which holds LENGTH bytes."""
        upto = length if upto is None else min(upto, length)
        bits = Bits(data)
        window = bytearray(self.window_size)
        wsize = self.window_size
        main_lens = [0] * self.main_elements
        length_lens = [0] * SECONDARY_LENGTHS
        main = lengths = aligned = None
        r0 = r1 = r2 = 1
        block_type = block_length = remaining = 0
        out = bytearray()
        posn = frame_posn = 0
        frame = 0
        intel_started = False
        intel_curpos = 0
        intel_filesize = (bits.read(16) << 16 | bits.read(16)) if bits.read(1) else 0
        while len(out) < upto:
            frame_size = min(FRAME, length - len(out))
            todo = frame_posn + frame_size - posn
            while todo > 0:
                if remaining == 0:
                    if block_type == BLOCK_UNCOMPRESSED and block_length & 1:
                        bits.byte()  # (the byte that pads an odd-sized stored block)
                    block_type = bits.read(3)
                    block_length = remaining = bits.read(16) << 8 | bits.read(8)
                    if block_type == BLOCK_ALIGNED:
                        aligned = huffman_table([bits.read(3) for _ in range(ALIGNED)])
                    if block_type in (BLOCK_VERBATIM, BLOCK_ALIGNED):
                        self.read_lengths(bits, main_lens, 0, NUM_CHARS)
                        self.read_lengths(bits, main_lens, NUM_CHARS, self.main_elements)
                        main = huffman_table(main_lens)
                        if main_lens[0xE8]:
                            intel_started = True
                        self.read_lengths(bits, length_lens, 0, SECONDARY_LENGTHS)
                        lengths = huffman_table(length_lens)
                    elif block_type == BLOCK_UNCOMPRESSED:
                        intel_started = True
                        if bits.left == 0:
                            bits.ensure(16)
                        bits.left = bits.buf = 0  # (1 to 16 bits, to the next 16-bit boundary)
                        r0, r1, r2 = struct.unpack("<III", bytes(bits.byte() for _ in range(12)))
                    else:
                        raise CabError("an LZX block of type %d" % block_type)
                run = min(remaining, todo)
                todo -= run
                remaining -= run
                if block_type == BLOCK_UNCOMPRESSED:
                    chunk = bits.data[bits.pos:bits.pos + run]
                    window[posn:posn + run] = chunk.ljust(run, b"\0")
                    bits.pos += run
                    posn += run
                    continue
                while run > 0:
                    sym = bits.symbol(main)
                    if sym < NUM_CHARS:
                        window[posn] = sym
                        posn += 1
                        run -= 1
                        continue
                    sym -= NUM_CHARS
                    match = sym & PRIMARY_LENGTHS
                    if match == PRIMARY_LENGTHS:
                        match += bits.symbol(lengths)
                    match += MIN_MATCH
                    slot = sym >> 3
                    if slot == 0:
                        offset = r0
                    elif slot == 1:
                        offset, r1 = r1, r0
                        r0 = offset
                    elif slot == 2:
                        offset, r2 = r2, r0
                        r0 = offset
                    else:
                        if slot == 3:
                            offset = 1
                        else:
                            extra = EXTRA_BITS[slot] if slot < 36 else 17
                            offset = POSITION_BASE[slot] - 2
                            if block_type == BLOCK_ALIGNED and extra >= 3:
                                if extra > 3:
                                    offset += bits.read(extra - 3) << 3
                                offset += bits.symbol(aligned)
                            elif extra:
                                offset += bits.read(extra)
                            elif block_type == BLOCK_ALIGNED:
                                offset = 1  # (not in the specification; libmspack's choice)
                        r2, r1, r0 = r1, r0, offset
                    if posn + match > wsize:
                        raise CabError("an LZX match past the end of the window")
                    src = posn - offset
                    if src >= 0 and offset >= match:
                        window[posn:posn + match] = window[src:src + match]
                    else:
                        for k in range(match):  # (overlapping, or from the window's end)
                            window[posn + k] = window[(src + k) % wsize]
                    posn += match
                    run -= match
                if run < 0:
                    if -run > remaining:
                        raise CabError("an LZX match past the end of its block")
                    remaining += run
            if posn - frame_posn != frame_size:
                raise CabError("an LZX frame of the wrong size")
            if bits.left > 0:  # each frame ends on a 16-bit boundary
                bits.ensure(16)
            if bits.left & 15:
                bits.drop(bits.left & 15)
            chunk = window[frame_posn:frame_posn + frame_size]
            if intel_started and intel_filesize and frame < 32768 and frame_size > 10:
                chunk = e8_translate(chunk, intel_curpos, intel_filesize)
            if intel_filesize:
                intel_curpos += frame_size
            out += chunk
            frame_posn += frame_size
            frame += 1
            if posn == wsize:
                posn = 0
            if frame_posn == wsize:
                frame_posn = 0
        return bytes(out[:upto])


def e8_translate(chunk, curpos, filesize):
    """The x86 CALL translation the compressor made, undone: E8's absolute targets made relative again."""
    data = bytearray(chunk)
    i, end = 0, len(data) - 10
    while True:
        j = data.find(0xE8, i, end)
        if j < 0:
            return data
        curpos += j - i
        absolute = struct.unpack_from("<i", data, j + 1)[0]
        if -curpos <= absolute < filesize:
            rel = absolute - curpos if absolute >= 0 else absolute + filesize
            struct.pack_into("<I", data, j + 1, rel & 0xFFFFFFFF)
        i = j + 5
        curpos += 5


# --- the files ------------------------------------------------------------------------------------------------

def members(archive):
    """[(cabinet, name, size, offset, folder)] of every file in ARCHIVE's cabinets."""
    with open(archive, "rb") as f:
        data = f.read()
    return [(cab, name, size, at, folder) for cab in cabinets(data) for name, size, at, folder in cab.files]


def extract(archive, dest, names):
    """The files of ARCHIVE whose base names are NAMES (case-insensitive) into DEST, as tar extracts them (the
    cabinet's folders under DEST): {lower name: extracted path} of those found."""
    want = {n.lower() for n in names}
    picked = [m for m in members(archive) if os.path.basename(m[1]).lower() in want]
    out = {}
    done = {}
    for cab, name, size, at, folder in picked:
        key = (id(cab), folder)
        end = max(m[3] + m[2] for m in picked if m[0] is cab and m[4] == folder)
        if key not in done:
            done[key] = cab.folder_data(folder, end)
        blob = done[key][at:at + size]
        if len(blob) != size:
            raise CabError("%s is cut short in %s" % (name, archive))
        path = os.path.join(dest, *[p for p in name.split("/") if p not in ("", ".", "..")])
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(blob)
        out.setdefault(os.path.basename(name).lower(), path)
    return out


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) >= 2 and argv[0] == "list":
        for _, name, size, _, folder in members(argv[1]):
            print("%10d  %s" % (size, name))
        return 0
    if len(argv) >= 4 and argv[0] == "extract":
        for name, path in sorted(extract(argv[1], argv[2], argv[3:]).items()):
            print(path)
        return 0
    print(__doc__.split("\n\n")[1], file=sys.stderr)
    return 64


if __name__ == "__main__":
    sys.exit(main())
