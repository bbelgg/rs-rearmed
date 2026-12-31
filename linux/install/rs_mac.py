"""The Mac game on arm64 Linux (a beta): its x86-64 code can't run there, so the setup builds its program on the
player's PC from their own copy of the game, as Learn & Play's is built (rs_lp.py), with the Mac game's names and
folders. rs_install.py's setup does steps 1 to 3 as on x86-64, and these after them:

    rs_install.py setup     1-3. as on x86-64: the Mac game, its code decrypted into image/, the DLC, the copy, the
                                 title logo and the menus' overlay, and RAD's Bink library into image/
                            4. the build (mac_driver.py: translated, compiled and linked on this PC), with a Python
                               of its own for the translator (capstone)
                            5. the install: the program and the libraries it loads into image/, beside the image
    rs_install.py run       the game (linked again first when the AppImage's mac-host.o is another, and the
                            libraries beside it replaced when the AppImage's are others)

What it adds to the home, as Learn & Play's adds to learn-play/:

    image/       beside the decrypted image: rs-rearmed (the program built here), the AppImage's libraries it loads
                 (libsteam_api.so, the renderer's, Cg, the videos' libRSBink.so, SDL 3, the sound servers' modules),
                 and .linked
    build/       the build's files: mac/ (the translated game kept for a relink and a rerun), venv/, wheels/
                 ($RS_BUILD_DIR/mac-arm64 when set, and from then on, as build-dir in the home records it)
    tools/       a compiler the build downloaded, if one is ever offered here

RS_BUILD_BINK=1 (a developer's) has the game's own video library, RAD's, translated and built into the program too, as
LP_BUILD_BINK does for Learn & Play: a start with RS_NATIVE_BINK=0 then plays the videos with it.
"""
import os
import platform
import shutil
import sys

import mac_driver
import rs_lp
import rs_places
import rs_settings

PROGRAM = mac_driver.PROGRAM
HOST_PART = "mac-host.o"
LINKED = rs_lp.LINKED  # in image/: what the program was linked with (relink_needed)
LIBRARIES = ("libsteam_api.so", "libRSOpenGL.so", "libRSSystemGL.so", rs_lp.VULKAN, "libCg.so", "libRSBink.so",
             "libSDL3.so.0")  # and libRSAudio*
HOST = "mac-game"  # the AppImage's usr/lib/rs-rearmed/mac-game, the repository's build/linux/mac-game
BUILD_NAMES = ("mac", "venv", "wheels")  # what the setup makes in the build's folder (rs_places.delete_build)
RELINK_LOG = "relink.log"  # in logs/: the last start's relink, which runs before last-run.log is opened


def rsi():
    import rs_install
    return rs_install


def Failure(msg, code=1):
    return rsi().Failure(msg, code)


# --- folders -------------------------------------------------------------------------------------------------

def build_dir(home):
    """The build's folder: $RS_BUILD_DIR/mac-arm64, or the one an earlier setup was given that way, else build/ in the
    home, as Learn & Play's is chosen (rs_lp.build_dir)."""
    return rs_lp.build_dir(home, "mac-arm64")


def work_dir(home):
    return os.path.join(build_dir(home), "mac")


def find_host():
    """mac-host.o and what goes with it: $MAC_HOST_DIR, else a packaged build's usr/lib/rs-rearmed/mac-game, else the
    repository's build/linux/mac-game; None where this build has none. The libraries the program loads are in its
    parent folder."""
    here = os.path.dirname(os.path.abspath(rsi().__file__))
    for p in (os.environ.get("MAC_HOST_DIR"), os.path.join(here, "..", "..", "lib", "rs-rearmed", HOST),
              os.path.join(here, "..", "..", "build", "linux", HOST)):
        if p and os.path.isfile(os.path.join(p, HOST_PART)):
            return os.path.abspath(p)
    return None


def host_dir():
    """find_host's folder; a Failure for a build without it (MAC_GAME=0), which reaches a player only where another
    build set the Mac game up (offered)."""
    host = find_host()
    if not host:
        raise Failure("This copy of RS Re-ARMed was made without the Mac game, so it can't build it. To install it "
                      "again, use the AppImage of a release. The game built before still plays.", 2)
    return host


def program(home):
    """The program the setup built: $RS_REARMED_BIN, else image/rs-rearmed."""
    for p in (os.environ.get("RS_REARMED_BIN"), os.path.join(home, "image", PROGRAM)):
        if p and os.path.isfile(p) and os.access(p, os.X_OK):
            return os.path.abspath(p)
    raise Failure("The Mac game is not built in %s yet: install it (Install in the installer's window, or setup)."
                  % home, 3)


def installed(home):
    """The program is built and in image/ (the copy and the image are rs_install.set_up's)."""
    return os.path.isfile(os.path.join(home, "image", PROGRAM)) and os.path.isfile(os.path.join(home, "image", LINKED))


def offered(home):
    """The Mac game is a choice here: it is set up in HOME, or this build can build its program (it has the
    program's part, mac-host.o). An AppImage built without it has Learn & Play alone."""
    return installed(home) or find_host() is not None


# --- the build -----------------------------------------------------------------------------------------------

def config():
    """The Mac game's figures (tools/targets/mac-x64/target.toml): the build's time and room among them."""
    gamefiles, _ = rsi().the_tools()
    return gamefiles._flat_toml(os.path.join(rsi().TOOLS, "targets", "mac-x64", "target.toml"))


def human(n):
    for unit, size in (("GB", 1 << 30), ("MB", 1 << 20)):
        if n >= size:
            return "%.1f %s" % (n / size, unit)
    return "%d KB" % (n >> 10)


def wheels():
    """The translator's one package (capstone), as Learn & Play's build gets it."""
    return [w for w in rs_lp.WHEELS_FOR.get(platform.machine(), rs_lp.WHEELS) if w[0] == "capstone"]


def du(top):
    n = 0
    for d, _, files in os.walk(top):
        for f in files:
            try:
                n += os.lstat(os.path.join(d, f)).st_size
            except OSError:
                pass
    return n


def build_room(cfg, work):
    """The room the build wants where WORK is; a Failure saying so when it isn't there: before Steam is asked for the
    game, and again before the build, as the game can take it."""
    have = du(work) if os.path.isdir(work) else 0
    need = max(cfg["build_disk_bytes"] - have, 0)
    free = rs_lp.free_bytes(work)
    if free < need:
        raise Failure("There isn't enough free space for the build in %s: %s free, about %s needed. Free some space "
                      "there, then install again." % (work, human(free), human(need)), 4)


def compiler_here():
    """A compiler the build would try is on this PC ($RS_CC, clang, gcc or cc): checked before Steam is asked, as the
    build is the last step. Whether it builds the game's code is the build driver's test (mac_build_linux.py)."""
    return bool(os.environ.get("RS_CC")) or any(shutil.which(c) for c in ("clang", "gcc", "cc"))


def build_path_check(home):
    """The build's folder has no space in its path, as Learn & Play's (rs_lp.build_path_check)."""
    rs_lp.build_path_check(work_dir(home), "The Mac game", home)


def intro(home, say, delete=False):
    """What the build takes, said before the game is fetched (the setup's first lines); a Failure where the build
    could not run. DELETE: the build's files go once the game is installed."""
    rs_lp.build_dir_there(home)
    build_path_check(home)
    rs_places.can_make(build_dir(home))
    if not compiler_here():
        raise Failure("Building the Mac game needs a C compiler, and this PC has none. Install clang or gcc from your "
                      "distribution's packages, then install again.", 2)
    cfg = config()
    build_room(cfg, work_dir(home))
    say("On this PC the setup builds the Mac game from the game's own code. %s It needs about %s free, and keeps "
        "about %s." % (build_time(cfg), human(cfg["build_disk_bytes"]),
                       human(cfg["app_disk_bytes"] + (0 if delete else cfg["cache_disk_bytes"]))))


def build_time(cfg):
    """How long the first build takes, as the setup and the window say it (target.toml)."""
    return ("The first build takes about %d minutes on an M1 MacBook Air, and may take hours on a Raspberry Pi."
            % cfg["build_minutes"])


def build(home, image, args, progress, run_child=None, before=None):
    """Steps 4 and 5: the program built from IMAGE and installed into image/. RUN_CHILD: the driver's run, for the
    tests (rs_lp.lines_through). BEFORE: the folder of the build before this one (rs_places.choose_build)."""
    say = progress.say
    host = host_dir()
    build = build_dir(home)
    work = work_dir(home)
    say("== Building the Mac game for this PC (this can take hours on a small PC)")
    build_path_check(home)
    build_room(config(), work)
    rs_places.claim_build(home, build)
    rs_lp.keep_build_dir(home, build)
    py = rs_lp.python_env(build, progress, wheels=wheels())
    os.makedirs(work, exist_ok=True)
    rs_settings.build_environment(home, os.environ)
    bink = os.path.join(home, "image", rsi().BINK_LIBRARY) if os.environ.get("RS_BUILD_BINK") == "1" else None
    argv = mac_driver.build_argv(work, image, py, host, os.path.join(home, "tools"), getattr(args, "jobs", None),
                                 args.progress_lines, bink)
    code = (run_child or rs_lp.lines_through)(argv, progress)
    if code:
        raise rs_lp.build_stopped(human, work, code)
    say("== Installing")
    install(home, work, host, rsi().version())
    rs_places.after_build(home, build, before, BUILD_NAMES, getattr(args, "delete_build", False), say)


def install(home, work, host, version):
    """What the build made into image/, beside the image: the program and the libraries it loads (its rpath is its
    own folder), each put in place whole, then .linked."""
    out = mac_driver.out_dir(work)
    if not os.path.isfile(os.path.join(out, PROGRAM)):
        raise Failure("No %s: the build did not finish. Install again." % os.path.join(out, PROGRAM))
    dest = os.path.join(home, "image")
    os.makedirs(dest, exist_ok=True)
    put(os.path.join(out, PROGRAM), dest)
    libraries(host, dest)
    stamp(dest, host, version)
    return dest


put = rs_lp.put


def libraries(host, dest):
    """The AppImage's libraries the program loads, beside it in DEST (rs_lp.libraries)."""
    rs_lp.libraries(host, dest, LIBRARIES)


def stamp(dest, host, version):
    rs_lp.stamp(dest, host, version, HOST_PART, LIBRARIES)


# --- the start -----------------------------------------------------------------------------------------------

def relink_needed(home, host):
    """The program was linked with another mac-host.o than this build's (an AppImage of another version)."""
    return rs_lp.relink_needed(home, host, HOST_PART)


def libraries_changed(home, host):
    """This build's libraries are not those beside the program (a release that changed one and not mac-host.o)."""
    return rs_lp.libraries_changed(home, host, LIBRARIES)


def relink(home, host, progress, version, run=None):
    """The program linked again with this build's mac-host.o, and this build's libraries put beside it."""
    if rs_lp.build_away(home):
        raise Failure(rs_lp.CONNECT % rs_lp.build_away(home), 3)
    work = work_dir(home)
    progress.say("The Mac game's program is linked again for this version of RS Re-ARMed (%s)" % version)
    code = (run or rs_lp.lines_through)(mac_driver.relink_argv(work, host, os.path.join(home, "tools"),
                                                               progress.lines), progress)
    if code in (mac_driver.EXIT_NO_LINK, mac_driver.EXIT_REBUILD):
        raise Failure("This version of RS Re-ARMed needs the Mac game built again. Open the installer, choose Game: "
                      "Rocksmith 2014 for Mac and click Install Again", 3)
    if code:
        raise Failure("The game's program could not be linked again", code)
    dest = os.path.join(home, "image")
    put(os.path.join(mac_driver.out_dir(work), PROGRAM), dest)
    libraries(host, dest)
    stamp(dest, host, version)


def before_start(home, notes, run_child=None):
    """At a start: the program linked again when the AppImage is another version, or only the libraries beside it
    replaced when mac-host.o is the same and they are not. A relink that fails leaves the program linked before,
    which starts as it was: a note, or, when the game is to be built again, a window too. True when the program is this
    version's; False when an earlier version's starts."""
    r = rsi()
    host = find_host()
    if not host:
        return False
    version = r.version()
    if not relink_needed(home, host):
        why_not = rs_lp.new_libraries(home, host, version, HOST_PART, LIBRARIES)
        if why_not:
            notes.append("[mac] this version's libraries were not put beside the game's program: %s" % why_not)
        return True
    gamefiles, _ = r.the_tools()
    path = os.path.join(home, "logs", RELINK_LOG)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    r.starting(r.game_name())
    with open(path, "w", encoding="utf-8") as log:  # (before last-run.log is opened: a start from the menu has no
        # terminal, and the driver's lines would go nowhere)
        try:
            relink(home, host, gamefiles.Progress(False, stream=Tee(log, sys.stdout)), version, run_child)
            return True
        except r.Failure as e:
            log.write("%s\n" % e)
            if e.code == 3:  # (said in a window too, as a start from the menu has no terminal)
                r.tell("%s. The version built before starts now." % e, error=False)
            else:
                notes.append("[mac] not linked again for %s: %s (logs/%s). The program linked before starts instead."
                             % (version, e, RELINK_LOG))
        except OSError as e:  # (the program's or a library's copy: the disk full, say)
            log.write("%s\n" % e)
            notes.append("[mac] not linked again for %s: %s. The program linked before starts instead."
                         % (version, e))
    return False


class Tee:
    """A stream to a log and to the terminal (or wherever stdout goes), for gamefiles.Progress: its lines, not its
    status line rewritten in place."""

    def __init__(self, *streams):
        self.streams = streams

    def write(self, text):
        for s in self.streams:
            try:
                s.write(text)
            except (OSError, ValueError):
                pass

    def flush(self):
        for s in self.streams:
            try:
                s.flush()
            except (OSError, ValueError):
                pass

    def isatty(self):
        return False


def status(home, out):
    st = rs_lp.linked(home)
    out.write("the game's program: built on this PC, linked for %s\n" % st.get("version") if st else
              "the game's program: not built\n")
