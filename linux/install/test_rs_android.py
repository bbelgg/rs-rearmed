#!/usr/bin/env python3
"""linux/install/rs_android.py, with made-up archives, a made-up adb and no phone: what is taken of Google's archives, a stopped
download going on, the licence asked before anything is fetched, what the player is told at each state of the phone, and the
commands that build the app and copy the game. Needs no Android tools and no network."""
import argparse
import contextlib
import hashlib
import io
import os
import re
import stat
import sys
import tempfile
import unittest
import zipfile
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import rs_android as ra  # noqa: E402
import rs_install  # noqa: E402
import rs_lp  # noqa: E402

LLVM = ra.NDK_TOP + ra.LLVM


def args(**kw):
    return argparse.Namespace(**{"home": None, "learn_play": True, "accept_licence": False, "no_phone": False, "jobs": None,
                                 "progress_lines": True, **kw})


class Lines:
    """A gamefiles.Progress that keeps what it was told."""
    lines, stream = False, None

    def __init__(self):
        self.said, self.at = [], []

    def __call__(self, f, label):
        self.at.append((f, label))

    def say(self, msg):
        self.said.append(msg)


class Tools(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.home = t.name

    def test_what_is_taken_of_the_ndk(self):
        for name in ("source.properties", "NOTICE", ra.LLVM + "bin/clang", ra.LLVM + "bin/clang-21", ra.LLVM + "bin/ld.lld",
                     ra.LLVM + "bin/llvm-strip", ra.LLVM + "lib/libc_musl.so", ra.LLVM + "lib/clang/21/include/arm_neon.h",
                     ra.LLVM + "lib/clang/21/lib/linux/libclang_rt.builtins-aarch64-android.a",
                     ra.LLVM + "lib/clang/21/lib/linux/aarch64/libunwind.a", ra.LLVM + "sysroot/usr/include/stdio.h",
                     ra.LLVM + "sysroot/usr/include/aarch64-linux-android/asm/types.h",
                     ra.LLVM + "sysroot/usr/lib/aarch64-linux-android/libc++_static.a",
                     ra.LLVM + "sysroot/usr/lib/aarch64-linux-android/30/crtbegin_so.o"):
            self.assertEqual(ra.ndk_wants(ra.NDK_TOP + name), name)
        for name in ("prebuilt/linux-x86_64/bin/make", ra.LLVM + "bin/clangd", ra.LLVM + "lib/liblldb.so", ra.LLVM + "lib/libclang.so",
                     ra.LLVM + "sysroot/usr/include/x86_64-linux-android/asm/types.h",
                     ra.LLVM + "sysroot/usr/lib/aarch64-linux-android/36/libc.so",
                     ra.LLVM + "sysroot/usr/lib/x86_64-linux-android/30/libc.so"):
            self.assertIsNone(ra.ndk_wants(ra.NDK_TOP + name), name)
        self.assertIsNone(ra.ndk_wants("elsewhere/source.properties"))

    def archive(self, files, links=()):
        path = os.path.join(self.home, "a.zip")
        with zipfile.ZipFile(path, "w") as z:
            for name, data, mode in files:
                i = zipfile.ZipInfo(name)
                i.external_attr = (stat.S_IFREG | mode) << 16
                z.writestr(i, data)
            for name, to in links:
                i = zipfile.ZipInfo(name)
                i.external_attr = (stat.S_IFLNK | 0o777) << 16
                z.writestr(i, to)
        return path

    def test_unpack(self):
        a = self.archive([(LLVM + "bin/clang-21", b"program", 0o755), (LLVM + "bin/clangd", b"no", 0o755),
                          (ra.NDK_TOP + "source.properties", b"x", 0o644)], [(LLVM + "bin/clang", "clang-21")])
        dest = ra.tool(self.home, "ndk")
        self.assertIn("ndk", ra.tools_missing(self.home))
        ra.unpack("ndk", a, dest)
        clang = os.path.join(dest, ra.LLVM, "bin", "clang")
        self.assertTrue(os.path.islink(clang) and os.access(clang, os.X_OK))
        self.assertFalse(os.path.exists(clang + "d"))
        self.assertFalse(os.access(os.path.join(dest, "source.properties"), os.X_OK))
        self.assertEqual(ra.tools_missing(self.home), ["platform-tools"])
        self.assertEqual(ra.download_size(self.home), ra.TOOLS["platform-tools"][1])

    def test_a_link_out_of_the_folder_is_refused(self):
        a = self.archive([], [(LLVM + "bin/clang", "../../../../../../../../etc/passwd")])
        with self.assertRaises(rs_install.Failure):
            ra.unpack("ndk", a, ra.tool(self.home, "ndk"))
        self.assertFalse(ra.tool_here(self.home, "ndk"))

    def fetch(self, data, answers, have=b""):
        dest, asked = os.path.join(self.home, "f.zip"), []
        if have:
            with open(dest + ".part", "wb") as f:
                f.write(have)

        def urlopen(request, timeout):
            asked.append(request.get_header("Range"))
            body, status = answers.pop(0)
            r = io.BytesIO(body)
            r.status = status
            return r
        with mock.patch.dict(ra.TOOLS, {"ndk": ("f.zip", len(data), hashlib.sha256(data).hexdigest())}):
            ra.fetch("ndk", dest, lambda n: None, urlopen)
        with open(dest, "rb") as f:
            self.assertEqual(f.read(), data)
        return asked

    def test_a_stopped_download_goes_on(self):
        data = os.urandom(5000)
        self.assertEqual(self.fetch(data, [(data[2000:], 206)], data[:2000]), ["bytes=2000-"])
        self.assertEqual(self.fetch(data, [(data, 200)], data[:2000]), ["bytes=2000-"])  # (a server that sends all of it)

    def test_a_damaged_one_is_fetched_again_and_a_wrong_one_refused(self):
        data = os.urandom(3000)
        self.assertEqual(self.fetch(data, [(data[1000:], 206), (data, 200)], b"x" * 1000), ["bytes=1000-", None])
        with self.assertRaises(rs_install.Failure) as e:
            self.fetch(data, [(b"y" * 3000, 200), (b"y" * 3000, 200)])
        self.assertIn("SHA-256", str(e.exception))
        with self.assertRaises(rs_install.Failure) as e:
            self.fetch(data, [(data[:10], 200)])
        self.assertIn("goes on from there", str(e.exception))

    def test_nothing_is_fetched_before_the_licence_is_accepted(self):
        with mock.patch.object(ra, "fetch") as fetch:
            with self.assertRaises(rs_install.Failure) as e:
                ra.get_tools(args(), self.home, Lines())
            self.assertIn("--accept-licence", str(e.exception))
            fetch.assert_not_called()
            with mock.patch.object(ra.sys, "stdin", mock.Mock(isatty=lambda: True)), mock.patch.object(ra, "licence", lambda: "TERMS"), \
                    mock.patch("builtins.input", return_value="no"), contextlib.redirect_stdout(io.StringIO()) as out:
                with self.assertRaises(rs_install.Failure):
                    ra.get_tools(args(progress_lines=False), self.home, Lines())
            self.assertIn("TERMS", out.getvalue())
            fetch.assert_not_called()

    def test_the_same_ndk_as_the_builds(self):
        with open(os.path.join(HERE, "..", "..", "android", "build_lp.py"), encoding="utf-8") as f:
            text = f.read()
        self.assertIn('NDK = "30.0.', text)
        self.assertIn("r30", ra.TOOLS["ndk"][0])


class Phone(unittest.TestCase):
    def test_what_the_player_is_told(self):
        for there, code in (({}, "phone-connect"), ({"A": "unauthorized"}, "phone-allow"), ({"A": "offline"}, "phone-offline"),
                            ({"A": "no permissions (user in plugdev group); see [http://x]"}, "phone-permission"),
                            ({"A": "device", "B": "unauthorized"}, "phone-several"), ({"A": "device"}, None)):
            serial, got, values = ra.what_now(there)
            self.assertEqual((serial, got), ("A" if code is None else None, code))
            if got:
                ra.GUIDE[got][1] % values if values else ra.GUIDE[got]

    def test_the_words_are_one_line_each(self):  # ("guide<TAB>CODE<TAB>TITLE<TAB>TEXT")
        for title, text in ra.GUIDE.values():
            self.assertFalse(re.search(r"[\t\n]", title + text))

    def test_it_waits_and_goes_on_by_itself(self):
        states = [{}, {"A": "unauthorized"}, {"A": "device"}]
        adb, guide = mock.Mock(devices=lambda: states.pop(0), locked=lambda s: False), mock.Mock()
        self.assertEqual(ra.wait_for_phone(adb, guide, clock=lambda s: None), "A")
        self.assertEqual([c.args[0] for c in guide.call_args_list], ["phone-connect", "phone-allow"])
        guide.clear.assert_called_once_with()

    def test_a_locked_phone_is_waited_for(self):
        locked = [True, True, False]
        adb, guide = mock.Mock(devices=lambda: {"A": "device"}, locked=lambda s: locked.pop(0)), mock.Mock()
        self.assertEqual(ra.wait_for_phone(adb, guide, clock=lambda s: None), "A")
        self.assertEqual([c.args[0] for c in guide.call_args_list], ["phone-locked"] * 2)
        adb.wake.assert_called_once_with("A")

    def test_how_a_phone_says_it_is_locked(self):
        for said, is_so in (("  isKeyguardShowing=true\n", True), ("  isKeyguardShowing=false\n", False), ("", False)):
            adb = mock.Mock(run=lambda *a: said)
            self.assertIs(ra.Adb.locked(adb, "A"), is_so)

    def test_a_phone_that_cant(self):
        def phone(**p):
            return mock.Mock(prop=lambda serial, name: p.get(name.rsplit(".", 1)[1], ""))
        self.assertEqual(ra.phone_check(phone(sdk="36", abilist="arm64-v8a", manufacturer="Maker", model="One"), "A"), "Maker One")
        for p in ({"sdk": "29", "abilist": "arm64-v8a"}, {"sdk": "34", "abilist": "armeabi-v7a,armeabi"}):
            with self.assertRaises(rs_install.Failure):
                ra.phone_check(phone(**p), "A")


class All(unittest.TestCase):
    """The commands, for either game, up to the scripts of android/ (which their own tests run)."""

    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.home = os.path.join(t.name, "home")
        self.parts = os.path.join(t.name, "parts")
        for e in ("learn-play", "mac"):
            os.makedirs(os.path.join(self.parts, e))
            open(os.path.join(self.parts, e, "parts.json"), "w").close()
        os.makedirs(self.home)
        for p in (mock.patch.dict(os.environ, {"RS_ANDROID_PARTS": self.parts}), mock.patch.object(rs_install, "MACHINE", "x86_64"),
                  mock.patch.object(ra, "installed", return_value=True), mock.patch.object(ra, "get_tools"),
                  mock.patch.object(ra, "can_build"), mock.patch.object(ra, "menus"),
                  mock.patch.object(ra, "Adb", return_value=mock.Mock(devices=lambda: {"A": "device"}, prop=lambda s, n: "", locked=lambda s: False))):
            p.start()
            self.addCleanup(p.stop)
        os.environ.pop("RS_BUILD_DIR", None)

    def go(self, code=0, **kw):
        ran = []

        def child(argv, progress):
            ran.append(argv[2:])
            progress(0.5, "half")
            return code
        with contextlib.redirect_stdout(io.StringIO()) as out:
            try:
                r = ra.run(args(home=self.home, **kw), child)
            except rs_install.Failure as e:
                r = str(e)
        return r, ran, out.getvalue()

    def test_learn_and_play(self):
        r, ran, out = self.go()
        self.assertEqual(r, 0)
        self.assertEqual([os.path.basename(x[0]) for x in ran], ["build_lp.py", "deploy.py", "deploy.py"])
        lp = os.path.join(self.home, "learn-play")
        self.assertEqual(ran[0][ran[0].index("--home") + 1], lp)
        self.assertEqual(ran[0][ran[0].index("--key") + 1], os.path.join(self.home, "android"))
        self.assertEqual([x[-1] for x in ran[1:]], ["install", "files"])
        self.assertEqual(ran[1][ran[1].index("--edition") + 1], "lp")
        shown = [float(x.split()[1]) for x in out.splitlines() if x.startswith("progress ")]
        self.assertEqual(shown, sorted(shown))
        self.assertIn("android-signing-key.json", out)

    def test_the_mac_game_and_no_phone(self):
        r, ran, _ = self.go(learn_play=False, no_phone=True, jobs=2)
        self.assertEqual((r, [os.path.basename(x[0]) for x in ran]), (0, ["build_mac.py"]))
        self.assertEqual(ran[0][ran[0].index("--home") + 1], self.home)
        self.assertEqual(ran[0][-2:], ["--jobs", "2"])

    def test_the_mods_that_go_along(self):
        with tempfile.TemporaryDirectory() as home:
            self.assertEqual(ra.mods(home, True), [])
            for d in ("android/mods", "learn-play/android/mods", "mods"):
                os.makedirs(os.path.join(home, d))
            for f in ("android/mods/b.so", "android/mods/a.so", "android/mods/a.txt", "learn-play/android/mods/c.so", "mods/pc.so"):
                open(os.path.join(home, f), "w").close()
            self.assertEqual((ra.mods(home, False), ra.mods(home, True)), (["a", "b"], ["c"]))

    def test_a_key_the_game_has_stays_its_key(self):
        own = os.path.join(self.home, "learn-play", "android")
        os.makedirs(own)
        open(os.path.join(own, ra.KEY), "w").close()
        _, ran, _ = self.go()
        self.assertEqual(ran[0][ran[0].index("--key") + 1], own)

    def test_the_build_is_where_the_game_is_built(self):
        inside = os.path.join(self.home, "android", "learn-play")
        self.assertEqual(ra.build_folder(self.home, True), inside)
        other = os.path.join(os.path.dirname(self.home), "other")
        os.makedirs(os.path.join(self.home, "learn-play"))
        with open(os.path.join(self.home, "learn-play", "build-dir"), "w") as f:  # (the window's Build folder)
            f.write(os.path.join(other, "win-x86") + "\n")
        self.assertEqual(ra.build_folder(self.home, True), inside)  # (its disk isn't there)
        os.makedirs(other)
        self.assertEqual(ra.build_folder(self.home, True), os.path.join(other, "android", "learn-play"))
        self.assertEqual(ra.build_folder(self.home, False), os.path.join(self.home, "android", "mac"))
        for top, there in (("home", inside), ("/x", "/x/android/learn-play")):
            with mock.patch.dict(os.environ, {"RS_BUILD_DIR": top}):
                self.assertEqual(ra.build_folder(self.home, True), there)
        os.makedirs(inside)  # (one made before the folder was chosen goes on)
        self.assertEqual(ra.build_folder(self.home, True), inside)

    def test_the_menus_before_the_build_and_the_checks_before_the_download(self):
        calls = mock.Mock()
        for name in ("can_build", "menus", "get_tools"):
            calls.attach_mock(getattr(ra, name), name)
        self.go(no_phone=True)
        self.assertEqual([c[0] for c in calls.mock_calls], ["can_build", "menus", "get_tools"])

    def test_a_build_that_fails_copies_nothing(self):
        r, ran, _ = self.go(code=1)
        self.assertIn("not built", r)
        self.assertEqual(len(ran), 1)

    def test_offered(self):
        self.assertTrue(ra.offered(True) and ra.offered(False))
        with mock.patch.object(rs_install, "MACHINE", "aarch64"):
            self.assertFalse(ra.offered(True))
            self.assertIn("x86-64", self.go()[0])
        os.remove(os.path.join(self.parts, "mac", "parts.json"))
        self.assertFalse(ra.offered(False))
        with mock.patch.object(ra, "installed", return_value=False):
            self.assertIn("first", self.go()[0])


class Before(unittest.TestCase):
    """What is found out before anything is downloaded, and the copy's menus."""

    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.home = os.path.join(t.name, "home")
        self.lp = os.path.join(self.home, "learn-play")
        for d in ("build/venv/bin", "game/.rearmed", "image"):
            os.makedirs(os.path.join(self.lp, d))
        os.makedirs(os.path.join(self.home, "game", ".rearmed"))
        self.python = os.path.join(self.lp, "build", "venv", "bin", "python")
        open(self.python, "w").close()
        p = mock.patch.dict(os.environ)
        p.start()
        self.addCleanup(p.stop)
        for k in ("RS_BUILD_DIR", "RS_MODS_PLAYERS"):
            os.environ.pop(k, None)

    def refused(self, home=None, lp=True):
        with self.assertRaises(rs_install.Failure) as e:
            ra.can_build(home or self.home, lp)
        return str(e.exception)

    def test_a_game_whose_build_was_deleted(self):
        ra.can_build(self.home, True)
        open(os.path.join(self.lp, "build-deleted"), "w").close()
        self.assertIn("Install Again", self.refused())
        os.remove(os.path.join(self.lp, "build-deleted"))
        os.remove(self.python)
        self.assertIn("Install Again", self.refused())
        ra.can_build(self.home, False)  # (the Mac game's isn't needed)

    def test_a_build_on_a_disk_that_isnt_there(self):
        with open(os.path.join(self.lp, "build-dir"), "w") as f:
            f.write("/nowhere/disk/win-x86\n")
        self.assertIn("/nowhere/disk/win-x86", self.refused())

    def test_a_space_in_the_path(self):
        self.assertIn("space", self.refused(os.path.join(self.home, "my games"), False))
        os.environ["RS_BUILD_DIR"] = "/my builds"
        self.assertIn("another build folder", self.refused(lp=False))

    def menus(self, lp=True, needed=False, players=None, relink=None):
        os.environ.pop("RS_MODS_PLAYERS", None)
        if players:
            os.environ["RS_MODS_PLAYERS"] = players
        with mock.patch.object(rs_lp, "host_dir", return_value="/host"), mock.patch.object(rs_lp, "relink_needed", return_value=needed), \
                mock.patch.object(rs_lp, "crt_wanted", return_value=None), mock.patch.object(rs_lp, "relink", side_effect=relink) as linked, \
                mock.patch.object(rs_install, "game_running", return_value=False), \
                mock.patch.object(rs_install, "menu_overlay", return_value="made again") as made:
            progress = mock.Mock()
            try:
                ra.menus(self.home, lp, progress)
            except rs_install.Failure as e:
                return str(e), linked, made
        progress.say.assert_called_once_with("made again")
        return None, linked, made

    def test_the_menus_are_this_versions(self):
        _, linked, made = self.menus(lp=False)
        made.assert_called_once_with(self.home, edition="mac", players=True, older=False)
        linked.assert_not_called()
        _, linked, made = self.menus(players="2")
        made.assert_called_once_with(self.lp, edition="learn-play", players=False, older=False)
        linked.assert_not_called()
        with open(os.path.join(self.lp, "options.env"), "w") as f:
            f.write("RS_MODS_PLAYERS=2\n")
        self.assertFalse(self.menus()[2].call_args.kwargs["players"])

    def test_learn_and_plays_program_goes_along_with_its_menus(self):
        _, linked, made = self.menus(needed=True)
        self.assertEqual((linked.call_count, made.call_count), (1, 1))
        said, _, made = self.menus(needed=True, relink=rs_install.Failure("Install Again", 3))
        self.assertEqual(said, "Install Again")
        made.assert_not_called()

    def test_not_while_the_game_runs(self):
        with rs_install.one_game(self.lp, "learn-play"):
            said, _, made = self.menus()
        self.assertIn("running", said)
        made.assert_not_called()


if __name__ == "__main__":
    unittest.main()
