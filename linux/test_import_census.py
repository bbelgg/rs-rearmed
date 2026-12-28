#!/usr/bin/env python3
"""linux/import_census.py on a made-up Mach-O (no game bytes), and the table as it is in the repository. The table is
checked against the real image when there is one at $RC_IMAGE or build/steamless, and against itself otherwise. The
figures the Linux design's Overview and its Per-game tables give, and linux/README.md, are held to the tables they come
from (Docs).

    python3 linux/test_import_census.py
"""
import collections
import io
import os
import re
import struct
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import import_census as census  # noqa: E402

DATA, GOT, LAZY = 0x100002000, 0x100002000, 0x100002100  # __DATA, its plain pointers, its lazy pointers
SYMBOLS = ["_malloc", "__Znwm", "_glClear", "__ZN4GameC1Ev"]  # what the lazy pointers are of, in order


def uleb(n):
    out = b""
    while True:
        b, n = n & 0x7f, n >> 7
        out += bytes([b | (0x80 if n else 0)])
        if not n:
            return out


def bind(ordinal, sym, offset, done=b""):
    """One entry: the library, the name, __DATA (segment 1) at an offset, bind."""
    lib = bytes([0x10 | ordinal]) if 0 <= ordinal < 16 else b"\x20" + uleb(ordinal)
    return lib + b"\x40" + sym.encode() + b"\0" + b"\x71" + uleb(offset) + b"\x90" + done


def macho():
    """An x86-64 Mach-O with two libraries, four lazy pointers and the three bind tables."""
    plain = (bind(1, "___stderrp", 0x00) + bind(2, "__ZTVSt9bad_alloc", 0x08) + bind(2, "__Znwm", 0x10)
             + bind(0, "_own_symbol", 0x18)
             # three pointers to one symbol, 8 bytes apart: DO_BIND_ULEB_TIMES_SKIPPING_ULEB
             + b"\x12\x40___cxa_pure_virtual\0\x71" + uleb(0x20) + b"\xc0" + uleb(3) + uleb(8) + b"\x00")
    lazy = (bind(1, "_malloc", 0x100, b"\x00") + bind(2, "__Znwm", 0x108, b"\x00")
            + bind(3, "_glClear", 0x110, b"\x00"))
    weak = b"\x40__Znwm\0\x71" + uleb(0x108) + b"\x90" + b"\x40__ZN4GameC1Ev\0\x71" + uleb(0x118) + b"\x90\x00"
    strtab = b"\0"
    nlist = b""
    for s in SYMBOLS:
        nlist += struct.pack("<IBBHQ", len(strtab), 1, 0, 0, 0)
        strtab += s.encode() + b"\0"
    indirect = struct.pack("<5I", 0x80000000, 0, 1, 2, 3)  # a local one first, then the four lazy pointers

    def dylib(path):
        body = path.encode() + b"\0"
        body += b"\0" * (-len(body) % 8)
        return struct.pack("<IIIIII", 0xc, 24 + len(body), 24, 0, 0, 0) + body

    def segment(name, addr, sects=()):
        cmd = struct.pack("<II16sQQQQIIII", census.LC_SEGMENT_64, 72 + 80 * len(sects), name, addr, 0x1000, 0, 0, 7, 3,
                          len(sects), 0)
        for sname, saddr, size, flags, first in sects:
            cmd += struct.pack("<16s16sQQIIIIIIII", sname, name, saddr, size, 0, 3, 0, 0, flags, first, 0, 0)
        return cmd

    cmds = [segment(b"__TEXT", 0x100000000),
            segment(b"__DATA", DATA, [(b"__got", GOT, 0x38, 0x6, 0), (b"__la_symbol_ptr", LAZY, 0x20, 0x7, 1)]),
            dylib("/usr/lib/libSystem.B.dylib"), dylib("/usr/lib/libstdc++.6.dylib"),
            dylib("/System/Library/Frameworks/OpenGL.framework/Versions/A/OpenGL")]
    tail = 32 + sum(len(c) for c in cmds) + 24 + 80 + 48
    parts, at = [], tail
    offs = []
    for blob in (plain, weak, lazy, nlist, strtab, indirect):
        offs.append(at)
        parts.append(blob)
        at += len(blob)
    cmds.append(struct.pack("<II4I", census.LC_SYMTAB, 24, offs[3], len(SYMBOLS), offs[4], len(strtab)))
    dysym = [0] * 18
    dysym[12], dysym[13] = offs[5], 5
    cmds.append(struct.pack("<II18I", census.LC_DYSYMTAB, 80, *dysym))
    cmds.append(struct.pack("<II10I", census.LC_DYLD_INFO_ONLY, 48, 0, 0, offs[0], len(plain), offs[1], len(weak),
                            offs[2], len(lazy), 0, 0))
    body = b"".join(cmds)
    head = struct.pack("<8I", census.MH_MAGIC_64, census.CPU_X86_64, 3, 2, len(cmds), len(body), 0, 0)
    assert len(head + body) == tail
    return head + body + b"".join(parts)


EXPECT = {
    ("libSystem", "_malloc"): "call",
    ("libSystem", "___stderrp"): "data",
    ("libstdc++", "__Znwm"): "call",             # bound as a pointer, weak and lazy: an import with a stub
    ("libstdc++", "__ZTVSt9bad_alloc"): "data",
    ("libstdc++", "___cxa_pure_virtual"): "data",
    ("OpenGL", "_glClear"): "call",
}                                                 # not there: _own_symbol (the image's), Game::Game() (weak alone)


class Census(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.tmp = self.dir.name
        self.image = os.path.join(self.tmp, "image")
        with open(self.image, "wb") as f:
            f.write(macho())

    def tearDown(self):
        self.dir.cleanup()

    def table(self, rows):
        return self.table_named("table.tsv", rows)

    def table_named(self, name, rows):
        path = os.path.join(self.tmp, name)
        with open(path, "w") as f:
            f.write("# a comment\n\n" + "".join("\t".join(r) + "\n" for r in rows))
        return path

    def run_main(self, *args):
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            code = census.main(list(args))
        return code, out.getvalue(), err.getvalue()

    def test_library_names(self):
        for path, name in (("/usr/lib/libSystem.B.dylib", "libSystem"), ("/usr/lib/libstdc++.6.dylib", "libstdc++"),
                           ("/usr/lib/libobjc.A.dylib", "libobjc"), ("@loader_path/libsteam_api.dylib", "libsteam_api"),
                           ("@executable_path/../Frameworks/Cg.framework/Cg", "Cg"),
                           ("/System/Library/Frameworks/OpenGL.framework/Versions/A/OpenGL", "OpenGL")):
            self.assertEqual(census.library_name(path), name)

    def test_the_images_imports(self):
        self.assertEqual(census.read_image(self.image), EXPECT)

    def test_a_universal_binarys_x86_64_slice(self):
        thin = macho()
        fat = struct.pack(">II5I5I", census.FAT_MAGIC, 2, 0x0100000c, 0, 4096, 8, 12,
                          census.CPU_X86_64, 3, 8192, len(thin), 12)
        with open(self.image, "wb") as f:
            f.write(fat.ljust(8192, b"\0") + thin)
        self.assertEqual(census.read_image(self.image), EXPECT)

    def test_what_is_no_such_image_is_refused(self):
        with open(self.image, "wb") as f:
            f.write(b"\x7fELF" + b"\0" * 60)
        self.assertEqual(self.run_main(self.image)[0], 2)

    def test_a_table_that_matches(self):
        rows = [(lib, sym, kind, "same", "") for (lib, sym), kind in EXPECT.items()]
        code, out, err = self.run_main(self.image, "--table", self.table(rows), "--check")
        self.assertEqual((code, err), (0, ""))
        self.assertIn("total                      3     3", out)

    def test_what_check_fails_on(self):
        rows = [(lib, sym, kind, "same", "") for (lib, sym), kind in EXPECT.items()]
        rows[0] = (rows[0][0], rows[0][1], "data", "same", "")       # a call written as data
        rows[1] = ("libSystem", "_gone", "call", "stub", "")         # one row for another symbol: one missing, one gone
        code, _, err = self.run_main(self.image, "--table", self.table(rows), "--check")
        self.assertEqual(code, 1)
        for what in ("_malloc: another kind in the table", "___stderrp: not in the table",
                     "_gone: in the table, not imported"):
            self.assertIn(what, err)

    def test_todo_rows_are_counted_and_do_not_fail(self):
        rows = [(lib, sym, kind, "todo", "") for (lib, sym), kind in EXPECT.items()]
        code, _, err = self.run_main(self.image, "--table", self.table(rows), "--check")
        self.assertEqual(code, 0)
        self.assertIn("6 imports are still todo", err)

    def test_missing_gives_rows_to_fill_in(self):
        code, out, _ = self.run_main(self.image, "--table", self.table([]), "--missing")
        self.assertEqual(code, 0)
        self.assertEqual(sorted(out.splitlines()), sorted("%s\t%s\t%s\ttodo\t" % (l, s, k) for (l, s), k in EXPECT.items()))

    def test_a_bad_table_is_refused(self):
        for rows in ([("libSystem", "_malloc", "call", "magic", "")], [("libSystem", "_malloc", "jump", "same", "")],
                     [("libSystem", "_malloc", "call")], [("libSystem", "_malloc", "call", "same", "")] * 2):
            self.assertEqual(self.run_main(self.image, "--table", self.table(rows))[0], 2, rows)

    def test_a_library_against_its_own_table_and_the_games(self):
        """RAD's Bink library: an import the game has too is the game's table's, the rest its own table's."""
        game = [(lib, sym, kind, "same", "") for (lib, sym), kind in EXPECT.items() if sym != "_glClear"]
        own = [("OpenGL", "_glClear", "call", "stub", "")]
        code, out, err = self.run_main("--library", self.image, "--table", self.table(game), "--library-table",
                                       self.table_named("own.tsv", own), "--check")
        self.assertEqual((code, err), (0, ""))
        self.assertIn("stub", out)
        own = [("OpenGL", "_glClear", "data", "stub", ""), ("libSystem", "_gone", "call", "stub", "")]
        code, _, err = self.run_main("--library", self.image, "--table", self.table(game[1:]), "--library-table",
                                     self.table_named("own.tsv", own), "--check")
        self.assertEqual(code, 1)
        for what in ("_glClear: another kind in the table", "_gone: in the table, not imported",
                     "%s: not in the table" % game[0][1]):
            self.assertIn(what, err)

    def test_a_row_in_both_tables_is_refused(self):
        rows = [("libSystem", "_malloc", "call", "same", "")]
        with self.assertRaises(census.Failure):
            census.read_tables(self.table(rows), self.table_named("own.tsv", rows))
        both = census.read_tables(self.table(rows), self.table_named("own.tsv", [("AudioToolbox", "_AudioQueueStart",
                                                                                  "call", "stub", "")]))
        self.assertEqual(sorted(both), [("AudioToolbox", "_AudioQueueStart"), ("libSystem", "_malloc")])

    def test_without_an_image_the_table_alone(self):
        rows = [(lib, sym, kind, "same", "") for (lib, sym), kind in EXPECT.items()]
        code, out, err = self.run_main(os.path.join(self.tmp, "none"), "--table", self.table(rows), "--check")
        self.assertEqual(code, 0)
        self.assertIn("the table alone", err)
        self.assertIn("total                      3     3", out)


class Table(unittest.TestCase):
    """The repository's own table."""

    def test_it_reads(self):
        rows = census.read_table()
        self.assertTrue(rows)
        for (lib, sym), (kind, cls, how) in rows.items():
            self.assertNotEqual(cls, "todo", "%s %s" % (lib, sym))

    def test_it_names_the_real_images_imports(self):
        image = os.environ.get("RC_IMAGE") or census.DEFAULT_IMAGE
        if not os.path.exists(image):
            self.skipTest("no decrypted image at $RC_IMAGE or build/steamless")
        self.assertEqual(census.compare(census.read_image(image), census.read_table()), ([], [], []))

    def test_the_bink_librarys_own_table(self):
        rows, game = census.read_table(census.LIBRARY_TABLE), census.read_table()
        self.assertTrue(rows)
        self.assertFalse([k for k in rows if k in game])  # census.read_tables() refuses one in both
        self.assertEqual(len(census.read_tables()), len(rows) + len(game))
        self.assertEqual(sorted(sym for (lib, sym), (_, cls, _) in game.items() if cls == "game"),
                         sorted(sym for (lib, sym), (_, cls, _) in game.items() if lib == "libBink2Macx64"))

    def test_it_names_the_real_bink_librarys_imports(self):
        """The library as the setup leaves it, beside the image (linux/install/rs_install.py)."""
        image = os.environ.get("RC_IMAGE") or census.DEFAULT_IMAGE
        library = os.path.join(os.path.dirname(image), "libBink2Macx64.dylib")
        if not os.path.exists(library):
            self.skipTest("no libBink2Macx64.dylib beside the decrypted image")
        self.assertEqual(census.compare_library(census.read_image(library), census.read_table(),
                                                census.read_table(census.LIBRARY_TABLE)), ([], [], []))


ROOT = census.ROOT
DESIGN = os.path.join(ROOT, "docs", "linux", "DESIGN.md")
README = os.path.join(HERE, "README.md")
NAMES = os.path.join(ROOT, "tools", "targets", "names")
FIXES = os.path.join(ROOT, "tools", "ws7", "recomp", "overrides", "mods")  # the built-in fixes' sources
DARWIN = ("emulate", "adapt", "layer", "refuse", "runtime")  # the classes the Darwin layer answers
SOUND = ("AudioToolbox", "AudioUnit", "CoreAudio")  # the libraries of its CoreAudio devices and graph
WORDS = "zero one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen".split()
sys.path.insert(0, os.path.join(ROOT, "tools", "targets"))
import targets  # noqa: E402  (read_list: the build's own reader of the names lists)
from check_patch_sites import MOVED_STARTS, functions_of  # noqa: E402  (the overrides whose start is moved, a site each)


def rows_of(path):
    """A table of linux/ (patch-sites.tsv, patch-edits.tsv): its rows, past the comments."""
    with open(path, encoding="utf-8") as f:
        return [line.rstrip("\n").split("\t") for line in f if line.strip() and not line.startswith("#")]


def makefile_picks(target):
    """The names linux/Makefile's rule for TARGET (overrides_online.inc and the others) takes from its list: the rule's
    own sed expression, applied to each line of the list as sed does. One this test can't read as a regular expression
    of Python's is refused, so a later rule isn't read wrong."""
    with open(os.path.join(HERE, "Makefile"), encoding="utf-8") as f:
        text = f.read()
    m = re.search(re.escape(target) + r":\s*\$\(TARGET\)/(\S+)[^\n]*\n(?:\t[^\n]*\n)*?\tsed -n 's/(.*?)/OV\(\\1\)/p'",
                  text)
    if not m:
        raise AssertionError("linux/Makefile has no sed rule for %s" % target)
    expression = m.group(2).replace("$$", "$")
    if re.search(r"\\[+?{}]|(?<!\\)[()|+?{}]", expression):
        raise AssertionError("a sed expression this test can't read: %s" % expression)
    pattern = expression.replace("\\(", "(").replace("\\)", ")").replace("\\|", "|")
    with open(os.path.join(ROOT, "tools", "targets", m.group(1)), encoding="utf-8") as f:
        return [hit.group(1) for hit in (re.match(pattern, line.rstrip("\n")) for line in f) if hit]


def built_in_mids():
    """The mid points the built-in fixes ask for: the names of mids.list their sources quote (rc_mid_add_name, and the
    frame rate's table of its points)."""
    quoted = set()
    for name in sorted(os.listdir(FIXES)):
        if name.endswith(".c"):
            with open(os.path.join(FIXES, name), encoding="utf-8") as f:
                quoted |= set(re.findall(r'"([a-z][a-z0-9_]*)"', f.read()))
    return set(targets.read_list(os.path.join(NAMES, "mids.list"))) & quoted


def section(text, heading):
    """What a Markdown text has under its '## HEADING', up to the next '## '."""
    parts = re.split(r"^## (.+?)[ \t]*$", text, flags=re.M)
    for title, body in zip(parts[1::2], parts[2::2]):
        if title == heading:
            return body
    raise AssertionError("docs/linux/DESIGN.md has no section '## %s'" % heading)


def spelled(n):
    return WORDS[n] if n < len(WORDS) else str(n)


class Docs(unittest.TestCase):
    """What docs/linux/DESIGN.md (its Overview, with the drawing of the process, and its Per-game tables) and
    linux/README.md say of the imports, the patch sites, the edits and the overrides, held to the tables they come
    from: a change that moves an import, a point or an edit fails here until the docs say so too. Not held: the 3,487
    initializers, which are the image's (test_first_run.py counts them where there is one), and the 49 imports of RAD's
    Bink library, which are the library's."""

    @classmethod
    def setUpClass(cls):
        rows = census.read_table()
        cls.imports = len(rows)
        cls.calls = sum(kind == "call" for kind, _, _ in rows.values())
        cls.classes = collections.Counter(c for _, c, _ in rows.values())
        cls.libraries = collections.defaultdict(collections.Counter)  # class: library: imports
        for (lib, _), (_, c, _) in rows.items():
            cls.libraries[c][lib] += 1
        cls.library_count = len({lib for lib, _ in rows})
        cls.file_calls = sum(c == "runtime" and how.startswith("rc_file_") for _, c, how in rows.values())
        bink = census.read_table(census.LIBRARY_TABLE)
        cls.bink_own = len(bink)
        cls.bink_queue = sum(sym.startswith("_AudioQueue") for _, sym in bink)
        cls.sites = rows_of(os.path.join(HERE, "patch-sites.tsv"))
        cls.hooks = set(targets.read_list(os.path.join(NAMES, "hooks.list")))
        cls.mids = set(targets.read_list(os.path.join(NAMES, "mids.list")))
        cls.hook_points = sum(s[0] in cls.hooks for s in cls.sites)
        cls.mid_points = sum(s[0] in cls.mids for s in cls.sites)
        cls.moved_starts = sum(s[0] in MOVED_STARTS for s in cls.sites)
        cls.trapped = sorted(s[0] for s in cls.sites if s[0] in cls.mids and s[3] == "no")  # a breakpoint for a jump
        cls.fixes_mids = len(built_in_mids() & {s[0] for s in cls.sites})
        edits = rows_of(os.path.join(HERE, "patch-edits.tsv"))
        cls.edits = len(edits)
        cls.edits_by_jump = sum(e[5] == "yes" for e in edits)
        cls.overrides = [len(makefile_picks("overrides_%s.inc" % m))
                         for m in ("online", "audio", "zlib", "crypto", "vorbis", "kissfft", "json")]
        # (whole lists: the libraries src/libraries.c puts in, and the built-in fixes)
        cls.overrides += [len(targets.read_list(os.path.join(NAMES, "overrides", m + ".list")))
                          for m in ("text", "archive", "png", "jpeg", "lua")]
        # (the busiest functions: the lists of the Makefile's BUSY)
        with open(os.path.join(HERE, "Makefile"), encoding="utf-8") as f:
            busy = re.search(r"^BUSY = (.*)$", f.read(), re.M).group(1).split()
        cls.overrides.append(sum(len(functions_of(m)) for m in busy))
        cls.overrides.append(len(targets.read_list(os.path.join(NAMES, "overrides", "mods.list"))))
        with open(DESIGN, encoding="utf-8") as f:
            cls.design = f.read()
        cls.overview = section(cls.design, "Overview")
        cls.tables = section(cls.design, "Per-game tables")
        with open(README, encoding="utf-8") as f:
            cls.readme = f.read()

    def says(self, text, phrase, where):
        """PHRASE in TEXT, whatever lines it is wrapped over, and not as part of a longer number or word."""
        pattern = ((r"(?<!\w)" if phrase[:1].isalnum() else "") + re.escape(phrase)
                   + (r"(?!\w)" if phrase[-1:].isalnum() else ""))
        self.assertTrue(re.search(pattern, " ".join(text.split())), "%s should say: %s" % (where, phrase))

    def test_the_tables_agree_with_themselves(self):
        self.assertEqual(self.hook_points + self.moved_starts + self.mid_points, len(self.sites),
                         "a site that is neither a point nor a moved start")
        self.assertEqual(self.moved_starts, len(MOVED_STARTS), "a moved start the table has no row for")
        self.assertFalse([s[0] for s in self.sites if (s[0] in self.hooks or s[0] in MOVED_STARTS) and s[3] == "no"],
                         "a hook point or moved start where no jump can be written: the program writes one there all "
                         "the same")
        self.assertTrue(all(self.overrides), "an override list the Makefile takes nothing from")

    def test_the_drawing_has_each_import_once(self):
        """The Overview's drawing of the process: a box per answer, with the imports it answers; together, every
        import once."""
        shims = self.libraries["shim"]
        want = {"same": self.classes["same"], "darwin": sum(self.classes[c] for c in DARWIN),
                "gl": shims["OpenGL"], "cg": shims["Cg"], "steam": shims["libsteam_api"],
                "bink": self.classes["game"], "stub": self.classes["stub"]}
        self.assertEqual(sum(want.values()), self.imports, "a class of the table that no box of the drawing has")
        blocks = [b for b in re.findall(r"```mermaid\n(.*?)```", self.overview, re.S) if "subgraph process[" in b]
        self.assertEqual(len(blocks), 1, "the Overview should have one drawing of the process (subgraph process)")
        declared = re.findall(r'^\s*(\w+)\s*[\[({>]+"([^"]*)"', blocks[0], re.M)
        names = [name for name, _ in declared]
        self.assertEqual(len(names), len(set(names)), "a box declared twice in the drawing: %s" % names)
        boxes = dict(declared)
        for box, n in want.items():
            self.assertIn(box, boxes, "the drawing has no box %r" % box)
            self.assertTrue(boxes[box].endswith("<br>%d imports" % n),
                            "box %r: %s, not %d imports" % (box, boxes[box], n))
        for n, what in ((sum(self.overrides), "overrides"), (self.hook_points, "hook points"),
                        (self.mid_points, "mid points"), (self.edits, "longer edits")):
            self.says(boxes.get("stubs", ""), "%d %s" % (n, what), "the drawing's box of the patch stubs")
        self.says(self.overview, "%s = %d" % (" + ".join(str(n) for n in want.values()), self.imports), "the Overview")
        self.says(self.overview, "the %d things it imports" % self.imports, "the Overview")
        self.says(self.overview, "the %d that nothing calls and Bink's %d"
                  % (self.classes["stub"], self.classes["game"]), "the Overview")

    def test_the_overview_counts_the_patches(self):
        o, where = self.overview, "the Overview"
        sound = sum(self.libraries[c][lib] for c in DARWIN for lib in SOUND)
        self.says(o, "The overrides and the %d hook points are written" % self.hook_points, where)
        self.says(o, "the built-in fixes' (%d points are theirs" % self.fixes_mids, where)
        self.says(o, "At the %s where a branch" % spelled(len(self.trapped)), where)
        self.says(o, "| Override | online %d, audio %d, zlib %d, AES %d, Vorbis %d, Kiss FFT %d, JSON %d, the strings %d, the archives %d, libpng %d, libjpeg %d, Lua %d, "
                     "the busiest functions %d, the built-in fixes %d |"
                  % tuple(self.overrides), "the Overview's table")
        self.says(o, "| Hook point | %d |" % self.hook_points, "the Overview's table")
        self.says(o, "| Mid point | %d, written where hooked, %d of them the built-in fixes'; %d need a breakpoint |"
                  % (self.mid_points, self.fixes_mids, len(self.trapped)), "the Overview's table")
        self.says(o, "| Edit | %d by a jump;" % self.edits_by_jump, "the Overview's table")
        self.says(o, "%d network calls refused" % self.classes["refuse"], where)
        self.says(o, "nothing that runs calls these %d" % self.classes["stub"], where)
        self.says(o, "%d of the Darwin layer's imports (%s)" % (sound, ", ".join(("CoreAudio", "AudioToolbox",
                                                                                    "AudioUnit"))), where)

    def test_the_per_game_tables(self):
        t, where = self.tables, "Per-game tables"
        self.says(t, "each of the image's %d imports (%d called, %d data)"
                  % (self.imports, self.calls, self.imports - self.calls), where)
        self.says(t, "the %d imports of RAD's Bink library" % self.bink_own, where)
        self.says(t, "(AudioQueue, %d," % self.bink_queue, where)
        self.says(t, "(%d: %d hook points, %d moved starts, %d mid points)"
                  % (len(self.sites), self.hook_points, self.moved_starts, self.mid_points), where)
        self.says(t, "longer than its range (%d)" % self.edits, where)
        self.says(t, "the %s file functions go to `rc_file_*`" % spelled(self.file_calls), where)
        m = re.search(r"Of the (\d+) sites a jump can't be written at (\w+), all of the Seven-String mod's \(([^)]*)\)",
                      " ".join(t.split()))
        self.assertTrue(m, "%s should name the sites where no jump can be written" % where)
        self.assertEqual((m.group(1), m.group(2)), (str(len(self.sites)), spelled(len(self.trapped))))
        self.assertEqual(sorted(re.findall(r"`(\w+)`", m.group(3))), self.trapped)
        self.assertTrue(all(name.startswith("seven_") for name in self.trapped), self.trapped)
        if self.edits_by_jump == self.edits:
            self.says(t, "a jump can be written at all %d longer edits" % self.edits, where)
        else:
            self.fail("%d of the %d longer edits take a breakpoint: DESIGN.md's 'a jump can be written at all' has "
                      "to say so" % (self.edits - self.edits_by_jump, self.edits))
        self.says(self.design, "The %s functions of `tools/targets/names/overrides/mods.list`"
                  % spelled(self.overrides[-1]), "Built-in fixes and mods")
        self.says(self.design, "the %d hook points of `tools/targets/names/hooks.list`" % self.hook_points,
                  "Built-in fixes and mods")
        self.says(self.design, "its %s `runtime` ones (the %s file functions" % (spelled(self.classes["runtime"]),
                                                                              spelled(self.file_calls)), "Platform")

    def test_the_classes_table(self):
        """Each class's row: its imports, and the libraries they are from, the most first."""
        found = collections.defaultdict(list)
        for line in self.tables.splitlines():
            m = re.match(r"\| `(\w+)` \| (\d+) \| .* \| ([^|]+) \|$", line)
            if m:
                found[m.group(1)].append((int(m.group(2)), m.group(3).strip()))
        for c, n in self.classes.items():
            libraries = sorted(self.libraries[c].items(), key=lambda x: (-x[1], x[0]))
            self.assertEqual(found.get(c), [(n, ", ".join("%s %d" % x for x in libraries))], "the row of class %r" % c)
        self.assertEqual(set(found), set(self.classes), "a row for a class the table hasn't")

    def test_linux_readme(self):
        r, c, where = self.readme, self.classes, "linux/README.md"
        self.says(r, "Of the %d imports, from %d libraries: %d are the system's own"
                  % (self.imports, self.library_count, c["same"]), where)
        for phrase in ("%d the project's libraries'" % c["shim"], "%d the videos' library's" % c["game"],
                       "%d the runtime's" % c["runtime"], "%d adapted" % c["adapt"], "%d emulated" % c["emulate"],
                       "%d part of a stand-in" % c["layer"], "%d refused" % c["refuse"], "%d stubs" % c["stub"]):
            self.says(r, phrase, where)
        for n in re.findall(r"(\d+) imports", " ".join(r.split())):
            if int(n) >= 100:
                self.assertEqual(int(n), self.imports, "%s: %s imports" % (where, n))


if __name__ == "__main__":
    unittest.main()
