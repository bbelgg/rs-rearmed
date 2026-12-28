#!/usr/bin/env python3
"""The x86-64 Linux loader (linux/src, linux/darwin): built with `make -C linux` into a temporary folder, then the
Darwin layer's own test, a made-up image (test_first_run.py's: a dozen bytes of code that call one import), and the
real image's initializers when it is at $RC_IMAGE or build/steamless. No game bytes here.

It needs x86-64 Linux with make, a C and a C++ compiler, and skips its builds anywhere else. The table the build makes
from darwin-imports.tsv is checked everywhere.

    python3 linux/test_loader.py
"""
import fcntl
import os
import platform
import re
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import time
import unittest
import unittest.mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gen_edits  # noqa: E402
import gen_import_table  # noqa: E402
import gen_mids  # noqa: E402
import latency_test  # noqa: E402
import import_census as census  # noqa: E402
import test_first_run as made_up  # noqa: E402

BUILDS = (sys.platform.startswith("linux") and platform.machine() == "x86_64"
          and shutil.which("make") and (shutil.which("cc") or shutil.which("gcc"))
          and shutil.which(os.environ.get("CXX") or "g++"))
REAL = os.environ.get("RC_IMAGE") or census.DEFAULT_IMAGE
GAME = os.environ.get("RS_GAME_DIR")  # the game's folder (the Mac depot): with it, the game's start is run too


def bink_library(code):
    """A made-up libBink2Macx64.dylib, at 0 as RAD's is: _BinkOpen (CODE, at 0xf00) and, at 0xf20, a function that
    calls _getpid through the library's own lazy pointer. A pointer to that function is in __DATA, to be rebased;
    _helper is the library's and not exported."""
    data, link = 0x1000, 0x2000
    rebase = b"\x11\x21\x10\x51\x00"                      # a pointer, at __DATA + 0x10
    lazy = b"\x71\x00\x11\x40_getpid\0\x90\x00"            # __DATA + 0: libSystem's getpid
    strtab = b"\0_BinkOpen\0_helper\0"
    nlist = struct.pack("<IBBHQ", 1, 0x0f, 1, 0, 0xf00) + struct.pack("<IBBHQ", 11, 0x0e, 1, 0, 0xf20)
    linkedit, offs = b"", []
    for blob in (rebase, lazy, nlist, strtab):
        offs.append(link + len(linkedit))
        linkedit += blob

    def segment(name, addr, fileoff, filesize, prot, sects=()):
        cmd = struct.pack("<II16sQQQQIIII", census.LC_SEGMENT_64, 72 + 80 * len(sects), name, addr, 0x1000, fileoff,
                          filesize, 7, prot, len(sects), 0)
        for sname, saddr, ssize, flags in sects:
            cmd += struct.pack("<16s16sQQIIIIIIII", sname, name, saddr, ssize, 0, 3, 0, 0, flags, 0, 0, 0)
        return cmd

    lib = b"/usr/lib/libSystem.B.dylib\0".ljust(32, b"\0")
    cmds = [segment(b"__TEXT", 0, 0, 0x1000, 5),
            segment(b"__DATA", data, data, 0x1000, 3, [(b"__la_symbol_ptr", data, 8, 0x7)]),
            segment(b"__LINKEDIT", link, link, len(linkedit), 1),
            struct.pack("<IIIIII", 0xc, 24 + len(lib), 24, 0, 0, 0) + lib,
            struct.pack("<II4I", census.LC_SYMTAB, 24, offs[2], 2, offs[3], len(strtab)),
            struct.pack("<II10I", census.LC_DYLD_INFO_ONLY, 48, offs[0], len(rebase), 0, 0, 0, 0, offs[1], len(lazy),
                        0, 0)]
    body = b"".join(cmds)
    head = struct.pack("<8I", census.MH_MAGIC_64, census.CPU_X86_64, 3, 6, len(cmds), len(body), 0, 0)
    helper = b"\xff\x25" + struct.pack("<i", data - (0xf20 + 6))  # jmp [rip + the lazy pointer]
    text = (head + body).ljust(0xf00, b"\0") + code
    text = text.ljust(0xf20, b"\0") + helper
    return text.ljust(0x1000, b"\0") + struct.pack("<QQQ", 0, 0, 0xf20).ljust(0x1000, b"\0") + linkedit


# push rbp; mov rbp, rsp; call [rip + the pointer at __DATA + 0x10]; pop rbp; ret
BINK_OPEN = b"\x55\x48\x89\xe5\xff\x15" + struct.pack("<i", 0x1010 - (0xf00 + 10)) + b"\x5d\xc3"


class Table(unittest.TestCase):
    def test_the_c_table_has_every_row_in_the_searchs_order(self):
        rows = census.read_table()
        text = gen_import_table.table(rows)
        got = re.findall(r'^    \{"([^"]+)", "([^"]+)", (\d+), (\d)\},$', text, re.M)
        self.assertEqual(len(got), len(rows))
        self.assertEqual([(s.encode(), l.encode()) for s, l, _, _ in got],
                         sorted((s.encode(), l.encode()) for l, s in rows))
        classes = list(census.CLASSES)
        for sym, lib, cls, call in got:
            kind, want, _ = rows[(lib, sym)]
            self.assertEqual((classes[int(cls)], call), (want, "1" if kind == "call" else "0"))
        self.assertIn("#define RSL_CLASS_SAME %d\n" % classes.index("same"), text)

    def test_the_mid_points_table(self):
        """mids.map's lines as the build takes them: the address, the continuations in their order, and a point
        patch-sites.tsv says no jump can be written at."""
        text = ("# a comment\n"
                "one    0x100000010  (void *a@rdi)  # nothing more\n"
                "two    0x100000020  (uint32_t n@rax, void *t@rbx) -> grace=0x100000079, other=0x100000080  # two ways on\n"
                "three  none this game needs no call here\n"
                "four   0x100000030  ()\n")
        pts = gen_mids.points(text)
        self.assertEqual(pts, [("one", 0x100000010, []), ("two", 0x100000020, [0x100000079, 0x100000080]), ("four", 0x100000030, [])])
        unsafe = gen_mids.unsafe_sites("# head\none\t0x100000010\t5\tyes\t\nfour\t0x100000030\t7\tno\ta branch lands inside\n")
        self.assertEqual(unsafe, {"four"})
        out = gen_mids.table(pts, unsafe)
        self.assertIn('MID("two", 0x100000020ull, 1, 0x100000079ull, 0x100000080ull, 0x0ull', out)
        self.assertIn('MID("four", 0x100000030ull, 0, 0x0ull', out)
        # the repository's own: every point of mids.map with an address is in patch-sites.tsv
        with open(gen_mids.MAP, encoding="utf-8") as f:
            real = gen_mids.points(f.read())
        with open(gen_mids.SITES, encoding="utf-8") as f:
            listed = {l.split("\t")[0]: l.split("\t") for l in f if l.strip() and not l.startswith("#")}
        self.assertGreater(len(real), 100)
        for name, addr, _ in real:
            self.assertIn(name, listed)
            self.assertEqual(int(listed[name][1], 16), addr, name)

    def test_the_edits_table(self):
        """edits.map's lines as the build takes them: from the highest address down, a change inside a range as its
        offset, length and bytes, and a longer edit with its row of patch-edits.tsv."""
        rows = gen_edits.longer_rows("# head\n0x100000020\t3\t5\t8\t2\tyes\t\n0x100000040\t2\t6\t2\t0\tno\tsomething goes inside\n")
        self.assertEqual(rows, {(0x100000020, 5): (3, 8, 2, True), (0x100000040, 6): (2, 2, 0, False)})
        edits = [("one", 0x100000010, 5, "0a0b0c0d", [(1, b"\x07"), (3, b"\x08\x09")], "a"),
                 ("one", 0x100000020, 3, "11111111", [(None, b"\x01\x02\x03\x04\x05")], "b"),
                 ("two", 0x100000030, 4, "22222222", [(None, b"\x90\x90")], "c"),
                 ("two", 0x100000040, 2, "33333333", [(None, bytes(6))], "d")]
        out = gen_edits.table(edits, rows).splitlines()
        self.assertEqual([l for l in out if l.startswith("EDIT")],
                         ['EDIT("two", 0x100000040ull, 2, 0x33333333u, 1, 2, 0, 0, 0)',
                          'EDIT("two", 0x100000030ull, 4, 0x22222222u, 1, 4, 0, 1, 1)',
                          'EDIT("one", 0x100000020ull, 3, 0x11111111u, 1, 8, 2, 1, 2)',
                          'EDIT("one", 0x100000010ull, 5, 0x0a0b0c0du, 0, 5, 0, 1, 3)'])
        self.assertIn("BYTES(3, 0x01, 0x01, 0x07, 0x03, 0x02, 0x08, 0x09)", out)
        self.assertIn("BYTES(2, 0x01, 0x02, 0x03, 0x04, 0x05)", out)
        with self.assertRaises(ValueError):   # a longer edit the image was never asked about
            gen_edits.table(edits, {(0x100000040, 6): rows[0x100000040, 6]})
        with self.assertRaises(ValueError):   # a row made for another edit
            gen_edits.table(edits, {**rows, (0x100000020, 5): (4, 8, 2, True)})
        with self.assertRaises(ValueError):   # a row with no edit
            gen_edits.table(edits[:1], rows)
        # the repository's own: every edit is in, the longer ones with a row each
        real = gen_edits.made()
        self.assertGreater(real.count("\nEDIT("), 600)
        self.assertEqual(real.count("\nEDIT("), real.count("\nBYTES("))

    def test_the_latency_tools_reading_of_a_recording(self):
        """latency_test.py's clicks, and the delay it reads from a recording of what the game heard beside what it
        played: here one made up, the clicks 700 samples late and quieter over a little noise."""
        import random
        import struct
        import wave
        with tempfile.TemporaryDirectory() as d:
            clicks, recording = os.path.join(d, "clicks.wav"), os.path.join(d, "recording.wav")
            latency_test.write_clicks(clicks)
            with wave.open(clicks) as w:
                n = w.getnframes()
                mono = struct.unpack("<%dh" % n, w.readframes(n))
            self.assertEqual(len(latency_test.onsets(mono, max(mono) // 4, 14400)), latency_test.CLICKS)
            rnd = random.Random(1)

            def save(delay, level):
                both = []
                for i in range(n):
                    both += [mono[i], (mono[i - delay] // level if i >= delay and level else 0) + rnd.randint(-3, 3)]
                with wave.open(recording, "wb") as w:
                    w.setnchannels(2), w.setsampwidth(2), w.setframerate(latency_test.RATE)
                    w.writeframes(struct.pack("<%dh" % (2 * n), *both))
            save(700, 3)
            delays, said = latency_test.measure(recording)
            self.assertEqual(delays, [700] * latency_test.CLICKS, said)
            save(700, 0)   # a game that plays nothing of what it hears: no delay is made up
            self.assertEqual(latency_test.measure(recording)[0], [])

    def test_the_layer_answers_only_what_the_table_gives_it(self):
        """Every name the layer registers is an import of the table (the game's or the Bink library's), and not one the
        table calls the host's own."""
        rows = {sym: cls for (_, sym), (_, cls, _) in census.read_tables().items()}
        names = []
        for name in sorted(os.listdir(os.path.join(HERE, "darwin"))):
            if name.endswith(".c"):
                with open(os.path.join(HERE, "darwin", name), encoding="utf-8") as f:
                    names += re.findall(r'^DW_(?:FUNCTION|DATA)\("([^"]+)"', f.read(), re.M)
        self.assertGreaterEqual(len(names), 10)
        self.assertEqual(len(names), len(set(names)))
        for sym in names:
            self.assertIn(sym, rows)
            self.assertIn(rows[sym], ("adapt", "emulate", "runtime", "layer", "refuse"), sym)


@unittest.skipUnless(BUILDS, "the loader builds on x86-64 Linux with make, a C and a C++ compiler")
class Loader(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = os.path.join(cls.tmp.name, "out")
        r = subprocess.run(["make", "-C", HERE, "OUT=" + cls.out, cls.out + "/rs-rearmed", cls.out + "/layer_test",
                            cls.out + "/call_test", cls.out + "/patch_test", cls.out + "/libsteam_api.so"],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if r.returncode:
            raise AssertionError("make failed:\n" + r.stdout.decode())
        cls.build_log = r.stdout.decode()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_loader(self, image, *args):
        # a home of its own, as make check's run has: not the player's, whose mods would load and whose network guard's
        # log it would add to
        home = os.path.join(self.tmp.name, "home0")
        os.makedirs(home, exist_ok=True)
        r = subprocess.run([os.path.join(self.out, "rs-rearmed"), "--image", image] + list(args),
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           env=dict(os.environ, RS_NATIVE_HOME=home, RS_STEAM_DATA_DIR=os.path.join(home, "steam")))
        return r.returncode, r.stdout.decode(), r.stderr.decode()

    def run_made_up(self, data, *args):
        path = os.path.join(self.tmp.name, "image")
        with open(path, "wb") as f:
            f.write(data)
        return self.run_loader(path, *args)

    def test_it_builds_with_no_warning(self):
        self.assertNotIn("warning", self.build_log)

    def test_the_layers_own_test(self):
        r = subprocess.run([os.path.join(self.out, "layer_test")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.assertEqual(r.returncode, 0, r.stdout.decode())
        self.assertIn("all checks passed", r.stdout.decode())

    def test_what_is_written_into_code(self):
        """An edit group's forms and the mid points' ways in, on code of the test's own (test/patch_test.c)."""
        r = subprocess.run([os.path.join(self.out, "patch_test")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.assertEqual(r.returncode, 0, r.stdout.decode())
        self.assertIn("patch test: an edit group's four forms", r.stdout.decode())

    def test_calls_into_the_game_pass_their_arguments(self):
        r = subprocess.run([os.path.join(self.out, "call_test")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.assertEqual(r.returncode, 0, r.stdout.decode())
        self.assertIn("all checks passed", r.stdout.decode())

    def test_an_initializer_runs_and_its_import_is_counted(self):
        code, out, err = self.run_made_up(made_up.image(1, "_getpid"), "--init-only", "--count")
        self.assertEqual(code, 0, out + err)
        self.assertIn("imports: 2 (1 called): 1 the host's own, 1 the Darwin layer's, 0 the project's libraries', 0 the "
                      "game's Bink library's, 0 with no answer yet", out)
        self.assertIn("the game's Bink library: not beside the image", out)  # (nor the project's beside the program)
        self.assertNotIn("the Bink library's imports", out)
        self.assertIn("1 of 1 initializers ran", out)
        self.assertRegex(out, r"imports called: 1\n +1  libSystem +_getpid +same +the host's own")

    def test_the_steam_layer_is_found_by_its_names(self):
        """With dlsym(RTLD_DEFAULT, ...), as the built-in fixes find it to write players 3 and 4's profiles."""
        source, library = (os.path.join(self.tmp.name, "finds." + e) for e in ("c", "so"))
        with open(source, "w") as f:
            f.write("#define _GNU_SOURCE\n#include <dlfcn.h>\n#include <stdio.h>\n"
                    "__attribute__((destructor)) static void finds(void) {\n"
                    "  fprintf(stderr, \"steam: %s\\n\", dlsym(RTLD_DEFAULT, \"SteamInternal_CreateInterface\") ? \"found\" : \"none\");\n}\n")
        subprocess.run([os.environ.get("CC", "cc"), "-shared", "-fPIC", "-o", library, source, "-ldl"], check=True)
        for name, says in (("_SteamAPI_Init", "found"), ("_getpid", "none")):  # (loaded once the game asks for one)
            path = os.path.join(self.tmp.name, "steam-image")
            with open(path, "wb") as f:
                f.write(made_up.image(2, name, "@loader_path/libsteam_api.dylib"))
            with unittest.mock.patch.dict(os.environ, LD_PRELOAD=library):
                code, out, err = self.run_loader(path, "--bind-only")
            self.assertEqual(code, 0, out + err)
            self.assertIn("steam: " + says, err)

    def bink_run(self, code, *args, library=True):
        """The made-up image, calling _BinkOpen from its initializer, with a made-up Bink library beside it, which is
        asked for in the place of the project's."""
        folder = tempfile.mkdtemp(dir=self.tmp.name)
        path = os.path.join(folder, "image")
        with open(path, "wb") as f:
            f.write(made_up.image(2, "_BinkOpen", "@loader_path/libBink2Macx64.dylib"))
        if library:
            with open(os.path.join(folder, "libBink2Macx64.dylib"), "wb") as f:
                f.write(bink_library(code))
        with unittest.mock.patch.dict(os.environ, RS_NATIVE_BINK="0"):
            return self.run_loader(path, "--init-only", "--count", *args)

    def test_the_projects_library_answers_the_games_calls_of_bink(self):
        """libRSBink.so, where the program finds it beside itself (a stand-in here); the game's own library is not even
        looked at then, but with RS_NATIVE_BINK=0."""
        folder = tempfile.mkdtemp(dir=self.tmp.name)
        source, library = os.path.join(folder, "stand-in.c"), os.path.join(self.out, "libRSBink.so")
        with open(source, "w") as f:
            f.write("void *BinkOpen(const char *name, unsigned flags) { return (void)name, (void)flags, (void *)0; }\n")
        subprocess.run([os.environ.get("CC", "cc"), "-shared", "-fPIC", "-o", library, source], check=True)
        self.addCleanup(os.remove, library)
        path = os.path.join(folder, "image")
        with open(path, "wb") as f:
            f.write(made_up.image(2, "_BinkOpen", "@loader_path/libBink2Macx64.dylib"))
        with open(os.path.join(folder, "libBink2Macx64.dylib"), "wb") as f:
            f.write(b"not a library")
        with unittest.mock.patch.dict(os.environ):
            os.environ.pop("RS_NATIVE_BINK", None)
            code, out, err = self.run_loader(path, "--init-only", "--count")
            os.environ["RS_NATIVE_BINK"] = "0"
            other, _, why = self.run_loader(path, "--bind-only")
        self.assertEqual(code, 0, out + err)
        self.assertIn("1 the project's libraries', 0 the game's Bink library's, 0 with no answer yet", out)
        self.assertRegex(out, r"\n +1  libBink2Macx64 +_BinkOpen +game +the project's library\n")
        self.assertNotIn("Bink library:", out)
        self.assertNotIn("the Bink library's imports", out)
        self.assertEqual(other, 1, why)
        self.assertIn("libBink2Macx64.dylib: not an x86-64 Mach-O", why)

    def test_the_games_bink_library_answers_the_games_calls_of_it(self):
        """Loaded where there is room, rebased (its function is called through a pointer in its data), bound as the
        image is (its own call of getpid), and its export answers the image's import."""
        code, out, err = self.bink_run(BINK_OPEN)
        self.assertEqual(code, 0, out + err)
        self.assertIn("imports: 2 (1 called): 0 the host's own, 1 the Darwin layer's, 0 the project's libraries', 1 the "
                      "game's Bink library's, 0 with no answer yet", out)
        self.assertIn("the Bink library's imports: 1 (1 called), 0 of them the image's too: 1 the host's own, 0 the "
                      "Darwin layer's, 0 with no answer yet", out)
        self.assertRegex(out, r"\n +1  libBink2Macx64 +_BinkOpen +game +the game's Bink library\n")
        self.assertRegex(out, r"\n +1  libSystem +_getpid +same +the host's own\n")
        self.assertIn("1 of 1 initializers ran", out)

    def test_without_the_bink_library_no_videos(self):
        code, out, err = self.bink_run(BINK_OPEN, library=False)
        self.assertEqual(code, 0, out + err)
        self.assertRegex(out, r"not beside the image \(.*\), so no videos: the game closes when it opens one")
        self.assertIn("0 the host's own, 2 the Darwin layer's, 0 the project's libraries', 0 the game's Bink library's", out)

    def test_a_fault_in_the_bink_library_is_placed_in_it(self):
        code, out, err = self.bink_run(b"\x0f\x0b")  # ud2
        self.assertEqual(code, 4, out + err)
        self.assertIn("(the game's Bink library)", err)
        self.assertIn("in libBink2Macx64.dylib at +0xf00", err)

    def test_a_report_that_waits_ends_the_process(self):
        """The fault report written into a pipe with no room left, which nobody reads: the alarm the handler sets
        ends the process by SIGALRM, where the report would have waited for ever."""
        folder = tempfile.mkdtemp(dir=self.tmp.name)
        path = os.path.join(folder, "image")
        with open(path, "wb") as f:
            f.write(made_up.image(2, "_BinkOpen", "@loader_path/libBink2Macx64.dylib"))
        with open(os.path.join(folder, "libBink2Macx64.dylib"), "wb") as f:
            f.write(bink_library(b"\x0f\x0b"))  # ud2
        home = os.path.join(self.tmp.name, "home0")
        os.makedirs(home, exist_ok=True)
        argv = [os.path.join(self.out, "rs-rearmed"), "--image", path, "--init-only", "--count"]
        env = dict(os.environ, RS_NATIVE_HOME=home, RS_STEAM_DATA_DIR=os.path.join(home, "steam"), RS_NATIVE_BINK="0")
        said = subprocess.run(argv, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, env=env).stderr
        before = said.index(b"[rs-rearmed] Illegal instruction")  # what comes before the report, which fits
        r, w = os.pipe()
        try:
            room = fcntl.fcntl(w, getattr(fcntl, "F_SETPIPE_SZ", 1031), 4096)
            os.set_blocking(w, False)
            os.write(w, b"x" * (room - before - 8))
            os.set_blocking(w, True)
            start = time.monotonic()
            child = subprocess.Popen(argv, stdout=subprocess.DEVNULL, stderr=w, env=env)
            os.close(w)
            w = -1
            try:
                code = child.wait(timeout=30)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait()
                self.fail("the report waited, and the process with it, for 30 s")
            self.assertEqual(code, -signal.SIGALRM)
            self.assertGreaterEqual(time.monotonic() - start, 4)
        finally:
            os.close(r)
            if w >= 0:
                os.close(w)

    def test_a_call_to_where_no_code_is_names_who_called(self):
        """A function pointer gone bad: the run stops at an address in no library, and the return address the call
        left names the caller; the frame pointers, the callers before it."""
        # push rbp; mov rbp, rsp; mov rax, 0x10; call rax; pop rbp; ret
        code, out, err = self.bink_run(b"\x55\x48\x89\xe5\x48\xb8" + struct.pack("<Q", 0x10) + b"\xff\xd0\x5d\xc3")
        self.assertEqual(code, 4, out + err)
        self.assertIn("address 0x10, at 0x10 (not the game's code)", err)
        self.assertRegex(err, r'on the thread "[^"]+"')
        self.assertRegex(err, r"\brax 10 rbx ")
        self.assertRegex(err, r"called from 0x[0-9a-f]+ \(libBink2Macx64\.dylib at \+0xf10\)")
        self.assertIn("frames: from 0x%x (the game's code)" % (made_up.TEXT + made_up.CODE + 10), err)
        # the stack as words, and the return addresses on it after a call: the Bink library's own (call rax), then,
        # past the saved rbp, the image's (call [rip + the lazy pointer])
        self.assertRegex(err, r"stack \+0x0: [0-9a-f]+ [0-9a-f]+ [0-9a-f]+ [0-9a-f]+\n")
        self.assertRegex(err, r"return address at \+0x0: 0x[0-9a-f]+ \(libBink2Macx64\.dylib at \+0xf10\)")
        self.assertIn("return address at +0x10: 0x%x (the game's code)" % (made_up.TEXT + made_up.CODE + 10), err)

    def test_bind_only_runs_nothing(self):
        code, out, err = self.run_made_up(made_up.image(2, "_NSApplicationMain"), "--bind-only")
        self.assertEqual(code, 0, out + err)
        self.assertIn("1 with no answer yet", out)
        self.assertIn("no answer yet, by class: stub 1", out)
        self.assertNotIn("initializers", out)

    def test_an_import_nothing_answers_stops_the_run_and_is_named(self):
        code, out, err = self.run_made_up(made_up.image(2, "_NSApplicationMain"), "--init-only")
        self.assertEqual(code, 3, out + err)
        self.assertIn("the game called AppKit _NSApplicationMain (stub), which has no answer yet", err)
        # the return address of the made-up initializer's call, and which initializer it was
        self.assertIn("from 0x%x, in initializer 1 of 1, at 0x%x" % (made_up.TEXT + made_up.CODE + 10,
                                                                    made_up.TEXT + made_up.CODE), err)

    def test_an_import_the_table_lacks_is_not_bound_to_the_host(self):
        """`getppid` is the host's, but no import of the game: only a `same` row gets the host's function."""
        self.assertNotIn(("libSystem", "_getppid"), census.read_table())
        code, out, err = self.run_made_up(made_up.image(1, "_getppid"), "--init-only")
        self.assertEqual(code, 3, out + err)
        self.assertIn("the game called libSystem _getppid (?)", err)

    def test_what_is_no_image_is_refused(self):
        path = os.path.join(self.tmp.name, "not-an-image")
        with open(path, "wb") as f:
            f.write(b"\x7fELF" + bytes(60))
        code, out, err = self.run_loader(path, "--init-only")
        self.assertEqual(code, 1, out + err)
        self.assertIn("not an x86-64 Mach-O", err)
        self.assertEqual(self.run_loader(os.path.join(self.tmp.name, "absent"), "--init-only")[0], 1)

    def test_the_real_images_initializers(self):
        if not os.path.exists(REAL):
            self.skipTest("no decrypted image at %s" % REAL)
        code, out, err = self.run_loader(REAL, "--init-only", "--count")
        self.assertEqual(code, 0, out + err)
        self.assertIn("3487 of 3487 initializers ran", out)
        self.assertIn("unwind tables registered", out)
        self.assertRegex(out, r"the game's code: \d+ pages, read and run only")
        called = {sym: int(n) for n, sym in re.findall(r"^ +(\d+)  \S+ +(\S+) ", out, re.M)}
        # what first_run.py counts on a Mac and on Linux
        self.assertEqual(len(called), 16, out)
        self.assertEqual((called["___cxa_atexit"], called["_pthread_mutexattr_settype"], called["__Znwm"]), (290, 34, 1))
        table = census.read_table()
        counts = re.search(r"imports: (\d+) \((\d+) called\): (\d+) the host's own", out)
        self.assertEqual((int(counts.group(1)), int(counts.group(2))),
                         (len(table), sum(1 for kind, _, _ in table.values() if kind == "call")))
        self.assertEqual(int(counts.group(3)), sum(1 for _, cls, _ in table.values() if cls == "same"))

    def test_the_games_start(self):
        """GameBootstrap, whole (the game's root, Lua, its settings, the file system, the main service), and the
        first GameFrame as far as it goes."""
        if not os.path.exists(REAL) or not GAME or not os.path.isdir(GAME):
            self.skipTest("needs the decrypted image and RS_GAME_DIR, the game's folder")
        home = os.path.join(self.tmp.name, "home")  # the port's folder for this run: its saves start empty here
        env = dict(os.environ, RS_NATIVE_HOME=home, RS_STEAM_DATA_DIR=os.path.join(home, "steam"))
        r = subprocess.run([os.path.join(self.out, "rs-rearmed"), "--image", REAL, "--boot", GAME, "--frames", "1"],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
        out, err = r.stdout.decode(), r.stderr.decode()
        self.assertIn("GameBootstrap returned: the Lua owner made, the main service made", out, out + err)
        self.assertIn("12 the project's libraries'", out)  # the Steam library answers its twelve
        # The first frame ends at the first import with no answer yet. Every import of the C library, pthreads,
        # Mach, the files and Steam has one: what stops it is the audio or display layer's, or a library's.
        self.assertEqual(r.returncode, 3, out + err)
        self.assertRegex(err, r"the game called \S+ \S+ \((shim|layer)\), which has no answer yet")

    def test_the_steam_librarys_own_tests(self):
        r = subprocess.run(["make", "-C", HERE, "OUT=" + self.out, "check-steam"], stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT)
        self.assertEqual(r.returncode, 0, r.stdout.decode())
        self.assertIn("vtables: all slots match", r.stdout.decode())
        self.assertIn("all checks passed", r.stdout.decode())


def pkg_config(*names):
    return bool(shutil.which("pkg-config")) and subprocess.run(["pkg-config", "--exists"] + list(names)).returncode == 0


@unittest.skipUnless(BUILDS and pkg_config("sdl3", "egl", "opengl"),
                     "the shell and the renderer build where SDL 3's, EGL's and OpenGL's headers are (on Bazzite: in a distrobox)")
class Picture(unittest.TestCase):
    """The renderer's libraries from shims/opengl and shims/cg, and the game in a window. These draw: they need a GPU
    or Mesa's software renderer, and no display (EGL without a window, SDL's offscreen driver)."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = os.path.join(cls.tmp.name, "out")
        r = subprocess.run(["make", "-C", HERE, "OUT=" + cls.out, "all", "gl"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if r.returncode:
            raise AssertionError("make failed:\n" + r.stdout.decode())

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_the_renderers_own_tests(self):
        """An offscreen context drawn into and read back, and the Cg library's programs on both of its backends."""
        r = subprocess.run(["make", "-C", HERE, "OUT=" + self.out, "check-gl"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        text = r.stdout.decode()
        self.assertEqual(r.returncode, 0, text)
        self.assertRegex(text, r"\d+ passed, 0 failed")
        self.assertEqual(text.count("ok (0 failures)"), 2, text)

    def test_the_game_draws_its_first_screens(self):
        if not os.path.exists(REAL) or not GAME or not os.path.isdir(GAME):
            self.skipTest("needs the decrypted image and RS_GAME_DIR, the game's folder")
        home, picture = os.path.join(self.tmp.name, "home"), os.path.join(self.tmp.name, "frame")
        env = dict(os.environ, RS_NATIVE_HOME=home, RS_STEAM_DATA_DIR=os.path.join(home, "steam"), SDL_VIDEODRIVER="offscreen", RS_AUDIO="silent")  # no window, and no sound played
        r = subprocess.run([os.path.join(self.out, "rs-rearmed"), "--image", REAL, "--run", GAME, "--frames", "300",
                            "--picture", picture, "--picture-every", "30"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
        out, err = r.stdout.decode(), r.stderr.decode()
        self.assertEqual(r.returncode, 0, out + err)
        self.assertIn("300 frames", err)
        # The first screens are dark logos on a light ground, with fades between: one of the pictures, taken every
        # half second, has both, the ground being most of it. (Which one depends on the machine's pace.)
        seen = []
        for n in range(30, 301, 30):
            with open("%s.%06d.ppm" % (picture, n), "rb") as f:
                head, size, depth, rgb = f.read().split(b"\n", 3)
            self.assertEqual((head, size, depth), (b"P6", b"1280 720", b"255"))
            self.assertEqual(len(rgb), 1280 * 720 * 3)
            pixels = [rgb[i:i + 3] for i in range(0, len(rgb), 3 * 251)]
            light = sum(1 for p in pixels if min(p) > 200) / len(pixels)
            dark = sum(1 for p in pixels if max(p) < 80) / len(pixels)
            seen.append((n, round(light, 2), round(dark, 3)))
        self.assertTrue(any(light > 0.5 and dark > 0.01 for _, light, dark in seen), seen)

    def test_a_fixed_frame_rate_and_the_windows_switches(self):
        """RS_FPS: the frames start on the shell's clock, 30 a second here, whatever the display's rate. With it
        the other switches of the installer's Picture group, which change nothing a run without a display shows
        but must not stop one: a forced window mode, the 16:9 lock, Mesa's multithreaded OpenGL."""
        if not os.path.exists(REAL) or not GAME or not os.path.isdir(GAME):
            self.skipTest("needs the decrypted image and RS_GAME_DIR, the game's folder")
        import time
        home = os.path.join(self.tmp.name, "home3")
        env = dict(os.environ, RS_NATIVE_HOME=home, RS_STEAM_DATA_DIR=os.path.join(home, "steam"), SDL_VIDEODRIVER="offscreen",
                   RS_AUDIO="silent", RS_FPS="30", RS_FULLSCREEN="0", RS_WINDOW_ANY_SHAPE="0", RS_GL_MTENGINE="1")
        start = time.monotonic()
        r = subprocess.run([os.path.join(self.out, "rs-rearmed"), "--image", REAL, "--run", GAME, "--frames", "150"],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
        took = time.monotonic() - start
        self.assertEqual(r.returncode, 0, r.stdout.decode() + r.stderr.decode())
        self.assertIn("150 frames", r.stderr.decode())
        self.assertGreater(took, 149 / 30.0 - 0.2)  # (at the display's 60 a second it is half that)

    def test_a_mod_in_the_mods_folder_is_loaded_and_its_hook_runs(self):
        """A mod is a shared library that names the game's points (runtime/rc_mod.h): the program loads those of
        the mods folder before the game starts, and the hook one asked for runs around the game's function."""
        if not os.path.exists(REAL) or not GAME or not os.path.isdir(GAME):
            self.skipTest("needs the decrypted image and RS_GAME_DIR, the game's folder")
        r = subprocess.run(["make", "-C", HERE, "OUT=" + self.out, self.out + "/test/mods/test_mod.so"],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.assertEqual(r.returncode, 0, r.stdout.decode())
        home = os.path.join(self.tmp.name, "home4")
        os.makedirs(os.path.join(home, "mods"))
        shutil.copy(os.path.join(self.out, "test", "mods", "test_mod.so"), os.path.join(home, "mods"))
        with open(os.path.join(home, "mods", "not-a-mod.txt"), "w") as f:
            f.write("left alone")
        env = dict(os.environ, RS_NATIVE_HOME=home, RS_STEAM_DATA_DIR=os.path.join(home, "steam"), SDL_VIDEODRIVER="offscreen",
                   RS_AUDIO="silent")
        argv = [os.path.join(self.out, "rs-rearmed"), "--image", REAL, "--run", GAME, "--frames", "130"]
        r = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
        err = r.stderr.decode()
        self.assertEqual(r.returncode, 0, r.stdout.decode() + err)
        self.assertIn("[rc] mod loaded: test_mod.so", err)
        self.assertIn("[test-mod] on mac-x64: game_frame hooked, the settings folder known", err)
        self.assertIn("no_such_point", err)  # the runtime says a point it has not got
        # the edit group it switches on is written into the game's code, and the game goes on as before with it
        self.assertIn("[rc] edits plain_packages: on (2)", err)
        self.assertIn("[rs-rearmed] edits plain_packages: 2 written into the game's code, 2 of them longer than their range", err)
        self.assertIn("[test-mod] edit groups on: 1; mid points hooked: 0", err)
        self.assertIn("[test-mod] 100 frames: 100 hooks before, 100 after; the provider was asked for files: yes", err)
        # a mid point's hook asked for after its constructor would never run (the points are written by then): refused
        self.assertIn("a mid point's hook added now: refused", err)
        self.assertIn("[rc] mid point seven_pp1: too late, the mid points are written", err)
        # the game's code read and run only once the start's writes are done; a constant among it written as it runs
        self.assertIn("[test-mod] the game's code: r-xp; a constant among it: rw-p, written as the game runs", err)
        # and it draws over the game's frame through the overlay API: what it reads back is what it drew, on a
        # picture of the frame as well
        picture = os.path.join(self.tmp.name, "overlay.ppm")
        r = subprocess.run(argv + ["--picture", picture, "--picture-frame", "120"], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           env=dict(env, RS_TEST_MOD_OVERLAY="1"))
        err = r.stderr.decode()
        self.assertEqual(r.returncode, 0, r.stdout.decode() + err)
        self.assertIn("[test-mod] overlay API 1: registered", err)
        self.assertRegex(err, r"\[test-mod\] overlay on a frame of \d+x\d+: the square reads ff00ffff, the image 00ff00ff")
        with open(picture, "rb") as f:
            head = f.readline(), f.readline(), f.readline()
            width = int(head[1].split()[0])
            rgb = f.read()
        at = lambda x, y: tuple(rgb[3 * (y * width + x):3 * (y * width + x) + 3])
        self.assertEqual((at(16, 16), at(44, 16)), ((255, 0, 255), (0, 255, 0)))
        r = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=dict(env, RS_LOAD_MODS="0"))
        self.assertEqual(r.returncode, 0)
        self.assertNotIn("test-mod", r.stderr.decode())  # switched off: none is loaded

    def test_every_edit_and_every_mid_point_goes_in(self):
        """Every edit of the tables is written when a mod switches its group on, the longer ones read by the program
        as the tool that made patch-edits.tsv read them, and every mid point takes a hook: by a jump, or by a
        breakpoint where patch-sites.tsv says no jump can be written. With every point hooked by a function that
        changes nothing, the game starts as it does without."""
        if not os.path.exists(REAL) or not GAME or not os.path.isdir(GAME):
            self.skipTest("needs the decrypted image and RS_GAME_DIR, the game's folder")
        r = subprocess.run(["make", "-C", HERE, "OUT=" + self.out, self.out + "/test/mods/test_mod.so"],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        self.assertEqual(r.returncode, 0, r.stdout.decode())
        home = os.path.join(self.tmp.name, "home5")
        os.makedirs(os.path.join(home, "mods"))
        shutil.copy(os.path.join(self.out, "test", "mods", "test_mod.so"), os.path.join(home, "mods"))
        with open(gen_mids.MAP, encoding="utf-8") as f:
            points = [name for name, _, _ in gen_mids.points(f.read())]
        with open(gen_mids.SITES, encoding="utf-8") as f:
            unsafe = gen_mids.unsafe_sites(f.read()) & set(points)
        edits = gen_edits.made()
        groups = sorted(set(re.findall(r'^EDIT\("(\w+)"', edits, re.M)))
        env = dict(os.environ, RS_NATIVE_HOME=home, RS_STEAM_DATA_DIR=os.path.join(home, "steam"), SDL_VIDEODRIVER="offscreen",
                   RS_AUDIO="silent", RS_TEST_MOD_MIDS=",".join(points))
        # the tables whole: the image's initializers alone, as the edits change what the game then does
        r = subprocess.run([os.path.join(self.out, "rs-rearmed"), "--image", REAL, "--init-only"], stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, env=dict(env, RS_TEST_MOD_EDITS=",".join(groups)))
        out, err = r.stdout.decode(), r.stderr.decode()
        self.assertEqual(r.returncode, 0, out + err)
        for g in groups:
            n = len(re.findall(r'^EDIT\("%s"' % g, edits, re.M))
            self.assertIn("[rs-rearmed] edits %s: %d written into the game's code" % (g, n), err)
        self.assertIn("[test-mod] edit groups on: %d; mid points hooked: %d" % (len(groups), len(points)), err)
        self.assertNotIn("left as it is", err)
        self.assertIn("mid points with a hook: %d (%d by a breakpoint)" % (len(points), len(unsafe)), out)
        # and the game's start with every mid point hooked and no edit
        r = subprocess.run([os.path.join(self.out, "rs-rearmed"), "--image", REAL, "--run", GAME, "--frames", "130"],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=dict(env, RS_TEST_MOD_EDITS=""))
        out, err = r.stdout.decode(), r.stderr.decode()
        self.assertEqual(r.returncode, 0, out + err)
        self.assertIn("mid points with a hook: %d (%d by a breakpoint)" % (len(points), len(unsafe)), out)
        reached = re.search(r"\[test-mod\] 100 frames: 100 hooks before, 100 after; .*mid points reached: (\d+)", err)
        self.assertTrue(reached, err)
        self.assertGreater(int(reached.group(1)), 0)

    def test_enter_on_the_title_screen_goes_past_the_sign_in(self):
        """The online services are replaced by the offline ones (nine game functions, patched at their entries):
        Enter on the title screen leads to the profiles, not to a sign-in dialog, and nothing reaches a network."""
        if not os.path.exists(REAL) or not GAME or not os.path.isdir(GAME):
            self.skipTest("needs the decrypted image and RS_GAME_DIR, the game's folder")
        home, picture = os.path.join(self.tmp.name, "home2"), os.path.join(self.tmp.name, "menu")
        env = dict(os.environ, RS_NATIVE_HOME=home, RS_STEAM_DATA_DIR=os.path.join(home, "steam"), SDL_VIDEODRIVER="offscreen", RS_AUDIO="silent")  # no window, and no sound played
        r = subprocess.run([os.path.join(self.out, "rs-rearmed"), "--image", REAL, "--run", GAME, "--frames", "1900",
                            "--keys", "1300:return", "--picture", picture, "--picture-every", "300"],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
        out, err = r.stdout.decode(), r.stderr.decode()
        self.assertEqual(r.returncode, 0, out + err)
        # nine functions of the online services, three of the audio module, zlib's eight, AES's four, libpng's 26,
        # libjpeg's ten, Lua's 106, the Vorbis decoder's three, Kiss FFT's three, the JSON's fourteen, two that count
        # strings, three that look for a file, the 112 busiest and the thirteen of the built-in fixes are replaced;
        # every hook point is in, and the thirty-eight mid points the fixes have hooks on, with four players on, as they
        # are by default
        self.assertIn("replaced: 316 game functions with native ones", out)
        self.assertIn("hook points: 218; mid points with a hook: 42", out)
        self.assertNotIn("left as it is", err)

        def light(frame):
            with open("%s.%06d.ppm" % (picture, frame), "rb") as f:
                rgb = f.read().split(b"\n", 3)[3]
            pixels = [rgb[i:i + 3] for i in range(0, len(rgb), 3 * 251)]
            return sum(1 for p in pixels if min(p) > 200) / len(pixels)

        # the title screen is a logo on a light ground; the profiles are a list over a room
        self.assertGreater(light(1200), 0.8)
        self.assertLess(light(1800), 0.5)
        # The intro skip of the built-in fixes (a hook before the boot service's intro tick, the game's function
        # then running from its moved first instructions): the title screen is there within ten seconds, where
        # the intro alone takes seventeen. The same picture at frame 600 as at 1200.
        self.assertAlmostEqual(light(600), light(1200), delta=0.01)


if __name__ == "__main__":
    unittest.main()
