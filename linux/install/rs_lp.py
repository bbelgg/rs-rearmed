"""Learn & Play on Linux: the Windows game, from the player's own Steam account, translated and built on
their PC, as tools/play-native/learn-play.sh does it on the Mac, step for step and with its tools:

    rs_install.py setup --learn-play     1. the game: Steam's download of the Windows depot (download_depot, the
                                            Mac's lp_install.py and gamefiles.py, with the Linux places), checked
                                            against tools/targets/win-x86/target.toml; 1a. the account's DLC
                                         1b. learn-play/game, the copy (clones on btrfs and XFS)
                                         2. Microsoft's DLLs (Steam's Common Redistributables, else Microsoft's, read
                                            by cab.py), for a build that takes any: with LP_MSCRT=1 or
                                            LP_BUILD_D3DX=1
                                         3. the code image: the exe unpacked with the seed the AppImage carries
                                         4. the build (lp_driver.py: translated, compiled and linked on this PC)
                                         5. the install: learn-play/image, the home as the Mac's
    rs_install.py run --learn-play       the game (linked again first when the AppImage's lp-host.o or its C runtime
                                         is another, and the libraries beside it replaced when the AppImage's
                                         are others)

What both of this PC's builds need (the build's folder, the install's libraries and what the program was linked with) is
here for the Mac game's on arm64 too (rs_mac.py).

What it makes in learn-play/ of the home, as the Mac's ~/Library/Application Support/RS Re-ARMed/learn-play:

    game/        the copy of the game files (game-dir names it), custom songs in game/dlc
    image/       rs2014_lp, the program, with what it runs beside it: lp_game.exe (the code image), dlls/, and the
                 AppImage's libraries (libRSOpenGL.so, libRSBink.so, SDL 3, the sound servers' modules)
    userdata/    Rocksmith.ini and the game's other writes; steam/ the saves, started from Steam's
    logs/        last-run.log and previous-run.log, kept by the start (run_log), on a terminal as well
    build/       the build's files (win-x86/: lp/, dlls/, image/, venv/), the translation kept for a relink and a rerun
                 ($RS_BUILD_DIR/win-x86 when set, and from then on, as build-dir here records it)
    tools/       a compiler the build downloaded, when the PC has none
    settings.env, options.env   read by the program itself (win-x86/app/lp_main.c)
"""
import contextlib
import hashlib
import http.client
import json
import os
import platform
import shutil
import signal
import subprocess
import sys
import time
import urllib.error
import urllib.request
import zipfile

import lp_driver
import rs_places

NAME = "RS Re-ARMed Learn & Play"
FOLDER = "learn-play"
PROGRAM = lp_driver.PROGRAM
APP_ID = "rs-rearmed-learn-play"  # the window's (SDL_APP_ID), the menu entry's file and StartupWMClass
HOST_PART = "lp-host.o"  # the program's part the AppImage carries, which the translated game is linked with
MICROSOFTS = "microsoft"  # what LINKED says of Microsoft's C runtime (LP_MSCRT=1); lp_driver.OURS: of ours
LINKED = ".linked"  # in image/: what the program was linked with (relink_needed)
BUILD_DIR = "build-dir"  # in the game's home: the build's folder, when RS_BUILD_DIR put it elsewhere (build_dir)
VULKAN = "libRSVulkan.so"  # the Vulkan renderer, only in a build that has it (make -C linux appdir VULKAN=1)
LIBRARIES = ("libRSOpenGL.so", "libRSSystemGL.so", VULKAN, "libCg.so", "libRSBink.so", "libSDL3.so.0")  # and libRSAudio*.so
KEEPS = 500 << 20  # what stays after a build, measured with gcc on x86-64: image/ 147 MB, build/ 364 MB
KEEPS_INSTALLED = 150 << 20  # with the build's files deleted (--delete-build)

# The build's Python packages (win-x86/install/requirements.txt) as PyPI's wheels for x86-64 Linux, or arm64 Linux on
# an arm64 PC, each checked by its SHA-256 and unpacked into a Python environment of the build's own: no pip, which a
# system's Python may lack. Each wheel is for any Python 3 (abi3 or none) on glibc 2.17 and newer.
PEFILE = ("pefile", "https://files.pythonhosted.org/packages/54/16/12b82f791c7f50ddec566873d5bdd245baa1491bac11d15ffb9"
          "8aecc8f8b/pefile-2024.8.26-py3-none-any.whl",
          "76f8b485dcd3b1bb8166f1128d395fa3d87af26360c2358fb75b80019b957c6f")
WHEELS_FOR = {
    "x86_64": [
        ("capstone", "https://files.pythonhosted.org/packages/d1/39/17747862222bb062e86b501f1f148d5ff589b77908b080d30f7"
         "f085cbfb7/capstone-5.0.9-py3-none-manylinux_2_17_x86_64.manylinux2014_x86_64.whl",
         "273fd8d747d2e35c88f91450be51a603ecfaafb00d96d9f315dcb8689c86193e"),
        ("unicorn", "https://files.pythonhosted.org/packages/e7/df/ded5e3684c2d7600b30cc8a7530277b8cb36644a1a9d34cade7e"
         "bb45604c/unicorn-2.1.4-cp37-abi3-manylinux_2_17_x86_64.manylinux2014_x86_64.whl",
         "9d6e6dea140560de4ebd8446661f7ef84a357d428c14a3ef09dacd306ec8c239"),
        PEFILE,
    ],
    "aarch64": [
        ("capstone", "https://files.pythonhosted.org/packages/45/d9/dbeadb9fcd461e608ce79b1cb647fed6baa812fa6e1c68b0ba5"
         "ef81291af/capstone-5.0.9-py3-none-manylinux_2_17_aarch64.manylinux2014_aarch64.whl",
         "41772ad0c71aa5d3e97d541e802593c2e71fb94ac7e20d4202f97ce2a3eb8ed5"),
        ("unicorn", "https://files.pythonhosted.org/packages/33/9f/32d41eb942221bcf4417cdc65537fc8b3bbbd6079d6c161e621f"
         "1dd4e94a/unicorn-2.1.4-cp37-abi3-manylinux_2_17_aarch64.manylinux2014_aarch64.whl",
         "bd1fb0c9af5f57e356d8a96928b4fe045b2e18f308ef23b481d5f970008aa722"),
        PEFILE,
    ],
}
WHEELS = WHEELS_FOR.get(platform.machine(), WHEELS_FOR["x86_64"])


def rsi():
    import rs_install
    return rs_install


def Failure(msg, code=1):
    return rsi().Failure(msg, code)


NO_SEED = ("This copy of RS Re-ARMed has no seed.bin (a release's AppImage has one), so it can't make Learn & Play's "
           "code image from your game. Use a release's AppImage, or a build made with RS_LP_SEED "
           "(linux/install/container-build.sh).")


# --- folders -------------------------------------------------------------------------------------------------

def home_of(home):
    return os.path.join(home, FOLDER)


def build_dir(home, folder="win-x86"):
    """The build's folder: $RS_BUILD_DIR/FOLDER when it is set (win-x86, as on the Mac), else the folder an earlier setup
    was given that way (BUILD_DIR in HOME, the game's: a start from the menu and the window's Install Again have no
    RS_BUILD_DIR, and a relink needs what the build kept), else build/ in HOME, as with RS_BUILD_DIR=home. A folder
    whose disk isn't there now can't be used: HOME's then, and a setup or a relink says so first (build_dir_there,
    build_away)."""
    if os.environ.get("RS_BUILD_DIR") == rs_places.HOME:
        return os.path.join(home, "build")
    if os.environ.get("RS_BUILD_DIR"):
        return os.path.join(os.path.abspath(os.environ["RS_BUILD_DIR"]), folder)
    kept = kept_build_dir(home)
    return kept if kept and os.path.isdir(os.path.dirname(kept)) else os.path.join(home, "build")


def kept_build_dir(home):
    """The build's folder BUILD_DIR in HOME names, there now or not; None without one."""
    try:
        with open(os.path.join(home, BUILD_DIR), encoding="utf-8", errors="replace") as f:
            kept = f.read().strip()
    except OSError:
        return None
    return kept if os.path.isabs(kept) else None


def build_dir_there(home):
    """A setup builds where the last one did: a Failure when that is on a disk that isn't connected, as the build made
    in its place would take as long as the first, and the disk's would be lost from sight."""
    kept = None if os.environ.get("RS_BUILD_DIR") else kept_build_dir(home)
    if kept and not os.path.isdir(os.path.dirname(kept)):
        raise Failure("The game was built in %s, which isn't there now. Connect its disk, then try again. If you no longer "
                      "have it, delete %s and try again: the game is then built in RS Re-ARMed's own folder."
                      % (kept, os.path.join(home, BUILD_DIR)), 2)


def build_away(home):
    """The build's folder when it isn't there now, which a relink needs, else None. One a setup deleted is not away: the
    relink says that the game is to be built again."""
    kept = None if os.environ.get("RS_BUILD_DIR") or rs_places.build_deleted(home) else kept_build_dir(home)
    return kept if kept and not os.path.isdir(kept) else None


def build_path_check(work, what, home):
    """A Failure where WORK, the folder WHAT is built in, has a space in its path: the build's own files take it as one
    word, and lp_build.py (mac_build_linux.py, for the Mac game on arm64) refuses it, but only after the download. What
    to do where the space is the home's (HOME, $XDG_DATA_HOME): a folder for the build alone, kept for the setups and
    starts after this one (keep_build_dir). The rest can have spaces."""
    if not any(ch.isspace() for ch in work):
        return
    said = "%s can't be built in a folder with a space in its path (%s). " % (what, work)
    if os.environ.get("RS_BUILD_DIR") not in (None, "", rs_places.HOME):
        raise Failure(said + "Choose another build folder (RS_BUILD_DIR in a terminal), then install again.", 2)
    folder = os.path.expanduser("~/rs-rearmed-build")
    if any(ch.isspace() for ch in folder):
        folder = "/folder/without/spaces"
    raise Failure(said + "Choose another build folder in the installer's window, or open it from a terminal with this "
                  "line, then install again.\n\nRS_BUILD_DIR=%s %s" % (folder, rsi().installer_command(home)), 2)


CONNECT = ("This version of RS Re-ARMed needs the files the game was built with, and %s isn't there now. Connect its "
           "disk, then start the game again. If you no longer have it, open the installer and click Install Again")


def keep_build_dir(home, build):
    """BUILD, the build's folder, recorded in HOME for the setups and starts after this one (build_dir)."""
    rs_places.forget_deleted(home)
    path = os.path.join(home, BUILD_DIR)
    if build == os.path.join(home, "build"):
        if os.path.exists(path):
            os.remove(path)
        return
    with open(path + ".part", "w", encoding="utf-8") as f:
        f.write(build + "\n")
    os.replace(path + ".part", path)


def win_dir():
    """win-x86 beside tools/: the AppImage's usr/share/rs-rearmed/win-x86, else the repository's."""
    tools = rsi().TOOLS
    return os.path.join(os.path.dirname(tools), "win-x86") if tools else None


def host_dir():
    """lp-host.o and lp-link.sh: $LP_HOST_DIR, else a packaged build's usr/lib/rs-rearmed/learn-play, else the
    repository's build/linux/learn-play. The libraries the program runs with are in its parent folder."""
    here = os.path.dirname(os.path.abspath(rsi().__file__))
    for p in (os.environ.get("LP_HOST_DIR"), os.path.join(here, "..", "..", "lib", "rs-rearmed", FOLDER),
              os.path.join(here, "..", "..", "build", "linux", FOLDER)):
        if p and os.path.isfile(os.path.join(p, HOST_PART)):
            return os.path.abspath(p)
    raise Failure("Learn & Play's program is not in this build (make -C linux lp), and LP_HOST_DIR does not name it", 2)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def installed(lp):
    return (os.path.isfile(os.path.join(lp, "image", PROGRAM)) and
            os.path.isfile(os.path.join(lp, "game", ".rearmed", "manifest.json")))


def offered(home):
    """Learn & Play is a choice of the installer's window: it is set up in HOME, or this build can set it up (it has
    the program's part, and the unpacker's seed or a code image an earlier setup made). An AppImage built without
    them has the Mac game alone."""
    lp = home_of(home)
    if installed(lp):
        return True
    try:
        host_dir()
        _, lpi = tools()
        return bool(lpi.seed_file()) or os.path.isfile(os.path.join(build_dir(lp), "image", "Rocksmith2014.exe"))
    except Exception:  # noqa: BLE001  (no Learn & Play in this build)
        return False


# --- the tools: the Mac's, with Linux's places -----------------------------------------------------------------

def tools():
    """(gamefiles, lp_install), gamefiles set for Linux first (rs_install.the_tools), as lp_install binds some of its
    names when it is imported. Learn & Play's figures are win-x86's target.toml."""
    gamefiles, _ = rsi().the_tools()
    win = win_dir()
    if not win or not os.path.isfile(os.path.join(win, "install", "lp_install.py")):
        raise Failure("Learn & Play's setup (win-x86/install) is not beside this program", 2)
    path = os.path.join(win, "install")
    if path not in sys.path:
        sys.path.insert(0, path)
    import lp_install
    return gamefiles, lp_install


def lp_game(gamefiles, lpi, cfg, steam, folder, progress, guide, download=True, **kw):
    """The Windows game's folder: FOLDER (checked), else Steam's download of its depot, started here when it is not
    there (the Mac's game-locate and game-download, gamefiles' Steam steps). kw: for the tests (gate, clock, sleep,
    send, paste, running)."""
    if folder:
        loc = lpi.locate(cfg, folder)
        if loc.status != "ok":
            raise Failure(lpi.describe(cfg, loc), 2 if loc.status == "different" else 1)
        return loc.folder
    depot = lpi.depot_of(cfg)
    lpi.restore_redirect(steam)
    loc = depot.locate_default(steam)
    if loc.status == "ok":
        return loc.folder
    if loc.status == "different" or not download:
        hint = "" if loc.status == "different" else (
            "\nSteam downloads it for an account that owns Learn & Play: run the setup without --no-download, or "
            "enter this in Steam's console (steam://open/console):\n\n    %s\n" % depot.command())
        raise Failure(depot.describe(loc) + hint, 2 if loc.status == "different" else 1)
    driver = gamefiles.DepotDownload(depot, steam, guide, **{k: kw[k] for k in ("gate", "clock", "send", "paste",
                                                                                 "running") if k in kw})
    try:
        signal.signal(signal.SIGUSR1, driver.try_again)  # the window's Try Again
    except ValueError:
        pass  # not the main thread (a test)
    try:
        loc = gamefiles.depot_wait(depot, None, steam, progress, 0, kw.get("interval", 2.0), driver=driver,
                                   **{k: kw[k] for k in ("clock", "sleep") if k in kw})
    except gamefiles.Failure as e:  # (Steam failed more than its retries, out of room, ...: said, as the Mac game's)
        raise Failure("%s\nInstall again when Steam can download: it goes on from what Steam has already "
                      "downloaded." % e, e.code or 1)
    guide.clear()
    progress.say(depot.describe(loc))
    return loc.folder


# --- the build's Python ----------------------------------------------------------------------------------------

def python_env(build, progress, fetch=None, wheels=None):
    """A Python with the build's packages: build/venv, a virtual environment of the system's Python without pip, the
    wheels unpacked into it (each downloaded once, checked by its SHA-256). Its python, which -I keeps."""
    wheels = WHEELS if wheels is None else wheels
    venv = os.path.join(build, "venv")
    py = os.path.join(venv, "bin", "python")
    names = [w[0] for w in wheels]
    if os.path.isfile(py) and subprocess.run([py, "-I", "-c", "import " + ", ".join(names)],
                                             capture_output=True).returncode == 0:
        return py
    progress.say("The translator's Python packages (%s), into %s" % (", ".join(names), venv))
    if not os.path.isfile(py):
        r = subprocess.run([sys.executable, "-m", "venv", "--without-pip", venv], capture_output=True, text=True)
        if r.returncode:
            raise Failure("Python's venv module is missing (Debian and Ubuntu: the package python3-venv): %s"
                          % (r.stderr.strip()[-300:]))
    site = subprocess.run([py, "-I", "-c", "import sysconfig; print(sysconfig.get_paths()['purelib'])"],
                          capture_output=True, text=True).stdout.strip()
    if not site:
        raise Failure("the build's Python in %s does not start" % venv)
    cache = os.path.join(build, "wheels")
    os.makedirs(cache, exist_ok=True)
    for name, url, want in wheels:
        whl = os.path.join(cache, url.rsplit("/", 1)[1])
        if not (os.path.isfile(whl) and sha256(whl) == want):
            try:
                (fetch or download)(url, whl + ".part")
            except (OSError, http.client.HTTPException) as e:  # (said as lp_install.download does)
                why = e if isinstance(e, urllib.error.HTTPError) else getattr(e, "reason", None) or e
                raise Failure("could not download %s (%s); check the network and run again" % (url, why))
            got = sha256(whl + ".part")
            if got != want:
                os.unlink(whl + ".part")
                raise Failure("%s is not the file expected (SHA-256 %s). Install again." % (url, got))
            os.replace(whl + ".part", whl)
        with zipfile.ZipFile(whl) as z:
            for m in z.infolist():
                target = os.path.realpath(os.path.join(site, m.filename))
                if not target.startswith(os.path.realpath(site) + os.sep):
                    raise Failure("%s has a file outside its folder: %s" % (whl, m.filename))
                z.extract(m, site)
                mode = m.external_attr >> 16
                if mode & 0o111:
                    os.chmod(target, 0o755)
    if subprocess.run([py, "-I", "-c", "import " + ", ".join(names)], capture_output=True).returncode:
        raise Failure("the build's Python packages do not load in %s" % venv)
    return py


def download(url, dest, timeout=60):
    with urllib.request.urlopen(url, timeout=timeout) as r, open(dest, "wb") as f:
        shutil.copyfileobj(r, f, 1 << 20)


# --- the install -------------------------------------------------------------------------------------------------

class Stopped(Exception):
    pass


def lines_through(argv, progress):
    """A child's output, lines as they come, to PROGRESS (its own progress lines passed on as they are). The child
    (the build driver) is in a process group of its own, which is stopped with this setup (the window's Stop, a
    hang-up, Ctrl-C, a failure): it would go on translating on every core otherwise, and keep its lock on the build."""
    p = subprocess.Popen(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace",
                         bufsize=1, start_new_session=True)

    def stop(signum, frame):
        raise Stopped()
    handlers = {}
    for sig in (signal.SIGTERM, signal.SIGHUP):
        try:
            handlers[sig] = signal.signal(sig, stop)
        except ValueError:  # (not the main thread: no handlers there)
            pass
    done = False
    try:
        for line in p.stdout:
            line = line.rstrip("\n")
            if line.startswith("progress ") and progress.lines:
                progress.stream.write(line + "\n")
                progress.stream.flush()
            elif line.startswith("progress "):
                parts = line.split(" ", 2)
                try:
                    progress(float(parts[1]), parts[2] if len(parts) > 2 else "")
                except ValueError:
                    progress.say(line)
            else:
                progress.say(line)
        code = p.wait()
        done = True
        return code
    except Stopped:
        raise KeyboardInterrupt  # (rs_install.main: "stopped: what is done is kept", 130)
    finally:
        if not done:
            stop_group(p)
        p.stdout.close()
        for sig, handler in handlers.items():
            signal.signal(sig, handler)


def stop_group(p, wait=10):
    """The child P and what it started (its process group): SIGTERM, then SIGKILL after WAIT seconds."""
    for sig in (signal.SIGTERM, signal.SIGKILL):
        try:
            os.killpg(p.pid, sig)
        except OSError:
            return
        try:
            p.wait(wait)
            return
        except subprocess.TimeoutExpired:
            pass


def install(lp, work, host, game, version):
    """What the build made in WORK into LP's image/, with the libraries the program runs with beside it (its rpath is
    its own folder; the sound servers' modules are found there), and the home's folders as the Mac's (userdata/,
    steam/, logs/, game-dir): what the player has in them is kept."""
    program, image, dlls = lp_driver.out_files(work)
    for f in (program, image):
        if not os.path.isfile(f):
            raise Failure("No %s: the build did not finish. Install again." % f)
    dest = os.path.join(lp, "image")
    new = dest + ".new"
    shutil.rmtree(new, ignore_errors=True)
    os.makedirs(os.path.join(new, "dlls"))
    shutil.copy2(program, new)
    shutil.copy2(image, new)
    for f in sorted(os.listdir(dlls)) if os.path.isdir(dlls) else []:
        if f.lower().endswith(".dll"):
            shutil.copy2(os.path.join(dlls, f), os.path.join(new, "dlls", f))
    libraries(host, new)
    stamp(new, host, version, crt=crt_wanted(lp, host, new=True))
    old = dest + ".old"
    shutil.rmtree(old, ignore_errors=True)
    if os.path.exists(dest):
        os.rename(dest, old)
    os.rename(new, dest)
    shutil.rmtree(old, ignore_errors=True)
    for sub in ("userdata", "steam", "logs"):
        os.makedirs(os.path.join(lp, sub), exist_ok=True)
    with open(os.path.join(lp, "game-dir"), "w") as f:
        f.write(os.path.abspath(game) + "\n")
    return dest


# (what follows is the Mac game's on arm64 too: PART its mac-host.o, NAMES its libraries)

def put(src, dest):
    """The file SRC into the folder DEST, in place whole."""
    name = os.path.basename(src)
    shutil.copy2(src, os.path.join(dest, name + ".part"))
    os.replace(os.path.join(dest, name + ".part"), os.path.join(dest, name))


def library_files(host, names=LIBRARIES):
    """The AppImage's libraries the program runs with: NAMES and the sound servers' modules, in HOST's parent folder."""
    libs = os.path.dirname(host)
    names = list(names) + sorted(n for n in os.listdir(libs) if n.startswith("libRSAudio") and n.endswith(".so"))
    return [os.path.join(libs, n) for n in names if os.path.isfile(os.path.join(libs, n))]


def libraries(host, dest, names=LIBRARIES):
    """The AppImage's libraries the program runs with, beside it in DEST: an AppImage's own folder is another at each
    start, and is gone when it ends."""
    files = library_files(host, names)
    for p in files:
        put(p, dest)
    # (the Vulkan renderer goes with the libRSOpenGL.so it was built with: none stays from another build)
    if VULKAN not in [os.path.basename(p) for p in files] and os.path.exists(os.path.join(dest, VULKAN)):
        os.unlink(os.path.join(dest, VULKAN))


def libraries_key(host, names=LIBRARIES):
    """Each library's name and SHA-256: a release can change one and leave PART as it was."""
    return {os.path.basename(p): sha256(p) for p in library_files(host, names)}


def stamp(dest, host, version, part=HOST_PART, names=LIBRARIES, crt=None):
    """LINKED in DEST: what the program there was linked with (CRT: crt_wanted's), and the libraries beside it."""
    st = {"host": sha256(os.path.join(host, part)), "libraries": libraries_key(host, names), "version": version}
    if crt:
        st["crt"] = crt
    with open(os.path.join(dest, LINKED + ".part"), "w") as f:
        json.dump(st, f)
    os.replace(os.path.join(dest, LINKED + ".part"), os.path.join(dest, LINKED))


def linked(home):
    """What image/.linked says the program was linked with; {} when it says nothing."""
    try:
        with open(os.path.join(home, "image", LINKED)) as f:
            st = json.load(f)
    except (OSError, ValueError):
        return {}
    return st if isinstance(st, dict) else {}


def relink_needed(home, host, part=HOST_PART):
    """The program was linked with another PART than this build's (an AppImage of another version)."""
    st = linked(home)
    return not st or st.get("host") != sha256(os.path.join(host, part))


def crt_wanted(home, host, new=False):
    """The C runtime Learn & Play's program is to be linked with: lp_driver.OURS; the SHA-256 of this build's lp-crt.o,
    where it has one; or MICROSOFTS with LP_MSCRT=1. That holds for later starts, until LP_MSCRT=0 or a setup (NEW)
    without it."""
    before = not new and linked(home).get("crt") == MICROSOFTS
    crt = lp_driver.choose_crt(host, before)
    return crt if crt == lp_driver.OURS else sha256(crt) if crt else MICROSOFTS


def libraries_changed(home, host, names=LIBRARIES):
    """This build's libraries are not those beside the program (a release that changed one and not PART)."""
    return linked(home).get("libraries") != libraries_key(host, names)


def new_libraries(home, host, version, part=HOST_PART, names=LIBRARIES):
    """At a start with nothing to link again: the program as it is, with this build's libraries beside it when they are
    others. None, or why they were not put there (the program then starts with those it had)."""
    if libraries_changed(home, host, names):
        dest = os.path.join(home, "image")
        try:
            libraries(host, dest, names)
            stamp(dest, host, version, part, names, linked(home).get("crt"))
        except OSError as e:
            return e
    return None


def relink(lp, host, progress, version, run=None):
    """The program linked again with this build's lp-host.o and C runtime, and this build's libraries put beside it."""
    if build_away(lp):
        raise Failure(CONNECT % build_away(lp), 3)
    work = os.path.join(build_dir(lp), "lp")
    tools_dir = os.path.join(lp, "tools")
    crt = crt_wanted(lp, host)
    progress.say("Learn & Play's program is linked again for this version of RS Re-ARMed (%s)" % version)
    code = (run or lines_through)(lp_driver.relink_argv(work, host, tools_dir, progress.lines), progress)
    if code in (lp_driver.EXIT_NO_LINK, lp_driver.EXIT_REBUILD):
        raise Failure("This version of RS Re-ARMed needs Learn & Play built again. Open the installer%s and click "
                      "Install Again" % (", choose Game: Learn & Play" if rsi().mac_game_here(os.path.dirname(lp))
                                         else ""), 3)
    if code:
        raise Failure("Learn & Play's program could not be linked again (see above)", code)
    program, _, _ = lp_driver.out_files(work)
    dest = os.path.join(lp, "image")
    put(program, dest)
    libraries(host, dest)
    stamp(dest, host, version, crt=crt)


def free_bytes(path):
    while not os.path.exists(path):
        path = os.path.dirname(path)
    st = os.statvfs(path)
    return st.f_bavail * st.f_frsize


def build_room(lpi, cfg, work):
    """The room the build wants where WORK is; a Failure saying so when it isn't there: before Steam is asked for the
    game, and again before the build, as the game can take it."""
    have = lpi.lp_build.du(work) if os.path.isdir(work) else 0
    need = max(cfg["build_disk_bytes"] - have, 0)
    free = free_bytes(work)
    if free < need:
        raise Failure("There isn't enough free space for the build in %s: %s free, about %s needed. Free some space "
                      "there, then install again." % (work, lpi.human(free), lpi.human(need)), 4)


def build_stopped(human, work, code):
    """The Failure of a build that ended with CODE: a full disk is said, as the compiler's own word of it is far up."""
    free = free_bytes(work)
    if free < 200 << 20:
        return Failure("The disk is full: %s free in %s. Free some space there, then install again to go on from where it "
                       "stopped." % (human(free), work), code)
    return Failure("The build did not finish (see above). Install again to go on from where it stopped.", code)


def compiler_check(lp, host, say):
    """A Failure when nothing on this PC can build the game."""
    import lp_build_linux
    problem = lp_build_linux.compiler_problem(os.path.join(lp, "tools"), host, say)
    if problem:
        raise Failure(problem, 2)


def build_time():
    """How long it takes, as the setup and the window say it."""
    return ("The first build takes about 8 minutes on a 4-core PC." if rsi().runs_as_is() else
            "On a Raspberry Pi 5 the whole setup takes about 4 hours; a faster PC takes less.")


def build_names(lpi):
    """What the setup makes in the build's folder (rs_places.delete_build). Where nothing here can make the code image
    again (no seed), an image stays."""
    return ["lp", "dlls", "venv", "wheels"] + (["image"] if lpi.seed_file() else [])


def setup(args, run_child=None):
    """setup --learn-play: learn-play.sh's steps, on Linux. The applications menu's entry is the caller's to write, as
    for the Mac game: the window's, where its box is on, or main's in a terminal."""
    r = rsi()
    r.processor_check()
    r.openssl_check()
    home = r.home_folder(args.home)
    lp = home_of(home)
    os.environ["LP_HOME"] = lp  # (lp_build.default_home: the copy, the download's note)
    os.environ["RS_NATIVE_HOME"] = home
    gamefiles, lpi = tools()
    cfg = lpi.load_config()
    lines = args.progress_lines
    progress = gamefiles.Progress(lines)
    say = progress.say
    r.no_game(lp, "learn-play")
    own_ini, came_ini = inis(lp)
    rs_places.before_setup(lp, getattr(args, "game_files", None))
    first = r.no_settings_yet(lp, installed(lp), own_ini)
    host = host_dir()
    lp_driver.choose_crt(host)  # (what the build takes of Microsoft's: lp_build.translated)
    delete = getattr(args, "delete_build", False)
    before = rs_places.choose_build(lp, getattr(args, "build_dir", None))
    build_dir_there(lp)
    build = build_dir(lp)
    work = os.path.join(build, "lp")
    build_path_check(work, "Learn & Play", home)
    rs_places.can_make(build)
    img = os.path.join(build, "image", "Rocksmith2014.exe")
    made = os.path.isfile(img) and not lpi.image_problem(cfg, img)
    if not made and not lpi.seed_file():  # (said before Steam is asked for the game, not after its download)
        raise Failure(NO_SEED, 2)
    build_room(lpi, cfg, work)
    compiler_check(lp, host, say)
    say("RS Re-ARMed for the Windows game (Learn & Play).")
    say("On this PC the setup builds Learn & Play from the game's own code. %s The build needs about %s "
        "free, and keeps about %s." % (build_time(), lpi.human(cfg["build_disk_bytes"]),
                                       lpi.human(KEEPS_INSTALLED if delete else KEEPS)))
    given = getattr(args, "steam", None)
    steam, why = r.steam_choice(given, r.recorded_steam(lp))
    for line in r.describe_steams(steam, why):
        say(line)
    # 1. the game, 1a. the DLC, 1b. the copy
    say("== The Windows game (Learn & Play)")
    guide = gamefiles.Guide(lines)
    game = lp_game(gamefiles, lpi, cfg, steam, args.game, progress, guide, download=not args.no_download)
    say("game: %s" % game)
    if args.game and not args.no_dlc:
        say(r.FOLDER_NO_DLC)
    if not args.game and not args.no_dlc and not args.no_download and os.environ.get("RS_DLC_FETCH", "1") != "0":
        say("== Your DLC")
        try:
            gamefiles.DlcFetch(steam, os.path.join(lp, "dlc-fetched.json"), gamefiles.Progress(lines),
                               gamefiles.Guide(lines), 120.0, game=gamefiles.GAME_LP).run()
        except (gamefiles.Failure, OSError) as e:
            say("note: the DLC was not downloaded (%s). A refresh gets it later." % e)
    say("== The app's own copy of the game files")
    try:
        game = lpi.game_copy(cfg, steam, game, os.path.join(lp, "game"), progress=gamefiles.Progress(lines))
    except lpi.Failure as e:
        raise Failure(str(e), e.code or 1)
    # 2. Microsoft's DLLs, where the build takes any
    rs_places.claim_build(lp, build)
    dlls = os.path.join(build, "dlls")
    redist = lpi.Redist(cfg, dlls, steam, progress=lpi.Progress(lines))
    if redist.dlls:
        say("== Microsoft libraries")
        try:
            redist.run()
        except lpi.Failure as e:
            raise Failure(str(e), e.code or 1)
    else:
        shutil.rmtree(dlls, ignore_errors=True)  # (an earlier setup's)
    # 3. the code image
    py = python_env(build, progress)
    say("== Code image")
    if made:
        say("(made by an earlier run; delete it to make it again)")
    else:
        try:
            lpi.game_image(cfg, game, img, py, report=os.path.join(build, "image", "report.txt"),
                           progress=lpi.Progress(lines))
        except lpi.Failure as e:
            raise Failure(str(e), e.code or 1)
        problem = lpi.image_problem(cfg, img)
        if problem:
            raise Failure(problem)
    say("code image: %s" % img)
    try:  # the copy reads its archives with what the image holds (gamefiles.py)
        gamefiles.key_from_image(game, img, gamefiles.Progress(lines))
    except gamefiles.Failure as e:
        raise Failure(str(e))
    # 4. the build
    say("== Building the game (translating it the first time takes most of the time; a stopped run continues)")
    build_room(lpi, cfg, work)
    keep_build_dir(lp, build)
    os.makedirs(work, exist_ok=True)
    import rs_settings
    rs_settings.build_environment(lp, os.environ)
    argv = lp_driver.build_argv(work, img, dlls, game, py, host, os.path.join(lp, "tools"),
                                getattr(args, "jobs", None), lines)
    code = (run_child or lines_through)(argv, progress)
    if code:
        raise build_stopped(lpi.human, work, code)
    r.make_title_logo(lp, say)
    r.menu_overlay(lp, made=True, edition="learn-play")
    # 5. the install
    say("== Installing")
    version = r.version()
    install(lp, work, host, game, version)
    rs_places.after_build(lp, build, before, build_names(lpi), delete, say)
    if first:
        r.light_picture(lp, came_ini, own_ini, "[Renderer.Win32]", say)
    say("Learn & Play is set up in %s. Custom songs go in %s, as PC archives (*_p.psarc)."
        % (lp, os.path.join(game, "dlc")))
    return 0


def refresh(args):
    """refresh --learn-play: the account's new DLC, and the copy synced with the folders it was made from, as the Mac's
    learn-play.sh --refresh; the title logo made again when a new static.psarc took it."""
    r = rsi()
    r.openssl_check()
    home = r.home_folder(args.home)
    lp = home_of(home)
    os.environ["LP_HOME"] = lp
    gamefiles, lpi = tools()
    lines = args.progress_lines
    progress = gamefiles.Progress(lines)
    dest = os.path.join(lp, "game")
    rs_places.before_setup(lp, getattr(args, "game_files", None))
    if not os.path.isdir(os.path.join(dest, gamefiles.META)):
        raise Failure("There is no copy of Learn & Play's files in %s yet: install it first (setup --learn-play)."
                      % lp, 3)
    r.no_game(lp, "learn-play")
    rs_places.move(lp, "learn-play", progress)
    info = gamefiles.read_json(os.path.join(dest, gamefiles.META, gamefiles.SOURCE_INFO)) or {}
    steam = info.get("steam")
    if steam and not args.no_dlc and os.environ.get("RS_DLC_FETCH", "1") != "0":
        try:  # never fails the refresh: what is missing comes with a later one
            gamefiles.DlcFetch(steam, os.path.join(lp, "dlc-fetched.json"), gamefiles.Progress(lines),
                               gamefiles.Guide(lines), 30.0, game=gamefiles.GAME_LP).run()
        except (gamefiles.Failure, OSError) as e:
            progress.say("note: the DLC was not downloaded (%s)." % e)
    try:
        gamefiles.refresh(dest, progress)
    except gamefiles.Failure as e:
        raise Failure(str(e), e.code or 1)
    r.make_title_logo(lp, progress.say)
    r.menu_overlay(lp, made=True, edition="learn-play")
    return 0


# --- the start ---------------------------------------------------------------------------------------------------

def inis(lp):
    """Learn & Play's two Rocksmith.ini: (the game's own writes, the one its files came with)."""
    return [os.path.join(lp, *d, "Rocksmith.ini") for d in (("userdata", "game"), ("game",))]


def latency_ini(lp, latency):
    """The Rocksmith.ini Learn & Play reads, with LATENCY as its [Audio] LatencyBuffer (None: as it is): the game's own
    writes, in userdata/game (win-x86/shims/win32_kfile.c), else the one its files came with, which stays as it came.
    Where there is neither, the game makes one at its first start, and the next start sets it."""
    own, came = inis(lp)
    path = next((p for p in (own, came) if os.path.isfile(p)), own)
    if not latency or not os.path.isfile(path):
        return path
    rsi().ini_with(path, own, {"[Audio]": ("LatencyBuffer", latency)})
    return own if os.path.isfile(own) else path


def run(args, execve=os.execve, run_child=None):
    r = rsi()
    r.processor_check()
    home = r.home_folder(args.home)
    lp = home_of(home)
    rs_places.check(lp)
    if not installed(lp):
        raise Failure("RS Re-ARMed Learn & Play is not set up in %s yet: open the installer%s and click Install "
                      "(or run setup --learn-play)."
                      % (lp, ", choose Game: Learn & Play" if r.mac_game_here(home) else ""), 3)
    import rs_mods
    if rs_mods.told_too_old(lp):
        return r.installer(args)
    with r.one_game(lp, "learn-play", by_name=True):
        start_game(args, home, lp, execve, run_child)


def start_game(args, home, lp, execve, run_child):
    """run(), once no other start or game is there: this process becomes the game."""
    r = rsi()
    steam, why = r.steam_choice(getattr(args, "steam", None), r.recorded_steam(lp))
    host = None
    try:
        host = host_dir()
    except Exception:  # noqa: BLE001  (no program of this build's: the one linked before runs)
        pass
    version = r.version()
    notes = ["[steam] Steam's folder: %s (%s; %s)" % (r.tilde(steam), r.STEAM_NAMES[r.steam_kind(steam)], why)]
    older = not host  # the program that starts now is an earlier version's
    if host and (relink_needed(lp, host) or linked(lp).get("crt") != crt_wanted(lp, host)):
        gamefiles, _ = r.the_tools()
        older = True
        r.starting(NAME)
        try:
            relink(lp, host, gamefiles.Progress(False), version, run_child)
            older = False
        except r.Failure as e:  # (the program linked before is there, with its own libraries: it starts as it was)
            if e.code == 3:  # (to be built again: said in a window too, as a start from the menu has no terminal)
                r.tell("%s. The version built before starts now." % e, error=False)
            else:
                notes.append("[lp] not linked again for %s: %s. The program linked before starts instead."
                             % (version, e))
        except OSError as e:  # (the program's or a library's copy: the disk full, say)
            notes.append("[lp] not linked again for %s: %s. The program linked before starts instead." % (version, e))
    elif host:
        why_not = new_libraries(lp, host, version)
        if why_not:
            notes.append("[lp] this version's libraries were not put beside Learn & Play's program: %s" % why_not)
    env = dict(os.environ)
    env["RS_NATIVE_HOME"] = home
    env["LP_HOME"] = lp
    env["RS_STEAM_DIR"] = steam
    env.setdefault("SDL_APP_ID", APP_ID)
    os.makedirs(os.path.join(lp, "logs"), exist_ok=True)

    def seed_log(line):
        with open(os.path.join(lp, "logs", "seed.log"), "a", encoding="utf-8") as f:
            f.write(line + "\n")
    if env.get("RS_NATIVE_SEED", "1") != "0":
        try:
            r.seed_saves(lp, steam, seed_log)
        except OSError as e:
            notes.append("[saves] Steam's saves were not copied: %s" % e)
    r.no_credentials(lp)
    # A switch of the program's is the environment's, else options.env's, as the program reads them (lp_settings.c); of
    # the start's own, some have another default on a Steam Deck
    import rs_settings
    options = rs_settings.read_options(lp)

    def setting(key):
        return env.get(key) or options.get(key) or rs_settings.machine_default(key)
    # The menu overlay made again by a newer AppImage's cache_overlay.py, and when Players (RS_MODS_PLAYERS: 4 when not
    # set) has been changed since it was made, as the Mac game's start does it (and the Mac's Learn & Play, in
    # lp_main.c). Where the files of players 3 and 4 could not be made, the program starts for two and says so
    # (players_overlay in lp_main.c). A program that could not be linked again keeps its own version's overlay
    note = r.menu_overlay(lp, edition="learn-play", players=setting("RS_MODS_PLAYERS") in ("", "3", "4"), older=older)
    if note:
        notes.append(note)
    # The game's output in logs/last-run.log, the run before's kept as previous-run.log, as the Mac game's start
    # keeps it (on the Mac the program keeps its own: lp_main.c); LP_LOG_TO, the program's file instead, wins
    if not env.get("LP_LOG_TO"):
        r.run_log(os.path.join(lp, "logs"), NAME)
    program = os.path.join(lp, "image", PROGRAM)
    import rs_shaders
    note = rs_shaders.before_start(env, lp, "learn-play", os.path.join(lp, "image", "lp_game.exe"), os.path.join(lp, "game"),
                                   os.path.dirname(host) if host else None, lambda: r.starting(NAME))
    if note:
        notes.append(note)
    import rs_cards
    rs_cards.before_start(env, notes, setting(rs_cards.KEY))
    # The Performance overlay (RS_METAL_HUD=1) is MangoHud around the program, as for the Mac game
    argv = r.with_hud([program] + list(args.rest), env, notes, on=setting("RS_METAL_HUD") == "1")
    # What else the Mac game's start does around its program: the latency buffer in the game's Rocksmith.ini, and for
    # the run PipeWire's minimum buffer and Wi-Fi's power saving, each put back by a helper when the game ends
    try:
        ini = latency_ini(lp, r.latency_buffer(setting("RS_LATENCY_BUFFER")))
    except OSError as e:  # (the disk full, say: the game starts with the file as it is)
        notes.append("[audio] the latency buffer was not set in Rocksmith.ini: %s" % e)
        ini = latency_ini(lp, None)
    switches = {k: setting(k) for k in ("RS_AUDIO_MIN_QUANTUM", "RS_AUDIO_FRAMES", "RS_WWISE_BLOCK",
                                       "RS_AUDIO_ONE_CALLBACK", "RS_WIFI_POWER_SAVE_OFF")}
    r.lower_quantum(os.path.dirname(ini), switches, notes)
    with contextlib.suppress(OSError):  # (the mark is the home's: the Mac game's start's too)
        os.makedirs(os.path.join(home, "logs"), exist_ok=True)
    r.wifi_awake(switches, notes, mark=r.wifi_mark(home))
    for line in notes:
        os.write(2, (line + "\n").encode())
    execve(argv[0], argv, env)


def status(home, out):
    lp = home_of(home)
    out.write("Learn & Play: %s (%s)\n" % ("installed" if installed(lp) else "not installed", lp))
    if linked(lp):
        out.write("Learn & Play's program: linked for %s\n" % linked(lp).get("version"))


def menu_entry(home):
    """Learn & Play's entry in the applications menu, as RS Re-ARMed's (rs_install.menu_entry) and on its own: the
    same program, run --learn-play; the window is Learn & Play's own (APP_ID). The Mac game's entry is the Mac game's
    setup's, as on the Mac, where Learn & Play's install adds its own app alone."""
    r = rsi()
    command, data = r.menu_command(home)  # (the AppImage kept in app/ and the icon, as for the Mac game)
    entry = os.path.join(data, "applications", APP_ID + ".desktop")
    discrete = "PrefersNonDefaultGPU=true\nX-KDE-RunOnDiscreteGpu=true\n" if r.hybrid_laptop() else ""
    with open(entry + ".new", "w", encoding="utf-8") as f:
        f.write("[Desktop Entry]\nType=Application\nName=%s\nGenericName=Rocksmith 2014 Learn & Play\n"
                "Comment=Rocksmith 2014 Learn & Play, from your own Steam copy of the game\nExec=%s run --learn-play\n"
                "Icon=%s\nTerminal=false\nCategories=Game;Music;\nKeywords=rocksmith;guitar;bass;\n"
                "StartupWMClass=%s\n%sActions=installer;\n\n[Desktop Action installer]\nName=Installer and Settings\n"
                "Exec=%s installer\n" % (NAME, command, r.entry_icon(data), APP_ID, discrete, command))
    os.replace(entry + ".new", entry)
    r.menu_updated(os.path.dirname(entry))
    return "%s is in the applications menu (%s)." % (NAME, entry)
