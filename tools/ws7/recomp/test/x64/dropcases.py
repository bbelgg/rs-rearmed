#!/usr/bin/env python3
"""What the 64-bit generator leaves out (build/gen_image.py --skip's `drop` and `empty`), on a made-up x86-64 Mach-O
made here, with no game image. The 32-bit generator's counterpart is test/x86/dropcases.py.

The image has five functions of a few hand-written bytes and two pointers to two of them. It is translated with one
dropped and one empty, compiled with the runtime's rc_image.c and called (test/x64/droprun.c):

  * what is left runs, and is the same C as when nothing is left out;
  * a start-up function given as empty only returns: what it would have called is not called;
  * a dropped function is not in rc_table. A call of it through a pointer writes a line with its address, and ends the run
    by the program's own exit (rc_end_run), or by rc_fail without one;
  * a call of an address that was never a function fails as before.

Usage (from tools/ws7/recomp): python3 -m test.x64.dropcases --out DIR
Skips (exit 0) without capstone or a C compiler.
"""
import argparse
import os
import re
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RECOMP = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, RECOMP)

BASE, CODE, DATA, LINK = 0x100000000, 0x800, 0x1000, 0x2000
DEAD, START, KEPT, POINTER, STARTS = 0x800, 0x820, 0x840, 0x860, 0x880


def rel(at, to, before):
    """An instruction ending in a 32-bit displacement from AT to TO."""
    return before + struct.pack("<i", to - (at + len(before) + 4))


FUNCTIONS = {
    DEAD: b"\xb8\x09\x00\x00\x00\xc3",                                        # mov eax, 9; ret
    START: b"\x50" + rel(START + 1, KEPT, b"\xe8") + b"\x59\xc3",             # push rax; call KEPT; pop rcx; ret
    KEPT: b"\xb8\x05\x00\x00\x00\xc3",                                        # mov eax, 5; ret
    POINTER: b"\x50" + rel(POINTER + 1, DATA, b"\xff\x15") + b"\x59\xc3",     # push rax; call [the pointer to DEAD]; ...
    # mov eax, 7; push rax; call [the pointer to START]; pop rcx; ret
    STARTS: b"\xb8\x07\x00\x00\x00\x50" + rel(STARTS + 6, DATA + 8, b"\xff\x15") + b"\x59\xc3",
}


def image():
    """The file: __TEXT with the functions, __DATA with the pointers to DEAD and START, and what dyld reads."""
    rebase = b"\x11\x21\x00\x52\x00"                 # pointers; segment 1, offset 0; two of them
    starts, at = b"", 0
    for f in sorted(FUNCTIONS):
        d, at = f - at, f
        while True:
            starts += bytes([(d & 0x7f) | (0x80 if d > 0x7f else 0)])
            d >>= 7
            if not d:
                break
    starts += b"\0"
    link, offs = b"", []
    for blob in (rebase, starts):
        offs.append(LINK + len(link))
        link += blob.ljust(len(blob) + 7 & ~7, b"\0")

    def segment(name, addr, fileoff, size, prot, sects=()):
        cmd = struct.pack("<II16sQQQQIIII", 0x19, 72 + 80 * len(sects), name, addr + BASE, 0x1000, fileoff, size, 7, prot,
                          len(sects), 0)
        for sname, saddr, ssize, flags in sects:
            cmd += struct.pack("<16s16sQQIIIIIIII", sname, name, saddr + BASE, ssize, saddr, 3, 0, 0, flags, 0, 0, 0)
        return cmd
    # (no import: the sections of stubs and their pointers are there, empty)
    cmds = [segment(b"__TEXT", 0, 0, 0x1000, 5, [(b"__text", CODE, 0x100, 0x80000400), (b"__stubs", 0xe00, 0, 0x80000408)]),
            segment(b"__DATA", DATA, DATA, 0x1000, 3, [(b"__data", DATA, 16, 0), (b"__la_symbol_ptr", DATA + 16, 0, 0x7)]),
            segment(b"__LINKEDIT", LINK, LINK, len(link), 1),
            struct.pack("<II4I", 0x2, 24, LINK, 0, LINK, 0),
            struct.pack("<IIII", 0x26, 16, offs[1], len(starts)),
            struct.pack("<II10I", 0x80000022, 48, offs[0], len(rebase), 0, 0, 0, 0, 0, 0, 0, 0)]
    head = struct.pack("<8I", 0xfeedfacf, 0x01000007, 3, 2, len(cmds), len(b"".join(cmds)), 0, 0)
    out = bytearray((head + b"".join(cmds)).ljust(0x1000, b"\0"))
    for a, code in FUNCTIONS.items():
        out[a:a + len(code)] = code
    return bytes(out) + struct.pack("<QQ", BASE + DEAD, BASE + START).ljust(0x1000, b"\0") + link


def build(img, out, skip=None):
    """(the program, the C of each function)"""
    from test.x86 import difftest as D
    cmd = [sys.executable, "-I", os.path.join(RECOMP, "build", "gen_image.py"), img, out, "--jobs", "1", "--only",
           "%x-%x" % (BASE + CODE, BASE + 0x900), "--obj-dir", os.path.join(out, "obj")] + (["--skip", skip] if skip else [])
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if r.returncode:
        raise SystemExit("dropcases64: the generator failed:\n" + r.stdout)
    parts = [os.path.join(out, f) for f in sorted(os.listdir(out)) if f.endswith(".c")]
    cc, flags, libs = D.host_cc()
    exe = os.path.join(out, "droprun")
    extra = [os.path.join(D.COMPAT, "compat.c")] if sys.platform != "darwin" else []
    subprocess.check_call(cc + flags + ["-O1", "-w", "-DRC_ABI_TRUST", "-DRC_MO_TSO", "-fno-strict-aliasing", "-I",
                                        os.path.join(RECOMP, "runtime"), os.path.join(HERE, "droprun.c"),
                                        os.path.join(RECOMP, "runtime", "rc_image.c")] + parts + extra + ["-o", exe] + libs)
    text = "".join(open(p).read() for p in parts)
    return exe, {int(a, 16): c for c, a in re.findall(r"^(void F_([0-9a-f]+)\(rc_ctx \*c\) \{.*?\})$", text, re.M | re.S)}, text


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    try:
        import capstone  # noqa: F401
        from test.x86 import difftest as D
        subprocess.check_output(D.host_cc()[0] + ["--version"], stderr=subprocess.STDOUT)
    except Exception as e:
        print("dropcases64: %s; skipped" % e)
        return 0
    os.makedirs(args.out, exist_ok=True)
    img, skip = os.path.join(args.out, "image"), os.path.join(args.out, "drop.skip")
    with open(img, "wb") as f:
        f.write(image())
    with open(skip, "w") as f:
        f.write("%x drop\n%x empty\n" % (BASE + DEAD, BASE + START))
    bad = []

    def check(what, got, want):
        if got != want:
            bad.append("%s: %s, not %s" % (what, got, want))

    whole, a, _ = build(img, os.path.join(args.out, "whole"))
    lean, b, text = build(img, os.path.join(args.out, "lean"), skip)
    check("the functions translated", (sorted(a), sorted(b)), (sorted(BASE + f for f in FUNCTIONS),
                                                              sorted(BASE + f for f in FUNCTIONS if f != DEAD)))
    check("the C of what is left", [hex(x) for x in b if x != BASE + START and a[x] != b[x]], [])
    check("the table", "{0x%xull, F_%x}" % (BASE + DEAD, BASE + DEAD) in text, False)

    def run(program, f, *how):
        r = subprocess.run([program, img, "%x" % (BASE + f), *how], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        return r.returncode, r.stdout.strip(), [x for x in r.stderr.splitlines() if "0x%x" % (BASE + f if f == 0x8f0 else BASE + DEAD) in x]
    for f, before, after in ((KEPT, 5, 5), (STARTS, 5, 7), (POINTER, 9, None)):
        check("whole, %#x" % f, run(whole, f)[:2], (0, str(before)))
        if after is not None:
            check("lean, %#x" % f, run(lean, f)[:2], (0, str(after)))
    code, out, said = run(lean, POINTER, "exit")
    check("a call of the dropped one", (code, out, len(said), bool(said) and "drops.map" in said[0]), (7, "", 1, True))
    code, out, said = run(lean, POINTER)
    check("the same without the program's exit", (code < 0, len(said)), (True, 2))      # rc_fail's line too
    code, out, said = run(lean, 0x8f0, "exit")
    check("a call of no function", (code < 0, len(said), bool(said) and "untranslated" in said[0]), (True, 1, True))
    print("dropcases64: %d functions whole, %d with one left out and one empty%s"
          % (len(a), len(b), "".join("\n   " + x for x in bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
