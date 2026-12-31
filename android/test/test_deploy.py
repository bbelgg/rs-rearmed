#!/usr/bin/env python3
"""android/deploy.py against the app's half of it (app/rs_android_deploy.c), both on this PC, with no device and no game:
the copy, one stopped in the middle, the hashes, the saves there and back, what is refused, strangers at either end, and
adb's port gone however a run ends. check.sh runs it.

    test_deploy.py            env: CC (cc), SDL_INCLUDE (the folder with SDL3/SDL.h)
"""
import argparse
import contextlib
import hashlib
import io
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import unittest
import unittest.mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import deploy  # noqa: E402


X = hashlib.sha256(b"x").hexdigest().encode()


class Local(deploy.Device):
    """The program in the device's place, by its socket: no adb."""

    def __init__(self, name, word="w"):
        self.name, self.word, self.sock, self.port, self.last, self.told = name, word, None, None, 0, lambda n: None

    def open(self):
        if self.sock:
            return
        for _ in range(100):
            s = socket.socket(socket.AF_UNIX)
            try:
                s.connect("\0%s.deploy" % self.name)
                break
            except ConnectionRefusedError:
                s.close()
                deploy.time.sleep(0.02)
        if not self.hello(s, self.word):
            raise ConnectionError("turned away")

    def run(self, *args, check=True, input=None):
        return ""


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    return path


def read(path):
    with open(path, "rb") as f:
        return f.read()


class Deploy(unittest.TestCase):
    uid = os.getuid()
    wait = 30

    @classmethod
    def setUpClass(cls):
        cls.bin = tempfile.mkdtemp(prefix="rs-deploy-test-")
        cls.exe = os.path.join(cls.bin, "deploy_host")
        subprocess.run([os.environ.get("CC", "cc"), "-O1", "-Wall", "-Werror", "-D_GNU_SOURCE", "-DSHELL_UID=%d" % cls.uid, "-DWAIT_S=%d" % cls.wait,
                        "-I" + os.environ.get("SDL_INCLUDE", "/usr/include"), "-I" + os.path.join(os.path.dirname(HERE), "app"),
                        os.path.join(HERE, "deploy_host.c"), "-o", cls.exe], check=True)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.bin)

    def setUp(self):
        self.top = tempfile.mkdtemp(prefix="rs-deploy-test-")
        self.addCleanup(shutil.rmtree, self.top)
        self.there, self.pc = os.path.join(self.top, "device"), os.path.join(self.top, "pc")
        os.makedirs(self.there)
        self.name = "test%d.%s" % (os.getpid(), self.id().rsplit(".", 1)[-1])
        self.p = subprocess.Popen([self.exe, self.there, self.name, "w"], stderr=subprocess.DEVNULL)
        self.addCleanup(self.p.wait)
        self.addCleanup(self.p.kill)
        self.dev = Local(self.name)
        self.addCleanup(self.dev.drop)

    def home(self):
        """A home and a build folder of deploy.py's, small; its argparse namespace."""
        for name, data in (("game/.rearmed/manifest.json", b"{}"), ("game/songs.psarc", os.urandom(300000)), ("game/static.psarc.original", b"logo"),
                           ("game/dlc/mine.psarc", b"song"), ("settings.env", b"RS_FPS=60\n"), ("debug.env", b"RS_STEAM_LOG=1\n"),
                           ("steam/1/221680/remote/LocalProfiles.json", b"[]"), ("userdata/game/Rocksmith.ini", b"[Audio]\n"),
                           ("built/out/files/lib/libgame.so", os.urandom(50000)), ("built/out/files/lib/libgame.so.id", b"x\ny\n"),
                           ("built/out/files/image/lp_game.exe", b"MZ")):
            write(os.path.join(self.pc, name), data)
        return argparse.Namespace(home=self.pc, build=os.path.join(self.pc, "built"), edition="lp")

    def quiet(self, f, *a):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            f(*a)
        return out.getvalue()

    def at(self, *rel):
        return os.path.join(self.there, *rel)

    def test_all_of_it_and_nothing_the_second_time(self):
        a = self.home()
        self.quiet(deploy.step_files, self.dev, a)
        for rel, src in (("game/songs.psarc", "game/songs.psarc"), ("lib/libgame.so", "built/out/files/lib/libgame.so"),
                         ("image/lp_game.exe", "built/out/files/image/lp_game.exe"), ("settings.env", "settings.env"),
                         ("steam/1/221680/remote/LocalProfiles.json",) * 2, ("userdata/game/Rocksmith.ini",) * 2):
            self.assertEqual(read(self.at(rel)), read(os.path.join(self.pc, src)), rel)
        self.assertEqual(os.readlink(self.at("game", "static.psarc")), "static.psarc.original")
        self.assertFalse(os.path.exists(self.at("game", "dlc")))
        self.assertFalse(os.path.exists(self.at("debug.env")))
        self.assertFalse(os.path.exists(self.at("steam.incoming")))
        out = self.quiet(deploy.step_files, self.dev, a)
        self.assertIn("  0 files", out)
        self.assertIn("all the same", self.quiet(deploy.step_check, self.dev, a))

    def test_the_mac_games_ini_is_the_devices(self):
        a = self.home()
        a.edition = "mac"
        for name in ("Rocksmith.ini", "Tmp/x", "Profile_AutoBackups/1/save", "Rocksmith2014.app/Contents/x", ".rearmed/Rocksmith.ini"):
            write(os.path.join(self.pc, "game", name), b"the PC's")
        ini = write(self.at("game", "Rocksmith.ini"), b"the device's")  # (as its launch and the game write it)
        self.quiet(deploy.step_files, self.dev, a)
        self.assertIn("all the same", self.quiet(deploy.step_check, self.dev, a))
        self.assertEqual(read(ini), b"the device's")
        self.assertEqual(sorted(os.listdir(self.at("game"))), [".rearmed", "Rocksmith.ini", "songs.psarc", "static.psarc", "static.psarc.original"])
        self.assertEqual(read(self.at("game", ".rearmed", "Rocksmith.ini")), b"the PC's")  # (the one it begins with)
        self.assertFalse(os.path.exists(self.at("userdata")))

    def test_a_damaged_library_is_copied_again(self):
        a = self.home()
        self.quiet(deploy.step_files, self.dev, a)
        lib = self.at("lib", "libgame.so")
        t = os.stat(lib).st_mtime
        write(lib, bytes(50000))
        os.utime(lib, (t, t))
        self.quiet(deploy.step_files, self.dev, a)
        self.assertEqual(read(lib), read(os.path.join(a.build, "out", "files", "lib", "libgame.so")))

    def test_saves_there_are_never_changed(self):
        a = self.home()
        write(self.at("steam", "1", "221680", "remote", "LocalProfiles.json"), b"[1]")
        os.makedirs(self.at("userdata", "game"))  # (the game's own start makes empty folders: no saves)
        self.assertIn("steam: the device has its own", self.quiet(deploy.step_files, self.dev, a))
        self.assertEqual(read(self.at("steam", "1", "221680", "remote", "LocalProfiles.json")), b"[1]")
        self.assertEqual(read(self.at("userdata", "game", "Rocksmith.ini")), b"[Audio]\n")
        src = write(os.path.join(self.pc, "x"), b"other")
        os.makedirs(self.at("steam.before-1"))
        for line in ("DELETE steam/1/221680/remote/LocalProfiles.json", "DELETE steam.before-1/x", "KEEP steam", "KEEP game/x", "KEEP game",
                     "SWAP game", "SWAP steam", "LINK x steam/x", "LINK steam foo", "LINK steam game/static.psarc", "LINK static.psarc.original steam/x"):
            self.assertIsNone(self.dev.ask(line, None), line)
        # nor through a link, wherever one came from
        os.symlink("steam", self.at("foo"))
        for path in ("foo/1/221680/remote/LocalProfiles.json", "foo/new"):
            self.dev.sock.sendall(b"PUT 0 1 0 %s\nx%s\n" % (path.encode(), X))
            self.assertIsNone(self.dev.answer("PUT", None), path)
            self.assertIsNone(self.dev.ask("DELETE " + path, None), path)
        with self.assertRaises(SystemExit):
            self.dev.put(src, "steam/1/221680/remote/LocalProfiles.json")
        self.assertEqual(read(self.at("steam", "1", "221680", "remote", "LocalProfiles.json")), b"[1]")

    def test_half_copied_saves_are_not_the_devices(self):
        a = self.home()
        write(self.at("steam.incoming", "1", "old"), b"of a stopped copy")
        self.quiet(deploy.step_files, self.dev, a)
        self.assertEqual(os.listdir(self.at("steam", "1")), ["221680"])

    def test_a_stored_login_never_goes(self):
        a = self.home()
        crd = write(os.path.join(self.pc, "steam", "1", "221680", "remote", "CRD"), b"x")
        with self.assertRaisesRegex(SystemExit, "refused"):
            self.quiet(deploy.step_files, self.dev, a)
        self.assertFalse(os.path.exists(self.at("steam")))
        with self.assertRaisesRegex(SystemExit, "refused"):
            self.dev.put(crd, "steam.incoming/crd")
        self.dev.sock.sendall(b"PUT 0 1 0 steam.incoming/crd\nx%s\n" % X)
        self.assertIsNone(self.dev.answer("PUT", None))
        self.assertFalse(os.path.exists(self.at("steam.incoming", "crd")))

    def test_a_stopped_copy_goes_on(self):
        self.dev.open()
        src = write(os.path.join(self.pc, "big"), os.urandom(9 << 20))
        st = os.stat(src)
        self.dev.sock.sendall(b"PUT 0 %d %d game/big\n" % (st.st_size, int(st.st_mtime)) + read(src)[:5 << 20])
        self.dev.drop()  # the cable is pulled
        self.dev.open()
        self.assertFalse(os.path.exists(self.at("game", "big")))
        self.assertEqual(self.dev.ask("HAVE %d %d game/big" % (st.st_size, int(st.st_mtime))), str(5 << 20))
        self.assertEqual(self.dev.ask("HAVE %d %d game/big" % (st.st_size, int(st.st_mtime) + 5)), "0")  # another file's
        self.assertEqual(self.dev.put(src, "game/big"), 4 << 20)
        self.assertEqual(read(self.at("game", "big")), read(src))

    def test_a_damaged_part_is_sent_again(self):
        self.dev.open()
        src = write(os.path.join(self.pc, "big"), os.urandom(5 << 20))
        st = os.stat(src)
        write(self.at("game", "big.%d-%d.part" % (st.st_size, int(st.st_mtime))), bytes(4 << 20))
        self.assertIn("once more", self.quiet(self.dev.put, src, "game/big"))
        self.assertEqual(read(self.at("game", "big")), read(src))

    def test_a_file_gets_its_name_once_it_is_whats_sent(self):
        """The cable pulled before the PC has compared: the next copy, which goes by size and time, sees no file."""
        self.dev.open()
        src = write(os.path.join(self.pc, "big"), os.urandom(5 << 20))
        st, bad = os.stat(src), bytes(5 << 20)
        put = b"PUT 0 %d %d game/big\n" % (st.st_size, int(st.st_mtime))
        self.dev.sock.sendall(put + bad)
        self.dev.drop()
        self.dev.open()
        self.assertFalse(os.path.exists(self.at("game", "big")))
        self.dev.sock.sendall(put + bad + hashlib.sha256(read(src)).hexdigest().encode() + b"\n")
        self.assertEqual(self.dev.answer("PUT"), hashlib.sha256(bad).hexdigest())
        self.assertEqual(os.listdir(self.at("game")), [])
        self.quiet(self.dev.put, src, "game/big")
        self.assertEqual(read(self.at("game", "big")), read(src))
        self.assertLess(abs(os.stat(self.at("game", "big")).st_mtime - st.st_mtime), 1)

    def test_what_is_gone_of_the_menus_here_goes_there(self):
        """Players 3 and 4 switched off on the PC: the scene for them would keep the app at four."""
        a = self.home()
        for f in ("game_split.psarc", "patcharchives.psarc"):
            write(os.path.join(self.pc, "game", "Update", f), b"x")
        self.quiet(deploy.step_files, self.dev, a)
        write(self.at("game", "dlc", "song_p.psarc"), b"the phone's")
        os.remove(os.path.join(self.pc, "game", "Update", "game_split.psarc"))
        self.assertIn("game/Update/game_split.psarc: gone", self.quiet(deploy.step_files, self.dev, a))
        self.assertEqual(os.listdir(self.at("game", "Update")), ["patcharchives.psarc"])
        self.assertEqual(os.listdir(self.at("game", "dlc")), ["song_p.psarc"])

    def test_a_part_of_a_file_that_has_changed_is_deleted(self):
        a = self.home()
        old = write(self.at("game", "songs.psarc.5-5.part"), b"x")
        self.quiet(deploy.step_files, self.dev, a)
        self.assertFalse(os.path.exists(old))

    def test_check_finds_a_changed_file(self):
        a = self.home()
        self.quiet(deploy.step_files, self.dev, a)
        t = os.stat(self.at("game", "songs.psarc")).st_mtime
        with open(self.at("game", "songs.psarc"), "r+b") as f:
            f.write(b"bad")
        os.utime(self.at("game", "songs.psarc"), (t, t))
        with self.assertRaisesRegex(SystemExit, "1 of "):
            self.quiet(deploy.step_check, self.dev, a)
        self.quiet(deploy.step_files, self.dev, a)
        self.assertEqual(read(self.at("game", "songs.psarc")), read(os.path.join(self.pc, "game", "songs.psarc")))

    def test_nothing_outside_the_home(self):
        self.dev.open()
        src = write(os.path.join(self.top, "secret"), b"x")
        for path in ("../secret", "/etc/passwd", "game/../../secret", "game/..", "./x", "a//b", ""):
            self.assertIsNone(self.dev.ask("GET " + path, None), path)
            self.assertIsNone(self.dev.ask("DELETE " + path, None), path)
            self.dev.sock.sendall(b"PUT 0 1 0 %s\nx%s\n" % (path.encode(), X))
            self.assertIsNone(self.dev.answer("PUT", None), path)
        os.symlink(self.top, self.at("up"))
        for line in ("LINK .. game/up", "LINK ../secret game/static.psarc", "GET up/secret", "HASH up/secret", "DELETE up/secret"):
            self.assertIsNone(self.dev.ask(line, None), line)
        self.assertEqual(read(src), b"x")

    def test_pull(self):
        a = self.home()
        write(self.at("steam", "1", "save"), b"mine")
        self.quiet(deploy.step_pull, self.dev, a)
        got = [d for d in os.listdir(self.pc) if d.startswith("steam.android-")]
        self.assertEqual(read(os.path.join(self.pc, got[0], "1", "save")), b"mine")
        self.assertEqual(read(os.path.join(self.pc, "steam", "1", "221680", "remote", "LocalProfiles.json")), b"[]")

    def test_pulled_saves_go_back(self):
        a = self.home()
        save = ("steam", "1", "221680", "remote", "LocalProfiles.json")
        os.makedirs(os.path.join(self.pc, "steam.android-2020-01-01-000000"))
        write(self.at(*save), b"new")
        self.quiet(deploy.step_pull, self.dev, a)
        shutil.rmtree(self.at("steam"))  # (the app uninstalled, and installed again)
        self.assertIn("what it had on", self.quiet(deploy.step_files, self.dev, a))
        self.assertEqual(read(self.at(*save)), b"new")
        self.assertEqual(read(self.at("userdata", "game", "Rocksmith.ini")), b"[Audio]\n")  # (none were pulled: this PC's)
        # and over saves made since, which stay
        write(self.at(*save), b"since")
        self.assertIn("the device has its own", self.quiet(deploy.step_files, self.dev, a))
        self.assertEqual(read(self.at(*save)), b"since")
        self.assertIn("are kept there, as steam.before-", self.quiet(deploy.step_restore, self.dev, a))
        self.assertEqual(read(self.at(*save)), b"new")
        kept = [d for d in os.listdir(self.there) if d.startswith("steam.before-")]
        self.assertEqual([read(self.at(d, *save[1:])) for d in kept], [b"since"])

    def test_players_3_and_4_go_along(self):
        a = self.home()
        write(os.path.join(self.pc, "players.txt"), b"the PC's")
        self.quiet(deploy.step_files, self.dev, a)  # (with the PC's saves, as the device has none)
        self.assertEqual(read(self.at("players.txt")), b"the PC's")
        src = write(os.path.join(self.pc, "x"), b"other")
        for path in ("players.txt", "players.txt.before-1"):
            with self.assertRaises(SystemExit):
                self.dev.put(src, path)
            self.assertIsNone(self.dev.ask("DELETE " + path, None))
        write(self.at("players.txt"), b"played since")
        self.quiet(deploy.step_pull, self.dev, a)
        kept = [d for d in os.listdir(self.pc) if d.startswith("players.txt.android-")]
        self.assertEqual([read(os.path.join(self.pc, d)) for d in kept], [b"played since"])
        write(self.at("players.txt"), b"later")
        self.assertIn("kept there, as players.txt.before-", self.quiet(deploy.step_restore, self.dev, a))
        self.assertEqual(read(self.at("players.txt")), b"played since")
        os.remove(self.at("players.txt"))
        self.quiet(deploy.step_files, self.dev, a)  # (not beside profiles that aren't its)
        self.assertFalse(os.path.exists(self.at("players.txt")))
        shutil.rmtree(self.at("steam"))
        self.quiet(deploy.step_files, self.dev, a)
        self.assertEqual(read(self.at("players.txt")), b"played since")

    def test_a_pull_that_went_wrong_is_no_pull(self):
        a = self.home()
        write(self.at("steam", "1", "save"), b"mine")

        def get(path, dest):
            deploy.Device.get(self.dev, path, dest)
            write(dest, b"mins")
        with unittest.mock.patch.object(self.dev, "get", get), self.assertRaisesRegex(SystemExit, "not all here"):
            self.quiet(deploy.step_pull, self.dev, a)
        self.assertEqual(deploy.pulled(a), (None, {}))
        with self.assertRaisesRegex(SystemExit, "no saves"):
            deploy.step_restore(self.dev, a)

    def test_the_devices_settings_stay(self):
        a = self.home()
        write(self.at("settings.env"), b"RS_FPS=30\n")
        write(os.path.join(self.pc, "options.env"), b"X=1\n")
        self.assertIn("settings.env: the device's differs", self.quiet(deploy.step_files, self.dev, a))
        self.assertEqual((read(self.at("settings.env")), read(self.at("options.env"))), (b"RS_FPS=30\n", b"X=1\n"))
        self.quiet(deploy.step_check, self.dev, a)
        self.assertEqual(read(self.at("settings.env")), b"RS_FPS=30\n")
        self.quiet(deploy.step_settings, self.dev, a)
        self.assertEqual(read(self.at("settings.env")), b"RS_FPS=60\n")

    def test_a_mods_settings(self):
        """rearmed-mods' go with a mod alone, never over the device's but by `settings`"""
        a = self.home()
        write(os.path.join(self.pc, "game", "RSMods.ini"), b"A=1\n")
        self.quiet(deploy.step_files, self.dev, a)
        self.assertFalse(os.path.exists(self.at("game/RSMods.ini")))
        write(os.path.join(self.pc, "android", "mods", "m.so"), b"m")
        self.assertIn("RSMods.ini: copied", self.quiet(deploy.step_files, self.dev, a))
        write(self.at("game/RSMods.ini"), b"A=2\n")
        self.assertIn("RSMods.ini: the device's differs", self.quiet(deploy.step_files, self.dev, a))
        self.assertEqual(read(self.at("game/RSMods.ini")), b"A=2\n")
        self.quiet(deploy.step_settings, self.dev, a)
        self.assertEqual(read(self.at("game/RSMods.ini")), b"A=1\n")

    def test_mods(self):
        """android/mods/*.so go along, and the PC's own mods/ never; one that is gone here goes there, but not where the
        PC has no such folder."""
        a = self.home()
        write(os.path.join(self.pc, "mods", "pc.so"), b"x86-64")
        self.quiet(deploy.step_files, self.dev, a)
        write(self.at("mods", "by-hand.so"), b"arm64")
        self.quiet(deploy.step_files, self.dev, a)
        self.assertEqual(os.listdir(self.at("mods")), ["by-hand.so"])
        one = write(os.path.join(self.pc, "android", "mods", "one.so"), b"one")
        for other in ("notes.txt", ".hidden.so"):
            write(os.path.join(self.pc, "android", "mods", other), b"-")
        self.quiet(deploy.step_mods, self.dev, a)
        self.assertEqual((os.listdir(self.at("mods")), read(self.at("mods", "one.so"))), (["one.so"], b"one"))
        os.remove(one)
        self.quiet(deploy.step_files, self.dev, a)
        self.assertEqual(os.listdir(self.at("mods")), [])

    def test_the_other_games_songs_go_with_mods_alone(self):
        a = self.home()
        songs = os.path.join(self.pc, "songs")
        for n in ("a_p.psarc", "b_m.psarc", "c.feedpak", "d.txt"):
            write(os.path.join(songs, n), n.encode())
        os.makedirs(self.at("game", "dlc"), exist_ok=True)
        self.quiet(deploy.step_songs, self.dev, a, songs)
        self.assertEqual(sorted(os.listdir(self.at("game", "dlc"))), ["a_p.psarc"])
        write(os.path.join(self.pc, "android", "mods", "one.so"), b"one")
        self.quiet(deploy.step_songs, self.dev, a, songs)
        self.assertEqual(sorted(os.listdir(self.at("game", "dlc"))), ["a_p.psarc", "b_m.psarc", "c.feedpak"])

    def test_the_word(self):
        write(self.at("x"), b"x")
        for said in (b"HELLO", b"HELLO w", b"HELLO " + deploy.shown("app", "w"), b"LIST x", b"POST / HTTP/1.1", b"DELETE x"):
            s = socket.socket(socket.AF_UNIX)
            for _ in range(100):
                if s.connect_ex("\0%s.deploy" % self.name) == 0:
                    break
                deploy.time.sleep(0.02)
            s.sendall(said + b"\nDELETE x\nEND\n")
            with contextlib.suppress(ConnectionResetError):
                self.assertEqual(s.recv(100), b"", said)
            s.close()
        self.dev.word = "another"
        with self.assertRaises(ConnectionError):
            self.dev.open()
        self.dev.word = "w"
        self.dev.open()
        self.assertEqual(list(self.dev.list("x")), ["x"])
        self.dev.sock.sendall(b"Host: x\nDELETE x\n")  # (a line that is none ends it)
        with contextlib.suppress(ConnectionResetError):
            self.assertEqual(self.dev.r.read(), b"")
        self.assertTrue(os.path.exists(self.at("x")))

    def test_another_in_the_apps_place(self):
        with socket.socket(socket.AF_UNIX) as s:
            s.bind("\0%s.other.deploy" % self.name)
            s.listen(1)

            def answer():
                c, _ = s.accept()
                hello = c.recv(200).split()[1]
                c.sendall(b"OK 4 1000000 " + hello + b"\n")
                c.close()
            t = threading.Thread(target=answer)
            t.start()
            with self.assertRaisesRegex(SystemExit, "isn't the app"):
                Local(self.name + ".other").open()
            t.join()


class NoPC(Deploy):
    """The app doesn't wait for ever."""
    wait = 1

    def test_ends(self):
        self.assertEqual(self.p.wait(5), 1)

    def test_not_while_one_is_there(self):
        self.dev.open()
        deploy.time.sleep(1.5)
        self.dev.ask("LIST x")
        self.assertEqual(self.dev.r.readline(), b".\n")
        self.dev.close()
        self.assertEqual(self.p.wait(5), 0)


class Stranger(Deploy):
    """The socket answers the shell's user alone: here another than this one."""
    uid = os.getuid() + 1

    def test_turned_away(self):
        with self.assertRaises(ConnectionError):
            self.dev.open()


for _n in [n for n in dir(Deploy) if n.startswith("test_")]:  # (their own tests alone)
    setattr(Stranger, _n, None), setattr(NoPC, _n, None)


class Port(unittest.TestCase):
    """adb's forwarded port is gone however the run ends."""

    def test_removed(self):
        for how in (KeyboardInterrupt, ConnectionError, SystemExit("bad"), None):
            ran = []

            def open_(dev):
                dev.port, dev.sock, dev.r = 4711, unittest.mock.Mock(), unittest.mock.Mock()

            def pull(dev, a):
                dev.open()
                if how:
                    raise how
            with unittest.mock.patch.object(deploy.Device, "__init__", lambda d, *_: setattr(d, "sock", None) or setattr(d, "port", None)), \
                    unittest.mock.patch.object(deploy.Device, "open", open_), unittest.mock.patch.object(deploy, "step_pull", pull), \
                    unittest.mock.patch.object(deploy.Device, "run", lambda d, *a, **k: ran.append(a)):
                with self.assertRaises(SystemExit) if how else contextlib.nullcontext():
                    deploy.main(["pull"])
            self.assertEqual(ran, [("forward", "--remove", "tcp:4711")], how)


class Devices(unittest.TestCase):
    def test_which_one(self):
        def ask(lines, serial=None):
            with unittest.mock.patch.object(subprocess, "run", lambda *a, **k: argparse.Namespace(stdout="List of devices attached\n" + lines)):
                return deploy.one_device("adb", serial)
        self.assertEqual(ask("A\tdevice\n"), "A")
        self.assertEqual(ask("A\tdevice\nB\tdevice\n", "B"), "B")
        for lines, serial, why in (("", None, "no device"), ("A\tdevice\nB\tdevice\n", None, "several"), ("A\tunauthorized\n", None, "allow this PC"),
                                   ("A\tdevice\n", "C", "C isn't ready"), ("A\tdevice\nB\toffline\n", None, "several")):
            with self.assertRaisesRegex(SystemExit, why):
                ask(lines, serial)


if __name__ == "__main__":
    unittest.main()
