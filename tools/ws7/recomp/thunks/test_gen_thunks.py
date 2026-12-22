#!/usr/bin/env python3
"""Tests of gen_thunks.py's two hosts: the Mac's thunks (darwin, the default) and arm64 Linux's (--host linux), whose
prototypes are the Darwin layer's own and whose calls all go through the import's slot. No game, no SDK.

  python3 -I tools/ws7/recomp/thunks/test_gen_thunks.py

The planning cases run anywhere. The Darwin layer's cases run clang (any, for arm64 Linux, on sources with no header)
and skip without one. With the decrypted image at $RC_IMAGE, capstone, and a clang that builds for arm64 Linux with
the flags of $RC_SIGS_FLAGS (--target=aarch64-linux-gnu --sysroot=DIR on another CPU), the game's thunks for arm64
Linux are made and compiled too, and what the object needs from outside is checked; otherwise those skip.
"""
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", "..", "..", ".."))
sys.path.insert(0, os.path.dirname(HERE))
from thunks import gen_thunks as G  # noqa: E402

# Prototypes as clang's AST gives them: the system's, and the Darwin layer's own function for stat$INODE64 (a long
# where the system's is an int, so which one a thunk took shows)
AST = """\
|-FunctionDecl 0x1 <a.h:1:1> col:5 open 'int (const char *, int, ...)'
| |-ParmVarDecl 0x2 <col:1> col:1 'const char *'
| `-ParmVarDecl 0x3 <col:1> col:1 'int'
|-FunctionDecl 0x4 <a.h:2:1> col:5 stat 'int (const char *, struct stat *)'
| |-ParmVarDecl 0x5 <col:1> col:1 'const char *'
| `-ParmVarDecl 0x6 <col:1> col:1 'struct stat *'
|-FunctionDecl 0x7 <a.h:3:1> col:6 dw_stat 'long (const char *, void *)'
| |-ParmVarDecl 0x8 <col:1> col:1 'const char *'
| `-ParmVarDecl 0x9 <col:1> col:1 'void *'
|-FunctionDecl 0xa <a.h:4:1> col:5 printf 'int (const char *, ...)'
| `-ParmVarDecl 0xb <col:1> col:1 'const char *'
|-FunctionDecl 0xc <a.h:5:1> col:6 NSLog 'void (id, ...)'
| `-ParmVarDecl 0xd <col:1> col:1 'id'
|-FunctionDecl 0xe <a.h:6:1> col:9 AudioObjectAddPropertyListener 'int (unsigned int, const void *, int (*)(unsigned int, unsigned int, const void *, void *), void *)'
| |-ParmVarDecl 0xf <col:1> col:1 'unsigned int'
| |-ParmVarDecl 0x10 <col:1> col:1 'const void *'
| |-ParmVarDecl 0x11 <col:1> col:1 'int (*)(unsigned int, unsigned int, const void *, void *)'
| `-ParmVarDecl 0x12 <col:1> col:1 'void *'
`-FunctionDecl 0x13 <a.h:7:1> col:5 strlen 'unsigned long (const char *)'
  `-ParmVarDecl 0x14 <col:1> col:1 'const char *'
"""

SLOT = 0x1017e8000


def gen(host):
    g = G.Gen(None, host=host)
    g.P.add_ast(AST.splitlines(), "test")
    if host == "linux":  # (what load_protos_linux does with the layer's DW_FUNCTION("_stat$INODE64", dw_stat))
        g.P.funcs["stat$INODE64"] = dict(g.P.funcs["dw_stat"])
    return g


def emitted(g, syms):
    """The C text of thunks for SYMS, one slot each."""
    for i, sym in enumerate(syms):
        cat, reason, body = g.plan(SLOT + 8 * i, sym, "")
        g.thunks.append((SLOT + 8 * i, sym, body))
    with tempfile.TemporaryDirectory() as d:
        g.emit(os.path.join(d, "t.c"))
        with open(os.path.join(d, "t.c")) as f:
            return f.read()


class Plan(unittest.TestCase):
    def test_files_darwin(self):
        # the Mac: the runtime's file functions, by their Mach-O names
        g = gen("darwin")
        text = emitted(g, ["_open", "_stat$INODE64"])
        self.assertIn('__asm__("_rc_file_open")', text)
        self.assertIn('__asm__("_rc_file_stat")', text)
        self.assertNotIn("rc_imp(", text)

    def test_files_linux(self):
        # Linux: the slot, whose Darwin-layer function converts and calls rc_file_* itself; the layer's prototype
        g = gen("linux")
        cat, _, body = g.plan(SLOT, "_open", "")
        self.assertEqual(cat, "variadic")
        self.assertIn('rc_imp(0x%xull, "open")' % SLOT, "\n".join(body))
        cat, _, body = g.plan(SLOT, "_stat$INODE64", "")
        self.assertEqual(cat, "typed")
        self.assertIn('((int64_t (*)(void *, void *))rc_imp(0x%xull, "stat$INODE64"))' % SLOT, "\n".join(body))
        text = emitted(gen("linux"), ["_open", "_stat$INODE64"])
        self.assertNotIn("rc_file_", text)
        self.assertNotIn("__asm__", text)

    def test_formats(self):
        # the printf family's v-function, by each object format's name
        self.assertIn('__asm__("_vprintf")', emitted(gen("darwin"), ["_printf"]))
        text = emitted(gen("linux"), ["_printf"])
        self.assertIn('__asm__("vprintf")', text)
        self.assertNotIn('__asm__("_', text)

    def test_no_linux_function(self):
        # NSLog (no NSLogv) and the struct-returning send (rc_objc.c): the Mac's own, Linux's universal
        g = gen("darwin")
        self.assertEqual(g.plan(SLOT, "_NSLog", "")[0], "variadic")
        self.assertEqual(g.plan(SLOT, "_objc_msgSend_stret", ""), ("special", "", ["rc_objc_msgsend_stret(c);"]))
        g = gen("linux")
        for sym in ("_NSLog", "_objc_msgSend_stret", "_objc_msgSendSuper2_stret"):
            cat, _, body = g.plan(SLOT, sym, "")
            self.assertEqual(cat, "universal", sym)
            self.assertTrue(body[0].startswith("rc_native_generic(c, rc_imp("), sym)
        text = emitted(gen("linux"), ["_NSLog", "_objc_msgSend_stret"])
        self.assertNotIn("NSLogv", text)
        self.assertNotIn("rc_objc", text)

    def test_callback(self):
        # the listener: a trampoline for the proc, the audio module's hook weak on both formats
        for host, weak in (("darwin", "__attribute__((weak_import))"), ("linux", "__attribute__((weak))")):
            text = emitted(gen(host), ["_AudioObjectAddPropertyListener"])
            self.assertIn("void *a2 = rc_tramp_get(rc_arg_i(&ar));", text, host)
            self.assertIn("rs_audio_listen(uint32_t, const void *, void *, void *, int) " + weak + ";", text, host)
        self.assertNotIn("weak_import", emitted(gen("linux"), ["_AudioObjectAddPropertyListener"]))

    def test_the_library_beside_the_image(self):
        # RAD's Bink: translated on Linux, so its slot holds a guest function or a native one; the shim's on the Mac
        g = gen("linux")
        self.assertEqual(g.plan(SLOT, "_BinkWait", "libBink2Macx64"),
                         ("library", "a function of a library translated beside the image",
                          ["rc_slot_call(c, 0x%xull);" % SLOT]))
        self.assertNotEqual(gen("darwin").plan(SLOT, "_BinkWait", "libBink2Macx64")[0], "library")
        self.assertNotIn("rc_slot_call", emitted(gen("linux"), ["_strlen"]))
        g.thunks.append((SLOT, "_BinkWait", ["rc_slot_call(c, 0x%xull);" % SLOT]))
        self.assertIn("void rc_slot_call(rc_ctx *c, uint64_t slot);", emitted(g, ["_strlen"]))

    def test_the_librarys_own_thunks(self):
        # the same thunks, without the table of the imports by address: the image's file has that
        text = emitted(gen("linux"), ["_strlen"])
        g = gen("linux")
        g.library = True
        own = emitted(g, ["_strlen"])
        self.assertIn("rc_fn rc_import_thunk(uint64_t host)", text)
        self.assertNotIn("rc_imp", own.replace("rc_imp(", ""))
        self.assertTrue(text.startswith(own[:-1]))

    def test_same(self):
        # what neither host routes: the slot, and the same thunk
        for host in ("darwin", "linux"):
            cat, _, body = gen(host).plan(SLOT, "_strlen", "")
            self.assertEqual(cat, "typed")
            self.assertIn('((uint64_t (*)(void *))rc_imp(0x%xull, "strlen"))(a0)' % SLOT, "\n".join(body))


class Pairs(unittest.TestCase):
    def test_layer(self):
        # the Darwin layer's registrations, read from its sources
        pairs = G.dw_pairs()
        flat = {sym: fn for ps in pairs.values() for sym, fn in ps}
        self.assertGreater(len(flat), 100)
        self.assertEqual(sum(len(ps) for ps in pairs.values()), len(flat), "a symbol registered twice")
        self.assertEqual(flat.get("_open"), "dw_open")
        self.assertEqual(flat.get("_stat$INODE64"), "dw_stat")
        self.assertTrue(all(s.startswith("_") for s in flat))
        self.assertIn(os.path.join(ROOT, "linux", "darwin", "dw_file.c"), pairs)


# Two sources of a made-up Darwin layer, with no header: the same static name in each, for another symbol
LAYER_A = """\
#define DW_FUNCTION(symbol, fn) static struct { const char *s; void *at; } dw_function_##fn = {symbol, (void *)(fn)}
typedef float dw_v4f __attribute__((vector_size(16)));
typedef struct { long location, length; } cf_range;
typedef int (*listener_proc)(unsigned, unsigned, const void *, void *);
dw_v4f dw_vcosf(dw_v4f x) { return x; }
DW_FUNCTION("_vcosf", dw_vcosf);
long dw_stat(const char *path, void *st) { return 0; }
DW_FUNCTION("_stat$INODE64", dw_stat);
int dw_listen(unsigned obj, const void *a, listener_proc proc, void *client) { return 0; }
DW_FUNCTION("_AudioObjectAddPropertyListener", dw_listen);
long dw_get_bytes(const void *s, cf_range range) { return 0; }
DW_FUNCTION("_CFStringGetBytes", dw_get_bytes);
static long size_of(void) { return 0; }
DW_FUNCTION("_a_size", size_of);
"""
LAYER_B = """\
#define DW_FUNCTION(symbol, fn) static struct { const char *s; void *at; } dw_function_##fn = {symbol, (void *)(fn)}
static double size_of(double x) { return x; }
DW_FUNCTION("_b_size", size_of);
"""


def clang_ok(flags):
    clang = shlex.split(os.environ.get("RC_SIGS_CLANG") or "clang")
    if not shutil.which(clang[0]):
        return "no " + clang[0]
    r = subprocess.run(clang + flags + ["-fsyntax-only", "-x", "c", "-"], input="int x;", capture_output=True,
                       text=True)
    if r.returncode:
        return "clang for %s: %s" % (" ".join(flags), (r.stderr.strip() or "?").splitlines()[0])
    return None


CXX_IMPORT = "__ZNKSt9basic_iosIcSt11char_traitsIcEE5widenEc"


class Layer(unittest.TestCase):
    """load_protos_linux on a made-up layer: each symbol its own function's prototype, file by file."""

    def setUp(self):
        why = clang_ok(["--target=aarch64-linux-gnu"])
        if why:
            self.skipTest(why)
        self.tmp = tempfile.TemporaryDirectory()
        layer = os.path.join(self.tmp.name, "linux", "darwin")
        os.makedirs(layer)
        for name, text in (("a.c", LAYER_A), ("b.c", LAYER_B)):
            with open(os.path.join(layer, name), "w") as f:
                f.write(text)
        with open(os.path.join(self.tmp.name, "linux", "darwin-imports.tsv"), "w") as f:
            f.write("# library, symbol, kind, class, how\nlibstdc++\t%s\tcall\tsame\tx\n" % CXX_IMPORT)
        self.g = G.Gen(None, root=self.tmp.name, host="linux", clang_flags=["--target=aarch64-linux-gnu"])
        self.g.load_protos()  # (hdr_linux.c's and protos_extra.c's errors, with no sysroot, are not fatal)

    def tearDown(self):
        self.tmp.cleanup()

    def kinds(self, name):
        p = self.g.P.proto(name)
        return self.g.P.classify(p["ret"]), [self.g.P.classify(t) for t in p["params"]]

    def test_found(self):
        self.assertEqual(self.g.dw_missing, [])
        self.assertEqual(len(self.g.dw_found), 6)

    def test_vector(self):
        # vcosf: a vector in and out (typed, not the universal thunk, which would pass only the low half)
        self.assertEqual(self.kinds("vcosf"), (dict(kind="vec128"), [dict(kind="vec128")]))
        self.assertEqual(self.g.plan(SLOT, "_vcosf", "")[0], "typed")

    def test_decorated(self):
        ret, params = self.kinds("stat$INODE64")
        self.assertEqual(ret, dict(kind="int", bits=64, signed=True))

    def test_callback(self):
        ret, params = self.kinds("AudioObjectAddPropertyListener")
        self.assertEqual([k["kind"] for k in params], ["int", "ptr", "fnptr", "ptr"])

    def test_record(self):
        ret, params = self.kinds("CFStringGetBytes")
        self.assertEqual((params[1]["kind"], params[1]["size"]), ("agg", 16))

    def test_static_per_file(self):
        self.assertEqual(self.kinds("a_size")[0], dict(kind="int", bits=64, signed=True))
        self.assertEqual(self.kinds("b_size"), (dict(kind="f64"), [dict(kind="f64")]))

    def from_file(self):
        """A Gen with the prototypes of the file this one writes (--write-protos, then --protos)."""
        if not shutil.which("c++filt"):
            self.skipTest("no c++filt")
        path = os.path.join(self.tmp.name, "protos.json")
        self.g.save_protos(path)
        g = G.Gen(None, root=self.tmp.name, host="linux", clang_flags=["--no-such-flag"])
        g.P.clang = ["no-such-clang"]  # (nothing is run: what the AST runs found is the file's)
        self.assertEqual(g.load_protos_file(path), [])
        return g

    def test_file_same_plans(self):
        g = self.from_file()
        self.assertEqual((g.dw_found, g.dw_missing), (self.g.dw_found, self.g.dw_missing))
        for sym in ("_vcosf", "_stat$INODE64", "_AudioObjectAddPropertyListener", "_CFStringGetBytes", "_a_size",
                    "_b_size", "_printf", "_NSLog"):
            self.assertEqual(g.plan(SLOT, sym, ""), self.g.plan(SLOT, sym, ""), sym)
        self.assertEqual(g.aggs, self.g.aggs)

    def test_file_demangles(self):
        g = self.from_file()
        here = self.g.demangle([CXX_IMPORT[1:]])  # (as this PC's c++filt has it: "> >" is binutils', ">>" the Mac's)
        self.assertTrue(here[0].endswith("::widen(char) const"), here)
        old = os.environ["PATH"]
        os.environ["PATH"] = self.tmp.name  # (no c++filt: the file's names)
        try:
            self.assertEqual(g.demangle([CXX_IMPORT[1:]]), here)
        finally:
            os.environ["PATH"] = old

    def test_file_other_host(self):
        g = self.from_file()
        with self.assertRaises(SystemExit):
            G.Gen(None, root=self.tmp.name, host="darwin").load_protos_file(os.path.join(self.tmp.name, "protos.json"))


IMAGE = os.environ.get("RC_IMAGE")
# What the thunks' object takes from outside besides the runtime (rc_*) and the translation (F_*, its own I_*): the
# printf family's v-functions the game's formats go to, the pthread_create hook's attributes and the import table's
# lock (the C library), each a strong reference; the built-in fixes' and the audio module's hooks, each weak. The
# compiler's memcpy and memset may come too.
LIBC = {"vprintf", "vfprintf", "vsprintf", "vsnprintf", "vasprintf", "vsscanf", "__vsprintf_chk",
        "pthread_attr_init", "pthread_attr_getstacksize", "pthread_attr_setstacksize", "pthread_once"}
COMPILER = {"memcpy", "memset"}


@unittest.skipUnless(IMAGE and os.path.isfile(IMAGE), "no decrypted image at $RC_IMAGE")
class Image(unittest.TestCase):
    """The game's thunks for arm64 Linux: made, compiled, and what they refer to."""

    @classmethod
    def setUpClass(cls):
        try:
            import capstone  # noqa: F401
        except ImportError:
            raise unittest.SkipTest("no capstone")
        flags = shlex.split(os.environ.get("RC_SIGS_FLAGS", ""))
        if not any(f.startswith("--target=aarch64") for f in flags) and os.uname().machine != "aarch64":
            raise unittest.SkipTest("no arm64 Linux target in $RC_SIGS_FLAGS")
        why = clang_ok(flags + ["-include", "stdio.h"])
        if why:
            raise unittest.SkipTest(why)
        cls.tmp = tempfile.TemporaryDirectory()
        c, rep = os.path.join(cls.tmp.name, "thunks.c"), os.path.join(cls.tmp.name, "thunks.json")
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "gen_thunks.py"), IMAGE, c, "--host", "linux",
                            "--report", rep], capture_output=True, text=True)
        if r.returncode:
            raise AssertionError(r.stdout + r.stderr)
        cls.log = r.stderr
        with open(c) as f:
            cls.text = f.read()
        with open(rep) as f:
            cls.rep = json.load(f)
        o = os.path.join(cls.tmp.name, "thunks.o")
        clang = shlex.split(os.environ.get("RC_SIGS_CLANG") or "clang")
        r = subprocess.run(clang + flags + ["-fsigned-char", "-O0", "-w", "-DRC_ABI_TRUST", "-I",
                                            os.path.join(ROOT, "tools", "ws7", "recomp", "runtime"), "-c", c, "-o", o],
                           capture_output=True, text=True)
        if r.returncode:
            raise AssertionError(r.stderr[:3000])
        nm = shutil.which("llvm-nm") or "nm"
        cls.undef = [l.split() for l in subprocess.run([nm, "-u", o], capture_output=True, text=True,
                                                         check=True).stdout.splitlines() if l.strip()]

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_layer(self):
        self.assertIn("[gen_thunks] the Darwin layer: ", self.log)
        self.assertNotIn(", none for", self.log)  # every DW_FUNCTION has a prototype

    def test_protos_file(self):
        # the prototypes written to a file (the AppImage's build) and read back (the player's PC): the same thunks
        protos, c2 = os.path.join(self.tmp.name, "protos.json"), os.path.join(self.tmp.name, "thunks2.c")
        flags = os.environ.get("RC_SIGS_FLAGS", "")
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "gen_thunks.py"), "--host", "linux",
                            "--clang-flags", flags, "--write-protos", protos], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "gen_thunks.py"), IMAGE, c2, "--host", "linux",
                            "--protos", protos], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        with open(c2) as f:
            self.assertEqual(f.read(), self.text)

    def test_categories(self):
        by = {e["sym"]: e for e in self.rep["entries"]}
        for sym in ("_vcosf", "_vpowf", "_strlen", "_stat$INODE64", "_CFStringGetBytes", "___sincosf_stret"):
            self.assertEqual(by[sym]["category"], "typed", sym)
        for sym in ("_NSLog", "_objc_msgSend_stret"):
            self.assertEqual(by[sym]["category"], "universal", sym)
        # what is left untyped has no Linux function: the import table's stub rows
        stub = set()
        with open(os.path.join(ROOT, "linux", "darwin-imports.tsv")) as f:
            for line in f:
                p = line.rstrip("\n").split("\t")
                if len(p) >= 4 and p[3] == "stub":
                    stub.add(p[1])
        self.assertEqual({r["sym"] for r in self.rep["universal"]} - stub, set())

    def test_listeners(self):
        # each I_ thunk of these wraps its proc argument (the third, the second) in a trampoline
        for sym, arg in (("_AudioObjectAddPropertyListener", 2), ("_AudioObjectRemovePropertyListener", 2),
                         ("_AudioDeviceCreateIOProcID", 1)):
            m = re.search(r"// %s\nvoid I_\w+\(rc_ctx \*c\) \{\n(.*?)\n\}" % re.escape(sym), self.text, re.S)
            self.assertIsNotNone(m, sym)
            self.assertIn("void *a%d = rc_tramp_get(rc_arg_i(&ar));" % arg, m.group(1), sym)

    def test_routes(self):
        self.assertNotIn("rc_file_", self.text)
        # (glibc's own names may begin with one: __vsprintf_chk)
        self.assertEqual(re.findall(r'__asm__\("_(?:rc_|v|select)\w*"\)', self.text), [])
        self.assertNotIn("weak_import", self.text)

    def test_undefined(self):
        names = {u[-1] for u in self.undef}
        self.assertEqual([n for n in names if re.match(r"^_rc_|^_v|^_select", n)], [])
        weak = {u[-1] for u in self.undef if u[0] in ("w", "v")}
        self.assertEqual({n for n in weak if not n.startswith(("rs_audio_", "rs_mods_"))}, set())
        strong = {n for n in names - weak if not n.startswith(("F_", "I_", "rc_"))}
        self.assertEqual(strong - COMPILER, LIBC)


if __name__ == "__main__":
    unittest.main()
