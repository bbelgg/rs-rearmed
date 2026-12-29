#!/usr/bin/env python3
"""linux/install/lp_build_linux.py: Learn & Play's build on Linux, without the game and without compiling: the copy of
the build's tools, the choice of the compiler and the download of the pinned one (from a small archive made here),
the link's command, the install in a scratch home, the update's decision and the cleaning. Runs anywhere; the probe
of a real compiler only on x86-64 and arm64 Linux.

    python3 linux/install/test_lp_build_linux.py
"""
import hashlib
import io
import json
import os
import platform
import shutil
import struct
import sys
import tarfile
import tempfile
import types
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import lp_build_linux as lbl  # noqa: E402

ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))


def write(path, data=b"x"):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb" if isinstance(data, bytes) else "w") as f:
        f.write(data)
    return path


def pe_at(base):
    """As much of a PE32 as says it is at base already."""
    d = bytearray(0x80)
    struct.pack_into("<I", d, 0x3c, 0x40)
    struct.pack_into("<I", d, 0x40 + 24 + 28, base)
    return bytes(d)


def fake_host(top):
    """--host as the AppImage's usr/lib/rs-rearmed/learn-play is, in its folder of libraries."""
    for f in ("learn-play/lp-host.o", "learn-play/lp-crt.o", "learn-play/lp-link.sh",
              "learn-play/sysroot/usr/include/string.h", "libRSOpenGL.so", "libSDL3.so.0"):
        write(os.path.join(top, f), f.encode())
    return os.path.join(top, "learn-play")


class Ok:
    returncode = 0
    stdout = stderr = ""


class Tmp(unittest.TestCase):
    def setUp(self):
        self.top = tempfile.mkdtemp(prefix="lp-build-test-")
        self.addCleanup(shutil.rmtree, self.top, True)
        env = mock.patch.dict(os.environ, {})
        env.start()
        self.addCleanup(env.stop)
        for k in ("LP_CC", "LP_AR", "LP_KEEP_BUILD", "LP_MSCRT", "LP_BUILD_D3DX", "LP_BUILD_BINK"):
            os.environ.pop(k, None)


class TheKit(Tmp):
    def test_the_kit_is_complete_and_copied_once(self):
        files = lbl.kit_files()
        for f in ("win-x86/install/lp_build.py", "tools/ws7/recomp/build/gen_image_pe.py",
                  "tools/ws7/recomp/runtime/rc32_gen.h", "tools/targets/names/hooks.list",
                  "tools/targets/names/overrides/win32.list", "tools/targets/win-x86/target.toml",
                  "tools/targets/mac-x64/target.toml", "tools/ws7/vtables/macho.py", "VERSION"):
            self.assertIn(f, files)
        dest = os.path.join(self.top, "kit")
        h = lbl.copy_kit(dest)
        self.assertEqual(h, lbl.kit_hash())
        self.assertEqual(h, lbl.kit_hash(dest))
        stray = write(os.path.join(dest, "tools", "old.py"))
        f = os.path.join(dest, "VERSION")
        t = os.stat(f).st_mtime_ns
        lbl.copy_kit(dest)
        self.assertFalse(os.path.exists(stray))
        self.assertEqual(os.stat(f).st_mtime_ns, t)  # the same file is not written again

    def test_the_appimages_kit_leaves_the_rest_of_its_folder(self):
        share = os.path.join(self.top, "share")
        mine = write(os.path.join(share, "rs_install.py"))
        lbl.copy_kit(share, prune=False)
        self.assertTrue(os.path.isfile(mine))
        self.assertTrue(os.path.isfile(os.path.join(share, "tools", "ws7", "recomp", "build", "gen_image_pe.py")))

    def test_headers_the_compiler_has_the_same_of_stay_the_last_builds(self):
        # an update: the tools are this version's, the runtime's headers only when the compiler sees them change. The
        # libraries with no record of the headers they were made with are given one
        kit, work = os.path.join(self.top, "work", "kit"), os.path.join(self.top, "work")
        lbl.copy_kit(kit)
        now = {n: open(os.path.join(ROOT, lbl.HEADERS, n)).read() for n in os.listdir(os.path.join(ROOT, lbl.HEADERS))
               if n.endswith(".h")}
        old = dict(now, **{"rc_sse.h": now["rc_sse.h"] + "// a line more\n", "gone.h": "// not in this version\n"})

        def before():
            shutil.rmtree(os.path.join(kit, lbl.HEADERS))
            for n, t in old.items():
                write(os.path.join(kit, lbl.HEADERS, n), t)
            write(os.path.join(kit, "VERSION"), "1.0.0\n")

        def there():
            d = os.path.join(kit, lbl.HEADERS)
            return {n: open(os.path.join(d, n)).read() for n in os.listdir(d)}

        libs = [write(os.path.join(work, d, "obj", "libgame_rc.a"))
                for d in ("game", "modules/a", "modules/b", "modules/c")]
        for lib in libs[:3]:
            write(lib + ".key", "k")
        write(libs[2] + ".made", "{}")
        lpb = types.SimpleNamespace(runtime_headers=lambda d: {n: open(os.path.join(d, n)).read() for n in os.listdir(d)
                                                               if n.endswith(".h")})
        before()
        lbl.copy_kit(kit, headers=False)
        self.assertEqual(there(), old)
        self.assertEqual(open(os.path.join(kit, "VERSION")).read(), open(os.path.join(ROOT, "VERSION")).read())
        lpb.headers_changed = mock.Mock(return_value=set())
        lbl.kit_headers(kit, lpb, work=work, cc="cc")
        lpb.headers_changed.assert_called_once_with(old, now, cc="cc")
        self.assertEqual(there(), old)
        self.assertFalse(os.path.exists(libs[0] + ".made"))
        for changed in ({"rc_addps"}, None):
            before()
            lbl.copy_kit(kit, headers=False)
            lpb.headers_changed = mock.Mock(return_value=changed)
            lbl.kit_headers(kit, lpb, work=work)
            self.assertEqual(there(), now)
            self.assertEqual(lbl.kit_hash(kit), lbl.kit_hash())
        self.assertEqual(lbl.read_json(libs[0] + ".made"), {"headers": old})
        self.assertEqual(lbl.read_json(libs[1] + ".made"), {"headers": old})
        self.assertEqual(lbl.read_json(libs[2] + ".made"), {})          # its own record
        self.assertFalse(os.path.exists(libs[3] + ".made"))             # a build that was stopped
        lpb.headers_changed = mock.Mock(side_effect=AssertionError)     # the same: not asked
        lbl.kit_headers(kit, lpb, work=work)
        shutil.rmtree(kit)
        lbl.copy_kit(kit, headers=False)                                # the first build: all of them
        self.assertEqual(lbl.kit_hash(kit), lbl.kit_hash())

    def test_the_main_kit_command(self):
        share = os.path.join(self.top, "share")
        self.assertEqual(lbl.main(["kit", share]), 0)
        self.assertTrue(os.path.isfile(os.path.join(share, "win-x86", "install", "lp_build.py")))


class TheCompiler(Tmp):
    def setUp(self):
        super().setUp()
        self.work = os.path.join(self.top, "work")
        os.makedirs(self.work)
        self.tools = os.path.join(self.top, "home", "learn-play", "tools")
        self.host = fake_host(os.path.join(self.top, "program"))
        self.tried = []
        flag = mock.patch.object(lbl, "CHAR_FLAG", "")  # (an x86-64 PC's; an arm64 one's: test_on_arm64_...)
        flag.start()
        self.addCleanup(flag.stop)

    def choose(self, have, works, **kw):
        def probe(cc, ar, run=None):
            self.tried.append(cc.split()[0])
            return None if any(w in cc for w in works) else "it failed"
        with mock.patch.object(lbl, "which", lambda n: "/usr/bin/" + n if n in have else None), \
                mock.patch.object(lbl, "probe", probe):
            return lbl.choose_compiler(self.work, self.tools, self.host, **kw)

    def test_clang_first(self):
        c = self.choose({"clang", "gcc", "ar"}, {"clang", "gcc"})
        self.assertEqual((c.kind, c.cc, c.ar), ("clang", "clang", "ar"))
        self.assertEqual(lbl.read_json(os.path.join(self.work, "compiler.json"))["kind"], "clang")

    def test_gcc_when_clang_does_not_build(self):
        c = self.choose({"clang", "gcc", "ar"}, {"gcc"})
        self.assertEqual((c.kind, c.cc), ("gcc", "gcc"))
        self.assertEqual(self.tried, ["clang", "gcc"])

    def test_cc_when_there_is_no_gcc(self):
        self.assertEqual(self.choose({"cc", "ar"}, {"cc"}).cc, "cc")

    def test_clang_with_llvm_ar_when_there_is_no_ar(self):
        self.assertEqual(self.choose({"clang", "llvm-ar"}, {"clang"}).ar, "llvm-ar")

    def test_the_recorded_one_while_it_works(self):
        lbl.write_json(os.path.join(self.work, "compiler.json"), {"kind": "gcc", "cc": "gcc", "ar": "ar"})
        self.assertEqual(self.choose({"clang", "gcc", "ar"}, {"clang", "gcc"}).cc, "gcc")
        self.assertEqual(self.tried, ["gcc"])

    def test_lp_cc_alone(self):
        os.environ["LP_CC"], os.environ["LP_AR"] = "my-cc -O1", "my-ar"
        c = self.choose({"clang", "gcc"}, {"my-cc"})
        self.assertEqual((c.kind, c.cc, c.ar), ("own", "my-cc -O1", "my-ar"))
        with self.assertRaises(lbl.BuildError):
            self.choose({"clang"}, {"clang"})

    def test_a_cross_compilers_try_ends_at_the_link(self):
        ran = []

        def run(argv, **kw):
            ran.append(argv)
            return Ok()
        self.assertIsNone(lbl.probe_cross("ndk-clang --target=aarch64-linux-android30", "llvm-ar", run))
        self.assertEqual([a[0] for a in ran], ["ndk-clang", "llvm-ar", "ndk-clang", "ndk-clang"])
        self.assertIn("-pie", ran[-1])
        self.assertFalse(any("asound" in x or "stdc++" in x for a in ran for x in a))
        os.environ["LP_CC"], os.environ["LP_AR"] = "ndk-clang", "llvm-ar"
        c = lbl.choose_compiler(self.work, self.tools, self.host, run=run, tester=lbl.probe_cross)
        self.assertEqual((c.kind, c.cc), ("own", "ndk-clang"))

    def test_on_arm64_each_compiler_is_told_char_is_signed(self):
        with mock.patch.object(lbl, "CHAR_FLAG", " -fsigned-char"):
            self.assertEqual(self.choose({"clang", "gcc", "ar"}, {"clang"}).cc, "clang -fsigned-char")
            self.assertEqual(self.choose({"gcc", "ar"}, {"gcc"}).cc, "gcc -fsigned-char")
            os.environ["LP_CC"] = "my-cc"
            self.assertEqual(self.choose(set(), {"my-cc"}).cc, "my-cc -fsigned-char")
            del os.environ["LP_CC"]
            c = self.choose(set(), {"llvm-"}, fetch=True, fetcher=self.fetched)
            self.assertEqual(c.kind, "pinned")
            self.assertTrue(c.cc.endswith(" -fuse-ld=lld -fsigned-char"))

    def test_the_pinned_compiler_for_each_architecture(self):
        x86, arm = lbl.PINNED_CLANGS["x86_64"], lbl.PINNED_CLANGS["aarch64"]
        self.assertIn("Linux-X64", x86["url"])
        self.assertIn("Linux-ARM64", arm["url"])
        for k in ("version", "files", "dirs", "links"):
            self.assertEqual(x86[k], arm[k])
        self.assertIs(lbl.PINNED_CLANG, lbl.PINNED_CLANGS["aarch64" if platform.machine() == "aarch64" else "x86_64"])

    def test_none_without_the_download_says_so(self):
        with self.assertRaises(lbl.BuildError) as e:
            self.choose({"gcc", "ar"}, set())
        self.assertIn("downloads one", str(e.exception))

    def fetched(self, dest, progress, say):
        for f in ("bin/clang-23", "bin/lld", "bin/llvm-ar"):
            write(os.path.join(dest, f))
        write(os.path.join(dest, ".complete"))
        self.fetches = getattr(self, "fetches", 0) + 1

    def test_the_pinned_one_downloaded_with_the_sysroot(self):
        c = self.choose(set(), {"llvm-"}, fetch=True, fetcher=self.fetched)
        self.assertEqual(c.kind, "pinned")
        sysroot = os.path.join(self.tools, "sysroot")
        self.assertEqual(c.cc, "%s --sysroot=%s -fuse-ld=lld" % (
            os.path.join(self.tools, "llvm-" + lbl.PINNED_CLANG["version"], "bin", "clang"), sysroot))
        self.assertTrue(c.ar.endswith("/bin/llvm-ar"))
        self.assertTrue(os.path.isfile(os.path.join(sysroot, "usr", "include", "string.h")))
        # once: the next run finds it, and takes the recorded one
        self.assertEqual(self.choose({"gcc"}, {"llvm-"}, fetch=True, fetcher=self.fetched).kind, "pinned")
        self.assertEqual(self.fetches, 1)

    def test_no_download_for_an_appimage_without_the_sysroot(self):
        shutil.rmtree(os.path.join(self.host, "sysroot"))  # built without LP_SYSROOT=1
        with self.assertRaises(lbl.BuildError) as e:
            self.choose(set(), {"llvm-"}, fetch=True, fetcher=self.fetched)
        self.assertTrue(str(e.exception).startswith("No compiler found. Install clang or gcc with"))
        with self.assertRaises(lbl.BuildError) as e:
            self.choose({"gcc", "ar"}, set())  # (at a relink too: it promises no download)
        self.assertIn("The compiler on this PC can't build Learn & Play's code (the log says why)", str(e.exception))
        self.assertFalse(hasattr(self, "fetches"))

    def test_asked_before_the_games_download(self):
        """compiler_problem: nothing kept, nothing downloaded; none is needed where the build brings its own."""
        def problem(have, works):
            with mock.patch.object(lbl, "which", lambda n: "/usr/bin/" + n if n in have else None), \
                    mock.patch.object(lbl, "probe", lambda cc, ar, run: None if cc in works else "it failed"):
                return lbl.compiler_problem(self.tools, self.host, said.append)
        said = []
        self.assertIsNone(problem(set(), set()))  # (the sysroot is there: the build downloads a compiler)
        shutil.rmtree(os.path.join(self.host, "sysroot"))
        self.assertIsNone(problem({"gcc"}, {"gcc"}))
        self.assertIn("No compiler found", problem(set(), set()))
        self.assertEqual(said, [])
        self.assertIn("can't build Learn & Play's code", problem({"gcc"}, set()))
        self.assertEqual(said, ["  the system's gcc: gcc does not build Learn & Play's code: it failed"])
        self.assertEqual(os.listdir(self.work), [])

    def test_the_sysroot_is_copied_again_when_the_appimages_differs(self):
        dest = os.path.join(self.top, "sr")
        src = os.path.join(self.host, "sysroot")
        lbl.stage_sysroot(src, dest)
        write(os.path.join(src, "usr", "include", "math.h"))
        lbl.stage_sysroot(src, dest)
        self.assertTrue(os.path.isfile(os.path.join(dest, "usr", "include", "math.h")))

    @unittest.skipUnless(sys.platform.startswith("linux") and platform.machine() in ("x86_64", "aarch64"),
                         "x86-64 or arm64 Linux")
    def test_the_systems_compiler_builds_the_probe(self):
        cc = shutil.which("clang") or shutil.which("gcc") or shutil.which("cc")
        if not cc:
            self.skipTest("no compiler on this system")
        cc += lbl.CHAR_FLAG
        self.assertIsNone(lbl.probe(cc, lbl.ar_for(cc)))
        self.assertIsNotNone(lbl.probe(cc + " -no-such-option", lbl.ar_for(cc)))


class TheDownload(Tmp):
    def archive(self, files, top="LLVM-23.1.8-Linux-X64"):
        buf = io.BytesIO()
        with tarfile.open(fileobj=buf, mode="w:xz") as tf:
            for name, data in files.items():
                ti = tarfile.TarInfo(top + "/" + name)
                ti.size, ti.mode = len(data), 0o755 if name.startswith("bin/") else 0o644
                tf.addfile(ti, io.BytesIO(data))
        path = write(os.path.join(self.top, "srv", "llvm.tar.xz"), buf.getvalue())
        data = buf.getvalue()
        return dict(lbl.PINNED_CLANG, url="file://" + path, sha256=hashlib.sha256(data).hexdigest(), size=len(data))

    FILES = {"bin/clang-23": b"clang", "bin/lld": b"lld", "bin/llvm-ar": b"ar", "bin/opt": b"not this",
             "lib/clang/23/include/emmintrin.h": b"sse2", "lib/libLLVM.a": b"not this either",
             "../escape": b"nor this"}

    def test_the_files_the_build_runs_and_no_more(self):
        spec = self.archive(self.FILES)
        dest = os.path.join(self.top, "compiler", "llvm-23.1.8")
        seen = []
        lbl.fetch_clang(dest, lambda f, label: seen.append(f), spec=spec)
        got = sorted(os.path.relpath(os.path.join(d, n), dest) for d, _, ns in os.walk(dest) for n in ns)
        self.assertEqual(got, [".complete", "bin/clang", "bin/clang-23", "bin/ld.lld", "bin/lld", "bin/llvm-ar",
                               "lib/clang/23/include/emmintrin.h"])
        self.assertEqual(os.readlink(os.path.join(dest, "bin", "clang")), "clang-23")
        self.assertTrue(os.access(os.path.join(dest, "bin", "clang-23"), os.X_OK))
        self.assertFalse(os.path.exists(os.path.join(self.top, "compiler", "llvm.tar.xz.part")))
        self.assertEqual(seen[-1], 1.0)

    def test_a_partial_download_is_finished(self):
        spec = self.archive(self.FILES)
        part = os.path.join(self.top, "compiler", "llvm.tar.xz.part")
        with open(spec["url"][7:], "rb") as f:
            write(part, f.read()[:100])
        dest = os.path.join(self.top, "compiler", "llvm-23.1.8")
        lbl.fetch_clang(dest, spec=spec)
        self.assertTrue(os.path.isfile(os.path.join(dest, ".complete")))

    def test_another_file_is_refused_and_deleted(self):
        spec = dict(self.archive(self.FILES), sha256="0" * 64)
        dest = os.path.join(self.top, "compiler", "llvm-23.1.8")
        with self.assertRaises(lbl.BuildError) as e:
            lbl.fetch_clang(dest, spec=spec)
        self.assertIn("not the one expected", str(e.exception))
        self.assertFalse(os.path.exists(dest))
        self.assertEqual(os.listdir(os.path.join(self.top, "compiler")), [])

    def test_an_archive_without_the_compiler(self):
        spec = self.archive({"bin/lld": b"lld"})
        with self.assertRaises(lbl.BuildError):
            lbl.fetch_clang(os.path.join(self.top, "compiler", "llvm-23.1.8"), spec=spec)


class WithKit(Tmp):
    """lp_build.py from a copy of the build's tools, as the build loads it (once a process: one copy for all)."""
    kit_dir = None

    @classmethod
    def setUpClass(cls):
        if WithKit.kit_dir is None:
            WithKit.kit_dir = tempfile.mkdtemp(prefix="lp-build-kit-")
            lbl.copy_kit(WithKit.kit_dir)
        cls.lpb = lbl.lp_build_module(WithKit.kit_dir)


def tearDownModule():
    if WithKit.kit_dir:
        shutil.rmtree(WithKit.kit_dir, True)


class TheBuild(WithKit):

    def test_the_builds_lp_build_over_one_imported_before(self):
        # the setup's tests import the repository's (lp_install.py's) in the same run
        other = types.ModuleType("lp_build")
        other.__file__ = os.path.join(ROOT, "win-x86", "install", "lp_build.py")
        with mock.patch.object(lbl, "_lp_build", []), mock.patch.dict(sys.modules, {"lp_build": other}):
            got = lbl.lp_build_module(self.kit_dir)
        self.assertEqual(os.path.dirname(got.__file__), os.path.join(self.kit_dir, "win-x86", "install"))

    def test_the_link_names_the_game_and_the_dlls(self):
        work = os.path.join(self.top, "work")
        host = fake_host(os.path.join(self.top, "program"))
        image = write(os.path.join(self.top, "img", "Rocksmith2014.exe"), b"MZ")
        for n, _, _ in self.lpb.MODULES:
            write(os.path.join(work, "modules", n, "obj", "libgame_rc.a"))
            write(os.path.join(work, "modules", "in", n + ".dll"), n.encode())
        write(os.path.join(work, "game", "obj", "libgame_rc.a"))
        calls = []

        def runner(cmd, **kw):
            calls.append((cmd, kw["env"]))
            write(cmd[2], b"ELF")
            return Ok()

        b = lbl.linux_builder(self.lpb)(work, image, self.top, self.top, sys.executable, 2, run=runner, host=host)
        b.label = "Building the app"
        b.app()
        cmd, env = calls[0]
        self.assertEqual(cmd[:4], ["/bin/sh", os.path.join(host, "lp-link.sh"), os.path.join(work, "out", "rs2014_lp.new"),
                                   os.path.join(host, "lp-host.o")])

        def modules(args):
            return [os.path.basename(os.path.dirname(os.path.dirname(a))) for a in args]
        rest = cmd[4:]
        self.assertTrue(rest[0].endswith("game/obj/libgame_rc.a"))
        # the AppImage's C runtime, and not Microsoft's, which an earlier version translated; then every other DLL whose
        # library is there, one with native code in its place too. All of them are left there
        self.assertEqual(rest[1], os.path.join(host, "lp-crt.o"))
        self.assertEqual(modules(rest[2:5]), ["d3dx9_42", "d3dcompiler_42", "bink2w32"])
        named = ["-Wl,-u,d3dx9_42_rc32_mod", "-Wl,-u,d3dcompiler_42_rc32_mod", "-Wl,-u,bink2w32_rc32_mod"]
        self.assertEqual(rest[5:], named)
        self.assertEqual(env["LP_LIBS"], os.path.dirname(host))
        out = os.path.join(work, "out")
        self.assertTrue(os.path.isfile(os.path.join(out, "rs2014_lp")))
        self.assertTrue(os.path.isfile(os.path.join(out, "lp_game.exe")))
        self.assertEqual(sorted(os.listdir(os.path.join(out, "dlls"))),
                         sorted(n + ".dll" for n, _, _ in self.lpb.MODULES))
        self.assertTrue(all(os.path.isfile(a) for a in rest[:5]))
        self.assertFalse(b.corpus())
        # Microsoft's two when asked, and none from an AppImage that has no lp-crt.o: ours is in lp-host.o
        os.environ["LP_MSCRT"] = "1"
        b.app()
        os.environ.pop("LP_MSCRT")
        os.remove(os.path.join(host, "lp-crt.o"))
        b.app()
        cmd = calls[1][0]
        self.assertEqual(modules(cmd[5:10]), ["msvcr100", "msvcp100", "d3dx9_42", "d3dcompiler_42", "bink2w32"])
        self.assertEqual(cmd[10:], named)
        cmd = calls[2][0]
        self.assertEqual(modules(cmd[5:8]), ["d3dx9_42", "d3dcompiler_42", "bink2w32"])
        self.assertEqual(cmd[8:], named)

    def test_a_dll_with_something_in_its_place_is_left_out_unless_asked_for(self):
        work = os.path.join(self.top, "work")
        dlls, game = os.path.join(self.top, "dlls"), os.path.join(self.top, "game")
        os.makedirs(game)
        image = write(os.path.join(self.top, "img", "Rocksmith2014.exe"), b"MZ")
        native = sorted(self.lpb.NATIVE)
        asked = {switch: "1" for switch in self.lpb.NATIVE.values()}
        b = lbl.linux_builder(self.lpb)(work, image, dlls, game, sys.executable, 2, host=self.top)
        with mock.patch.object(self.lpb.sys, "platform", "linux"):
            self.assertEqual(sorted(self.lpb.left_out()), native)
            b.check_inputs()  # (none of them is there)
            # what a build before left of them isn't linked again
            left = [write(os.path.join(work, f % n)) for n in native
                    for f in ("modules/%s/obj/libgame_rc.a", "modules/in/%s.dll", "out/dlls/%s.dll")]
            b.stage_dlls()
            self.assertEqual([p for p in left if os.path.exists(p)], [])
            with mock.patch.dict(os.environ, asked):
                self.assertEqual(self.lpb.modules(), self.lpb.MODULES)
                self.assertRaisesRegex(self.lpb.BuildError, "no msvcr100.dll", b.check_inputs)
                write(os.path.join(dlls, "msvcr100.dll"))
                write(os.path.join(dlls, "msvcp100.dll"))
                self.assertRaisesRegex(self.lpb.BuildError, "no d3dx9_42.dll", b.check_inputs)
                write(os.path.join(dlls, "d3dx9_42.dll"))
                write(os.path.join(dlls, "D3DCompiler_42.dll"), pe_at(0x11000000))
                self.assertRaisesRegex(self.lpb.BuildError, "no bink2w32.dll in the game folder", b.check_inputs)
                write(os.path.join(game, "bink2w32.dll"), pe_at(0x12000000))
                b.check_inputs()
                b.stage_dlls()
            for n in native:
                self.assertTrue(os.path.isfile(os.path.join(work, "modules", "in", n + ".dll")), n)

    def test_a_part_the_compiler_fails_on_by_itself_is_compiled_again_at_o1(self):
        gen = os.path.join(self.top, "gen")
        cc = write(os.path.join(self.top, "cc.sh"), 'case " $* " in *" -O2 "*) echo "internal compiler error: SSA '
                   'corruption"; exit 1;; *" -O3 "*) echo "error: no"; exit 1;; esac; : > "$2"\n')
        write(os.path.join(gen, "a.c"), "")
        write(os.path.join(gen, "b.c"), "")
        write(os.path.join(gen, "build.ninja"),
              "cc = sh %s\nrule cc\n  command = $cc -o $out -w $opt -c $in\n"
              "build %s/a.o: cc %s/a.c\n  opt = -O2 \nbuild %s/b.o: cc %s/b.c\n  opt = -O3 \n"
              % (cc, gen, gen, gen, gen))
        retry = lbl.linux_builder(self.lpb).compile_retry
        log = io.StringIO()
        with self.assertRaises(self.lpb.BuildError) as e:
            self.lpb.Ninja(os.path.join(gen, "build.ninja")).run(1, None, log, retry)
        self.assertIn("b.o", str(e.exception))  # another error: not tried again
        self.assertTrue(os.path.isfile(os.path.join(gen, "a.o")))
        self.assertIn("tried again as: sh %s -o %s/a.o -w -O1 " % (cc, gen), log.getvalue())
        self.assertIsNone(retry("cc -O1 -c x.c", "internal compiler error"))
        for said in ("gcc: fatal error: Killed signal terminated program cc1\ncompilation terminated.",
                     "clang: error: unable to execute command: Killed", "\nKilled"):   # (no memory: once more, as it was)
            self.assertEqual(retry("cc -O2 -c x.c", said), "cc -O2 -c x.c")

    def test_a_compile_the_system_ended_is_tried_once_more(self):
        gen = os.path.join(self.top, "gen")
        cc = write(os.path.join(self.top, "cc.sh"), '[ -f "$2.once" ] || { : > "$2.once"; kill -9 $$; }; : > "$2"\n')
        write(os.path.join(gen, "a.c"), "")
        write(os.path.join(gen, "build.ninja"), "cc = sh %s\nrule cc\n  command = $cc -o $out -c $in\n"
              "build %s/a.o: cc %s/a.c\n" % (cc, gen, gen))
        self.assertEqual(self.lpb.Ninja(os.path.join(gen, "build.ninja")).run(
            1, retry=lbl.linux_builder(self.lpb).compile_retry), 1)
        self.assertTrue(os.path.isfile(os.path.join(gen, "a.o")))

    def test_the_short_ways_and_their_switch(self):
        """RS_BUILD_FAST=0: one image after another, everything at -O2."""
        run = types.SimpleNamespace(lp_build=self.lpb, say=lbl.say_nothing, work=self.top, progress=None, runner=None,
                                    host=self.top)
        with mock.patch.object(self.lpb, "compiler_version", lambda: "gcc (GCC) 16.2.1"), \
                mock.patch.object(os, "nice", lambda n: n):
            for said in None, "1", "0":
                with mock.patch.dict(os.environ, {"RS_BUILD_FAST": said} if said else {}):
                    b = lbl.Run.builder(run, "I", "D", "G", "P")
                    self.assertEqual((bool(b.crew), b.cold_opt), (False, None) if said == "0" else (True, lbl.COLD_OPT))
        self.assertIn("-foptimize-sibling-calls", lbl.COLD_OPT)

    def test_the_crew_has_a_place_for_each_processor_in_three_quarters_of_the_free_memory(self):
        with mock.patch.object(self.lpb, "compiler_version", lambda: "gcc (GCC) 16.2.1"):
            c = lbl.crew(self.lpb, memory=8 << 30)
            self.assertEqual((c.jobs, c.memory), (lbl.processors(), 6 << 30))
            self.assertEqual(lbl.crew(self.lpb, 3, 8 << 30).jobs, 3)
            with mock.patch.object(self.lpb, "available_memory", lambda: 16 << 30):  # (and as more gets free, of that)
                self.assertEqual(c.more(), 12 << 30)
            gcc = c.memory_of(3 << 20)
        with mock.patch.object(self.lpb, "compiler_version", lambda: "clang version 21.1.0"):
            self.assertLess(lbl.crew(self.lpb, memory=8 << 30).memory_of(3 << 20), gcc)

    def test_the_jobs_count_the_free_memory(self):
        mi = write(os.path.join(self.top, "meminfo"), "MemTotal: 16000000 kB\nMemAvailable: 8388608 kB\n")
        self.assertEqual(self.lpb.available_memory(mi), 8 << 30)
        self.assertGreater(self.lpb.available_memory(os.path.join(self.top, "none")), 0)

    def test_clean_keeps_what_a_relink_takes(self):
        work = os.path.join(self.top, "work")
        lbl.write_json(os.path.join(work, "build.json"), {"image": "i"})
        lbl.write_json(os.path.join(work, "compiler.json"), {"kind": "gcc"})
        keep = [write(os.path.join(work, f)) for f in ("game/obj/libgame_rc.a", "game/obj/libgame_rc.a.key",
                                                        "game/obj/libgame_rc.a.made",
                                                        "modules/msvcr100/obj/libgame_rc.a", "modules/in/msvcr100.dll",
                                                        "out/rs2014_lp", "out/lp_game.exe", "out/dlls/msvcr100.dll")]
        gone = [write(os.path.join(work, f)) for f in ("game/obj/x.o", "game/gen/x.c", "modules/msvcr100/gen/a.c",
                                                        "modules/msvcr100/obj/a.o.cmd")]
        self.assertGreater(lbl.clean(work), 0)
        for f in keep:
            self.assertTrue(os.path.isfile(f), f)
        for f in gone:
            self.assertFalse(os.path.exists(f), f)
        self.assertFalse(os.path.exists(os.path.join(work, "game", "gen")))
        self.assertEqual(lbl.read_json(os.path.join(work, "build.json")), {"image": "i"})
        self.assertEqual(lbl.read_json(os.path.join(work, "compiler.json")), {"kind": "gcc"})
        lbl.clean(work, True)
        self.assertFalse(os.path.exists(work))

    def test_clean_only_a_build_folder(self):
        write(os.path.join(self.top, "other", "file"))
        with self.assertRaises(lbl.BuildError):
            lbl.clean(os.path.join(self.top, "other"), True)
        self.assertTrue(os.path.isfile(os.path.join(self.top, "other", "file")))


class TheRelink(WithKit):

    def setUp(self):
        super().setUp()
        self.work = os.path.join(self.top, "work")
        self.host = fake_host(os.path.join(self.top, "program"))
        self.rec = {"image": write(os.path.join(self.top, "img", "R.exe")), "dlls": os.path.join(self.top, "dlls"),
                    "game": os.path.join(self.top, "game"), "py": "P", "abi": lbl.abi_key(self.lpb)}
        lbl.write_json(os.path.join(self.work, "build.json"), self.rec)
        write(os.path.join(self.work, "game", "obj", "libgame_rc.a"))
        write(os.path.join(self.work, "out", "lp_game.exe"))

    def relink(self):
        with mock.patch.object(lbl, "Run") as run:
            run.return_value.lp_build, run.return_value.host = self.lpb, self.host
            code = lbl.relink(self.work, self.host, "T")
        return code, run

    def test_the_link_alone_from_what_the_build_kept(self):
        # the setup's DLLs and game copy may be gone, and the compiler or the Python another: the link needs neither
        self.assertEqual(lbl.relink_inputs(self.work), self.rec)
        code, run = self.relink()
        self.assertEqual(code, 0)
        self.assertEqual(run.call_args.kwargs["fetch"], False)  # no compiler downloaded at a game's start
        run.return_value.link.assert_called_once_with(self.rec)
        run.return_value.build.assert_not_called()
        run.return_value.close.assert_called_once_with()

    def test_the_link_is_the_builds_last_step(self):
        r = lbl.Run.__new__(lbl.Run)
        r.work, r.host, r.lp_build, r.say, r.progress = self.work, self.host, self.lpb, lbl.say_nothing, mock.Mock()
        r.runner = mock.Mock()
        with mock.patch.object(lbl, "linux_builder") as lb:
            r.link(self.rec)
        lb.assert_called_once_with(self.lpb)
        self.assertEqual(lb.return_value.call_args.kwargs["host"], self.host)
        lb.return_value.return_value.app.assert_called_once_with()  # the link, and no translation or compile
        lb.return_value.return_value.run.assert_not_called()

    def test_another_translator_asks_for_a_build(self):
        self.rec["abi"] = "another"
        lbl.write_json(os.path.join(self.work, "build.json"), self.rec)
        code, run = self.relink()
        self.assertEqual(code, lbl.EXIT_REBUILD)
        run.return_value.link.assert_not_called()
        run.return_value.close.assert_called_once_with()
        del self.rec["abi"]  # a build that recorded none
        lbl.write_json(os.path.join(self.work, "build.json"), self.rec)
        self.assertEqual(self.relink()[0], lbl.EXIT_REBUILD)

    def test_a_build_without_a_dll_is_no_older_versions_to_link(self):
        """A program of a version before the native code lacks what stands in for the DLL: the build's key isn't the one
        that version looks for, so it asks for a build. This one links it."""
        without = ["d3dx9_42"]
        self.rec.update(without=without, abi=lbl.abi_key(self.lpb, without))
        self.assertNotEqual(self.rec["abi"], lbl.abi_key(self.lpb))
        lbl.write_json(os.path.join(self.work, "build.json"), self.rec)
        code, run = self.relink()
        self.assertEqual(code, 0)
        run.return_value.link.assert_called_once_with(self.rec)

    def test_microsofts_c_runtime_is_linked_only_where_it_was_built(self):
        def asked():
            os.environ.pop("LP_MSCRT", None)  # (each start's own)
            return self.relink()[0]
        self.assertEqual(asked(), 0)
        with mock.patch.object(lbl.lp_driver, "choose_crt", lambda host: None):  # LP_MSCRT=1
            self.assertEqual(asked(), lbl.EXIT_REBUILD)
            for n in self.lpb.CRT:
                write(lbl.module_library(self.work, n))
            self.assertEqual(asked(), 0)

    def test_which_c_runtime(self):
        own, choose, ours = os.path.join(self.host, "lp-crt.o"), lbl.lp_driver.choose_crt, lbl.lp_driver.OURS
        for asked, before, there, wanted in ((None, False, True, own), ("0", False, True, own), ("1", False, True, None),
                                             (None, True, True, None), ("0", True, True, own), (None, False, False, ours),
                                             ("0", False, False, ours), ("1", False, False, None),
                                             (None, True, False, None)):
            os.environ.pop("LP_MSCRT", None)
            if asked:
                os.environ["LP_MSCRT"] = asked
            if not there and os.path.exists(own):
                os.remove(own)
            self.assertEqual(choose(self.host, before), wanted, (asked, before, there))
            self.assertEqual(os.environ["LP_MSCRT"], "0" if wanted else "1")
            self.assertEqual(choose(self.host), wanted)  # (settled, for the driver too)
        os.environ.pop("LP_MSCRT", None)
        with mock.patch.dict(os.environ, {"LP_BUILD_D3DX": "1"}):  # Microsoft's D3DX takes more names than ours has
            self.assertEqual(choose(self.host), None)

    def test_the_key_leaves_out_the_compiler_and_the_python(self):
        k = lbl.abi_key(self.lpb)
        with mock.patch.dict(os.environ, {"CC": "another-cc"}), \
                mock.patch.object(self.lpb, "python_id", lambda py: "9.9 none"):
            self.assertEqual(lbl.abi_key(self.lpb), k)
        with mock.patch.object(self.lpb, "translator_hash", lambda: "another"):
            self.assertNotEqual(lbl.abi_key(self.lpb), k)

    def test_the_image_the_build_copied_when_the_setups_is_gone(self):
        os.remove(self.rec["image"])
        self.assertEqual(lbl.relink_inputs(self.work)["image"], os.path.join(self.work, "out", "lp_game.exe"))

    def test_nothing_to_relink_from(self):
        os.remove(os.path.join(self.work, "game", "obj", "libgame_rc.a"))
        self.assertIsNone(lbl.relink_inputs(self.work))
        code, run = self.relink()
        self.assertEqual(code, lbl.EXIT_NO_LINK)
        run.assert_not_called()
        os.remove(os.path.join(self.work, "build.json"))
        self.assertIsNone(lbl.relink_inputs(self.work))

    def test_exit_3_and_4_for_the_setup(self):
        out = io.StringIO()
        with mock.patch("sys.stdout", out), mock.patch.object(lbl, "relink", return_value=lbl.EXIT_REBUILD):
            self.assertEqual(lbl.main(["relink", self.work, "--host", self.top, "--tools", self.top]), 4)
        self.assertIn("built again", out.getvalue())
        os.remove(os.path.join(self.work, "game", "obj", "libgame_rc.a"))
        with mock.patch("sys.stdout", io.StringIO()):
            self.assertEqual(lbl.main(["relink", self.work, "--host", self.top, "--tools", self.top]), 3)


class TheStop(Tmp):
    def proc(self, table):
        """A /proc of made-up processes: {pid: (comm, ppid)}."""
        top = os.path.join(self.top, "proc")
        for pid, (comm, ppid) in table.items():
            write(os.path.join(top, str(pid), "stat"), "%d (%s) S %d 1 1 0" % (pid, comm, ppid))
        write(os.path.join(top, "self", "stat"), "x")
        return top

    def test_everything_it_started_deepest_first(self):
        proc = self.proc({10: ("python3", 1), 11: ("sh", 10), 12: ("cc1 (x) y", 11), 13: ("python3", 10),
                          14: ("worker", 13), 20: ("other", 1), 21: ("sh", 20)})
        found = lbl.descendants(10, proc)
        self.assertEqual(sorted(found), [11, 12, 13, 14])
        self.assertLess(found.index(12), found.index(11))
        self.assertLess(found.index(14), found.index(13))
        self.assertEqual(lbl.descendants(99, proc), [])

    def test_stopping_signals_each_of_them_until_none_is_left(self):
        there = {os.getpid(): ("python3", 1), 50001: ("sh", os.getpid()), 50002: ("cc1", 50001)}
        proc, sent, looks = self.proc(there), [], []

        def sleep(secs):
            looks.append(secs)
            if len(looks) == 2:   # (what started between the first look and the second is gone too)
                shutil.rmtree(os.path.join(proc, "50001"))
                shutil.rmtree(os.path.join(proc, "50002"))
        lbl.stop_children(proc, lambda pid, sig: sent.append((pid, sig)), sleep)
        self.assertEqual(sent, [(50002, lbl.signal.SIGTERM), (50001, lbl.signal.SIGTERM)] * 2)
        self.proc(there)
        del sent[:]
        lbl.stop_children(proc, lambda pid, sig: sent.append((pid, sig)), lambda secs: None)
        self.assertEqual(sent[-2:], [(50002, lbl.signal.SIGKILL), (50001, lbl.signal.SIGKILL)])   # (it won't end)

    @unittest.skipUnless(sys.platform.startswith("linux"), "Linux's /proc and PR_SET_PDEATHSIG")
    @unittest.skipIf(os.environ.get("RS_EMULATED"), "an emulated system (make check EMULATED=1): under qemu-user the "
                     "driver's child never ends on its SIGTERM in a test run, alone it does; the real machine's check")
    def test_a_stopped_build_stops_its_compiles(self):
        # the driver's handler, in a child of its own, with a long "compile" of its own
        code = ("import sys, subprocess, time; sys.path.insert(0, %r); import lp_build_linux as l, signal; "
                "signal.signal(signal.SIGTERM, l.on_stop); p = subprocess.Popen(['sleep', '60']); "
                "print(p.pid, flush=True); time.sleep(60)" % HERE)
        import subprocess
        d = subprocess.Popen([sys.executable, "-c", code], stdout=subprocess.PIPE, text=True)
        kid = int(d.stdout.readline())
        d.terminate()
        self.assertEqual(d.wait(10), 130)
        for _ in range(50):
            try:
                os.kill(kid, 0)
            except ProcessLookupError:
                break
            import time
            time.sleep(0.1)
        else:
            os.kill(kid, 9)
            self.fail("the compile went on")


    @unittest.skipUnless(sys.platform.startswith("linux"), "Linux's /proc")
    @unittest.skipIf(os.environ.get("RS_EMULATED"), "an emulated system (make check EMULATED=1), as above")
    def test_nothing_new_starts_as_a_build_of_several_images_stops(self):
        """The commands that end give their places to those of the other images: none of them may go on alone."""
        code = """import os, signal, subprocess, sys, threading
sys.path.insert(0, %r); sys.path.insert(0, %r)
import lp_build, lp_build_linux as l
signal.signal(signal.SIGTERM, l.on_stop)
l.CREWS[:] = [lp_build.Crew(2, 1 << 30, (1, 1))]
def image(top):
    os.mkdir(top)
    with open(top + "/build.ninja", "w") as f:
        f.write("rule cc\\n  command = echo && sleep 60\\n")
        for n in "abcd":
            open(top + "/" + n, "w").close()
            f.write("build %%s/%%s.o: cc %%s/%%s\\n" %% (top, n, top, n))
    try:
        lp_build.Ninja(top + "/build.ninja").run(4, crew=l.CREWS[0])
    except (lp_build.BuildError, lp_build.Stopped):
        pass
for k in "123":
    threading.Thread(target=image, args=(%r + k,), daemon=True).start()
while len(l.descendants(os.getpid())) < 2:
    signal.sigtimedwait([], 0.01)
print("at work", flush=True)
signal.sigtimedwait([], 60)
""" % (HERE, os.path.join(HERE, "..", "..", "win-x86", "install"), os.path.join(self.top, "image"))
        import subprocess
        d = subprocess.Popen([sys.executable, "-c", code], stdout=subprocess.PIPE, text=True, start_new_session=True)
        self.assertEqual(d.stdout.readline(), "at work\n")
        d.terminate()
        self.assertEqual(d.wait(30), 130)
        try:
            os.killpg(d.pid, 9)
        except ProcessLookupError:
            return
        self.fail("a command went on")


class TheCommand(Tmp):
    def test_usage(self):
        with mock.patch("sys.stderr", io.StringIO()):
            self.assertEqual(lbl.main(["nothing"]), 64)
            self.assertEqual(lbl.main(["build", "w", "--host", "h", "--tools", "t"]), 64)

    def test_an_error_is_said(self):
        out = io.StringIO()
        with mock.patch("sys.stdout", out):
            self.assertEqual(lbl.main(["build", os.path.join(self.top, "w"), "--host", self.top, "--tools", self.top,
                                       "--image", "i", "--dlls", "d", "--game", "g"]), 1)
        self.assertIn("error: no lp-host.o in", out.getvalue())

    def test_the_lock(self):
        work = os.path.join(self.top, "w")
        os.makedirs(work)
        host = fake_host(os.path.join(self.top, "program"))
        import fcntl
        with open(os.path.join(work, ".lock"), "w") as f:
            fcntl.flock(f, fcntl.LOCK_EX)
            with self.assertRaises(lbl.BuildError) as e:
                lbl.Run(work, host, self.top)
        self.assertIn("another build", str(e.exception))


if __name__ == "__main__":
    unittest.main()
