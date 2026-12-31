#!/usr/bin/env python3
"""linux/install/rs_mac.py: the Mac game's setup and start on arm64 Linux, where its program is built on the PC, on a
made-up Steam folder and a made-up Mac game, with a stand-in for the decryption (test_rs_install's) and for the build
driver. Nothing asks the real Steam for anything, and no game bytes are here. Runs on any machine (as an arm64 one).

    python3 linux/install/test_rs_mac.py
"""
import contextlib
import io
import json
import os
import shutil
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mac_driver  # noqa: E402
import rs_install  # noqa: E402
import rs_lp  # noqa: E402
import rs_mac  # noqa: E402
import test_rs_install  # noqa: E402
from test_rs_install import read, write  # noqa: E402


class Base(test_rs_install.Base):
    def setUp(self):
        super().setUp()
        machine = mock.patch.object(rs_install, "MACHINE", "aarch64")
        machine.start()
        self.addCleanup(machine.stop)
        os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data")
        # the AppImage's part of the Mac game's program: mac-host.o and what goes with it, the libraries in the
        # folder above
        self.libs = os.path.join(self.tmp, "lib")
        self.host = os.path.join(self.libs, "mac-game")
        write(os.path.join(self.host, "mac-host.o"), b"host 1")
        for n in ("mac-link.sh", "libz.a", "protos.json"):
            write(os.path.join(self.host, n), n)
        write(os.path.join(self.host, "modules.txt"), "zlib crypto online audio mods hooks\n")
        for n in ("libsteam_api.so", "libRSOpenGL.so", "libSDL3.so.0", "libRSAudioPulse.so"):
            write(os.path.join(self.libs, n), n)
        os.environ["MAC_HOST_DIR"] = self.host
        p = mock.patch.object(rs_lp, "python_env", lambda build, progress, **kw: self.pythons.append(kw) or
                              sys.executable)
        p.start()
        self.addCleanup(p.stop)
        p = mock.patch.object(rs_lp, "lines_through", self.driver)
        p.start()
        self.addCleanup(p.stop)
        self.pythons = []
        self.built = []
        self.answer = {}  # the driver's exit, by its command, where it is not to make anything

    def driver(self, argv, progress):
        """The build driver's stand-in: what mac_driver.py says a build and a relink make."""
        self.built.append(argv)
        self.online = os.environ.get("RS_BUILD_ONLINE")  # (what the driver, a child of the setup, is given)
        cmd, work = argv[3], argv[4]
        if cmd in self.answer:
            return self.answer[cmd]
        out = mac_driver.out_dir(work)
        if cmd == "build":
            write(os.path.join(work, "obj", "libgame_rc.a"), read(argv[argv.index("--image") + 1]))
        elif not os.path.isfile(os.path.join(work, "obj", "libgame_rc.a")):
            return mac_driver.EXIT_NO_LINK
        write(os.path.join(out, "rs-rearmed"), b"program linked with " + read(
            os.path.join(argv[argv.index("--host") + 1], "mac-host.o")).encode())
        os.chmod(os.path.join(out, "rs-rearmed"), 0o755)  # (as the linker makes it)
        return 0

    def installed(self):
        self.tools()
        self.assertEqual(self.setup("--game", self.game(os.path.join(self.tmp, "game")), "--no-download"), 0)
        self.built.clear()
        return os.path.join(self.home, "game")


class Places(Base):
    """The build's folder and what is deleted of it (rs_places.py), as Learn & Play's (test_rs_lp.py)."""

    def test_the_build_files_deleted(self):
        self.tools()
        own = self.game(os.path.join(self.tmp, "game"))
        disk = os.path.join(self.tmp, "disk", "rs-rearmed-build")
        write(os.path.join(self.tmp, "disk", "photos", "a.jpg"), b"mine")
        self.assertEqual(self.setup("--game", own, "--no-download", "--build-dir", disk, "--delete-build"), 0)
        self.assertEqual(self.built[0][4], os.path.join(disk, "mac-arm64", "mac"))
        self.assertFalse(os.path.exists(os.path.join(disk, "mac-arm64")))
        self.assertEqual(read(os.path.join(self.tmp, "disk", "photos", "a.jpg")), "mine")
        self.assertTrue(rs_install.set_up(self.home))
        with mock.patch.dict(os.environ):
            os.environ.pop("RS_BUILD_DIR")
            with self.assertRaisesRegex(rs_install.Failure, "needs the Mac game built again"):
                rs_mac.relink(self.home, self.host, mock.Mock(lines=False), "2")

    def test_the_copy_on_another_drive(self):
        self.tools()
        own, drive = self.game(os.path.join(self.tmp, "game")), os.path.join(self.tmp, "drive")
        os.mkdir(drive)
        self.assertEqual(self.setup("--game", own, "--no-download", "--game-files", drive), 0)
        self.assertEqual(os.readlink(os.path.join(self.home, "game")), os.path.join(drive, "game"))
        self.assertTrue(rs_install.set_up(self.home))
        os.rename(drive, drive + "-away")
        with self.assertRaisesRegex(rs_install.Failure, "Connect the drive"):
            rs_install.must_be_set_up(self.home)


class Setup(Base):
    def test_a_game_folder_to_an_installed_program(self):
        game = self.installed()
        image = os.path.join(self.home, "image")
        self.assertEqual(read(os.path.join(image, "rs-rearmed")), "program linked with host 1")
        for n in ("libsteam_api.so", "libRSOpenGL.so", "libSDL3.so.0", "libRSAudioPulse.so"):
            self.assertEqual(read(os.path.join(image, n)), n)
        self.assertTrue(os.path.isfile(os.path.join(image, rs_install.IMAGE_NAME)))  # (the image stays)
        self.assertTrue(os.path.isfile(os.path.join(image, rs_install.BINK_LIBRARY)))  # (for RS_BUILD_BINK=1)
        stamp = json.loads(read(os.path.join(image, rs_mac.LINKED)))
        self.assertEqual(stamp["version"], rs_install.version())
        self.assertFalse(rs_mac.relink_needed(self.home, self.host))
        self.assertTrue(rs_install.set_up(self.home))
        self.assertTrue(os.path.isfile(os.path.join(game, ".rearmed", "manifest.json")))

    def test_the_driver_is_given_the_image_its_python_and_the_folders(self):
        self.installed()
        self.tools()
        self.setup("--game", os.path.join(self.tmp, "game"), "--no-download", "--jobs", "2")
        argv = self.built[0]
        work = os.path.join(self.home, "build", "mac")
        self.assertEqual(argv[:5], [sys.executable, "-I", mac_driver.script(), "build", work])
        self.assertEqual(argv[argv.index("--image") + 1], os.path.join(self.home, "image", rs_install.IMAGE_NAME))
        self.assertEqual(argv[argv.index("--host") + 1], self.host)
        self.assertEqual(argv[argv.index("--tools") + 1], os.path.join(self.home, "tools"))
        self.assertEqual(argv[argv.index("--jobs") + 1], "2")
        self.assertNotIn("--bink", argv)  # (the videos are libRSBink.so's)
        self.assertEqual([w[0] for w in self.pythons[0]["wheels"]], ["capstone"])  # (the translator's alone)
        os.environ["RS_BUILD_DIR"] = os.path.join(self.tmp, "builds")
        self.assertEqual(rs_mac.work_dir(self.home), os.path.join(self.tmp, "builds", "mac-arm64", "mac"))

    def test_the_developers_option_reaches_the_build(self):
        with mock.patch.dict(os.environ):
            game = self.installed()
            self.assertIsNone(self.online)
            write(os.path.join(self.home, "options.env"), "RS_BUILD_ONLINE=1\n")
            self.assertEqual(self.setup("--game", os.path.join(self.tmp, "game"), "--no-download"), 0)
            self.assertEqual((self.online, game), ("1", os.path.join(self.home, "game")))

    def test_what_the_setup_says(self):
        self.tools()
        self.assertEqual(self.setup("--game", self.game(os.path.join(self.tmp, "game")), "--no-download"), 0)
        said = sys.stdout.getvalue()
        self.assertIn("The first build takes about 20 minutes on an M1 MacBook Air, and may take hours on a "
                      "Raspberry Pi.", said)
        self.assertIn("== Building the Mac game for this PC (this can take hours on a small PC)\n", said)
        self.assertIn("== Installing\n", said)
        self.assertNotIn("Bink", said)

    def test_the_games_own_video_library_is_built_in_when_asked_for(self):
        self.tools()
        os.environ["RS_BUILD_BINK"] = "1"
        self.assertEqual(self.setup("--game", self.game(os.path.join(self.tmp, "game")), "--no-download"), 0)
        argv = self.built[0]
        self.assertEqual(argv[argv.index("--bink") + 1], os.path.join(self.home, "image", rs_install.BINK_LIBRARY))

    def test_a_failed_build_installs_nothing_and_keeps_the_copy(self):
        self.tools()
        self.answer["build"] = 1
        with mock.patch.object(rs_install, "tell") as told:
            self.assertEqual(self.setup("--game", self.game(os.path.join(self.tmp, "game")), "--no-download"), 1)
        self.assertIn("Install again", told.call_args[0][0])
        self.assertFalse(os.path.exists(os.path.join(self.home, "image", "rs-rearmed")))
        self.assertTrue(rs_install.files_set_up(self.home))
        self.assertFalse(rs_install.set_up(self.home))
        with self.assertRaisesRegex(rs_install.Failure, "isn't built on this PC yet"):
            rs_install.prepare(self.home, self.steam)

    def test_a_stopped_build_goes_on_in_the_same_folder(self):
        self.tools()
        self.answer["build"] = 130
        with mock.patch.object(rs_install, "tell"):
            self.assertEqual(self.setup("--game", self.game(os.path.join(self.tmp, "game")), "--no-download"), 130)
        del self.answer["build"]
        self.assertEqual(self.setup("--game", os.path.join(self.tmp, "game"), "--no-download"), 0)
        self.assertEqual(self.built[0][4], self.built[1][4])

    def test_no_room_for_the_build(self):
        self.tools()
        with mock.patch.object(rs_lp, "free_bytes", lambda path: 1 << 20), \
                mock.patch.object(rs_install, "setup_steam", side_effect=AssertionError("Steam asked")), \
                mock.patch.object(rs_install, "tell") as t:
            self.assertEqual(self.setup("--game", self.game(os.path.join(self.tmp, "game")), "--no-download"), 4)
        self.assertIn("isn't enough free space for the build", t.call_args[0][0])
        self.assertEqual(self.built, [])

    def test_a_build_folder_given_once_is_kept(self):
        os.environ["RS_BUILD_DIR"] = os.path.join(self.tmp, "other-disk")
        self.installed()
        work = os.path.join(self.tmp, "other-disk", "mac-arm64", "mac")
        os.environ.pop("RS_BUILD_DIR")  # (a start from the menu, the window's Install Again)
        self.assertEqual(rs_mac.work_dir(self.home), work)
        self.tools()
        self.assertEqual(self.setup("--game", os.path.join(self.tmp, "game"), "--no-download"), 0)
        self.assertEqual(self.built[0][4], work)
        write(os.path.join(self.host, "mac-host.o"), b"host 2")
        with mock.patch.object(rs_install, "tell"):
            rs_mac.before_start(self.home, [])
        self.assertEqual(self.built[1][3:5], ["relink", work])
        write(os.path.join(self.host, "mac-host.o"), b"host 3")
        disk = os.path.join(self.tmp, "other-disk")
        os.rename(disk, disk + "-away")  # (its disk not connected: said, and nothing built elsewhere)
        with mock.patch.object(rs_install, "tell") as tell:
            self.assertFalse(rs_mac.before_start(self.home, []))
            self.assertIn("Connect its disk, then start the game again", tell.call_args[0][0])
            self.assertEqual(self.setup("--game", os.path.join(self.tmp, "game"), "--no-download"), 2)
            self.assertIn("Connect its disk, then try again", tell.call_args[0][0])
        self.assertEqual(len(self.built), 2)
        os.rename(disk + "-away", disk)
        os.environ["RS_BUILD_DIR"] = self.home  # (given again: back in the home)
        self.assertEqual(self.setup("--game", os.path.join(self.tmp, "game"), "--no-download"), 0)
        os.environ.pop("RS_BUILD_DIR")
        self.assertEqual(rs_mac.work_dir(self.home), os.path.join(self.home, "mac-arm64", "mac"))

    def test_no_compiler_is_said_before_steam_is_asked(self):
        self.tools()
        which = rs_mac.shutil.which
        with mock.patch.object(rs_mac.shutil, "which", lambda n: None if n in ("clang", "gcc", "cc") else which(n)), \
                mock.patch.object(rs_install, "setup_steam", side_effect=AssertionError("Steam asked")), \
                mock.patch.object(rs_install, "tell") as t:
            os.environ.pop("RS_CC", None)
            self.assertEqual(self.setup("--game", self.game(os.path.join(self.tmp, "game")), "--no-download"), 2)
        self.assertIn("Install clang or gcc", t.call_args[0][0])
        self.assertEqual(self.built, [])

    def test_a_build_folder_with_a_space_is_refused_before_steam_is_asked(self):
        self.tools()
        os.environ["RS_BUILD_DIR"] = os.path.join(self.tmp, "My Disk")
        with mock.patch.object(rs_install, "setup_steam", side_effect=AssertionError("Steam asked")), \
                mock.patch.object(rs_install, "tell") as t:
            self.assertEqual(self.setup("--game", self.game(os.path.join(self.tmp, "game")), "--no-download"), 2)
        self.assertIn("The Mac game can't be built in a folder with a space in its path", t.call_args[0][0])
        self.assertEqual(self.built, [])

    def test_again_keeps_the_players_things(self):
        game = self.installed()
        for f in ("steam/123/221680/remote/profile", "settings.env", "mods/a.so"):
            write(os.path.join(self.home, f), f)
        write(os.path.join(game, "dlc", "custom_m.psarc"), b"custom")
        self.tools()
        self.assertEqual(self.setup("--game", os.path.join(self.tmp, "game"), "--no-download"), 0)
        for f in ("steam/123/221680/remote/profile", "settings.env", "mods/a.so"):
            self.assertEqual(read(os.path.join(self.home, f)), f)
        self.assertTrue(os.path.isfile(os.path.join(game, "dlc", "custom_m.psarc")))

    def test_a_build_without_the_part_is_learn_plays_alone(self):
        os.environ.pop("MAC_HOST_DIR")
        with mock.patch.object(rs_mac, "find_host", lambda: None):
            self.assertFalse(rs_install.mac_game_here(self.home))
            seen = []
            with mock.patch.object(rs_lp, "setup", lambda a: seen.append(a.learn_play) or 0):
                rs_install.main(["--home", self.home, "setup", "--progress-lines"])
            self.assertEqual(seen, [True])

    def test_offered_while_installed_with_no_part(self):
        self.installed()
        with mock.patch.object(rs_mac, "find_host", lambda: None):
            self.assertTrue(rs_install.mac_game_here(self.home))
            with mock.patch.object(rs_install, "tell") as t:
                self.assertEqual(self.setup("--game", os.path.join(self.tmp, "game"), "--no-download"), 2)
        self.assertIn("made without the Mac game", t.call_args[0][0])
        self.assertNotIn("make -C", t.call_args[0][0])
        self.assertTrue(rs_install.set_up(self.home))  # (and what was built stays)

    def test_status(self):
        out = io.StringIO()
        rs_install.status(type("A", (), {"home": self.home, "steam": self.steam})(), out)
        self.assertIn("the game's program: not built\n", out.getvalue())
        with mock.patch.object(rs_mac, "find_host", lambda: None):  # (an AppImage with Learn & Play alone)
            out = io.StringIO()
            rs_install.status(type("A", (), {"home": self.home, "steam": self.steam})(), out)
        self.assertNotIn("the game's", out.getvalue())
        self.assertNotIn("Mac game", out.getvalue())
        self.assertIn("Learn & Play: not installed", out.getvalue())
        self.installed()
        out = io.StringIO()
        rs_install.status(type("A", (), {"home": self.home, "steam": self.steam})(), out)
        self.assertIn("the game's program: built on this PC, linked for %s\n" % rs_install.version(), out.getvalue())


class Start(Base):
    def setUp(self):
        super().setUp()
        self.calls = []
        for name, value in (("run_log", lambda logs, name="": None), ("lower_quantum", lambda *a, **k: None),
                            ("wifi_awake", lambda *a, **k: None)):
            p = mock.patch.object(rs_install, name, value)
            p.start()
            self.addCleanup(p.stop)
        self.overlays, overlay = [], rs_install.menu_overlay  # (OLDER, at each start)

        def menu_overlay(home, *a, **k):
            if "older" in k:
                self.overlays.append(k["older"])
            return overlay(home, *a, **k)
        p = mock.patch.object(rs_install, "menu_overlay", menu_overlay)
        p.start()
        self.addCleanup(p.stop)
        p = mock.patch.object(rs_install.os, "execve", lambda path, argv, env: self.calls.append((path, argv, env)))
        p.start()
        self.addCleanup(p.stop)

    def run_(self, *rest):
        a = type("A", (), {"home": self.home, "steam": self.steam, "rest": list(rest)})()
        with self.stderr() as err:
            rs_install.run(a)
        self.err = err.read()
        return self.calls[-1]

    def test_not_set_up(self):
        with self.assertRaises(rs_install.Failure) as e:
            self.run_()
        self.assertEqual(e.exception.code, 3)
        self.assertIn("install it first", str(e.exception))

    def test_the_program_built_here_with_the_image_and_the_copy(self):
        game = self.installed()
        path, argv, env = self.run_("--frames", "5")
        exe = os.path.join(self.home, "image", "rs-rearmed")
        self.assertEqual(path, exe)
        self.assertEqual(argv, [exe, "--image", os.path.join(self.home, "image", rs_install.IMAGE_NAME), "--run",
                                game, "--frames", "5"])
        self.assertEqual((env["RS_NATIVE_HOME"], env["RS_STEAM_DIR"]), (self.home, self.steam))
        self.assertEqual(self.built, [])  # (linked with this host already)

    def test_rs_rearmed_bin_wins(self):
        self.installed()
        other = write(os.path.join(self.tmp, "other"), "#!/bin/sh\n")
        os.chmod(other, 0o755)
        os.environ["RS_REARMED_BIN"] = other
        write(os.path.join(self.host, "mac-host.o"), b"host 2")
        self.assertEqual(self.run_()[0], other)
        self.assertEqual(self.built, [])

    def test_linked_again_after_the_appimage_changed(self):
        self.installed()
        write(os.path.join(self.host, "mac-host.o"), b"host 2")
        write(os.path.join(self.libs, "libRSAudioPipewire.so"), b"new module")
        path, _, _ = self.run_()
        self.assertEqual(self.built[0][3], "relink")
        self.assertEqual(read(path), "program linked with host 2")
        self.assertEqual(self.overlays, [False])
        self.assertEqual(read(os.path.join(self.home, "image", "libRSAudioPipewire.so")), "new module")
        self.assertFalse(rs_mac.relink_needed(self.home, self.host))

    def test_new_libraries_with_the_same_host_are_put_beside_the_program(self):
        self.installed()
        write(os.path.join(self.libs, "libRSOpenGL.so"), b"fixed renderer")
        self.assertFalse(rs_mac.relink_needed(self.home, self.host))
        self.assertTrue(rs_mac.libraries_changed(self.home, self.host))
        path, _, _ = self.run_()
        self.assertEqual(self.built, [])  # (no relink: mac-host.o is the same)
        self.assertEqual(read(path), "program linked with host 1")
        self.assertEqual(read(os.path.join(self.home, "image", "libRSOpenGL.so")), "fixed renderer")
        self.assertFalse(rs_mac.libraries_changed(self.home, self.host))

    def relink_refused(self, code):
        """... and the program linked before starts, with its own libraries."""
        self.installed()
        write(os.path.join(self.host, "mac-host.o"), b"host 2")
        self.answer["relink"] = code
        with mock.patch.object(rs_install, "tell") as tell:
            path, _, _ = self.run_()
        self.assertEqual(read(path), "program linked with host 1")
        tell.assert_called_once()  # (in a window: a start from the menu has no terminal)
        self.assertIn("choose Game: Rocksmith 2014 for Mac and click Install Again", tell.call_args[0][0])
        self.assertIn("The version built before starts now", tell.call_args[0][0])
        self.assertFalse(tell.call_args[1]["error"])
        self.assertTrue(rs_mac.relink_needed(self.home, self.host))  # (tried again at the next start)
        self.assertEqual(self.overlays[-1], True)  # (its menus stay its own version's)

    def test_a_relink_with_nothing_to_link_from_says_to_install_again(self):
        self.relink_refused(mac_driver.EXIT_NO_LINK)

    def test_a_relink_that_calls_for_a_build_says_to_install_again(self):
        self.relink_refused(mac_driver.EXIT_REBUILD)

    def test_a_failed_relink_starts_the_program_linked_before(self):
        self.installed()
        write(os.path.join(self.host, "mac-host.o"), b"host 2")
        self.answer["relink"] = 1
        with mock.patch.object(rs_install, "tell") as tell:
            path, _, _ = self.run_()
        tell.assert_not_called()
        self.assertEqual(read(path), "program linked with host 1")
        self.assertIn("[mac] not linked again", self.err)
        self.assertIn("(logs/relink.log)", self.err)
        log = read(os.path.join(self.home, "logs", "relink.log"))
        self.assertIn("linked again for this version", log)
        self.assertIn("could not be linked again", log)

    def test_a_relink_whose_copy_fails_starts_the_program_linked_before(self):
        self.installed()
        write(os.path.join(self.host, "mac-host.o"), b"host 2")
        with mock.patch.object(rs_mac, "put", side_effect=OSError(28, "No space left on device")):
            path, _, _ = self.run_()
        self.assertEqual(read(path), "program linked with host 1")
        self.assertIn("No space left on device", self.err)

    def test_one_game_at_a_time(self):
        self.installed()
        import fcntl
        os.makedirs(os.path.join(self.home, "logs"), exist_ok=True)
        with open(os.path.join(self.home, "logs", "running.lock"), "w") as held:
            fcntl.flock(held, fcntl.LOCK_EX)
            with self.assertRaisesRegex(rs_install.Failure, "already running"):
                self.run_()

    def test_a_second_start_while_the_program_is_linked_again(self):
        self.installed()
        write(os.path.join(self.host, "mac-host.o"), b"host 2")
        link = self.driver

        def linking(argv, progress):
            with self.assertRaisesRegex(rs_install.Failure, "still starting"):
                rs_install.run(type("A", (), {"home": self.home, "steam": self.steam, "rest": []})())
            return link(argv, progress)
        with mock.patch.object(rs_lp, "lines_through", linking):
            path, _, _ = self.run_()
        self.assertEqual((len(self.calls), read(path)), (1, "program linked with host 2"))

    def test_the_process_name_is_the_x86_64_ones(self):
        names = []
        os.environ.pop("RS_GAME_PROCESS")
        with mock.patch.object(rs_install, "process_running", lambda n: names.append(n)):
            rs_install.game_running()
        self.assertEqual(names, ["rs-rearmed"])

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


class Routing(Base):
    """setup, refresh and run are the Mac game's unless --learn-play; the app's start is Learn & Play's only where it
    alone is set up."""

    def test_the_commands_are_the_mac_games(self):
        seen = []
        with mock.patch.object(rs_install, "setup", lambda a: seen.append("setup") or 0), \
                mock.patch.object(rs_install, "refresh", lambda a: seen.append("refresh") or 0), \
                mock.patch.object(rs_install, "run", lambda a: seen.append("run") or 0), \
                mock.patch.object(rs_lp, "setup", lambda a: seen.append("lp setup") or 0):
            for argv in (["setup", "--progress-lines"], ["refresh", "--progress-lines"], ["run"],
                         ["setup", "--learn-play", "--progress-lines"]):
                self.assertEqual(rs_install.main(["--home", self.home] + argv), 0)
        self.assertEqual(seen, ["setup", "refresh", "run", "lp setup"])

    def test_the_start(self):
        seen = []
        with mock.patch.object(rs_install, "start", lambda a: seen.append("mac") or 0), \
                mock.patch.object(rs_install, "start_learn_play", lambda a: seen.append("lp") or 0):
            rs_install.main(["--home", self.home])  # neither set up: the Mac game's (its window, or its setup)
            with mock.patch.object(rs_lp, "installed", lambda lp: True):
                rs_install.main(["--home", self.home])  # Learn & Play alone set up
                with mock.patch.object(rs_install, "files_set_up", lambda home: True):
                    rs_install.main(["--home", self.home])  # the Mac game's setup stopped before its build: its
                    # window, to go on
                    with mock.patch.object(rs_install, "set_up", lambda home: True):
                        rs_install.main(["--home", self.home])  # both
        self.assertEqual(seen, ["mac", "lp", "mac", "mac"])

    def test_the_menu_has_the_mac_game_once_it_is_built(self):
        written = []
        with mock.patch.object(rs_install, "menu_entry", lambda home: written.append("mac") or "mac"), \
                mock.patch.object(rs_lp, "menu_entry", lambda home: written.append("lp") or "lp"), \
                mock.patch.object(rs_lp, "installed", lambda lp: True), \
                contextlib.redirect_stdout(io.StringIO()):
            rs_install.main(["--home", self.home, "menu"])
            self.assertEqual(written, ["lp"])
            with mock.patch.object(rs_install, "set_up", lambda home: True):
                rs_install.main(["--home", self.home, "menu"])
        self.assertEqual(written, ["lp", "mac", "lp"])


class Driver(unittest.TestCase):
    def test_the_argv(self):
        argv = mac_driver.build_argv("W", "I", "P", "H", "T", jobs=3, lines=True)
        self.assertEqual(argv[1:], ["-I", mac_driver.script(), "build", "W", "--image", "I", "--py", "P", "--host",
                                    "H", "--tools", "T", "--jobs", "3", "--progress-lines"])
        self.assertEqual(mac_driver.build_argv("W", "I", "P", "H", "T", bink="B")[-2:], ["--bink", "B"])
        self.assertEqual(mac_driver.relink_argv("W", "H", "T")[3:], ["relink", "W", "--host", "H", "--tools", "T"])
        self.assertEqual(os.path.basename(mac_driver.script()), "mac_build_linux.py")

    def test_the_driver_keeps_to_the_exit_codes(self):
        src = read(mac_driver.script())
        self.assertIn("EXIT_NO_LINK = %d\n" % mac_driver.EXIT_NO_LINK, src)
        self.assertIn("EXIT_REBUILD = %d\n" % mac_driver.EXIT_REBUILD, src)

    def test_the_driver_takes_the_setups_command(self):
        """The setup's argv parsed by the driver as its own build (the lock, the kit, the compiler), not a
        developer's: the folders it names are checked first."""
        import mac_build_linux as mbl
        with tempfile.TemporaryDirectory() as d, contextlib.redirect_stdout(io.StringIO()) as out:
            argv = mac_driver.build_argv(os.path.join(d, "w"), os.path.join(d, "img"), sys.executable,
                                         os.path.join(d, "host"), os.path.join(d, "tools"))
            self.assertEqual(mbl.main(argv[3:]), 1)
        self.assertIn("no mac-host.o in %s" % os.path.join(d, "host"), out.getvalue())


if __name__ == "__main__":
    unittest.main()
