#!/usr/bin/env python3
"""gen_library.py and the runtime's side of it (rc_image.c), on a made-up library beside a made-up image: no game.

  python3 tools/ws7/recomp/library/test_library.py

The library is a few hand-written functions in a Mach-O of the test's own: one exported and called through a pointer
of the library's, an import, `pmaddubsw` and `emms`, a switch on a masked value whose table is shorter than the mask
says, and a callback. The translation's cases need capstone, and skip without it. On Linux with a C compiler ($CC, else
cc) the translation is compiled with rc_image.c and run (library_run.c): the library loaded beside the image, at the
image's own address and at another, and left alone where its file is missing or is not the one it was translated from.
With a cross compiler for arm64 as $CC, qemu-aarch64 runs it ($QEMU_LD_PREFIX its libraries' folder).
"""
import importlib.util
import json
import os
import platform
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
RECOMP = os.path.dirname(HERE)
ROOT = os.path.normpath(os.path.join(RECOMP, "..", "..", ".."))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "linux"))
import gen_library as G  # noqa: E402
import macho  # noqa: E402
import test_first_run as made_up  # noqa: E402

BASE = 0x100100000  # where it goes beside the made-up image, which ends at 0x100003000
CODE, STUBS, TABLE, DATA, LINK = 0x800, 0xe00, 0xe40, 0x1000, 0x2000
OPEN, HELPER, FRAME, WAIT, SETIO = 0x800, 0x820, 0x840, 0x880, 0x900


def rel(at, to, before=b"", after=b""):
    """An instruction ending in a 32-bit displacement (AFTER follows it) from AT to TO."""
    return before + struct.pack("<i", to - (at + len(before) + 4 + len(after))) + after


def wait_code(table):
    """switch (edi & 3) { case 0: 10; case 1: 11; case 2: 12; case 3: 99 }, 3 ruled out by a `test`: the table has
    three entries, and what follows it is no address of the function's."""
    c = b"\x89\xf8" + b"\x83\xe0\x03"                          # mov eax, edi; and eax, 3
    c += b"\x8d\x48\xfd" + b"\x85\xc9"                         # lea ecx, [rax - 3]; test ecx, ecx
    c += b"\x74\x22"                                           # je the default
    c += rel(WAIT + len(c), table, b"\x48\x8d\x15")            # lea rdx, [rip + the table]
    c += b"\x48\x63\x04\x82" + b"\x48\x01\xd0" + b"\xff\xe0"   # movsxd rax, [rdx + rax*4]; add rax, rdx; jmp rax
    cases = []
    for v in (10, 11, 12, 99):
        cases.append(WAIT + len(c))
        c += b"\xb8" + struct.pack("<I", v) + b"\xc3"          # mov eax, v; ret
    assert cases[3] == WAIT + 12 + 0x22 and len(c) <= SETIO - WAIT, (cases, len(c))
    return c, cases[:3]


def library(base=0, file_type=6, sections=(), table_end=0x7fffffff):
    """The library's file: __TEXT (its code, a stub, the switch's table), __DATA (the lazy pointer of _getpid, a
    pointer to HELPER, which is not exported) and what dyld reads."""
    wait, cases = wait_code(TABLE)
    text = {
        OPEN: b"\x55\x48\x89\xe5" + rel(OPEN + 4, DATA + 0x10, b"\xff\x15") + b"\x5d\xc3",  # call [the pointer]
        HELPER: b"\x50" + rel(HELPER + 1, STUBS, b"\xe8") + b"\x59\xc3",             # push rax; call the stub; pop rcx
        # movdqu xmm0, [rdi]; movdqu xmm1, [rsi]; pmaddubsw xmm0, xmm1; movdqu [rdx], xmm0; emms; ret
        FRAME: b"\xf3\x0f\x6f\x07\xf3\x0f\x6f\x0e\x66\x0f\x38\x04\xc1\xf3\x0f\x7f\x02\x0f\x77\xc3",
        WAIT: wait,
        SETIO: b"\x50\x48\x89\xf8\x48\x89\xf7\xff\xd0\x59\xc3",  # push rax; mov rax, rdi; mov rdi, rsi; call rax; pop rcx
        STUBS: rel(STUBS, DATA, b"\xff\x25"),
        TABLE: b"".join(struct.pack("<i", a - TABLE) for a in cases) + struct.pack("<i", table_end)}
    rebase = b"\x11\x21\x10\x51\x00"
    lazy = b"\x71\x00\x11\x40_getpid\0\x90\x00"
    names = [("_BinkOpen", OPEN, 0xf), ("_helper", HELPER, 0xe), ("_BinkDoFrame", FRAME, 0xf), ("_BinkWait", WAIT, 0xf),
             ("_BinkSetIO", SETIO, 0xf)]
    strtab, nlist = b"\0", b""
    for n, at, kind in names:
        nlist += struct.pack("<IBBHQ", len(strtab), kind, 1, 0, at)
        strtab += n.encode() + b"\0"
    at, starts = 0, b""
    for f in sorted((OPEN, HELPER, FRAME, WAIT, SETIO)):
        d, at = f - at, f
        while True:
            starts += bytes([(d & 0x7f) | (0x80 if d > 0x7f else 0)])
            d >>= 7
            if not d:
                break
    starts += b"\0"
    link, offs = b"", []
    for blob in (rebase, lazy, nlist, strtab, starts):
        offs.append(LINK + len(link))
        link += blob

    def segment(name, addr, fileoff, size, prot, sects=()):
        cmd = struct.pack("<II16sQQQQIIII", 0x19, 72 + 80 * len(sects), name, addr + base, 0x1000, fileoff, size, 7, prot,
                          len(sects), 0)
        for sname, saddr, ssize, flags in sects:
            cmd += struct.pack("<16s16sQQIIIIIIII", sname, name, saddr + base, ssize, saddr, 3, 0, 0, flags, 0, 0, 0)
        return cmd

    lib = b"/usr/lib/libSystem.B.dylib\0".ljust(32, b"\0")
    cmds = [segment(b"__TEXT", 0, 0, 0x1000, 5, [(b"__text", CODE, STUBS - CODE, 0x80000400),
                                                 (b"__stubs", STUBS, 6, 0x80000408), (b"__const", TABLE, 16, 0)]),
            segment(b"__DATA", DATA, DATA, 0x1000, 3, [(b"__la_symbol_ptr", DATA, 8, 0x7), (b"__data", DATA + 0x10, 8, 0),
                                                       *sections]),
            segment(b"__LINKEDIT", LINK, LINK, len(link), 1),
            struct.pack("<IIIIII", 0xc, 24 + len(lib), 24, 0, 0, 0) + lib,
            struct.pack("<II4I", 0x2, 24, offs[2], len(names), offs[3], len(strtab)),
            struct.pack("<IIII", 0x26, 16, offs[4], len(starts)),
            struct.pack("<II10I", 0x80000022, 48, offs[0], len(rebase), 0, 0, 0, 0, offs[1], len(lazy), 0, 0)]
    head = struct.pack("<8I", 0xfeedfacf, 0x01000007, 3, file_type, len(cmds), len(b"".join(cmds)), 0, 0)
    out = bytearray((head + b"".join(cmds)).ljust(0x1000, b"\0"))
    assert len(out) == 0x1000
    for a, code in text.items():
        out[a:a + len(code)] = code
    return bytes(out) + struct.pack("<QQQ", 0, 0, HELPER).ljust(0x1000, b"\0") + link


@unittest.skipUnless(importlib.util.find_spec("capstone"), "no capstone")
class Case(unittest.TestCase):
    def setUp(self):
        self.top = tempfile.mkdtemp(prefix="library-test-")
        self.addCleanup(shutil.rmtree, self.top, True)
        self.image = os.path.join(self.top, "image")
        with open(self.image, "wb") as f:
            f.write(made_up.image(2, "_BinkOpen", "@loader_path/libBink2Macx64.dylib"))
        self.out = os.path.join(self.top, "gen")

    def generate(self, data, *more, any_file=True):
        """gen_library.py run on DATA, as the build runs it but for --any-file: its exit status and what it said."""
        more += ("--any-file",) if any_file else ()
        self.library = os.path.join(self.top, "libBink2Macx64.dylib")
        with open(self.library, "wb") as f:
            f.write(data)
        r = subprocess.run([sys.executable, os.path.join(HERE, "gen_library.py"), self.library, self.out, "--image",
                            self.image, "--cflags=-w -DRC_ABI_TRUST", *more], stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, text=True, env=dict(os.environ, PYTHONDONTWRITEBYTECODE="1"))
        return r.returncode, r.stdout

    def read(self, name):
        with open(os.path.join(self.out, name)) as f:
            return f.read()


class Translation(Case):
    def test_whole_and_beside_the_image(self):
        code, said = self.generate(library())
        self.assertEqual(code, 0, said)
        self.assertIn("generated 5 functions", said)
        self.assertIn("at 0x%x, 4 exported" % BASE, said)
        table = self.read("table.c")
        for f in (OPEN, HELPER, FRAME, WAIT, SETIO):
            self.assertIn("{0x%xull, F_%x}," % (BASE + f, BASE + f), table)
        self.assertIn('{"_BinkWait", 0x%xull},' % (BASE + WAIT), table)
        self.assertNotIn("_helper", table)
        self.assertIn(".base = 0x%xull, .size = 0x10000ull, .file_size = %d, .file_hash = 0x%xull" % (
            BASE, len(library()), G.fnv1a(library())), table)
        parts = "".join(self.read(f) for f in os.listdir(self.out) if f.startswith("part_"))
        self.assertIn("rc_pmaddubsw(", parts)
        self.assertEqual(len(re.findall(r"case 0x[0-9a-f]+ull: goto", parts)), 3)  # (the mask's three, not its fourth)
        ninja = self.read("build.ninja")
        self.assertIn("/obj/libbink_rc.a: ar ", ninja)
        self.assertNotIn("libgame_rc.a", ninja)
        self.assertIn("-DRC_MO_TSO", ninja)

    def test_the_moved_file_is_the_library_linked_there(self):
        self.assertEqual(self.generate(library())[0], 0)
        with open(os.path.join(self.out, "library.macho"), "rb") as f:
            got = f.read()
        path = os.path.join(self.top, "there")
        with open(path, "wb") as f:
            f.write(library(BASE))
        # (its pointer and its symbols too, which library() leaves at 0)
        want = bytearray(library(BASE))
        struct.pack_into("<Q", want, DATA + 0x10, BASE + HELPER)
        symoff = macho.Dyld(got).symtab[0]
        for i in range(5):
            v, = struct.unpack_from("<Q", want, symoff + 16 * i + 8)
            struct.pack_into("<Q", want, symoff + 16 * i + 8, v + BASE)
        self.assertEqual(got, bytes(want))

    def test_what_nothing_would_set_up_is_refused(self):
        for data, why in ((library(sections=[(b"__mod_init_func", DATA + 0x18, 8, 0x9)]), "it has initializers"),
                          (library(sections=[(b"__thread_vars", DATA + 0x18, 8, 0x13)]), "it has thread variables"),
                          (library(sections=[(b"__objc_classlist", DATA + 0x18, 8, 0)]), "it has Objective-C classes"),
                          (library(file_type=2), "not a library"), (library(base=0x10000), "linked at 0x10000"),
                          (b"\xcf\xfa\xed\xfe" + bytes(60), "refused")):
            code, said = self.generate(data)
            self.assertEqual(code, G.EXIT_REFUSED, said)
            self.assertIn(why, said)
            self.assertFalse(os.path.exists(os.path.join(self.out, "build.ninja")))

    def test_a_file_that_is_not_the_games_is_refused(self):
        """Without --any-file: whole, cut short in its names' text, empty. A build goes on without it."""
        for data in (library(), library()[:-40], b""):
            code, said = self.generate(data, any_file=False)
            self.assertEqual(code, G.EXIT_REFUSED, said)
            self.assertIn("refused: not the game's library as Steam has it (%d bytes, SHA-256 " % len(data), said)
            self.assertNotIn("Traceback", said)
            self.assertFalse(os.path.exists(os.path.join(self.out, "build.ninja")))
        G.known_file(b"", "win-x86")  # (a target that names none: any)

    def test_code_it_cannot_translate_is_refused_with_its_place(self):
        data = bytearray(library())
        data[FRAME:FRAME + 3] = b"\x0f\x6f\x07"  # movq mm0, [rdi]: an MMX register
        code, said = self.generate(bytes(data))
        self.assertEqual(code, G.EXIT_REFUSED, said)
        self.assertIn("1 of its 5 functions can't be translated", said)
        self.assertIn("0x%x: " % FRAME, said)

    def test_a_switch_whose_table_is_not_found_is_refused(self):
        """Two entries too many, not one: which are the table's can't be told, and the jump would leave the code."""
        data = bytearray(library())
        struct.pack_into("<i", data, TABLE + 8, 0x7fffffff)
        code, said = self.generate(bytes(data))
        self.assertEqual(code, G.EXIT_REFUSED, said)
        self.assertIn("a switch whose table was not found", said)


class Run(Case):
    """The translation compiled with rc_image.c, and run beside the image."""

    def setUp(self):
        super().setUp()
        if not sys.platform.startswith("linux"):
            self.skipTest("the runtime loads a library on Linux alone")
        self.cc = shlex.split(os.environ.get("CC") or "cc")
        if not shutil.which(self.cc[0]):
            self.skipTest("no C compiler")
        machine = subprocess.run(self.cc + ["-dumpmachine"], capture_output=True, text=True).stdout.split("-")[0]
        self.runner = []  # (another CPU's code: qemu-user by name, or by the system's own registration of it)
        if machine != platform.machine():
            self.runner = [q for q in map(shutil.which, ("qemu-" + machine, "qemu-%s-static" % machine)) if q][:1]
        code, said = self.generate(library())
        self.assertEqual(code, 0, said)
        self.exe = os.path.join(self.top, "library_run")
        slot = "%x" % (BASE + DATA)
        inc = [os.path.join(ROOT, "linux", "compat"), os.path.join(RECOMP, "runtime"), HERE, self.out]
        parts = [os.path.join(self.out, f) for f in sorted(os.listdir(self.out)) if f.endswith(".c")]
        cmd = self.cc + ["-std=gnu11", "-O1", "-g", "-w", "-fsigned-char", "-fPIE", "-pie", "-fno-strict-aliasing",
                         "-D_GNU_SOURCE", "-DRC_ABI_TRUST", "-DRC_MO_TSO", "-DLIBRARY_THUNK=I_" + slot,
                         "-DLIBRARY_SLOT=0x%sull" % slot] + ["-I" + d for d in inc] + \
            [os.path.join(HERE, "library_run.c"), os.path.join(RECOMP, "runtime", "rc_image.c")] + parts + \
            ["-o", self.exe, "-ldl", "-lm", "-pthread"]
        r = subprocess.run(cmd, capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr[-3000:])

    def run_it(self, *args):
        try:
            r = subprocess.run(self.runner + [self.exe, self.image, *args], capture_output=True, text=True)
        except OSError as e:
            self.skipTest("nothing here runs the compiler's code: %s" % e)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        return r.stdout.strip(), r.stderr

    ALL = "slot pid rsp 1 open 1 maddubs 0 switch 10 11 12 99 10 callback 1005 2005"

    def test_loaded_beside_the_image(self):
        self.assertEqual(self.run_it(self.library)[0], "state 3 slide 0 in 1 asked 1 2 " + self.ALL)

    def test_with_the_images_own_address_taken_both_move(self):
        out, err = self.run_it(self.library, "taken")
        self.assertEqual(out, "state 3 slide 1 in 1 asked 1 2 " + self.ALL)
        self.assertIn("the image's own address, 0x100000000, is taken", err)

    def test_no_file_or_another_one_is_a_program_without_videos(self):
        self.assertEqual(self.run_it(self.library + ".none")[0],
                         "state 1 slide 0 in 1 asked 0 2 slot none rsp 1 symbol 0")
        other = bytearray(library())
        other[-1] ^= 1
        for data in (bytes(other), library() + b"\0", b""):
            with open(self.library, "wb") as f:
                f.write(data)
            self.assertEqual(self.run_it(self.library)[0], "state 2 slide 0 in 1 asked 0 2 slot none rsp 1 symbol 0")


class Names(unittest.TestCase):
    def test_the_thunks_name_the_library_the_translation_is_for(self):
        sys.path.insert(0, RECOMP)
        from thunks import gen_thunks
        self.assertEqual(gen_thunks.LIBRARY, "libBink2Macx64")
        with open(os.path.join(ROOT, "linux", "darwin-imports.tsv")) as f:
            rows = [l.split("\t") for l in f if not l.startswith("#")]
        self.assertEqual({r[0] for r in rows if len(r) > 3 and r[3] == "game"}, {gen_thunks.LIBRARY})

    def test_the_hash_is_fnv1a(self):
        self.assertEqual(G.fnv1a(b""), 0xcbf29ce484222325)
        self.assertEqual(G.fnv1a(b"foobar"), 0x85944171f73967e8)


if __name__ == "__main__":
    unittest.main()
