#!/usr/bin/env python3
"""LzmaDecOpt-x86_64.S from the LZMA SDK's Asm/x86/LzmaDecOpt.asm.

    x86_64.py JWASM          make the file again
    x86_64.py JWASM --check  only compare the one that is there

The SDK has the x86-64 form of its decoder's loop for MASM alone, which neither gcc nor clang takes, so a build would
need an assembler of its own for this one file. This makes the same function in GNU syntax, once: the SDK's file
assembled by JWasm (https://github.com/Baron-von-Riedesel/JWasm, 2.21 made the one here) as the SDK's makefile does it
for Linux, disassembled by objdump, with a label at each place something jumps to and the padding before a loop as
`.p2align`. The result is assembled again by $CC (cc) and has to be the same instructions, each jump to the same one
(the bytes may differ: a shorter jump, the other encoding of a move between registers). The function has no relocation,
no data and no other symbol.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ASM = os.path.join(HERE, "Asm", "x86")
OUT = os.path.join(HERE, "LzmaDecOpt-x86_64.S")
NAME = "LzmaDec_DecodeReal_3"
HEAD = """// The LZMA SDK 26.06's x86-64 decoder loop (Asm/x86/LzmaDecOpt.asm, by Igor Pavlov, public domain) in GNU syntax: made by
// x86_64.py beside this file, not written by hand. The comments and the names are in the SDK's file.
// clang-format off
#if defined(__x86_64__) && defined(__linux__)
        .text
        .p2align 6
        .globl %(name)s
        .hidden %(name)s
        .type %(name)s, @function
%(name)s:
"""
TAIL = """        .size %(name)s, . - %(name)s
#endif
#ifdef __ELF__
        .section .note.GNU-stack, "", @progbits
#endif
"""
JUMP = re.compile(r"(j[a-z]+)\s+([0-9a-f]+) <.*>$")


def run(*argv, **kw):
    return subprocess.run(argv, check=True, stdout=subprocess.PIPE, text=True, **kw).stdout


def instructions(obj):
    """[(address, bytes, text)] of the object's one function."""
    out = []
    for ln in run("objdump", "-d", "-w", obj).split("\n"):
        m = re.match(r"\s*([0-9a-f]+):\t((?:[0-9a-f]{2} )+)\s*(?:\t(.*))?$", ln)
        if m:
            out.append((int(m.group(1), 16), bytes.fromhex(m.group(2)), re.sub(r"\s+", " ", (m.group(3) or "").strip())))
    return out


def is_nop(text):
    return re.match(r"(data16 |cs )*(nop[wl]?|xchg %ax,%ax)\b", text) is not None


def meaning(code):
    """The instructions but the padding, a jump by the number of the one it goes to."""
    code = [(a, t) for a, _, t in code if not is_nop(t)]
    place = {a: k for k, (a, _) in enumerate(code)}
    return [(m.group(1), place.get(int(m.group(2), 16), t)) if m else t for a, t in code for m in [JUMP.match(t)]]


def write(code):
    targets = {int(m.group(2), 16) for _, _, t in code for m in [JUMP.match(t)] if m}
    out, k = [HEAD % {"name": NAME}], 0
    while k < len(code):
        a, b, t = code[k]
        if a in targets:
            out.append(".L%x:\n" % a)
        if is_nop(t):  # padding, up to the next instruction
            n = 0
            while is_nop(code[k][2]):
                n, k = n + len(code[k][1]), k + 1
            to = code[k][0]
            p = min(6, (to & -to).bit_length() - 1)
            assert n < 1 << p, hex(a)
            out.append("        .p2align %d\n" % p)
            continue
        m = JUMP.match(t)
        out.append("        " + ("%s .L%s" % (m.group(1), m.group(2).lstrip("0") or "0") if m else t.split(" #")[0]) + "\n")
        k += 1
    return "".join(out) + TAIL % {"name": NAME}


def main():
    if len(sys.argv) < 2 or len(sys.argv) > 3 or sys.argv[2:] not in ([], ["--check"]):
        sys.exit(__doc__)
    with tempfile.TemporaryDirectory() as tmp:
        run(os.path.abspath(sys.argv[1]), "-elf64", "-DABI_LINUX", "-Fo" + tmp + "/", "LzmaDecOpt.asm", cwd=ASM)
        code = instructions(os.path.join(tmp, "LzmaDecOpt.o"))
        src, obj = OUT, os.path.join(tmp, "x.o")
        if not sys.argv[2:]:
            src = os.path.join(tmp, "x.S")
            with open(src, "w") as f:
                f.write(write(code))
        run(*(os.environ.get("CC", "cc").split() + ["-c", src, "-o", obj]))
        again = instructions(obj)
        theirs, ours = meaning(code), meaning(again)
        if theirs != ours:
            bad = [x for x in zip(theirs, ours) if x[0] != x[1]][:3]
            sys.exit("x86_64.py: the assembler's code is not JWasm's: %s" % bad)
        if src != OUT:
            shutil.copyfile(src, OUT)
    print("%s: %d instructions in %d bytes, JWasm's in %d"
          % (os.path.basename(OUT), len(ours), again[-1][0] + len(again[-1][1]), code[-1][0] + len(code[-1][1])))


if __name__ == "__main__":
    main()
