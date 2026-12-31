#!/usr/bin/env python3
"""linux/install/rs_lp.py: Learn & Play's setup and start on Linux, on a made-up Steam folder and a made-up Windows
game, Microsoft's packages made up as test_lp_install.py makes them (file:// downloads), a stand-in for the seed's
unpacking and for the build driver. Nothing asks the real Steam for anything, and no game bytes are here. Runs on any
machine.

    python3 linux/install/test_rs_lp.py
"""
import contextlib
import errno
import hashlib
import http.client
import io
import json
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import time
import unittest
import urllib.error
import zipfile
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
WIN = os.path.abspath(os.path.join(HERE, "..", "..", "win-x86", "install"))
sys.path.insert(0, HERE)
import lp_driver  # noqa: E402
import rs_install  # noqa: E402
import rs_lp  # noqa: E402
import rs_places  # noqa: E402
import rs_settings  # noqa: E402
import test_rs_install  # noqa: E402
from test_rs_install import read, write  # noqa: E402

gamefiles = lp_install = test_lp_install = None


def setUpModule():
    """win-x86/install's modules loaded for these tests alone, and let go of after them: a suite run with
    test_lp_build_linux.py has its build driver load lp_build.py from the build's own copy of the tools."""
    global gamefiles, lp_install, test_lp_install
    gamefiles, lp_install = rs_lp.tools()  # (gamefiles set for Linux first, as the setup has it)
    sys.path.insert(0, WIN)
    import test_lp_install


def tearDownModule():
    while WIN in sys.path:
        sys.path.remove(WIN)
    for name, m in list(sys.modules.items()):
        if os.path.dirname(os.path.abspath(getattr(m, "__file__", None) or "/")) == WIN:
            del sys.modules[name]


def sha(b):
    return hashlib.sha256(b).hexdigest()


class Base(test_rs_install.Base):
    def setUp(self):
        super().setUp()
        self.lp = os.path.join(self.home, "learn-play")
        os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data")
        # the AppImage's Learn & Play part: lp-host.o and lp-link.sh, the libraries in the folder above
        self.libs = os.path.join(self.tmp, "lib")
        self.host = os.path.join(self.libs, "learn-play")
        write(os.path.join(self.host, "lp-host.o"), b"host 1")
        self.crt = write(os.path.join(self.host, "lp-crt.o"), b"runtime 1")
        for k in ("LP_MSCRT", "LP_BUILD_D3DX", "LP_BUILD_BINK"):
            os.environ.pop(k, None)
        for n in ("libRSOpenGL.so", "libSDL3.so.0", "libRSAudioPulse.so", "libRSAudioJack.so"):
            write(os.path.join(self.libs, n), n)
        os.environ["LP_HOST_DIR"] = self.host
        # Microsoft's packages and the config with their hashes (test_lp_install's), the game's figures made up
        self.fx = test_lp_install.Fixture(os.path.join(self.tmp, "fx"))
        self.exe = b"MZ the Windows game " * 100
        self.image = b"the code image"
        self.cfg = dict(self.fx.cfg)
        self.cfg.update({"exe_size": len(self.exe), "exe_sha256": sha(self.exe), "image_sha256": sha(self.image),
                         "build_disk_bytes": 1 << 20, "disk_margin_bytes": 0, "dlc_disk_bytes": 0})
        self.depot = os.path.join(self.steam, "steamapps", "content", "app_221680", "depot_221683")
        for name, value in (("load_config", lambda path=None: self.cfg), ("seed_file", lambda arg=None: "/seed"),
                            ("game_image", self.fake_image)):
            p = mock.patch.object(lp_install, name, value)
            p.start()
            self.addCleanup(p.stop)
        # (on a Mac too: which of Microsoft's DLLs a build takes is Linux's here, lp_build.translated)
        p = mock.patch.object(lp_install.lp_build, "sys", mock.Mock(wraps=sys, platform="linux"))
        p.start()
        self.addCleanup(p.stop)
        p = mock.patch.object(rs_lp, "python_env", lambda build, progress, **kw: sys.executable)
        p.start()
        self.addCleanup(p.stop)
        self.no_compiler = None  # (whatever this PC has)
        import lp_build_linux
        p = mock.patch.object(lp_build_linux, "compiler_problem", lambda tools, host, say: self.no_compiler)
        p.start()
        self.addCleanup(p.stop)
        out = mock.patch("sys.stdout", io.StringIO())
        out.start()
        self.addCleanup(out.stop)
        self.built = []

    def windows_game(self, top, exe=None):
        write(os.path.join(top, "Rocksmith2014.exe"), self.exe if exe is None else exe)
        for n in ("static.psarc", "songs.psarc", "bink2w32.dll"):
            write(os.path.join(top, n), n)
        write(os.path.join(top, "dlc", "song_p.psarc"), b"pc song")
        self.cfg["depot_disk_bytes"] = gamefiles.folder_bytes(top)[0]
        return top

    def fake_image(self, cfg, game, out, py, seed=None, report=None, progress=None):
        self.assertTrue(os.path.isfile(os.path.join(game, "Rocksmith2014.exe")))
        write(out, self.image)
        return out

    def driver(self, argv, progress):
        """The build driver's stand-in: what lp_driver.py says a build and a relink make."""
        self.built.append(argv)
        self.online = os.environ.get("RS_BUILD_ONLINE")  # (what the driver, a child of the setup, is given)
        cmd, work = argv[3], argv[4]
        program, image, dlls = lp_driver.out_files(work)
        fetched = argv[argv.index("--dlls") + 1] if cmd == "build" else dlls
        if cmd == "build":
            write(image, read(argv[argv.index("--image") + 1]))
            for f in os.listdir(fetched) if os.path.isdir(fetched) else ():
                if f.endswith(".dll"):
                    write(os.path.join(dlls, f), b"dll")
        elif not os.path.isfile(image):
            return lp_driver.EXIT_NO_LINK
        host = argv[argv.index("--host") + 1]
        crt = lp_driver.choose_crt(host)
        write(program, ("program linked with %s and %s" % (read(os.path.join(host, "lp-host.o")),
                                                          "our runtime" if crt == lp_driver.OURS else
                                                          read(crt) if crt else "Microsoft's")).encode())
        return 0

    def args(self, **kw):
        a = dict(home=self.home, steam=self.steam, game=None, no_download=False, no_dlc=True, progress_lines=False,
                 jobs=None, rest=[])
        a.update(kw)
        return type("Args", (), a)()

    def setup(self, **kw):
        return rs_lp.setup(self.args(**kw), run_child=self.driver)


class Places(Base):
    """Where the copy of the game's files goes, and the build's folder and what is deleted of it (rs_places.py)."""

    def setUp(self):
        super().setUp()
        self.windows_game(self.depot)
        self.drive = os.path.join(self.tmp, "My Drive")
        write(os.path.join(self.drive, "photos", "a.jpg"), b"mine")

    def copy(self):
        return os.path.join(self.lp, "game")

    def refresh(self, **kw):
        return rs_lp.refresh(self.args(**kw))

    def whole(self, folder):
        self.assertEqual(os.path.realpath(self.copy()), os.path.realpath(folder))
        self.assertEqual(read(os.path.join(folder, "dlc", "song_p.psarc")), "pc song")
        self.assertEqual(read(os.path.join(folder, "dlc", "mine_p.psarc")), "put there by hand")
        self.assertTrue(rs_lp.installed(self.lp))

    def test_a_new_copy_on_another_drive(self):
        self.assertEqual(self.setup(game_files=self.drive), 0)
        target = os.path.join(self.drive, "learn-play", "game")
        self.assertEqual(os.readlink(self.copy()), target)
        self.assertTrue(rs_lp.installed(self.lp))
        self.assertEqual(rs_places.place_now(self.lp), os.path.dirname(target))
        self.assertEqual(read(os.path.join(self.lp, "game-dir")), self.copy() + "\n")

    def test_a_copy_moves_there_on_and_home_with_everything_in_it(self):
        for clones in (True, False):
            with self.subTest(clones=clones), \
                    mock.patch.object(rs_install, "reflink", rs_install.reflink if clones else lambda *a: False):
                self.setup(game_files="home")
                write(os.path.join(self.copy(), "dlc", "mine_p.psarc"), b"put there by hand")
                shutil.rmtree(self.depot)  # (Steam cleared its download: a move needs only the copy)
                self.refresh(game_files=self.drive)
                first = os.path.join(self.drive, "learn-play", "game")
                self.whole(first)
                self.refresh(game_files=self.drive)  # (there already)
                self.whole(first)
                other = os.path.join(self.tmp, "other")
                os.mkdir(other)
                self.refresh(game_files=other)
                self.whole(os.path.join(other, "learn-play", "game"))
                self.assertEqual(os.listdir(self.drive), ["photos"])  # (the old one and its empty folder gone)
                os.environ.pop("RS_GAME_COPY_DIR")
                self.refresh()  # (nothing asked: it stays)
                self.whole(os.path.join(other, "learn-play", "game"))
                self.refresh(game_files="home")
                self.assertFalse(os.path.islink(self.copy()))
                self.whole(self.copy())
                self.assertEqual(os.listdir(other), [])
                os.rmdir(other)
                self.windows_game(self.depot)

    def test_what_is_in_the_folder_is_never_replaced(self):
        mine = write(os.path.join(self.drive, "learn-play", "game", "save.txt"), b"mine")
        self.setup(game_files=self.drive)
        self.assertEqual(os.readlink(self.copy()), os.path.join(self.drive, "learn-play", "game 2"))
        self.setup(game_files=self.drive)
        self.assertEqual(os.readlink(self.copy()), os.path.join(self.drive, "learn-play", "game 2"))
        self.refresh(game_files="home")
        self.assertEqual(read(mine), "mine")

    def test_a_full_drive_leaves_the_copy_where_it_is(self):
        self.setup()
        with mock.patch.object(rs_install, "reflink", lambda *a: False), \
                mock.patch.object(gamefiles, "free_bytes", lambda p: 1000), \
                self.assertRaisesRegex(rs_install.Failure, "not enough free space to move"):
            self.refresh(game_files=self.drive)
        self.assertFalse(os.path.islink(self.copy()))
        self.assertTrue(rs_lp.installed(self.lp))

    def test_a_drive_without_links_is_refused(self):
        self.setup()
        with mock.patch.object(rs_places.os, "symlink", side_effect=PermissionError(errno.EPERM, "Not permitted")), \
                self.assertRaisesRegex(rs_install.Failure, "not exFAT or FAT"):
            self.refresh(game_files=self.drive)
        self.assertTrue(rs_lp.installed(self.lp))

    def test_a_drive_that_is_not_there(self):
        self.setup(game_files=self.drive)
        os.environ.pop("RS_GAME_COPY_DIR")
        os.rename(self.drive, self.drive + "-away")
        with mock.patch.object(rs_lp, "lp_game", side_effect=AssertionError("asked Steam")):
            for step in (self.setup, self.refresh, lambda: rs_lp.run(self.args(), execve=None)):
                with self.assertRaisesRegex(rs_install.Failure, "isn't there now. Connect the drive"):
                    step()
        os.rename(self.drive + "-away", self.drive)
        self.assertEqual(self.refresh(), 0)
        with mock.patch.object(rs_lp, "lp_game", side_effect=AssertionError("asked Steam")), \
                mock.patch.object(rs_places, "writable", return_value=False), \
                self.assertRaisesRegex(rs_install.Failure, "can't go to /media/none"):
            self.setup(game_files="/media/none")

    def relinked(self):
        """What a start with a new version's part says in a window, None for nothing."""
        write(os.path.join(self.host, "lp-host.o"), os.urandom(8).hex())
        os.environ.pop("RS_BUILD_DIR", None)
        with mock.patch.object(rs_install, "tell") as tell, mock.patch.object(rs_install, "run_log"):
            rs_lp.run(self.args(), execve=lambda *a: None, run_child=self.driver)
        return tell.call_args[0][0] if tell.called else None

    def test_the_build_files_deleted_and_nothing_else(self):
        chosen = os.path.join(self.tmp, "disk")
        mine = [write(os.path.join(chosen, *p), b"mine") for p in
                (("photos", "a.jpg"), ("win-x86", "lp", "record.wav"), ("rs-rearmed-build", "notes.txt"))]
        base = rs_places.own_folder(chosen, rs_places.BUILD_FOLDER)
        self.assertEqual(self.setup(build_dir=base, delete_build=True), 0)
        self.assertEqual(self.built[0][4], os.path.join(base, "win-x86", "lp"))
        self.assertEqual(os.listdir(base), ["notes.txt"])
        for p in mine:
            self.assertEqual(read(p), "mine")
        self.assertTrue(rs_lp.installed(self.lp))
        self.assertTrue(rs_places.build_deleted(self.lp))
        said = self.relinked()  # (a new version: to be built again, not a disk to connect)
        self.assertIn("needs Learn & Play built again", said)
        self.assertNotIn("disk", said)
        # Install Again, with the files kept this time, where the last build was
        self.assertEqual(self.setup(), 0)
        self.assertTrue(os.path.isdir(os.path.join(base, "win-x86", "lp")))
        self.assertFalse(rs_places.build_deleted(self.lp))
        self.assertIsNone(self.relinked())

    def test_a_folder_the_setup_did_not_make_is_not_deleted_from(self):
        """... though the build's files are in it: another folder's name in it could be the player's."""
        base = os.path.join(self.tmp, "disk")
        mine = write(os.path.join(base, "win-x86", "venv", "mine.txt"), b"mine")
        self.assertEqual(self.setup(build_dir=base, delete_build=True), 0)
        self.assertEqual(read(mine), "mine")
        self.assertTrue(os.path.isdir(os.path.join(base, "win-x86", "lp")))
        self.assertIn("were not deleted: the installer didn't make that folder", sys.stdout.getvalue())
        self.assertFalse(rs_places.build_deleted(self.lp))

    def test_what_the_player_put_beside_the_build_stays(self):
        base = os.path.join(self.tmp, "disk", "rs-rearmed-build")
        self.setup(build_dir=base)
        mine = write(os.path.join(base, "win-x86", "notes.txt"), b"mine")
        far = os.path.join(self.tmp, "far")
        write(os.path.join(far, "x"), b"mine")
        os.symlink(far, os.path.join(base, "win-x86", "wheels"))
        self.setup(delete_build=True)
        self.assertEqual(sorted(os.listdir(os.path.join(base, "win-x86"))), [rs_places.MARK, "notes.txt", "wheels"])
        self.assertEqual((read(mine), read(os.path.join(far, "x"))), ("mine", "mine"))
        self.assertTrue(rs_places.build_deleted(self.lp))

    def test_another_build_folder_takes_the_place_of_the_one_before(self):
        self.setup()
        home = os.path.join(self.lp, "build")
        self.assertTrue(os.path.isdir(home))
        base = os.path.join(self.tmp, "disk", "rs-rearmed-build")
        self.setup(build_dir=base)
        self.assertFalse(os.path.exists(home))
        self.assertIsNone(self.relinked())
        self.setup(build_dir="home")  # and back
        self.assertTrue(os.path.isdir(os.path.join(home, "lp")))
        self.assertEqual(os.listdir(base), [])
        self.assertIsNone(self.relinked())
        self.assertFalse(os.path.exists(os.path.join(self.lp, "build-dir")))

    def test_a_failed_build_deletes_nothing(self):
        self.setup()
        with self.assertRaises(rs_install.Failure):
            rs_lp.setup(self.args(build_dir=os.path.join(self.tmp, "disk"), delete_build=True),
                        run_child=lambda *a: 1)
        self.assertTrue(os.path.isdir(os.path.join(self.lp, "build", "lp")))
        self.assertTrue(rs_lp.installed(self.lp))

    def test_without_the_seed_the_code_image_stays(self):
        self.setup()
        with mock.patch.object(lp_install, "seed_file", lambda arg=None: None):
            self.assertEqual(self.setup(delete_build=True), 0)
            self.assertEqual(os.listdir(os.path.join(self.lp, "build")), ["image"])
            self.assertEqual(self.setup(), 0)  # (and so it can be built again)

    def test_a_folder_that_cannot_be_written_in_is_said_before_steam_is_asked(self):
        with mock.patch.object(rs_lp, "lp_game", side_effect=AssertionError("asked Steam")), \
                mock.patch.object(rs_places, "writable", return_value=False), \
                self.assertRaisesRegex(rs_install.Failure, "can't be built in /media/none"):
            self.setup(build_dir="/media/none")


class Setup(Base):
    def test_from_steams_download_to_an_installed_program(self):
        self.windows_game(self.depot)
        with mock.patch.object(lp_install, "download", side_effect=AssertionError("asked Microsoft")):
            self.assertEqual(self.setup(), 0)
        image = os.path.join(self.lp, "image")
        self.assertEqual(read(os.path.join(image, "rs2014_lp")), "program linked with host 1 and runtime 1")
        self.assertEqual(read(os.path.join(image, "lp_game.exe")), "the code image")
        self.assertEqual(os.listdir(os.path.join(image, "dlls")), [])  # (nothing of Microsoft's: lp_build.NATIVE)
        self.assertNotIn("Microsoft", sys.stdout.getvalue())
        for n in ("libRSOpenGL.so", "libSDL3.so.0", "libRSAudioPulse.so", "libRSAudioJack.so"):
            self.assertEqual(read(os.path.join(image, n)), n)  # the sound servers' modules beside the program
        with open(os.path.join(image, ".linked")) as f:
            self.assertEqual({k: v for k, v in json.load(f).items() if k in ("host", "crt")},
                             {"host": sha(b"host 1"), "crt": sha(b"runtime 1")})
        # the home as the Mac's
        self.assertEqual(read(os.path.join(self.lp, "game-dir")), os.path.join(self.lp, "game") + "\n")
        for sub in ("userdata", "steam", "logs"):
            self.assertTrue(os.path.isdir(os.path.join(self.lp, sub)))
        self.assertTrue(os.path.isfile(os.path.join(self.lp, "game", ".rearmed", "manifest.json")))
        self.assertEqual(read(os.path.join(self.lp, "game", "dlc", "song_p.psarc")), "pc song")
        self.assertTrue(rs_lp.installed(self.lp))
        # the driver's build, as lp_driver.py has it
        argv = self.built[0]
        self.assertEqual(argv[2:4], [lp_driver.script(), "build"])
        self.assertEqual(argv[argv.index("--host") + 1], self.host)
        self.assertEqual(argv[argv.index("--game") + 1], os.path.join(self.lp, "game"))
        self.assertEqual(argv[argv.index("--tools") + 1], os.path.join(self.lp, "tools"))
        self.assertFalse(os.path.exists(os.path.join(self.tmp, "data")))  # (the menu's entry: its callers')

    def test_the_first_setup_on_a_raspberry_pi_starts_low(self):
        """As the Mac game's (test_rs_install.py), in the ini the game writes itself: the one it came with stays."""
        shipped = "[Audio]\r\nLatencyBuffer=1\r\n[Renderer.Win32]\r\nVisualQuality=1\r\nMsaaSamples=4\r\n"
        self.windows_game(self.depot)
        with open(os.path.join(self.depot, "Rocksmith.ini"), "w", newline="") as f:
            f.write(shipped)
        own, came = rs_lp.inis(self.lp)

        def raw(path):
            with open(path, newline="") as f:
                return f.read()
        with mock.patch.object(rs_settings, "raspberry_pi_graphics", return_value=True):
            self.assertEqual(self.setup(), 0)
            self.assertEqual((raw(own), raw(came)), (shipped.replace("Quality=1", "Quality=0"), shipped))
            self.assertEqual(rs_settings.read_options(self.lp), {"RS_METAL_UPSCALE": "0"})
            self.assertEqual(rs_settings.read_options(self.home), {})  # (each game's own)
            os.remove(own)
            os.remove(rs_settings.options_file(self.lp))
            self.assertEqual(self.setup(), 0)
        self.assertFalse(os.path.exists(own) or os.path.exists(rs_settings.options_file(self.lp)))

    def test_the_developers_option_reaches_the_build(self):
        """Build the old online code too, from the page's options.env; the environment's own value wins."""
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        with mock.patch.dict(os.environ):
            self.assertEqual(self.setup(), 0)
            self.assertIsNone(self.online)
            write(os.path.join(self.lp, "options.env"), "RS_BUILD_ONLINE=1\nRS_FPS=60\n")
            self.assertEqual(self.setup(), 0)
            self.assertEqual((self.online, os.environ.get("RS_FPS")), ("1", None))
            os.environ["RS_BUILD_ONLINE"] = "0"
            self.assertEqual(self.setup(), 0)
            self.assertEqual(self.online, "0")

    def test_the_menus_entry_is_the_callers(self):
        """A terminal's setup adds Learn & Play's own entry and the AppImage's copy it starts; the window's leaves both
        to the window, which has a box for them (test_rs_gui.py)."""
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        os.environ["APPIMAGE"] = write(os.path.join(self.tmp, "Downloads", "RS.AppImage"), b"the app")
        argv = ["--home", self.home, "--steam", self.steam, "setup", "--learn-play", "--no-dlc"]
        with mock.patch.object(rs_lp, "lines_through", self.driver):
            self.assertEqual(rs_install.main(argv + ["--progress-lines"]), 0)
            self.assertFalse(os.path.exists(os.path.join(self.tmp, "data")))
            self.assertFalse(os.path.exists(os.path.join(self.home, "app")))
            os.environ.pop("RS_NATIVE_HOME")  # (that setup's own, in a process of its own)
            self.assertEqual(rs_install.main(argv), 0)
        self.assertTrue(sys.stdout.getvalue().endswith("applications menu (%s).\n" % os.path.join(
            self.tmp, "data", "applications", "rs-rearmed-learn-play.desktop")))
        self.assertIn("in the applications menu", read(os.path.join(self.lp, "logs", "installer.log")))
        self.assertEqual(read(os.path.join(self.home, "app", "RS_Re-ARMed.AppImage")), "the app")
        entry = read(os.path.join(self.tmp, "data", "applications", "rs-rearmed-learn-play.desktop"))
        self.assertIn("Name=RS Re-ARMed Learn & Play\n", entry)
        self.assertIn(" --home \"%s\" run --learn-play\n" % self.home, entry)  # (not the usual home: named)
        self.assertIn("StartupWMClass=rs-rearmed-learn-play\n", entry)
        icon = os.path.join(self.tmp, "data", "icons", "hicolor", "scalable", "apps", "rs-rearmed.svg")
        self.assertTrue(os.path.isfile(icon))
        self.assertIn("\nIcon=%s\n" % icon, entry)  # (by its path, as RS Re-ARMed's entry: rs_install.entry_icon)
        # and not the Mac game's, which its own setup adds
        self.assertFalse(os.path.exists(os.path.join(self.tmp, "data", "applications", "rs-rearmed.desktop")))

    def test_microsofts_c_runtime_when_asked(self):
        self.windows_game(self.depot)
        os.environ["LP_MSCRT"] = "1"
        self.setup()
        self.assertIn("Microsoft's vcredist_x86.exe", sys.stdout.getvalue())  # (Steam has none here)
        image = os.path.join(self.lp, "image")
        self.assertEqual(sorted(os.listdir(os.path.join(image, "dlls"))), ["msvcp100.dll", "msvcr100.dll"])
        self.assertEqual(read(os.path.join(image, "rs2014_lp")), "program linked with host 1 and Microsoft's")
        self.assertEqual(rs_lp.linked(self.lp)["crt"], rs_lp.MICROSOFTS)
        os.environ.pop("LP_MSCRT")
        self.setup()  # Install Again
        self.assertEqual(read(os.path.join(image, "rs2014_lp")), "program linked with host 1 and runtime 1")
        self.assertFalse(os.path.exists(os.path.join(self.lp, "build", "dlls")))  # (nor are its copies left)
        os.environ.pop("LP_MSCRT")
        os.remove(self.crt)  # an AppImage made without it
        self.setup()
        self.assertEqual(read(os.path.join(image, "rs2014_lp")), "program linked with host 1 and our runtime")
        self.assertEqual(rs_lp.linked(self.lp)["crt"], lp_driver.OURS)

    def test_microsofts_d3dx_when_asked(self):
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        with mock.patch.dict(os.environ, {"LP_BUILD_D3DX": "1", "LP_MSCRT": "1"}):
            self.setup()
        self.assertEqual(sorted(os.listdir(os.path.join(self.lp, "image", "dlls"))),
                         ["D3DCompiler_42.dll", "d3dx9_42.dll", "msvcp100.dll", "msvcr100.dll"])

    def test_a_folder_given(self):
        game = self.windows_game(os.path.join(self.tmp, "from-a-pc"))
        self.fx.install_steam_redist()
        self.setup(game=game)
        self.assertTrue(rs_lp.installed(self.lp))

    def test_no_download_says_the_console_command(self):
        with self.assertRaises(rs_install.Failure) as e:
            self.setup(no_download=True)
        self.assertEqual(e.exception.code, 1)
        self.assertIn("download_depot 221680 221683 %s" % self.cfg["depot_manifest"], str(e.exception))

    def test_steam_download_fails(self):
        """Steam's failures past its retries end the setup with words, not a traceback."""
        with mock.patch.object(gamefiles, "DepotDownload", lambda *a, **k: mock.Mock()), \
                mock.patch.object(gamefiles, "depot_wait", side_effect=gamefiles.Failure(
                    "Steam says the download failed: No connection to content servers")):
            with self.assertRaises(rs_install.Failure) as e:
                self.setup()
        self.assertEqual(e.exception.code, 1)
        self.assertIn("No connection to content servers", str(e.exception))
        self.assertIn("Install again when Steam can download", str(e.exception))
        self.assertFalse(self.built)

    def test_another_build_of_the_game(self):
        self.windows_game(self.depot, exe=b"MZ another build " * 120)
        with self.assertRaises(rs_install.Failure) as e:
            self.setup()
        self.assertEqual(e.exception.code, 2)
        self.assertIn("different build", str(e.exception))

    def test_no_seed(self):
        """Said first, before Steam is asked for the game (here there is none to find)."""
        with mock.patch.object(lp_install, "seed_file", lambda arg=None: None), \
                mock.patch.object(gamefiles, "DepotDownload", side_effect=AssertionError("asked Steam")):
            with self.assertRaises(rs_install.Failure) as e:
                self.setup()
        self.assertEqual(e.exception.code, 2)
        self.assertIn("no seed.bin", str(e.exception))
        self.assertFalse(self.built)

    def test_no_compiler_is_said_before_steam_is_asked(self):
        self.no_compiler = "No compiler found. Install one."
        with mock.patch.object(rs_lp, "lp_game") as steam, self.assertRaises(rs_install.Failure) as e:
            self.setup()
        self.assertEqual((str(e.exception), e.exception.code), (self.no_compiler, 2))
        steam.assert_not_called()

    def test_a_build_folder_with_a_space_is_refused_before_steam_is_asked(self):
        """... from the home (--home, $XDG_DATA_HOME) or $RS_BUILD_DIR, with what to do. A home with a space is fine
        where the build has a folder of its own, now or since an earlier setup."""
        spaced = os.path.join(self.tmp, "My Games", "rs-rearmed")
        build = os.path.join(self.tmp, "build-here")

        def refused(**kw):
            with mock.patch.object(rs_lp, "lp_game", side_effect=AssertionError("asked Steam")), \
                    self.assertRaises(rs_install.Failure) as e:
                self.setup(**kw)
            self.assertEqual(e.exception.code, 2)
            self.assertIn("Learn & Play can't be built in a folder with a space in its path (%s" % self.tmp,
                          str(e.exception))
            return str(e.exception)
        os.environ["APPIMAGE"] = "/downloads/RS_Re-ARMed.AppImage"
        self.assertIn("\n\nRS_BUILD_DIR=%s/rs-rearmed-build /downloads/RS_Re-ARMed.AppImage --home '%s' installer"
                      % (self.user, spaced), refused(home=spaced))
        os.environ.pop("APPIMAGE")
        os.environ.pop("RS_NATIVE_HOME", None)
        with mock.patch.dict(os.environ, {"XDG_DATA_HOME": os.path.dirname(spaced)}):
            refused(home=None)
        os.environ["RS_BUILD_DIR"] = os.path.join(self.tmp, "My Disk")
        self.assertIn("Choose another build folder (RS_BUILD_DIR in a terminal)", refused())
        self.assertFalse(self.built)
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        os.environ["RS_BUILD_DIR"] = build
        self.assertEqual(self.setup(home=spaced), 0)
        os.environ.pop("RS_BUILD_DIR")
        self.assertEqual(self.setup(home=spaced), 0)
        self.assertEqual([a[4] for a in self.built], 2 * [os.path.join(build, "win-x86", "lp")])

    def test_no_seed_with_an_image_made_before(self):
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        write(os.path.join(self.lp, "build", "image", "Rocksmith2014.exe"), self.image)
        with mock.patch.object(lp_install, "seed_file", lambda arg=None: None):
            self.assertEqual(self.setup(), 0)

    def test_offered_in_the_window(self):
        self.assertTrue(rs_lp.offered(self.home))  # (the program's part and a seed)
        with mock.patch.object(lp_install, "seed_file", lambda arg=None: None):
            self.assertFalse(rs_lp.offered(self.home))  # an AppImage built without RS_LP_SEED
            write(os.path.join(self.lp, "build", "image", "Rocksmith2014.exe"), self.image)
            self.assertTrue(rs_lp.offered(self.home))
        with mock.patch.object(rs_lp, "host_dir", side_effect=rs_install.Failure("no program", 2)):
            self.assertFalse(rs_lp.offered(self.home))

    def test_an_image_from_an_earlier_run_is_kept(self):
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        write(os.path.join(self.lp, "build", "image", "Rocksmith2014.exe"), self.image)
        with mock.patch.object(lp_install, "game_image", side_effect=AssertionError("made again")):
            self.setup()
        self.assertIn("made by an earlier run", sys.stdout.getvalue())

    def test_a_failed_build_installs_nothing(self):
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        with self.assertRaises(rs_install.Failure):
            rs_lp.setup(self.args(), run_child=lambda argv, progress: 1)
        self.assertFalse(rs_lp.installed(self.lp))

    def test_a_build_that_fills_the_disk_says_so(self):
        human = lambda n: "%d MB" % (n >> 20)  # noqa: E731
        with mock.patch.object(rs_lp, "free_bytes", lambda path: 3 << 20):
            e = rs_lp.build_stopped(human, "/there", 1)
        self.assertIn("The disk is full: 3 MB free in /there", str(e))
        with mock.patch.object(rs_lp, "free_bytes", lambda path: 9 << 30):
            e = rs_lp.build_stopped(human, "/there", 1)
        self.assertIn("did not finish", str(e))

    def test_no_room_for_the_build(self):
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        rooms = [1 << 60, 1 << 20]  # (enough before the download, which took it)
        with mock.patch.object(rs_lp, "free_bytes", lambda path: rooms.pop(0)), \
                mock.patch.dict(self.cfg, build_disk_bytes=1 << 30):
            with self.assertRaises(rs_install.Failure) as e:
                self.setup()
            self.assertEqual((e.exception.code, rooms), (4, []))
            rooms.append(1 << 20)
            with mock.patch.object(rs_lp, "lp_game") as steam, self.assertRaises(rs_install.Failure) as e:
                self.setup()
        self.assertIn("isn't enough free space for the build", str(e.exception))
        steam.assert_not_called()  # (said before it is asked, where it is known by then)
        self.assertFalse(self.built)

    def test_no_openssl_is_said_first(self):
        with mock.patch.object(rs_install.shutil, "which", lambda name, *a, **k: None), \
                mock.patch.object(rs_lp, "lp_game", side_effect=AssertionError("asked Steam")):
            for step in (self.setup, lambda: rs_lp.refresh(self.args())):
                with self.assertRaisesRegex(rs_install.Failure, "needs the openssl program"):
                    step()

    def test_a_build_folder_given_once_is_kept(self):
        """RS_BUILD_DIR, given to one setup, is where the starts from the menu and the window's Install Again, which have
        no such variable, find the build's files."""
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        disk = os.path.join(self.tmp, "other-disk")
        os.environ["RS_BUILD_DIR"] = disk
        self.assertEqual(self.setup(), 0)
        work = os.path.join(disk, "win-x86", "lp")
        self.assertEqual(self.built[0][4], work)
        self.assertFalse(os.path.exists(os.path.join(self.lp, "build")))
        os.environ.pop("RS_BUILD_DIR")
        self.assertEqual(rs_lp.build_dir(self.lp), os.path.join(disk, "win-x86"))
        self.assertEqual(self.setup(), 0)
        self.assertEqual(self.built[1][4], work)
        write(os.path.join(self.host, "lp-host.o"), b"host 2")
        with mock.patch.object(rs_install, "tell") as tell, mock.patch.object(rs_install, "run_log"):
            rs_lp.run(self.args(), execve=lambda *a: None, run_child=self.driver)
        tell.assert_not_called()
        self.assertEqual(self.built[2][3:5], ["relink", work])
        os.rename(disk, disk + "-away")  # (its disk not connected: the home's folder, which can be built in)
        self.assertEqual(rs_lp.build_dir(self.lp), os.path.join(self.lp, "build"))
        with mock.patch.object(rs_lp, "lp_game") as steam, self.assertRaises(rs_install.Failure) as e:
            self.setup()  # (not built a second time there without a word: the disk's build would be lost from sight)
        steam.assert_not_called()
        self.assertIn("The game was built in %s, which isn't there now. Connect its disk" % os.path.dirname(work),
                      str(e.exception))
        self.assertIn("delete %s" % os.path.join(self.lp, "build-dir"), str(e.exception))
        write(os.path.join(self.host, "lp-host.o"), b"host 3")
        with mock.patch.object(rs_install, "tell") as tell, mock.patch.object(rs_install, "run_log"):
            rs_lp.run(self.args(), execve=lambda *a: None, run_child=self.driver)
            self.assertIn("Connect its disk, then start the game again", tell.call_args[0][0])
            self.assertIn("The version built before starts now", tell.call_args[0][0])
            self.assertEqual(len(self.built), 3)
            tell.reset_mock()
            os.rename(disk + "-away", disk)
            rs_lp.run(self.args(), execve=lambda *a: None, run_child=self.driver)
            tell.assert_not_called()
        self.assertEqual(self.built[3][3:5], ["relink", work])
        os.environ["RS_BUILD_DIR"] = os.path.join(self.tmp, "a-third")  # (given again: it takes the first one's place)
        self.assertEqual(self.setup(), 0)
        os.environ.pop("RS_BUILD_DIR")
        self.assertEqual(rs_lp.build_dir(self.lp), os.path.join(self.tmp, "a-third", "win-x86"))
        write(os.path.join(self.lp, "build-dir"), b"\xff\xfe\x80")  # (damaged: as none)
        self.assertEqual(rs_lp.build_dir(self.lp), os.path.join(self.lp, "build"))
        self.assertIsNone(rs_lp.build_away(self.lp))

    def test_again_keeps_the_players_things(self):
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        self.setup()
        write(os.path.join(self.lp, "userdata", "Rocksmith.ini"), "[Audio]\nLatencyBuffer=2\n")
        write(os.path.join(self.lp, "image", "stale"), b"x")
        self.setup()
        self.assertEqual(read(os.path.join(self.lp, "userdata", "Rocksmith.ini")), "[Audio]\nLatencyBuffer=2\n")
        self.assertFalse(os.path.exists(os.path.join(self.lp, "image", "stale")))

    def test_a_refresh_takes_new_songs(self):
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        self.setup()
        write(os.path.join(self.depot, "dlc", "new_p.psarc"), b"new song")
        self.assertEqual(rs_install.main(["--home", self.home, "refresh", "--learn-play", "--no-dlc"]), 0)
        self.assertEqual(read(os.path.join(self.lp, "game", "dlc", "new_p.psarc")), "new song")

    def test_a_refresh_before_a_setup(self):
        with self.assertRaises(rs_install.Failure) as e:
            rs_lp.refresh(self.args())
        self.assertEqual(e.exception.code, 3)

    def test_the_mac_games_wrong_account_box_points_at_learn_play(self):
        self.assertIn("setup --learn-play", gamefiles.GUIDE["wrong-account-mac"][1])


class Start(Base):
    def setUp(self):
        super().setUp()
        self.kept = []  # (the log is kept by a start in a process of its own: test_the_log_on_a_terminal_too)
        p = mock.patch.object(rs_install, "run_log", lambda logs, name: self.kept.append((logs, name)))
        p.start()
        self.addCleanup(p.stop)

    def installed(self):
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        self.setup()
        self.built.clear()

    def test_the_graphics_card_chosen_is_the_starts(self):
        """Settings and switches' Graphics card, in learn-play/options.env (rs_cards.py)."""
        import rs_cards
        self.installed()
        write(os.path.join(self.lp, "options.env"), "RS_GRAPHICS_CARD=1002:67b1\n")
        card = {"id": "1002:67b1", "at": "0000:03:00.0", "driver": "amdgpu", "node": "/dev/dri/renderD128"}
        for here, value, dri in (([card], "1002:67b1", "pci-0000_03_00_0"), ([], "auto", None)):
            with mock.patch.object(rs_cards, "cards", return_value=here), \
                    mock.patch.object(rs_cards, "opengl_starts", return_value=True), \
                    mock.patch.dict(os.environ):
                for k in rs_cards.OTHERS + (rs_cards.KEY,):
                    os.environ.pop(k, None)
                env = self.run_()[2]
            self.assertEqual((env.get("RS_GRAPHICS_CARD"), env.get("DRI_PRIME")), (value, dri))

    def run_(self, **kw):
        calls = []
        rs_lp.run(self.args(**kw), execve=lambda path, argv, env: calls.append((path, argv, env)), run_child=self.driver)
        return calls[0]

    def test_not_set_up(self):
        with self.assertRaises(rs_install.Failure) as e:
            self.run_()
        self.assertEqual(e.exception.code, 3)
        self.assertIn("setup --learn-play", str(e.exception))

    def test_the_program_with_its_home_and_steam(self):
        self.installed()
        write(os.path.join(self.steam, "userdata", "123", "221680", "remote", "profile"), b"p")
        write(os.path.join(self.steam, "userdata", "123", "221680", "remote", "crd"), b"secret")
        path, argv, env = self.run_(rest=["-x"])
        self.assertEqual(path, os.path.join(self.lp, "image", "rs2014_lp"))
        self.assertEqual(argv[1:], ["-x"])
        self.assertEqual((env["LP_HOME"], env["RS_NATIVE_HOME"], env["RS_STEAM_DIR"], env["SDL_APP_ID"]),
                         (self.lp, self.home, self.steam, "rs-rearmed-learn-play"))
        saves = os.path.join(self.lp, "steam", "123", "221680", "remote")
        self.assertTrue(os.path.isfile(os.path.join(saves, "profile")))
        self.assertFalse(os.path.exists(os.path.join(saves, "crd")))
        self.assertFalse(self.built)  # linked with this host already
        self.assertEqual(self.kept, [(os.path.join(self.lp, "logs"), "RS Re-ARMed Learn & Play")])

    def test_a_log_file_of_its_own_wins(self):
        """LP_LOG_TO: the program writes its log there (lp_main.c), and last-run.log is left as it was."""
        self.installed()
        os.environ["LP_LOG_TO"] = os.path.join(self.tmp, "mine.log")
        self.run_()
        self.assertEqual(self.kept, [])

    def test_the_log_on_a_terminal_too(self):
        """As the Mac game's start (test_rs_install's test_the_start_runs_the_program_with_the_image_and_the_copy):
        logs/last-run.log has the program's output after a line of its own, all of it where it would go nowhere and
        a copy of what goes to a terminal or a file, the run before's kept as previous-run.log."""
        self.installed()
        program = os.path.join(self.lp, "image", "rs2014_lp")
        write(program, "#!/bin/sh\necho \"out: $@\"\necho \"err: $LP_HOME\" >&2\n")
        os.chmod(program, 0o755)
        argv = [sys.executable, "-I", os.path.join(HERE, "rs_install.py"), "--home", self.home, "--steam", self.steam,
                "run", "--learn-play"]
        env = dict(os.environ, RS_ALLOW_ROOT="1")  # (a container's root)
        logs = os.path.join(self.lp, "logs")

        def log(name, lines):  # (the copy's helper ends just after the program)
            for _ in range(200):
                if os.path.isfile(os.path.join(logs, name)) and \
                        read(os.path.join(logs, name)).count("\n") >= lines:
                    break
                time.sleep(0.05)
            return read(os.path.join(logs, name))
        first = subprocess.run(argv + ["--", "-first"], env=env, stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL, timeout=20)
        self.assertEqual(first.returncode, 0)
        first_log = log("last-run.log", 4)
        self.assertTrue(first_log.startswith("RS Re-ARMed Learn & Play v%s on Linux — " % rs_install.version()),
                        first_log)
        self.assertIn("[steam] Steam's folder: ", first_log)
        self.assertIn("out: -first\nerr: %s\n" % self.lp, first_log)
        second = subprocess.run(argv, env=env, capture_output=True, text=True, timeout=20)
        self.assertEqual(second.returncode, 0, second.stderr)
        self.assertEqual(second.stdout, "out: \n")
        self.assertIn("err: %s\n" % self.lp, second.stderr)
        second_log = log("last-run.log", 4)
        self.assertTrue(second_log.startswith("RS Re-ARMed Learn & Play v"), second_log)
        self.assertIn("out: \n", second_log)
        self.assertIn("err: %s\n" % self.lp, second_log)
        self.assertNotIn("-first", second_log)
        self.assertEqual(read(os.path.join(logs, "previous-run.log")), first_log)

    def test_a_newer_program_makes_the_menu_overlay_again(self):
        """Learn & Play's copy, as the Mac game's (rs_install.menu_overlay): its overlay made again, for Learn & Play,
        at the first start of a program whose cache_overlay.py is another."""
        self.installed()
        game = os.path.join(self.lp, "game")
        stamp = os.path.join(game, ".rearmed", "overlay-tool")
        self.assertEqual(read(stamp).strip(), rs_install.overlay_stamp())  # the setup's
        gamefiles.cache_overlay.mark_players(game, True)  # (as a cache that can be read leaves it)
        made = []
        with mock.patch.object(gamefiles.cache_overlay, "make", lambda g, e, p: made.append((g, e, p)) or ["a"]), \
                self.stderr() as err:
            self.run_()
            self.assertEqual(made, [])  # the same program: nothing
            write(stamp, "an older program's\n")
            self.run_()
            self.run_()
        self.assertEqual(made, [(game, "learn-play", True)])  # once (players 3 and 4 are on by default)
        self.assertIn("[menus] the menu overlay made again by this version (1 files)", err.read())
        write(stamp, "an older program's\n")
        self.assertEqual(rs_lp.refresh(self.args()), 0)
        self.assertEqual(read(stamp).strip(), rs_install.overlay_stamp())  # (a refresh makes it)

    def test_an_older_program_keeps_its_menu_overlay(self):
        """A relink refused or failed, or an AppImage without Learn & Play's part: the program of the version before
        starts, so the menus stay that version's until it is linked or built again. Players 3 and 4 switched off are
        taken out even so."""
        self.installed()
        game, overlay, made = os.path.join(self.lp, "game"), gamefiles.cache_overlay, []
        stamp = os.path.join(game, ".rearmed", "overlay-tool")
        write(stamp, "an older program's\n")
        write(os.path.join(self.host, "lp-host.o"), b"host 2")

        def make(g, edition, players):
            made.append(players)
            overlay.mark_players(g, players)
            return ["a"]

        def start(child):
            made.clear()
            with self.stderr(), mock.patch.object(rs_install, "tell"):
                rs_lp.run(self.args(), execve=lambda *a: None, run_child=child)
            return list(made)
        with mock.patch.object(overlay, "make", make), mock.patch.dict(os.environ):
            os.environ.pop("RS_MODS_PLAYERS", None)
            overlay.mark_players(game, False)  # (made before players 3 and 4)
            for code in (lp_driver.EXIT_REBUILD, lp_driver.EXIT_NO_LINK, 1):
                self.assertEqual(start(lambda argv, p: code), [])
            with mock.patch.object(rs_lp, "host_dir", side_effect=rs_install.Failure("none", 2)):
                self.assertEqual(start(self.driver), [])
            self.assertEqual(read(stamp), "an older program's\n")
            overlay.mark_players(game, True)
            os.environ["RS_MODS_PLAYERS"] = "2"
            self.assertEqual(start(lambda argv, p: 1), [False])
            self.assertEqual(start(lambda argv, p: 1), [])
            os.environ.pop("RS_MODS_PLAYERS")
            self.assertEqual(start(self.driver), [True])  # (linked again: this version's)

    def test_the_menu_overlay_follows_the_number_of_players(self):
        """Players 3 and 4, on by default, switched off or on on Learn & Play's page (its options.env) or in the
        environment, which wins, as its program reads them: the overlay made again once, with them or not, as the Mac
        game's start does it."""
        self.installed()
        game, overlay, made = os.path.join(self.lp, "game"), gamefiles.cache_overlay, []

        def make(g, edition, players):
            made.append((edition, players))
            overlay.mark_players(g, players)
            return ["a"]

        def start():
            made.clear()
            with self.stderr() as err:
                self.run_()
            return list(made), [n for n in err.read().splitlines() if n.startswith("[menus]")]
        options = os.path.join(self.lp, "options.env")
        with mock.patch.object(overlay, "make", make), mock.patch.dict(os.environ):
            os.environ.pop("RS_MODS_PLAYERS", None)
            overlay.mark_players(game, False)  # (a copy from before they were on)
            self.assertEqual(start(), ([("learn-play", True)],
                                       ["[menus] the menu overlay made again with players 3 and 4 (1 files)"]))
            self.assertEqual(start(), ([], []))
            write(options, "RS_MODS_PLAYERS=2\n")
            self.assertEqual(start(), ([("learn-play", False)],
                                       ["[menus] the menu overlay made again without players 3 and 4 (1 files)"]))
            self.assertEqual(start(), ([], []))
            self.assertFalse(overlay.players_marked(game))
            os.environ["RS_MODS_PLAYERS"] = "3"  # (the environment's wins)
            self.assertEqual(start()[0], [("learn-play", True)])
            os.environ["RS_MODS_PLAYERS"] = ""  # (set empty: options.env's)
            self.assertEqual(start()[0], [("learn-play", False)])

    def test_the_performance_overlay_is_mangohud(self):
        """RS_METAL_HUD=1 from Learn & Play's options.env, or the environment's, which wins: the program in MangoHud,
        as the Mac game's start has it."""
        self.installed()
        bin_ = os.path.join(self.tmp, "hud-bin")
        hud = os.path.join(bin_, "mangohud")
        write(hud, "#!/bin/sh\n")
        os.chmod(hud, 0o755)
        program = os.path.join(self.lp, "image", "rs2014_lp")
        with mock.patch.dict(os.environ, {"PATH": bin_}), self.stderr():
            os.environ.pop("RS_METAL_HUD", None)
            self.assertEqual(self.run_(rest=["-x"])[1], [program, "-x"])  # (off)
            write(os.path.join(self.lp, "options.env"), "RS_METAL_HUD=1\n")
            path, argv, _ = self.run_(rest=["-x"])
            self.assertEqual((path, argv), (hud, [hud, "--dlsym", program, "-x"]))
            os.environ["RS_METAL_HUD"] = "0"
            self.assertEqual(self.run_()[1], [program])
            write(os.path.join(self.lp, "options.env"), "RS_METAL_HUD=0\n")
            os.environ["RS_METAL_HUD"] = "1"
            self.assertEqual(self.run_()[1], [hud, "--dlsym", program])

    def test_linked_again_after_the_appimage_changed(self):
        self.installed()
        write(os.path.join(self.host, "lp-host.o"), b"host 2")
        write(os.path.join(self.libs, "libRSAudioPipewire.so"), b"new module")
        self.run_()
        self.assertEqual(self.built[0][3], "relink")
        image = os.path.join(self.lp, "image")
        self.assertEqual(read(os.path.join(image, "rs2014_lp")), "program linked with host 2 and runtime 1")
        self.assertEqual(read(os.path.join(image, "libRSAudioPipewire.so")), "new module")
        self.assertFalse(rs_lp.relink_needed(self.lp, self.host))

    def test_another_c_runtime_is_a_link(self):
        def started(**env):
            os.environ.pop("LP_MSCRT", None)
            with mock.patch.dict(os.environ, env):
                path, _, _ = self.run_()
            self.assertTrue(all(a[3] == "relink" for a in self.built))
            return read(path), len(self.built)
        self.installed()
        linked = os.path.join(self.lp, "image", ".linked")
        st = json.loads(read(linked))
        del st["crt"]  # an earlier version's home: Microsoft's, translated with the game
        write(linked, json.dumps(st))
        self.assertEqual(started(), ("program linked with host 1 and runtime 1", 1))
        self.assertEqual(started(), ("program linked with host 1 and runtime 1", 1))
        write(self.crt, b"a player's own runtime")
        self.assertEqual(started(), ("program linked with host 1 and a player's own runtime", 2))
        # Microsoft's when asked, and from then on, over an update too, until LP_MSCRT=0
        self.assertEqual(started(LP_MSCRT="1"), ("program linked with host 1 and Microsoft's", 3))
        self.assertEqual(started(), ("program linked with host 1 and Microsoft's", 3))
        write(os.path.join(self.libs, "libRSOpenGL.so"), b"new")
        self.assertEqual(started(), ("program linked with host 1 and Microsoft's", 3))
        write(os.path.join(self.host, "lp-host.o"), b"host 2")
        self.assertEqual(started(), ("program linked with host 2 and Microsoft's", 4))
        self.assertEqual(started(LP_MSCRT="0"), ("program linked with host 2 and a player's own runtime", 5))
        self.assertEqual(started(), ("program linked with host 2 and a player's own runtime", 5))
        # an AppImage without that part: ours, which is in lp-host.o
        os.remove(self.crt)
        self.assertEqual(started(), ("program linked with host 2 and our runtime", 6))
        self.assertEqual(started(), ("program linked with host 2 and our runtime", 6))

    def test_a_second_start_while_the_program_is_linked_again(self):
        """The first start after an update links the program again before there is a game to be found by its name: a
        second one then (Play clicked twice) starts nothing, and nor does a setup or a refresh."""
        self.installed()
        write(os.path.join(self.host, "lp-host.o"), b"host 2")
        started, refused = [], []

        def execve(path, argv, env):
            started.append(read(path))

        def linking(argv, progress):
            for step in (lambda: rs_lp.run(self.args(), execve=execve, run_child=lambda a, p: 1), self.setup,
                         lambda: rs_lp.refresh(self.args())):
                with self.assertRaises(rs_install.Failure) as e:
                    step()
                refused.append(str(e.exception))
            return self.driver(argv, progress)
        with self.stderr():
            rs_lp.run(self.args(), execve=execve, run_child=linking)
        self.assertEqual(started, ["program linked with host 2 and runtime 1"])
        self.assertEqual(refused, [
            "RS Re-ARMed Learn & Play is already running, or still starting. Give it a moment."] + 2 * [
            "RS Re-ARMed Learn & Play is running, or still starting: quit the game first."])
        self.assertEqual([a[3] for a in self.built], ["relink"])
        self.run_()  # (and with that over, the next one starts)

    def test_the_game_keeps_the_lock_and_it_goes_when_the_game_does(self):
        """... also when the game is killed, and whatever helper of the start's is still there."""
        self.installed()
        program, said = os.path.join(self.lp, "image", "rs2014_lp"), os.path.join(self.tmp, "started")
        write(program, "#!/bin/sh\necho $$ > \"%s\"\nexec sleep 60\n" % said)
        os.chmod(program, 0o755)
        argv = [sys.executable, "-I", os.path.join(HERE, "rs_install.py"), "--home", self.home, "--steam", self.steam,
                "run", "--learn-play"]
        env = dict(os.environ, RS_ALLOW_ROOT="1")  # (a container's root)
        for _ in range(2):
            game = subprocess.Popen(argv, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            self.addCleanup(game.stdout.close)
            self.addCleanup(game.kill)
            for _ in range(200):
                if os.path.exists(said) and read(said):
                    break
                time.sleep(0.05)
            self.assertEqual(read(said), "%d\n" % game.pid)  # (the start itself became the game)
            second = subprocess.run(argv, env=env, capture_output=True, text=True, timeout=20)
            self.assertEqual(second.returncode, 1)
            self.assertIn("already running, or still starting", second.stderr)
            game.kill()
            game.wait(timeout=20)
            os.unlink(said)
        helpers, popen = [], subprocess.Popen
        with rs_install.one_game(self.lp, "learn-play"), mock.patch.object(
                rs_install.subprocess, "Popen", lambda *a, **k: helpers.append(popen(*a, **k)) or helpers[-1]):
            self.assertTrue(rs_install.keep_quantum(-1, -1))
        self.addCleanup(helpers[0].wait)
        self.addCleanup(helpers[0].kill)
        self.assertIsNone(helpers[0].poll())
        rs_install.no_game(self.lp, "learn-play")

    def test_a_game_found_by_its_name_or_a_file_system_without_locks(self):
        self.installed()
        with mock.patch.object(rs_install, "game_running", lambda edition=None: edition == "learn-play"):
            with self.assertRaisesRegex(rs_install.Failure, "Learn & Play is already running[.]$"):
                self.run_()  # (another home's, or a version's without the lock)
        with mock.patch.object(rs_install.fcntl, "flock", side_effect=OSError(errno.ENOLCK, "No locks available")):
            self.run_()
            with mock.patch.object(rs_install, "game_running", lambda edition=None: True), \
                    self.assertRaisesRegex(rs_install.Failure, "^RS Re-ARMed is already running[.]$"):
                with rs_install.one_game(self.home):
                    self.fail("two games")

    def test_new_libraries_with_the_same_host_are_put_beside_the_program(self):
        self.installed()
        write(os.path.join(self.libs, "libRSOpenGL.so"), b"fixed renderer")
        self.assertFalse(rs_lp.relink_needed(self.lp, self.host))
        self.assertTrue(rs_lp.libraries_changed(self.lp, self.host))
        path, _, _ = self.run_()
        self.assertEqual(self.built, [])  # (no relink: lp-host.o is the same)
        self.assertEqual(read(path), "program linked with host 1 and runtime 1")
        self.assertEqual(read(os.path.join(self.lp, "image", "libRSOpenGL.so")), "fixed renderer")
        self.assertFalse(rs_lp.libraries_changed(self.lp, self.host))

    def test_new_libraries_that_cannot_be_copied_leave_the_program_as_it_was(self):
        """... and so does a relink's program: the start goes on with what it had, and says so."""
        self.installed()
        write(os.path.join(self.libs, "libRSOpenGL.so"), b"fixed renderer")
        full = mock.patch.object(rs_lp, "put", side_effect=OSError(28, "No space left on device"))
        with full, self.stderr() as err:
            path, _, _ = self.run_()
        self.assertEqual(read(path), "program linked with host 1 and runtime 1")
        self.assertIn("libraries were not put beside Learn & Play's program: [Errno 28] No space left", err.read())
        self.assertTrue(rs_lp.libraries_changed(self.lp, self.host))  # (tried again at the next start)
        write(os.path.join(self.host, "lp-host.o"), b"host 2")
        with full, self.stderr() as err:
            path, _, _ = self.run_()
        self.assertEqual(read(path), "program linked with host 1 and runtime 1")
        self.assertIn("[lp] not linked again", err.read())

    def test_a_relink_with_nothing_to_link_from_says_to_install_again(self):
        """... and the program linked before starts, with its own libraries."""
        self.installed()
        shutil.rmtree(os.path.join(self.lp, "build", "lp", "out"))
        write(os.path.join(self.host, "lp-host.o"), b"host 2")
        write(os.path.join(self.libs, "libRSOpenGL.so"), b"new")
        with self.stderr() as err, mock.patch.object(rs_install, "tell") as tell:
            path, _, _ = self.run_()
        self.assertEqual(path, os.path.join(self.lp, "image", "rs2014_lp"))
        self.assertEqual(read(path), "program linked with host 1 and runtime 1")
        self.assertEqual(read(os.path.join(self.lp, "image", "libRSOpenGL.so")), "libRSOpenGL.so")
        tell.assert_called_once()  # (in a window: a start from the menu has no terminal)
        self.assertIn("Open the installer, choose Game: Learn & Play and click Install Again", tell.call_args[0][0])
        self.assertIn("The version built before starts now", tell.call_args[0][0])
        self.assertFalse(tell.call_args[1]["error"])
        self.assertNotIn("not linked again", err.read())
        self.assertTrue(rs_lp.relink_needed(self.lp, self.host))  # (tried again at the next start)

    def ini(self, *folder):
        return os.path.join(self.lp, *folder, "Rocksmith.ini")

    def test_the_latency_buffer_goes_into_the_games_ini(self):
        self.installed()
        own, came = self.ini("userdata", "game"), self.ini("game")
        write(os.path.join(self.lp, "options.env"), "RS_LATENCY_BUFFER=2\n")
        if os.path.exists(came):
            os.remove(came)
        self.run_()
        self.assertFalse(os.path.exists(own))  # none of the game's yet: it makes its own at its first start
        write(came, b"[Audio]\r\nExclusiveMode=1\r\nLatencyBuffer=4\r\n[Net]\r\nUseProxy=1\r\n")
        self.run_()
        with open(own, "rb") as f:  # (its line ends kept, and nothing else changed)
            self.assertEqual(f.read(), b"[Audio]\r\nLatencyBuffer=2\r\nExclusiveMode=1\r\n[Net]\r\nUseProxy=1\r\n")
        self.assertIn("LatencyBuffer=4", read(came))  # the copy's stays as it came
        write(own, "[Audio]\nLatencyBuffer=3\n")
        write(os.path.join(self.lp, "options.env"), "RS_LATENCY_BUFFER=99\n")
        self.run_()
        self.assertEqual(read(own), "[Audio]\nLatencyBuffer=3\n")  # not a value: the game's own choice
        with mock.patch.dict(os.environ, {"RS_LATENCY_BUFFER": "1"}):  # the environment's first, as in the program
            self.run_()
        self.assertEqual(read(own), "[Audio]\nLatencyBuffer=1\n")

    def test_a_latency_buffer_that_can_not_be_written_does_not_stop_the_start(self):
        self.installed()
        own = self.ini("userdata", "game")
        write(own, "[Audio]\nLatencyBuffer=3\n")
        write(os.path.join(self.lp, "options.env"), "RS_LATENCY_BUFFER=2\n")
        os.mkdir(own + ".new")  # (in the way of the write, for root too)
        with self.stderr() as err:
            path, _, _ = self.run_()
        self.assertEqual(path, os.path.join(self.lp, "image", "rs2014_lp"))
        self.assertEqual(read(own), "[Audio]\nLatencyBuffer=3\n")
        self.assertIn("the latency buffer was not set in Rocksmith.ini", err.read())

    def test_pipewire_and_wifi_for_the_run(self):
        """The Mac game's start's two, given Learn & Play's switches, its ini's folder and the home's mark."""
        self.installed()
        write(self.ini("userdata", "game"), "[Audio]\nLatencyBuffer=1\n")
        write(os.path.join(self.lp, "options.env"), "RS_AUDIO_MIN_QUANTUM=1\nRS_AUDIO_FRAMES=64\nRS_WWISE_BLOCK=64\n"
              "RS_WIFI_POWER_SAVE_OFF=1\n")
        seen = []
        with mock.patch.object(rs_install, "lower_quantum", lambda game, env, notes: seen.append((game, dict(env)))), \
                mock.patch.object(rs_install, "wifi_awake", lambda env, notes, mark: seen.append((mark, dict(env)))):
            self.run_()
        env = {"RS_AUDIO_MIN_QUANTUM": "1", "RS_AUDIO_FRAMES": "64", "RS_WWISE_BLOCK": "64",
               "RS_AUDIO_ONE_CALLBACK": "", "RS_WIFI_POWER_SAVE_OFF": "1"}
        self.assertEqual(seen, [(os.path.join(self.lp, "userdata", "game"), env),
                                (os.path.join(self.home, "logs", rs_install.WIFI_MARK), env)])
        self.assertTrue(os.path.isdir(os.path.join(self.home, "logs")))

    def test_pipewire_and_wifi_on_a_steam_deck(self):
        """On there without a word of the player's; off where they switched it off."""
        self.installed()
        seen = []
        with mock.patch.object(rs_install, "lower_quantum", lambda game, env, notes: seen.append(dict(env))), \
                mock.patch.object(rs_install, "wifi_awake", lambda env, notes, mark: None), \
                mock.patch.object(rs_settings, "steam_deck", return_value=True):
            self.run_()
            write(os.path.join(self.lp, "options.env"), "RS_AUDIO_MIN_QUANTUM=0\n")
            self.run_()
        self.assertEqual([(e["RS_AUDIO_MIN_QUANTUM"], e["RS_WIFI_POWER_SAVE_OFF"]) for e in seen],
                         [("1", "1"), ("0", "1")])

    def test_a_relink_that_calls_for_a_build_says_to_install_again(self):
        """(the driver's exit 4: the kept archives were translated another way)"""
        self.installed()
        write(os.path.join(self.host, "lp-host.o"), b"host 2")
        calls = []
        with self.stderr(), mock.patch.object(rs_install, "tell") as tell:
            rs_lp.run(self.args(), execve=lambda path, argv, env: calls.append(path),
                      run_child=lambda argv, p: lp_driver.EXIT_REBUILD)
        self.assertEqual(read(calls[0]), "program linked with host 1 and runtime 1")
        self.assertIn("Open the installer, choose Game: Learn & Play and click Install Again", tell.call_args[0][0])

    def test_a_failed_relink_starts_the_program_linked_before(self):
        self.installed()
        write(os.path.join(self.host, "lp-host.o"), b"host 2")
        calls = []
        with self.stderr() as err, mock.patch.object(rs_install, "tell") as tell:
            rs_lp.run(self.args(), execve=lambda path, argv, env: calls.append(path), run_child=lambda argv, p: 1)
        tell.assert_not_called()  # (a fault of the link's, in the log: not the player's to act on)
        self.assertEqual(calls, [os.path.join(self.lp, "image", "rs2014_lp")])
        self.assertEqual(read(calls[0]), "program linked with host 1 and runtime 1")
        self.assertIn("could not be linked again", err.read())

    @contextlib.contextmanager
    def stderr(self):
        """What is written to file descriptor 2 (the start's notes), to read when the block ends."""
        out = tempfile.TemporaryFile("w+")
        self.addCleanup(out.close)
        saved = os.dup(2)
        sys.stderr.flush()
        os.dup2(out.fileno(), 2)
        try:
            yield out
        finally:
            os.dup2(saved, 2)
            os.close(saved)
            out.seek(0)

    def test_the_process_name_is_the_macs(self):
        names = []
        with mock.patch.object(rs_install, "process_running", lambda n: names.append(n)):
            os.environ.pop("RS_GAME_PROCESS")
            rs_install.game_running("learn-play")
            rs_install.game_running()
        self.assertEqual(names, ["rs2014_lp", "rs-rearmed"])

    def test_the_command_line(self):
        self.installed()
        calls = []
        with mock.patch.object(rs_lp, "run", lambda a: calls.append(a.rest) or 0):
            rs_install.main(["--home", self.home, "--steam", self.steam, "run", "--learn-play", "--", "-y"])
        self.assertEqual(calls, [["-y"]])
        out = io.StringIO()
        rs_install.status(self.args(), out)
        self.assertIn("Learn & Play: installed", out.getvalue())


class AsAProgram(Base):
    def test_a_failure_of_learn_plays_is_said_not_thrown(self):
        """rs_install.py run as a program (__main__), as the AppImage runs it: rs_lp's Failure is the one main
        catches."""
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "rs_install.py"), "--home", self.home, "--steam",
                            self.steam, "run", "--learn-play"], capture_output=True, text=True,
                           env=dict(os.environ, RS_ALLOW_ROOT="1"))  # (the AppImage's build container runs as root)
        self.assertEqual(r.returncode, 3)
        self.assertNotIn("Traceback", r.stderr)
        self.assertIn("not set up", r.stderr)


class PythonEnv(Base):  # (Base stands in for python_env: PYENV is the real one)
    def wheel(self, files):
        p = os.path.join(self.tmp, "w.whl")
        with zipfile.ZipFile(p, "w") as z:
            for name, data in files.items():
                z.writestr(name, data)
        with open(p, "rb") as f:
            return p, sha(f.read())

    def test_the_wheels_unpacked_into_a_python_of_the_builds(self):
        whl, digest = self.wheel({"lpfake/__init__.py": "X = 1\n"})
        fetched = []
        build = os.path.join(self.tmp, "build")
        py = PYENV(build, gamefiles.Progress(False), wheels=[("lpfake", "https://x/lpfake.whl", digest)],
                   fetch=lambda url, dest: fetched.append(url) or shutil.copyfile(whl, dest))
        self.assertEqual(fetched, ["https://x/lpfake.whl"])
        r = subprocess.run([py, "-I", "-c", "import lpfake; print(lpfake.X)"], capture_output=True, text=True)
        self.assertEqual(r.stdout.strip(), "1")
        PYENV(build, gamefiles.Progress(False), wheels=[("lpfake", "https://x/lpfake.whl", digest)],
              fetch=lambda url, dest: fetched.append(url))
        self.assertEqual(len(fetched), 1)  # there already: nothing fetched

    def test_no_network_is_said_in_a_line(self):
        for why in (urllib.error.URLError(OSError(101, "Network is unreachable")), http.client.IncompleteRead(b""),
                    urllib.error.HTTPError("https://x/w.whl", 503, "Service Unavailable", {}, None)):
            with self.assertRaises(rs_install.Failure) as e:
                PYENV(os.path.join(self.tmp, "build"), gamefiles.Progress(False), wheels=[("lpfake", "https://x/w.whl", "0" * 64)],
                      fetch=mock.Mock(side_effect=why))
            self.assertRegex(str(e.exception), r"could not download https://x/w\.whl \(.*(unreachable|IncompleteRead|503).*\); check the network")

    def test_a_wheel_not_the_one_pinned(self):
        whl, _ = self.wheel({"lpfake/__init__.py": ""})
        with self.assertRaises(rs_install.Failure):
            PYENV(os.path.join(self.tmp, "build"), gamefiles.Progress(False), wheels=[("lpfake", "https://x/w.whl", "0" * 64)],
                  fetch=lambda url, dest: shutil.copyfile(whl, dest))

    def test_a_wheel_with_a_file_outside_its_folder(self):
        whl, digest = self.wheel({"../../evil.py": ""})
        with self.assertRaises(rs_install.Failure):
            PYENV(os.path.join(self.tmp, "build"), gamefiles.Progress(False), wheels=[("lpfake", "https://x/w.whl", digest)],
                  fetch=lambda url, dest: shutil.copyfile(whl, dest))


PYENV = rs_lp.python_env


class Driver(unittest.TestCase):
    def test_stopped_with_the_setup(self):
        """The window's Stop (SIGTERM to the setup) stops the driver and what it started, not the setup alone."""
        child = ("import subprocess, sys, time; p = subprocess.Popen([sys.executable, '-c', 'import time; "
                 "time.sleep(60)']); print(p.pid, flush=True); time.sleep(60)")
        pids = []

        def said(line):
            pids.append(int(line))
            os.kill(os.getpid(), signal.SIGTERM)
        progress = type("P", (), {"lines": False, "say": staticmethod(said)})()
        with self.assertRaises(KeyboardInterrupt):
            rs_lp.lines_through([sys.executable, "-c", child], progress)
        self.assertEqual(signal.getsignal(signal.SIGTERM), signal.SIG_DFL)
        for _ in range(100):
            try:
                os.kill(pids[0], 0)
            except ProcessLookupError:
                break
            time.sleep(0.05)
        else:
            self.fail("the driver's child is still running")


    def test_the_argv(self):
        argv = lp_driver.build_argv("W", "I", "D", "G", "P", "H", "T", jobs=3, lines=True)
        self.assertEqual(argv[1:], ["-I", lp_driver.script(), "build", "W", "--image", "I", "--dlls", "D", "--game",
                                    "G", "--py", "P", "--host", "H", "--tools", "T", "--jobs", "3",
                                    "--progress-lines"])
        self.assertEqual(lp_driver.relink_argv("W", "H", "T")[3:], ["relink", "W", "--host", "H", "--tools", "T"])
        self.assertEqual(os.path.basename(lp_driver.script()), "lp_build_linux.py")

    def test_the_driver_keeps_to_the_exit_codes(self):
        src = read(lp_driver.script())
        self.assertIn("EXIT_NO_LINK = %d\n" % lp_driver.EXIT_NO_LINK, src)
        self.assertIn("EXIT_REBUILD = %d\n" % lp_driver.EXIT_REBUILD, src)


if __name__ == "__main__":
    unittest.main()
