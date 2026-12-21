#!/usr/bin/env python3
"""macho.py's own reader of the dyld information (Dyld), with no objdump or nm, on a made-up x86-64 Mach-O (no game
bytes): every rebase and bind opcode, the three bind tables, the function starts and the defined symbols, the text
it prints as llvm-objdump and llvm-nm do, and what macho.Image and thunks/imports.py make of it.

When LLVM's objdump and nm are on PATH (llvm-objdump, or an objdump that takes --macho; llvm-nm, or an nm that reads
a Mach-O, as Xcode's do), the made-up file's tables are compared with theirs line for line. With the decrypted image
at $RC_IMAGE, so are the image's, and its tables are counted and checked against linux/import_census.py's own bind
decoder; otherwise those tests skip.

    python3 tools/ws7/vtables/test_macho.py
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "ws7", "recomp"))
sys.path.insert(0, os.path.join(ROOT, "linux"))
import macho  # noqa: E402
from thunks import imports  # noqa: E402

TEXT, DATA, LINKEDIT = 0x100000000, 0x100001000, 0x100002000
CODE = TEXT + 0x800                           # __text
GOT, LAZY, DATA_S, CONST = DATA, DATA + 0x40, DATA + 0x60, DATA + 0x160
SECTS = [("__TEXT", "__text", CODE, 0x100, 0), ("__DATA", "__got", GOT, 0x40, 6),
         ("__DATA", "__la_symbol_ptr", LAZY, 0x20, 7), ("__DATA", "__data", DATA_S, 0x100, 0),
         ("__DATA", "__const", CONST, 0x80, 0)]
DYLIBS = [(0xc, "/usr/lib/libSystem.B.dylib"),
          (0xc, "/System/Library/Frameworks/OpenGL.framework/Versions/A/OpenGL"),
          (0xc, "/usr/lib/libobjc.A.dylib"),
          (0x18 | macho.LC_REQ_DYLD, "/usr/lib/libstdc++.6.dylib")]
# (n_type, section, value, name): every kind nm -U lists, and two it leaves out (a debug symbol, an undefined one)
SYMBOLS = [(0x0f, 1, CODE, "_main"), (0x0e, 1, CODE + 0x10, "_helper"), (0x0e, 1, CODE, "_alias"),
           (0x0f, 4, DATA_S, "_gData"), (0x0e, 4, DATA_S + 8, "_lData"), (0x0f, 5, CONST, "__ZTV4Game"),
           (0x64, 0, 0, "game.cpp"), (0x01, 0, 0, "_malloc")]
FUNCTION_STARTS = [CODE, CODE + 0x10, CODE + 0x80]


def uleb(n):
    out = b""
    while True:
        b, n = n & 0x7f, n >> 7
        out += bytes([b | (0x80 if n else 0)])
        if not n:
            return out


def sleb(n):
    out = b""
    while True:
        b, n = n & 0x7f, n >> 7
        done = (n == 0 and not b & 0x40) or (n == -1 and b & 0x40)
        out += bytes([b | (0 if done else 0x80)])
        if done:
            return out


def sym(name, flags=0):
    return bytes([0x40 | flags]) + name.encode() + b"\0"


# Rebases: each opcode, from __data's start (segment 2 is __DATA, after __PAGEZERO and __TEXT).
REBASE = (b"\x11" + b"\x22" + uleb(0x60)          # SET_TYPE_IMM pointer, SET_SEGMENT_AND_OFFSET_ULEB
          + b"\x52"                               # DO_REBASE_IMM_TIMES 2: +0x60, +0x68
          + b"\x41"                               # ADD_ADDR_IMM_SCALED 1: skip +0x70
          + b"\x60" + uleb(2)                     # DO_REBASE_ULEB_TIMES 2: +0x78, +0x80
          + b"\x70" + uleb(8)                     # DO_REBASE_ADD_ADDR_ULEB: +0x88, skip +0x90
          + b"\x80" + uleb(3) + uleb(8)           # DO_REBASE_ULEB_TIMES_SKIPPING_ULEB: +0x98, +0xa8, +0xb8
          + b"\x30" + uleb(0x98)                  # ADD_ADDR_ULEB, to __const
          + b"\x51"                               # DO_REBASE_IMM_TIMES 1: +0x160
          + b"\x00\x00\x00")                      # DONE, and the padding after it
REBASES = [DATA + o for o in (0x60, 0x68, 0x78, 0x80, 0x88, 0x98, 0xa8, 0xb8, 0x160)]

BIND = (b"\x11" + sym("_malloc") + b"\x51" + b"\x72" + uleb(0) + b"\x90"     # libSystem, DO_BIND: got+0
        + b"\x13" + sym("_objc_retain", 1) + b"\xa0" + uleb(8)                # libobjc, weak import: got+8, skip
        + b"\x60" + sleb(16) + sym("_vtable") + b"\xb1"                       # addend 16, IMM_SCALED: got+0x18
        + b"\x60" + sleb(-8) + b"\x3e" + sym("_flat") + b"\xc0" + uleb(2) + uleb(0)  # flat: got+0x28, +0x30
        + b"\x60" + sleb(0) + b"\x20" + uleb(2) + sym("_glClear") + b"\x72" + uleb(0x38) + b"\x90"  # OpenGL
        + b"\x14" + sym("__Znwm") + b"\x72" + uleb(0x58) + b"\x90"            # libstdc++, into a lazy pointer
        + b"\x00\x00")
BINDS = [(GOT, 0, 1, "_malloc", 0), (GOT + 8, 1, 3, "_objc_retain", 0), (GOT + 0x18, 0, 3, "_vtable", 16),
         (GOT + 0x28, 0, -2, "_flat", -8), (GOT + 0x30, 0, -2, "_flat", -8), (GOT + 0x38, 0, 2, "_glClear", 0),
         (LAZY + 0x18, 0, 4, "__Znwm", 0)]   # (address, flags, ordinal, symbol, addend)

WEAK = (sym("__Znwm") + b"\x51" + b"\x72" + uleb(0x58) + b"\x90"
        + sym("__ZdlPv", 8)                                                    # a strong definition: no place
        + sym("__ZTV4Game") + b"\x72" + uleb(0x168) + b"\x90" + b"\x00")
LAZY_BIND = b"".join(b"\x72" + uleb(LAZY - DATA + 8 * k) + ordinal + sym(name) + b"\x90\x00"
                     for k, (ordinal, name) in enumerate(((b"\x11", "_free"), (b"\x12", "_glFlush"),
                                                          (b"\x13", "_objc_msgSend"))))


def align(b, n=8):
    return b + b"\0" * (-len(b) % n)


def make_image(path):
    """A thin x86-64 executable: __PAGEZERO, __TEXT, __DATA and __LINKEDIT, LC_DYLD_INFO_ONLY with the four streams,
    LC_FUNCTION_STARTS, LC_SYMTAB and four libraries."""
    fstarts, prev = b"", TEXT
    for a in FUNCTION_STARTS:
        fstarts, prev = fstarts + uleb(a - prev), a
    strtab, nlist = b"\0", b""
    for typ, sect, value, name in SYMBOLS:
        nlist += struct.pack("<IBBHQ", len(strtab), typ, sect, 0, value)
        strtab += name.encode() + b"\0"
    linkedit, offs = b"", []
    for part in (REBASE, BIND, WEAK, LAZY_BIND, fstarts + b"\0", nlist, strtab):
        offs.append(0x2000 + len(linkedit))
        linkedit += align(part)

    def segment(name, addr, vmsize, fileoff, filesize, sects):
        cmd = struct.pack("<II16sQQQQiiII", 0x19, 72 + 80 * len(sects), name.encode(), addr, vmsize, fileoff,
                          filesize, 7, 3 if sects else 1, len(sects), 0)
        for seg, sect, a, size, flags in sects:
            cmd += struct.pack("<16s16sQQIIIIIIII", sect.encode(), seg.encode(), a, size, a - TEXT, 3, 0, 0, flags,
                               0, 0, 0)
        return cmd

    cmds = [segment("__PAGEZERO", 0, TEXT, 0, 0, []),
            segment("__TEXT", TEXT, 0x1000, 0, 0x1000, SECTS[:1]),
            segment("__DATA", DATA, 0x1000, 0x1000, 0x1000, SECTS[1:]),
            segment("__LINKEDIT", LINKEDIT, 0x1000, 0x2000, len(linkedit), []),
            struct.pack("<II10I", macho.LC_DYLD_INFO_ONLY, 48, offs[0], len(REBASE), offs[1], len(BIND), offs[2],
                        len(WEAK), offs[3], len(LAZY_BIND), 0, 0),
            struct.pack("<IIII", macho.LC_FUNCTION_STARTS, 16, offs[4], len(fstarts) + 1),
            struct.pack("<II4I", macho.LC_SYMTAB, 24, offs[5], len(SYMBOLS), offs[6], len(strtab))]
    for cmd, name in DYLIBS:
        body = align(name.encode() + b"\0", 8)
        cmds.append(struct.pack("<IIIIII", cmd, 24 + len(body), 24, 2, 0x10000, 0x10000) + body)
    head = struct.pack("<8I", 0xfeedfacf, 0x01000007, 3, 2, len(cmds), sum(map(len, cmds)), 0, 0)
    data = bytearray(head + b"".join(cmds))
    assert len(data) <= 0x800, len(data)
    data += b"\0" * (0x800 - len(data))
    data += b"\x55\x48\x89\xe5\x5d\xc3" + b"\x90" * (0x100 - 6)     # __text
    data += b"\0" * (0x2000 - len(data)) + linkedit
    with open(path, "wb") as f:
        f.write(data)


def tool(names, args, path):
    """The first of `names` on PATH that reads a Mach-O: llvm-objdump, or Xcode's objdump; not GNU's."""
    for name in names:
        exe = shutil.which(name)
        if exe and subprocess.run([exe, *args, path], capture_output=True).returncode == 0:
            return exe
    return None


def run(exe, *args):
    return subprocess.run([exe, *args], capture_output=True, text=True, check=True).stdout


FLAGS = ("--rebase", "--bind", "--weak-bind", "--lazy-bind", "--function-starts")


class MadeUp(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp()
        cls.path = os.path.join(cls.dir, "made_up")
        make_image(cls.path)
        with open(cls.path, "rb") as f:
            cls.dyld = macho.Dyld(f.read(), cls.path)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir)

    def test_rebases(self):
        self.assertEqual(list(self.dyld.rebases()), [(2, a, 1) for a in REBASES])

    def test_binds(self):
        self.assertEqual([(a, f, o, s, add) for _, a, _, add, o, s, f in self.dyld.binds("bind")], BINDS)
        self.assertEqual([(a, s, f) for _, a, _, _, _, s, f in self.dyld.binds("weak")],
                         [(LAZY + 0x18, "__Znwm", 0), (None, "__ZdlPv", 8), (CONST + 8, "__ZTV4Game", 0)])
        self.assertEqual([(a, o, s) for _, a, _, _, o, s, _ in self.dyld.binds("lazy")],
                         [(LAZY, 1, "_free"), (LAZY + 8, 2, "_glFlush"), (LAZY + 16, 3, "_objc_msgSend")])

    def test_function_starts_and_symbols(self):
        self.assertEqual(list(self.dyld.function_starts()), FUNCTION_STARTS)
        self.assertEqual(self.dyld.symbols(), [
            (CONST, "S", "__ZTV4Game"), (CODE, "t", "_alias"), (DATA_S, "D", "_gData"), (CODE + 0x10, "t", "_helper"),
            (DATA_S + 8, "d", "_lData"), (CODE, "T", "_main")])

    def test_objdump_text(self):
        """The lines llvm-objdump prints, column for column."""
        p = self.path + ":"
        self.assertEqual(self.dyld.objdump("--macho", "--rebase").splitlines(), [
            p, "", "Rebase table:", "segment  section            address     type"] + [
            "__DATA   %-18s 0x%X  pointer" % ("__const" if a >= CONST else "__data", a) for a in REBASES])
        self.assertEqual(self.dyld.objdump("--bind").splitlines(), [
            p, "", "Bind table:", "segment  section            address    type       addend dylib            symbol",
            "__DATA   __got              0x100001000 pointer         0 libSystem        _malloc",
            "__DATA   __got              0x100001008 pointer         0 libobjc          _objc_retain (weak_import)",
            "__DATA   __got              0x100001018 pointer        16 libobjc          _vtable",
            "__DATA   __got              0x100001028 pointer        -8 flat-namespace   _flat",
            "__DATA   __got              0x100001030 pointer        -8 flat-namespace   _flat",
            "__DATA   __got              0x100001038 pointer         0 OpenGL           _glClear",
            "__DATA   __la_symbol_ptr    0x100001058 pointer         0 libstdc++        __Znwm"])
        self.assertEqual(self.dyld.objdump("--weak-bind").splitlines(), [
            p, "", "Weak bind table:", "segment  section            address     type       addend   symbol",
            "__DATA   __la_symbol_ptr    0x100001058 pointer         0   __Znwm",
            "                                        strong              __ZdlPv",
            "__DATA   __const            0x100001168 pointer         0   __ZTV4Game"])
        self.assertEqual(self.dyld.objdump("--lazy-bind").splitlines(), [
            p, "", "Lazy bind table:", "segment  section            address     dylib            symbol",
            "__DATA   __la_symbol_ptr    0x100001040 libSystem        _free",
            "__DATA   __la_symbol_ptr    0x100001048 OpenGL           _glFlush",
            "__DATA   __la_symbol_ptr    0x100001050 libobjc          _objc_msgSend"])
        self.assertEqual(self.dyld.objdump("--function-starts").splitlines(),
                         [p] + ["%016x" % a for a in FUNCTION_STARTS])
        self.assertEqual(self.dyld.nm().splitlines()[0], "0000000100001160 S __ZTV4Game")

    def test_image(self):
        """macho.Image reads the same text with the same parsing as from the tools."""
        img = macho.Image(self.path, tools=False)
        self.assertEqual(img.rebased, set(REBASES))
        self.assertEqual(img.fstarts, FUNCTION_STARTS)
        # (a weak import's line ends in "(weak_import)", which the parsing takes for its name, as from the tools)
        self.assertEqual(img.binds, {GOT: "_malloc", GOT + 8: "(weak_import)", GOT + 0x18: "_vtable",
                                     GOT + 0x28: "_flat", GOT + 0x30: "_flat", GOT + 0x38: "_glClear",
                                     LAZY + 0x18: "__Znwm", CONST + 8: "__ZTV4Game"})
        # the first name by nm's order at an address: _alias before _main
        self.assertEqual(img.syms, {CONST: "__ZTV4Game", CODE: "_alias", DATA_S: "_gData", CODE + 0x10: "_helper",
                                    DATA_S + 8: "_lData"})
        self.assertEqual((img.text_lo, img.text_hi), (CODE, CODE + 0x100))
        self.assertIn("_glFlush", img._objdump("--lazy-bind"))

    @unittest.skipIf(macho.TOOLS, "on the Mac imports.py asks Xcode's objdump")
    def test_import_slots(self):
        info = imports.slot_info(self.path)
        self.assertEqual(info[LAZY], dict(kind="lazy", dylib="libSystem", sym="_free"))
        self.assertEqual(info[LAZY + 0x18], dict(kind="bind", dylib="libstdc++", sym="__Znwm"))
        self.assertEqual(info[CONST + 8], dict(kind="weak", dylib="", sym="__ZTV4Game"))
        self.assertEqual(info[GOT + 0x28], dict(kind="bind", dylib="flat-namespace", sym="_flat"))

    def test_short_names(self):
        for path, name in (("/usr/lib/libSystem.B.dylib", "libSystem"), ("/usr/lib/libstdc++.6.dylib", "libstdc++"),
                           ("/usr/lib/libobjc.A.dylib", "libobjc"), ("@loader_path/libsteam_api.dylib", "libsteam_api"),
                           ("@executable_path/../Frameworks/libBink2Macx64.dylib", "libBink2Macx64"),
                           ("/System/Library/Frameworks/OpenGL.framework/Versions/A/OpenGL", "OpenGL"),
                           ("/Library/Frameworks/Cg.framework/Cg", "Cg"), ("/usr/lib/libz_debug.1.dylib", "libz"),
                           ("/usr/lib/libATS.A_profile.dylib", "libATS"), ("/opt/QT.A.qtx", "QT"),
                           ("/opt/odd.so", "/opt/odd.so")):
            self.assertEqual(macho.short_name(path), name, path)

    def test_what_is_refused(self):
        with open(self.path, "rb") as f:
            data = bytearray(f.read())
        with self.assertRaises(macho.Failure):
            macho.Dyld(b"\xce\xfa\xed\xfe" + bytes(data[4:]))
        d = macho.Dyld(bytes(data), self.path)
        d.info = (d.info[0], 1) + d.info[2:]
        data[d.info[0]] = 0xe0      # no rebase opcode 0xe0
        d.data = bytes(data)
        with self.assertRaises(macho.Failure):
            list(d.rebases())
        with self.assertRaises(macho.Failure):
            d.objdump("--exports-trie")

    def test_against_the_tools(self):
        objdump = tool(("llvm-objdump", "objdump"), ("--macho", "--function-starts"), self.path)
        nm = tool(("llvm-nm", "nm"), ("-U",), self.path)
        if not objdump or not nm:
            self.skipTest("no objdump or nm that reads a Mach-O")
        for flag in FLAGS:
            self.assertEqual(self.dyld.objdump(flag).splitlines(),
                             run(objdump, "--macho", flag, self.path).splitlines(), flag)
        self.assertEqual(self.dyld.nm().splitlines(), run(nm, "-U", self.path).splitlines())


IMAGE = os.environ.get("RC_IMAGE")


@unittest.skipUnless(IMAGE and os.path.isfile(IMAGE), "no decrypted image at $RC_IMAGE")
class TheImage(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(IMAGE, "rb") as f:
            cls.data = f.read()
        cls.dyld = macho.Dyld(cls.data, IMAGE)

    def test_counts(self):
        rebases = [a for _, a, _ in self.dyld.rebases()]
        self.assertEqual((len(rebases), len(set(rebases))), (94954, 94954))
        self.assertEqual(len(list(self.dyld.binds("bind"))), 2376)
        self.assertEqual(len(list(self.dyld.binds("lazy"))), 591)
        weak = list(self.dyld.binds("weak"))
        self.assertEqual((len(weak), sum(1 for w in weak if w[0] is None)), (3372, 0))
        self.assertEqual(len(list(self.dyld.function_starts())), 63364)
        self.assertEqual(len(self.dyld.symbols()), 2472)

    def test_binds_against_the_census(self):
        """linux/import_census.py decodes the bind streams on its own: the same places, libraries, names, addends."""
        import import_census as census
        segs = [s[1] for s in self.dyld.segs]
        for kind, k in (("bind", 2), ("weak", 4), ("lazy", 6)):
            ref = list(census.binds(self.dyld.stream(k), segs, kind == "lazy"))
            self.assertEqual([(a, o, s, add) for _, a, _, add, o, s, _ in self.dyld.binds(kind)], ref, kind)

    def test_against_the_tools(self):
        objdump = tool(("llvm-objdump", "objdump"), ("--macho", "--function-starts"), IMAGE)
        nm = tool(("llvm-nm", "nm"), ("-U",), IMAGE)
        if not objdump or not nm:
            self.skipTest("no objdump or nm that reads a Mach-O")
        for flag in FLAGS:
            self.assertTrue(self.dyld.objdump(flag) == run(objdump, "--macho", flag, IMAGE), flag)
        self.assertTrue(self.dyld.nm() == run(nm, "-U", IMAGE))

    def test_image_from_the_tools(self):
        """macho.Image's tables from the plain `objdump` and `nm` the Mac runs, against its tables from Dyld."""
        if not (tool(("objdump",), ("--macho", "--function-starts"), IMAGE) and tool(("nm",), ("-U",), IMAGE)):
            self.skipTest("no objdump and nm by those names that read a Mach-O")
        a, b = macho.Image(IMAGE, tools=True), macho.Image(IMAGE, tools=False)
        for t in ("rebased", "binds", "fstarts", "syms"):
            self.assertTrue(getattr(a, t) == getattr(b, t), t)
        self.assertTrue(a._objdump("--lazy-bind") == b._objdump("--lazy-bind"))


if __name__ == "__main__":
    unittest.main()
