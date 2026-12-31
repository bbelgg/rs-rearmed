#!/usr/bin/env python3
"""RS Re-ARMed on Linux: the game's files set up once, and the game started from them.

    rs_install.py                    start the game, after a setup when there has been none (what the app does);
                                     an AppImage opened as downloaded (not the applications menu's copy of it)
                                     opens the installer's window, as the Mac's installer app does, and the menu's
                                     copy becomes that version
    rs_install.py setup              find the Mac game, or have Steam download it, with the account's DLC; copy it;
                                     decrypt its code
        --game DIR                   the Mac game's folder, when it is not in Steam's downloads
        --steam DIR --home DIR       Steam's folder, and RS Re-ARMed's
        --no-download                only look for the game: Steam is asked for nothing
        --no-dlc                     leave the account's DLC
        --progress-lines             progress and steps as lines (a window that shows them reads these)
        --learn-play                 Learn & Play instead, the Windows game, built on this PC (rs_lp.py; not
                                     released): its depot from Steam, the copy, Microsoft's DLLs, the code image,
                                     the build (--jobs N), the install in learn-play/ and its own menu entry
    rs_install.py refresh            new DLC from Steam, and the copy checked against the game's files
        --learn-play                 Learn & Play's copy
        --steam DIR                  Steam's folder (setup, refresh, run and status take it alike)
    rs_install.py installer          the installer's window: Install, Refresh Game Files, Settings and switches
                                     (rs_gui.py; GTK 3 through PyGObject)
    rs_install.py menu               RS Re-ARMed in the desktop's applications menu
    rs_install.py run [-- ARGS]      start the game (ARGS go to rs-rearmed)
        --learn-play                 Learn & Play's (rs2014_lp), linked again first after the AppImage changed
    rs_install.py status             what is set up
    rs_install.py hdr-test           the HDR test picture (linux/src/hdr_picture.c), with no game: white and the peak set
                                     by eye on the screen at hand, and saved for both games

On arm64 Linux, where the Mac game's x86-64 code can't run, the setup builds the Mac game's program on the PC from
the game's own code (rs_mac.py), where the AppImage has the part of it that is built without the game;
the program is then image/rs-rearmed in the home. An AppImage without that part has Learn & Play alone: setup,
refresh, run and the app's start are its, without --learn-play (mac_game_here).

The game is the Mac game, from your own Steam account: Steam for Linux installs the Windows one, and downloads the
Mac one when its console is asked to (download_depot), which setup does. Nothing of the game is in this program.

What setup makes, in the home folder (--home, else $RS_NATIVE_HOME, else rs-rearmed under XDG's data folder), is
laid out as the Mac app's home is:

    game/        RS Re-ARMed's own copy of the game's files (tools/play-native/gamefiles.py makes and checks it, as
                 on the Mac): clones where the file system has them (btrfs, XFS), which take no room. A Steam
                 update, an uninstall or a cleared download cannot break it. Custom songs go in game/dlc.
    image/       the game's decrypted code (tools/steamless/decrypt.py), which rs-rearmed loads, and beside it the
                 game's own Bink library (libBink2Macx64.dylib, RAD's), which plays the videos with RS_NATIVE_BINK=0;
                 on arm64 the program built on the PC and its libraries too (rs_mac.py)
    steam/       the saves (the offline Steam library's), started from Steam's own copy of them
    logs/        last-run.log, the game's output (on a terminal as well), and previous-run.log, the run before's;
                 installer.log and previous-installer.log, the setup's and refresh's; netguard.log, seed.log
    settings.env, options.env    the built-in mods switched off, and the options set (rs_settings.py; the
                 installer's Settings and switches page writes them); the environment wins
    app/         a copy of the AppImage, which the applications menu's entry starts

The Mac's tools are used as they are, with what differs on Linux set here: where Steam keeps its files and its
downloads, how Steam is started and told a command, and a clone by the kernel's own call.

Steam for Linux is the system's, Flathub's Flatpak or Canonical's snap, each with its folder, its pipe and its program
(steams). One rule (steam_choice) picks the Steam for the setup, the refresh and each start: the folder given, else the
Steam that runs, else the one the copy was made with, else the installed one used last. It is started by its own
program, and the game's Steam layer is given its folder (RS_STEAM_DIR).
"""
import argparse
import base64
import collections
import contextlib
import errno
import fcntl
import filecmp
import glob
import json
import os
import platform
import re
import select
import shlex
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import threading
import time
import traceback

if __name__ == "__main__":  # rs_lp and rs_gui import this file by its name: the same module, whose Failure main catches
    sys.modules.setdefault("rs_install", sys.modules[__name__])
HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)  # rs_settings and rs_gui, beside this file (python3 -I leaves a script's folder out)
# The project's tools: beside this file in a packaged build (tools/), else the repository's.
TOOLS = next((p for p in (os.path.join(HERE, "tools"), os.path.normpath(os.path.join(HERE, "..", "..", "tools")))
              if os.path.isdir(os.path.join(p, "play-native"))), None)
if TOOLS:
    for _d in ("play-native", "steamless", "targets", "loadscreen"):
        sys.path.insert(0, os.path.join(TOOLS, _d))

APP = 221680
GAME_BINARY = os.path.join("Rocksmith2014.app", "Contents", "MacOS", "Rocksmith2014")
IMAGE_NAME = "Rocksmith2014_x64_decrypted"
BINK_LIBRARY = "libBink2Macx64.dylib"  # beside the game's program in its folder, and beside the image in image/
PROGRAM = "rs-rearmed"
LP_PROCESS = "rs2014_lp"  # Learn & Play's program (rs_lp.py), its name as on the Mac
GAME_NAME = "Rocksmith 2014 Edition - Remastered"
FICLONE = 0x40049409
# Steam for Linux comes three ways, each with its own folder, pipe and program (steams): the system's (Valve's own
# package or the distribution's: ~/.local/share/Steam, or Debian's ~/.steam/debian-installation, ~/.steam/root and
# ~/.steam/steam linking to the one it runs from), Flathub's Flatpak and Canonical's snap, each in a home of its own.
STEAM_KINDS = ("system", "flatpak", "snap")
STEAM_NAMES = {"system": "the system's Steam", "flatpak": "Flathub's Steam (Flatpak)", "snap": "the Steam snap"}
STEAM_SYSTEM = ("~/.steam/root", "~/.steam/steam", "~/.local/share/Steam")  # the one in use first
STEAM_HOMES = {"flatpak": "~/.var/app/com.valvesoftware.Steam", "snap": "~/snap/steam/common"}
STEAM_FLATPAK = "com.valvesoftware.Steam"
SNAP_BINS = ("/snap/bin", "/var/lib/snapd/snap/bin")  # (snapd's, where /snap is not its mount point: Fedora, Arch)
SYSTEM_BINS = ("/usr/games", "/usr/bin", "/usr/local/bin")  # (Debian's steam is in /usr/games, which a PATH may lack)
FLATPAK_INSTALLATIONS = "/etc/flatpak/installations.d"
FOLDER_NO_DLC = "The game is from the folder you chose, so no DLC is downloaded with Steam."
RUNNING = "it is running"  # (steam_choice's reason for the Steam that reads its pipe)


class Failure(Exception):
    def __init__(self, message, code=1):
        super().__init__(message)
        self.code = code


# --- folders -------------------------------------------------------------------------------------------------

def version(build=True):
    """This build's version, and with BUILD the commit it was built from when its build said (the package's BUILD,
    which container-build.sh has written): "1.22.0 (e45c95e)"."""
    def first(*parts):
        try:
            with open(os.path.join(HERE, *parts), encoding="utf-8") as f:
                return f.read().strip()
        except OSError:
            return ""
    v = first("VERSION") or first("..", "..", "VERSION") or "unknown"
    stamp = first("BUILD") if build else ""
    return "%s (%s)" % (v, stamp) if stamp else v


def home_folder(given=None):
    if given:
        return os.path.abspath(given)
    if os.environ.get("RS_NATIVE_HOME"):
        return os.path.abspath(os.environ["RS_NATIVE_HOME"])
    data = os.environ.get("XDG_DATA_HOME")
    return os.path.join(data if data and data.startswith("/") else os.path.expanduser("~/.local/share"), "rs-rearmed")


def steam_folder(given=None, recorded=None):
    """Steam's folder (steam_choice)."""
    return steam_choice(given, recorded)[0]


def steam_choice(given=None, recorded=None):
    """(Steam's folder, why that one), by one rule for the setup, the refresh and each start: the folder given
    (--steam), else $RS_STEAM_DIR; else the Steam that runs (its pipe is read); else RECORDED, the folder the copy was
    made from (source.json), while it is there and its Steam is installed (or none is); else, of the Steams whose
    program is installed (all three, where none is), the one used last (its connection log), else one with a library,
    else one not started yet; else where the system's would be. A Steam left behind, its package gone, is not taken
    for the one in use, even where the copy was made with it."""
    if given:
        return os.path.abspath(given), "the folder given"
    if os.environ.get("RS_STEAM_DIR"):
        return os.path.abspath(os.environ["RS_STEAM_DIR"]), "RS_STEAM_DIR names it"
    found = steams()
    reading = [s for s in found if s["reading"]]
    if reading:
        return max(reading, key=lambda s: s["used"])["folder"], RUNNING
    if recorded and os.path.isdir(recorded) and (steam_argv(recorded) or not any(s["program"] for s in found)):
        return recorded, "the copy of the game's files was made with it"
    installed = [s for s in found if s["program"]] or found
    used = [s for s in installed if s["used"]]
    if used:
        return max(used, key=lambda s: s["used"])["folder"], "it was used last"
    for s in installed:
        if s["library"]:
            return s["folder"], "it has a library"
    if installed is not found:
        return installed[0]["folder"], "it is installed, and has not been started yet"
    return found[0]["folder"], "no Steam is installed"


def steams():
    """The three Steams (STEAM_KINDS), each as a dict: kind, folder (there or not), pipe, reading (a Steam reads
    the pipe: it runs), used (when its connection log was last written, 0 without one), library (it has steamapps),
    program (how it is started, None where it isn't installed)."""
    out = []
    for kind in STEAM_KINDS:
        own = True
        if kind == "system":
            here = [p for p in (os.path.realpath(os.path.expanduser(p)) for p in STEAM_SYSTEM)
                    if os.path.isdir(p) and steam_kind(p) == "system"]  # (a link to the Flatpak's folder is its)
            folder = here[0] if here else os.path.realpath(os.path.expanduser(STEAM_SYSTEM[-1]))
            if steam_kind(folder) != "system":  # ~/.local/share/Steam a link to another's (Flathub's tip for its icon):
                # where the system's Steam would run, through the link, but what is there is the other's
                own, folder = False, os.path.join(os.path.realpath(os.path.expanduser("~")), ".local", "share", "Steam")
        else:  # (in its home, as written: the folder may be a link to another drive)
            folder = os.path.join(os.path.realpath(os.path.expanduser(STEAM_HOMES[kind])), ".local", "share", "Steam")
        pipe = steam_pipe(folder)
        try:
            used = os.path.getmtime(os.path.join(folder, "logs", "connection_log.txt")) if own else 0
        except OSError:
            used = 0
        out.append({"kind": kind, "folder": folder, "pipe": pipe, "reading": pipe_read(pipe), "used": used,
                    "library": own and os.path.isdir(os.path.join(folder, "steamapps")),
                    "program": steam_program(kind)})
    return out


def steam_kind(steam):
    """Which of STEAM_KINDS the folder STEAM is: the Flatpak's and the snap's are in their own homes, as its path
    says; a place of the system's Steam (STEAM_SYSTEM) is its, wherever it leads (that Steam started runs there, a
    link to the Flatpak's folder or not); else the home of the folder it is, where it is in one."""
    def home_of(path):
        for kind, home in STEAM_HOMES.items():
            home = os.path.expanduser(home)
            if any((path + os.sep).startswith(h + os.sep) for h in (os.path.abspath(home), os.path.realpath(home))):
                return kind
        return None
    path = os.path.abspath(os.path.expanduser(steam))
    system = [os.path.join(h, os.path.relpath(os.path.expanduser(p), os.path.expanduser("~"))) for p in STEAM_SYSTEM
              for h in (os.path.expanduser("~"), os.path.realpath(os.path.expanduser("~")))]
    return home_of(path) or ("system" if path in system else home_of(os.path.realpath(path)) or "system")


def tilde(path):
    """PATH with the home folder as ~ (for what the logs say), the home as HOME has it or as it is on disk."""
    for home in (os.path.expanduser("~"), os.path.realpath(os.path.expanduser("~"))):
        if path == home or path.startswith(home + os.sep):
            return "~" + path[len(home):]
    return path


def describe_steams(folder, why):
    """What the logs say of the choice of Steam: the folder taken and why, then each Steam as found."""
    lines = ["Steam: %s (%s; %s)" % (tilde(folder), STEAM_NAMES[steam_kind(folder)], why)]
    for s in steams():
        what = ["its folder %s" % tilde(s["folder"]) if os.path.isdir(s["folder"]) else "no folder"]
        if s["library"]:
            what.append("a library")
        if s["used"]:
            what.append("last used %s" % time.strftime("%Y-%m-%d %H:%M", time.localtime(s["used"])))
        what.append("running (its pipe is read)" if s["reading"] else "not running")
        what.append("started with %s" % " ".join(s["program"]) if s["program"] else "not installed")
        lines.append("  %s: %s" % (STEAM_NAMES[s["kind"]], ", ".join(what)))
    return lines


def content_folders(steam):
    """Where Steam's download_depot puts what it downloads: steamapps/content under the folder its client runs in
    (steamrt64 for the 64-bit client, ubuntu12_32 before it), or under the Steam folder itself. The ones that are
    there come first; the first is where the next download is taken to go."""
    found = sorted(glob.glob(os.path.join(steam, "*", "steamapps", "content")))
    usual = [os.path.join(steam, d, "steamapps", "content") for d in ("steamrt64", "ubuntu12_64", "ubuntu12_32")
             if os.path.isdir(os.path.join(steam, d))]
    usual.append(os.path.join(steam, "steamapps", "content"))
    return found + [p for p in usual if p not in found]


def files_set_up(home):
    """The copy of the game's files is complete, and the game's code decrypted."""
    return (os.path.isfile(os.path.join(home, "game", ".rearmed", "manifest.json"))
            and os.path.isfile(os.path.join(home, "image", IMAGE_NAME)))


def set_up(home):
    """The Mac game can start: its files set up, and on arm64 its program built (rs_mac.py)."""
    if not files_set_up(home):
        return False
    if runs_as_is():
        return True
    import rs_mac
    return rs_mac.installed(home)


# --- Steam on Linux ------------------------------------------------------------------------------------------

def steam_argv(steam=None):
    """How the Steam whose folder is STEAM (default: the one the home's copy would take, steam_choice) is started:
    $RS_STEAM_EXE (a test's), else its own program (steam_program). None where it isn't installed."""
    exe = os.environ.get("RS_STEAM_EXE") or os.environ.get("LP_STEAM_EXE")
    if exe:
        return [exe] if os.access(exe, os.X_OK) else None
    return steam_program(steam_kind(steam or steam_folder(None, recorded_steam(home_folder()))))


def steam_program(kind):
    """The program of one of STEAM_KINDS, as a command line; None where it isn't installed. The system's: a steam on
    the PATH, or in /usr/games (Debian's), that is neither the snap's nor a Flatpak's; the Flatpak's: flatpak run;
    the snap's: its command in snapd's folder of them."""
    if kind == "flatpak":
        flatpak = shutil.which("flatpak")
        return [flatpak, "run", STEAM_FLATPAK] if flatpak and flatpak_installed() else None
    if kind == "snap":
        exe = next((os.path.join(d, "steam") for d in SNAP_BINS if os.access(os.path.join(d, "steam"), os.X_OK)), None)
        return [exe] if exe else None
    for d in os.environ.get("PATH", "").split(os.pathsep) + list(SYSTEM_BINS):
        exe = os.path.join(d, "steam")
        if not d or d.rstrip("/") in SNAP_BINS or "/flatpak/exports/" in d + "/":
            continue
        if os.path.isfile(exe) and os.access(exe, os.X_OK) \
                and not os.path.realpath(exe).startswith(("/snap/", "/var/lib/snapd/")):
            return [exe]
    return None


def flatpak_installed():
    """Flathub's Steam is installed: in the system's installation of Flatpak, the user's, or another the system
    names (/etc/flatpak/installations.d), as `flatpak info` finds it, without running it on every look."""
    data = os.environ.get("XDG_DATA_HOME")
    places = [os.environ.get("FLATPAK_SYSTEM_DIR") or "/var/lib/flatpak",
              os.environ.get("FLATPAK_USER_DIR") or os.path.join(data if data and data.startswith("/")
                                                                 else os.path.expanduser("~/.local/share"), "flatpak")]
    for conf in sorted(glob.glob(os.path.join(FLATPAK_INSTALLATIONS, "*.conf"))):
        try:
            with open(conf, encoding="utf-8", errors="replace") as f:
                places += [m.group(1).strip() for m in re.finditer(r"(?m)^\s*Path\s*=\s*(.+)$", f.read())]
        except OSError:
            pass
    return any(os.path.isdir(os.path.join(p, "app", STEAM_FLATPAK)) for p in places)


def process_running(name, proc="/proc"):
    """A process of that name runs: its comm, as pgrep -x reads it, or the name its program was started by (the
    last part of its first argument). The second is for an x86-64 program on an arm64 PC, run by an emulator (the
    Steam snap's FEX), whose processes all have the comm "exe"."""
    try:
        pids = [p for p in os.listdir(proc) if p.isdigit()]
    except OSError:
        return False
    for pid in pids:
        try:
            with open(os.path.join(proc, pid, "comm")) as f:
                if f.read().strip() == name:
                    return True
            with open(os.path.join(proc, pid, "cmdline"), "rb") as f:
                first = f.read().split(b"\0", 1)[0]
            if first and os.path.basename(first.decode("utf-8", "replace")) == name:
                return True
        except OSError:
            pass
    return False


def steam_running():
    return process_running(os.environ.get("LP_STEAM_PROCESS") or "steam")


def game_running(edition=None):
    """The game of EDITION runs: the Mac game's rs-rearmed, or Learn & Play's rs2014_lp (gamefiles.PROCESS's names,
    as on the Mac)."""
    return process_running(os.environ.get("RS_GAME_PROCESS") or (LP_PROCESS if edition == "learn-play" else PROGRAM))


def game_name(edition=None):
    return "RS Re-ARMed Learn & Play" if edition == "learn-play" else "RS Re-ARMed"


def spawn(argv, env=None):
    """ARGV started and left to itself, with ENV or this program's environment (Steam's program ends at once when Steam
    runs, and is Steam when not)."""
    try:
        child = subprocess.Popen(argv, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, stdin=subprocess.DEVNULL,
                                 start_new_session=True, env=env)
    except OSError:
        return False
    threading.Thread(target=child.wait, daemon=True).start()  # its end is taken when it comes
    return True


def steam_open(url=None, steam=None):
    """The Steam whose folder is STEAM (default: steam_argv's), opened or brought to the front, at url if one is
    given (Steam's own program hands it on); not while the Flatpak's restarts itself (steam_restarting)."""
    argv = steam_argv(steam)
    return bool(argv) and not steam_restarting() and spawn(argv + ([url] if url else []))


def steam_up():
    """A Steam is there or on its way: one of the three reads its pipe, or the Flatpak's sandbox runs (its Steam
    is restarting itself in it, after its first update, where no process is named steam for a while). A second start
    then would make a second Steam, in a sandbox of its own, which the first one's can't stop."""
    return any(s["reading"] for s in steams()) or flatpak_steam_running()


def steam_restarting():
    """The Flatpak's sandbox runs but no Steam reads its pipe: it is restarting itself (steam_up), and a start now
    would make a second one. (Where a Steam reads its pipe, its program hands a start on to it instead.)"""
    return not any(s["reading"] for s in steams()) and flatpak_steam_running()


def flatpak_steam_running():
    """Flathub's Steam runs in its sandbox (flatpak ps)."""
    flatpak = shutil.which("flatpak")
    if not flatpak:
        return False
    try:
        r = subprocess.run([flatpak, "ps", "--columns=application"], capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.SubprocessError):
        return False
    return STEAM_FLATPAK in r.stdout.split()


def steam_pipe(steam):
    """The pipe through which the Steam whose folder is STEAM is handed command lines: <its home>/.steam/steam.pipe.
    The Flatpak's and the snap's home is their own (steam_kind); the system's is ~ where its folder is one of its
    places (STEAM_SYSTEM: ~/.local/share/Steam, or what ~/.steam/steam or ~/.steam/root names, Debian's), wherever
    that is on disk, else the home whose .local/share/Steam it is. None for another folder, or where Steam's program
    is given."""
    if os.environ.get("RS_STEAM_EXE") or os.environ.get("LP_STEAM_EXE"):
        return None
    kind = steam_kind(steam)
    if kind in STEAM_HOMES:
        return os.path.join(os.path.expanduser(STEAM_HOMES[kind]), ".steam", "steam.pipe")
    real, tail = os.path.realpath(steam), os.sep + os.path.join(".local", "share", "Steam")
    if real in (os.path.realpath(os.path.expanduser(p)) for p in STEAM_SYSTEM):
        return os.path.expanduser("~/.steam/steam.pipe")
    if real.endswith(tail):
        return os.path.join(real[:-len(tail)], ".steam", "steam.pipe")
    return None


def pipe_read(pipe):
    """A Steam reads PIPE: it opens for writing without a wait (nothing is written; with no reader: ENXIO)."""
    if not pipe:
        return False
    try:
        fd = os.open(pipe, os.O_WRONLY | os.O_NONBLOCK)
    except OSError:
        return False
    try:
        return stat.S_ISFIFO(os.fstat(fd).st_mode)
    finally:
        os.close(fd)


def pipe_command(pipe, words):
    """WORDS, as Steam's own program forwards its command line to the Steam that runs (each word in single
    quotes, after the program's name, on a line), written into PIPE. False where no Steam reads it, or a word can't
    be put so."""
    if not pipe or any(c in w for w in words for c in "'\n"):
        return False
    try:
        fd = os.open(pipe, os.O_WRONLY | os.O_NONBLOCK)  # no Steam reading it: ENXIO, not a wait
    except OSError:
        return False
    try:
        if not stat.S_ISFIFO(os.fstat(fd).st_mode):
            return False
        line = " ".join("'%s'" % w for w in ["steam"] + list(words)) + "\n"
        return os.write(fd, line.encode()) == len(line.encode())
    except OSError:
        return False
    finally:
        os.close(fd)


def steam_command(steam, *words):
    """A console command for the Steam that is running (steam_commands)."""
    return steam_commands(steam, [words])


def steam_commands(steam, commands):
    """Console commands, each a list of words, for the Steam that is running, which runs them as its console would:
    written into its pipe (steam_pipe) in one line, as Steam's own program would hand them on. Each start of that
    program shows a window ("Starting Steam...") that takes the focus; so the program only where no Steam reads the
    pipe (it ends at once when Steam runs). Steam brings its own window to the front for each line, so the DLC go
    several to a line (gamefiles.DlcFetch). The log says which way the first went, and each time that changes."""
    words = [w for c in commands for w in ["+" + c[0]] + list(c[1:])]
    pipe = steam_pipe(steam)
    if pipe_command(pipe, words):
        route("[steam] Steam's console commands go through its pipe (%s)." % tilde(pipe))
        return True
    argv = steam_argv(steam)
    route("[steam] %s, so Steam's console commands go to its program: %s." % (
        "No Steam reads %s" % tilde(pipe) if pipe else "This Steam's pipe isn't used",
        " ".join(argv) if argv else "none, as Steam isn't installed"))
    return bool(argv) and spawn(argv + words)


_route = [None]


def route(line):
    """LINE on stdout (the setup's log), unless it is what was said last of the way the commands go."""
    if _route[0] != line:
        _route[0] = line
        sys.stdout.write(("\n" if sys.stdout.isatty() else "") + line + "\n")
        sys.stdout.flush()


def copy_text(text):
    """TEXT on the clipboard, where the desktop has a program for it."""
    for argv in (["wl-copy"], ["xclip", "-selection", "clipboard"], ["xsel", "--clipboard", "--input"]):
        if shutil.which(argv[0]):
            try:
                subprocess.run(argv, input=text.encode(), check=False, timeout=5, stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
                return True
            except (OSError, subprocess.SubprocessError):
                pass
    return False


def reflink(src, dst):
    """A clone of SRC at DST, as gamefiles.clonefile is on the Mac: True when DST is now one, False when the file
    system cannot make it (another one, or one without clones); other errors raise."""
    with open(src, "rb") as s:
        fd = os.open(dst, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o644)
        try:
            fcntl.ioctl(fd, FICLONE, s.fileno())
        except OSError as e:
            os.close(fd)
            os.unlink(dst)
            if e.errno in (errno.EXDEV, errno.ENOTSUP, errno.EOPNOTSUPP, errno.ENOSYS, errno.EINVAL, errno.ENOTTY,
                           errno.EBADF, errno.EPERM, errno.ETXTBSY):
                return False
            raise
        os.close(fd)
    shutil.copystat(src, dst)
    return True


# What the user is told at a step of Steam's, where the Mac's words (gamefiles.GUIDE) are the Mac's.
GUIDE = {
    "steam-missing": ("Install Steam",
                      "Steam isn't on this computer yet. Install it (your distribution has it, and so does Steam's "
                      "website), open it and sign in. The setup goes on by itself."),
    "steam-starting": ("Steam is starting",
                       "Steam is opening, and it may update itself first, which can take a few minutes. If it asks "
                       "you to sign in, use the account that owns %(game)s. The setup goes on by itself."),
    "sign-in": ("Sign in to Steam",
                "Steam is open but nobody is signed in. In Steam's window, sign in with the account that owns "
                "%(game)s. If Steam is in Offline Mode, open the Steam menu and choose Go Online…. The setup goes on "
                "by itself when you are signed in."),
    "steam-offline": ("Steam lost its connection",
                      "Steam isn't connected right now. Check that this computer is on the internet. Steam "
                      "reconnects by itself, and the setup goes on when it has."),
    "wrong-account-mac": ("This Steam account doesn't have the Mac game",
                          "Steam is signed in as %(name)s, and that account can't download the Mac version of "
                          "%(game)s. If the account has Learn & Play, stop the setup, choose Learn & Play under Game "
                          "and click Install (setup --learn-play from a terminal). If another account owns the game, "
                          "open the Steam menu in Steam, choose Change Account… and sign in with it. The setup then "
                          "goes on by itself."),
    "wrong-account": ("This Steam account doesn't have the game",
                      "Steam is signed in as %(name)s, and Steam says that account doesn't own %(game)s. In Steam, "
                      "open the Steam menu, choose Change Account…, and sign in with the account that owns it. Steam "
                      "restarts, and the setup goes on by itself."),
    "installing-game": ("Steam is installing the game",
                        "Steam is installing or updating %(game)s in its library. Nothing to do here: leave Steam "
                        "open. The setup goes on by itself when it is done."),
    "downloading": ("Steam is downloading the game",
                    "Nothing to do here: leave Steam open. Steam's own window doesn't show this download, only the "
                    "progress here does. If it is stopped, the next setup continues from where it was."),
    "downloading-dlc": ("Steam is downloading your DLC",
                        "Nothing to do here: leave Steam open. Its window can come to the front now and then, "
                        "which is normal. It doesn't show this download: only the progress here does."),
    "download-stalled": ("The download has stopped moving",
                         "Nothing has arrived for a while. Check that this computer is on the internet, and that "
                         "Steam is open and signed in. It goes on by itself when it can."),
    "download-failed": ("Steam couldn't download the game", "Steam says: %(why)s. The setup tries again by itself."),
    "paste": ("One step in Steam, please",
              "Steam didn't start the download by itself, so it needs your help once. Steam's console is open: click "
              "in the box at the bottom of the console window, paste or type this command, and press Enter. "
              "The command is: %(command)s"),
}
# On arm64 Steam's website has nothing that runs, as its client is x86-64: the guide says what to install.
GUIDE_ARM64 = {
    "steam-missing": ("Install Steam",
                      "Steam isn't on this computer yet. The install guide says how to get it on an arm64 PC. Install "
                      "it, open it and sign in. The setup goes on by itself."),
}


def guide_words():
    return GUIDE if runs_as_is() else {**GUIDE, **GUIDE_ARM64}


def the_tools():
    """gamefiles and decrypt, with Linux in the places where they say Mac. gamefiles' own functions find these by
    their names when they run; what its classes took as defaults when they were defined is set in the classes."""
    if not TOOLS:
        raise Failure("the project's tools (tools/play-native, tools/steamless) are not beside this program", 2)
    import decrypt
    import gamefiles
    if getattr(gamefiles, "linux", False):
        return gamefiles, decrypt
    gamefiles.linux = True
    gamefiles.clonefile = reflink
    gamefiles.steam_content_dirs = content_folders
    gamefiles.download_content_dir = lambda steam: content_folders(steam)[0]
    gamefiles.steam_exe = lambda steam: (steam_argv(steam) or [None])[0]
    gamefiles.steam_running = steam_running
    gamefiles.steam_open = steam_open
    gamefiles.steam_command = steam_command
    gamefiles.steam_commands = steam_commands
    gamefiles.running = game_running
    gamefiles.PROCESS["mac"] = PROGRAM
    gamefiles.GAME_MAC = GAME_NAME
    # Steam for Linux installs the Windows game: an install of it that Steam is busy with is not this game's.
    gamefiles.mac_game_pending = lambda steam: False
    gamefiles.GUIDE.update(guide_words())

    def open_console(self):
        copy_text(self.command)
        steam_open("steam://open/console", self.steam)
    gamefiles.DepotDownload.open_console = open_console

    mac_gate = gamefiles.SteamGate

    class SteamGate(mac_gate):
        """The Mac's, opening the Steam whose folder it watches, and not again while a Steam is there or on its
        way: one seen running within REOPEN, or one that steam_up finds (a Steam that restarts itself, as an update
        and the Flatpak's first start do, has no process named steam for a while)."""

        def __init__(self, steam, game, guide, **kw):
            opener = kw.pop("opener", None) or (lambda: steam_open(None, self.steam))
            state = kw.pop("state", None) or (lambda folder: gamefiles.steam_state(folder))
            self.seen_at = None

            def seen(folder):
                st = state(folder)
                if st.running:
                    self.seen_at = self.clock()
                return st

            def open_once():
                if (self.seen_at is not None and self.clock() - self.seen_at < self.REOPEN) or steam_up():
                    return
                opener()
            super().__init__(steam, game, guide, state=seen, opener=open_once, **kw)

    import rs_places
    mac_copier = gamefiles.Copier

    class Copier(mac_copier):
        def __init__(self, *a, **kw):
            kw.setdefault("clone", reflink)
            kw.setdefault("is_running", game_running)
            kw.setdefault("placement", rs_places.place)  # in the home folder, unless another place is asked for
            super().__init__(*a, **kw)

        def _clone_works(self, src_st, src):
            """Tried with a real file, once per device number, as on the Mac, but without the Mac's test that the
            two are one volume first: btrfs gives each subvolume its own number, and clones across them."""
            key = src_st.st_dev
            if key not in self._clone_ok:
                probe = os.path.join(self.dest, gamefiles.META, "probe" + gamefiles.TMP_SUFFIX)
                try:
                    if os.path.lexists(probe):
                        os.unlink(probe)
                    ok = self.clone(os.path.realpath(src), probe)
                except OSError:
                    ok = False
                finally:
                    if os.path.lexists(probe):
                        os.unlink(probe)
                self._clone_ok[key] = ok
            return self._clone_ok[key]

    gamefiles.SteamGate = SteamGate
    gamefiles.Copier = Copier
    gamefiles.missing_copy = rs_places.missing_copy
    return gamefiles, decrypt


# --- setup ---------------------------------------------------------------------------------------------------

def fetch_dlc(gamefiles, steam, home, lines, say, wait, edition=None):
    """The DLC the signed-in account owns, into Steam's downloads: the Mac archives are in each DLC's own depot,
    and Steam for Linux installs only the Windows ones. Never fails the setup: a refresh gets what is missing. WAIT:
    the seconds Steam has to start and sign in, as the Mac installer gives it: 120 at a setup, 30 at a refresh. A setup
    over one that has its DLC only looks for new ones, so it doesn't open a closed Steam for that, and doesn't wait
    longer than a refresh does. EDITION: Learn & Play's, in its own HOME. The window's Skip is SIGUSR1."""
    if os.environ.get("RS_DLC_FETCH", "1") == "0":
        return
    state = os.path.join(home, "dlc-fetched.json")
    if wait > 30 and (gamefiles.read_json(state) or {}).get("done"):
        if not gamefiles.steam_running():
            say("Steam is closed, so it wasn't asked for DLC you bought since the last time. Refresh Game Files gets "
                "it.")
            return
        wait = 30.0
    skipped = []
    try:  # (stays: a press that comes late must not end the setup)
        signal.signal(signal.SIGUSR1, lambda *_: skipped.append(True))
    except ValueError:  # (not the main thread: a test's)
        pass
    try:
        fetch = gamefiles.DlcFetch(steam, state, gamefiles.Progress(lines), gamefiles.Guide(lines), wait,
                                   game=gamefiles.GAME_LP if edition == "learn-play" else gamefiles.GAME_MAC)
        fetch.skip = lambda: bool(skipped)
        fetch.run()
    except (gamefiles.Failure, OSError) as e:
        say("note: the DLC was not downloaded (%s). `refresh` gets it later." % e)


def make_title_logo(home, say):
    """RS Re-ARMed's title logo, static.psarc.rearmed in the copy, made from the copy's own static.psarc
    (tools/loadscreen/logo.py: the tag is a picture beside it, and nothing but Python and openssl is needed). Each
    start links static.psarc to it (title_logo). Never fails a setup: without it the game shows its own logo."""
    game = os.path.join(home, "game")
    src, dst = os.path.join(game, "static.psarc.original"), os.path.join(game, "static.psarc.rearmed")
    if os.environ.get("RS_REARMED", "1") == "0" or os.path.isfile(dst) or not os.path.isfile(src):
        return
    try:
        import logo
        logo.build(src, dst)
        say("The title logo: made (%s)." % dst)
    except (Exception, SystemExit) as e:  # noqa: BLE001  (the archive's key not found exits, as the tools' own runs do)
        if os.path.exists(dst + ".part"):
            os.unlink(dst + ".part")
        say("note: the title logo was not made (%s). The game shows its own." % e)


def overlay_stamp():
    """What stands for the tool that makes the menu overlay (with players 3 and 4, its other file): their contents'
    hash."""
    import hashlib
    h = hashlib.sha256()
    try:
        for name in ("cache_overlay.py", "bank_players.py"):
            with open(os.path.join(TOOLS, "play-native", name), "rb") as f:
                h.update(f.read())
        return h.hexdigest()
    except (OSError, TypeError):
        return ""


def menu_overlay(home, made=False, edition="mac", players=False, older=False):
    """The copy's menu overlay (Update/patcharchives.psarc: the menus' added rows) is the work of this program's
    cache_overlay.py: a newer program, as a new AppImage is, makes it again at the first start, where the Mac
    installer's Build & Install would have. So does a start with a third and a fourth player switched on or off since it
    was made (PLAYERS: this start has them), as the Mac's launcher does. MADE: a setup or refresh has just made it.
    EDITION: the game's, whose copy is in HOME/game (Learn & Play's: its own home, learn-play/). OLDER: the program that
    starts now was built on this PC with an earlier version and could not be linked again: its overlay stays that
    version's, as the rows of this one have native halves the program lacks. Only players 3 and 4 switched off are
    taken out of it. Returns a note or None."""
    game = os.path.join(home, "game")
    path, stamp = os.path.join(game, ".rearmed", "overlay-tool"), overlay_stamp()
    if not stamp:
        return None
    note = None
    if not made:
        try:
            with open(path, encoding="utf-8", errors="replace") as f:
                same = f.read().strip() == stamp
        except OSError:
            same = False
        try:
            gamefiles, _ = the_tools()
            overlay = gamefiles.cache_overlay
            marked = overlay is not None and overlay.players_marked(game)
            if overlay is None or (same and marked == players) or (older and not (marked and not players)):
                return None
            if not same:
                starting(game_name(edition))
            names = overlay.make(game, edition, players)
            note = ("[menus] the menu overlay made again %s (%d files)"
                    % ("by this version" if not same else "%s players 3 and 4" % ("with" if players else "without"),
                       len(names)))
        except Exception as e:  # noqa: BLE001  (a cache it cannot read: the game runs without the overlay)
            return "[menus] the menu overlay was not made again: %s" % e
    with open(path, "w") as f:
        f.write(stamp + "\n")
    return note


def recorded_steam(home):
    """The Steam folder the copy in HOME was made with (its source.json), or None."""
    try:
        with open(os.path.join(home, "game", ".rearmed", "source.json"), encoding="utf-8") as f:
            return json.load(f).get("steam") or None
    except (OSError, ValueError, AttributeError):
        return None


def chosen_folder(home):
    """The game folder the player chose for the copy in HOME (its source.json), while it is there; None when the copy
    is from Steam's own folders, which a setup finds by itself."""
    try:
        with open(os.path.join(home, "game", ".rearmed", "source.json"), encoding="utf-8") as f:
            source = json.load(f).get("source")
    except (OSError, ValueError, AttributeError):
        return None
    if not isinstance(source, str) or not os.path.isdir(source):
        return None
    return None if re.search(r"/steamapps/(common|content)/", source) else source


def setup_steam(gamefiles, args, home, lines, say):
    """Steam's folder for the setup (steam_choice), said in its log. Where Steam is to download the Mac game and no
    Steam runs yet, the setup waits for one to be up and signed in first, opening the one chosen, and chooses again
    each round: the folder of a Steam not started yet may be one only its first start makes (Debian's), or another
    Steam may be the one that starts."""
    given = getattr(args, "steam", None)
    steam, why = steam_choice(given, recorded_steam(home))
    for line in describe_steams(steam, why):
        say(line)
    if given or os.environ.get("RS_STEAM_DIR") or args.game or args.no_download or why == RUNNING:
        return steam
    depot = gamefiles.mac_depot()
    if gamefiles.find_mac_game(steam) or (depot and depot.locate_default(steam).status == "ok"):
        return steam  # (nothing to download: the DLC's fetch opens Steam, and waits for it as long as the Mac's)
    gate = None

    def state(_):
        gate.steam = steam_folder(None, recorded_steam(home))  # (and its opener opens that one)
        return gamefiles.steam_state(gate.steam)
    guide = gamefiles.Guide(lines)
    gate = gamefiles.SteamGate(steam, gamefiles.GAME_MAC, guide, state=state)
    while not gate.ready():
        time.sleep(2.0)
    guide.clear()
    if gate.steam != steam:
        steam, why = steam_choice(None, recorded_steam(home))
        for line in describe_steams(steam, why):
            say(line)
    return steam


def setup(args, run_child=None):
    """The Mac game set up in the home. RUN_CHILD: on arm64, the build driver's run, for the tests (rs_mac.build)."""
    processor_check()
    openssl_check()
    home = home_folder(args.home)
    gamefiles, decrypt = the_tools()
    lines = args.progress_lines
    progress = gamefiles.Progress(lines)
    say = progress.say
    os.environ["RS_NATIVE_HOME"] = home  # (gamefiles.mac_home)
    own_ini = os.path.join(home, "game", "Rocksmith.ini")
    import rs_places
    rs_places.before_setup(home, getattr(args, "game_files", None))
    first = no_settings_yet(home, set_up(home), own_ini)
    for d in ("image", "steam", "logs"):
        os.makedirs(os.path.join(home, d), exist_ok=True)
    no_game(home)
    before = None
    if not runs_as_is():  # (arm64: the program is built here, by this build's part of it; said before Steam is asked)
        import rs_mac
        rs_mac.host_dir()
        before = rs_places.choose_build(home, getattr(args, "build_dir", None))
        rs_mac.intro(home, say, getattr(args, "delete_build", False))
    steam = setup_steam(gamefiles, args, home, lines, say)
    # 1. the Mac game: the folder given, else Steam's download of it, started here when it is not there
    try:
        game, origin = gamefiles.mac_game(steam, args.game, progress, gamefiles.Guide(lines),
                                          download=not args.no_download)
    except gamefiles.Failure as e:
        hint = ""
        if args.no_download and not args.game:
            depot = gamefiles.mac_depot()
            hint = ("\nSteam downloads it for an account that owns %s: run setup without --no-download, or enter "
                    "this in Steam's console (steam://open/console):\n\n    %s\n"
                    % (GAME_NAME, depot.command() if depot else "download_depot %d 221682" % APP))
        raise Failure(str(e) + hint, e.code or 1)
    say("The Mac game: %s" % game)
    # 2. its code, checked to be the build this program is for (where it isn't, what to do: not the Mac's Verify,
    # as Steam for Linux installs the Windows game)
    decrypt.REPAIR = ("Delete Steam's download of it, %s, and install again: Steam downloads it afresh" % game
                      if origin == "download" else
                      "Copy the Mac game's folder again from a Mac whose Steam has verified it, then try again")
    image = os.path.join(home, "image", IMAGE_NAME)
    code = decrypt.main(["--game", game, "--output", image])
    if code:
        raise Failure("the game's program in %s could not be used (see above)" % game, code)
    copy_bink(game, home)
    # 3. the DLC, then the copy, which takes the Mac archives from Steam's downloads
    dlc = []
    if origin == "folder" and not args.no_dlc and not gamefiles.depot_source(game):
        say(FOLDER_NO_DLC)
    if gamefiles.depot_source(game):
        if not args.no_dlc and not args.no_download:
            fetch_dlc(gamefiles, steam, home, lines, say, 120.0)
        dlc = gamefiles.steam_dlc_folders(steam)
    dest = os.path.join(home, "game")
    try:
        gamefiles.Copier("mac", game, dest, dlc, steam, gamefiles.Progress(lines)).run()
        gamefiles.key_from_image(dest, image, gamefiles.Progress(lines))  # the archives' key, for the menus' overlay
    except gamefiles.Failure as e:
        raise Failure(str(e), e.code or 1)
    make_title_logo(home, say)
    menu_overlay(home, made=True)
    if not runs_as_is():  # 4, 5 on arm64: the program built from the image, and installed beside it
        rs_mac.build(home, image, args, progress, run_child, before)
    if first:
        light_picture(home, os.path.join(dest, ".rearmed", "Rocksmith.ini"), own_ini, "[Renderer.MacOS]", say)
    say("RS Re-ARMed is set up in %s. Custom songs go in %s." % (home, os.path.join(dest, "dlc")))
    return 0


def refresh(args):
    openssl_check()
    home = home_folder(args.home)
    gamefiles, _ = the_tools()
    lines = args.progress_lines
    progress = gamefiles.Progress(lines)
    os.environ["RS_NATIVE_HOME"] = home
    dest = os.path.join(home, "game")
    import rs_places
    rs_places.before_setup(home, getattr(args, "game_files", None))
    if not os.path.isdir(os.path.join(dest, ".rearmed")):
        raise Failure("There is no copy of the game's files in %s yet: install it first (Install in the installer's "
                      "window, or setup)." % home, 3)
    no_game(home)
    rs_places.move(home, "mac", progress)
    path = os.path.join(dest, gamefiles.META, gamefiles.SOURCE_INFO)
    info = gamefiles.read_json(path) or {}
    if info.get("steam"):
        # The copy's Steam, unless another one is the Steam in use now (steam_choice): then that one's, recorded for
        # the refresh and the starts after it
        steam, why = steam_choice(getattr(args, "steam", None), info["steam"])
        for line in describe_steams(steam, why):
            progress.say(line)
        if os.path.realpath(steam) != os.path.realpath(info["steam"]):  # (not the same one, by another path)
            progress.say("The copy takes Steam's files from %s now, no longer from %s."
                         % (tilde(steam), tilde(info["steam"])))
            info["steam"] = steam
            gamefiles.write_json(path, info)
        if not args.no_dlc and gamefiles.depot_source(info.get("source") or ""):
            fetch_dlc(gamefiles, steam, home, lines, progress.say, 30.0)
    try:
        gamefiles.refresh(dest, progress)
    except gamefiles.Failure as e:
        raise Failure(str(e), e.code or 1)
    make_title_logo(home, progress.say)  # (a new static.psarc took the old one's logo with it: gamefiles)
    menu_overlay(home, made=True)
    return 0


# --- the start -----------------------------------------------------------------------------------------------

def read_env(path, keys=None):
    """KEY=VALUE lines, # a comment, the ends' whitespace ignored; the first of a key counts. KEYS: a pattern the
    keys have to match (others are left out)."""
    out = {}
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            for line in f:
                line = line.strip()
                if not line or line.startswith("#") or "=" not in line:
                    continue
                k, _, v = line.partition("=")
                k, v = k.strip(), v.strip()
                if k not in out and v and (keys is None or keys.match(k)):
                    out[k] = v
    except OSError:
        pass
    return out


STEAM_FACTS = re.compile(r"RS_STEAM_(?:DLC|OWNED|LANGUAGE|ID)\Z")


def steam_facts(path, env):
    """The Steam facts the copy recorded in PATH, its steam.env (the installed DLC, the first Rocksmith's DLC found
    owned, the language, the account), into ENV, each unless ENV has it already; the log line, as the Mac launcher's
    steam_facts writes it. Those four only, as there and in Learn & Play's lp_steam_env_apply: the file never chooses
    the Steam layer's mode, folder or library, or the network guard's mode, or keeps the stored credentials.
    RS_STEAM_OWNED is the one a value set by hand doesn't replace: its AppIDs are added to the copy's, so a test can
    make one more DLC count beside the ones found."""
    by_hand = env.get("RS_STEAM_OWNED") or ""
    ids = re.findall(r"[0-9]+", by_hand)  # the AppIDs set by hand: the numbers in it, however they are separated
    found, hand = 0, len(ids)
    for k, v in read_env(path, STEAM_FACTS).items():
        if k == "RS_STEAM_OWNED":
            if by_hand == "all":
                continue
            found, hand = len(re.findall(r"[0-9]+", v)), 0
            for i in ids:
                if ",%s," % i not in ",%s," % v:
                    v += "," + i
                    hand += 1
        elif env.get(k):
            continue
        env[k] = v
    if by_hand == "all":
        return "[steam] first Rocksmith DLC counted as owned: all (set by hand)"
    return ("[steam] first Rocksmith DLC counted as owned: %d (%d found by the copy, %d more set by hand)"
            % (found + hand, found, hand))


def offline_ini(text, latency=None):
    """The game's Rocksmith.ini with the keys the Mac launcher forces too: [Net] AutoLogin=0 and [Renderer.MacOS]
    DisableBrowser=1, and [Audio] LatencyBuffer when one is given (with_keys)."""
    forced = {"[Net]": ("AutoLogin", "0"), "[Renderer.MacOS]": ("DisableBrowser", "1")}
    if latency:
        forced["[Audio]"] = ("LatencyBuffer", str(latency))
    return with_keys(text, forced)


def latency_buffer(value):
    """RS_LATENCY_BUFFER's VALUE as the game's LatencyBuffer, 1 to 16; None for any other."""
    return value if re.match(r"([1-9]|1[0-6])$", value or "") else None


def with_keys(text, forced):
    """A Rocksmith.ini's TEXT with FORCED ({"[Section]": (key, value)}), in a file that lacks the key or its section as
    well. The game takes its defaults for every key a file lacks."""
    out, seen, section = [], set(), None
    for line in text.replace("\r", "").split("\n"):
        if line.startswith("["):
            section = line.strip()
        key = forced.get(section)
        if key and line.startswith(key[0] + "="):
            continue
        out.append(line)
        if line.strip() in forced and line.strip() not in seen:
            seen.add(line.strip())
            out.append("%s=%s" % forced[line.strip()])
    while out and not out[-1]:
        out.pop()
    for section, (k, v) in forced.items():
        if section not in seen:
            out += [section, "%s=%s" % (k, v)]
    return "\n".join(out) + "\n"


def ini_with(path, own, forced):
    """The Rocksmith.ini PATH with FORCED (with_keys) as OWN, its line ends and every other byte kept: written where
    that changes anything."""
    with open(path, encoding="utf-8", errors="surrogateescape", newline="") as f:
        text = f.read()
    new = with_keys(text, forced)
    if "\r\n" in text:  # (Windows' line ends, as Learn & Play writes them)
        new = new.replace("\n", "\r\n")
    if new != text:
        os.makedirs(os.path.dirname(own), exist_ok=True)
        with open(own + ".new", "w", encoding="utf-8", errors="surrogateescape", newline="") as f:
            f.write(new)
        os.replace(own + ".new", own)


def no_settings_yet(home, ready, own):
    """Before a setup of HOME's game: it is the first one, and nothing of it is the player's: not set up (READY), no
    options.env, and no Rocksmith.ini of the game's own (OWN)."""
    import rs_settings
    return not ready and not os.path.exists(rs_settings.options_file(home)) and not os.path.exists(own)


def light_picture(home, came, own, section, say):
    """The first setup on a Raspberry Pi (no_settings_yet), whose graphics are the limit there
    (docs/linux/details/PERFORMANCE.md, "A Raspberry Pi 5"): the game starts with its Low visual quality, in its
    own Rocksmith.ini, OWN, made from CAME, the one its files came with, unless that has another than the one the game
    ships; and with plain upscaling, in options.env. Both are the player's to change from then on. Never fails a
    setup."""
    import rs_settings
    if not rs_settings.raspberry_pi_graphics():
        return
    try:
        with open(came, encoding="utf-8", errors="replace") as f:
            shipped = re.search(r"^%s\s*$[^\[]*?^VisualQuality=1\s*$" % re.escape(section), f.read(), re.M)
        if shipped:
            ini_with(came, own, {section: ("VisualQuality", "0")})
        rs_settings.save_options(home, dict(rs_settings.read_options(home), RS_METAL_UPSCALE="0"))
    except OSError as e:
        say("note: the lower settings for a Raspberry Pi were not all set: %s" % e)
        return
    say("On a Raspberry Pi the game starts with low picture settings. The game's Visual Settings and the installer's "
        "Settings and switches change them.")


def write_ini(game, env):
    """What the game saved stays; the install's copy of the ini is only the start, and no file at all is one too."""
    path = os.path.join(game, "Rocksmith.ini")
    text = ""
    for p in (path, os.path.join(game, ".rearmed", "Rocksmith.ini")):
        try:
            with open(p, encoding="utf-8", errors="replace") as f:
                text = f.read()
            break
        except OSError:
            pass
    new = offline_ini(text, latency_buffer(env.get("RS_LATENCY_BUFFER")))
    if new != text or not os.path.exists(path):
        with open(path + ".new", "w", encoding="utf-8") as f:
            f.write(new)
        os.replace(path + ".new", path)


def game_frames(game, env):
    """The buffer the game asks of the sound system, in frames, as linux/darwin/dw_audio.c works it out: RS_AUDIO_FRAMES
    (kept within 32 and 4096), else 256, or the sound engine's smaller block (RS_WWISE_BLOCK); and at most half the
    game's ring, a block for each step of LatencyBuffer in the copy's Rocksmith.ini (as write_ini left it), or all of it
    where a smaller block is rendered as the output asks (RS_AUDIO_ONE_CALLBACK, on by itself then). None for
    RS_AUDIO_FRAMES=0, or another value that is not a number: the game's own, as it sets it."""
    value = env.get("RS_AUDIO_FRAMES", "")
    try:
        n = int(value) if value else -1
    except ValueError:
        return None
    if n == 0:
        return None
    block = {"1": 128, "128": 128, "64": 64, "32": 32}.get(env.get("RS_WWISE_BLOCK", ""), 256)
    asked = block < 256 and (env.get("RS_AUDIO_ONE_CALLBACK") or "1")[0] not in "0nNfF"
    step = block if asked else block // 2
    frames = block if n < 0 else min(max(n, 32), 4096)
    section = None
    try:
        with open(os.path.join(game, "Rocksmith.ini"), encoding="utf-8", errors="replace") as f:
            for line in f:
                line = line.strip()
                if line.startswith("["):
                    section = line
                elif section == "[Audio]" and line.startswith("LatencyBuffer="):
                    steps = line.partition("=")[2].strip()
                    if re.match(r"([1-9]|1[0-6])$", steps):
                        frames = min(frames, max(32, step * int(steps)))
                    break
    except OSError:
        pass
    return frames


def seed_saves(home, steam, log):
    """The first start: the offline saves begin as a copy of Steam's own (every account with Rocksmith saves),
    without `crd`, the stored Ubisoft sign-in, which never reaches the game. Steam's folder is never written."""
    for src in sorted(glob.glob(os.path.join(steam, "userdata", "*", str(APP), "remote"))):
        account = os.path.basename(os.path.dirname(os.path.dirname(src)))
        dst = os.path.join(home, "steam", account, str(APP), "remote")
        if os.path.isdir(dst) or not os.path.isdir(src):
            continue
        tmp = dst + ".tmp"
        shutil.rmtree(tmp, ignore_errors=True)
        shutil.copytree(src, tmp, ignore=shutil.ignore_patterns("crd"))
        os.rename(tmp, dst)
        log("seeded %s from %s (without crd)" % (dst, src))


def no_credentials(home):
    for d, _, files in os.walk(os.path.join(home, "steam")):
        if "crd" in files:
            os.unlink(os.path.join(d, "crd"))


def title_logo(game, env):
    """static.psarc is a link to one of the two copies: the one with RS Re-ARMed's title logo when it is there."""
    link = os.path.join(game, "static.psarc")
    if not os.path.isfile(os.path.join(game, "static.psarc.original")):
        return  # a copy without the pair: the game's own file is the file
    want = ("static.psarc.rearmed" if os.path.isfile(os.path.join(game, "static.psarc.rearmed"))
            and env.get("RS_REARMED", "1") != "0" else "static.psarc.original")
    if os.path.islink(link) and os.readlink(link) == want:
        return
    if os.path.lexists(link + ".new"):
        os.unlink(link + ".new")
    os.symlink(want, link + ".new")
    os.replace(link + ".new", link)


def processor_check(cpuinfo="/proc/cpuinfo"):
    """Failure when the processor lacks what the game's code uses (SSE3 and SSSE3: the Mac build's, run as it is);
    the program checks too (main.c), where its output is a log. An x86-64 processor's alone: on arm64 Linux each game
    is translated and built for the PC it runs on (runs_as_is)."""
    if not runs_as_is():
        return
    try:
        with open(cpuinfo, errors="replace") as f:
            flags = next((line.split(":", 1)[1].split() for line in f if line.startswith("flags")), None)
    except OSError:
        return
    if flags is not None and not {"pni", "ssse3"} <= set(flags):
        raise Failure("This computer's processor can't run the game: it lacks SSSE3. Intel processors have it from "
                      "the Core 2 on, AMD processors from the FX and the 2012 A-series on.")


def openssl_check():
    """Failure without the openssl program, with which the setup's tools read the game's archives: without it the
    custom songs' AppIDs, the title logo and the menus' overlay are left out, and nothing says so."""
    if not shutil.which("openssl"):
        raise Failure("The setup needs the openssl program, which isn't on this system. Install the openssl package "
                      "with your distribution's package manager, then try again.")


# The machine: the Mac game's x86-64 code runs as it is, so not on arm64 Linux ("aarch64": Linux's name for it; the
# Mac's is "arm64", where the setup's tests run as on x86-64), where the setup builds its program (rs_mac.py)
MACHINE = platform.machine()


def runs_as_is():
    """The Mac game's own code runs here (x86-64); on arm64 its program is built on the PC (rs_mac.py)."""
    return MACHINE != "aarch64"


def mac_game_here(home=None):
    """The Mac game can be set up and played here: on x86-64, and on arm64 where this build can build its program
    or has built it in HOME (rs_mac.offered). Where it can't, setup, refresh and run are Learn & Play's, the
    installer's window offers it alone, and the app's start is its (start_learn_play)."""
    if runs_as_is():
        return True
    import rs_mac
    return rs_mac.offered(home_folder(home))


def program():
    """rs-rearmed: $RS_REARMED_BIN, else a packaged build's (this file is in its usr/share/rs-rearmed, the program
    in its usr/lib/rs-rearmed), else the repository's build."""
    for p in (os.environ.get("RS_REARMED_BIN"), os.path.join(HERE, "..", "..", "lib", "rs-rearmed", PROGRAM),
              os.path.join(HERE, "..", "..", "build", "linux", PROGRAM)):
        if p and os.path.isfile(p) and os.access(p, os.X_OK):
            return os.path.abspath(p)
    raise Failure("rs-rearmed is not built (make -C linux all gl), and RS_REARMED_BIN does not name it", 2)


# --- the logs: the Mac's names in logs/, each run's file new and the one before kept ---------------------------

def fresh_log(name, previous):
    """logs/NAME started anew, open to write, with the run before's kept as logs/PREVIOUS (as the Mac's launcher and
    Learn & Play keep last-run.log)."""
    os.makedirs(os.path.dirname(name), exist_ok=True)
    try:
        os.replace(name, previous)
    except FileNotFoundError:
        pass
    # (appended to: the game and keep_output's helper may both write it)
    fd = os.open(name, os.O_WRONLY | os.O_CREAT | os.O_TRUNC | os.O_APPEND, 0o644)
    return os.fdopen(fd, "w", encoding="utf-8", errors="replace")


def installer_log(home, what):
    """logs/installer.log for a setup or a refresh (WHAT), the one before kept as previous-installer.log. It starts as
    the Mac installer's does: the version, the time, the folder."""
    logs = os.path.join(home, "logs")
    f = fresh_log(os.path.join(logs, "installer.log"), os.path.join(logs, "previous-installer.log"))
    f.write("RS Re-ARMed Installer v%s on Linux — %s, %s\nHome: %s\n\n"
            % (version(), what, time.strftime("%Y-%m-%d %H:%M:%S"), home))
    f.flush()
    return f


class _Both:
    """A stream's writes, into the log as well; the status line a terminal shows (the Mac tool's Progress, rewritten
    in place with a carriage return) is the terminal's alone."""

    def __init__(self, stream, log):
        self.stream, self.log, self.status = stream, log, False

    def write(self, s):
        if s.startswith("\r"):
            self.status = True
        elif not (self.status and s == "\n"):  # (the line end that ends a status line)
            self.log.write(s)
            self.log.flush()
            self.status = False
        else:
            self.status = False
        return self.stream.write(s)

    def __getattr__(self, name):  # flush, isatty, fileno: the stream's
        return getattr(self.stream, name)


class Logged:
    """A setup or a refresh that no window shows (a terminal's, or one whose output goes to a file): what it writes
    goes where it went and into installer.log too, and so does the error it ends with. A window that runs one
    (--progress-lines) writes the log itself."""

    def __init__(self, home, what):
        self.home, self.what = home, what

    def __enter__(self):
        self.log = installer_log(self.home, self.what)
        self.saved = sys.stdout, sys.stderr
        sys.stdout, sys.stderr = _Both(sys.stdout, self.log), _Both(sys.stderr, self.log)
        return self

    def __exit__(self, kind, e, tb):
        sys.stdout, sys.stderr = self.saved
        if isinstance(e, Failure):
            self.log.write("rs-rearmed: %s\n" % e)
        elif kind is KeyboardInterrupt:
            self.log.write("stopped: what is done is kept\n")
        elif e is not None:
            self.log.write("".join(traceback.format_exception(kind, e, tb)))
        self.log.close()
        return False


def write_all(fd, data):
    while data:
        data = data[os.write(fd, data):]


def write_now(fd, data):
    """DATA to FD as far as it takes it without waiting: what is left (b"" when all of it went)."""
    while data:
        try:
            data = data[os.write(fd, data):]
        except BlockingIOError:
            break
    return data


def never_waits(fd):
    """FD for copy_output to write to: a terminal or a pipe opened anew and set not to wait, so the setting is not
    the shell's, which shares the first opening; a file as it is, as a write there waits for no reader."""
    try:
        if stat.S_ISCHR(os.fstat(fd).st_mode) or stat.S_ISFIFO(os.fstat(fd).st_mode):
            return os.open("/proc/self/fd/%d" % fd, os.O_WRONLY | os.O_NONBLOCK | os.O_NOCTTY | os.O_CLOEXEC)
    except OSError:
        pass
    return fd


def keep_output(log, fds):
    """What the game writes to FDS (of 1 and 2, those that go somewhere: a terminal, a file, a pipe) goes there and
    into LOG as well. A helper (copy_output) copies it from a pipe until the game and all it started have closed it,
    which is when they end; the game keeps this process (its lock, its name). FDS that go to one place (a terminal)
    share one pipe, which keeps their order. False when the helper could not be started: the output is left as it
    was."""
    places = {}
    for fd in fds:
        st = os.fstat(fd)
        places.setdefault((st.st_dev, st.st_ino, st.st_rdev), []).append(fd)
    pipes = [os.pipe() + (group,) for group in places.values()]
    # The helper's stdin is the first pipe, copied to its stdout (where the first group went); a second pipe, if
    # any, is passed by its number and copied to its stderr (where the second went).
    first, second = pipes[0], pipes[1] if len(pipes) > 1 else None
    argv = [sys.executable, "-I", os.path.abspath(__file__), "--copy-output", log] + ([str(second[0])] if second else [])
    try:
        subprocess.Popen(argv, stdin=first[0], stdout=first[2][0], stderr=(second or first)[2][0],
                         pass_fds=(second[0],) if second else (), close_fds=True)
    except OSError:
        for r, w, _ in pipes:
            os.close(r)
            os.close(w)
        return False
    for r, w, group in pipes:
        for fd in group:
            os.dup2(w, fd)
        os.close(r)
        os.close(w)
    return True


def copy_output(argv):
    """keep_output's helper: rs_install.py --copy-output LOG [FD]. Its stdin to its stdout, FD (if given) to its
    stderr, each into LOG as well, until both are closed. ^C, a closed terminal or a session's end that stops the
    game does not stop it before the game has said its last. It never waits for a terminal or a pipe that is not
    reading (^S, a window that hangs): what they don't take is left out there, with a line saying so when they read
    again, and the log has all of it. So the game, whose sound threads write to the log too, never waits for one."""
    for s in (signal.SIGINT, signal.SIGQUIT, signal.SIGHUP, signal.SIGTERM):
        signal.signal(s, signal.SIG_IGN)
    log = os.open(argv[0], os.O_WRONLY | os.O_APPEND | os.O_CREAT, 0o644)
    copies = {0: never_waits(1)}
    if len(argv) > 1:
        copies[int(argv[1])] = never_waits(2)
    missed = {}
    while copies:
        for fd in select.select(list(copies), [], [])[0]:
            try:
                data = os.read(fd, 65536)
            except OSError:
                data = b""
            if not data:
                del copies[fd]
                continue
            try:
                write_all(log, data)
            except OSError:
                pass
            to = copies[fd]
            if to is not None:
                try:
                    if missed.get(to):
                        note = ("[rs-rearmed: %d bytes of the output not shown here: %s has them]\n"
                                % (missed[to], argv[0])).encode()
                        if write_now(to, note):
                            missed[to] += len(data)
                            continue
                        missed[to] = 0
                    left = write_now(to, data)
                    if left:
                        missed[to] = len(left)
                except OSError:
                    copies[fd] = None  # the terminal is gone: the log still takes it
    return 0


def lower_quantum(game, env, notes, run=subprocess.run, keep=None):
    """RS_AUDIO_MIN_QUANTUM=1 (Settings and switches): PipeWire's minimum buffer lowered to the game's for the run,
    where it is larger, and KEEP(lowered, was) started to put it back when the game ends (keep_quantum, for this process
    once it is the game's program). Nothing without the switch, PipeWire's pw-metadata, or a minimum above the game's
    buffer. What it did, or why not, in NOTES."""
    import rs_settings
    key = rs_settings.MIN_QUANTUM_KEY
    if env.get(key) != "1":
        return
    frames = game_frames(game, env)
    if frames is None:
        notes.append("[audio] %s=1, but RS_AUDIO_FRAMES=%s leaves the buffer to the game: PipeWire's minimum buffer is "
                     "left as it is" % (key, env.get("RS_AUDIO_FRAMES")))
        return
    was = rs_settings.min_quantum(run)
    if was is None:
        notes.append("[audio] %s=1, but PipeWire's settings were not found (pw-metadata): its minimum buffer is left as "
                     "it is" % key)
        return
    if was <= frames:
        notes.append("[audio] PipeWire's minimum buffer, %d frames, is no larger than the game's %d: left as it is (%s=1)"
                     % (was, frames, key))
        return
    if not rs_settings.set_min_quantum(frames, run):
        notes.append("[audio] PipeWire's minimum buffer could not be lowered from %d frames to the game's %d (%s=1)"
                     % (was, frames, key))
        return
    if not (keep or keep_quantum)(frames, was):
        rs_settings.set_min_quantum(was, run)
        notes.append("[audio] PipeWire's minimum buffer is left at %d frames: the helper that puts it back when the game "
                     "ends could not be started (%s=1)" % (was, key))
        return
    notes.append("[audio] PipeWire's minimum buffer lowered from %d frames to the game's %d until the game ends (%s=1)"
                 % (was, frames, key))


def keep_helper(what, *args):
    """This file's helper rs_install.py --restore-WHAT PID ARGS started for this process, which it waits on; whether it
    was. It writes to this process's output, which keep_output has taken to the log."""
    argv = [sys.executable, "-I", os.path.abspath(__file__), "--restore-" + what, str(os.getpid())]
    try:
        subprocess.Popen(argv + [str(a) for a in args], stdin=subprocess.DEVNULL, close_fds=True)
    except OSError:
        return False
    return True


def keep_quantum(lowered, was):
    """lower_quantum's helper (restore_quantum) started for this process; whether it was."""
    return keep_helper("quantum", lowered, was)


def wait_for_game(pid):
    """A helper's wait for PID, the game, to end. ^C, a closed terminal or a session's end that stops the game does not
    stop the helper first. Anything the helper loads it loads before: started from an AppImage (Steam starts one so, in
    Game Mode too), this file's folder is its mount, which goes when the game ends."""
    for s in (signal.SIGINT, signal.SIGQUIT, signal.SIGHUP, signal.SIGTERM):
        signal.signal(s, signal.SIG_IGN)
    try:
        fd = os.pidfd_open(pid)
    except (AttributeError, OSError):  # an older Python or kernel, or the game is gone already
        fd = None
    if fd is not None:
        select.select([fd], [], [])
    else:
        while os.getppid() == pid:  # started by the game's process: another parent once it has ended
            time.sleep(1)


def helper_says(out, line):
    """A helper's LINE to the game's output (its log), if that is still there."""
    try:
        os.write(out, (line + "\n").encode())
    except OSError:
        pass


def restore_quantum(argv, run=subprocess.run, out=2):
    """keep_quantum's helper: rs_install.py --restore-quantum PID LOWERED WAS. When PID (the game) has ended, PipeWire's
    minimum buffer back to WAS, unless it is no longer LOWERED (set again meanwhile, or PipeWire restarted)."""
    pid, lowered, was = (int(x) for x in argv[:3])
    import rs_settings  # before the wait
    wait_for_game(pid)
    if rs_settings.min_quantum(run) != lowered:
        return 0
    done = rs_settings.set_min_quantum(was, run)
    helper_says(out, "[audio] PipeWire's minimum buffer %s %d frames"
                % ("back to" if done else "could not be put back to", was))
    return 0


NVIDIA_DRIVER = "/proc/driver/nvidia/version"


def hud_settings(env, notes, nvidia=NVIDIA_DRIVER):
    """MangoHud's settings for the Performance overlay. With NVIDIA's driver, MangoHud reads the GPU's load, clocks and
    temperature (NVML) at each of its samples, which held the game's frame up there: the picture hitched once a second,
    and not without them. So, on NVIDIA's driver, MANGOHUD_CONFIG=read_cfg,gpu_stats=0: the player's own MangoHud.conf
    (read_cfg), without the GPU's readings. A MANGOHUD_CONFIG of the player's is left as it is; one set empty counts as
    not set, as everywhere in the start."""
    if not os.path.exists(nvidia):
        return
    if env.get("MANGOHUD_CONFIG"):
        notes.append("the performance overlay: MANGOHUD_CONFIG is set, so MangoHud reads the GPU as it says; with "
                     "NVIDIA's driver its readings can make the picture hitch once a second (gpu_stats=0 stops them)")
        return
    env["MANGOHUD_CONFIG"] = "read_cfg,gpu_stats=0"
    notes.append("the performance overlay without the GPU's readings, which make the picture hitch once a second with "
                 "NVIDIA's driver (MANGOHUD_CONFIG=read_cfg,gpu_stats=0)")


def with_hud(argv, env, notes, on=None):
    """ARGV, the game's program, in MangoHud when the Performance overlay is on (ON; by default RS_METAL_HUD=1 in ENV):
    on Linux MangoHud's, the desktops' usual one (frame rate, frame times, the processor's and the GPU's load), around
    the game. Its --dlsym: SDL opens EGL as the game runs. Both games' starts (Learn & Play's: rs_lp.run)."""
    if not (env.get("RS_METAL_HUD") == "1" if on is None else on):
        return argv
    hud = shutil.which("mangohud", path=env.get("PATH"))
    if not hud:
        notes.append("the performance overlay (RS_METAL_HUD=1) needs MangoHud, which is not installed here")
        return argv
    notes.append("the performance overlay: MangoHud (RS_METAL_HUD=1)")
    hud_settings(env, notes)
    return [hud, "--dlsym"] + argv


# The mark a run leaves in the home's logs folder while Wi-Fi power saving is off for it, which its helper takes away
# when it has switched power saving on again. steamos-manager keeps the state in NetworkManager's settings, so a run
# whose helper never ran (the machine lost power, the session was killed) leaves power saving off for good: the mark
# tells the next start that it was the game's doing.
WIFI_MARK = "wifi-power-save-off"


def wifi_mark(home):
    return os.path.join(home, "logs", WIFI_MARK)


def drop(path):
    try:
        os.remove(path)
    except OSError:
        pass


def either_running():
    return game_running() or game_running("learn-play")


def wifi_awake(env, notes, run=subprocess.run, keep=None, mark=None, running=either_running):
    """RS_WIFI_POWER_SAVE_OFF=1 (Settings and switches): Wi-Fi power saving off for the run, where it is on, MARK
    written, and KEEP(MARK) started to switch it on again when the game ends (keep_wifi, for this process once it is the
    game's program). Nothing without the switch, steamos-manager, or power saving on. Where MARK is there already, an
    earlier run switched power saving off and did not live to switch it on again: if it is still off, it is the game's
    to switch on (now, or when this run ends), unless a game runs (RUNNING(), another home's, or the home's other game:
    the two share the home's mark). What it did, or why not, in NOTES."""
    import rs_settings
    key = rs_settings.WIFI_KEY
    wanted = env.get(key) == "1"
    left = bool(mark) and os.path.exists(mark) and not running()
    if not wanted and not left:
        return
    was = rs_settings.wifi_power_save(run)
    if was is None:
        if wanted:
            notes.append("[audio] %s=1, but steamos-manager was not found: Wi-Fi power saving is left as it is" % key)
        return
    if left and was:  # switched on since, in Steam's settings or by hand
        drop(mark)
        left = False
    if not wanted:
        if not left:
            return
        if rs_settings.set_wifi_power_save(True, run):
            drop(mark)
            notes.append("[audio] Wi-Fi power saving was left off by an earlier run that ended before it could switch "
                         "it on again: on again")
        else:
            notes.append("[audio] Wi-Fi power saving was left off by an earlier run, and could not be switched on again")
        return
    if not was and not left:
        notes.append("[audio] Wi-Fi power saving is off already: left as it is (%s=1)" % key)
        return
    if was and not rs_settings.set_wifi_power_save(False, run):
        notes.append("[audio] Wi-Fi power saving could not be switched off (%s=1)" % key)
        return
    if mark:
        try:
            with open(mark, "w", encoding="utf-8") as f:
                f.write("%d\n" % os.getpid())  # the game's, once this process is its program
        except OSError:
            pass
    if not (keep or keep_wifi)(mark):
        rs_settings.set_wifi_power_save(True, run)
        if mark:
            drop(mark)
        notes.append("[audio] Wi-Fi power saving is left on: the helper that switches it on again when the game ends "
                     "could not be started (%s=1)" % key)
        return
    notes.append("[audio] Wi-Fi power saving %s until the game ends (%s=1)"
                 % ("was left off by an earlier run: off" if left else "off", key))


def keep_wifi(mark=None):
    """wifi_awake's helper (restore_wifi) started for this process; whether it was."""
    return keep_helper("wifi", *([mark] if mark else []))


def restore_wifi(argv, run=subprocess.run, out=2):
    """keep_wifi's helper: rs_install.py --restore-wifi PID [MARK]. When PID (the game) has ended, Wi-Fi power saving on
    again, unless it is on already (switched on meanwhile, in Steam's settings or by hand), and MARK taken away once
    power saving is on."""
    pid = int(argv[0])
    mark = argv[1] if len(argv) > 1 else None
    import rs_settings  # before the wait
    wait_for_game(pid)
    now = rs_settings.wifi_power_save(run)
    done = now is False and rs_settings.set_wifi_power_save(True, run)
    if mark and (now or done):
        drop(mark)
    if now is False:
        helper_says(out, "[audio] Wi-Fi power saving %s" % ("on again" if done else "could not be switched on again"))
    return 0


def goes_nowhere(fd):
    """Output on fd is lost or is not ours to fill: closed, /dev/null, or a socket (a desktop's journal)."""
    try:
        st = os.fstat(fd)
    except OSError:
        return True
    if stat.S_ISSOCK(st.st_mode):
        return True
    try:
        null = os.stat("/dev/null")
    except OSError:
        return False
    return stat.S_ISCHR(st.st_mode) and st.st_rdev == null.st_rdev


def copy_bink(game, home):
    """RAD's Bink library, the game's libBink2Macx64.dylib, from the Mac game's folder into image/, where rs-rearmed
    finds it with RS_NATIVE_BINK=0. Nothing else needs it: the videos are played by libRSBink.so."""
    src = os.path.join(game, os.path.dirname(GAME_BINARY), BINK_LIBRARY)
    dest = os.path.join(home, "image", BINK_LIBRARY)
    if os.path.isfile(src):
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        shutil.copyfile(src, dest + ".part")
        os.replace(dest + ".part", dest)


def must_be_set_up(home):
    """A Failure that says what is missing where the game can't be started from HOME yet."""
    import rs_places
    rs_places.check(home)
    game = os.path.join(home, "game")
    if not set_up(home):
        if files_set_up(home):  # (arm64: the copy made, the program not built)
            raise Failure("The game isn't built on this PC yet (a setup was stopped). Install again (Install in "
                          "the installer's window, or setup): what is done is kept.", 3)
        if os.path.isdir(os.path.join(game, ".rearmed")) and not os.path.isfile(os.path.join(game, ".rearmed", "manifest.json")):
            raise Failure("The copy of the game's files is incomplete (a setup or refresh was stopped). Install "
                          "again (Install in the installer's window, or setup): what is copied is kept.", 3)
        raise Failure("RS Re-ARMed has no copy of the game's files in %s yet: install it first (Install in the "
                      "installer's window, or setup)." % home, 3)


def huge_heap(env):
    """The Mac game's memory is glibc's heap. It is asked for on huge pages, where the system has them for a program that
    asks, as the program asks for its image's (rs_huge_page, linux/compat/compat.c). glibc reads this before the program
    runs. With pages of more than 4 KB a huge one is 32 MB or more, so not there. RS_HUGE_PAGES=0 turns both off, and a
    GLIBC_TUNABLES with an answer of its own stays."""
    now = env.get("GLIBC_TUNABLES", "")
    if not env.get("RS_HUGE_PAGES", "").startswith("0") and "glibc.malloc.hugetlb=" not in now and os.sysconf("SC_PAGE_SIZE") == 4096:
        env["GLIBC_TUNABLES"] = ":".join(filter(None, (now, "glibc.malloc.hugetlb=1")))


def prepare(home, steam, base=None):
    """Everything a start does before the game's program is run; the environment for it."""
    must_be_set_up(home)
    game = os.path.join(home, "game")
    env = dict(os.environ if base is None else base)
    # settings.env and options.env (rs_settings.py), then what the copy recorded (the DLC the account owns, the
    # language, the account; steam_facts): each for a key the environment does not have already, but the first
    # Rocksmith's DLC set by hand go beside the copy's.
    import rs_settings
    env, notes = rs_settings.start_environment(home, env)
    # Steady latency for USB audio: with WirePlumber's rule in place, the render in the output's callback unless that
    # is set either way (through an interface on Pro Audio the two together are a period sooner; PERFORMANCE.md); set
    # empty, it is not set
    if env.get(rs_settings.USB_RULE_KEY) == "1":
        if not rs_settings.usb_rule_installed(env):
            notes.append("[options] %s=1, but WirePlumber's rule is not in %s: save Settings and switches again"
                         % (rs_settings.USB_RULE_KEY, rs_settings.usb_rule_path(env)))
        elif not env.get("RS_AUDIO_ONE_CALLBACK"):
            env["RS_AUDIO_ONE_CALLBACK"] = "1"
            notes.append("[options] RS_AUDIO_ONE_CALLBACK=1, with %s" % rs_settings.USB_RULE_KEY)
    notes.append(steam_facts(os.path.join(game, ".rearmed", "steam.env"), env))
    env["RS_NATIVE_HOME"] = home
    env["RS_STEAM_DIR"] = steam  # (the Steam layer's folder: the account's name, its saves, the library)
    if not env.get("RS_STEAM_DATA_DIR"):  # (set empty: not set)
        env["RS_STEAM_DATA_DIR"] = os.path.join(home, "steam")
    os.makedirs(os.path.join(home, "logs"), exist_ok=True)
    os.makedirs(os.path.join(home, "steam"), exist_ok=True)

    def seed_log(line):
        with open(os.path.join(home, "logs", "seed.log"), "a", encoding="utf-8") as f:
            f.write(line + "\n")
    if env.get("RS_NATIVE_SEED", "1") != "0":
        try:
            seed_saves(home, steam, seed_log)
        except OSError as e:
            notes.append("[saves] Steam's saves were not copied: %s" % e)
    no_credentials(home)
    players = env.get("RS_MODS_PLAYERS", "") in ("", "3", "4")  # (4 when not set, as mods_shared.h has it)
    older = False
    if not runs_as_is() and not os.environ.get("RS_REARMED_BIN"):
        import rs_mac  # (arm64: the program built here, linked again first when the AppImage is another version)
        older = not rs_mac.before_start(home, notes)
    note = menu_overlay(home, players=players, older=older)
    if note:
        notes.append(note)
    if players and not os.path.isfile(os.path.join(game, "Update", "game_split.psarc")):
        env["RS_MODS_PLAYERS"] = "2"
        notes.append("[menus] no files of players 3 and 4 in the copy: the game is for two players")
    title_logo(game, env)
    write_ini(game, env)
    huge_heap(env)
    return env, notes


def run_log(logs, name="RS Re-ARMed"):
    """The game's output in LOGS/last-run.log, after a line with NAME, the version and the time, the run before's
    kept as previous-run.log: all of it where it would go nowhere (a start from the desktop), and a copy of what goes
    to a terminal or a file. Both games' starts (Learn & Play's: rs_lp.run), just before the game."""
    last = os.path.join(logs, "last-run.log")
    with fresh_log(last, os.path.join(logs, "previous-run.log")) as log:
        log.write("%s v%s on Linux — %s\n" % (name, version(), time.strftime("%Y-%m-%d %H:%M:%S")))
        log.flush()
        for fd in (1, 2):
            if goes_nowhere(fd):
                os.dup2(log.fileno(), fd)
        shown = [fd for fd in (1, 2) if not os.path.samestat(os.fstat(fd), os.fstat(log.fileno()))]
        if shown:
            keep_output(last, shown)


RUNNING_LOCK = "running.lock"  # in logs/: the start's, then the game's (one_game)
SETUP_LOCK = "setup.lock"  # in logs/: a setup's or a refresh's (one_setup)


def running_lock(home, name=RUNNING_LOCK):
    """HOME's logs/running.lock (NAME), taken: its file descriptor; None where nothing can be (a file system without
    locks, a folder that can't be written). BlockingIOError when a start or a game has it."""
    logs = os.path.join(home, "logs")
    try:
        os.makedirs(logs, exist_ok=True)
        lock = os.open(os.path.join(logs, name), os.O_RDWR | os.O_CREAT, 0o644)
    except OSError:
        return None
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        return lock
    except OSError as e:
        os.close(lock)
        if e.errno in (errno.EWOULDBLOCK, errno.EACCES):  # (EACCES: some network file systems)
            raise BlockingIOError(e.errno, e.strerror)
        return None


@contextlib.contextmanager
def one_game(home, edition=None, by_name=False, setup=False):
    """One game at a time in HOME (Learn & Play's: its learn-play/), from the first thing its start does: a start holds
    running_lock while this block runs, before it links the program again or makes the menus' overlay, and the game it
    becomes there keeps it (execve does; nothing else a start runs gets it, as subprocess closes what it isn't given).
    It goes when they end, however they end. A Failure when another start or game has it, or, with BY_NAME or where
    there are no locks, when a game of EDITION runs (game_running: a version without the lock, another home's). SETUP:
    no_game's."""
    name = game_name(edition)
    try:
        lock = running_lock(home)
    except BlockingIOError:
        raise Failure("%s is running, or still starting: quit the game first." % name if setup else
                      "%s is already running, or still starting. Give it a moment." % name)
    try:
        if (by_name or lock is None) and game_running(edition):
            raise Failure("%s is running: quit the game first." % name if setup else "%s is already running." % name)
        if lock is not None:
            os.set_inheritable(lock, True)
        yield
    finally:
        if lock is not None:
            os.close(lock)


def no_game(home, edition=None):
    """A Failure for a setup or a refresh while a start or a game is there (one_game)."""
    with one_game(home, edition, by_name=True, setup=True):
        pass


@contextlib.contextmanager
def one_setup(home):
    """One setup or refresh at a time in HOME (Learn & Play's: its learn-play/), as two would write the same files: a
    Failure when another has it."""
    try:
        lock = running_lock(home, SETUP_LOCK)
    except BlockingIOError:
        raise Failure("Another setup or refresh is running in %s. Wait until it has ended, or stop it." % home)
    try:
        yield
    finally:
        if lock is not None:
            os.close(lock)


def no_setup(home):
    """A Failure while another setup or refresh has HOME (one_setup): asked by a window before it starts installer.log
    anew, as the one there is that setup's. The setup it then runs takes the lock itself."""
    with one_setup(home):
        pass


def run(args):
    processor_check()
    home = home_folder(args.home)
    must_be_set_up(home)
    import rs_mods
    if rs_mods.told_too_old(home):
        return installer(args)
    with one_game(home):
        start_game(args, home)


def start_game(args, home):
    """run(), once no other start or game is there: this process becomes the game."""
    steam, why = steam_choice(getattr(args, "steam", None), recorded_steam(home))
    game, image = os.path.join(home, "game"), os.path.join(home, "image", IMAGE_NAME)
    exe = program() if runs_as_is() else None
    env, notes = prepare(home, steam)
    if exe is None:  # arm64: the program built here
        import rs_mac
        exe = rs_mac.program(home)
    import rs_shaders
    note = rs_shaders.before_start(env, home, "mac", image, game, os.path.dirname(program()) if runs_as_is() else None,
                                   lambda: starting(game_name()))
    if note:
        notes.append(note)
    import rs_cards
    rs_cards.before_start(env, notes)
    notes.insert(0, "[steam] Steam's folder: %s (%s; %s)" % (tilde(steam), STEAM_NAMES[steam_kind(steam)], why))
    run_log(os.path.join(home, "logs"))
    argv = with_hud([exe, "--image", image, "--run", game] + list(args.rest), env, notes)
    lower_quantum(game, env, notes)
    wifi_awake(env, notes, mark=wifi_mark(home))
    for line in notes:
        os.write(2, (line + "\n").encode())
    os.execve(argv[0], argv, env)


def hdr_test(args, out=sys.stdout):
    """The HDR test picture, in the game's own window and last pass (rs-rearmed --hdr-test): its arrow keys set how bright
    white and the peak are, and Enter writes both into options.env, the Mac game's and Learn & Play's, where each is set
    up. HDR itself stays as Settings and switches has it."""
    import rs_lp
    import rs_settings
    home = home_folder(args.home)
    homes = [h for h in (home, rs_lp.home_of(home)) if os.path.isdir(h)]
    if runs_as_is():
        exe = program()
    else:
        import rs_mac
        exe = rs_mac.program(home)
        if not os.path.isfile(exe):
            raise Failure("The HDR test picture is the Mac game's program's, which isn't built here yet: install the Mac "
                          "game first.")
    values = {}
    for h in reversed(homes):
        values.update(rs_settings.read_options(h))
    env = dict(os.environ)
    for key in ("RS_HDR", "RS_HDR_WHITE", "RS_HDR_PEAK"):
        if values.get(key) and not env.get(key):
            env[key] = values[key]
    import rs_cards
    rs_cards.before_start(env, [], values.get(rs_cards.KEY))
    with tempfile.TemporaryDirectory(prefix="rs-hdr-") as d:
        path = os.path.join(d, "set")
        status = subprocess.run([exe, "--hdr-test", "--hdr-save", path], env=env).returncode
        try:
            with open(path, encoding="utf-8") as f:
                lines = f.read().split()
        except OSError:  # (left without Enter)
            lines = []
    if not lines:
        return status
    new = dict(line.split("=", 1) for line in lines)
    for h in homes:
        options = rs_settings.read_options(h)
        options.update(new)
        rs_settings.save_options(h, options)
        out.write("saved in %s\n" % tilde(rs_settings.options_file(h)))
    if not homes:
        out.write("RS Re-ARMed isn't set up yet, so nothing was saved: %s\n" % ", ".join(lines))
    if values.get("RS_HDR") not in ("auto", "glow"):
        out.write("HDR is off in Settings and switches: choose Auto HDR or Real glow there.\n")
    return status


def mac_status(home, out):
    game = os.path.join(home, "game")
    out.write("the game's copy: %s\n" % ("complete" if os.path.isfile(os.path.join(game, ".rearmed", "manifest.json"))
                                         else "not made"))
    out.write("the game's code: %s\n" % ("decrypted" if os.path.isfile(os.path.join(home, "image", IMAGE_NAME))
                                         else "not made"))
    if not runs_as_is():
        import rs_mac
        rs_mac.status(home, out)
    try:
        songs = len([n for n in os.listdir(os.path.join(game, "dlc")) if n.endswith("_m.psarc")])
    except OSError:
        songs = 0
    out.write("song archives in game/dlc: %d\n" % songs)


def status(args, out=sys.stdout):
    home = home_folder(args.home)
    steam, why = steam_choice(getattr(args, "steam", None), recorded_steam(home))
    out.write("home: %s\n" % home)
    mac = mac_game_here(home)  # (an arm64 AppImage with Learn & Play alone has nothing to say of it)
    if mac:
        mac_status(home, out)
    for line in describe_steams(steam, why):
        out.write(line + "\n")
    if mac:
        found = [d for d in (os.path.join(c, "app_%d" % APP, "depot_221682") for c in content_folders(steam))
                 if os.path.isfile(os.path.join(d, GAME_BINARY))]
        out.write("Steam's download of the Mac game: %s\n" % (found[0] if found else "not there"))
    import rs_lp
    rs_lp.status(home, out)
    return 0


# --- a newer release, told -----------------------------------------------------------------------------------
# The installer's window asks GitHub for the newest release at each start, as the Mac installer does (latestRelease
# in tools/installer/RSReARMedInstaller.swift), and offers it; the game asks nothing. RS_UPDATE_URL: another answer to
# that question (a test's, a file: address too); the AppImage it names is checked against UPDATE_KEY all the same.
RELEASES_URL = "https://api.github.com/repos/bbelgg/rs-rearmed/releases/latest"
PROJECT_URL = "https://github.com/bbelgg/rs-rearmed"
# Whose signature a newer AppImage has to carry before this one is replaced with it: the public half of the maintainer's
# key, the Mac installer's updatePublicKey (test_rs_install.py holds the two together).
UPDATE_KEY = "PquA+2nIGSvLrGRK4l8NFAaYxfXMTSZ6nUdvVJdJQgc="

# A newer release: its version, its page, what it says of itself, and the addresses of its AppImage for this machine and
# of that file's signature ("": it has none this one could check)
Release = collections.namedtuple("Release", "version page notes appimage signature", defaults=("", "", ""))


def version_is_newer(a, b):
    """Is version A newer than B, number by number ("1.23.0" against "1.22.0"; a missing number counts as 0, a part
    that isn't a number is left out)?"""
    x, y = ([int(p) for p in v.split(".") if p.isdigit()] for v in (a, b))
    n = max(len(x), len(y))
    return x + [0] * (n - len(x)) > y + [0] * (n - len(y))


def latest_release(timeout=10, limit=4 << 20):
    """The newest release when it is newer than this build (Release), else None, whatever went wrong. The page and the
    files are the project's own (a test's answer may name any)."""
    import http.client
    import urllib.request
    test = os.environ.get("RS_UPDATE_URL")
    try:
        ask = urllib.request.Request(test or RELEASES_URL, headers={"Accept": "application/vnd.github+json"})
        with urllib.request.urlopen(ask, timeout=timeout) as answer:
            if getattr(answer, "status", None) not in (None, 200):  # (a file's has none)
                return None
            data = answer.read(limit + 1)
        release = json.loads(data) if len(data) <= limit else None
    except (OSError, ValueError, http.client.HTTPException):
        return None
    tag = release.get("tag_name") if isinstance(release, dict) else None
    page = release.get("html_url") if isinstance(release, dict) else None
    if not isinstance(tag, str) or not isinstance(page, str):
        return None
    newest = tag[1:] if tag.startswith("v") else tag
    if not version_is_newer(newest, version(build=False)):
        return None

    def ours(url):
        return bool(test) or url.startswith(PROJECT_URL + "/releases/")
    files = {}
    assets = release.get("assets")
    for a in assets if isinstance(assets, list) else []:
        name, url = (a.get("name"), a.get("browser_download_url")) if isinstance(a, dict) else (None, None)
        if isinstance(name, str) and isinstance(url, str) and ours(url):
            files[name] = url
    name = "RS_Re-ARMed-%s-%s.AppImage" % (newest, MACHINE)
    both = (files[name], files[name + ".sig"]) if name in files and name + ".sig" in files else ("", "")
    notes = release.get("body")
    return Release(newest, page if ours(page) else PROJECT_URL + "/releases", notes if isinstance(notes, str) else "",
                   *both)


def update_blocked():
    """Why this copy can't be replaced with a newer one ("" when it can): the release's page is the way then."""
    appimage = os.environ.get("APPIMAGE")
    if not appimage or not os.path.isfile(appimage):
        return "This copy doesn't run from an AppImage."
    if not os.access(os.path.dirname(os.path.realpath(appimage)), os.W_OK):
        return "This AppImage is in a folder that can't be written to."
    if not shutil.which("openssl"):
        return "Checking a download needs the openssl program, which isn't on this system."
    return ""


def signature_is_good(path, signature, key=None):
    """SIGNATURE (a .sig file's bytes) is KEY's (UPDATE_KEY) of the file PATH: Ed25519, by OpenSSL 3, as the release's
    scripts check it (tools/release/lib.sh, rel_signed). Anything that goes wrong is no."""
    try:
        sig = base64.b64decode(signature.strip(), validate=True)
        raw = base64.b64decode(key or UPDATE_KEY, validate=True)
    except ValueError:
        return False
    if len(sig) != 64 or len(raw) != 32:
        return False
    with tempfile.TemporaryDirectory(prefix="rs-rearmed-") as d:
        public, given = os.path.join(d, "key.der"), os.path.join(d, "sig")
        with open(public, "wb") as f:
            f.write(bytes.fromhex("302a300506032b6570032100") + raw)  # (the DER of an Ed25519 public key)
        with open(given, "wb") as f:
            f.write(sig)
        try:
            return subprocess.run(["openssl", "pkeyutl", "-verify", "-pubin", "-inkey", public, "-keyform", "DER",
                                   "-rawin", "-in", path, "-sigfile", given], stdin=subprocess.DEVNULL,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60).returncode == 0
        except (OSError, subprocess.SubprocessError):
            return False


def appimage_version(path):
    """The version an AppImage says it is, read from its own files; None when it can't be read here. It runs the
    AppImage's own unpacker: only for one whose signature is good."""
    with tempfile.TemporaryDirectory(prefix="rs-rearmed-") as d:
        try:
            subprocess.run([path, "--appimage-extract", "usr/share/rs-rearmed/VERSION"], cwd=d, timeout=60, check=True,
                           stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            with open(os.path.join(d, "squashfs-root", "usr", "share", "rs-rearmed", "VERSION"), encoding="utf-8") as f:
                return f.readline().strip()
        except (OSError, ValueError, subprocess.SubprocessError):
            return None


def fetch(url, limit, timeout=60):
    """What is at URL, whole; a Failure when it can't be had or is larger than LIMIT."""
    import http.client
    import urllib.request
    try:
        with urllib.request.urlopen(url, timeout=timeout) as answer:
            data = answer.read(limit + 1)
    except (OSError, ValueError, http.client.HTTPException) as e:
        raise Failure("The download failed (%s). Check that this computer is on the internet." % e)
    if len(data) > limit:
        raise Failure("The download is larger than an AppImage of RS Re-ARMed.")
    return data


def install_update(release):
    """The AppImage this window runs from replaced with RELEASE's: downloaded beside it, its signature checked before
    anything of it runs, then its version, as the signature says whose it is and not which. Returns its path. After a
    Failure this copy is as it was. The file keeps its name: menus, Steam and scripts may start it by it."""
    why = update_blocked()
    if why:
        raise Failure(why)
    if not release.appimage or not release.signature:
        raise Failure("Version %s has no signed AppImage on its page." % release.version)
    path = os.path.realpath(os.environ["APPIMAGE"])
    data, signature = fetch(release.appimage, 128 << 20), fetch(release.signature, 4096)
    new = path + ".update"
    try:
        if os.path.lexists(new):  # (an update that was cut off)
            os.unlink(new)
        with open(os.open(new, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        if not signature_is_good(new, signature):
            raise Failure("What was downloaded doesn't carry RS Re-ARMed's signature. Nothing of it was run.")
        os.chmod(new, 0o755)
        if appimage_version(new) != release.version:
            raise Failure("What was downloaded is not version %s of RS Re-ARMed for this computer." % release.version)
        os.replace(new, path)
    except OSError as e:
        raise Failure("The new AppImage could not be put in place: %s" % e)
    finally:
        if os.path.lexists(new):
            os.unlink(new)
    return path


def open_updated(path, home, steam=None):
    """The AppImage that replaced this one, opened as its window. A download is opened as such, which makes the
    applications menu's copy its version too (start, renew_menu)."""
    argv = [path, "--home", home] + (["--steam", steam] if steam else [])
    return spawn(argv + ([] if opened_download(home) else ["installer"]),
                 dict(os.environ, RS_UPDATED_FROM=version(False)))


# --- the applications menu -----------------------------------------------------------------------------------

def desktop_quote(arg):
    """ARG as one argument of a desktop entry's Exec line."""
    return '"%s"' % "".join("\\" + c if c in '"`$\\' else c for c in arg).replace("%", "%%")


def hybrid_laptop(sysfs="/sys"):
    """A laptop with more than one graphics card: built-in graphics drive its screen and a dedicated card is there
    for games. Then the menu's entry asks the desktop to start the game on the card that is not its default
    (PrefersNonDefaultGPU), the dedicated one. Not on a desktop computer, whose default card is the one its monitor
    is on: with two dedicated cards, the hint would send the game to the other one, and every frame across to the
    first. A laptop is a computer with a battery of its own (a mouse's or a controller's is a device's)."""
    gpus = set()
    for card in glob.glob(os.path.join(sysfs, "class", "drm", "card[0-9]*")):
        if "-" in os.path.basename(card):  # (card1-HDMI-A-1: a connector)
            continue
        try:
            with open(os.path.join(card, "device", "class"), encoding="ascii") as f:
                if f.read().strip().startswith("0x03"):  # (a display controller)
                    gpus.add(os.path.realpath(os.path.join(card, "device")))
        except OSError:
            continue
    battery = False
    for supply in glob.glob(os.path.join(sysfs, "class", "power_supply", "*")):
        def word(name):
            try:
                with open(os.path.join(supply, name), encoding="ascii") as f:
                    return f.read().strip()
            except OSError:
                return ""
        battery |= word("type") == "Battery" and word("scope") != "Device"
    return battery and len(gpus) > 1


def menu_command(home):
    """What an entry in the desktop's applications menu runs, with the icon put in XDG's data folder: started from an
    AppImage, a copy of it is kept in the home folder (app/) and the entry starts that, so the download can be moved or
    deleted. Returns (the command, XDG's data folder); each game's entry is its own (menu_entry, rs_lp.menu_entry)."""
    data = data_folder()
    appimage = os.environ.get("APPIMAGE")
    if appimage and os.path.isfile(appimage):
        keep = kept_app(home)
        os.makedirs(os.path.dirname(keep), exist_ok=True)
        if not (os.path.exists(keep) and filecmp.cmp(appimage, keep, shallow=False)):  # (both games' entries: once)
            shutil.copyfile(appimage, keep + ".new")
            os.chmod(keep + ".new", 0o755)
            os.replace(keep + ".new", keep)
        command = desktop_quote(keep)
    else:
        command = "%s %s" % (desktop_quote(sys.executable or "python3"), desktop_quote(os.path.abspath(__file__)))
    if home != home_folder(None):
        command += " --home %s" % desktop_quote(home)
    menu_icon(data)
    os.makedirs(os.path.join(data, "applications"), exist_ok=True)
    return command, data


def kept_app(home):
    """Where the AppImage's copy that the applications menu starts is kept."""
    return os.path.join(home, "app", "RS_Re-ARMed.AppImage")


def renew_menu(home):
    """A download opened with a game set up: the copy the applications menu starts made this version, else the menu
    would go on starting the old one, and the games' entries that are there written again; a copy that was deleted
    is put back where an entry starts it. Nothing else is added: an install with the menu's box off left neither."""
    import rs_lp
    keep, writers = kept_app(home), []
    try:
        for name, writer in (("rs-rearmed", menu_entry), (rs_lp.APP_ID, rs_lp.menu_entry)):
            path = os.path.join(data_folder(), "applications", name + ".desktop")
            if os.path.isfile(path):
                with open(path, encoding="utf-8", errors="replace") as f:
                    there = f.read()
                # (not window_entry's own, which the window renews)
                if "\n%s\n" % WINDOW_ENTRY_MARK not in there and (os.path.exists(keep) or desktop_quote(keep) in there):
                    writers.append(writer)
        for writer in writers or ([menu_command] if os.path.exists(keep) else []):
            writer(home)
    except OSError as e:  # (the window opens all the same: its Play starts the download)
        sys.stderr.write("rs-rearmed: the applications menu entry could not be written: %s\n" % e)


def data_folder():
    """XDG's data folder, where the desktop looks for entries (applications/) and icons (icons/)."""
    data = os.environ.get("XDG_DATA_HOME")
    return data if data and data.startswith("/") else os.path.expanduser("~/.local/share")


def menu_icon(data):
    """The icon (rs-rearmed.svg, beside this file or the AppImage's own) in DATA's icons/, when it isn't there as it
    is."""
    icon = next((p for p in (os.path.join(HERE, "rs-rearmed.svg"),
                             os.path.join(HERE, "..", "icons", "hicolor", "scalable", "apps", "rs-rearmed.svg"))
                 if os.path.isfile(p)), None)
    if icon:
        there = icon_path(data)
        if not (os.path.isfile(there) and filecmp.cmp(icon, there, shallow=False)):
            os.makedirs(os.path.dirname(there), exist_ok=True)
            shutil.copyfile(icon, there + ".new")
            os.replace(there + ".new", there)


def icon_path(data):
    """Where menu_icon puts the icon in DATA."""
    return os.path.join(data, "icons", "hicolor", "scalable", "apps", "rs-rearmed.svg")


def entry_icon(data):
    """The Icon= of an entry this writes: the icon's own file in DATA (menu_icon), by its path, as a desktop entry's
    string (a backslash doubled), else the icon theme's name. By its path, as KDE Plasma's taskbar remembers, for the
    rest of the login, a theme name it looked up and didn't find: a window of an earlier AppImage, shown before the
    icon was in DATA, would leave the taskbar's icon of every later window blank. A path is not looked up."""
    path = icon_path(data)
    if not os.path.isfile(path):
        return "rs-rearmed"
    return "".join({"\\": "\\\\", "\n": "\\n", "\t": "\\t", "\r": "\\r"}.get(c, c) for c in path)


def menu_updated(apps):
    """The desktop told of an entry written in APPS, where it keeps a cache of them."""
    for tool in ("update-desktop-database",):
        if shutil.which(tool):
            try:
                subprocess.run([tool, apps], check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=20)
            except (OSError, subprocess.SubprocessError):
                pass


def menu_entry(home):
    """RS Re-ARMed in the desktop's applications menu, as the Mac install puts the game in ~/Applications: a
    desktop entry and the icon in XDG's data folder, the entry starting the AppImage's copy in app/ (menu_command).
    The entry's own action opens the installer's window. Returns what was done, in a sentence."""
    command, data = menu_command(home)
    apps = os.path.join(data, "applications")
    entry = os.path.join(apps, "rs-rearmed.desktop")
    discrete = "PrefersNonDefaultGPU=true\nX-KDE-RunOnDiscreteGpu=true\n" if hybrid_laptop() else ""
    with open(entry + ".new", "w", encoding="utf-8") as f:
        f.write("[Desktop Entry]\nType=Application\nName=RS Re-ARMed\nGenericName=Rocksmith 2014\n"
                "Comment=Rocksmith 2014, from your own Steam copy of the game\nExec=%s\nIcon=%s\n"
                "Terminal=false\nCategories=Game;Music;\nKeywords=rocksmith;guitar;bass;\nStartupWMClass=rs-rearmed\n"
                "%sActions=installer;\n\n[Desktop Action installer]\nName=Installer and Settings\nExec=%s installer\n"
                % (command, entry_icon(data), discrete, command))
    os.replace(entry + ".new", entry)
    menu_updated(apps)
    return "RS Re-ARMed is in the applications menu (%s)." % entry


def window_entry(home):
    """A hidden entry for the installer's window (NoDisplay: in no menu), written as the window opens when there is no
    rs-rearmed.desktop: KDE Plasma takes a Wayland window's title-bar icon from the entry named after its app id
    (rs-rearmed, rs_gui.main) and from nothing else, and GTK 3 can't hand it one, so without it the window has
    Wayland's logo (before the Mac game's setup, or with Learn & Play's alone, whose entry is its own). An entry that
    is there is left as it is, unless it is this one (WINDOW_ENTRY_MARK) written otherwise, by an earlier version or
    for another program or icon; the Mac game's setup writes its own over this one (menu_entry), and with the menu's
    box off this one stays, showing nowhere. Nothing is copied into app/: the entry starts the copy kept there if
    there is one, else the AppImage opened, else this file. Quiet: the window opens whatever happens here. Returns the
    entry written, or None."""
    try:
        data = data_folder()
        apps = os.path.join(data, "applications")
        entry = os.path.join(apps, "rs-rearmed.desktop")
        there = None
        if os.path.lexists(entry):
            if os.path.islink(entry):
                return None
            with open(entry, encoding="utf-8", errors="replace") as f:
                there = f.read()
            if "\n%s\n" % WINDOW_ENTRY_MARK not in there:
                return None
        menu_icon(data)
        keep = kept_app(home)
        appimage = os.environ.get("APPIMAGE")
        if os.path.isfile(keep):
            command = desktop_quote(keep)
        elif appimage and os.path.isfile(appimage):
            command = desktop_quote(appimage)
        else:
            command = "%s %s" % (desktop_quote(sys.executable or "python3"), desktop_quote(os.path.abspath(__file__)))
        if home != home_folder(None):
            command += " --home %s" % desktop_quote(home)
        text = ("[Desktop Entry]\nType=Application\nName=RS Re-ARMed\nExec=%s installer\nIcon=%s\nTerminal=false\n"
                "NoDisplay=true\nStartupWMClass=rs-rearmed\n%s\n" % (command, entry_icon(data), WINDOW_ENTRY_MARK))
        if text == there:
            return None
        os.makedirs(apps, exist_ok=True)
        with open(entry + ".new", "w", encoding="utf-8") as f:
            f.write(text)
        os.replace(entry + ".new", entry)
        menu_updated(apps)
        return entry
    except OSError:
        return None


WINDOW_ENTRY_MARK = "X-RS-Rearmed-Window-Icon=true"  # (window_entry's own entry: the one it may write over)


def have_window():
    """The installer's window can be opened: a display, and GTK 3 for Python."""
    if not (os.environ.get("WAYLAND_DISPLAY") or os.environ.get("DISPLAY")):
        return False
    try:
        import gi
        gi.require_version("Gtk", "3.0")
        from gi.repository import Gtk  # noqa: F401
        return True
    except (ImportError, ValueError):
        return False


def installer(args):
    if not have_window():
        raise Failure("The installer's window needs a desktop and GTK 3 for Python (the package python3-gobject, or "
                      "python3-gi with gir1.2-gtk-3.0). Without them: `setup`, `refresh` and `run` do the same from a "
                      "terminal, and settings.env and options.env hold the switches.", 2)
    import rs_gui
    argv = []
    for name in ("home", "steam", "screenshot", "page", "run"):
        if getattr(args, name, None):
            argv += ["--" + name, getattr(args, name)]
    return rs_gui.main(argv)


# --- with no terminal: a window for the setup's progress and for what went wrong ------------------------------

def on_terminal():
    return sys.stderr.isatty() or sys.stdout.isatty()


SAYS = "rs-rearmed: "  # what tell() puts before an error on stderr


def last_words(said):
    """How a setup that failed ended, for a box: its error as tell() wrote it (SAID: the lines it said), or, where
    that points to the lines above it or there is none, its last three lines."""
    at = next((i for i in range(len(said) - 1, -1, -1) if said[i].startswith(SAYS)), None)
    if at is None or "(see above)" in said[at]:
        at = max(len(said) - 3, 0)
    return "\n".join(s[len(SAYS):] if s.startswith(SAYS) else s for s in said[at:])


def tell(text, error=True, window=True, seconds=None):
    """TEXT in a window where there is no terminal to read it in (zenity or kdialog, else a notification), and on
    stderr. WINDOW false: on stderr alone, for the window that started this setup, which shows it itself. SECONDS: the
    longest the window stays with no answer (None: until it is closed)."""
    sys.stderr.write(SAYS + "%s\n" % text)
    if not window or on_terminal() or not (os.environ.get("WAYLAND_DISPLAY") or os.environ.get("DISPLAY")):
        return
    for argv in (["zenity", "--error" if error else "--info", "--title", "RS Re-ARMed", "--width", "480", "--text",
                  zenity_text(text)],
                 ["kdialog", "--title", "RS Re-ARMed", "--error" if error else "--msgbox", text],
                 ["notify-send", "--urgency", "critical" if error else "normal", "RS Re-ARMed", text]):
        if shutil.which(argv[0]):
            try:
                subprocess.run(argv, check=False, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=seconds)
                return
            except subprocess.TimeoutExpired:  # (run() has closed it)
                return
            except OSError:
                pass


def starting(name):
    """The first start of another version links the game's program again (where it was built on this PC) and makes the
    menus' overlay, some seconds with nothing to see: said once, where there is no terminal, in one of the desktop's
    notifications, which goes by itself. Not waited for."""
    if starting.said or on_terminal() or not (os.environ.get("WAYLAND_DISPLAY") or os.environ.get("DISPLAY")):
        return
    starting.said = True
    if shutil.which("notify-send"):
        spawn(["notify-send", "RS Re-ARMed", "%s is starting. After an update this takes a little longer." % name])


starting.said = False


def zenity_text(text):
    """TEXT as zenity's --text takes it, as markup: with an & as it is ("Learn & Play"), it shows none of the text."""
    return text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")


def setup_in_window(argv, child=None, home=None):
    """The setup as a child that writes progress lines (CHILD: its command, for the tests), shown by zenity's
    progress window: the bar, the step, and under it what the user has to do (Steam's steps); with HOME, what it
    says in its installer.log, as the installer's window keeps it. Cancel stops the setup; what is done is kept.
    Returns the setup's exit status (130: cancelled) and what it said last (the error's text)."""
    if home:
        no_setup(home)
    log = installer_log(home, "setup") if home else None
    child = subprocess.Popen(child or [sys.executable, "-I", os.path.abspath(__file__), "setup", "--progress-lines"] + argv,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    bar = subprocess.Popen(["zenity", "--progress", "--title", "RS Re-ARMed", "--width", "560", "--auto-close",
                            "--text", "Setting up the game's files…"], stdin=subprocess.PIPE, text=True,
                           stderr=subprocess.DEVNULL)
    said, step, todo = [], "Setting up the game's files…", ""

    def show(percent=None):
        text = step + ("\n\n" + todo if todo else "")  # (zenity reads \n in a line as a line's end, and markup)
        text = zenity_text(text).replace("\n", "\\n")
        try:
            if percent is not None:
                bar.stdin.write("%d\n" % percent)
            bar.stdin.write("# %s\n" % text)
            bar.stdin.flush()
        except (OSError, ValueError):
            pass
    cancelled = False
    for line in child.stdout:
        line = line.rstrip("\n")
        if bar.poll() is not None:  # Cancel, or the window closed
            cancelled = True
            child.terminate()
            break
        if line.startswith("progress "):
            _, fraction, label = (line.split(" ", 2) + [""])[:3]
            step = label or step
            try:
                show(min(int(float(fraction) * 100), 99))
            except ValueError:
                show()
        elif line.startswith("guide\t"):
            parts = line.split("\t")
            todo = "" if len(parts) < 4 else "%s. %s" % (parts[2], parts[3])
            if todo and log:
                log.write("== %s\n%s\n" % (parts[2], parts[3]))
            show()
        elif line.strip():
            said.append(line)
            sys.stderr.write(line + "\n")
            if log:
                log.write(line + "\n")
                log.flush()
    code = child.wait()
    if log:
        if cancelled:
            log.write("Stopped: what is done is kept, and the next run goes on from there.\n")
        log.close()
    try:
        bar.stdin.write("100\n")
        bar.stdin.close()
    except (OSError, ValueError):
        pass
    bar.wait()
    return (130 if cancelled else code), last_words(said)


def opened_download(home):
    """The AppImage this is, when it is not the copy the applications menu starts (app/): a download opened, a
    newer one perhaps. None otherwise."""
    appimage = os.environ.get("APPIMAGE")
    if not appimage or not os.path.isfile(appimage):
        return None
    keep = kept_app(home)
    return None if os.path.exists(keep) and os.path.samefile(appimage, keep) else appimage


def installer_command(home):
    """What opens the installer's window on HOME, for a player to enter in a terminal."""
    appimage = os.environ.get("APPIMAGE")
    return " ".join(shlex.quote(a) for a in ([appimage] if appimage else ["python3", os.path.abspath(__file__)]) +
                    ["--home", home, "installer"])


def play_argv(home, steam=None):
    """The installer window's Play: the AppImage the window was opened from, started anew, so the game has a mount
    of its own. The window's mount lasts while a process that holds the runtime's pipe does, and a game started with
    its files from there would lose them when the window closed. From a checkout, this file's run."""
    appimage = os.environ.get("APPIMAGE")
    if appimage and os.path.isfile(appimage) and os.access(appimage, os.X_OK):
        argv = [appimage]
    else:
        argv = [sys.executable, "-I", os.path.abspath(__file__)]
    return argv + ["--home", home] + (["--steam", steam] if steam else []) + ["run"]


def start(args):
    """What the app does: the game, after a setup when there has been none. An AppImage opened as downloaded, with
    a game set up, opens the installer's window (Play, Refresh Game Files, Settings and switches), and makes the
    applications menu's copy, where the menu has the game, this version (renew_menu)."""
    home = home_folder(args.home)
    import rs_lp
    if (set_up(home) or rs_lp.installed(rs_lp.home_of(home))) and opened_download(home) and have_window():
        renew_menu(home)
        return installer(args)
    if not set_up(home):
        argv = (["--home", home] if args.home else []) + (["--steam", args.steam] if args.steam else [])
        if not on_terminal() and have_window():
            return installer(args)  # the installer's window: Install there, then Play
        if not on_terminal() and not shutil.which("zenity") and (os.environ.get("WAYLAND_DISPLAY") or
                                                                 os.environ.get("DISPLAY")):
            # opened from the desktop with nothing to show the setup in: not a download of 7 GB with no word of it,
            # and Steam's steps unseen
            raise Failure("The first setup needs a window to show its progress and Steam's steps: GTK 3 for Python "
                          "(the package python3-gobject, or python3-gi with gir1.2-gtk-3.0), or zenity. Install one, "
                          "or open RS Re-ARMed from a terminal.", 2)
        if on_terminal() or not shutil.which("zenity"):
            args.game, args.no_download, args.no_dlc, args.progress_lines = None, False, False, False
            with one_setup(home), Logged(home, "setup"), home_variable():
                setup(args)
        else:
            code, said = setup_in_window(argv, home=home)
            if code == 130:
                return code
            if code:
                raise Failure(said or "the setup did not finish", code)
        add_entry(menu_entry, home)  # as the window's Install does, with its box for the menu on
    return run(args)


@contextlib.contextmanager
def home_variable():
    """RS_NATIVE_HOME as it was, after a setup, which sets it to its home for the Mac's tools: an entry written after it
    names a home other than the usual one (menu_command), and that is not the usual one."""
    was = os.environ.get("RS_NATIVE_HOME")
    try:
        yield
    finally:
        if was is None:
            os.environ.pop("RS_NATIVE_HOME", None)
        else:
            os.environ["RS_NATIVE_HOME"] = was


def add_entry(entry, home):
    """A game's ENTRY in the applications menu (menu_entry, rs_lp.menu_entry) written and said, or why it couldn't be."""
    try:
        print(entry(home))
    except OSError as e:
        sys.stderr.write("rs-rearmed: the applications menu entry could not be written: %s\n" % e)


def start_learn_play(args):
    """start() where the Mac game can't be played (mac_game_here): the installer's window while Learn & Play is not
    set up or the AppImage was opened as downloaded, else Learn & Play (rs_lp.run, which says how to set it up when it
    isn't and there is no window to do it in). A download opened with Learn & Play set up makes the applications
    menu's copy this version, as start() does."""
    import rs_lp
    home = home_folder(args.home)
    installed = rs_lp.installed(rs_lp.home_of(home))
    if have_window() and (not installed or opened_download(home)):
        if installed:
            renew_menu(home)
        return installer(args)
    return rs_lp.run(args)


def machine_report():
    """What this machine has of what the game needs (first_run.py --machine: beside this file in a packaged build,
    else the repository's linux/), on stdout. It reads only."""
    for script in (os.path.join(HERE, "linux", "first_run.py"), os.path.join(HERE, "..", "first_run.py")):
        if os.path.isfile(script):
            return subprocess.call([sys.executable, "-I", os.path.normpath(script), "--machine"])
    raise Failure("the machine report (first_run.py) is not beside this program", 2)


def as_root():
    """Run by root, with sudo or as root itself: what the setup made would be root's, in root's home or in the
    player's, where their own runs could not change it, and Steam is the player's, not root's. RS_ALLOW_ROOT=1: a
    container whose root is the player (podman's, rootless), where that is so."""
    return os.geteuid() == 0 and os.environ.get("RS_ALLOW_ROOT") != "1"


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv[:1] == ["--copy-output"]:  # keep_output's helper
        return copy_output(argv[1:])
    if argv[:1] == ["--restore-quantum"]:  # lower_quantum's helper
        return restore_quantum(argv[1:])
    if argv[:1] == ["--restore-wifi"]:  # wifi_awake's helper
        return restore_wifi(argv[1:])
    ap = argparse.ArgumentParser(description="RS Re-ARMed on Linux: set up the game's files, and start the game.")
    ap.add_argument("--home")
    ap.add_argument("--steam")
    sub = ap.add_subparsers(dest="cmd")
    p = sub.add_parser("setup")
    p.add_argument("--game")
    p.add_argument("--steam", default=argparse.SUPPRESS)
    p.add_argument("--home", default=argparse.SUPPRESS)
    p.add_argument("--no-download", action="store_true")
    p.add_argument("--no-dlc", action="store_true")
    p.add_argument("--progress-lines", action="store_true")
    p.add_argument("--learn-play", action="store_true")
    p.add_argument("--jobs", type=int, default=None)
    p.add_argument("--build-dir", metavar="DIR",
                   help="the folder a game that is built on this PC is built in, from now on")
    p.add_argument("--delete-build", action="store_true", help="delete the build's files once the game is installed")
    p.add_argument("--game-files", metavar="PLACE", help="where the copy of the game's files goes: home, or a folder")
    p = sub.add_parser("refresh")
    p.add_argument("--game-files", metavar="PLACE", help="move the copy of the game's files: home, or a folder")
    p.add_argument("--home", default=argparse.SUPPRESS)
    p.add_argument("--steam", default=argparse.SUPPRESS)
    p.add_argument("--no-dlc", action="store_true")
    p.add_argument("--progress-lines", action="store_true")
    p.add_argument("--learn-play", action="store_true")
    p = sub.add_parser("android")  # (the game on an Android phone, a beta: rs_android.py)
    p.add_argument("--home", default=argparse.SUPPRESS)
    p.add_argument("--learn-play", action="store_true")
    p.add_argument("--accept-licence", action="store_true")
    p.add_argument("--no-phone", action="store_true")
    p.add_argument("--jobs", type=int, default=None)
    p.add_argument("--progress-lines", action="store_true")
    p = sub.add_parser("run")
    p.add_argument("--home", default=argparse.SUPPRESS)
    p.add_argument("--steam", default=argparse.SUPPRESS)
    p.add_argument("--learn-play", action="store_true")
    p.add_argument("rest", nargs=argparse.REMAINDER)
    p = sub.add_parser("status")
    p.add_argument("--home", default=argparse.SUPPRESS)
    p.add_argument("--steam", default=argparse.SUPPRESS)
    p = sub.add_parser("installer")
    p.add_argument("--home", default=argparse.SUPPRESS)
    p.add_argument("--steam", default=argparse.SUPPRESS)
    for name in ("--screenshot", "--page", "--run"):  # a test's: a picture of the window, a page of it, a run at once
        p.add_argument(name, help=argparse.SUPPRESS)
    p = sub.add_parser("mods")  # the third-party mods (rs_mods.py), without the window
    p.add_argument("--home", default=argparse.SUPPRESS)
    p.add_argument("--install", metavar="NAME")
    p.add_argument("--remove", metavar="NAME")
    sub.add_parser("menu")
    sub.add_parser("machine")
    p = sub.add_parser("hdr-test")
    p.add_argument("--home", default=argparse.SUPPRESS)
    a = ap.parse_args(argv)
    try:
        if as_root() and a.cmd not in ("status", "machine"):
            raise Failure("RS Re-ARMed doesn't run as root or with sudo: it sets up the game in your own home folder, "
                          "with your own Steam. Start it again as yourself.")
        if a.cmd in ("setup", "refresh", "run") and not mac_game_here(a.home):
            a.learn_play = True  # (Learn & Play's alone: the Mac game's code can't run on this machine)
        if a.cmd in ("setup", "refresh") and a.learn_play:
            import rs_lp
            step = rs_lp.setup if a.cmd == "setup" else rs_lp.refresh
            home = rs_lp.home_of(home_folder(a.home))
            if a.progress_lines:
                with one_setup(home):
                    return step(a)
            with one_setup(home), Logged(home, a.cmd):
                with home_variable():
                    code = step(a)
                if a.cmd == "setup":  # (the window writes it itself, where its box for the menu is on)
                    add_entry(rs_lp.menu_entry, home_folder(a.home))
                return code
        if a.cmd in ("setup", "refresh"):
            step, home = setup if a.cmd == "setup" else refresh, home_folder(a.home)
            if a.progress_lines:  # a window's run: the window keeps the log
                with one_setup(home):
                    return step(a)
            with one_setup(home), Logged(home, a.cmd):
                return step(a)
        if a.cmd == "android":
            import rs_android
            import rs_lp
            home = rs_lp.home_of(home_folder(a.home)) if a.learn_play else home_folder(a.home)
            os.makedirs(os.path.join(home, "logs"), exist_ok=True)
            with one_setup(home), contextlib.nullcontext() if a.progress_lines else Logged(home, a.cmd):
                return rs_android.run(a)
        if a.cmd == "status":
            return status(a)
        if a.cmd == "machine":
            return machine_report()
        if a.cmd == "hdr-test":
            return hdr_test(a)
        if a.cmd == "installer":
            return installer(a)
        if a.cmd == "mods":
            import rs_mods
            return rs_mods.command(a, sys.stdout)
        if a.cmd == "menu":
            import rs_lp
            if runs_as_is() or set_up(home_folder(a.home)):
                print(menu_entry(home_folder(a.home)))
            if rs_lp.installed(rs_lp.home_of(home_folder(a.home))):
                print(rs_lp.menu_entry(home_folder(a.home)))
            return 0
        a.rest = getattr(a, "rest", [])
        a.rest = a.rest[1:] if a.rest[:1] == ["--"] else a.rest
        if a.cmd == "run" and a.learn_play:
            import rs_lp
            return rs_lp.run(a)
        if not mac_game_here(a.home):
            return start_learn_play(a)
        if a.cmd != "run" and not runs_as_is():
            # arm64 with both games offered: Learn & Play's start when it is set up and the Mac game's setup has not
            # begun, as the installer's window chooses it then (one stopped part-way is the Mac game's: its window)
            import rs_lp
            home = home_folder(a.home)
            if rs_lp.installed(rs_lp.home_of(home)) and not files_set_up(home):
                return start_learn_play(a)
        return run(a) if a.cmd == "run" else start(a)
    except Failure as e:
        tell(str(e), window=not getattr(a, "progress_lines", False))
        return e.code
    except KeyboardInterrupt:
        sys.stderr.write("\nstopped: what is done is kept, and the next run goes on from there\n")
        return 130


if __name__ == "__main__":
    sys.exit(main())
