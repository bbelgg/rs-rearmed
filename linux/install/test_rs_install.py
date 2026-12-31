#!/usr/bin/env python3
"""linux/install/rs_install.py: the setup and the start of RS Re-ARMed on Linux, on made-up Steam folders and a
made-up game (a few small files). Nothing here asks the real Steam for anything, and no game bytes are here. It
runs on any machine: what only Linux has (clones by FICLONE, /proc) is checked for what it answers elsewhere too.

    python3 linux/install/test_rs_install.py
"""
import argparse
import base64
import contextlib
import io
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import rs_install  # noqa: E402
import rs_places  # noqa: E402
AS_ROOT = rs_install.as_root  # (the tests' base stands it in)
STEAM_PROGRAM = rs_install.steam_program  # (and this, so that no test finds this machine's Steam)
import rs_settings  # noqa: E402

APP = 221680


def write(path, data=b"x"):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data if isinstance(data, bytes) else data.encode())
    return path


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="rs-install-test-")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.steam = os.path.join(self.tmp, "Steam")
        self.home = os.path.join(self.tmp, "home")
        env = mock.patch.dict(os.environ)
        env.start()
        self.addCleanup(env.stop)
        # no desktop either: run without a terminal (systemd-run, an IDE), a test would otherwise open real zenity
        # dialogs or the installer's window and wait for a click; the tests that want a window stand in for it
        for k in [k for k in os.environ if k.startswith(("RS_", "LP_"))] + ["XDG_DATA_HOME", "DISPLAY", "WAYLAND_DISPLAY",
                                                                             "MAC_HOST_DIR"]:
            os.environ.pop(k, None)
        os.environ["RS_GAME_PROCESS"] = "rs-rearmed-test-none"  # a game that runs on this machine is not this test's
        os.environ["RS_DLC_FETCH"] = "0"
        # A home of the test's own, where no Steam is installed unless a test says so: this machine's Steam (its
        # folders, a pipe it reads, its programs, its Flatpaks and snaps) is not the test's
        self.user = os.path.join(os.path.realpath(self.tmp), "user")
        os.makedirs(self.user)
        os.environ["HOME"] = self.user
        for name, value in (("steam_program", lambda kind: None), ("flatpak_steam_running", lambda: False)):
            p = mock.patch.object(rs_install, name, value)
            p.start()
            self.addCleanup(p.stop)
        root = mock.patch.object(rs_install, "as_root", lambda: False)  # (a container's tests run as its root)
        root.start()
        self.addCleanup(root.stop)
        # an x86-64 PC's, where the Mac game is played (the tests of arm64 Linux's Learn & Play alone say otherwise)
        machine = mock.patch.object(rs_install, "MACHINE", "x86_64")
        machine.start()
        self.addCleanup(machine.stop)

    def game(self, top):
        """A made-up Mac game in TOP."""
        for n in ("static.psarc", "songs.psarc", "audio.psarc", "session.psarc"):
            write(os.path.join(top, n), n)
        write(os.path.join(top, rs_install.GAME_BINARY), b"the game's program")
        write(os.path.join(top, os.path.dirname(rs_install.GAME_BINARY), rs_install.BINK_LIBRARY), b"RAD's library")
        write(os.path.join(top, "Rocksmith.ini"), "[Audio]\nLatencyBuffer=4\n[Net]\nAutoLogin=1\n")
        write(os.path.join(top, "dlc", "song_m.psarc"), b"mac song")
        write(os.path.join(top, "dlc", "song_p.psarc"), b"pc song")
        return top

    def tools(self):
        """The Mac's tools as rs_install sets them, with a decrypt that writes a made-up image."""
        gamefiles, decrypt = rs_install.the_tools()
        self.addCleanup(setattr, decrypt, "REPAIR", decrypt.REPAIR)  # (the setup sets Linux's: the Mac's after)

        def fake(argv):
            write(argv[argv.index("--output") + 1], b"image of " + read(os.path.join(
                argv[argv.index("--game") + 1], rs_install.GAME_BINARY)).encode())
            return 0
        p = mock.patch.object(decrypt, "main", fake)
        p.start()
        self.addCleanup(p.stop)
        out = mock.patch("sys.stdout", io.StringIO())
        out.start()
        self.addCleanup(out.stop)
        return gamefiles

    def setup(self, *argv):
        return rs_install.main(["setup", "--home", self.home, "--steam", self.steam] + list(argv))


class Root(Base):
    def test_root_is_told_to_start_it_as_the_player(self):
        told = []
        with mock.patch.object(rs_install, "as_root", lambda: True), \
                mock.patch.object(rs_install, "tell", lambda text, **kw: told.append(text)):
            for argv in (["setup", "--home", self.home], [], ["menu"], ["run", "--home", self.home]):
                self.assertEqual(rs_install.main(argv), 1)
        self.assertEqual(len(told), 4)
        self.assertIn("doesn't run as root or with sudo", told[0])
        self.assertFalse(os.path.exists(self.home))  # nothing made
        # and the check itself: root, unless RS_ALLOW_ROOT=1
        with mock.patch.object(rs_install.os, "geteuid", lambda: 0):
            self.assertTrue(AS_ROOT())
            os.environ["RS_ALLOW_ROOT"] = "1"
            self.assertFalse(AS_ROOT())
        with mock.patch.object(rs_install.os, "geteuid", lambda: 1000):
            del os.environ["RS_ALLOW_ROOT"]
            self.assertFalse(AS_ROOT())


class MachineReport(Base):
    def test_the_report_runs_from_the_package_or_the_repository(self):
        ran = []
        with mock.patch.object(rs_install.subprocess, "call", lambda argv: ran.append(argv) or 0):
            self.assertEqual(rs_install.main(["machine"]), 0)
        self.assertEqual(ran[0][1:], ["-I", os.path.normpath(os.path.join(HERE, "..", "first_run.py")), "--machine"])
        package = os.path.join(self.tmp, "share")
        write(os.path.join(package, "linux", "first_run.py"), "")
        with mock.patch.object(rs_install, "HERE", package), \
                mock.patch.object(rs_install.subprocess, "call", lambda argv: ran.append(argv) or 0):
            self.assertEqual(rs_install.main(["machine"]), 0)
        self.assertEqual(ran[1][2], os.path.join(package, "linux", "first_run.py"))

    def test_the_package_has_what_the_report_reads(self):
        with open(os.path.join(HERE, "..", "Makefile")) as f:
            make = f.read()
        for name in ("first_run.py", "import_census.py", "darwin-imports.tsv", "bink-imports.tsv"):
            self.assertRegex(make, r"install -m 644 [^\n]*\b%s\b[^\n]*\$\(APPSHARE\)/linux/" % re.escape(name))


class Folders(Base):
    def test_the_home_folder(self):
        self.assertEqual(rs_install.home_folder("/a/b"), "/a/b")
        self.assertEqual(rs_install.home_folder(), os.path.expanduser("~/.local/share/rs-rearmed"))
        os.environ["XDG_DATA_HOME"] = "/data"
        self.assertEqual(rs_install.home_folder(), "/data/rs-rearmed")
        os.environ["XDG_DATA_HOME"] = "relative"  # not a path the specification allows: not used
        self.assertEqual(rs_install.home_folder(), os.path.expanduser("~/.local/share/rs-rearmed"))
        os.environ["RS_NATIVE_HOME"] = "/elsewhere"
        self.assertEqual(rs_install.home_folder(), "/elsewhere")

    def test_steams_folder(self):
        os.environ["RS_STEAM_DIR"] = self.steam
        self.assertEqual(rs_install.steam_folder(), self.steam)
        self.assertEqual(rs_install.steam_folder("/given"), "/given")

    def test_downloads_are_under_the_folder_the_client_runs_in(self):
        root = os.path.join(self.steam, "steamapps", "content")
        self.assertEqual(rs_install.content_folders(self.steam), [root])
        os.makedirs(os.path.join(self.steam, "ubuntu12_32"))
        old = os.path.join(self.steam, "ubuntu12_32", "steamapps", "content")
        self.assertEqual(rs_install.content_folders(self.steam), [old, root])
        os.makedirs(os.path.join(self.steam, "steamrt64"))
        new = os.path.join(self.steam, "steamrt64", "steamapps", "content")
        self.assertEqual(rs_install.content_folders(self.steam), [new, old, root])
        os.makedirs(old)  # the one that is there comes first
        self.assertEqual(rs_install.content_folders(self.steam), [old, new, root])


class Clone(Base):
    def test_a_clone_or_the_answer_that_there_is_none(self):
        src, dst = write(os.path.join(self.tmp, "a"), b"contents"), os.path.join(self.tmp, "b")
        if rs_install.reflink(src, dst):
            with open(dst, "rb") as f:
                self.assertEqual(f.read(), b"contents")
        else:
            self.assertFalse(os.path.lexists(dst))

    def test_a_file_that_is_there_is_not_replaced(self):
        src, dst = write(os.path.join(self.tmp, "a")), write(os.path.join(self.tmp, "b"), b"kept")
        with self.assertRaises(OSError):
            rs_install.reflink(src, dst)
        with open(dst, "rb") as f:
            self.assertEqual(f.read(), b"kept")


class Processes(Base):
    def test_a_process_by_its_name(self):
        self.assertFalse(rs_install.process_running("rs-rearmed-no-such-name"))
        if os.path.exists("/proc/self/comm"):
            self.assertTrue(rs_install.process_running(read("/proc/self/comm").strip()))

    def test_a_process_under_an_emulator_by_its_program(self):
        # (FEX, as the Steam snap runs it on arm64: every process's comm is "exe", its first argument the program)
        proc = os.path.join(self.tmp, "proc")
        for pid, comm, argv in (("7", "exe", [b"/bin/bash", b"/snap/steam/290/bin/desktop-launch"]),
                                ("8", "exe", [b"///home/u/snap/steam/common/.local/share/Steam/steamrt64/steam",
                                              b"-steam-lifetime-fd=3"]),
                                ("9", "steamwebhelper", [b"./steamwebhelper", b"-steampid=8"])):
            write(os.path.join(proc, pid, "comm"), comm.encode() + b"\n")
            write(os.path.join(proc, pid, "cmdline"), b"\0".join(argv) + b"\0")
        write(os.path.join(proc, "self", "comm"), b"python3\n")  # (not a number: not a process of its own)
        self.assertTrue(rs_install.process_running("steam", proc))
        self.assertTrue(rs_install.process_running("steamwebhelper", proc))
        self.assertFalse(rs_install.process_running("desktop-launch", proc))  # (a script's: its interpreter is first)
        self.assertFalse(rs_install.process_running("rs2014_lp", proc))

    def setUp(self):
        super().setUp()
        out = mock.patch("sys.stdout", io.StringIO())  # (which way a command went: the setup's log)
        out.start()
        self.addCleanup(out.stop)

    def test_steam_by_the_program_given(self):
        os.environ["RS_STEAM_EXE"] = os.path.join(self.tmp, "none")
        self.assertIsNone(rs_install.steam_argv())
        exe = write(os.path.join(self.tmp, "steam"), "#!/bin/sh\necho \"$@\" >> \"%s\"\n" % os.path.join(self.tmp, "said"))
        os.chmod(exe, 0o755)
        os.environ["RS_STEAM_EXE"] = exe
        self.assertEqual(rs_install.steam_argv(), [exe])
        self.assertTrue(rs_install.steam_command(self.steam, "download_depot", "221680", "221682"))
        self.assertTrue(rs_install.steam_open("steam://open/console"))
        for _ in range(100):
            if os.path.exists(os.path.join(self.tmp, "said")) and len(read(os.path.join(self.tmp, "said")).splitlines()) == 2:
                break
            time.sleep(0.05)
        self.assertEqual(sorted(read(os.path.join(self.tmp, "said")).splitlines()),
                         ["+download_depot 221680 221682", "steam://open/console"])

    def steam_with_pipe(self):
        """A Steam folder in a made-up home, its pipe made, and a program that says if it was run."""
        home = os.path.join(os.path.realpath(self.tmp), "user")  # (as steam_pipe has it: the Mac's /var is a link)
        steam = os.path.join(home, ".local", "share", "Steam")
        os.makedirs(steam)
        os.makedirs(os.path.join(home, ".steam"))
        pipe = os.path.join(home, ".steam", "steam.pipe")
        os.mkfifo(pipe)
        ran = []
        patch = mock.patch.object(rs_install, "spawn", side_effect=lambda argv: ran.append(argv) or True)
        patch.start()
        self.addCleanup(patch.stop)
        patch = mock.patch.object(rs_install, "steam_argv", return_value=["steam"])
        patch.start()
        self.addCleanup(patch.stop)
        return steam, pipe, ran

    @unittest.skipUnless(hasattr(os, "mkfifo"), "no named pipes")
    def test_a_command_goes_into_the_pipe_of_the_steam_that_reads_it(self):
        steam, pipe, ran = self.steam_with_pipe()
        self.assertEqual(rs_install.steam_pipe(steam), pipe)
        reader = os.open(pipe, os.O_RDONLY | os.O_NONBLOCK)
        self.addCleanup(os.close, reader)
        self.assertTrue(rs_install.steam_command(steam, "download_depot", "221680", "221682"))
        self.assertEqual(os.read(reader, 4096), b"'steam' '+download_depot' '221680' '221682'\n")
        self.assertEqual(ran, [])  # (its program not run: no window)

    @unittest.skipUnless(hasattr(os, "mkfifo"), "no named pipes")
    def test_the_dlc_of_a_batch_go_in_one_line(self):
        """Into the pipe, or to Steam's program run once, where no Steam reads one."""
        steam, pipe, ran = self.steam_with_pipe()
        two = [("download_depot", "221680", "1"), ("download_depot", "2", "2")]
        gamefiles = self.tools()
        self.assertIs(gamefiles.steam_commands, rs_install.steam_commands)
        fetch = gamefiles.DlcFetch(steam, os.path.join(self.tmp, "f.json"), None, None, gate=object())
        reader = os.open(pipe, os.O_RDONLY | os.O_NONBLOCK)
        fetch.send_many([(221680, 1), (2, 2)])
        self.assertEqual(os.read(reader, 4096),
                         b"'steam' '+download_depot' '221680' '1' '+download_depot' '2' '2'\n")
        os.close(reader)
        self.assertEqual(ran, [])
        self.assertTrue(rs_install.steam_commands(steam, two))
        self.assertEqual(ran, [["steam", "+download_depot", "221680", "1", "+download_depot", "2", "2"]])

    @unittest.skipUnless(hasattr(os, "mkfifo"), "no named pipes")
    def test_without_a_steam_reading_the_pipe_its_program_hands_it_on(self):
        steam, pipe, ran = self.steam_with_pipe()
        self.assertTrue(rs_install.steam_command(steam, "download_depot", "221680", "221682"))
        self.assertEqual(ran, [["steam", "+download_depot", "221680", "221682"]])
        os.unlink(pipe)
        write(pipe, "")  # not a pipe
        self.assertTrue(rs_install.steam_command(steam, "download_depot", "1", "2"))
        self.assertEqual(read(pipe), "")
        self.assertEqual(len(ran), 2)

    def test_no_pipe_for_another_folder_or_a_program_given(self):
        self.assertIsNone(rs_install.steam_pipe(self.steam))
        user = os.path.join(os.path.realpath(self.tmp), "user")
        steam = os.path.join(user, ".local", "share", "Steam")
        self.assertEqual(rs_install.steam_pipe(steam), os.path.join(user, ".steam", "steam.pipe"))
        os.environ["RS_STEAM_EXE"] = "/bin/true"
        self.assertIsNone(rs_install.steam_pipe(steam))
        self.assertFalse(rs_install.pipe_command(os.path.join(self.tmp, "none"), ["+a"]))
        self.assertFalse(rs_install.pipe_command(os.path.join(self.tmp, "none"), ["+a", "it's"]))


class WhichSteam(Base):
    """Which Steam the setup, the refresh and the start take (steam_choice), and how it is started, in the test's
    own home: the system's Steam's folder, Flathub's and the snap's, made up, with pipes a test reads."""

    TOPS = {"system": "", "flatpak": os.path.join(".var", "app", "com.valvesoftware.Steam"),
            "snap": os.path.join("snap", "steam", "common")}

    def make(self, kind, used=None, library=True, top=None):
        """A Steam folder of KIND (or at TOP), with a library, and a connection log written USED seconds ago."""
        folder = top or os.path.join(self.user, self.TOPS[kind], ".local", "share", "Steam")
        os.makedirs(os.path.join(folder, "steamapps") if library else folder, exist_ok=True)
        if used is not None:
            log = write(os.path.join(folder, "logs", "connection_log.txt"),
                        "[2026-12-11 10:00:00] [Logged On, 4, 7] [U:1:42] RecvMsgClientLogOnResponse()\n")
            os.utime(log, (time.time() - used, time.time() - used))
        return folder

    def installed(self, *kinds):
        p = mock.patch.object(rs_install, "steam_program", lambda kind: ["steam-" + kind] if kind in kinds else None)
        p.start()
        self.addCleanup(p.stop)

    def running(self, folder):
        """A Steam that reads the pipe of FOLDER's."""
        pipe = rs_install.steam_pipe(folder)
        os.makedirs(os.path.dirname(pipe), exist_ok=True)
        os.mkfifo(pipe)
        fd = os.open(pipe, os.O_RDONLY | os.O_NONBLOCK)
        self.addCleanup(os.close, fd)
        return pipe

    def test_a_folder_given_or_named(self):
        self.assertEqual(rs_install.steam_choice(self.steam), (self.steam, "the folder given"))
        os.environ["RS_STEAM_DIR"] = self.steam
        self.assertEqual(rs_install.steam_choice(), (self.steam, "RS_STEAM_DIR names it"))
        self.assertEqual(rs_install.steam_choice("/given")[0], "/given")

    @unittest.skipUnless(hasattr(os, "mkfifo"), "no named pipes")
    def test_the_steam_that_runs_before_the_copys(self):
        system = self.make("system", used=10)
        flatpak = self.make("flatpak", used=3600)
        self.installed("system", "flatpak")
        self.assertEqual(rs_install.steam_choice(), (system, "it was used last"))
        self.assertEqual(rs_install.steam_choice(None, flatpak),
                         (flatpak, "the copy of the game's files was made with it"))
        self.assertTrue(rs_install.pipe_read(self.running(flatpak)))
        self.assertEqual(rs_install.steam_choice(None, system), (flatpak, rs_install.RUNNING))
        self.assertTrue(rs_install.steam_up())

    def test_a_steam_left_behind_is_not_the_one_in_use(self):
        self.make("system", used=10)  # its package removed since: no program
        snap = self.make("snap", used=3600)
        self.installed("snap")
        self.assertEqual(rs_install.steam_choice(), (snap, "it was used last"))
        self.assertEqual(rs_install.steam_choice(None, os.path.join(self.tmp, "gone"))[0], snap)

    def test_a_steam_not_started_yet(self):
        self.installed("flatpak")
        flatpak = os.path.join(self.user, self.TOPS["flatpak"], ".local", "share", "Steam")
        self.assertEqual(rs_install.steam_choice(), (flatpak, "it is installed, and has not been started yet"))
        self.installed("system", "snap")
        self.assertEqual(rs_install.steam_choice()[0], os.path.join(self.user, ".local", "share", "Steam"))
        self.installed()
        self.assertEqual(rs_install.steam_choice(), (os.path.join(self.user, ".local", "share", "Steam"),
                                                     "no Steam is installed"))
        snap = self.make("snap", library=True)  # a library, never signed in
        self.assertEqual(rs_install.steam_choice(), (snap, "it has a library"))

    def test_debians_folder_is_the_one_its_links_name(self):
        self.make("system", used=60)  # an older ~/.local/share/Steam, left
        deb = self.make("system", used=3600, top=os.path.join(self.user, ".steam", "debian-installation"))
        for link in ("steam", "root"):
            os.symlink(deb, os.path.join(self.user, ".steam", link))
        self.installed("system")
        system = rs_install.steams()[0]
        self.assertEqual((system["folder"], system["pipe"]), (deb, os.path.join(self.user, ".steam", "steam.pipe")))
        self.assertEqual(rs_install.steam_choice()[0], deb)

    def test_a_link_to_the_flatpaks_folder_is_the_flatpaks(self):
        flatpak = self.make("flatpak", used=60)
        link = os.path.join(self.user, ".local", "share", "Steam")
        os.makedirs(os.path.dirname(link))
        os.symlink(flatpak, link)  # (Flathub's tip, for the tray icon)
        self.installed("system", "flatpak")
        system, found = rs_install.steams()[0], rs_install.steams()[1]
        self.assertEqual((system["folder"], system["used"], system["library"]), (link, 0, False))  # (counted once)
        self.assertEqual(rs_install.steam_choice(), (found["folder"], "it was used last"))
        # the Flatpak removed, the link left: the system's Steam, started there, runs in it, by its own program
        self.installed("system")
        self.assertEqual(rs_install.steam_choice(), (link, "it is installed, and has not been started yet"))
        self.assertEqual((rs_install.steam_kind(link), rs_install.steam_argv(link)), ("system", ["steam-system"]))
        self.assertEqual(rs_install.steam_pipe(link), os.path.join(self.user, ".steam", "steam.pipe"))

    def test_the_copys_steam_removed_is_not_taken(self):
        flatpak = self.make("flatpak", used=3600)  # the copy's, its package removed since (its folder kept)
        system = self.make("system", used=10)
        self.installed("system")
        self.assertEqual(rs_install.steam_choice(None, flatpak), (system, "it was used last"))
        self.installed()  # (none installed: the copy's still)
        self.assertEqual(rs_install.steam_choice(None, flatpak),
                         (flatpak, "the copy of the game's files was made with it"))

    def test_a_steam_opened_without_its_folder_is_the_copys(self):
        """The window's Open Steam opens the Steam the setup or the refresh waits on: by the copy's Steam too."""
        self.make("system", used=10)
        flatpak = self.make("flatpak", used=3600)
        self.installed("system", "flatpak")
        os.environ["RS_NATIVE_HOME"] = self.home
        self.assertEqual(rs_install.steam_argv(), ["steam-system"])
        write(os.path.join(self.home, "game", ".rearmed", "source.json"), '{"steam": "%s"}' % flatpak)
        self.assertEqual(rs_install.steam_argv(), ["steam-flatpak"])
        self.assertEqual(rs_install.steam_folder(None, rs_install.recorded_steam(self.home)), flatpak)

    @unittest.skipUnless(hasattr(os, "mkfifo"), "no named pipes")
    def test_the_systems_folder_on_another_drive(self):
        elsewhere = os.path.realpath(self.make("system", used=10, top=os.path.join(self.tmp, "mnt", "u", ".local",
                                                                           "share", "Steam")))  # (another home's)
        for link in (os.path.join(".local", "share", "Steam"), os.path.join(".steam", "root")):
            os.makedirs(os.path.dirname(os.path.join(self.user, link)), exist_ok=True)
            os.symlink(elsewhere, os.path.join(self.user, link))
        flatpak = self.make("flatpak", used=60)
        self.installed("system", "flatpak")
        system = rs_install.steams()[0]
        self.assertEqual((system["folder"], system["pipe"]),
                         (elsewhere, os.path.join(self.user, ".steam", "steam.pipe")))
        self.running(elsewhere)
        self.assertEqual(rs_install.steam_choice(None, flatpak), (elsewhere, rs_install.RUNNING))

    @unittest.skipUnless(hasattr(os, "mkfifo"), "no named pipes")
    def test_the_flatpaks_folder_on_another_drive(self):
        games = self.make("flatpak", used=60, top=os.path.join(self.tmp, "mnt", "games", "Steam"))
        folder = os.path.join(self.user, self.TOPS["flatpak"], ".local", "share", "Steam")
        os.makedirs(os.path.dirname(folder))
        os.symlink(games, folder)
        self.installed("system", "flatpak")
        found = rs_install.steams()[1]
        self.assertEqual((found["folder"], bool(found["used"]), found["library"]), (folder, True, True))
        self.assertEqual(found["pipe"], os.path.join(self.user, self.TOPS["flatpak"], ".steam", "steam.pipe"))
        self.running(folder)
        self.assertEqual(rs_install.steam_choice(), (folder, rs_install.RUNNING))
        self.assertEqual(rs_install.steam_argv(folder), ["steam-flatpak"])

    @unittest.skipUnless(hasattr(os, "mkfifo"), "no named pipes")
    def test_no_start_while_the_flatpak_restarts_itself(self):
        flatpak = self.make("flatpak", used=60)
        self.installed("flatpak")
        ran = []
        with mock.patch.object(rs_install, "spawn", lambda argv: ran.append(argv) or True), \
                mock.patch.object(rs_install, "flatpak_steam_running", lambda: True):
            self.assertFalse(rs_install.steam_open(None, flatpak))  # (its sandbox there, its pipe not read yet)
            self.running(flatpak)
            self.assertTrue(rs_install.steam_open(None, flatpak))  # (read: its program hands the start on)
        self.assertEqual(ran, [["steam-flatpak"]])

    def test_a_home_reached_through_a_link(self):
        os.symlink(self.user, os.path.join(self.tmp, "linked"))
        os.environ["HOME"] = os.path.join(self.tmp, "linked")
        self.make("flatpak", used=60)
        self.installed("flatpak")
        self.assertEqual(rs_install.describe_steams(*rs_install.steam_choice())[0],
                         "Steam: ~/.var/app/com.valvesoftware.Steam/.local/share/Steam (Flathub's Steam (Flatpak); "
                         "it was used last)")

    def test_each_steam_by_its_own_program(self):
        self.installed("system", "flatpak", "snap")
        flatpak, snap = self.make("flatpak", library=False), self.make("snap", library=False)
        self.assertEqual(rs_install.steam_argv(flatpak), ["steam-flatpak"])
        self.assertEqual(rs_install.steam_argv(snap), ["steam-snap"])
        self.assertEqual(rs_install.steam_argv(self.steam), ["steam-system"])
        self.assertEqual(rs_install.steam_argv(), ["steam-system"])  # (steam_folder's: no Steam used yet)
        ran = []
        with mock.patch.object(rs_install, "spawn", lambda argv: ran.append(argv) or True), \
                mock.patch("sys.stdout", io.StringIO()) as out:
            self.assertTrue(rs_install.steam_open("steam://open/console", flatpak))
            self.assertTrue(rs_install.steam_command(snap, "download_depot", "221680", "221682"))
        self.assertEqual(ran, [["steam-flatpak", "steam://open/console"],
                               ["steam-snap", "+download_depot", "221680", "221682"]])
        self.assertIn("so Steam's console commands go to its program: steam-snap", out.getvalue())
        os.environ["RS_STEAM_EXE"] = "/bin/sh"  # a test's program: for every Steam
        self.assertEqual(rs_install.steam_argv(flatpak), ["/bin/sh"])

    def test_the_programs(self):
        program = STEAM_PROGRAM
        bins = {d: os.path.join(self.tmp, d) for d in ("snap", "exports", "games", "elsewhere")}
        for d in bins.values():
            os.chmod(write(os.path.join(d, "steam"), "#!/bin/sh\n"), 0o755)
        os.chmod(write(os.path.join(self.tmp, "flatpak", "flatpak"), "#!/bin/sh\n"), 0o755)
        bins["exports"] = write(os.path.join(self.tmp, "flatpak", "exports", "bin", "steam"), "#!/bin/sh\n")
        os.chmod(bins["exports"], 0o755)
        exports = os.path.dirname(bins["exports"])
        with mock.patch.object(rs_install, "SNAP_BINS", (bins["snap"],)), \
                mock.patch.object(rs_install, "SYSTEM_BINS", (bins["games"],)), \
                mock.patch.object(rs_install, "FLATPAK_INSTALLATIONS", os.path.join(self.tmp, "installations.d")):
            os.environ["PATH"] = os.pathsep.join([bins["snap"], exports, os.path.join(self.tmp, "flatpak")])
            # the system's: not the snap's, nor a Flatpak's export; Debian's in /usr/games, which the PATH lacks
            self.assertEqual(program("system"), [os.path.join(bins["games"], "steam")])
            os.environ["PATH"] = os.pathsep.join([bins["elsewhere"], bins["snap"]])
            self.assertEqual(program("system"), [os.path.join(bins["elsewhere"], "steam")])
            self.assertEqual(program("snap"), [os.path.join(bins["snap"], "steam")])
            # the Flatpak's: installed for the system, the user, or in an installation the system names
            os.environ["PATH"] = os.path.join(self.tmp, "flatpak")
            flatpak = [os.path.join(self.tmp, "flatpak", "flatpak"), "run", "com.valvesoftware.Steam"]
            os.environ["FLATPAK_SYSTEM_DIR"] = os.path.join(self.tmp, "system-flatpak")
            os.environ["FLATPAK_USER_DIR"] = os.path.join(self.tmp, "user-flatpak")
            self.assertIsNone(program("flatpak"))
            os.makedirs(os.path.join(self.tmp, "user-flatpak", "app", "com.valvesoftware.Steam"))
            self.assertEqual(program("flatpak"), flatpak)
            shutil.rmtree(os.path.join(self.tmp, "user-flatpak"))
            write(os.path.join(self.tmp, "installations.d", "extra.conf"),
                  '[Installation "extra"]\nPath=%s\n' % os.path.join(self.tmp, "extra"))
            os.makedirs(os.path.join(self.tmp, "extra", "app", "com.valvesoftware.Steam"))
            self.assertEqual(program("flatpak"), flatpak)
            os.environ["PATH"] = bins["snap"]  # no flatpak program: not started that way
            self.assertIsNone(program("flatpak"))

    def test_the_log_says_which_steam_and_why(self):
        flatpak = self.make("flatpak", used=60)
        self.installed("flatpak")
        lines = rs_install.describe_steams(*rs_install.steam_choice())
        self.assertEqual(lines[0], "Steam: ~/.var/app/com.valvesoftware.Steam/.local/share/Steam (Flathub's Steam "
                                   "(Flatpak); it was used last)")
        self.assertIn("the system's Steam: no folder, not running, not installed", lines[1])
        self.assertRegex(lines[2], r"Flathub's Steam \(Flatpak\): its folder ~/\.var/app/\S+, a library, last used "
                                   r"\S+ \S+, not running, started with steam-flatpak")
        self.assertEqual(len(lines), 4)
        self.assertTrue(os.path.isdir(flatpak))


class SteamStarts(Base):
    """The gate opens the Steam whose folder it watches, and once only while one is there or on its way."""

    def gate(self, states, up=False):
        gamefiles = self.tools()
        clock, opened = [0.0], []
        it = iter(states)

        def state(_):
            running = next(it)
            return gamefiles.SteamState(True, running, False)
        with mock.patch.object(rs_install, "steam_up", lambda: up):
            gate = gamefiles.SteamGate(self.steam, "the game", gamefiles.Guide(stream=io.StringIO()), state=state,
                                       opener=lambda: opened.append(clock[0]), clock=lambda: clock[0])
            for t in range(0, 200, 10):
                clock[0] = float(t)
                gate.ready()
        return opened

    def test_not_again_while_a_steam_restarts_itself(self):
        # seen at 0, gone from 10 (an update's restart, the Flatpak's first start): opened at 70, 60 s after it
        # was last seen, and again 60 s after that
        self.assertEqual(self.gate([True] + [False] * 19), [70.0, 130.0, 190.0])
        self.assertEqual(self.gate([False] * 20), [0.0, 60.0, 120.0, 180.0])  # never seen: at once
        self.assertEqual(self.gate([False] * 20, up=True), [])  # a pipe read, or the Flatpak's sandbox there

    @unittest.skipUnless(hasattr(os, "mkfifo"), "no named pipes")
    def test_a_setup_waits_for_the_steam_that_starts(self):
        """Debian's Steam, not started yet: its folder is one its first start makes, and the setup takes that."""
        gamefiles = self.tools()
        with mock.patch.object(rs_install, "steam_program", lambda kind: ["steam-" + kind] if kind == "system"
                               else None):
            deb = os.path.join(self.user, ".steam", "debian-installation")
            started = []

            def start(url=None, steam=None):
                started.append(steam)
                os.makedirs(os.path.join(deb, "steamapps"))
                write(os.path.join(deb, "logs", "connection_log.txt"),
                      "[2026-12-11 10:00:00] [Logged On, 4, 7] [U:1:42] RecvMsgClientLogOnResponse()\n")
                for link in ("steam", "root"):
                    os.symlink(deb, os.path.join(self.user, ".steam", link))
                pipe = os.path.join(self.user, ".steam", "steam.pipe")
                os.mkfifo(pipe)
                fd = os.open(pipe, os.O_RDONLY | os.O_NONBLOCK)
                self.addCleanup(os.close, fd)
                running[0] = True
                return True
            running = [False]
            said = []
            args = argparse.Namespace(steam=None, game=None, no_download=False)
            with mock.patch.object(rs_install, "steam_open", start), \
                    mock.patch.object(gamefiles, "steam_running", lambda: running[0]), \
                    mock.patch.object(rs_install, "steam_running", lambda: running[0]), \
                    mock.patch.object(rs_install.time, "sleep", lambda s: None):
                steam = rs_install.setup_steam(gamefiles, args, self.home, False, said.append)
        self.assertEqual(steam, deb)
        self.assertEqual(started, [os.path.join(self.user, ".local", "share", "Steam")])  # (where it would be)
        self.assertEqual(said[0], "Steam: ~/.local/share/Steam (the system's Steam; it is installed, and has not "
                                  "been started yet)")
        self.assertIn("Steam: ~/.steam/debian-installation (the system's Steam; it is running)", said)


class Dlc(Base):
    def test_the_accounts_dlc_is_the_shared_tools_answer(self):
        """Steam for Linux has no ticket of the game: the licenses in its caches, as on a Mac (test_gamefiles.py)."""
        gamefiles = self.tools()
        with mock.patch.object(gamefiles, "cached_dlc", lambda steam, app: [steam, app]):
            self.assertEqual(gamefiles.account_dlc(self.steam, 5), [self.steam, APP])


class Tools(Base):
    def test_the_macs_tools_have_linux_where_they_said_mac(self):
        gamefiles = self.tools()
        self.assertIs(gamefiles.steam_content_dirs, rs_install.content_folders)
        self.assertIs(gamefiles.steam_running, rs_install.steam_running)
        opened = []
        with mock.patch.object(rs_install, "steam_open", lambda url=None, steam=None: opened.append((url, steam))):
            gamefiles.SteamGate(self.steam, "the game", gamefiles.Guide()).opener()
        self.assertEqual(opened, [(None, self.steam)])  # the Steam whose folder the gate watches
        c = gamefiles.Copier("mac", "/src", "/dest")
        self.assertIs(c.clone, rs_install.reflink)
        self.assertIs(c.placement, rs_places.place)
        self.assertFalse(gamefiles.mac_game_pending(self.steam))
        self.assertEqual(gamefiles.mac_depot().game, rs_install.GAME_NAME)

    def test_no_step_is_worded_for_the_mac_app(self):
        gamefiles = self.tools()
        for code, (title, text) in gamefiles.GUIDE.items():
            for word in ("this Mac", "⌘", "Click", "click Stop", "Try Again", "installer", "Applications"):
                self.assertNotIn(word, title + " " + text, code)

    def test_where_steam_comes_from_on_arm64_is_the_install_guide(self):
        def text(machine):
            with mock.patch.object(rs_install, "MACHINE", machine):
                return rs_install.guide_words()["steam-missing"][1]
        self.assertIn("The install guide says how to get it on an arm64 PC", text("aarch64"))
        self.assertIn("Steam's website", text("x86_64"))

    def test_an_account_without_the_mac_game_is_told_what_learn_and_play_can_do(self):
        title, text = self.tools().GUIDE["wrong-account-mac"]
        self.assertIn("Learn & Play", text)
        self.assertIn("stop the setup", text)  # (it waits for another account: the window's Stop, zenity's Cancel)
        self.assertNotIn("has both", text)

    def test_a_clone_is_tried_across_device_numbers(self):
        gamefiles = self.tools()
        src = self.game(os.path.join(self.tmp, "game"))
        tried = []

        def clone(a, b):
            tried.append(b)
            shutil.copyfile(a, b)
            return True
        c = gamefiles.Copier("mac", src, os.path.join(self.home, "game"), clone=clone,
                             progress=gamefiles.Progress(stream=io.StringIO()))
        os.makedirs(os.path.join(self.home, "game", ".rearmed"))
        st = os.stat(os.path.join(src, "songs.psarc"))
        other = os.stat_result(tuple(st[:2]) + (st.st_dev + 1,) + tuple(st[3:]))  # as another subvolume's file
        self.assertTrue(c._clone_works(other, os.path.join(src, "songs.psarc")))
        self.assertEqual(len(tried), 1)
        self.assertFalse(os.path.lexists(tried[0]))  # the probe is gone
        self.assertTrue(c._clone_works(other, os.path.join(src, "songs.psarc")))
        self.assertEqual(len(tried), 1)  # once per device number


class Setup(Base):
    def test_a_game_folder_given(self):
        self.tools()
        src = self.game(os.path.join(self.tmp, "game"))
        self.assertEqual(self.setup("--game", src, "--no-download"), 0)
        self.assertTrue(rs_install.set_up(self.home))
        self.assertEqual(read(os.path.join(self.home, "image", rs_install.IMAGE_NAME)), "image of the game's program")
        import decrypt  # what it would have said to do about another build: not Steam's Verify, the Mac's
        self.assertTrue(decrypt.REPAIR.startswith("Copy the Mac game's folder again"), decrypt.REPAIR)
        game = os.path.join(self.home, "game")
        self.assertEqual(read(os.path.join(game, "songs.psarc")), "songs.psarc")
        self.assertEqual(read(os.path.join(game, "dlc", "song_m.psarc")), "mac song")
        self.assertFalse(os.path.exists(os.path.join(game, "dlc", "song_p.psarc")))  # the Windows archive
        self.assertFalse(os.path.exists(os.path.join(game, "Rocksmith2014.app")))    # the game's program: the image
        self.assertEqual(read(os.path.join(self.home, "image", rs_install.BINK_LIBRARY)), "RAD's library")  # beside it
        out = io.StringIO()
        with mock.patch.dict(os.environ, {"RS_STEAM_DIR": self.steam}):
            rs_install.status(argparse.Namespace(home=self.home), out)
        self.assertIn("the game's copy: complete", out.getvalue())
        self.assertIn("Steam: %s (the system's Steam; RS_STEAM_DIR names it)" % self.steam, out.getvalue())
        self.assertIn("song archives in game/dlc: 1", out.getvalue())

    def test_the_first_setup_on_a_raspberry_pi_starts_low(self):
        """VisualQuality and the upscaling, once: nothing of the player's is written over, nor on any other PC."""
        self.tools()
        import rs_settings
        src = self.game(os.path.join(self.tmp, "game"))
        shipped = "[Audio]\nLatencyBuffer=4\n[Renderer.MacOS]\nFullscreen=2\nVisualQuality=1\nMsaaSamples=4\n"
        write(os.path.join(src, "Rocksmith.ini"), shipped)
        ini, options = os.path.join(self.home, "game", "Rocksmith.ini"), os.path.join(self.home, "options.env")

        def again(pi, before=None):
            """A setup in a home with nothing but BEFORE, a file and its text; then the ini and the options."""
            shutil.rmtree(self.home, True)
            if before:
                write(os.path.join(self.home, before[0]), before[1])
            with mock.patch.object(rs_settings, "raspberry_pi_graphics", return_value=pi):
                self.assertEqual(self.setup("--game", src, "--no-download"), 0)
            return (read(ini) if os.path.exists(ini) else None), rs_settings.read_options(self.home)
        self.assertEqual(again(False), (None, {}))
        head = "[Renderer.MacOS]\n"
        low = shipped.replace("VisualQuality=1\n", "").replace(head, head + "VisualQuality=0\n")
        self.assertEqual(again(True), (low, {"RS_METAL_UPSCALE": "0"}))
        self.assertIn("starts with low picture settings", sys.stdout.getvalue())
        rs_install.prepare(self.home, self.steam, {})  # (a start keeps it)
        self.assertIn("\nVisualQuality=0\n", read(ini))
        # Install Again, with both set back by the player
        write(ini, shipped)
        os.remove(options)
        with mock.patch.object(rs_settings, "raspberry_pi_graphics", return_value=True):
            self.assertEqual(self.setup("--game", src, "--no-download"), 0)
        self.assertEqual((read(ini), os.path.exists(options)), (shipped, False))
        # settings made before the install; the renderer chosen in the window stays with the rest
        self.assertEqual(again(True, ("options.env", "RS_FPS=60\n")), (None, {"RS_FPS": "60"}))
        self.assertEqual(again(True, ("renderer", "vulkan\n"))[1], {"RS_METAL_UPSCALE": "0", "renderer": "vulkan"})
        # a game folder whose file has a quality of its own
        write(os.path.join(src, "Rocksmith.ini"), shipped.replace("Quality=1", "Quality=2"))
        self.assertEqual(again(True), (None, {"RS_METAL_UPSCALE": "0"}))

    def test_a_game_without_its_bink_library_is_set_up_all_the_same(self):
        """(the project's own plays the videos)"""
        self.tools()
        src = self.game(os.path.join(self.tmp, "game"))
        os.remove(os.path.join(src, os.path.dirname(rs_install.GAME_BINARY), rs_install.BINK_LIBRARY))
        self.assertEqual(self.setup("--game", src, "--no-download"), 0)
        self.assertFalse(os.path.exists(os.path.join(self.home, "image", rs_install.BINK_LIBRARY)))
        self.assertNotIn("video", sys.stdout.getvalue())
        _, notes = rs_install.prepare(self.home, self.steam, {})
        self.assertFalse([n for n in notes if "video" in n], notes)

    def test_the_title_logo_is_made_in_the_copy_and_never_fails_a_setup(self):
        self.tools()
        import logo
        src = self.game(os.path.join(self.tmp, "game"))
        made = []

        def build(archive, out):
            made.append((os.path.basename(archive), os.path.basename(out)))
            write(out, b"with the logo")
        game = os.path.join(self.home, "game")
        with mock.patch.dict(os.environ, {"RS_REARMED": "0"}), mock.patch.object(logo, "build", build):
            self.assertEqual(self.setup("--game", src, "--no-download"), 0)
        self.assertEqual(made, [])  # switched off: not made
        with mock.patch.object(logo, "build", side_effect=SystemExit("no key for this archive")):
            self.assertEqual(self.setup("--game", src, "--no-download"), 0)  # (the made-up archive is none)
        self.assertIn("the title logo was not made (no key for this archive)", sys.stdout.getvalue())
        self.assertFalse(os.path.exists(os.path.join(game, "static.psarc.rearmed")))
        with mock.patch.object(logo, "build", build):
            self.assertEqual(self.setup("--game", src, "--no-download"), 0)
            self.assertEqual(self.setup("--game", src, "--no-download"), 0)
        self.assertEqual(made, [("static.psarc.original", "static.psarc.rearmed")])  # once: it is there then
        rs_install.prepare(self.home, self.steam, {})
        self.assertEqual(read(os.path.join(game, "static.psarc")), "with the logo")
        self.assertTrue(rs_install.set_up(self.home))

    def test_a_folder_that_is_not_the_game(self):
        self.tools()
        with mock.patch("sys.stderr", io.StringIO()) as err:
            self.assertNotEqual(self.setup("--game", self.tmp, "--no-download"), 0)
        self.assertIn("not the Mac game's folder", err.getvalue())
        self.assertFalse(rs_install.set_up(self.home))
        # and the log says it too, as the error the setup ended with
        self.assertIn("not the Mac game's folder", read(os.path.join(self.home, "logs", "installer.log")))

    def test_a_setup_from_a_terminal_keeps_its_log_and_the_one_before(self):
        self.tools()
        src = self.game(os.path.join(self.tmp, "game"))
        with mock.patch("sys.stderr", io.StringIO()):
            self.assertNotEqual(self.setup("--game", self.tmp, "--no-download"), 0)
        self.assertEqual(self.setup("--game", src, "--no-download"), 0)
        logs = os.path.join(self.home, "logs")
        log = read(os.path.join(logs, "installer.log"))
        self.assertTrue(log.startswith("RS Re-ARMed Installer v%s on Linux — setup, " % rs_install.version()), log)
        self.assertIn("The Mac game: %s" % src, log)
        self.assertIn("not the Mac game's folder", read(os.path.join(logs, "previous-installer.log")))
        self.assertIn(rs_install.FOLDER_NO_DLC, log)
        self.assertIn("The Mac game: %s" % src, sys.stdout.getvalue())  # what it said is where it went as well

    def test_a_terminals_status_line_is_not_the_logs(self):
        class Terminal(io.StringIO):
            def isatty(self):
                return True
        out, log = Terminal(), io.StringIO()
        progress = rs_install.the_tools()[0].Progress(stream=rs_install._Both(out, log))
        progress(0.5, "Copying… 1 of 2")
        progress.say("Copied")
        self.assertEqual(out.getvalue(), "\r\033[KCopying… 1 of 2\nCopied\n")
        self.assertEqual(log.getvalue(), "Copied\n")

    def test_no_game_and_nothing_asked_of_steam(self):
        gamefiles = self.tools()
        with mock.patch.object(gamefiles, "steam_command", side_effect=AssertionError("Steam was asked")), \
                mock.patch("sys.stderr", io.StringIO()) as err:
            self.assertNotEqual(self.setup("--no-download"), 0)
        self.assertIn("download_depot 221680 221682", err.getvalue())  # what to enter in Steam's console

    def depot(self, gamefiles):
        """Steam's download of the made-up game, and a depot whose figures are that program's."""
        import hashlib
        top = self.game(os.path.join(self.steam, "steamrt64", "steamapps", "content", "app_%d" % APP, "depot_221682"))
        exe = os.path.join(top, rs_install.GAME_BINARY)
        cfg = {"steam_app": APP, "steam_depot": 221682, "depot_manifest": "", "depot_disk_bytes": 0,
               "disk_margin_bytes": 0, "exe_name": rs_install.GAME_BINARY.replace(os.sep, "/"),
               "exe_size": os.path.getsize(exe), "exe_sha256": hashlib.sha256(b"the game's program").hexdigest()}
        depot = gamefiles.Depot(cfg, lambda folder: exe if os.path.isfile(os.path.join(folder, cfg["exe_name"])) else None,
                                "the Mac game", "Downloading the Mac game", rs_install.GAME_NAME, "target.toml")
        p = mock.patch.object(gamefiles, "mac_depot", lambda target=None: depot)
        p.start()
        self.addCleanup(p.stop)
        return top

    def test_steams_download_with_the_dlc_of_its_depots(self):
        gamefiles = self.tools()
        self.depot(gamefiles)
        content = os.path.join(self.steam, "steamrt64", "steamapps", "content")
        write(os.path.join(content, "app_%d" % APP, "depot_258348", "dlc", "bought_m.psarc"), b"bought")
        write(os.path.join(content, "app_%d" % APP, "depot_258348", "dlc", "bought_p.psarc"), b"bought, for Windows")
        asked = []

        class Fetch:
            def __init__(self, steam, state, progress, guide, wait, game=None):
                asked.append((steam, os.path.basename(state), game, wait))

            def run(self):
                return []
        os.environ["RS_DLC_FETCH"] = "1"
        with mock.patch.object(gamefiles, "DlcFetch", Fetch):
            self.assertEqual(self.setup(), 0)
        # (Steam has two minutes to start and sign in, as the Mac installer gives it; a refresh's, 30 s)
        self.assertEqual(asked, [(self.steam, "dlc-fetched.json", rs_install.GAME_NAME, 120.0)])
        import decrypt
        self.assertEqual(decrypt.REPAIR, "Delete Steam's download of it, %s, and install again: Steam downloads it "
                         "afresh" % os.path.join(content, "app_%d" % APP, "depot_221682"))
        self.assertEqual(read(os.path.join(self.home, "game", "dlc", "bought_m.psarc")), "bought")
        self.assertEqual(read(os.path.join(self.home, "game", "dlc", "song_m.psarc")), "mac song")
        # a refresh: the DLC Steam has since downloaded, asked for first
        write(os.path.join(content, "app_%d" % APP, "depot_258349", "dlc", "later_m.psarc"), b"later")
        with mock.patch.object(gamefiles, "DlcFetch", Fetch):
            self.assertEqual(rs_install.main(["refresh", "--home", self.home]), 0)
        self.assertEqual(asked[1], (self.steam, "dlc-fetched.json", rs_install.GAME_NAME, 30.0))
        self.assertEqual(read(os.path.join(self.home, "game", "dlc", "later_m.psarc")), "later")

    def test_a_setup_with_the_dlc_there_does_not_wait_for_steam(self):
        """Steam closed: it isn't opened to ask for new DLC. Open: it has a refresh's time to sign in."""
        gamefiles, asked, running = self.tools(), [], [False]

        class Fetch:
            def __init__(self, steam, state, progress, guide, wait, game=None):
                asked.append((wait, game))

            def run(self):
                asked.append(self.skip())
                os.kill(os.getpid(), signal.SIGUSR1)  # the window's Skip the Rest
                asked.append(self.skip())
        os.environ["RS_DLC_FETCH"] = "1"
        said, before = [], signal.getsignal(signal.SIGUSR1)
        self.addCleanup(signal.signal, signal.SIGUSR1, before)
        with mock.patch.object(gamefiles, "DlcFetch", Fetch), \
                mock.patch.object(gamefiles, "steam_running", lambda: running[0]):
            def fetch(wait):
                asked.clear()
                said.clear()
                rs_install.fetch_dlc(gamefiles, self.steam, self.home, True, said.append, wait, "learn-play")
                return list(asked)
            self.assertEqual(fetch(120.0), [(120.0, gamefiles.GAME_LP), False, True])  # none yet: Steam has its time
            write(os.path.join(self.home, "dlc-fetched.json"), '{"done": [258348]}')
            self.assertEqual(fetch(120.0), [])
            self.assertIn("Steam is closed", said[0])
            self.assertEqual(fetch(30.0)[0][0], 30.0)  # (a refresh asks all the same)
            running[0] = True
            self.assertEqual(fetch(120.0)[0][0], 30.0)

    @unittest.skipUnless(hasattr(os, "mkfifo"), "no named pipes")
    def test_a_refresh_takes_the_steam_in_use_and_records_it(self):
        gamefiles = self.tools()
        self.depot(gamefiles)
        self.assertEqual(self.setup("--no-dlc"), 0)
        source = os.path.join(self.home, "game", ".rearmed", "source.json")
        self.assertEqual(rs_install.recorded_steam(self.home), self.steam)
        flatpak = os.path.join(self.user, ".var", "app", "com.valvesoftware.Steam", ".local", "share", "Steam")
        os.makedirs(flatpak)
        pipe = rs_install.steam_pipe(flatpak)
        os.makedirs(os.path.dirname(pipe))
        os.mkfifo(pipe)
        reader = os.open(pipe, os.O_RDONLY | os.O_NONBLOCK)  # Flathub's Steam runs now
        self.addCleanup(os.close, reader)
        asked = []

        class Fetch:
            def __init__(self, steam, *a, **kw):
                asked.append(steam)

            def run(self):
                return []
        os.environ["RS_DLC_FETCH"] = "1"
        with mock.patch.object(gamefiles, "DlcFetch", Fetch):
            self.assertEqual(rs_install.main(["refresh", "--home", self.home, "--steam", self.steam]), 0)
            self.assertEqual(asked, [self.steam])  # (the folder given)
            self.assertEqual(rs_install.main(["refresh", "--home", self.home]), 0)
        self.assertEqual(asked[1], flatpak)
        self.assertEqual(rs_install.recorded_steam(self.home), flatpak)
        self.assertIn('"steam": "%s"' % flatpak, read(source))
        self.assertIn("The copy takes Steam's files from ~/.var/app/com.valvesoftware.Steam/.local/share/Steam now, "
                      "no longer from %s." % self.steam, sys.stdout.getvalue())
        alias = os.path.join(self.tmp, "alias")  # the same Steam by another path: no change of Steam
        os.symlink(flatpak, alias)
        with mock.patch.object(gamefiles, "DlcFetch", Fetch):
            self.assertEqual(rs_install.main(["refresh", "--home", self.home, "--steam", alias]), 0)
        self.assertEqual(asked[2], alias)
        self.assertEqual(sys.stdout.getvalue().count("The copy takes Steam's files"), 1)
        self.assertEqual(rs_install.recorded_steam(self.home), flatpak)

    def test_the_dlc_left(self):
        gamefiles = self.tools()
        self.depot(gamefiles)
        os.environ["RS_DLC_FETCH"] = "1"
        with mock.patch.object(gamefiles, "DlcFetch", side_effect=AssertionError("the DLC was asked for")):
            self.assertEqual(self.setup("--no-dlc"), 0)
        self.assertTrue(rs_install.set_up(self.home))

    def test_a_game_that_runs_is_left_alone(self):
        self.tools()
        src = self.game(os.path.join(self.tmp, "game"))
        with mock.patch.object(rs_install, "game_running", lambda edition=None: True), \
                mock.patch("sys.stderr", io.StringIO()) as err:
            self.assertEqual(self.setup("--game", src), 1)
        self.assertIn("quit the game first", err.getvalue())
        self.assertFalse(os.path.exists(os.path.join(self.home, "game")))


class Ini(unittest.TestCase):
    def test_the_two_keys_are_forced(self):
        text = "[Audio]\nLatencyBuffer=4\n[Net]\nAutoLogin=1\nUseProxy=1\n[Renderer.MacOS]\nFullscreen=2\nDisableBrowser=0\n"
        self.assertEqual(rs_install.offline_ini(text),
                         "[Audio]\nLatencyBuffer=4\n[Net]\nAutoLogin=0\nUseProxy=1\n[Renderer.MacOS]\n"
                         "DisableBrowser=1\nFullscreen=2\n")

    def test_in_a_file_without_them_and_in_none(self):
        self.assertEqual(rs_install.offline_ini("[Audio]\nLatencyBuffer=4\n"),
                         "[Audio]\nLatencyBuffer=4\n[Net]\nAutoLogin=0\n[Renderer.MacOS]\nDisableBrowser=1\n")
        self.assertEqual(rs_install.offline_ini(""), "[Net]\nAutoLogin=0\n[Renderer.MacOS]\nDisableBrowser=1\n")

    def test_the_games_own_line_ends_and_a_second_pass(self):
        once = rs_install.offline_ini("[Net]\r\nAutoLogin=1\r\n[Renderer.MacOS]\r\nDisableBrowser=0\r\n")
        self.assertEqual(once, "[Net]\nAutoLogin=0\n[Renderer.MacOS]\nDisableBrowser=1\n")
        self.assertEqual(rs_install.offline_ini(once), once)

    def test_a_key_of_that_name_in_another_section_stays(self):
        text = "[Other]\nAutoLogin=1\n[Net]\nAutoLogin=1\n"
        self.assertIn("[Other]\nAutoLogin=1\n", rs_install.offline_ini(text))

    def test_the_output_buffer_when_one_is_given(self):
        self.assertEqual(rs_install.offline_ini("[Audio]\nLatencyBuffer=4\nEnableMicrophone=0\n", 2),
                         "[Audio]\nLatencyBuffer=2\nEnableMicrophone=0\n[Net]\nAutoLogin=0\n[Renderer.MacOS]\n"
                         "DisableBrowser=1\n")


def helper_from_a_mount(test, folder, what, args, tool, script):
    """rs_install.py --restore-WHAT PID ARGS (keep_helper's), a helper that waits on PID, the game, run from a copy of
    this folder's files as from an AppImage's mount, with a shell SCRIPT in FOLDER standing in for the program TOOL.
    Once the helper waits, the copy is deleted and the game (a process reading its input) ends, as when Steam starts an
    AppImage: its mount goes with the game. The helper's output."""
    mount = os.path.join(folder, "mount")
    os.makedirs(mount)
    for f in ("rs_install.py", "rs_settings.py", "rs_cards.py"):
        shutil.copy(os.path.join(HERE, f), mount)
    fake = write(os.path.join(folder, "bin", tool), "#!/bin/sh\n" + script)
    os.chmod(fake, 0o755)
    game = subprocess.Popen([sys.executable, "-c", "import sys; sys.stdin.read()"], stdin=subprocess.PIPE)
    helper = subprocess.Popen([sys.executable, "-I", os.path.join(mount, "rs_install.py"), "--restore-" + what,
                               str(game.pid)] + args, stdin=subprocess.DEVNULL, stderr=subprocess.PIPE,
                              env=dict(os.environ, PATH=os.path.dirname(fake) + os.pathsep + os.environ["PATH"]))
    for p in (game, helper):  # the helper ignores SIGTERM
        test.addCleanup(lambda p=p: (p.poll() is None and p.kill(), p.wait()))
    test.addCleanup(helper.stderr.close)

    def waiting():  # its pidfd open: past everything it does before the game ends
        fds = "/proc/%d/fd" % helper.pid
        try:
            return any("pidfd" in os.readlink(os.path.join(fds, n)) for n in os.listdir(fds))
        except OSError:
            return False
    deadline = time.monotonic() + 30
    while not waiting() and helper.poll() is None and time.monotonic() < deadline:
        time.sleep(0.02)
    test.assertIsNone(helper.poll())
    shutil.rmtree(mount)
    game.stdin.close()
    game.wait()
    return helper.communicate(timeout=30)[1]


class MinQuantum(unittest.TestCase):
    """Lower PipeWire's minimum buffer while playing (RS_AUDIO_MIN_QUANTUM), with a stand-in for pw-metadata."""
    LISTING = ("Found \"settings\" metadata 31\nupdate: id:0 key:'clock.rate' value:'48000' type:''\n"
               "update: id:0 key:'clock.min-quantum' value:'%d' type:''\nupdate: id:0 key:'clock.max-quantum' "
               "value:'2048' type:''\n")

    def setUp(self):
        self.game = tempfile.mkdtemp(prefix="rs-quantum-test-")
        self.addCleanup(shutil.rmtree, self.game, True)
        self.value, self.missing, self.kept = 256, False, []

    def run_(self, argv, **kw):
        if self.missing:
            raise FileNotFoundError(argv[0])
        if argv == ["pw-metadata", "-n", "settings"]:
            return subprocess.CompletedProcess(argv, 0, self.LISTING % self.value, "")
        self.assertEqual(argv[:5], ["pw-metadata", "-n", "settings", "0", "clock.min-quantum"])
        self.value = int(argv[5])
        return subprocess.CompletedProcess(argv, 0, "", "")

    def ini(self, text):
        write(os.path.join(self.game, "Rocksmith.ini"), text)

    def lower(self, env, keep=True):
        notes = []
        rs_install.lower_quantum(self.game, env, notes, self.run_, lambda *a: self.kept.append(a) or keep)
        return notes

    def test_the_games_buffer(self):
        frames = lambda **env: rs_install.game_frames(self.game, env)  # noqa: E731
        self.assertEqual(frames(), 256)  # no ini: the game's 256
        self.ini("[Audio]\nLatencyBuffer=1\n")
        self.assertEqual((frames(), frames(RS_AUDIO_FRAMES="64"), frames(RS_AUDIO_FRAMES="512")), (128, 64, 128))
        self.ini("[Audio]\nLatencyBuffer=4\n")
        self.assertEqual((frames(RS_AUDIO_FRAMES="8"), frames(RS_AUDIO_FRAMES="9000"), frames(RS_AUDIO_FRAMES="-5")),
                         (32, 512, 256))
        self.assertEqual((frames(RS_AUDIO_FRAMES="0"), frames(RS_AUDIO_FRAMES="x")), (None, None))  # the game's own
        # the sound engine's smaller block: the buffer goes with it, and may be all of its ring
        self.assertEqual([frames(RS_WWISE_BLOCK=b) for b in ("", "256", "128", "64", "32")], [256, 256, 128, 64, 32])
        self.assertEqual([frames(RS_WWISE_BLOCK="64", RS_AUDIO_FRAMES=n) for n in ("128", "512")], [128, 256])
        self.assertEqual(frames(RS_WWISE_BLOCK="64", RS_AUDIO_FRAMES="512", RS_AUDIO_ONE_CALLBACK="0"), 128)
        self.ini("[Other]\nLatencyBuffer=1\n[Audio]\nLatencyBuffer=99\n")
        self.assertEqual(frames(), 256)

    def test_lowered_for_the_run_and_the_helper_started(self):
        self.ini("[Audio]\nLatencyBuffer=1\n")
        notes = self.lower({"RS_AUDIO_MIN_QUANTUM": "1"})
        self.assertEqual((self.value, self.kept), (128, [(128, 256)]))
        self.assertEqual(notes, ["[audio] PipeWire's minimum buffer lowered from 256 frames to the game's 128 until the "
                                 "game ends (RS_AUDIO_MIN_QUANTUM=1)"])

    def test_nothing_without_the_switch_a_larger_minimum_or_pipewire(self):
        self.ini("[Audio]\nLatencyBuffer=4\n")
        self.assertEqual(self.lower({}), [])
        self.assertEqual(self.lower({"RS_AUDIO_MIN_QUANTUM": "1"}), [
            "[audio] PipeWire's minimum buffer, 256 frames, is no larger than the game's 256: left as it is "
            "(RS_AUDIO_MIN_QUANTUM=1)"])
        self.ini("[Audio]\nLatencyBuffer=1\n")
        self.value = 32
        notes = self.lower({"RS_AUDIO_MIN_QUANTUM": "1"})
        self.assertEqual(notes, ["[audio] PipeWire's minimum buffer, 32 frames, is no larger than the game's 128: left "
                                 "as it is (RS_AUDIO_MIN_QUANTUM=1)"])
        self.assertTrue("leaves the buffer to the game" in self.lower({"RS_AUDIO_MIN_QUANTUM": "1",
                                                                       "RS_AUDIO_FRAMES": "0"})[0])
        self.missing = True
        self.assertTrue("were not found" in self.lower({"RS_AUDIO_MIN_QUANTUM": "1"})[0])
        self.assertEqual((self.value, self.kept), (32, []))

    def test_put_back_at_once_when_the_helper_cannot_start(self):
        notes = self.lower({"RS_AUDIO_MIN_QUANTUM": "1", "RS_AUDIO_FRAMES": "128"}, keep=False)
        self.assertEqual((self.value, self.kept), (256, [(128, 256)]))
        self.assertIn("could not be started", notes[0])

    def test_the_helper_puts_it_back_when_the_game_has_ended(self):
        for s in (signal.SIGINT, signal.SIGQUIT, signal.SIGHUP, signal.SIGTERM):  # the helper ignores them
            self.addCleanup(signal.signal, s, signal.getsignal(s))
        ended = subprocess.Popen([sys.executable, "-c", "pass"])
        ended.wait()
        out = tempfile.TemporaryFile()
        self.addCleanup(out.close)
        self.value = 128
        self.assertEqual(rs_install.restore_quantum([str(ended.pid), "128", "256"], self.run_, out.fileno()), 0)
        self.assertEqual(self.value, 256)
        out.seek(0)
        self.assertEqual(out.read(), b"[audio] PipeWire's minimum buffer back to 256 frames\n")
        self.value = 64  # set again while the game ran: left so
        rs_install.restore_quantum([str(ended.pid), "128", "256"], self.run_, out.fileno())
        self.assertEqual(self.value, 64)

    @unittest.skipUnless(hasattr(os, "pidfd_open") and os.path.isdir("/proc/self/fd"), "waits on a pidfd (Linux)")
    def test_the_helper_needs_none_of_its_files_once_waiting(self):
        """Started from an AppImage (Steam starts one so), the helper's folder is the AppImage's mount, which goes when
        the game ends: Game Mode's first start left PipeWire's minimum lowered."""
        value = write(os.path.join(self.game, "value"), "128")
        said = helper_from_a_mount(self, self.game, "quantum", ["128", "256"], "pw-metadata",
                                   "v=%s\nif [ $# -eq 2 ]; then printf \"update: id:0 key:'clock.min-quantum' "
                                   "value:'%%s' type:''\\n\" \"$(cat \"$v\")\"; else printf %%s \"$5\" > \"$v\"; fi\n"
                                   % value)
        self.assertEqual(said, b"[audio] PipeWire's minimum buffer back to 256 frames\n")
        self.assertEqual(read(value), "256")


class WifiPowerSave(unittest.TestCase):
    """Wi-Fi power saving off while playing (RS_WIFI_POWER_SAVE_OFF), with a stand-in for busctl and steamos-manager."""
    ON = {"RS_WIFI_POWER_SAVE_OFF": "1"}

    def setUp(self):
        self.on, self.missing, self.refused, self.kept = True, False, False, 0
        folder = tempfile.mkdtemp(prefix="rs-wifi-test-")
        self.addCleanup(shutil.rmtree, folder, True)
        self.mark = os.path.join(folder, rs_install.WIFI_MARK)
        self.game = False  # a game of another home running

    def run_(self, argv, **kw):
        self.assertEqual(argv[:2] + argv[3:7], ["busctl", "--user"] + rs_settings.WIFI_PROPERTY)
        if self.missing:
            return subprocess.CompletedProcess(argv, 1, "", "Failed to get property WifiPowerManagementState on "
                                               "interface %s: The name is not activatable\n" % argv[5])
        if argv[2] == "get-property":
            return subprocess.CompletedProcess(argv, 0, "u %d\n" % self.on, "")
        self.assertEqual((argv[2], argv[7:]), ("set-property", ["u", argv[8]]))
        if not self.refused:
            self.on = argv[8] == "1"
        return subprocess.CompletedProcess(argv, 1 if self.refused else 0, "", "")

    def awake(self, env, keep=True):
        notes = []

        def kept(mark):
            self.assertEqual(mark, self.mark)
            self.assertTrue(os.path.exists(mark))  # there before the helper is
            self.kept += 1
            return keep
        rs_install.wifi_awake(env, notes, self.run_, kept, self.mark, lambda: self.game)
        return notes

    def test_off_for_the_run_and_the_helper_started(self):
        self.assertEqual(self.awake(self.ON), ["[audio] Wi-Fi power saving off until the game ends "
                                               "(RS_WIFI_POWER_SAVE_OFF=1)"])
        self.assertEqual((self.on, self.kept), (False, 1))
        self.assertEqual(read(self.mark), "%d\n" % os.getpid())  # the run's mark: the game's process

    def test_nothing_without_the_switch_steamos_manager_or_power_saving(self):
        self.assertEqual(self.awake({}), [])
        self.assertTrue(self.on)
        self.on = False
        self.assertEqual(self.awake(self.ON), ["[audio] Wi-Fi power saving is off already: left as it is "
                                               "(RS_WIFI_POWER_SAVE_OFF=1)"])
        self.missing = True
        self.assertIn("steamos-manager was not found", self.awake(self.ON)[0])
        self.assertEqual(self.kept, 0)
        self.assertFalse(os.path.exists(self.mark))  # none of these is the game's doing

    def test_refused_or_without_its_helper_left_on(self):
        self.refused = True
        self.assertIn("could not be switched off", self.awake(self.ON)[0])
        self.refused = False
        notes = self.awake(self.ON, keep=False)
        self.assertEqual((self.on, self.kept), (True, 1))
        self.assertIn("could not be started", notes[0])
        self.assertFalse(os.path.exists(self.mark))

    def test_left_off_by_a_run_that_ended_badly_is_switched_on_at_the_next_start(self):
        """The machine lost power or the session was killed while the game ran: its helper never switched power
        saving on again, and steamos-manager keeps it off. The next start, with the switch off now, puts it back."""
        self.awake(self.ON)
        self.assertEqual((self.on, self.kept), (False, 1))  # ... and the helper never runs
        self.game = True  # a game of another home runs: its to finish
        self.assertEqual(self.awake({}), [])
        self.assertFalse(self.on)
        self.game = False
        self.assertEqual(self.awake({}), ["[audio] Wi-Fi power saving was left off by an earlier run that ended "
                                          "before it could switch it on again: on again"])
        self.assertTrue(self.on)
        self.assertFalse(os.path.exists(self.mark))
        self.assertEqual(self.awake({}), [])  # once

    def test_left_off_and_the_switch_still_on_the_run_takes_it_over(self):
        self.awake(self.ON)
        self.assertEqual(self.awake(self.ON), ["[audio] Wi-Fi power saving was left off by an earlier run: off until "
                                               "the game ends (RS_WIFI_POWER_SAVE_OFF=1)"])
        self.assertEqual((self.on, self.kept), (False, 2))
        self.assertTrue(os.path.exists(self.mark))
        self.awake(self.ON, keep=False)  # without its helper: on again, and no mark
        self.assertTrue(self.on)
        self.assertFalse(os.path.exists(self.mark))

    def test_a_mark_of_power_saving_on_again_since_or_steamos_manager_gone(self):
        write(self.mark, "1\n")
        self.on = True  # switched on since, by hand or in Steam's settings
        self.assertEqual(self.awake({}), [])
        self.assertTrue(self.on)
        self.assertFalse(os.path.exists(self.mark))
        write(self.mark, "1\n")
        self.on, self.missing = False, True  # nothing to ask: the mark stays for a start that can
        self.assertEqual(self.awake({}), [])
        self.assertTrue(os.path.exists(self.mark))
        self.missing, self.refused = False, True
        self.assertEqual(self.awake({}), ["[audio] Wi-Fi power saving was left off by an earlier run, and could not "
                                          "be switched on again"])
        self.assertTrue(os.path.exists(self.mark))

    def test_the_helper_switches_it_on_again_when_the_game_has_ended(self):
        for s in (signal.SIGINT, signal.SIGQUIT, signal.SIGHUP, signal.SIGTERM):  # the helper ignores them
            self.addCleanup(signal.signal, s, signal.getsignal(s))
        ended = subprocess.Popen([sys.executable, "-c", "pass"])
        ended.wait()
        out = tempfile.TemporaryFile()
        self.addCleanup(out.close)
        self.on = False
        write(self.mark, "%d\n" % ended.pid)
        self.assertEqual(rs_install.restore_wifi([str(ended.pid), self.mark], self.run_, out.fileno()), 0)
        self.assertTrue(self.on)
        self.assertFalse(os.path.exists(self.mark))
        out.seek(0)
        self.assertEqual(out.read(), b"[audio] Wi-Fi power saving on again\n")
        write(self.mark, "%d\n" % ended.pid)
        rs_install.restore_wifi([str(ended.pid), self.mark], self.run_, out.fileno())  # switched on meanwhile
        self.assertFalse(os.path.exists(self.mark))
        write(self.mark, "%d\n" % ended.pid)
        self.missing = True
        rs_install.restore_wifi([str(ended.pid), self.mark], self.run_, out.fileno())  # steamos-manager gone
        self.assertTrue(os.path.exists(self.mark))  # for the next start
        self.missing, self.on = False, False
        rs_install.restore_wifi([str(ended.pid)], self.run_, out.fileno())  # a helper of an earlier version: no mark
        self.assertTrue(self.on)
        out.seek(0)
        self.assertEqual(out.read(), b"[audio] Wi-Fi power saving on again\n" * 2)

    @unittest.skipUnless(hasattr(os, "pidfd_open") and os.path.isdir("/proc/self/fd"), "waits on a pidfd (Linux)")
    def test_the_helper_needs_none_of_its_files_once_waiting(self):
        folder = tempfile.mkdtemp(prefix="rs-wifi-test-")
        self.addCleanup(shutil.rmtree, folder, True)
        value = write(os.path.join(folder, "value"), "0")
        mark = write(os.path.join(folder, rs_install.WIFI_MARK), "1\n")
        said = helper_from_a_mount(self, folder, "wifi", [mark], "busctl",
                                   "v=%s\ncase $2 in get-property) printf 'u %%s\\n' \"$(cat \"$v\")\";;\n"
                                   "set-property) printf %%s \"$8\" > \"$v\";; esac\n" % value)
        self.assertEqual(said, b"[audio] Wi-Fi power saving on again\n")
        self.assertEqual(read(value), "1")
        self.assertFalse(os.path.exists(mark))


class Overlay(unittest.TestCase):
    """The Performance overlay's MangoHud settings: without the GPU's readings on NVIDIA's driver."""
    def setUp(self):
        folder = tempfile.mkdtemp(prefix="rs-hud-test-")
        self.addCleanup(shutil.rmtree, folder, True)
        self.nvidia = os.path.join(folder, "version")

    def settings(self, env):
        notes = []
        rs_install.hud_settings(env, notes, self.nvidia)
        return notes

    def test_nothing_without_nvidias_driver(self):
        env = {"PATH": "/bin"}
        self.assertEqual((self.settings(env), env), ([], {"PATH": "/bin"}))

    def test_no_gpu_readings_with_nvidias_driver_over_the_players_own_file(self):
        write(self.nvidia, "NVRM version: NVIDIA UNIX Open Kernel Module for x86_64  595.71.05\n")
        env = {}
        self.assertIn("without the GPU's readings", self.settings(env)[0])
        self.assertEqual(env, {"MANGOHUD_CONFIG": "read_cfg,gpu_stats=0"})

    def test_a_players_own_mangohud_config_is_left_as_it_is(self):
        write(self.nvidia, "NVRM version: NVIDIA\n")
        env = {"MANGOHUD_CONFIG": "fps,gpu_stats"}
        self.assertIn("gpu_stats=0 stops them", self.settings(env)[0])
        self.assertEqual(env, {"MANGOHUD_CONFIG": "fps,gpu_stats"})

    def test_a_mangohud_config_set_empty_is_not_the_players(self):
        write(self.nvidia, "NVRM version: NVIDIA\n")
        env = {"MANGOHUD_CONFIG": ""}
        self.assertIn("without the GPU's readings", self.settings(env)[0])
        self.assertEqual(env, {"MANGOHUD_CONFIG": "read_cfg,gpu_stats=0"})

    def test_the_game_in_mangohud_when_it_is_on(self):
        bin_ = os.path.join(os.path.dirname(self.nvidia), "bin")
        hud = os.path.join(bin_, "mangohud")
        write(hud, "#!/bin/sh\n")
        os.chmod(hud, 0o755)
        notes = []
        self.assertEqual(rs_install.with_hud(["game", "-x"], {"PATH": bin_}, notes), ["game", "-x"])  # (off)
        self.assertEqual(notes, [])
        self.assertEqual(rs_install.with_hud(["game"], {"PATH": bin_, "RS_METAL_HUD": "1"}, notes),
                         [hud, "--dlsym", "game"])
        self.assertIn("the performance overlay: MangoHud (RS_METAL_HUD=1)", notes)
        self.assertEqual(rs_install.with_hud(["game"], {"PATH": bin_}, [], on=True), [hud, "--dlsym", "game"])
        notes = []
        self.assertEqual(rs_install.with_hud(["game"], {"PATH": os.path.dirname(self.nvidia)}, notes, on=True),
                         ["game"])
        self.assertEqual(notes, ["the performance overlay (RS_METAL_HUD=1) needs MangoHud, which is not installed "
                                 "here"])


class HdrTest(unittest.TestCase):
    """hdr-test: what the test picture sets is saved for both games, beside the options there are."""
    def setUp(self):
        self.home = tempfile.mkdtemp(prefix="rs-hdr-test-")
        self.addCleanup(shutil.rmtree, self.home, True)
        self.program = os.path.join(self.home, "program")

    def run_it(self, script, homes=("", "learn-play"), env=()):
        write(self.program, "#!/bin/sh\n[ \"$1 $2\" = \"--hdr-test --hdr-save\" ] || exit 9\n" + script)
        os.chmod(self.program, 0o755)
        home = os.path.join(self.home, "rs")
        for h in homes:
            os.makedirs(os.path.join(home, h), exist_ok=True)
        out = io.StringIO()
        with mock.patch.dict(os.environ, dict(env, RS_REARMED_BIN=self.program)), \
                mock.patch.object(rs_install, "runs_as_is", lambda: True):
            status = rs_install.hdr_test(argparse.Namespace(home=home), out)
        import rs_settings
        return status, out.getvalue(), [rs_settings.read_options(os.path.join(home, h)) for h in ("", "learn-play")]

    def test_saved_for_both(self):
        import rs_settings
        home = os.path.join(self.home, "rs")
        rs_settings.save_options(home, {"RS_HDR": "glow", "RS_HDR_PEAK": "900", "RS_METAL_MSAA": "4"})
        status, said, options = self.run_it('[ "$RS_HDR $RS_HDR_PEAK" = "glow 900" ] || exit 8\n'
                                            'printf "RS_HDR_WHITE=120\\nRS_HDR_PEAK=\\n" > "$3"\n')
        self.assertEqual(status, 0)
        self.assertEqual(options, [{"RS_HDR": "glow", "RS_HDR_WHITE": "120", "RS_METAL_MSAA": "4"}, {"RS_HDR_WHITE": "120"}])
        self.assertEqual(said.count("saved in"), 2)
        self.assertNotIn("HDR is off", said)

    def test_left_as_it_was(self):
        status, said, options = self.run_it("exit 0\n")
        self.assertEqual((status, said, options), (0, "", [{}, {}]))
        self.assertEqual(self.run_it("exit 1\n")[0], 1)

    def test_with_no_game_set_up_and_hdr_off(self):
        status, said, options = self.run_it('echo RS_HDR_WHITE=150 > "$3"\n', homes=())
        self.assertEqual(options, [{}, {}])
        self.assertIn("nothing was saved: RS_HDR_WHITE=150", said)
        self.assertIn("HDR is off in Settings and switches", said)


class Start(Base):
    def made(self):
        self.tools()
        self.assertEqual(self.setup("--game", self.game(os.path.join(self.tmp, "game")), "--no-download"), 0)
        return os.path.join(self.home, "game")

    def test_the_environment_of_a_start(self):
        game = self.made()
        write(os.path.join(self.home, "settings.env"), "# switches\nRS_MODS_INTRO=0\nPATH=/nowhere\nRS_FPS=30\n")
        write(os.path.join(self.home, "options.env"), "RS_AUDIO_FRAMES=128\nRS_MODS_LOG=1\nRS_FPS = 120\nRS_NONE=1\n")
        write(os.path.join(game, ".rearmed", "steam.env"), "# facts\nRS_STEAM_DLC=1,2\nRS_STEAM_LANGUAGE=german\n")
        env, notes = rs_install.prepare(self.home, self.steam, {"PATH": "/bin", "RS_MODS_LOG": "0", "RS_STEAM_LANGUAGE": "french"})
        self.assertEqual(env["PATH"], "/bin")  # only the page's keys are taken, each from its own file
        self.assertNotIn("RS_NONE", env)
        self.assertEqual((env["RS_MODS_INTRO"], env["RS_FPS"], env["RS_AUDIO_FRAMES"]), ("0", "120", "128"))
        self.assertEqual(env["RS_MODS_LOG"], "0")  # the environment wins, and the log says so
        self.assertIn("[options] RS_MODS_LOG=1 not used: the environment has RS_MODS_LOG=0", notes)
        self.assertEqual((env["RS_STEAM_DLC"], env["RS_STEAM_LANGUAGE"]), ("1,2", "french"))
        self.assertEqual(env["RS_NATIVE_HOME"], self.home)
        self.assertEqual(env["RS_STEAM_DATA_DIR"], os.path.join(self.home, "steam"))

    STEAM_ENV = ("# the game's Steam facts\n# RS_STEAM_ID: the license\nRS_STEAM_DLC=248750,258341\n"
                 "RS_STEAM_LANGUAGE=german\nRS_STEAM_OWNED=206166,222041\nRS_STEAM_ID=76561197960277777\n"
                 "RS_STEAM_MODE=real\nRS_NETGUARD=log\nRS_STEAM_KEEP_CREDENTIALS=1\n")

    def steam_start(self, steam_env, options=None, base=None):
        """prepare's environment and notes, with the copy's steam.env (None: none) and options.env (None: none)."""
        game = os.path.join(self.home, "game")
        for name, text in ((os.path.join(game, ".rearmed", "steam.env"), steam_env),
                           (os.path.join(self.home, "options.env"), options)):
            if text is None:
                if os.path.exists(name):
                    os.remove(name)
            else:
                write(name, text)
        env, notes = rs_install.prepare(self.home, self.steam, dict(base or {}))
        return env, [n for n in notes if n.startswith("[steam]")]

    def facts(self, env):
        return [env.get(k) for k in ("RS_STEAM_DLC", "RS_STEAM_OWNED", "RS_STEAM_LANGUAGE", "RS_STEAM_ID")]

    def test_the_copys_four_steam_facts_and_nothing_else_it_says(self):
        # as the Mac launcher's steam_facts: the file never sets the guard's mode, the Steam layer's or the credentials
        self.made()
        env, steam = self.steam_start(self.STEAM_ENV)
        self.assertEqual(self.facts(env), ["248750,258341", "206166,222041", "german", "76561197960277777"])
        for key in ("RS_NETGUARD", "RS_STEAM_KEEP_CREDENTIALS", "RS_STEAM_MODE"):
            self.assertNotIn(key, env)
        self.assertEqual(steam, ["[steam] first Rocksmith DLC counted as owned: 2 "
                                 "(2 found by the copy, 0 more set by hand)"])

    def test_first_rocksmith_dlc_set_by_hand_is_added_to_the_copys(self):
        # options.env, then the environment: beside the ones the copy found, not in their place
        self.made()
        want = ["248750,258341", "206166,222041,206090,206091", "german", "76561197960277777"]
        log = ["[steam] first Rocksmith DLC counted as owned: 4 (2 found by the copy, 2 more set by hand)"]
        env, steam = self.steam_start(self.STEAM_ENV, "RS_STEAM_OWNED=206090, 222041,206091,\n")
        self.assertEqual((self.facts(env), steam), (want, log))
        env, steam = self.steam_start(self.STEAM_ENV, base={"RS_STEAM_OWNED": "206090 222041 206091 206090"})
        self.assertEqual((self.facts(env), steam), (want, log))

    def test_the_other_steam_facts_set_by_hand_replace_the_copys(self):
        self.made()
        env, _ = self.steam_start(self.STEAM_ENV, "RS_STEAM_DLC=none\nRS_STEAM_LANGUAGE=french\n", {"RS_STEAM_ID": "5"})
        self.assertEqual(self.facts(env), ["none", "206166,222041", "french", "5"])
        env, _ = self.steam_start(self.STEAM_ENV, base={"RS_STEAM_LANGUAGE": ""})  # empty: not set
        self.assertEqual(env["RS_STEAM_LANGUAGE"], "german")

    def test_all_set_by_hand_stays_all(self):
        self.made()
        for options, base in (("RS_STEAM_OWNED=all\n", None), (None, {"RS_STEAM_OWNED": "all"})):
            env, steam = self.steam_start(self.STEAM_ENV, options, base)
            self.assertEqual(env["RS_STEAM_OWNED"], "all")
            self.assertEqual(steam, ["[steam] first Rocksmith DLC counted as owned: all (set by hand)"])

    def test_first_rocksmith_dlc_by_hand_alone(self):
        # a copy that found none (no line, or no steam.env at all)
        self.made()
        for steam_env in ("RS_STEAM_DLC=248750\n", None):
            env, steam = self.steam_start(steam_env, "RS_STEAM_OWNED=206090,206091\n")
            self.assertEqual(env["RS_STEAM_OWNED"], "206090,206091")
            self.assertEqual(steam, ["[steam] first Rocksmith DLC counted as owned: 2 "
                                     "(0 found by the copy, 2 more set by hand)"])
        env, steam = self.steam_start(None)
        self.assertNotIn("RS_STEAM_OWNED", env)
        self.assertEqual(steam, ["[steam] first Rocksmith DLC counted as owned: 0 "
                                 "(0 found by the copy, 0 more set by hand)"])

    def test_steady_usb_audio_turns_the_render_in_the_callback_on_with_its_rule(self):
        self.made()
        config = os.path.join(self.tmp, "config")
        write(os.path.join(self.home, "options.env"), "RS_AUDIO_USB_STEADY=1\n")
        env, notes = rs_install.prepare(self.home, self.steam, {"XDG_CONFIG_HOME": config})
        self.assertNotIn("RS_AUDIO_ONE_CALLBACK", env)  # no rule in place: said, and nothing else
        self.assertTrue(any("rule is not in" in n for n in notes))
        write(rs_settings.usb_rule_path({"XDG_CONFIG_HOME": config}), rs_settings.USB_RULE)
        env, notes = rs_install.prepare(self.home, self.steam, {"XDG_CONFIG_HOME": config})
        self.assertEqual(env["RS_AUDIO_ONE_CALLBACK"], "1")
        self.assertIn("[options] RS_AUDIO_ONE_CALLBACK=1, with RS_AUDIO_USB_STEADY", notes)
        env, _ = rs_install.prepare(self.home, self.steam, {"XDG_CONFIG_HOME": config, "RS_AUDIO_ONE_CALLBACK": "0"})
        self.assertEqual(env["RS_AUDIO_ONE_CALLBACK"], "0")  # set either way: kept
        env, _ = rs_install.prepare(self.home, self.steam, {"XDG_CONFIG_HOME": config, "RS_AUDIO_ONE_CALLBACK": ""})
        self.assertEqual(env["RS_AUDIO_ONE_CALLBACK"], "1")  # set empty: not set

    def test_the_start_names_the_copys_steam_to_the_game(self):
        self.made()
        os.makedirs(self.steam)
        self.assertEqual(rs_install.steam_choice(None, rs_install.recorded_steam(self.home)),
                         (self.steam, "the copy of the game's files was made with it"))
        env, _ = rs_install.prepare(self.home, self.steam, {"RS_STEAM_DIR": "/elsewhere"})
        self.assertEqual(env["RS_STEAM_DIR"], self.steam)  # (the Steam layer's: the account's name, the library)

    def test_the_games_heap_is_asked_for_on_huge_pages(self):
        self.made()
        with mock.patch.object(rs_install.os, "sysconf", lambda name: 4096):
            env, _ = rs_install.prepare(self.home, self.steam, {})
            self.assertEqual(env["GLIBC_TUNABLES"], "glibc.malloc.hugetlb=1")
            for given, is_ in (("glibc.malloc.tcache_count=4", "glibc.malloc.tcache_count=4:glibc.malloc.hugetlb=1"),
                               ("glibc.malloc.hugetlb=0", "glibc.malloc.hugetlb=0")):
                env, _ = rs_install.prepare(self.home, self.steam, {"GLIBC_TUNABLES": given})
                self.assertEqual(env["GLIBC_TUNABLES"], is_)
            env, _ = rs_install.prepare(self.home, self.steam, {"RS_HUGE_PAGES": "0"})
            self.assertNotIn("GLIBC_TUNABLES", env)
        with mock.patch.object(rs_install.os, "sysconf", lambda name: 16384):
            env, _ = rs_install.prepare(self.home, self.steam, {})
            self.assertNotIn("GLIBC_TUNABLES", env)

    def test_an_empty_steam_data_dir_is_the_homes(self):
        self.made()
        env, _ = rs_install.prepare(self.home, self.steam, {"RS_STEAM_DATA_DIR": ""})
        self.assertEqual(env["RS_STEAM_DATA_DIR"], os.path.join(self.home, "steam"))
        env, _ = rs_install.prepare(self.home, self.steam, {"RS_STEAM_DATA_DIR": "/elsewhere"})
        self.assertEqual(env["RS_STEAM_DATA_DIR"], "/elsewhere")

    def test_the_ini_is_offline_and_keeps_what_the_game_saved(self):
        game = self.made()
        self.assertFalse(os.path.exists(os.path.join(game, "Rocksmith.ini")))  # the copy keeps the install's aside
        rs_install.prepare(self.home, self.steam, {})
        self.assertEqual(read(os.path.join(game, "Rocksmith.ini")),
                         "[Audio]\nLatencyBuffer=4\n[Net]\nAutoLogin=0\n[Renderer.MacOS]\nDisableBrowser=1\n")
        write(os.path.join(game, "Rocksmith.ini"), "[Audio]\nLatencyBuffer=2\n[Net]\nAutoLogin=1\n")
        rs_install.prepare(self.home, self.steam, {"RS_LATENCY_BUFFER": "99"})  # not a size the game has: left
        self.assertEqual(read(os.path.join(game, "Rocksmith.ini")),
                         "[Audio]\nLatencyBuffer=2\n[Net]\nAutoLogin=0\n[Renderer.MacOS]\nDisableBrowser=1\n")
        rs_install.prepare(self.home, self.steam, {"RS_LATENCY_BUFFER": "3"})
        self.assertIn("LatencyBuffer=3\n", read(os.path.join(game, "Rocksmith.ini")))

    def test_the_saves_start_from_steams_without_the_stored_sign_in(self):
        self.made()
        remote = os.path.join(self.steam, "userdata", "77", str(APP), "remote")
        write(os.path.join(remote, "abc_PRFLDB"), b"profile")
        write(os.path.join(remote, "LocalProfiles.json"), b"{}")
        write(os.path.join(remote, "crd"), b"sign-in")
        write(os.path.join(self.steam, "userdata", "77", "620", "remote", "other"), b"another game's")
        rs_install.prepare(self.home, self.steam, {})
        mine = os.path.join(self.home, "steam", "77", str(APP), "remote")
        self.assertEqual(sorted(os.listdir(mine)), ["LocalProfiles.json", "abc_PRFLDB"])
        self.assertEqual(os.listdir(os.path.join(self.home, "steam")), ["77"])
        self.assertIn("without crd", read(os.path.join(self.home, "logs", "seed.log")))
        # once: the saves are RS Re-ARMed's own from then on, and Steam's are never written
        write(os.path.join(mine, "abc_PRFLDB"), b"played here")
        write(os.path.join(remote, "abc_PRFLDB"), b"played in Steam")
        write(os.path.join(mine, "crd"), b"left by something")
        rs_install.prepare(self.home, self.steam, {})
        self.assertEqual(read(os.path.join(mine, "abc_PRFLDB")), "played here")
        self.assertFalse(os.path.exists(os.path.join(mine, "crd")))
        self.assertEqual(read(os.path.join(remote, "crd")), "sign-in")

    def test_no_seeding_when_switched_off(self):
        self.made()
        write(os.path.join(self.steam, "userdata", "77", str(APP), "remote", "abc_PRFLDB"), b"profile")
        rs_install.prepare(self.home, self.steam, {"RS_NATIVE_SEED": "0"})
        self.assertEqual(os.listdir(os.path.join(self.home, "steam")), [])

    def test_the_title_logo_is_the_one_that_is_there(self):
        game = self.made()
        link = os.path.join(game, "static.psarc")
        rs_install.prepare(self.home, self.steam, {})
        self.assertEqual(os.readlink(link), "static.psarc.original")
        write(os.path.join(game, "static.psarc.rearmed"), b"with the logo")
        rs_install.prepare(self.home, self.steam, {})
        self.assertEqual(read(link), "with the logo")
        rs_install.prepare(self.home, self.steam, {"RS_REARMED": "0"})
        self.assertEqual(read(link), "static.psarc")

    def test_a_newer_program_makes_the_menu_overlay_again(self):
        gamefiles = self.tools()
        game = self.made()
        stamp = os.path.join(game, ".rearmed", "overlay-tool")
        self.assertEqual(read(stamp).strip(), rs_install.overlay_stamp())  # the setup's
        gamefiles.cache_overlay.mark_players(game, True)  # (as a cache that can be read leaves it)
        write(os.path.join(game, "Update", "game_split.psarc"), "their scene")
        made = []
        with mock.patch.object(gamefiles.cache_overlay, "make", lambda g, e, p: made.append((g, e, p)) or ["a", "b"]):
            _, notes = rs_install.prepare(self.home, self.steam, {})
            self.assertEqual((made, [n for n in notes if "menus" in n]), ([], []))  # the same program: nothing
            write(stamp, "an older program's\n")
            _, notes = rs_install.prepare(self.home, self.steam, {})
            self.assertEqual(made, [(game, "mac", True)])  # (players 3 and 4 are on by default)
            self.assertIn("[menus] the menu overlay made again by this version (2 files)", notes)
            rs_install.prepare(self.home, self.steam, {})
            self.assertEqual(len(made), 1)  # once
            write(stamp, b"\xff\xfe\x80")  # (damaged: as another program's)
            rs_install.prepare(self.home, self.steam, {})
            self.assertEqual((len(made), read(stamp).strip()), (2, rs_install.overlay_stamp()))
        with mock.patch.object(gamefiles.cache_overlay, "make", side_effect=ValueError("a cache it cannot read")):
            write(stamp, "an older program's\n")
            _, notes = rs_install.prepare(self.home, self.steam, {})  # never the start's end
            self.assertIn("[menus] the menu overlay was not made again: a cache it cannot read", notes)

    def test_the_menu_overlay_follows_the_number_of_players(self):
        """Players 3 and 4, on by default, switched off or on in the settings (or the environment): made again once,
        with them or not; and where their files can't be made the game is started for two."""
        gamefiles = self.tools()
        game, overlay, made = self.made(), gamefiles.cache_overlay, []

        split, can = os.path.join(game, "Update", "game_split.psarc"), [True]

        def make(g, edition, players):
            made.append(players)
            overlay.mark_players(g, players)
            if players and can[0]:
                write(split, "their scene")
            elif os.path.isfile(split):
                os.unlink(split)
            return ["a"]

        def start(env=None):
            made.clear()
            env, notes = rs_install.prepare(self.home, self.steam, env or {})
            return env.get("RS_MODS_PLAYERS"), list(made), [n for n in notes if "[menus]" in n]
        options = os.path.join(self.home, "options.env")
        with mock.patch.object(overlay, "make", make):
            overlay.mark_players(game, False)  # (a copy from before they were on)
            self.assertEqual(start(), (None, [True], ["[menus] the menu overlay made again with players 3 and 4 (1 files)"]))
            self.assertEqual(start(), (None, [], []))
            write(options, "RS_MODS_PLAYERS=2\n")
            self.assertEqual(start(), ("2", [False],
                                       ["[menus] the menu overlay made again without players 3 and 4 (1 files)"]))
            self.assertEqual(start(), ("2", [], []))
            self.assertFalse(overlay.players_marked(game))
            self.assertEqual(start({"RS_MODS_PLAYERS": "3"}), ("3", [True], mock.ANY))
            self.assertEqual(start({"RS_MODS_PLAYERS": "4"}), ("4", [], []))
            os.unlink(options)
            overlay.mark_players(game, False)
            can[0] = False
            two = "[menus] no files of players 3 and 4 in the copy: the game is for two players"
            self.assertEqual(start(), ("2", [True], [mock.ANY, two]))
            self.assertEqual(start(), ("2", [], [two]))  # not tried at each start

    def test_the_appimage_has_the_overlays_tools(self):
        makefile = os.path.join(HERE, "..", "Makefile")
        if not os.path.exists(makefile):
            self.skipTest("the Makefile is not here (a packaged build)")
        for name in ("gamefiles.py", "cache_overlay.py", "bank_players.py", "psarc_key.py"):
            self.assertIn("../tools/play-native/%s " % name, read(makefile))

    def test_a_second_start_does_nothing_of_a_starts_work(self):
        """The first start after an update makes the menus' overlay again before the game is there."""
        self.made()
        args = argparse.Namespace(home=self.home, steam=self.steam, rest=[])
        with rs_install.one_game(self.home), mock.patch.object(rs_install, "prepare") as prepare:
            with self.assertRaisesRegex(rs_install.Failure, "already running, or still starting"):
                rs_install.run(args)
            for step in (rs_install.setup, rs_install.refresh):
                with mock.patch.object(rs_install, "openssl_check"), \
                        self.assertRaisesRegex(rs_install.Failure, "still starting: quit the game first"):
                    step(argparse.Namespace(home=self.home, steam=self.steam, progress_lines=False))
        prepare.assert_not_called()

    def test_a_second_setup_does_nothing(self):
        """Two write the same files: the second ends with a line, and leaves the first's log alone."""
        import rs_lp
        for argv, home in (([], self.home), (["--learn-play"], rs_lp.home_of(self.home))):
            for cmd in ("setup", "refresh"):
                for lines in ([], ["--progress-lines"]):
                    said = io.StringIO()
                    with rs_install.one_setup(home), contextlib.redirect_stderr(said), \
                            mock.patch.object(rs_install, cmd) as mac, mock.patch.object(rs_lp, cmd) as lp:
                        self.assertEqual(rs_install.main([cmd, "--home", self.home] + argv + lines), 1)
                    self.assertIn("Another setup or refresh is running in %s." % home, said.getvalue())
                    mac.assert_not_called(), lp.assert_not_called()
                    self.assertFalse(os.path.exists(os.path.join(home, "logs", "installer.log")))

    def test_the_first_start_after_an_update_says_it_takes_longer(self):
        """... once, in a notification, where there is no terminal: nothing is seen while it works."""
        gamefiles, told = self.tools(), []
        game = self.made()
        self.addCleanup(setattr, rs_install.starting, "said", False)
        with mock.patch.dict(os.environ, {"DISPLAY": ":0"}), \
                mock.patch.object(rs_install, "on_terminal", return_value=False), \
                mock.patch.object(rs_install.shutil, "which", lambda name, *a, **k: "/usr/bin/" + name), \
                mock.patch.object(rs_install, "spawn", told.append), \
                mock.patch.object(gamefiles.cache_overlay, "make", lambda g, e, p: ["a"]):
            rs_install.prepare(self.home, self.steam, {})
            self.assertEqual(told, [])  # (this version's already)
            write(os.path.join(game, ".rearmed", "overlay-tool"), "an older program's\n")
            rs_install.prepare(self.home, self.steam, {})
            rs_install.starting("RS Re-ARMed")
        self.assertEqual(told, [["notify-send", "RS Re-ARMed",
                                 "RS Re-ARMed is starting. After an update this takes a little longer."]])

    def test_no_copy_no_start(self):
        with self.assertRaises(rs_install.Failure) as e:
            rs_install.prepare(self.home, self.steam, {})
        self.assertEqual(e.exception.code, 3)
        os.makedirs(os.path.join(self.home, "game", ".rearmed"))  # a copy that was stopped
        with self.assertRaises(rs_install.Failure) as e:
            rs_install.prepare(self.home, self.steam, {})
        self.assertIn("incomplete", str(e.exception))

    def test_where_output_goes_nowhere(self):
        with open(os.devnull, "w") as null, open(os.path.join(self.tmp, "file"), "w") as real:
            self.assertTrue(rs_install.goes_nowhere(null.fileno()))
            self.assertFalse(rs_install.goes_nowhere(real.fileno()))
        r, w = os.pipe()
        self.assertFalse(rs_install.goes_nowhere(w))
        os.close(r)
        os.close(w)
        self.assertTrue(rs_install.goes_nowhere(w))  # closed

    def program(self):
        """A stand-in for rs-rearmed: what it was started with, to a file; it stays until told to end."""
        said = os.path.join(self.tmp, "started")
        exe = write(os.path.join(self.tmp, "rs-rearmed-stand-in"),
                    "#!/bin/sh\necho \"args: $@\"\necho \"home: $RS_NATIVE_HOME\" > \"%s\"\necho \"args: $@\" >> \"%s\"\n"
                    "while [ ! -e \"%s.end\" ]; do sleep 0.05; done\n" % (said, said, said))
        os.chmod(exe, 0o755)
        return exe, said

    @unittest.skipIf(rs_install.MACHINE == "aarch64", "the Mac game's start: its own program's, as on x86-64 (the "
                     "program the test starts is the setup, on arm64 Learn & Play's)")
    def test_the_start_runs_the_program_with_the_image_and_the_copy(self):
        game = self.made()
        exe, said = self.program()
        env = dict(os.environ, RS_REARMED_BIN=exe, RS_STEAM_DIR=self.steam, RS_ALLOW_ROOT="1")  # (a container's root)
        argv = [sys.executable, os.path.join(HERE, "rs_install.py"), "--home", self.home]
        first = subprocess.Popen(argv + ["run", "--", "--frames", "5"], env=env, stdout=subprocess.DEVNULL,
                                 stderr=subprocess.DEVNULL)
        self.addCleanup(first.kill)
        for _ in range(200):
            if os.path.exists(said) and len(read(said).splitlines()) == 2:
                break
            time.sleep(0.05)
        self.assertEqual(read(said).splitlines(),
                         ["home: %s" % self.home, "args: --image %s --run %s --frames 5"
                          % (os.path.join(self.home, "image", rs_install.IMAGE_NAME), game)])
        # one game at a time, while the first one runs
        second = subprocess.run(argv, env=env, capture_output=True, text=True)
        self.assertEqual(second.returncode, 1)
        self.assertIn("already running", second.stderr)
        write(said + ".end")
        self.assertEqual(first.wait(timeout=20), 0)
        # output that went nowhere is in the log, after the version
        logs = os.path.join(self.home, "logs")
        first_log = read(os.path.join(logs, "last-run.log"))
        self.assertTrue(first_log.startswith("RS Re-ARMed v%s on Linux — " % rs_install.version()), first_log)
        self.assertIn("args: --image", first_log)
        # and with the first one over, the app's own start (no command) runs the game; its output goes where it went
        # (here a pipe, as a terminal's would) and into the log too, the first run's kept
        os.unlink(said)
        third = subprocess.run(argv, env=env, capture_output=True, text=True, timeout=20)
        self.assertEqual(third.returncode, 0, third.stderr)
        self.assertIn("args: --image", third.stdout)
        third_log = read(os.path.join(logs, "last-run.log"))
        self.assertIn("args: --image", third_log)
        self.assertNotIn("--frames", third_log)
        self.assertEqual(read(os.path.join(logs, "previous-run.log")), first_log)

    @unittest.skipUnless(sys.platform.startswith("linux"), "the copy opens its outputs anew through /proc")
    def test_the_copy_never_waits_for_an_output_that_is_not_read(self):
        """A terminal held by ^S, here a pipe nobody reads: the game's output goes on into the log, the pipe gets
        what it had room for, then a line saying what it missed."""
        log = os.path.join(self.tmp, "last-run.log")
        r, w = os.pipe()
        self.addCleanup(os.close, r)
        helper = subprocess.Popen([sys.executable, "-I", os.path.join(HERE, "rs_install.py"), "--copy-output", log],
                                  stdin=subprocess.PIPE, stdout=w)
        os.close(w)
        self.addCleanup(helper.kill)
        line = b"x" * 99 + b"\n"
        feed = threading.Thread(target=lambda: (helper.stdin.write(line * 2000), helper.stdin.flush()), daemon=True)
        feed.start()
        feed.join(20)
        self.assertFalse(feed.is_alive(), "the copy waited for the pipe nobody reads")
        for _ in range(200):
            if os.path.getsize(log) >= 200000:
                break
            time.sleep(0.05)
        self.assertEqual(os.path.getsize(log), 200000)
        os.set_blocking(r, False)
        shown = b""
        while True:
            try:
                got = os.read(r, 65536)
            except BlockingIOError:
                break
            shown += got
        self.assertTrue(0 < len(shown) < 200000)
        helper.stdin.write(b"after\n")
        helper.stdin.close()
        self.assertEqual(helper.wait(20), 0)
        os.set_blocking(r, True)
        rest = b"".join(iter(lambda: os.read(r, 65536), b""))
        self.assertEqual(rest, b"[rs-rearmed: %d bytes of the output not shown here: %s has them]\nafter\n"
                         % (200000 - len(shown), log.encode()))
        self.assertTrue(read(log).endswith("x\nafter\n"))

    def test_the_copy_of_two_outputs_to_their_places_and_the_log(self):
        log = os.path.join(self.tmp, "last-run.log")
        write(log, "head\n")
        out, err = os.path.join(self.tmp, "out"), os.path.join(self.tmp, "err")
        script = ("import os, sys\nsys.stdout.write('to out\\n'); sys.stdout.flush()\n"
                  "sys.stderr.write('to err\\n'); sys.stderr.flush()\n")
        code = ("import os, sys, runpy\nsys.path.insert(0, %r)\nimport rs_install\n"
                "assert rs_install.keep_output(%r, [1, 2])\nos.execv(sys.executable, [sys.executable, '-c', %r])\n"
                % (HERE, log, script))
        with open(out, "w") as o, open(err, "w") as e:
            subprocess.run([sys.executable, "-I", "-c", code], stdout=o, stderr=e, timeout=20, check=True)
        for _ in range(100):  # (the helper ends just after the program)
            if read(log).count("\n") == 3:
                break
            time.sleep(0.05)
        self.assertEqual((read(out), read(err)), ("to out\n", "to err\n"))
        self.assertEqual(sorted(read(log).splitlines()), ["head", "to err", "to out"])


class Processor(Base):
    def cpuinfo(self, flags):
        return write(os.path.join(self.tmp, "cpuinfo"), "processor\t: 0\nflags\t\t: %s\nbugs\t\t: none\n" % flags)

    def test_a_processor_without_ssse3_is_told_before_a_setup(self):
        """An AMD Phenom II's flags: SSE3 (pni), no SSSE3. The setup stops before it copies or downloads anything."""
        path = self.cpuinfo("fpu sse sse2 pni cx16 popcnt sse4a")
        with mock.patch.object(rs_install.processor_check, "__defaults__", (path,)):
            with mock.patch.object(rs_install, "tell") as told:
                self.assertEqual(self.setup(), 1)
        self.assertIn("lacks SSSE3", told.call_args[0][0])
        self.assertFalse(os.path.exists(os.path.join(self.home, "image")))
        self.assertIn("lacks SSSE3", read(os.path.join(self.home, "logs", "installer.log")))

    def test_a_processor_with_it_and_a_system_without_the_file_go_on(self):
        rs_install.processor_check(self.cpuinfo("fpu sse sse2 pni ssse3 sse4_1"))
        rs_install.processor_check(os.path.join(self.tmp, "no-cpuinfo"))

    def test_an_arm64_processor_is_not_checked(self):
        """arm64 Linux: Learn & Play's code is built for the PC; x86's flags are no question there."""
        path = write(os.path.join(self.tmp, "cpuinfo"), "processor\t: 0\nFeatures\t: fp asimd flags\n")
        with mock.patch.object(rs_install, "MACHINE", "aarch64"):
            rs_install.processor_check(path)
            rs_install.processor_check(self.cpuinfo("fpu sse sse2 pni"))


class Arm64(Base):
    """arm64 Linux with an AppImage that has no part of the Mac game's program (a build without it: the release's
    today): the Mac game's code can't run there, and the setup's commands are Learn & Play's. With that part:
    test_rs_mac.py."""

    def setUp(self):
        super().setUp()
        machine = mock.patch.object(rs_install, "MACHINE", "aarch64")
        machine.start()
        self.addCleanup(machine.stop)
        import rs_mac
        nohost = mock.patch.object(rs_mac, "find_host", lambda: None)
        nohost.start()
        self.addCleanup(nohost.stop)

    def test_the_mac_game_is_not_offered_and_no_processor_is_checked(self):
        self.assertFalse(rs_install.mac_game_here(self.home))
        self.assertFalse(rs_install.runs_as_is())
        cpu = write(os.path.join(self.tmp, "cpuinfo"), "processor\t: 0\nflags\t\t: fpu sse2\n")
        self.assertIsNone(rs_install.processor_check(cpu))  # (x86-64's check: Processor's)

    def test_setup_refresh_and_run_are_learn_plays(self):
        import rs_lp
        seen = []
        with mock.patch.object(rs_lp, "setup", lambda a: seen.append(("setup", a.learn_play)) or 0), \
                mock.patch.object(rs_lp, "refresh", lambda a: seen.append(("refresh", a.learn_play)) or 0), \
                mock.patch.object(rs_lp, "run", lambda a: seen.append(("run", a.learn_play)) or 0):
            for cmd in ("setup", "refresh", "run"):
                self.assertEqual(rs_install.main(["--home", self.home, cmd, "--progress-lines"]
                                                 if cmd != "run" else ["--home", self.home, cmd]), 0)
        self.assertEqual(seen, [("setup", True), ("refresh", True), ("run", True)])

    def test_the_start_is_learn_plays(self):
        import rs_lp
        with mock.patch.object(rs_lp, "run", lambda a: 7), mock.patch.object(rs_install, "have_window", lambda: False):
            self.assertEqual(rs_install.main(["--home", self.home]), 7)
        with mock.patch.object(rs_install, "installer", lambda a: 8), \
                mock.patch.object(rs_install, "have_window", lambda: True):
            self.assertEqual(rs_install.main(["--home", self.home]), 8)  # not set up: the window, to install it

    def test_a_download_opened_makes_the_menus_copy_this_version(self):
        """As start() does for the Mac game: else the menu would go on starting the old copy, which relinks the game
        with its own lp-host.o, and the two would take turns."""
        import rs_lp
        os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data")
        os.environ["APPIMAGE"] = write(os.path.join(self.tmp, "Downloads", "RS.AppImage"), b"the app")
        write(rs_install.kept_app(self.home), b"the old app")
        write(os.path.join(self.tmp, "data", "applications", "rs-rearmed-learn-play.desktop"), "[Desktop Entry]\n")
        args = argparse.Namespace(home=self.home, steam=None)
        for written in (None, PermissionError(13, "Permission denied")):
            with mock.patch.object(rs_lp, "installed", return_value=True), \
                    mock.patch.object(rs_install, "have_window", return_value=True), \
                    mock.patch.object(rs_lp, "menu_entry", side_effect=written) as entry, \
                    mock.patch.object(rs_install, "installer", return_value=0) as window, \
                    mock.patch("sys.stderr", io.StringIO()) as err:
                self.assertEqual(rs_install.start_learn_play(args), 0)
            self.assertEqual((entry.call_count, window.call_count), (1, 1))
            self.assertEqual("menu entry could not be written" in err.getvalue(), written is not None)
        with mock.patch.object(rs_lp, "installed", return_value=False), \
                mock.patch.object(rs_install, "have_window", return_value=True), \
                mock.patch.object(rs_lp, "menu_entry") as entry, \
                mock.patch.object(rs_install, "installer", return_value=0):
            rs_install.start_learn_play(args)  # not set up: the window's Install writes it
        self.assertEqual(entry.call_count, 0)

    def test_the_menu_has_no_mac_game(self):
        out = io.StringIO()
        with mock.patch.object(rs_install, "menu_entry", lambda home: self.fail("the Mac game's entry")), \
                contextlib.redirect_stdout(out):
            self.assertEqual(rs_install.main(["--home", self.home, "menu"]), 0)


class Openssl(Base):
    def test_a_system_without_openssl_is_told_before_a_setup_or_refresh(self):
        which = rs_install.shutil.which
        without = lambda name, *a, **k: None if name == "openssl" else which(name, *a, **k)
        with mock.patch.object(rs_install.shutil, "which", without), mock.patch.object(rs_install, "tell") as told:
            self.assertEqual(self.setup(), 1)
            self.assertIn("needs the openssl program", told.call_args[0][0])
            self.assertEqual(rs_install.main(["refresh", "--home", self.home]), 1)
            self.assertIn("needs the openssl program", told.call_args[0][0])
        self.assertFalse(os.path.exists(os.path.join(self.home, "image")))


class Isolated(Base):
    def test_the_files_beside_it_are_found_as_the_package_starts_it(self):
        """python3 -I, the package's way (launch.sh), leaves a script's own folder out of the search."""
        r = subprocess.run([sys.executable, "-I", "-c",
                            "import runpy, sys; sys.argv = ['rs_install.py', '--home', sys.argv[1], 'status']\n"
                            "m = runpy.run_path(sys.argv[0] and %r, run_name='loaded')\n"
                            "import rs_settings; print(len(rs_settings.MODS))" % os.path.join(HERE, "rs_install.py"),
                            self.home], capture_output=True, text=True)
        self.assertEqual((r.returncode, r.stdout.strip()), (0, "14"), r.stderr)


class Menu(Base):
    def test_the_entry_starts_this_program_and_offers_the_installer(self):
        os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data")
        home = os.path.join(self.tmp, "a home")
        said = rs_install.menu_entry(home)
        entry = os.path.join(self.tmp, "data", "applications", "rs-rearmed.desktop")
        self.assertIn(entry, said)
        text = read(entry)
        exe = '"%s" "%s" --home "%s"' % (sys.executable, os.path.join(HERE, "rs_install.py"), home)
        self.assertIn("\nExec=%s\n" % exe, text)
        self.assertIn("\nExec=%s installer\n" % exe, text)
        icon = os.path.join(self.tmp, "data", "icons", "hicolor", "scalable", "apps", "rs-rearmed.svg")
        self.assertIn("\nIcon=%s\n" % icon, text)  # (by its path: Plasma's taskbar may have missed the name before)
        self.assertIn("\nStartupWMClass=rs-rearmed\n", text)
        self.assertTrue(os.path.isfile(icon))

    def test_the_icon_is_named_by_its_path_as_a_desktop_entry_string(self):
        data = os.path.join(self.tmp, "a\\data")
        os.environ["XDG_DATA_HOME"] = data
        rs_install.menu_entry(self.home)
        icon = os.path.join(self.tmp, "a\\\\data", "icons", "hicolor", "scalable", "apps", "rs-rearmed.svg")
        self.assertIn("\nIcon=%s\n" % icon, read(os.path.join(data, "applications", "rs-rearmed.desktop")))
        # with no icon to put there, the theme's name
        with mock.patch.object(rs_install, "menu_icon"):
            os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data2")
            rs_install.menu_entry(self.home)
        self.assertIn("\nIcon=rs-rearmed\n", read(os.path.join(self.tmp, "data2", "applications", "rs-rearmed.desktop")))

    def test_an_appimage_is_kept_in_the_home_folder(self):
        os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data")
        os.environ["APPIMAGE"] = write(os.path.join(self.tmp, "Downloads", "RS.AppImage"), b"the app")
        rs_install.menu_entry(self.home)
        keep = os.path.join(self.home, "app", "RS_Re-ARMed.AppImage")
        self.assertEqual(read(keep), "the app")
        self.assertTrue(os.access(keep, os.X_OK))
        self.assertIn('\nExec="%s" --home "%s"\n' % (keep, self.home), read(os.path.join(self.tmp, "data", "applications", "rs-rearmed.desktop")))
        os.environ["APPIMAGE"] = keep  # started from the kept one: nothing to copy
        rs_install.menu_entry(self.home)
        self.assertEqual(read(keep), "the app")

    def test_the_window_has_a_hidden_entry_for_its_icon(self):
        """KDE Plasma takes a Wayland window's title-bar icon from the entry of its app id alone: with none, the
        installer's window writes one in no menu (NoDisplay), with the icon, and copies nothing into app/."""
        data = os.path.join(self.tmp, "data")
        os.environ["XDG_DATA_HOME"] = data
        os.environ["APPIMAGE"] = write(os.path.join(self.tmp, "Downloads", "RS.AppImage"), b"the app")
        with mock.patch.object(rs_install, "menu_updated") as told:
            entry = rs_install.window_entry(self.home)
        self.assertEqual(entry, os.path.join(data, "applications", "rs-rearmed.desktop"))
        text = read(entry)
        self.assertIn('\nExec="%s" --home "%s" installer\n' % (os.environ["APPIMAGE"], self.home), text)
        icon = os.path.join(data, "icons", "hicolor", "scalable", "apps", "rs-rearmed.svg")
        for line in ("Type=Application", "Icon=" + icon, "NoDisplay=true", "StartupWMClass=rs-rearmed",
                     "X-RS-Rearmed-Window-Icon=true"):
            self.assertIn("\n%s\n" % line, text)
        self.assertEqual(told.call_args[0][0], os.path.join(data, "applications"))
        self.assertEqual(read(icon), read(os.path.join(HERE, "rs-rearmed.svg")))
        self.assertFalse(os.path.exists(os.path.join(self.home, "app")))  # (the menu's setup keeps the copy)
        # the copy kept in app/, when there is one, is what it starts: its own entry is written over
        keep = write(os.path.join(self.home, "app", "RS_Re-ARMed.AppImage"), b"the app")
        self.assertIn('\nExec="%s" --home "%s" installer\n' % (keep, self.home), read(rs_install.window_entry(self.home)))
        # and as it is, it is left alone
        with mock.patch.object(rs_install, "menu_updated") as told:
            self.assertIsNone(rs_install.window_entry(self.home))
        told.assert_not_called()

    def test_its_own_entry_naming_the_icon_by_its_theme_name_is_written_over(self):
        """An earlier version's hidden entry, Icon=rs-rearmed: Plasma's taskbar may have looked the name up before
        the icon was there, and keeps the miss for the rest of the login."""
        data = os.path.join(self.tmp, "data")
        os.environ["XDG_DATA_HOME"] = data
        entry = write(os.path.join(data, "applications", "rs-rearmed.desktop"),
                      "[Desktop Entry]\nType=Application\nName=RS Re-ARMed\nExec=rs installer\nIcon=rs-rearmed\n"
                      "NoDisplay=true\nX-RS-Rearmed-Window-Icon=true\n")
        self.assertEqual(rs_install.window_entry(self.home), entry)
        self.assertIn("\nIcon=%s\n" % os.path.join(data, "icons", "hicolor", "scalable", "apps", "rs-rearmed.svg"),
                      read(entry))

    def test_an_entry_that_is_there_is_left_as_it_is(self):
        data = os.path.join(self.tmp, "data")
        os.environ["XDG_DATA_HOME"] = data
        entry = write(os.path.join(data, "applications", "rs-rearmed.desktop"), "[Desktop Entry]\nName=Mine\n")
        self.assertIsNone(rs_install.window_entry(self.home))
        self.assertEqual(read(entry), "[Desktop Entry]\nName=Mine\n")
        self.assertFalse(os.path.exists(os.path.join(data, "icons")))
        # a link, whatever it points to, too
        mine = write(os.path.join(self.tmp, "mine.desktop"), "[Desktop Entry]\nX-RS-Rearmed-Window-Icon=true\n")
        os.unlink(entry)
        os.symlink(mine, entry)
        self.assertIsNone(rs_install.window_entry(self.home))
        self.assertEqual(os.readlink(entry), mine)
        os.unlink(entry)
        # the setup's visible entry, which hasn't the mark, too
        rs_install.menu_entry(self.home)
        menu = read(entry)
        self.assertIsNone(rs_install.window_entry(self.home))
        self.assertEqual(read(entry), menu)
        os.unlink(entry)
        # the Mac game's setup writes its visible entry over the hidden one
        rs_install.window_entry(self.home)
        rs_install.menu_entry(self.home)
        self.assertNotIn("NoDisplay", read(entry))

    def test_an_icon_that_differs_is_replaced(self):
        data = os.path.join(self.tmp, "data")
        os.environ["XDG_DATA_HOME"] = data
        icon = write(os.path.join(data, "icons", "hicolor", "scalable", "apps", "rs-rearmed.svg"), "<svg/>")
        rs_install.window_entry(self.home)
        self.assertEqual(read(icon), read(os.path.join(HERE, "rs-rearmed.svg")))

    def test_a_hidden_entry_that_cannot_be_written_is_no_matter(self):
        os.environ["XDG_DATA_HOME"] = write(os.path.join(self.tmp, "data"), "a file, not a folder")
        self.assertIsNone(rs_install.window_entry(self.home))
        with mock.patch.object(rs_install.shutil, "copyfile", side_effect=PermissionError(13, "Permission denied")):
            os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data2")
            self.assertIsNone(rs_install.window_entry(self.home))

    def test_a_download_opened_opens_the_installer_and_becomes_the_menus(self):
        os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data")
        keep = os.path.join(self.home, "app", "RS_Re-ARMed.AppImage")
        write(keep, b"the old app")
        os.environ["APPIMAGE"] = write(os.path.join(self.tmp, "Downloads", "RS.AppImage"), b"the new app")
        args = argparse.Namespace(home=self.home, steam=None)
        with mock.patch.object(rs_install, "set_up", return_value=True), \
                mock.patch.object(rs_install, "have_window", return_value=True), \
                mock.patch.object(rs_install, "installer", return_value=0) as window, \
                mock.patch.object(rs_install, "run", return_value=0) as game:
            self.assertEqual(rs_install.start(args), 0)
            self.assertEqual((window.call_count, game.call_count), (1, 0))
            self.assertEqual(read(keep), "the new app")  # (the menu starts this version from now on)
            os.environ["APPIMAGE"] = keep  # the menu's copy: the game
            rs_install.start(args)
            self.assertEqual((window.call_count, game.call_count), (1, 1))
            os.environ["APPIMAGE"] = os.path.join(self.tmp, "Downloads", "RS.AppImage")
            with mock.patch.object(rs_install, "have_window", return_value=False):  # no desktop: the game
                rs_install.start(args)
            self.assertEqual((window.call_count, game.call_count), (1, 2))

    def test_play_starts_the_appimage_anew(self):
        """The window's Play starts the AppImage it was opened from, so the game has a mount of its own (the window's
        goes when it closes); from a checkout, this file."""
        self.assertEqual(rs_install.play_argv(self.home, self.steam),
                         [sys.executable, "-I", os.path.join(HERE, "rs_install.py"), "--home", self.home, "--steam",
                          self.steam, "run"])
        appimage = write(os.path.join(self.tmp, "Downloads", "RS.AppImage"), b"the app")
        os.environ["APPIMAGE"] = appimage
        self.assertEqual(rs_install.play_argv(self.home)[0], sys.executable)  # (not one that can be run)
        os.chmod(appimage, 0o755)
        self.assertEqual(rs_install.play_argv(self.home), [appimage, "--home", self.home, "run"])

    def test_a_download_opened_adds_nothing_to_the_menu(self):
        """An install with the window's box for the menu off left no entry and no copy: the download, opened again to
        play, brings neither. Each game's entry that is there is renewed, also where Learn & Play is set up alone on
        x86-64, whose menu went on starting the old copy."""
        import rs_lp
        os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data")
        os.environ["APPIMAGE"] = write(os.path.join(self.tmp, "Downloads", "RS.AppImage"), b"the new app")
        args = argparse.Namespace(home=self.home, steam=None)
        apps = os.path.join(self.tmp, "data", "applications")
        mac, lp = (os.path.join(apps, n + ".desktop") for n in ("rs-rearmed", "rs-rearmed-learn-play"))
        keep = rs_install.kept_app(self.home)
        for games in ((True, False), (False, True)):
            for start in (rs_install.start, rs_install.start_learn_play):
                with mock.patch.object(rs_install, "set_up", return_value=games[0]), \
                        mock.patch.object(rs_lp, "installed", return_value=games[1]), \
                        mock.patch.object(rs_install, "have_window", return_value=True), \
                        mock.patch.object(rs_install, "installer", return_value=0) as window:
                    self.assertEqual(start(args), 0)
                    self.assertEqual(window.call_count, 1)
                    self.assertFalse(os.path.exists(apps) or os.path.exists(keep))
                    if games[1]:
                        write(keep, b"the old app")
                        write(lp, "[Desktop Entry]\n")
                        write(mac, "[Desktop Entry]\n%s\n" % rs_install.WINDOW_ENTRY_MARK)  # (the window's own)
                        self.assertEqual(start(args), 0)
                        self.assertEqual(read(keep), "the new app")
                        self.assertIn("run --learn-play\n", read(lp))
                        self.assertIn(rs_install.WINDOW_ENTRY_MARK, read(mac))
                        shutil.rmtree(apps)
                        os.unlink(keep)

    def test_a_download_opened_puts_back_a_deleted_copy_that_an_entry_starts(self):
        """app/ deleted (to free room, say) leaves entries that start nothing: the download, opened, puts the copy
        back, once for both games' entries. An entry that starts something else is left as it is."""
        import rs_lp
        os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data")
        os.environ["APPIMAGE"] = write(os.path.join(self.tmp, "Downloads", "RS.AppImage"), b"the app")
        keep = rs_install.kept_app(self.home)
        entries = [os.path.join(self.tmp, "data", "applications", n + ".desktop")
                   for n in ("rs-rearmed", "rs-rearmed-learn-play")]
        for writer in (rs_install.menu_entry, rs_lp.menu_entry):
            writer(self.home)
        copied, copyfile = [], shutil.copyfile
        for there in (entries, entries[:1], entries[1:]):
            shutil.rmtree(os.path.dirname(keep))
            for path in set(entries) - set(there):
                os.unlink(path)
            with mock.patch.object(rs_install.shutil, "copyfile",
                                   side_effect=lambda a, b: copied.append(b) or copyfile(a, b)):
                rs_install.renew_menu(self.home)
            self.assertEqual(read(keep), "the app")
            self.assertTrue(os.access(keep, os.X_OK))
            self.assertEqual(copied, [keep + ".new"])
            self.assertEqual([p for p in entries if os.path.exists(p)], there)
            copied.clear()
            for writer in (rs_install.menu_entry, rs_lp.menu_entry):
                writer(self.home)
        shutil.rmtree(os.path.dirname(keep))
        for path in entries:
            write(path, "[Desktop Entry]\nExec=/opt/mine\n")
        rs_install.renew_menu(self.home)
        self.assertFalse(os.path.exists(keep))
        self.assertEqual({read(p) for p in entries}, {"[Desktop Entry]\nExec=/opt/mine\n"})

    def test_a_menu_entry_that_cannot_be_written_still_opens_the_window(self):
        os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data")
        os.environ["APPIMAGE"] = write(os.path.join(self.tmp, "Downloads", "RS.AppImage"), b"the app")
        write(rs_install.kept_app(self.home), b"the old app")
        write(os.path.join(self.tmp, "data", "applications", "rs-rearmed.desktop"), "[Desktop Entry]\n")
        args = argparse.Namespace(home=self.home, steam=None)
        with mock.patch.object(rs_install, "set_up", return_value=True), \
                mock.patch.object(rs_install, "have_window", return_value=True), \
                mock.patch.object(rs_install, "menu_entry", side_effect=PermissionError(13, "Permission denied")), \
                mock.patch.object(rs_install, "installer", return_value=0) as window, \
                mock.patch("sys.stderr", io.StringIO()) as err:
            self.assertEqual(rs_install.start(args), 0)
        self.assertEqual(window.call_count, 1)
        self.assertIn("menu entry could not be written", err.getvalue())

    def test_a_setup_without_the_window_adds_the_entry_too(self):
        """In a terminal, or in zenity's window without GTK, the setup that a start runs adds the menu's entry, as the
        installer's window does with its box on. It names a home that isn't the usual one, which the setup made
        RS_NATIVE_HOME."""
        def setup_(a):
            os.environ["RS_NATIVE_HOME"] = a.home
            return 0
        os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data")
        os.environ["APPIMAGE"] = write(os.path.join(self.tmp, "Downloads", "RS.AppImage"), b"the app")
        args = argparse.Namespace(home=self.home, steam=None)
        for terminal in (True, False):
            with mock.patch.object(rs_install, "set_up", return_value=False), \
                    mock.patch.object(rs_install, "on_terminal", return_value=terminal), \
                    mock.patch.object(rs_install, "have_window", return_value=False), \
                    mock.patch.object(rs_install.shutil, "which", return_value="/usr/bin/zenity"), \
                    mock.patch.object(rs_install, "setup", side_effect=setup_) as setup, \
                    mock.patch.object(rs_install, "setup_in_window", return_value=(0, "")) as zenity, \
                    mock.patch.object(rs_install, "run", return_value=0), \
                    mock.patch("sys.stdout", io.StringIO()) as out:
                self.assertEqual(rs_install.start(args), 0)
            self.assertIn("RS Re-ARMed is in the applications menu", out.getvalue())
            self.assertEqual((setup.call_count, zenity.call_count), (1, 0) if terminal else (0, 1))
            entry = os.path.join(self.tmp, "data", "applications", "rs-rearmed.desktop")
            self.assertIn('\nExec="%s" --home "%s"\n' % (os.path.join(self.home, "app", "RS_Re-ARMed.AppImage"),
                                                         self.home), read(entry))
            os.unlink(entry)

    def test_a_start_that_would_set_up_beside_another_setup_does_nothing(self):
        """The first start in a terminal is a setup: one at a time (one_setup), and the other's log stays."""
        args = argparse.Namespace(home=self.home, steam=None)
        log = write(os.path.join(self.home, "logs", "installer.log"), "the setup that runs\n")

        def held(a):
            with self.assertRaisesRegex(rs_install.Failure, "Another setup or refresh is running"):
                rs_install.no_setup(a.home)
        with mock.patch.object(rs_install, "on_terminal", return_value=True), \
                mock.patch.object(rs_install, "setup", side_effect=held) as setup, \
                mock.patch.object(rs_install, "add_entry"), mock.patch.object(rs_install, "run", return_value=0) as run:
            with rs_install.one_setup(self.home), \
                    self.assertRaisesRegex(rs_install.Failure, "Another setup or refresh is running"):
                rs_install.start(args)
            setup.assert_not_called(), run.assert_not_called()
            self.assertEqual((os.listdir(os.path.dirname(log)).count("previous-installer.log"), read(log)),
                             (0, "the setup that runs\n"))
            self.assertEqual(rs_install.start(args), 0)
            self.assertEqual((setup.call_count, run.call_count), (1, 1))

    def test_opened_from_the_desktop_with_nothing_to_show_the_setup_in_it_says_what_it_needs(self):
        """From the desktop without GTK for Python or zenity the first setup doesn't start, and says what it needs: not
        a download of 7 GB that nobody sees, with Steam's steps unseen. Without a display it runs as before, into its
        log."""
        args = argparse.Namespace(home=self.home, steam=None)
        for display in (":0", None):
            with mock.patch.dict(os.environ):
                os.environ.pop("WAYLAND_DISPLAY", None)
                os.environ.pop("DISPLAY", None)
                if display:
                    os.environ["DISPLAY"] = display
                with mock.patch.object(rs_install, "set_up", return_value=False), \
                        mock.patch.object(rs_install, "on_terminal", return_value=False), \
                        mock.patch.object(rs_install, "have_window", return_value=False), \
                        mock.patch.object(rs_install.shutil, "which", return_value=None), \
                        mock.patch.object(rs_install, "setup", return_value=0) as setup, \
                        mock.patch.object(rs_install, "menu_entry", return_value="in the menu"), \
                        mock.patch.object(rs_install, "run", return_value=0), \
                        mock.patch("sys.stdout", io.StringIO()):
                    if display:
                        with self.assertRaises(rs_install.Failure) as said:
                            rs_install.start(args)
                        self.assertIn("GTK 3 for Python", str(said.exception))
                        self.assertIn("zenity", str(said.exception))
                        self.assertEqual(setup.call_count, 0)
                    else:
                        self.assertEqual(rs_install.start(args), 0)
                        self.assertEqual(setup.call_count, 1)

    def test_a_message_with_no_dialog_program_is_a_notification(self):
        shown = []
        with mock.patch.dict(os.environ, {"DISPLAY": ":0"}), \
                mock.patch.object(rs_install, "on_terminal", return_value=False), \
                mock.patch.object(rs_install.shutil, "which",
                                  lambda name, *a, **k: "/usr/bin/notify-send" if name == "notify-send" else None), \
                mock.patch.object(rs_install.subprocess, "run", lambda argv, **k: shown.append(argv)), \
                mock.patch("sys.stderr", io.StringIO()):
            rs_install.tell("what went wrong")
        self.assertEqual(shown, [["notify-send", "--urgency", "critical", "RS Re-ARMed", "what went wrong"]])

    def test_a_message_with_a_time_limit_is_closed_at_it(self):
        box = write(os.path.join(self.tmp, "zenity"), "#!/bin/sh\necho $$ > \"$0.pid\"\nexec sleep 30\n")
        os.chmod(box, 0o755)
        began = time.monotonic()
        with mock.patch.dict(os.environ, {"DISPLAY": ":0", "PATH": self.tmp + os.pathsep + os.environ["PATH"]}), \
                mock.patch.object(rs_install, "on_terminal", return_value=False), \
                mock.patch("sys.stderr", io.StringIO()):
            rs_install.tell("said", error=False, seconds=1)
        self.assertLess(time.monotonic() - began, 20)
        with self.assertRaises(ProcessLookupError):  # (it doesn't stay behind)
            os.kill(int(read(box + ".pid")), 0)

    def test_a_message_that_names_learn_and_play_is_markup_zenity_can_read(self):
        """(zenity shows "An error has occurred." in place of a text with an & as it is)"""
        shown = []
        with mock.patch.dict(os.environ, {"DISPLAY": ":0"}), \
                mock.patch.object(rs_install, "on_terminal", return_value=False), \
                mock.patch.object(rs_install.shutil, "which", lambda name, *a, **k: "/usr/bin/" + name), \
                mock.patch.object(rs_install.subprocess, "run", lambda argv, **k: shown.append(argv)), \
                mock.patch("sys.stderr", io.StringIO()) as err:
            rs_install.tell("Learn & Play is <here>.")
        self.assertEqual((shown[0][0], shown[0][-1]), ("zenity", "Learn &amp; Play is &lt;here&gt;."))
        self.assertEqual(err.getvalue(), "rs-rearmed: Learn & Play is <here>.\n")

    def test_a_windows_setup_says_its_error_without_a_box_of_its_own(self):
        os.environ["RS_NATIVE_HOME"] = self.home
        with mock.patch.dict(os.environ, {"DISPLAY": ":0"}), \
                mock.patch.object(rs_install, "on_terminal", return_value=False), \
                mock.patch.object(rs_install, "setup", side_effect=rs_install.Failure("no room", 4)), \
                mock.patch.object(rs_install, "mac_game_here", return_value=True), \
                mock.patch.object(rs_install.shutil, "which", lambda name, *a, **k: "/usr/bin/" + name), \
                mock.patch.object(rs_install.subprocess, "run") as run, \
                mock.patch("sys.stderr", io.StringIO()) as err:
            self.assertEqual(rs_install.main(["--home", self.home, "setup", "--progress-lines"]), 4)
            self.assertEqual((run.call_count, err.getvalue()), (0, "rs-rearmed: no room\n"))
            self.assertEqual(rs_install.main(["--home", self.home, "setup"]), 4)
            self.assertEqual(run.call_count, 1)

    def test_the_last_words_of_a_setup_are_its_error(self):
        steam = ["Flathub's Steam: no folder", "the Steam snap: no folder"]
        self.assertEqual(rs_install.last_words(steam + ["rs-rearmed: not the Mac game's folder", "    a command"]),
                         "not the Mac game's folder\n    a command")
        self.assertEqual(rs_install.last_words(["a", "b", "ld: no space left", "rs-rearmed: It did not finish (see above)."]),
                         "b\nld: no space left\nIt did not finish (see above).")
        self.assertEqual(rs_install.last_words(["a", "b", "c", "d"]), "b\nc\nd")
        self.assertEqual(rs_install.last_words([]), "")

    def test_the_folder_chosen_before(self):
        source = os.path.join(self.home, "game", ".rearmed", "source.json")
        self.assertIsNone(rs_install.chosen_folder(self.home))
        for path, kept in (("mac-copy", True), ("steamapps/common/Rocksmith2014", False),
                           ("steamapps/content/app_221680/depot_221682", False)):
            path = os.path.join(self.tmp, path)
            write(source, json.dumps({"source": path}))
            self.assertIsNone(rs_install.chosen_folder(self.home))  # (gone: Steam's, as with none chosen)
            os.makedirs(path)
            self.assertEqual(rs_install.chosen_folder(self.home), path if kept else None)
        write(source, "{")
        self.assertIsNone(rs_install.chosen_folder(self.home))

    def sysfs(self, gpus, supplies):
        """A made-up /sys: GPUS PCI devices with a card each (and a connector), SUPPLIES (type, scope) power supplies."""
        root = os.path.join(self.tmp, "sys")
        for i in range(gpus):
            dev = os.path.join(root, "devices", "pci0000:00", "0000:0%d:00.0" % (i + 1))
            write(os.path.join(dev, "class"), "0x030000\n")
            os.makedirs(os.path.join(root, "class", "drm"), exist_ok=True)
            os.makedirs(os.path.join(root, "class", "drm", "card%d" % i))
            os.symlink(dev, os.path.join(root, "class", "drm", "card%d" % i, "device"))
            os.makedirs(os.path.join(root, "class", "drm", "card%d-HDMI-A-1" % i))
        for i, (kind, scope) in enumerate(supplies):
            write(os.path.join(root, "class", "power_supply", "s%d" % i, "type"), kind + "\n")
            if scope:
                write(os.path.join(root, "class", "power_supply", "s%d" % i, "scope"), scope + "\n")
        return root

    def test_a_laptop_with_two_cards_is_told_apart(self):
        self.assertTrue(rs_install.hybrid_laptop(self.sysfs(2, [("Mains", ""), ("Battery", "")])))

    def test_a_desktop_with_two_cards_is_not_a_laptop(self):
        # (a wireless mouse's battery is a device's, not the computer's)
        self.assertFalse(rs_install.hybrid_laptop(self.sysfs(2, [("Battery", "Device")])))

    def test_a_laptop_with_one_card_has_nothing_to_choose(self):
        self.assertFalse(rs_install.hybrid_laptop(self.sysfs(1, [("Battery", "")])))

    def test_the_entry_asks_for_the_dedicated_card_on_such_a_laptop(self):
        os.environ["XDG_DATA_HOME"] = os.path.join(self.tmp, "data")
        entry = os.path.join(self.tmp, "data", "applications", "rs-rearmed.desktop")
        with mock.patch.object(rs_install, "hybrid_laptop", return_value=True):
            rs_install.menu_entry(self.home)
        self.assertIn("\nPrefersNonDefaultGPU=true\nX-KDE-RunOnDiscreteGpu=true\n", read(entry))
        with mock.patch.object(rs_install, "hybrid_laptop", return_value=False):
            rs_install.menu_entry(self.home)
        self.assertNotIn("PrefersNonDefaultGPU", read(entry))

    def test_an_argument_of_an_exec_line(self):
        self.assertEqual(rs_install.desktop_quote("/a b/c"), '"/a b/c"')
        self.assertEqual(rs_install.desktop_quote('a"b$c`d\\e%f'), '"a\\"b\\$c\\`d\\\\e%%f"')


class NewerRelease(Base):
    """The newest release as the installer's window asks for it: a test's answer from a file (RS_UPDATE_URL), and
    GitHub's stood in for."""

    PAGE = "https://github.com/bbelgg/rs-rearmed/releases/tag/v99.0.0"

    def answer(self, body):
        path = write(os.path.join(self.tmp, "latest.json"), body if isinstance(body, bytes) else json.dumps(body))
        os.environ["RS_UPDATE_URL"] = "file://" + path

    def setUp(self):
        super().setUp()
        p = mock.patch.object(rs_install, "version", lambda build=True: "1.22.0")
        p.start()
        self.addCleanup(p.stop)

    def test_a_newer_release_is_told_with_its_page(self):
        self.answer({"tag_name": "v1.23.0", "html_url": "https://example.com/a-test", "body": "notes"})
        self.assertEqual(rs_install.latest_release(),
                         rs_install.Release("1.23.0", "https://example.com/a-test", "notes"))  # (its page)
        self.answer({"tag_name": "1.22.1", "html_url": self.PAGE})
        self.assertEqual(rs_install.latest_release(), rs_install.Release("1.22.1", self.PAGE))

    def test_a_build_between_releases(self):
        """A trial build (git's v1.22.0-268-g… beside VERSION's 1.22.0) isn't offered the release it came after."""
        with mock.patch.object(rs_install, "version", lambda build=True: "1.22.0-268-g0123abc" if build else "1.22.0"):
            self.answer({"tag_name": "v1.22.0", "html_url": self.PAGE})
            self.assertIsNone(rs_install.latest_release())
            self.answer({"tag_name": "v1.23.0", "html_url": self.PAGE, "body": None})
            self.assertEqual(rs_install.latest_release(), rs_install.Release("1.23.0", self.PAGE))

    def test_this_release_or_an_older_one_is_not(self):
        for tag in ("v1.22.0", "v1.21.9", "1.22", "v0.99.0"):
            self.answer({"tag_name": tag, "html_url": self.PAGE})
            self.assertIsNone(rs_install.latest_release(), tag)

    def test_an_answer_that_makes_no_sense_is_none(self):
        for body in (b"not json", b"\xff\xfe", b"[]", b"null", {"tag_name": "v9.0.0"}, {"html_url": self.PAGE},
                     {"tag_name": 9, "html_url": self.PAGE}, {"tag_name": "v9.0.0", "html_url": None}):
            self.answer(body)
            self.assertIsNone(rs_install.latest_release(), body)
        os.environ["RS_UPDATE_URL"] = "file://" + os.path.join(self.tmp, "none.json")
        self.assertIsNone(rs_install.latest_release())
        os.environ["RS_UPDATE_URL"] = "nothing://at/all"
        self.assertIsNone(rs_install.latest_release())

    def test_an_answer_too_large_is_not_read(self):
        self.answer({"tag_name": "v9.0.0", "html_url": self.PAGE, "body": "x" * 1000})
        self.assertIsNone(rs_install.latest_release(limit=500))
        self.assertEqual(rs_install.latest_release(limit=5000), rs_install.Release("9.0.0", self.PAGE, "x" * 1000))

    def github(self, body, status=200):
        """GitHub's answer stood in for: what it was asked is kept in self.asked."""
        self.asked = []

        class Answer(io.BytesIO):
            def __init__(self, data):
                super().__init__(data)
                self.status = status

        def urlopen(request, timeout):
            self.asked.append((request.full_url, request.get_header("Accept"), timeout))
            return Answer(json.dumps(body).encode())
        return mock.patch("urllib.request.urlopen", urlopen)

    def test_githubs_answer_and_a_page_not_the_projects(self):
        with self.github({"tag_name": "v1.23.0", "html_url": self.PAGE}):
            self.assertEqual(rs_install.latest_release(), rs_install.Release("1.23.0", self.PAGE))
        self.assertEqual(self.asked, [(rs_install.RELEASES_URL, "application/vnd.github+json", 10)])
        for page in ("https://example.com/rs-rearmed/releases/tag/v1.23.0", "https://github.com/bbelgg/rs-rearmed-x/",
                     "https://github.com/bbelgg/rs-rearmed/releases"):
            with self.github({"tag_name": "v1.23.0", "html_url": page}):
                self.assertEqual(rs_install.latest_release(),
                                 rs_install.Release("1.23.0", rs_install.PROJECT_URL + "/releases"))
        with self.github({"tag_name": "v1.23.0", "html_url": self.PAGE}, status=203):
            self.assertIsNone(rs_install.latest_release())

    def test_the_appimage_and_its_signature(self):
        """This machine's of the release, only with its signature, and only from the project's own releases."""
        base = "https://github.com/bbelgg/rs-rearmed/releases/download/v1.23.0/"
        name = "RS_Re-ARMed-1.23.0-%s.AppImage" % rs_install.MACHINE

        def found(*files):
            with self.github({"tag_name": "v1.23.0", "html_url": self.PAGE, "assets": [
                    {"name": n, "browser_download_url": u} for n, u in files]}):
                release = rs_install.latest_release()
            self.assertEqual(release[:2], ("1.23.0", self.PAGE))
            return release[3:]
        app, sig = (name, base + name), (name + ".sig", base + name + ".sig")
        self.assertEqual(found(app, sig), (app[1], sig[1]))
        self.assertEqual(found(app), ("", ""))
        self.assertEqual(found(sig), ("", ""))
        self.assertEqual(found(app, (sig[0], "https://example.com/" + sig[0])), ("", ""))
        self.assertEqual(found(app, (sig[0], None)), ("", ""))
        self.assertEqual(found(("RS_Re-ARMed-1.23.0-riscv64.AppImage", base), sig), ("", ""))
        for assets in (None, "x", [None, "x", {}]):
            with self.github({"tag_name": "v1.23.0", "html_url": self.PAGE, "assets": assets}):
                self.assertEqual(rs_install.latest_release()[3:], ("", ""))

    def test_versions_compared_number_by_number(self):
        newer = rs_install.version_is_newer
        self.assertTrue(newer("1.10.0", "1.9.0"))
        self.assertTrue(newer("1.22.1", "1.22"))
        self.assertTrue(newer("2", "1.99.99"))
        self.assertTrue(newer("1.23.0", "unknown"))
        self.assertFalse(newer("1.22", "1.22.0"))
        self.assertFalse(newer("1.9.0", "1.10.0"))
        self.assertFalse(newer("1.22.0-rc1", "1.22.0"))
        self.assertFalse(newer("unknown", "1.22.0"))


class Window(Base):
    """The setup's progress in zenity's window, with a stand-in for zenity that keeps what it is told."""

    def zenity(self, body):
        bin_dir = os.path.join(self.tmp, "bin")
        exe = write(os.path.join(bin_dir, "zenity"), "#!/bin/sh\n" + body)
        os.chmod(exe, 0o755)
        os.environ["PATH"] = bin_dir + os.pathsep + os.environ["PATH"]
        return os.path.join(self.tmp, "told")

    def child(self, lines, code=0, then=""):
        script = write(os.path.join(self.tmp, "setup.sh"),
                       "#!/bin/sh\n" + "".join("printf '%s\\n'\n" % line for line in lines) + then + "exit %d\n" % code)
        return ["/bin/sh", script]

    def test_the_bar_the_step_and_what_to_do(self):
        told = self.zenity('cat > "%s"\n' % os.path.join(self.tmp, "told"))
        with mock.patch("sys.stderr", io.StringIO()) as err:
            code, said = rs_install.setup_in_window([], self.child([
                "progress 0.2500 Downloading the Mac game… 1 of 4 GB",
                "guide\\tsign-in\\tSign in to Steam\\tSteam is open but nobody is signed in. Use <your> account & password.",
                "The Mac game: /somewhere",
                "guide\\t-",
                "progress 1.0000 Copying the game files…"]))
        self.assertEqual((code, said), (0, "The Mac game: /somewhere"))
        self.assertIn("The Mac game: /somewhere", err.getvalue())
        self.assertEqual(read(told).splitlines(), [
            "25", "# Downloading the Mac game… 1 of 4 GB",
            "# Downloading the Mac game… 1 of 4 GB\\n\\nSign in to Steam. Steam is open but nobody is signed in. "
            "Use &lt;your&gt; account &amp; password.",
            "# Downloading the Mac game… 1 of 4 GB",
            "99", "# Copying the game files…", "100"])

    def test_a_setup_that_fails_says_why(self):
        self.zenity("cat > /dev/null\n")
        with mock.patch("sys.stderr", io.StringIO()):
            code, said = rs_install.setup_in_window([], self.child(["progress 0.1000 Looking", "error: no room"], 3))
        self.assertEqual((code, said), (3, "error: no room"))

    def test_what_it_says_is_in_the_log(self):
        self.zenity("cat > /dev/null\n")
        write(os.path.join(self.home, "logs", "installer.log"), "the one before\n")
        with mock.patch("sys.stderr", io.StringIO()):
            rs_install.setup_in_window([], self.child([
                "progress 0.1000 Looking",
                "guide\\tsign-in\\tSign in to Steam\\tSteam is open but nobody is signed in.",
                "error: no room"], 3), home=self.home)
        log = read(os.path.join(self.home, "logs", "installer.log")).splitlines()
        self.assertTrue(log[0].startswith("RS Re-ARMed Installer v"), log)
        self.assertEqual(log[3:], ["== Sign in to Steam", "Steam is open but nobody is signed in.", "error: no room"])
        self.assertEqual(read(os.path.join(self.home, "logs", "previous-installer.log")), "the one before\n")

    def test_a_setup_elsewhere_keeps_its_log(self):
        log = write(os.path.join(self.home, "logs", "installer.log"), "the setup that runs\n")
        with rs_install.one_setup(self.home), mock.patch.object(rs_install.subprocess, "Popen") as popen, \
                self.assertRaisesRegex(rs_install.Failure, "Another setup or refresh is running"):
            rs_install.setup_in_window([], home=self.home)
        popen.assert_not_called()
        self.assertEqual(read(log), "the setup that runs\n")
        self.assertFalse(os.path.exists(os.path.join(self.home, "logs", "previous-installer.log")))

    def test_cancel_stops_the_setup(self):
        self.zenity("exit 1\n")  # the window closed at once
        with mock.patch("sys.stderr", io.StringIO()):
            code, _ = rs_install.setup_in_window([], self.child(
                ["progress 0.1000 Downloading"], 0, "sleep 0.5\nprintf 'progress 0.2000 Downloading\\n'\nsleep 30\n"))
        self.assertEqual(code, 130)



def openssl_3():
    """OpenSSL's own program from 3.0 (macOS's openssl is LibreSSL, which signs no Ed25519 this way)."""
    try:
        said = subprocess.run(["openssl", "version"], capture_output=True, text=True).stdout.split()
    except OSError:
        return False
    return len(said) > 1 and said[0] == "OpenSSL" and int(said[1].split(".")[0]) >= 3


@unittest.skipUnless(openssl_3(), "no OpenSSL 3")
class UpdateNow(Base):
    """The AppImage replaced with a newer release's (install_update): made-up AppImages, signed with a key made here."""

    def setUp(self):
        super().setUp()
        self.key, self.public = self.make_key("key.pem")
        p = mock.patch.object(rs_install, "UPDATE_KEY", self.public)
        p.start()
        self.addCleanup(p.stop)
        self.app = self.appimage(os.path.join(self.tmp, "Downloads", "RS.AppImage"), "1.22.0")
        os.environ["APPIMAGE"] = self.app
        self.ran = os.path.join(self.tmp, "ran")

    def make_key(self, name):
        path = os.path.join(self.tmp, name)
        subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-out", path], check=True, capture_output=True)
        der = subprocess.run(["openssl", "pkey", "-in", path, "-pubout", "-outform", "DER"], check=True,
                             capture_output=True).stdout
        return path, base64.b64encode(der[-32:]).decode()

    def appimage(self, path, version):
        """What answers --appimage-extract as an AppImage does, and leaves a mark that it ran."""
        write(path, "#!/bin/sh\necho >> '%s'\nmkdir -p squashfs-root/usr/share/rs-rearmed\n"
                    "echo %s > squashfs-root/usr/share/rs-rearmed/VERSION\n" % (os.path.join(self.tmp, "ran"), version))
        os.chmod(path, 0o755)
        return path

    def release(self, version="1.23.0", inside=None, key=None, signature=None):
        new = self.appimage(os.path.join(self.tmp, "site", "new.AppImage"), inside or version)
        made = os.path.join(self.tmp, "made")
        subprocess.run(["openssl", "pkeyutl", "-sign", "-rawin", "-inkey", key or self.key, "-in", new, "-out", made],
                       check=True, capture_output=True)
        with open(made, "rb") as f:
            sig = base64.b64encode(f.read()) + b"\n"
        write(new + ".sig", sig if signature is None else signature)
        return rs_install.Release(version, "https://example.com/", "", "file://" + new, "file://" + new + ".sig")

    def refused(self, release, words, ran=False):
        """It says WORDS, and this AppImage is as it was, with nothing beside it; RAN: the new one was run or not."""
        before = read(self.app)
        with self.assertRaises(rs_install.Failure) as e:
            rs_install.install_update(release)
        self.assertIn(words, str(e.exception))
        self.assertEqual(read(self.app), before)
        self.assertEqual(os.listdir(os.path.dirname(self.app)), ["RS.AppImage"])
        self.assertEqual(os.path.exists(self.ran), ran)

    def test_replaced(self):
        write(self.app + ".update", "one that was cut off")
        self.assertEqual(rs_install.install_update(self.release()), os.path.realpath(self.app))
        self.assertIn("echo 1.23.0 ", read(self.app))
        self.assertTrue(os.access(self.app, os.X_OK))
        self.assertEqual(os.listdir(os.path.dirname(self.app)), ["RS.AppImage"])

    def test_a_link_to_the_appimage_stays_one(self):
        link = os.path.join(self.tmp, "link")
        os.symlink(self.app, link)
        os.environ["APPIMAGE"] = link
        rs_install.install_update(self.release())
        self.assertTrue(os.path.islink(link))
        self.assertIn("echo 1.23.0 ", read(self.app))

    def test_not_signed_with_the_key_is_never_run(self):
        other = self.make_key("other.pem")[0]
        for release in (dict(key=other), dict(signature=b""), dict(signature=b"\xff not base64"),
                        dict(signature=base64.b64encode(b"x" * 63)), dict(signature=base64.b64encode(b"x" * 64))):
            self.refused(self.release(**release), "doesn't carry RS Re-ARMed's signature")
        changed = self.release()
        with open(changed.appimage[len("file://"):], "a", encoding="utf-8") as f:
            f.write("# one more line\n")
        self.refused(changed, "doesn't carry RS Re-ARMed's signature")

    def test_another_version_than_the_release_says(self):
        # (an old release's AppImage carries a good signature too)
        self.refused(self.release(inside="1.21.0"), "is not version 1.23.0", ran=True)

    def test_a_download_that_fails(self):
        release = self.release()
        os.remove(release.signature[len("file://"):])
        self.refused(release, "The download failed")
        self.refused(rs_install.Release("1.23.0", "https://example.com/"), "no signed AppImage")
        with self.assertRaises(rs_install.Failure):
            rs_install.fetch(release.appimage, 10)

    def test_what_cannot_be_replaced(self):
        self.assertEqual(rs_install.update_blocked(), "")
        with mock.patch.object(rs_install.os, "access", return_value=False):
            self.refused(self.release(), "can't be written to")
        with mock.patch.object(rs_install.shutil, "which", return_value=None):
            self.assertIn("openssl", rs_install.update_blocked())
        del os.environ["APPIMAGE"]
        self.assertIn("doesn't run from an AppImage", rs_install.update_blocked())

    def test_the_new_one_opened(self):
        """A download as the download it is, which renews the menu's copy; the menu's copy as the installer."""
        with mock.patch.object(rs_install, "spawn", return_value=True) as spawn:
            rs_install.open_updated(self.app, self.home, "/steam")
            self.assertEqual(spawn.call_args[0][0], [self.app, "--home", self.home, "--steam", "/steam"])
            self.assertEqual(spawn.call_args[0][1]["RS_UPDATED_FROM"], rs_install.version(False))
            keep = rs_install.kept_app(self.home)
            write(keep, "the menu's")
            os.environ["APPIMAGE"] = keep
            rs_install.open_updated(keep, self.home)
            self.assertEqual(spawn.call_args[0][0], [keep, "--home", self.home, "installer"])


class UpdateKey(unittest.TestCase):
    def test_the_mac_installers_key(self):
        swift = os.path.join(rs_install.HERE, "..", "..", "tools", "installer", "RSReARMedInstaller.swift")
        self.assertIn('\nlet updatePublicKey = "%s"\n' % rs_install.UPDATE_KEY, read(swift))


if __name__ == "__main__":
    unittest.main()
