#!/usr/bin/env python3
"""The translator's decoder (xlat/decode.py) against Capstone's own instructions, with no game image: random bytes, and
every opcode with ModRM bytes of every kind, in both modes. For each, all that the translator can ask of an instruction has to
be the same: address, size, mnemonic, operands as text and as values, bytes, prefix, groups, and the registers it reads
and writes. Then runs of instructions, decoded at once, against one at a time; and a sweep over data and code.

Usage (from tools/ws7/recomp): python3 -m test.decodecases [--count N]
"""
import argparse
import os
import random
import sys

RECOMP = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, RECOMP)
import capstone  # noqa: E402
from capstone import x86  # noqa: E402

from xlat import decode  # noqa: E402


def values(i):
    """All of an instruction, Capstone's or decode.py's, as plain values."""
    ops = []
    for o in i.operands:
        v = {x86.X86_OP_REG: lambda: (o.reg, i.reg_name(o.reg)), x86.X86_OP_IMM: lambda: o.imm,
             x86.X86_OP_MEM: lambda: tuple(getattr(o.mem, f) for f in decode.Mem.__slots__)}[o.type]()
        # (Capstone 5.0.7 never sets the size of bndmk's memory: what was in its place before)
        ops.append((o.type, None if i.mnemonic == "bndmk" else o.size, v))
    read, written = i.regs_access()
    return (i.address, i.size, i.mnemonic, i.op_str, bytes(i.bytes), i.prefix[0], list(i.groups), ops, list(read),
            list(written))


def places(i):
    """Where its displacement and its immediate are in its bytes, and their sizes."""
    # (Capstone 5.0.7 never sets the immediate's size of the 32-bit far jump and call, ea and 9a, either)
    far = i.mnemonic in ("ljmp", "lcall") and i.operands[0].type == x86.X86_OP_IMM
    return i.disp_offset, i.disp_size, i.imm_offset, None if far else i.imm_size


def encodings(count):
    rnd = random.Random(1)
    for _ in range(count):
        yield bytes(rnd.getrandbits(8) for _ in range(16))
    tail = bytes(range(0x11, 0x1e))
    for escape in (b"", b"\x0f", b"\x0f\x38", b"\x0f\x3a", b"\x66\x0f", b"\xf2\x0f", b"\xf3\x0f", b"\x66", b"\xf0"):
        for opcode in range(256):
            for modrm in range(0, 256, 5 if len(escape) < 2 else 17):
                yield (escape + bytes((opcode, modrm)) + tail)[:16]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--count", type=int, default=30000, help="random encodings a mode")
    args = ap.parse_args()
    bad, seen, swept = [], 0, 0
    for mode, base in ((capstone.CS_MODE_32, 0x401000), (capstone.CS_MODE_64, 0x100001000)):
        theirs, ours = capstone.Cs(capstone.CS_ARCH_X86, mode), decode.Decoder(mode)
        theirs.detail = True
        if not ours.plain:
            print("decodecases: this Capstone's structures are others: the translator uses its own instructions")
            return 1
        for code in encodings(args.count):
            want, got = ([values(i) for i in d.disasm(code, base, 1)] for d in (theirs, ours))
            seen += len(want)
            if want != got:
                bad.append("%d bit, %s: %s, not %s" % (32 if mode == capstone.CS_MODE_32 else 64, code.hex(), got, want))
            run = [values(i) for i in ours.insns(code, base, 8)]
            if run != [values(i) for i in theirs.disasm(code, base, 8)] or run[:1] != got:
                bad.append("a run of %s" % code.hex())
        # a sweep over bytes that are no code too: what it gives of the instructions with a marked byte, and where it ends
        rnd = random.Random(2)
        for size in [1, 4, 5] + [4000] * (args.count // 1000):
            code = bytes(rnd.getrandbits(8) for _ in range(size))
            marked = bytes(rnd.random() < 0.05 for _ in range(size))
            theirs.skipdata = True
            every = list(theirs.disasm(code, base))
            theirs.skipdata = False
            want = [values(i) + places(i) for i in every
                    if i.id and i.size > 4 and any(marked[i.address - base:i.address - base + i.size - 3])]
            got, end = ours.sweep(code, base, marked)
            got = [values(i) + places(i) for i in got]
            swept += len(got)
            if got != want or end != base + size:
                bad.append("a sweep of %d bytes: %d instructions, not %d" % (size, len(got), len(want)))
    print("decodecases: %d instructions, %d of a sweep, %d differences%s" % (seen, swept, len(bad), "".join("\n   " + b for b in bad[:20])))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
