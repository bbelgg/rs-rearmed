#!/usr/bin/env python3
"""The app and the game's files to an Android phone or tablet and its saves back, over adb: Linux, macOS and Windows,
with Python's standard library. The counterpart of ios/deploy_lp.sh and ios/deploy_mac.sh.

    deploy.py [--edition lp|mac] [--build DIR] [--home DIR] [-s SERIAL] STEP...
      install    the app onto the device (an update keeps the app's folder, with the saves)
      files      the game's library, its image and its files (what changed; the first time all of them), and the settings
                 and saves the device has none of: the saves `pull` last brought from it, else this PC's. Stopped in the
                 middle, it goes on from there the next time
      check      the game's library, image and files compared with this PC's by their SHA-256. One that differs is deleted
                 on the device, for `files` to copy again
      settings   this PC's settings.env, options.env and guitar-input.ini in the place of the device's
      mods       this PC's mods for Android, android/mods/*.so of its folder, in the place of the device's (`files` does it too)
      songs DIR  the *.psarc of DIR into the app's game/dlc, but the other game's (*_p Learn & Play's, *_m the Mac's), which go
                 only with mods
      launch     the game started, without the app's launcher, which comes at its end
      log        its last run's log, into the current folder: last-run-android.log
      pull       the device's saves, into dated folders beside this PC's (never over them), each file compared
      restore    the saves `pull` last brought, back onto the device. Its own of now stay beside them (steam.before-...)

--build: the build folder of android/build_lp.py, or of build_mac.py with --edition mac, whose out/ has the APK and the
game's library (the same default).
--home: this PC's folder of the edition (Linux: ~/.local/share/rs-rearmed, Learn & Play's its learn-play/). The songs of
its game/dlc, bought ones too, don't go along (RS_ANDROID_DLC=1: they do). --progress-lines: "progress F LABEL"
lines, for the installer's window. A stored Ubisoft login (crd) never does. The device needs USB
debugging on; the first time it asks to allow this PC. With several devices, -s names one (as `adb devices` lists them).
All steps but install end the app, if it runs, and the copying ones keep the screen on.
"""
import argparse
import contextlib
import fnmatch
import hashlib
import os
import re
import secrets
import shutil
import signal
import socket
import subprocess
import sys
import time

IDS = {"lp": "io.github.bbelgg.rsrearmed.learnplay", "mac": "io.github.bbelgg.rsrearmed.mac"}
ACTIVITY = "io.github.bbelgg.rsrearmed.RsActivity"
SETTINGS = ["settings.env", "options.env", "guitar-input.ini"]
MOD_SETTINGS = ["game/RSMods.ini"]  # (rearmed-mods': with a mod for the device only)
PLAYERS = "players.txt"  # (what players 3 and 4 chose and played that is in no profile: overrides/mods/players_saved.c)
SAVES = {"lp": ["steam", "userdata", PLAYERS], "mac": ["steam", PLAYERS]}
MODS = os.path.join("android", "mods")  # (in this PC's folder of the edition: the mods made for Android; mods/ has the PC's own)
PROTOCOL = b"4"  # rs_android_deploy.c's
BUILDS = {"lp": ("build_lp.py", "learn-play", "learn-play.apk"), "mac": ("build_mac.py", "mac", "mac.apk")}  # (its folder and APK)
OTHERS = {"lp": "_m.psarc", "mac": "_p.psarc"}  # (the songs made for the other game)
# Of the game's folder, by its paths there (fnmatch's *): what the game and mods write for themselves, the PC's own, as
# ios/deploy_lp.sh and deploy_mac.sh have it; and the Mac game's Rocksmith.ini, which the device's launch writes and the
# game keeps its choices in (Learn & Play's is in userdata/)
OWN = ["Tmp", "Profile_AutoBackups", "rearmed-mods", "RSMods.ini*"]
SKIP = {"lp": OWN + ["Rocksmith2014.exe"], "mac": OWN + ["Rocksmith2014.app", "Rocksmith2014.app.*", "Rocksmith2014.orig", "Rocksmith.ini"]}


START = "\r" if sys.stdout.isatty() else ""


def say(msg):
    print(msg, flush=True)


LINES = False  # (--progress-lines)


def same_line(msg, part=None):
    """How far it is: a terminal's alone, as a log gets the results; or the window's, PART of the whole."""
    if LINES and part is not None:
        print("progress %.4f Copying the game to the phone… %s" % (part, msg.strip()), flush=True)
    elif not LINES and sys.stdout.isatty():
        print("\r" + msg, end="", flush=True)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def shown(who, word):
    """What WHO (pc, app) shows of the word both have, the word not said (rs_android_deploy.c)."""
    return hashlib.sha256(("%s %s" % (who, word)).encode()).hexdigest().encode()


def one_device(exe, serial):
    """The device meant: SERIAL, or the only one there is."""
    out = subprocess.run([exe, "devices"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8", errors="replace").stdout
    there = dict(x.split("\t", 1) for x in out.splitlines() if "\t" in x)
    lines = "".join("\n  %s  %s" % x for x in sorted(there.items()))
    if serial and there.get(serial) != "device":
        sys.exit("the device %s isn't ready%s" % (serial, ("; there are:" + lines) if there else ": adb sees none"))
    if serial:
        return serial
    ready = [s for s, state in there.items() if state == "device"]
    if len(ready) == 1 and len(there) == 1:
        return ready[0]
    if not there:
        sys.exit("adb sees no device: connect it, with USB debugging on")
    if len(there) == 1:
        sys.exit("the device isn't ready (unauthorized: allow this PC on its screen):" + lines)
    sys.exit("several devices: say which one with -s SERIAL" + lines)


class Device:
    def __init__(self, serial, app):
        exe = shutil.which("adb") or os.path.join(os.environ.get("ANDROID_HOME", ""), "platform-tools", "adb" + (".exe" if os.name == "nt" else ""))
        if not os.path.isfile(exe):
            sys.exit("no adb: Android's platform-tools, from developer.android.com/tools/releases/platform-tools")
        self.adb = [exe, "-s", one_device(exe, serial)]
        self.app = app
        self.sock = self.port = None
        self.last, self.told = 0, lambda n: None  # (how much of a file went, about once a second)

    def run(self, *args, check=True, input=None):
        r = subprocess.run(self.adb + list(args), input=input, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")
        if check and r.returncode:
            sys.exit("adb %s: %s" % (args[0], r.stdout.strip()))
        return r.stdout

    # --- the app's own copy mode (android/app/rs_android_deploy.c)
    def open(self):
        if self.sock:
            return
        self.run("shell", "am", "force-stop", self.app)
        self.run("shell", "input", "keyevent", "WAKEUP")
        word = secrets.token_hex(16)  # (by its input: a command's arguments are any program's of the PC to read)
        out = self.run("shell", "read -r word _; am start -W -n %s/%s --es deploy $word" % (self.app, ACTIVITY), input=word + " \n")
        if "Error" in out:
            sys.exit("the app doesn't start (install it first): " + out.strip())
        self.port = int(self.run("forward", "tcp:0", "localabstract:%s.deploy" % self.app).strip())
        for _ in range(50):  # (adb takes the connection before the app does, and drops it when the app isn't there yet)
            s = socket.create_connection(("127.0.0.1", self.port))
            s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            if self.hello(s, word):
                return
            time.sleep(0.2)
        sys.exit("the app doesn't answer: unlock the phone, and if it was, the app is of another version than this script (install it again)")

    def hello(self, s, word):
        """The app at the other end of S: it has the word this script started it with, or it isn't the one."""
        r = s.makefile("rb", 1 << 18)
        try:
            s.sendall(b"HELLO %s\n" % shown("pc", word))
            a = r.readline().split()
        except OSError:
            a = []
        if a[:2] == [b"OK", PROTOCOL] and a[3:] == [shown("app", word)]:
            self.sock, self.r, self.free = s, r, int(a[2])
            return True
        r.close()
        s.close()
        if a:
            sys.exit("refused: what answers on the device isn't the app this script started, or is one of another version (install it again)")
        return False

    def close(self):
        if self.sock:
            self.sock.sendall(b"END\n")
            self.r.read(1)  # (it ends the connection once all of it is on the storage)
        self.drop()

    def drop(self):
        """The connection and adb's port closed, however the run ends."""
        sock, port, self.sock, self.port = self.sock, self.port, None, None
        if port:
            self.run("forward", "--remove", "tcp:%d" % port, check=False)
        if sock:
            self.r.close()
            sock.close()

    def ask(self, line, *no):
        """LINE's answer; NO: what to return for a NO, in place of the end."""
        self.sock.sendall(line.encode() + b"\n")
        return self.answer(line, *no)

    def answer(self, line, *no):
        a = self.r.readline().decode().strip()
        if not a:
            raise ConnectionError(line)
        if a.startswith("OK"):
            return a[3:]
        if no:
            return no[0]
        sys.exit("the device: %s: %s" % (line, a))

    def list(self, path):
        self.ask("LIST " + path)
        out = {}
        while True:
            line = self.r.readline().decode().rstrip("\n")
            if line == ".":
                return out
            if not line:
                raise ConnectionError(path)
            size, when, name = line.split(" ", 2)
            out[name] = (int(size), int(when))

    def put(self, src, path, again=False):
        """SRC to PATH, from where a stopped copy of it left off; its SHA-256 on the device is this PC's."""
        if path.rsplit("/", 1)[-1].lower() == "crd":
            sys.exit("refused: %s is a stored Ubisoft login" % src)
        st = os.stat(src)
        size, when = st.st_size, int(st.st_mtime)
        at = 0 if again or size < 1 << 22 else int(self.ask("HAVE %d %d %s" % (size, when, path)))
        at = at if at <= size else 0
        line = "PUT %d %d %d %s" % (at, size, when, path)
        h = hashlib.sha256()
        with open(src, "rb") as f:
            left = at
            while left:
                b = f.read(min(left, 1 << 20))
                h.update(b)
                left -= len(b)
            self.sock.sendall(line.encode() + b"\n")
            left = size - at
            while left:
                b = f.read(min(left, 1 << 20))
                if not b:
                    sys.exit("%s got shorter while it was copied" % src)
                h.update(b)
                self.sock.sendall(b)
                left -= len(b)
                if time.time() - self.last > 1:
                    self.last = time.time()
                    self.told(size - left)
            self.sock.sendall(h.hexdigest().encode() + b"\n")  # (the file gets its name only when that is what came)
        if self.answer(line) != h.hexdigest():
            if again:
                sys.exit("%s: what arrived isn't what was sent, twice" % path)
            say(START + "  %s: not what was sent: once more" % path)
            return self.put(src, path, True)
        return size - at

    def get(self, path, dest):
        left = int(self.ask("GET " + path))
        os.makedirs(os.path.dirname(dest) or ".", exist_ok=True)
        with open(dest, "wb") as f:
            while left:
                b = self.r.read(min(left, 1 << 20))
                if not b:
                    raise ConnectionError(path)
                f.write(b)
                left -= len(b)


def tree(top, base, skip=()):
    """The files under TOP but SKIP's, or TOP where it is one: {path on the device: path here}; links as the files they
    lead to."""
    out = {base: top} if os.path.isfile(top) else {}

    def goes(rel):
        return not any(fnmatch.fnmatchcase(rel, s) for s in skip)
    for d, dirs, names in os.walk(top, followlinks=True):
        rel = os.path.relpath(d, top).replace(os.sep, "/")
        rel = "" if rel == "." else rel + "/"
        dirs[:] = sorted(x for x in dirs if goes(rel + x))
        for n in sorted(names):
            if goes(rel + n) and "\n" not in n:
                out["%s/%s%s" % (base, rel, n)] = os.path.join(d, n)
    return out


def copy(dev, files, last=()):
    """FILES the device lacks or has otherwise (size, or a time more than a second off); LAST after all the others, in
    its order. What is left there of an earlier, stopped copy is taken up, or deleted when its file has changed."""
    have = {}
    for base in {p.split("/")[0] for p in files}:
        have.update(dev.list(base))
    todo, parts = [], set()
    for path, src in files.items():
        st = os.stat(src)
        h = have.get(path)
        if not h or h[0] != st.st_size or abs(h[1] - int(st.st_mtime)) > 1:
            todo.append((last.index(path) if path in last else -1, path, src, st.st_size))
            parts.add("%s.%d-%d.part" % (path, st.st_size, int(st.st_mtime)))
    came = 0
    for p, (size, _) in have.items():
        if p in parts:
            came += size
        elif p.endswith(".part") and p.rsplit(".", 2)[0] in files:
            dev.ask("DELETE " + p)
    total = sum(t[3] for t in todo)
    if total - came > dev.free:
        sys.exit("refused: %.1f GB to copy, and the device has %.1f GB free" % ((total - came) / 1e9, dev.free / 1e9))
    t0, sent = time.time(), 0
    dev.told = lambda n: same_line("  %.2f of %.2f GB " % ((sent + n) / 1e9, total / 1e9), (sent + n) / (total or 1))
    for _, path, src, size in sorted(todo):
        dev.put(src, path)
        sent += size
    took = time.time() - t0
    say(START + "  %d files, %.2f GB in %.0f s; %d there already" % (len(todo), total / 1e9, took, len(files) - len(todo)))


def what_goes(a):
    """(What of the game goes to the device: {path there: path here}, the ones that go last.)"""
    game = os.path.realpath(os.path.join(a.home, "game"))
    if not os.path.isfile(os.path.join(game, ".rearmed", "manifest.json")):
        sys.exit("%s has no complete copy of the game's files: install the edition on this PC first" % a.home)
    built = os.path.join(a.build, "out", "files")
    if not os.path.isfile(os.path.join(built, "lib", "libgame.so.id")):
        sys.exit("%s has no built game: run android/%s first (--build: its folder)" % (a.build, BUILDS[a.edition][0]))
    skip = list(SKIP[a.edition]) + ["static.psarc"]
    if os.environ.get("RS_ANDROID_DLC") != "1":
        skip.append("dlc")
    files = tree(game, "game", skip)
    if not {"game/static.psarc.rearmed", "game/static.psarc.original"} & set(files):
        files["game/static.psarc"] = os.path.join(game, "static.psarc")
    # the game's library, and its image and DLLs, which the translation reads its data from
    files.update(tree(os.path.join(built, "lib"), "lib"))
    files.update(tree(os.path.join(built, "image"), "image"))
    if os.environ.get("RS_ANDROID_DEBUG_ENV") == "1" and os.path.isfile(os.path.join(a.home, "debug.env")):
        files["debug.env"] = os.path.join(a.home, "debug.env")  # (a test build's alone)
    # the manifest last: the game takes a copy without it for an unfinished one; and the library's own after the library
    return files, ["lib/libgame.so.id", "game/.rearmed/manifest.json"]


def mods(a):
    """This PC's mods for the device, each a library of its folder's own: {path there: path here}, or None without one."""
    here = os.path.join(a.home, MODS)
    if not os.path.isdir(here):
        return None
    return {"mods/" + n: os.path.join(here, n) for n in sorted(os.listdir(here))
            if n.endswith(".so") and n[0] != "." and "\n" not in n and os.path.isfile(os.path.join(here, n))}


def step_mods(dev, a):
    """The device's mods made this PC's: one that is gone here goes there too. Without a folder of them here they stay."""
    files = mods(a)
    if files is None:
        return
    dev.open()
    there = [p for p in dev.list("mods") if p not in files and not p.endswith(".part")]
    if files or there:
        say("the mods: " + (", ".join(p.split("/")[1] for p in files) or "none"))
    for p in there:
        dev.ask("DELETE " + p)
    if files:
        copy(dev, files)


def step_songs(dev, a, folder):
    """FOLDER's songs. A mod may read the other game's, and ones in a form of its own (feedpaks): with mods they go too."""
    every = bool(mods(a))
    names = [n for n in sorted(os.listdir(folder)) if n.lower().endswith((".psarc", ".feedpak") if every else ".psarc")
             and (every or not n.lower().endswith(OTHERS[a.edition])) and os.path.isfile(os.path.join(folder, n))]
    dev.open()
    copy(dev, {"game/dlc/" + n: os.path.join(folder, n) for n in names})


def step_settings(dev, a, over=True):
    """This PC's settings: OVER the device's, or only those it has none of (they are the player's to change there)."""
    dev.open()
    for f in SETTINGS + (MOD_SETTINGS if mods(a) else []):
        src = os.path.join(a.home, f)
        if not os.path.isfile(src):
            continue
        there = dev.ask("HASH " + f, "")
        if there == sha256(src):
            continue
        if there and not over:
            say("%s: the device's differs, and stays (`settings` copies this PC's over it)" % f)
            continue
        dev.put(src, f)
        say(f + ": copied")


PULLED = re.compile(r"([\w.]+)\.android-(\d{4}-\d\d-\d\d-\d{6})$")


def pulled(a):
    """The saves the last `pull` brought: (when, {steam: its folder here...}), or (None, {})."""
    there = [m for m in map(PULLED.match, os.listdir(a.home) if os.path.isdir(a.home) else []) if m and m[1] in SAVES[a.edition]]
    when = max((m[2] for m in there), default=None)
    return when, {m[1]: os.path.join(a.home, m[0]) for m in there if m[2] == when}


def send_saves(dev, d, here, how):
    """The saves of HERE as the device's D, into a folder beside it first: half of them is never taken for the device's.
    HOW: KEEP where it has none, SWAP with its own kept."""
    saves = tree(here, d + ".incoming")
    crd = [p for p in saves if p.rsplit("/", 1)[-1].lower() == "crd"]
    if crd:
        sys.exit("refused: %s holds stored Ubisoft credentials, which never go to the game; delete it and deploy again" % saves[crd[0]])
    for p in dev.list(d + ".incoming"):
        if p not in saves and not p.endswith(".part"):
            dev.ask("DELETE " + p)
    copy(dev, saves)
    return dev.ask("%s %s" % (how, d))


def step_restore(dev, a):
    when, back = pulled(a)
    if not back:
        sys.exit("no saves of a device in %s: `pull` brings them there" % a.home)
    dev.open()
    for d, here in back.items():
        say("%s: %s" % (d, here))
        old = send_saves(dev, d, here, "SWAP")
        if old:
            say("  the device's own of now are kept there, as %s" % old)


def step_files(dev, a):
    files, last = what_goes(a)
    dev.open()
    # Of what `files` copied before, a file of Update/ that is gone here goes there too: the game reads what it finds in
    # it (the scene for players 3 and 4, by which the app has four players or two). Others gone here are in nobody's way
    for p in dev.list("game/Update"):
        if p not in files and not p.endswith(".part"):
            dev.ask("DELETE " + p)
            say("%s: gone here, so deleted there" % p)
    say("the game's library and files")
    copy(dev, files, last)
    lib = "lib/libgame.so"  # (the app may have found it damaged, which its size and time don't show)
    if dev.ask("HASH " + lib, "") != sha256(files[lib]):
        dev.put(files[lib], lib, True)
    logo = "static.psarc.rearmed" if "game/static.psarc.rearmed" in files else "static.psarc.original"
    if "game/" + logo in files:
        dev.ask("LINK %s game/static.psarc" % logo)  # (the program links it again at its start, by RS_REARMED)
    step_mods(dev, a)
    step_settings(dev, a, over=False)
    when, back = pulled(a)
    own = bool(dev.list("steam"))  # (another's players.txt isn't put beside its profiles)
    for d in SAVES[a.edition]:
        here = back.get(d, os.path.join(a.home, d))
        if not tree(here, d) or (d == PLAYERS and own and not dev.list(d)):
            continue
        if dev.list(d):
            say("%s: the device has its own, left as it is (`pull` brings it here%s)" % (d, ", `restore` puts back those of " + when if d in back else ""))
            continue
        say("%s: the device has none, so %s" % (d, "what it had on %s: %s" % (when, here) if d in back else "this PC's"))
        send_saves(dev, d, here, "KEEP")


def step_check(dev, a):
    files, _ = what_goes(a)
    files.update(mods(a) or {})
    dev.open()
    bad = []
    for n, (path, src) in enumerate(sorted(files.items())):
        same_line("  %d of %d " % (n + 1, len(files)))
        dev.sock.sendall(b"HASH %s\n" % path.encode())  # (both read at the same time)
        here = sha256(src)
        if dev.answer("HASH " + path, "") != here:
            bad.append(path)
    if bad:
        for p in bad:
            say(START + "  not the same: " + p)
            dev.ask("DELETE " + p, "")
        sys.exit("%d of %d files were not this PC's, and are deleted there: `files` copies them again" % (len(bad), len(files)))
    say(START + "  %d files, all the same as this PC's" % len(files))


def step_pull(dev, a):
    dev.open()
    when, done = time.strftime("%Y-%m-%d-%H%M%S"), {}
    for d in SAVES[a.edition]:
        files = dev.list(d)
        out = os.path.join(a.home, "%s.android-%s" % (d, when))
        done[d] = (out, len(files))
        for p, (_, t) in files.items():
            parts = p.split("/")[1:]
            if any(x in ("", ".", "..") for x in parts):
                continue
            dest = os.path.join(out + ".unfinished", *parts)
            dev.get(p, dest)
            if dev.ask("HASH " + p) != sha256(dest):
                sys.exit("%s: what arrived isn't what the device has. These saves are not all here: `pull` again" % p)
            os.utime(dest, (t, t))
    for d, (out, n) in done.items():  # (named as saves once all are here)
        if n:
            os.rename(out + ".unfinished", out)
        say("%s -> %s (%d files)" % (d, out, n) if n else d + ": the app has none")


def folders(a):
    """The defaults of --home and --build."""
    home = os.environ.get("RS_NATIVE_HOME") or (
        os.path.expanduser("~/Library/Application Support/RS Re-ARMed") if sys.platform == "darwin"
        else os.path.join(os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share"), "rs-rearmed"))
    a.home = a.home or (os.path.join(home, "learn-play") if a.edition == "lp" else home)
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    a.build = a.build or os.path.join(os.environ.get("RS_BUILD_DIR") or os.path.join(root, "build"), "android", BUILDS[a.edition][1])


def main(argv):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--edition", choices=sorted(IDS), default="lp")
    p.add_argument("--build")
    p.add_argument("--app", help=argparse.SUPPRESS)  # (another APK than the build's)
    p.add_argument("--id", help=argparse.SUPPRESS)
    p.add_argument("--home")
    p.add_argument("-s", "--serial", default=os.environ.get("RS_ANDROID_DEVICE") or os.environ.get("ANDROID_SERIAL"))
    p.add_argument("--progress-lines", action="store_true")
    p.add_argument("steps", nargs="+", metavar="STEP")
    a = p.parse_args(argv)
    global LINES
    LINES = a.progress_lines
    folders(a)
    a.app = a.app or os.path.join(a.build, "out", BUILDS[a.edition][2])
    steps = iter(a.steps)
    known = ("install", "files", "check", "settings", "mods", "songs", "launch", "log", "pull", "restore")
    if a.steps[0] not in known:
        sys.exit("no such step: %s\n%s" % (a.steps[0], __doc__))
    dev = Device(a.serial, a.id or IDS[a.edition])
    for name in ("SIGTERM", "SIGHUP"):
        if hasattr(signal, name):
            signal.signal(getattr(signal, name), lambda *_: sys.exit("stopped"))
    try:
        for s in steps:
            if s == "songs":
                folder = next(steps, "")
                if not os.path.isdir(folder):
                    sys.exit("songs: a folder with *.psarc files, not %s" % (folder or "nothing"))
                step_songs(dev, a, folder)
            else:
                step(dev, a, s)
        dev.close()
    except (ConnectionError, socket.timeout):
        sys.exit("\nthe device went away, or the app on it ended: the same command goes on from there")
    except KeyboardInterrupt:
        sys.exit("\nstopped: the same command goes on from there")
    finally:
        with contextlib.suppress(OSError):
            dev.drop()


def step(dev, a, s):
    if s == "install":
        if not os.path.isfile(a.app):
            sys.exit("no %s: run android/%s first (--build: its folder)" % (a.app, BUILDS[a.edition][0]))
        dev.close()
        # (not a device's fault: another owner's key, or another PC's, signs a different app to Android)
        out = dev.run("install", "-r", a.app, check=False)
        if "INSTALL_FAILED_UPDATE_INCOMPATIBLE" in out:
            sys.exit("not installed: the app on the device is signed with another key, so it can't be updated. Copy its saves "
                     "first (Saves in the app, or `pull`), then remove it there, which deletes them, and install again")
        if "Success" not in out:
            sys.exit("not installed: " + out.strip())
        say("installed " + dev.app)
    elif s == "files":
        step_files(dev, a)
    elif s == "check":
        step_check(dev, a)
    elif s == "settings":
        step_settings(dev, a)
    elif s == "mods":
        step_mods(dev, a)
    elif s == "restore":
        step_restore(dev, a)
    elif s == "launch":
        dev.close()
        dev.run("shell", "am", "force-stop", dev.app)
        dev.run("shell", "am", "start", "-n", "%s/%s" % (dev.app, ACTIVITY),
                *(["--esa", "args", os.environ["RS_ANDROID_ARGS"]] if os.environ.get("RS_ANDROID_ARGS") else []))
    elif s == "log":
        dev.open()
        dev.get("logs/last-run.log", "last-run-android.log")
        say(os.path.abspath("last-run-android.log"))
    elif s == "pull":
        step_pull(dev, a)
    else:
        sys.exit("no such step: %s\n%s" % (s, __doc__))


if __name__ == "__main__":
    main(sys.argv[1:])
