#!/usr/bin/env python3
"""Tests of what makes Wine's C runtime for Learn & Play (build.sh), with no Wine and no compiler: the export lists have
every name that something asks for, exports.py cuts a list as winebuild wants it, and gen_crt.py refuses a DLL that it
can't translate whole, each way there is. gen_crt.py's need capstone, and are skipped without it.

  python3 -m unittest discover -s win-x86/crt/wine -p 'test_*.py'
"""
import glob
import os
import re
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "../../.."))
sys.path[:0] = [HERE, os.path.join(ROOT, "tools/ws7/recomp")]
import exports  # noqa: E402

try:
    import capstone  # noqa: F401        (gen_crt.py's)
    from test.x86 import handcases
    TEXT = handcases.IMAGE_BASE + 0x1000
except ImportError:
    handcases = None


class Lists(unittest.TestCase):
    def names(self, dll):
        out = exports.names(os.path.join(HERE, dll + ".names"))
        self.assertEqual(len(out), len(set(out)), "a name twice")
        return set(out)

    def test_the_game_s_imports(self):
        """Every import of the two DLLs that the game has, as win-x86/imports names them."""
        want = {"msvcr100": set(), "msvcp100": set()}
        for table in ("slots.tsv", "wrappers.tsv"):       # by the slot's name, and by the packer's stand-in for a call
            with open(os.path.join(ROOT, "win-x86/imports", table)) as f:
                for dll, name in re.findall(r"\t(msvc[rp]100)\.dll[\t!]([^\t\n]+)", f.read()):
                    if not re.match(r"0x|.*\+0x", name):  # (not known, or a slot that another program had hooked)
                        want[dll].add(name)
        self.assertEqual({dll: len(names) for dll, names in want.items()}, {"msvcr100": 220, "msvcp100": 48})
        for dll, names in want.items():
            self.assertEqual(sorted(names - self.names(dll)), [], dll)

    def test_the_native_functions_names(self):
        """Every export that a native function replaces or asks for (win32_crt*.c): it is bound to it by its name."""
        # Microsoft's alone: neither the game nor Wine's msvcp100 imports them, and win32_crteh.c looks before it binds
        theirs = {"??1exception@std@@UAE@XZ", "__CxxFrameHandler2", "__CxxFrameHandler3"}
        asked = set()
        # (but for our own pair, win32_crtown.c and win32_crtcpp.c: that is another in the place of this one)
        own = ("win32_crtown.c", "win32_crtcpp.c")
        for path in glob.glob(os.path.join(ROOT, "win-x86/shims/win32_crt*.c")):
            if os.path.basename(path) in own:
                continue
            with open(path) as f:
                text = re.sub(r"//.*", "", f.read())
            asked |= set(re.findall(r'\{\s*"([^"]+)",\s*[a-z0-9]+_\w+\s*\}', text))              # {"malloc", x_malloc}
            asked |= set(re.findall(r'rc32_image_export\([^;]*?,\s*"([^"]+)"\)', text))
            asked |= {a or b for a, b in re.findall(r'\bCRT_ROW\((\w+)\)|\.name = "([^"]+)"', text)}
        for name in ("malloc", "_errno", "isalpha", "sprintf_s"):
            self.assertIn(name, asked)
        self.assertEqual(sorted(asked - self.names("msvcr100")), sorted(theirs))


class Cut(unittest.TestCase):
    SPEC = ["# a comment\n", "\n", "@ cdecl malloc(long)\n", "@ cdecl -arch=win64 only64(ptr)\n",
            "@ thiscall -arch=i386 ??1type_info@@UAE@XZ(ptr) type_info_dtor\n", "@ cdecl -arch=arm ??1type_info@@UAE@XZ(ptr) other\n",
            "@ extern _iob MSVCRT__iob\n", "@ cdecl -ret64 -norelay _atoi64(str)  # text\n", "@ varargs sprintf(ptr str)\n",
            "@ stub _invoke_watson\n", "@ stub gone\n", "12 stdcall numbered(long) here\n"]

    def cut(self, *wanted):
        return exports.cut(self.SPEC, wanted)

    def test_what_is_kept(self):
        out, missing = self.cut("malloc", "??1type_info@@UAE@XZ", "_iob", "_atoi64", "sprintf", "numbered")
        self.assertEqual(missing, [])
        self.assertEqual(out, ["@ cdecl -norelay malloc(long)\n",
                               "@ thiscall -arch=i386 -norelay ??1type_info@@UAE@XZ(ptr) type_info_dtor\n",
                               "@ extern _iob MSVCRT__iob\n", "@ cdecl -ret64 -norelay _atoi64(str)\n",
                               "@ varargs -norelay sprintf(ptr str)\n", "12 stdcall -norelay numbered(long) here\n"])

    def test_a_stub_of_wine_s(self):
        self.assertEqual(self.cut("_invoke_watson"), (["@ cdecl -norelay _invoke_watson(wstr wstr wstr long long)\n"], []))
        self.assertEqual(self.cut("gone", "only64", "never"), ([], ["gone", "never", "only64"]))


@unittest.skipUnless(handcases, "no capstone")
class Refusals(unittest.TestCase):
    """Small DLLs of hand-made code: the exports f and g, some words of data after them."""

    def run_on(self, code, exported, symbols, data=b"", relocs=()):
        """gen_crt.py on a DLL of `code` and, a page further, `data`. symbols: {name: offset}; relocs: offsets of pointers."""
        with tempfile.TemporaryDirectory() as d:
            dll, nm, out = os.path.join(d, "x.dll"), os.path.join(d, "x.nm"), os.path.join(d, "out")
            split = 0x1000 if data else None
            if data:
                code = code.ljust(0x1000, b"\xcc") + data
            handcases.write_pe(code, {n: TEXT + symbols[n] for n in exported}, dll, split=split, relocs=relocs)
            with open(nm, "w") as f:
                f.write("".join("%08x T %s\n" % (TEXT + a, n) for n, a in symbols.items()))
                f.write("%08x t .text\n%08x r .rdata\n         U other\n" % (TEXT, TEXT + 0x1000))
            r = subprocess.run([sys.executable, os.path.join(HERE, "gen_crt.py"), dll, nm, out, "--module", "x", "--jobs", "1"],
                               capture_output=True, text=True)
            files = sorted(os.listdir(out)) if os.path.isdir(out) else []
            table = ""
            if "table.c" in files:
                with open(os.path.join(out, "table.c")) as f:
                    table = f.read()
            return r.returncode, r.stderr, table

    @staticmethod
    def at(offset):
        return struct.pack("<I", TEXT + offset)

    def refused(self, why, *args, **kw):
        code, said, _ = self.run_on(*args, **kw)
        self.assertEqual(code, 5, said)
        self.assertIn(why, said)

    # f: call g; ret      g at 0x10: mov eax, 7; ret      h at 0x20, reached by nothing: ret
    F = b"\xe8\x0b\x00\x00\x00\xc3".ljust(0x10, b"\xcc")
    G = b"\xb8\x07\x00\x00\x00\xc3".ljust(0x10, b"\xcc")
    H = b"\xc3".ljust(0x10, b"\xcc")
    FGH = {"f": 0, "g": 0x10, "h": 0x20}

    def test_a_whole_one(self):
        code, said, table = self.run_on(self.F + self.G + self.H, ["f"], self.FGH)
        self.assertEqual(code, 0, said)
        self.assertIn("F_%x}" % (TEXT + 0x10), table)
        self.assertNotIn("F_%x}" % (TEXT + 0x20), table)                                      # what nothing reaches is left out
        code, said, table = self.run_on(self.F + self.G + self.H, ["f"], self.FGH, data=self.at(0x20), relocs=[0x1000])
        self.assertEqual(code, 0, said)
        self.assertIn("F_%x}" % (TEXT + 0x20), table)                                         # a pointer in the data reaches it

    def test_a_function_without_a_symbol(self):
        self.refused("where no function starts", self.F + self.G, ["f"], {"f": 0})

    def test_nothing_to_translate(self):
        self.refused("no export", self.F, ["d"], {"f": 0, "d": 0x1000}, data=self.H)

    def test_a_pointer_into_a_function(self):
        self.refused("to g+0x5", self.F + self.G, ["f"], {"f": 0, "g": 0x10}, data=self.at(0x15), relocs=[0x1000])
        self.refused("to f+0x10", self.F + self.G, ["f"], {"f": 0}, data=self.at(0x10), relocs=[0x1000])  # (g has no name)

    def test_an_instruction_the_translator_has_not(self):
        bad = b"\x0f\x01\x10\xc3".ljust(0x10, b"\xcc")                              # lgdt [eax]
        self.refused("can't be translated whole", self.F + bad, ["f"], {"f": 0, "g": 0x10})
        self.refused("can't be translated whole", self.F + b"\xff" * 16, ["f"], {"f": 0, "g": 0x10})      # no code at all

    # a switch: mov eax, [esp+4]; cmp eax, N; ja out; jmp [eax*4 + table]; two cases; out: ret
    def switch(self, n, guard=True):
        head = b"\x8b\x44\x24\x04" + (b"\x83\xf8" + bytes([n]) + b"\x77\x0f" if guard else b"\x90" * 5)
        code = head + b"\xff\x24\x85" + self.at(0x1000) + b"\xb0\x01\xc3" + b"\xb0\x02\xc3" + b"\x90\x90\xc3"
        return code.ljust(0x20, b"\xcc")                                            # the cases at 16, 19 and 24 (out)

    def table(self, *cases):
        return b"".join(self.at(c) for c in cases)

    def test_a_switch(self):
        sym = {"f": 0}
        code, said, _ = self.run_on(self.switch(1), ["f"], sym, data=self.table(16, 19), relocs=[7 + 5, 0x1000, 0x1004])
        self.assertEqual(code, 0, said)
        # the bound says two, the table goes on
        self.refused("the switch lacks the case", self.switch(1), ["f"], sym, data=self.table(16, 19, 22), relocs=[12, 0x1000, 0x1004, 0x1008])


if __name__ == "__main__":
    unittest.main()
