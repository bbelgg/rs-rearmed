#!/usr/bin/env python3
"""linux/install/rs_lp.py: Learn & Play's setup and start on Linux, on a made-up Steam folder and a made-up Windows
game, Microsoft's packages made up as test_lp_install.py makes them (file:// downloads), a stand-in for the seed's
unpacking and for the build driver. Nothing asks the real Steam for anything, and no game bytes are here. Runs on any
machine.

    python3 linux/install/test_rs_lp.py
"""
import contextlib
import hashlib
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
import zipfile
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
WIN = os.path.abspath(os.path.join(HERE, "..", "..", "win-x86", "install"))
sys.path.insert(0, HERE)
import lp_driver  # noqa: E402
import rs_install  # noqa: E402
import rs_lp  # noqa: E402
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
        p = mock.patch.object(rs_lp, "python_env", lambda build, progress, **kw: sys.executable)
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
        cmd, work = argv[3], argv[4]
        program, image, dlls = lp_driver.out_files(work)
        if cmd == "build":
            write(image, read(argv[argv.index("--image") + 1]))
            for f in os.listdir(argv[argv.index("--dlls") + 1]):
                if f.endswith(".dll"):
                    write(os.path.join(dlls, f), b"dll")
        elif not os.path.isfile(image):
            return lp_driver.EXIT_NO_LINK
        write(program, b"program linked with " + read(os.path.join(argv[argv.index("--host") + 1], "lp-host.o"))
              .encode())
        return 0

    def args(self, **kw):
        a = dict(home=self.home, steam=self.steam, game=None, no_download=False, no_dlc=True, progress_lines=False,
                 jobs=None, rest=[])
        a.update(kw)
        return type("Args", (), a)()

    def setup(self, **kw):
        return rs_lp.setup(self.args(**kw), run_child=self.driver)


class Setup(Base):
    def test_from_steams_download_to_an_installed_program(self):
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        self.assertEqual(self.setup(), 0)
        image = os.path.join(self.lp, "image")
        self.assertEqual(read(os.path.join(image, "rs2014_lp")), "program linked with host 1")
        self.assertEqual(read(os.path.join(image, "lp_game.exe")), "the code image")
        self.assertEqual(sorted(os.listdir(os.path.join(image, "dlls"))),
                         sorted(["D3DCompiler_42.dll", "d3dx9_42.dll", "msvcp100.dll", "msvcr100.dll"]))
        for n in ("libRSOpenGL.so", "libSDL3.so.0", "libRSAudioPulse.so", "libRSAudioJack.so"):
            self.assertEqual(read(os.path.join(image, n)), n)  # the sound servers' modules beside the program
        with open(os.path.join(image, ".linked")) as f:
            self.assertEqual(json.load(f)["host"], sha(b"host 1"))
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
        # the menu: Learn & Play's own entry beside RS Re-ARMed's
        entry = read(os.path.join(self.tmp, "data", "applications", "rs-rearmed-learn-play.desktop"))
        self.assertIn("Name=RS Re-ARMed Learn & Play\n", entry)
        self.assertIn(" --home \"%s\" run --learn-play\n" % self.home, entry)  # (not the usual home: named)
        self.assertIn("StartupWMClass=rs-rearmed-learn-play\n", entry)
        icon = os.path.join(self.tmp, "data", "icons", "hicolor", "scalable", "apps", "rs-rearmed.svg")
        self.assertTrue(os.path.isfile(icon))
        self.assertIn("\nIcon=%s\n" % icon, entry)  # (by its path, as RS Re-ARMed's entry: rs_install.entry_icon)
        # and not the Mac game's, which its own setup adds
        self.assertFalse(os.path.exists(os.path.join(self.tmp, "data", "applications", "rs-rearmed.desktop")))

    def test_the_dlls_from_microsoft_when_steam_has_none(self):
        self.windows_game(self.depot)
        self.setup()
        self.assertIn("Microsoft's vcredist_x86.exe", sys.stdout.getvalue())
        self.assertEqual(len(os.listdir(os.path.join(self.lp, "image", "dlls"))), 4)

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
        self.assertIn("Run the setup again", str(e.exception))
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

    def test_no_room_for_the_build(self):
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        self.cfg["build_disk_bytes"] = 1 << 60
        with self.assertRaises(rs_install.Failure) as e:
            self.setup()
        self.assertEqual(e.exception.code, 4)
        self.assertFalse(self.built)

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
    def installed(self):
        self.windows_game(self.depot)
        self.fx.install_steam_redist()
        self.setup()
        self.built.clear()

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

    def test_a_newer_program_makes_the_menu_overlay_again(self):
        """Learn & Play's copy, as the Mac game's (rs_install.menu_overlay): its overlay made again, for Learn & Play,
        at the first start of a program whose cache_overlay.py is another."""
        self.installed()
        game = os.path.join(self.lp, "game")
        stamp = os.path.join(game, ".rearmed", "overlay-tool")
        self.assertEqual(read(stamp).strip(), rs_install.overlay_stamp())  # the setup's
        made = []
        with mock.patch.object(gamefiles.cache_overlay, "make", lambda g, e: made.append((g, e)) or ["a"]), \
                self.stderr() as err:
            self.run_()
            self.assertEqual(made, [])  # the same program: nothing
            write(stamp, "an older program's\n")
            self.run_()
            self.run_()
        self.assertEqual(made, [(game, "learn-play")])  # once
        self.assertIn("[menus] the menu overlay made again by this version (1 files)", err.read())
        write(stamp, "an older program's\n")
        self.assertEqual(rs_lp.refresh(self.args()), 0)
        self.assertEqual(read(stamp).strip(), rs_install.overlay_stamp())  # (a refresh makes it)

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
        self.assertEqual(read(os.path.join(image, "rs2014_lp")), "program linked with host 2")
        self.assertEqual(read(os.path.join(image, "libRSAudioPipewire.so")), "new module")
        self.assertFalse(rs_lp.relink_needed(self.lp, self.host))

    def test_a_relink_with_nothing_to_link_from_says_to_install_again(self):
        """... and the program linked before starts, with its own libraries."""
        self.installed()
        shutil.rmtree(os.path.join(self.lp, "build", "lp", "out"))
        write(os.path.join(self.host, "lp-host.o"), b"host 2")
        write(os.path.join(self.libs, "libRSOpenGL.so"), b"new")
        with self.stderr() as err, mock.patch.object(rs_install, "tell") as tell:
            path, _, _ = self.run_()
        self.assertEqual(path, os.path.join(self.lp, "image", "rs2014_lp"))
        self.assertEqual(read(path), "program linked with host 1")
        self.assertEqual(read(os.path.join(self.lp, "image", "libRSOpenGL.so")), "libRSOpenGL.so")
        tell.assert_called_once()  # (in a window: a start from the menu has no terminal)
        self.assertIn("install it again", tell.call_args[0][0])
        self.assertIn("The version built before starts now", tell.call_args[0][0])
        self.assertFalse(tell.call_args[1]["error"])
        self.assertNotIn("not linked again", err.read())
        self.assertTrue(rs_lp.relink_needed(self.lp, self.host))  # (tried again at the next start)

    def test_a_relink_that_calls_for_a_build_says_to_install_again(self):
        """(the driver's exit 4: the kept archives were translated another way)"""
        self.installed()
        write(os.path.join(self.host, "lp-host.o"), b"host 2")
        calls = []
        with self.stderr(), mock.patch.object(rs_install, "tell") as tell:
            rs_lp.run(self.args(), execve=lambda path, argv, env: calls.append(path),
                      run_child=lambda argv, p: lp_driver.EXIT_REBUILD)
        self.assertEqual(read(calls[0]), "program linked with host 1")
        self.assertIn("install it again", tell.call_args[0][0])

    def test_a_failed_relink_starts_the_program_linked_before(self):
        self.installed()
        write(os.path.join(self.host, "lp-host.o"), b"host 2")
        calls = []
        with self.stderr() as err, mock.patch.object(rs_install, "tell") as tell:
            rs_lp.run(self.args(), execve=lambda path, argv, env: calls.append(path), run_child=lambda argv, p: 1)
        tell.assert_not_called()  # (a fault of the link's, in the log: not the player's to act on)
        self.assertEqual(calls, [os.path.join(self.lp, "image", "rs2014_lp")])
        self.assertEqual(read(calls[0]), "program linked with host 1")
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
