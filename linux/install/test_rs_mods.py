#!/usr/bin/env python3
"""linux/install/rs_mods.py: the installer's third-party mods, on made-up releases (file: pages, keys made here, and
shell scripts for the mods' AppImages) in a made-up home: what is offered, installed, updated, left alone and refused.
Runs anywhere with OpenSSL 3 (a Mac's own openssl is LibreSSL: Homebrew's is taken where there is one). The page is
test_rs_gui.py's.

    python3 linux/install/test_rs_mods.py
"""
import base64
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import types
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import rs_install  # noqa: E402
import rs_mods  # noqa: E402
import rs_settings  # noqa: E402

if rs_mods.openssl_too_old():
    for d in ("/opt/homebrew/bin", "/opt/homebrew/opt/openssl@3/bin", "/usr/local/opt/openssl@3/bin"):
        if os.path.exists(os.path.join(d, "openssl")):
            os.environ["PATH"] = d + os.pathsep + os.environ["PATH"]
            break
OPENSSL = rs_mods.openssl_too_old() is None

APP = """#!/bin/sh
# %(junk)s
case "$1" in
--appimage-extract) mkdir squashfs-root; printf '[Desktop Entry]\\nX-AppImage-Version=%(version)s\\n' > squashfs-root/a.desktop ;;
--install)
    echo "$2 $3" >> "$RS_TEST_LOG"
    echo "$APPIMAGE_EXTRACT_AND_RUN $TMPDIR $(dirname "$0")" > "$RS_TEST_LOG.unpacked"
    [ -z "%(fails)s" ] || { echo "%(fails)s" >&2; exit 1; }
    for d in "$3" "$3/learn-play"; do
        [ -d "$d/game" ] || continue
        mkdir -p "$d/mods"; printf 'x%(tag)s%(version)s\\0y' > "$d/mods/%(library)s.so"
    done
    echo "Installed." ;;
--menu)
    [ -z "%(no_menu)s" ] || { : > "$XDG_DATA_HOME/%(kept)s.new"; exit 0; }  # (as Song Bridge's does with a full disk)
    mkdir -p "$(dirname "$XDG_DATA_HOME/%(kept)s")"; cp "$0" "$XDG_DATA_HOME/%(kept)s" ;;
esac
"""


def key(path):
    """A new key in PATH; its public half as mods.json has it."""
    subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-out", path], check=True, capture_output=True)
    der = subprocess.run(["openssl", "pkey", "-in", path, "-pubout", "-outform", "DER"], check=True,
                         capture_output=True).stdout
    return base64.b64encode(der[-32:]).decode()


class TheList(unittest.TestCase):
    def test_the_shared_list_has_what_linux_needs(self):
        listed = rs_mods.mods()
        self.assertEqual([m["id"] for m in listed], ["rearmed-mods", "rearmed-songbridge"])
        for m in listed:
            self.assertEqual(len(base64.b64decode(m["public_key"], validate=True)), 32)
            self.assertRegex(m["page"], r"^https://github\.com/[\w-]+/[\w-]+$")
            # (where the mod's own --menu keeps it)
            self.assertRegex(m["app_linux"], r"^%s/[\w-]+\.AppImage$" % re.escape(m["id"]))
        self.assertIn("only in the Mac version", rs_mods.text(listed[0]))
        self.assertEqual(rs_mods.text(listed[1]), listed[1]["text"])

    def test_the_appimage_carries_both(self):
        with open(os.path.join(HERE, "..", "Makefile"), encoding="utf-8") as f:
            made = f.read()
        self.assertIn("install/rs_mods.py", made)
        self.assertIn("../tools/installer/mods.json $(APPSHARE)/tools/installer/", made)

    def test_no_list_is_no_mods(self):
        with mock.patch.object(rs_mods, "list_file", return_value="/none/mods.json"):
            self.assertEqual(rs_mods.mods(), [])


@unittest.skipUnless(OPENSSL, "no OpenSSL 3 here")
class Mods(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.keys = tempfile.mkdtemp(prefix="rs-mods-keys-")
        cls.addClassCleanup(shutil.rmtree, cls.keys, True)
        cls.public = {n: key(os.path.join(cls.keys, n)) for n in ("one", "two")}

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="rs-mods-test-")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.home, self.data = os.path.join(self.tmp, "home"), os.path.join(self.tmp, "data")
        self.log = os.path.join(self.tmp, "log")
        self.list = [{"id": n, "name": "Mod " + n.title(), "text": "What it does.", "page": "file://%s/%s" % (self.tmp, n),
                      "public_key": self.public[n], "library": n, "version_tag": n + "-version:",
                      "app_linux": "%s/Mod_%s.AppImage" % (n, n)} for n in ("one", "two")]
        self.one = self.list[0]
        with open(os.path.join(self.tmp, "mods.json"), "w", encoding="utf-8") as f:
            json.dump({"format": 1, "mods": self.list}, f)
        self.running = set()
        env = {k: v for k, v in os.environ.items() if k != "RS_NATIVE_HOME"}
        env.update(XDG_DATA_HOME=self.data, RS_TEST_LOG=self.log)
        for patch in (mock.patch.object(rs_mods, "list_file", lambda: os.path.join(self.tmp, "mods.json")),
                      mock.patch.object(rs_install, "MACHINE", "x86_64"),
                      mock.patch.object(rs_install, "version", lambda build=True: "1.24.0"),
                      mock.patch.object(rs_install, "game_running", lambda edition=None: edition in self.running),
                      mock.patch.dict(os.environ, env, clear=True)):
            patch.start()
            self.addCleanup(patch.stop)

    # --- what the tests are made of

    def game(self, version=None, lp=False, mod="one"):
        folder = os.path.join(self.home, "learn-play") if lp else self.home
        os.makedirs(os.path.join(folder, "game"), exist_ok=True)
        if version is not None:
            os.makedirs(os.path.join(folder, "mods"), exist_ok=True)
            with open(os.path.join(folder, "mods", mod + ".so"), "wb") as f:
                f.write(b"\x7fELF" + (("%s-version:%s" % (mod, version)).encode() + b"\0" if version else b"nothing"))

    def lib(self, lp=False, mod="one"):
        return rs_mods.library_version(os.path.join(self.home, "learn-play" if lp else "", "mods", mod + ".so"),
                                       mod + "-version:")

    def app(self, version, mod="one", **kw):
        fill = {"junk": "", "fails": "", "no_menu": "", "version": version, "tag": mod + "-version:", "library": mod,
                "kept": "%s/Mod_%s.AppImage" % (mod, mod)}
        return (APP % {**fill, **kw}).encode()

    def keep(self, version):
        path = rs_mods.app(self.one)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(self.app(version))
        os.chmod(path, 0o755)

    def release(self, version, mod="one", signed_by=None, needs="1.23.0", lp_needs="1.24.0", change=None, **kw):
        """The newest release on the page; CHANGE(mod.json) before it is signed. Its download's path."""
        new = os.path.join(self.tmp, mod, "releases", "latest", "download")
        at = os.path.join(self.tmp, mod, "releases", "download", "v" + version)
        for d in (new, at):
            os.makedirs(d, exist_ok=True)
        name, data = "Mod_%s-%s-x86_64.AppImage" % (mod, version), self.app(version, mod, **kw)
        with open(os.path.join(at, name), "wb") as f:
            f.write(data)
        said = {"format": 1, "mod": mod, "version": version, "files": [
            {"system": "macos", "machine": "arm64", "name": "x.zip", "needs": {}, "size": 1, "sha256": "0" * 64},
            {"system": "linux", "machine": "x86_64", "name": name, "needs": {"mac": needs, "learn-play": lp_needs},
             "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}]}
        if change:
            change(said)
        path = os.path.join(new, "mod.json")
        with open(path, "w", encoding="utf-8") as f:
            json.dump(said, f)
        sig = subprocess.run(["openssl", "pkeyutl", "-sign", "-inkey", os.path.join(self.keys, signed_by or mod), "-rawin",
                              "-in", path], check=True, capture_output=True).stdout
        with open(path + ".sig", "wb") as f:
            f.write(base64.b64encode(sig) + b"\n")
        return os.path.join(at, name)

    def press(self, **kw):
        """What the page's button does."""
        release = rs_mods.latest(self.one)
        s = rs_mods.status(self.one, self.home, release)
        self.assertTrue(s.action and not s.blocked, s.text)
        rs_mods.install(self.one, self.home, release, **kw)
        return s

    def says(self, text, action="", blocked=False):
        try:
            release, problem = rs_mods.latest(self.one), None
        except rs_mods.Refused as e:
            release, problem = None, str(e)
        s = rs_mods.status(self.one, self.home, release, problem)
        self.assertEqual((s.text, s.action, s.blocked), (text, action, blocked))

    def kept(self):
        return rs_mods.app_version(rs_mods.app(self.one))

    def nothing_left(self):
        """No download, and no folder made for one, is left behind."""
        folder = os.path.join(self.data, "one")
        self.assertIn(os.listdir(folder) if os.path.isdir(folder) else None, (None, ["Mod_one.AppImage"]))

    # --- what is there, and installing

    def test_a_first_install_into_both_games(self):
        self.game(), self.game(lp=True)
        self.release("2.0.0")
        self.says("Not installed, 2.0.0 available.", "Install")
        self.press()
        self.assertEqual((self.lib(), self.lib(lp=True), self.kept()), ("2.0.0",) * 3)
        self.says("2.0.0 installed, the latest version.")
        with open(self.log, encoding="utf-8") as f:
            self.assertEqual(f.read(), "--home %s\n" % self.home)
        self.nothing_left()

    def test_an_update_and_one_game_without_it(self):
        self.game("1.0.0"), self.game(lp=True)
        self.keep("1.0.0")
        self.release("2.0.0")
        self.says("1.0.0 installed in Rocksmith 2014 for Mac, not in Rocksmith 2014 Learn & Play, 2.0.0 available.", "Update")
        self.press()
        self.assertEqual((self.lib(), self.lib(lp=True), self.kept()), ("2.0.0",) * 3)

    def test_a_library_that_does_not_say_its_version_is_updated(self):
        self.game("")
        self.release("2.0.0")
        self.says("An unknown version installed, 2.0.0 available.", "Update")

    def test_newer_ones_stay(self):
        self.game("3.0.0")
        self.keep("3.0.0")
        self.release("2.0.0")
        self.says("3.0.0 installed, newer than the latest release (2.0.0).")
        self.assertEqual(rs_mods.updates(self.home), [])
        # (the app alone newer: it stays, and the release's puts its library in)
        self.game("1.0.0")
        self.press()
        self.assertEqual((self.lib(), self.kept()), ("2.0.0", "3.0.0"))

    def test_the_app_missing_or_old_beside_a_current_library(self):
        self.game("2.0.0")
        self.release("2.0.0")
        self.says("2.0.0 installed, but its app is missing.", "Get the App")
        self.keep("1.0.0")
        with open(rs_mods.app(self.one), "w"):  # (cut short)
            pass
        self.says("2.0.0 installed, but its app is damaged.", "Get the App")
        self.press()
        self.says("2.0.0 installed, the latest version.")
        self.keep("1.0.0")
        self.says("2.0.0 installed, but its app is version 1.0.0.", "Update")
        self.press()
        self.assertEqual(self.kept(), "2.0.0")

    def test_no_game(self):
        self.release("2.0.0")
        self.says("Install the game first.")

    def test_what_the_start_offers(self):
        self.game("1.0.0"), self.game(mod="two")
        self.release("2.0.0"), self.release("5.0.0", "two")
        self.assertEqual([(m["id"], r["version"]) for m, r in rs_mods.updates(self.home)], [("one", "2.0.0")])

    def test_with_no_mod_installed_the_start_asks_nothing(self):
        self.game()
        self.release("2.0.0")
        with mock.patch.object(rs_mods, "fetch", side_effect=AssertionError("asked")):
            self.assertEqual(rs_mods.updates(self.home), [])

    # --- what is refused

    def refused(self, words, was=("1.0.0", "1.0.0")):
        """The page has no button for it, or the install says WORDS; what was there is there."""
        try:
            release = rs_mods.latest(self.one)
            s = rs_mods.status(self.one, self.home, release)
            if s.blocked:
                raise rs_mods.Refused(s.text)
            rs_mods.install(self.one, self.home, release)
        except rs_mods.Refused as e:
            self.assertIn(words, str(e))
        else:
            self.fail("installed")
        self.assertEqual((self.lib(), self.kept()), was)
        self.nothing_left()

    def installed(self):
        self.game("1.0.0")
        self.keep("1.0.0")

    def test_signatures(self):
        self.installed()
        path = os.path.join(self.tmp, "one", "releases", "latest", "download", "mod.json")
        self.release("2.0.0", signed_by="two")
        self.refused("could not be verified")
        self.release("2.0.0")
        with open(path, "a", encoding="utf-8") as f:
            f.write(" ")
        self.refused("could not be verified")
        self.release("2.0.0")
        for bad in (b"", b"not base64!", base64.b64encode(b"x" * 64), base64.b64encode(b"x" * 10)):
            with open(path + ".sig", "wb") as f:
                f.write(bad)
            self.refused("could not be verified")
        os.remove(path + ".sig")
        self.refused("could not be looked up")
        self.assertFalse(os.path.exists(self.log))  # (nothing of it was run)

    def test_a_download_that_is_not_the_one_signed_for_is_not_run(self):
        self.installed()
        path = self.release("2.0.0")
        with open(path, "rb") as f:
            good = f.read()
        for bad, words in ((good.replace(b"Installed.", b"Installed!"), "damaged or was changed"),
                           (good[:-1], "damaged or was changed"), (good + b"\n", "download failed"), (None, "download failed")):
            os.remove(path)
            if bad is not None:
                with open(path, "wb") as f:
                    f.write(bad)
            self.refused(words)
            if bad is None:
                break
        self.assertFalse(os.path.exists(self.log))

    def test_an_older_release_in_the_newest_ones_place_is_no_update(self):
        self.game("2.0.0")
        self.keep("2.0.0")
        self.release("1.0.0")
        self.says("2.0.0 installed, newer than the latest release (1.0.0).")

    def test_a_mod_json_this_installer_does_not_know(self):
        self.installed()

        def in_file(**kw):
            return lambda said: said["files"][1].update(kw)
        for change in (lambda s: s.update(format=2), lambda s: s.update(mod="two"), lambda s: s.update(version="2.0.0; rm"),
                       lambda s: s.update(version="2.0.0\n"), lambda s: s.update(files={}), lambda s: s.update(files=["x"]),
                       in_file(name="../x.AppImage"), in_file(name="-x.AppImage"), in_file(name="x.zip"), in_file(size="9"),
                       in_file(size=1 << 31), in_file(size=True), in_file(sha256=None), in_file(needs=None),
                       in_file(needs={"mac": 1})):
            self.release("2.0.0", change=change)
            self.refused("can't install its newest version")
        self.release("2.0.0", change=in_file(machine="aarch64"))
        self.refused("has nothing for this PC (x86_64)")

    def test_a_game_older_than_it_needs(self):
        self.installed()
        self.release("2.0.0", needs="1.25.0")
        self.says("1.0.0 installed, 2.0.0 available. It needs RS Re-ARMed 1.25.0 or later, and this is 1.24.0. "
                  "Get the new version first.", "Update", True)
        self.assertEqual(rs_mods.updates(self.home), [])
        # (what Learn & Play needs is asked only where it is installed)
        self.release("2.0.0", lp_needs="1.25.0")
        self.says("1.0.0 installed, 2.0.0 available.", "Update")
        self.game(lp=True)
        self.refused("It needs RS Re-ARMed 1.25.0 or later")

    def test_a_running_game(self):
        self.installed()
        self.release("2.0.0")
        for edition in (None, "learn-play"):
            self.running = {edition}
            self.refused("The game is running")
        self.running = set()
        # (started while it downloaded)
        with self.assertRaisesRegex(rs_mods.Refused, "The game is running"):
            self.press(placing=lambda: self.running.add("learn-play"))
        self.assertEqual((self.lib(), self.kept()), ("1.0.0", "1.0.0"))

    def test_an_app_that_fails(self):
        self.installed()
        self.release("2.0.0", fails="No room left.")
        self.refused("Mod One could not install itself: No room left.")
        self.release("2.0.0", no_menu="1")
        self.refused("installed, but its app could not be added to the applications menu", ("2.0.0", "1.0.0"))
        self.says("2.0.0 installed, but its app is version 1.0.0.", "Update")

    def test_an_app_of_another_version_is_not_run(self):
        self.installed()

        def other(said):
            said["version"] = "2.0.0"
        path = self.release("1.9.0", change=other)
        shutil.copytree(os.path.dirname(path), os.path.join(os.path.dirname(os.path.dirname(path)), "v2.0.0"))
        self.refused("What was downloaded is not Mod One 2.0.0.")
        self.assertFalse(os.path.exists(self.log))

    def test_it_unpacks_itself_in_the_downloads_own_folder(self):
        # (never in /tmp, where another user could have put files for it to run)
        self.installed()
        self.release("2.0.0")
        self.press()
        with open(self.log + ".unpacked", encoding="utf-8") as f:
            unpacked, tmpdir, folder = f.read().split()
        self.assertEqual((unpacked, tmpdir), ("1", folder))
        self.assertTrue(folder.startswith(os.path.join(self.data, "one", ".download-")))

    def test_a_full_disk(self):
        self.installed()
        self.release("2.0.0")
        real = open

        class Full:
            def __init__(self, f):
                self.f = f

            def __enter__(self):
                return self

            def __exit__(self, *_):
                self.f.close()

            def write(self, _):
                raise OSError(28, "No space left on device")

        def opened(path, mode="r", *a, **kw):
            f = real(path, mode, *a, **kw)
            return Full(f) if mode == "wb" and str(path).endswith(".AppImage") else f
        with mock.patch.object(rs_mods, "open", opened, create=True):
            self.refused("could not be installed: No space left on device")
        with mock.patch.object(rs_mods.tempfile, "TemporaryDirectory", side_effect=OSError(28, "No space left on device")):
            self.refused("could not be checked: No space left on device")
            rs_mods._app_version.cache_clear()
            self.assertEqual(rs_mods.app_version(rs_mods.app(self.one)), "unknown")
            self.assertEqual(rs_mods.updates(self.home), [])
        self.assertEqual(self.kept(), "1.0.0")  # (and that is not remembered)

    def test_a_download_left_by_an_installer_that_was_ended(self):
        self.installed()
        self.release("2.0.0")
        old, now = (os.path.join(self.data, "one", ".download-" + n) for n in ("old", "now"))
        os.mkdir(old), os.mkdir(now)
        os.utime(old, (1, 1))
        self.press()
        self.assertEqual((os.path.exists(old), os.path.exists(now)), (False, True))

    def test_cancel(self):
        self.installed()
        self.release("2.0.0", junk="x" * 300000)
        asked = []

        def cancelled():
            asked.append(1)
            return len(asked) > 2
        with self.assertRaises(rs_mods.Cancelled):
            self.press(cancelled=cancelled, placing=lambda: self.fail("went on"))
        self.assertEqual((self.lib(), self.kept()), ("1.0.0", "1.0.0"))
        self.nothing_left()
        # (as the files would start to move)
        moved = []
        with self.assertRaises(rs_mods.Cancelled):
            self.press(cancelled=lambda: bool(moved), placing=lambda: moved.append(1))
        self.assertEqual((self.lib(), self.kept()), ("1.0.0", "1.0.0"))

    def test_cancel_does_not_wait_for_a_stalled_download(self):
        self.installed()
        self.release("2.0.0")
        go, real = threading.Event(), rs_mods.parts_of
        self.addCleanup(go.set)

        def stalled(url, *a):
            if url.endswith(".AppImage"):
                yield b"some"
                go.wait(20)
            yield from real(url, *a)
        release, start = rs_mods.latest(self.one), time.monotonic()
        with mock.patch.object(rs_mods, "parts_of", stalled), self.assertRaises(rs_mods.Cancelled):
            rs_mods.install(self.one, self.home, release, cancelled=lambda: time.monotonic() - start > 0.3)
        self.assertLess(time.monotonic() - start, 5)
        self.nothing_left()

    def test_an_openssl_that_cannot_check(self):
        self.installed()
        self.release("2.0.0")
        real = subprocess.run
        for said, words in (("OpenSSL 1.1.1w  11 Sep 2023", "this system has OpenSSL 1.1.1w"), ("LibreSSL 3.3.6", "LibreSSL"),
                            (None, "without the openssl program")):
            def run(argv, *a, **kw):
                if argv == ["openssl", "version"]:
                    if said is None:
                        raise FileNotFoundError(2, "none", "openssl")
                    return types.SimpleNamespace(stdout=said + "\n")
                return real(argv, *a, **kw)
            with mock.patch.object(rs_mods.subprocess, "run", run):
                self.refused(words)

    # --- a mod the game starts without

    def too_old(self, one=None, two=None):
        """The list with the oldest versions that work, and with a mod it only knows."""
        for m, oldest in zip(self.list, (one, two)):
            if oldest:
                m.update(oldest=oldest, since="1.24.0")
        known = {"id": "known", "name": "Known Mod", "text": "It.", "page": "https://example.invalid/known",
                 "library": "known", "version_tag": "known-version:", "oldest": "5.0.0", "since": "1.24.0"}
        with open(os.path.join(self.tmp, "mods.json"), "w", encoding="utf-8") as f:
            json.dump({"format": 1, "mods": self.list, "others": [known]}, f)

    FAILS = "The installed version doesn't work with RS Re-ARMed 1.24.0 or later, so the game starts without it."

    def found(self):
        return [(m["id"], r and r["version"]) for m, r in rs_mods.broken(self.home)]

    def test_a_mod_that_no_longer_works(self):
        self.too_old(one="2.0.0")
        self.game("1.9.0")
        self.game("2.0.0", lp=True)
        self.release("2.0.0")
        s = rs_mods.status(self.one, self.home, rs_mods.latest(self.one))
        self.assertEqual((s.action, s.blocked, s.broken), ("Update", False, True))
        self.assertTrue(s.text.endswith("2.0.0 available. " + self.FAILS), s.text)
        self.assertEqual(self.found(), [("one", "2.0.0")])
        self.assertEqual(rs_mods.updates(self.home), [])  # (asked about once)
        rs_mods.install(self.one, self.home, rs_mods.latest(self.one))
        self.assertEqual(self.found(), [])
        self.game("")
        self.assertEqual(self.found(), [("one", "2.0.0")])  # (it doesn't say its version)

    def test_no_version_that_works(self):
        self.too_old(one="3.0.0")
        self.game("1.9.0")
        self.game("4.0.0", mod="known")
        self.release("2.0.0")
        s = rs_mods.status(self.one, self.home, rs_mods.latest(self.one))
        self.assertEqual((s.action, s.broken), ("", True))
        self.assertIn(self.FAILS + " No version that works is out yet.", s.text)
        os.unlink(os.path.join(self.home, "mods", "one.so"))
        s = rs_mods.status(self.one, self.home, rs_mods.latest(self.one))
        self.assertEqual((s.action, s.broken), ("", False))
        self.assertIn("Not installed. Its newest version (2.0.0) doesn't work with RS Re-ARMed 1.24.0 or later.", s.text)
        self.game("1.9.0")
        self.assertEqual(self.found(), [("one", None), ("known", None)])
        self.assertIn("known: 4.0.0 installed. %s\n" % self.FAILS, self.command())
        self.game("5.0.0", mod="known")
        self.assertEqual([m["id"] for m in rs_mods.shown(self.home)], ["one", "two"])

    def test_remove(self):
        self.too_old()
        self.game("1.0.0")
        self.game("1.0.0", lp=True)
        self.game("1.0.0", mod="two")
        phones = os.path.join(self.home, "learn-play", "android", "mods", "one.so")
        os.makedirs(os.path.dirname(phones))
        open(phones, "w").close()
        self.running = {"learn-play"}
        with self.assertRaisesRegex(rs_install.Failure, "The game is running"):
            self.command(remove="one")
        self.assertEqual(self.lib(), "1.0.0")
        self.running = set()
        with mock.patch.object(rs_mods.subprocess, "run", side_effect=FileNotFoundError):  # (a desktop with no trash)
            self.assertIn("Mod One: removed.", self.command(remove="one"))
        self.assertEqual((self.lib(), self.lib(lp=True), self.lib(mod="two")), (None, None, "1.0.0"))
        self.assertEqual(sorted(os.listdir(os.path.join(self.home, "mods"))), ["one.so.removed", "two.so"])
        self.assertEqual(os.listdir(os.path.dirname(phones)), ["one.so.removed"])  # (the phone's: rs_android.py)
        with self.assertRaisesRegex(rs_install.Failure, "There is no mod one installed. There is: two"):
            self.command(remove="one")

    def test_the_starts_word(self):
        self.too_old(one="2.0.0")
        self.game("2.0.0")
        asked = []

        def told(answer=True, terminal=False, window=True):
            with mock.patch.object(rs_install, "on_terminal", return_value=terminal), \
                    mock.patch.object(rs_install, "have_window", return_value=window), \
                    mock.patch.object(rs_install, "tell") as tell:
                got = rs_mods.told_too_old(self.home, lambda *a: asked.append(a) or answer)
            return got, tell.call_count
        self.assertEqual((told(), asked), ((False, 0), []))
        self.game("1.9.0")
        self.game("4.0.0", mod="known")
        self.assertEqual(told(), (True, 0))
        self.assertEqual(asked[0][0], "Mod One 1.9.0, Known Mod 4.0.0 don't work with this version of RS Re-ARMed")
        self.assertEqual(told(answer=False), (False, 0))
        self.assertEqual(len(asked), 2)
        self.assertEqual((told(terminal=True), told(window=False)), ((False, 1), (False, 1)))  # (said, not asked)
        for name, value in (("RS_LOAD_MODS", "0"), ("RS_MODS_PATH", "/elsewhere")):
            with mock.patch.dict(os.environ, {name: value}):
                self.assertEqual(told(), (False, 0))
        self.assertEqual(len(asked), 2)
        # Load mods at startup, off in Settings and switches: of the folder's own game alone
        self.game("1.9.0", lp=True)
        lp = os.path.join(self.home, "learn-play")
        rs_settings.save_options(self.home, {"RS_LOAD_MODS": "0"})
        self.assertEqual((told(), told(terminal=True)), ((False, 0), (False, 0)))
        self.assertEqual((rs_mods.too_old_in(self.home), rs_mods.too_old_in(lp)), ([], ["Mod One 1.9.0"]))
        with mock.patch.dict(os.environ, {"RS_LOAD_MODS": "1"}):  # (the environment's wins, as in the game)
            self.assertEqual(told(), (True, 0))
        rs_settings.save_options(lp, {"RS_LOAD_MODS": "0"})
        rs_settings.save_options(self.home, {})
        self.assertEqual((told(), rs_mods.too_old_in(lp)), ((True, 0), []))
        # and a mod that is one of Mods turned off
        for off, left in (("one", []), ("other, ONE.so ", []), ("on,one.dylib", ["Mod One 1.9.0"])):
            rs_settings.save_options(self.home, {"RS_MODS_OFF": off})
            self.assertEqual([n for n in rs_mods.too_old_in(self.home) if n.startswith("Mod One")], left, off)

    def test_the_starts_word_without_gtk_waits_a_minute_at_most(self):
        self.too_old(one="2.0.0")
        self.game("1.9.0")
        with mock.patch.dict(os.environ, {"DISPLAY": ":0"}), \
                mock.patch.object(rs_install, "on_terminal", return_value=False), \
                mock.patch.object(rs_install, "have_window", return_value=False), \
                mock.patch.object(rs_install.shutil, "which", side_effect=lambda n: "/usr/bin/" + n), \
                mock.patch.object(rs_install.subprocess, "run",
                                  side_effect=subprocess.TimeoutExpired("zenity", 60)) as run, \
                mock.patch("sys.stderr", io.StringIO()):
            self.assertFalse(rs_mods.told_too_old(self.home))
        self.assertEqual([(c[0][0][0], c[1]["timeout"]) for c in run.call_args_list], [("zenity", 60)])  # (one box)

    def test_a_start_goes_to_the_installer_instead(self):
        args = types.SimpleNamespace(home=self.home)
        with mock.patch.object(rs_mods, "told_too_old", return_value=True) as told, \
                mock.patch.object(rs_install, "processor_check"), mock.patch.object(rs_install, "must_be_set_up"), \
                mock.patch.object(rs_install, "installer", return_value=7), \
                mock.patch.object(rs_install, "start_game", side_effect=AssertionError):
            self.assertEqual(rs_install.run(args), 7)
            import rs_lp
            with mock.patch.object(rs_lp, "installed", return_value=True), \
                    mock.patch.object(rs_lp, "rsi", return_value=rs_install), \
                    mock.patch.object(rs_lp, "start_game", side_effect=AssertionError):
                self.assertEqual(rs_lp.run(args), 7)
        self.assertEqual([c[0][0] for c in told.call_args_list], [self.home, os.path.join(self.home, "learn-play")])

    # --- how the app is started

    def test_the_apps_environment(self):
        ours = {"APPIMAGE": "/a", "APPDIR": "/b", "ARGV0": "c", "OWD": "/d", "KEPT": "1", "APPIMAGE_EXTRACT_AND_RUN": "1"}
        self.keep("1.0.0")
        private = os.path.join(self.data, "one", "unpacked")
        for device, tool, unpacked in ((True, "/bin/fusermount3", None), (False, "/bin/fusermount3", "1"), (True, None, "1")):
            with mock.patch.dict(os.environ, ours), mock.patch.object(rs_mods.os, "access", return_value=device), \
                    mock.patch.object(rs_mods.shutil, "which", return_value=tool), \
                    mock.patch.object(rs_install, "spawn", return_value=True) as spawn:
                self.assertTrue(rs_mods.open_app(self.one, self.home))
            self.assertEqual(spawn.call_args[0][0], [rs_mods.app(self.one)])
            env = spawn.call_args[1]["env"]
            self.assertEqual(env.get("APPIMAGE_EXTRACT_AND_RUN"), unpacked)
            self.assertEqual(env.get("TMPDIR") == private, bool(unpacked))
            self.assertEqual((env["KEPT"], env["RS_NATIVE_HOME"]), ("1", self.home))
            self.assertFalse({"APPIMAGE", "APPDIR", "ARGV0", "OWD"} & set(env))
        self.assertEqual(os.stat(private).st_mode & 0o777, 0o700)

    # --- the command

    def command(self, install=None, remove=None):
        out = io.StringIO()
        rs_mods.command(types.SimpleNamespace(home=self.home, install=install, remove=remove), out)
        return out.getvalue()

    def test_the_command(self):
        self.game()
        self.release("2.0.0")
        said = self.command()
        self.assertIn("one: Not installed, 2.0.0 available.\n  What it does.\n  %s\n" % self.one["page"], said)
        self.assertIn("two: Not installed. Its newest version could not be looked up.", said)
        for _ in range(2):  # (again: nothing to do)
            self.assertEqual(self.command("one"), "Mod One: 2.0.0 installed, the latest version.\n")
        for name, words in (("two", "could not be looked up"), ("three", "There is: one, two")):
            with self.assertRaisesRegex(rs_install.Failure, words):
                self.command(name)


if __name__ == "__main__":
    unittest.main()
