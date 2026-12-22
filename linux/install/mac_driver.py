"""The Mac game on arm64 Linux: what its setup (rs_mac.py) and its build driver (mac_build_linux.py, beside this file)
agree on, as lp_driver.py is Learn & Play's. The setup gets the game, decrypts its code and makes a Python with the
translator's package, and installs what the driver made; the driver chooses the compiler, translates, compiles and
links. Neither reaches into the other: this is all they share.

    python3 -I mac_build_linux.py build WORK --image IMAGE --py PYTHON --host DIR --tools DIR [--jobs N]
                                      [--bink FILE] [--progress-lines]
        the decrypted image IMAGE (the setup's image/Rocksmith2014_x64_decrypted) translated, compiled with the
        player's clang, else gcc, and linked with --host's mac-host.o by its mac-link.sh. --py: a Python with capstone
        (the setup's). --bink: the game's own video library (the setup's image/libBink2Macx64.dylib), translated too;
        without it, or with one that can't be, the program has no videos. Resumable; the translated game is kept by
        its key, and so is the library. Makes WORK/out/rs-rearmed (the program) with the libraries it loads beside
        it, and keeps in WORK what a relink needs.
    python3 -I mac_build_linux.py relink WORK --host DIR --tools DIR [--progress-lines]
        WORK/out/rs-rearmed linked again from what the build kept, with --host's mac-host.o: an AppImage of another
        version has another one. It runs as the game starts, so it links (and makes the thunks again where they have
        changed) and does nothing else: it translates and compiles none of the game, and downloads nothing. Exit 3
        when what a relink needs is not there (cleaned, or never built); exit 4 when what the kept archive was
        compiled against has changed (the translator, the hook tables, the runtime's headers, the override modules)
        or the thunks can't be made again: either way, a build. On a failure the setup starts the program linked
        before, which has its own libraries.
    Both: exit 0 done, 1 failed (said on stdout), 130 stopped; with --progress-lines, "progress F LABEL" lines and
    the rest as lines to show (gamefiles.Progress's format), as the setup's own steps write them.

--host: the folder with mac-host.o, mac-link.sh, libz.a, modules.txt and protos.json (the AppImage's
usr/lib/rs-rearmed/mac-game, or the build's build/linux/mac-game); the libraries the program loads are in its parent
folder, which is MAC_LIBS for mac-link.sh. --tools: <home>/tools, where a downloaded compiler would be kept.
"""
import os
import sys

SCRIPT = "mac_build_linux.py"
EXIT_NO_LINK = 3  # relink: nothing to link from, build instead
EXIT_REBUILD = 4  # relink: the kept archive was made another way, build instead
PROGRAM = "rs-rearmed"


def script():
    return os.path.join(os.path.dirname(os.path.abspath(__file__)), SCRIPT)


def build_argv(work, image, py, host, tools, jobs=None, lines=False, bink=None):
    argv = [sys.executable, "-I", script(), "build", work, "--image", image, "--py", py, "--host", host,
            "--tools", tools]
    return argv + (["--bink", bink] if bink else []) + (["--jobs", str(jobs)] if jobs else []) + (["--progress-lines"] if lines else [])


def relink_argv(work, host, tools, lines=False):
    return [sys.executable, "-I", script(), "relink", work, "--host", host, "--tools", tools] + \
        (["--progress-lines"] if lines else [])


def out_dir(work):
    """The folder a build or relink made the program in, with the libraries it loads beside it."""
    return os.path.join(work, "out")
