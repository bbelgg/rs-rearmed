"""Learn & Play on Linux: what its setup (rs_lp.py) and its build driver (lp_build_linux.py, beside this file) agree on.
The setup gets the game, its DLLs, its code image and a Python with the build's packages, and installs what the
driver made; the driver chooses the compiler, translates, compiles and links. Neither reaches into the other: this
is all they share.

    python3 -I lp_build_linux.py build WORK --image EXE --dlls DIR --game DIR --py PYTHON --host DIR --tools DIR
                                     [--jobs N] [--progress-lines]
        the game's code image EXE (the setup's, checked against target.toml's image_sha256) and the DLLs in DIR
        (msvcr100, msvcp100, d3dx9_42, D3DCompiler_42 rebased: lp_install.py redist) translated, compiled with the
        player's clang, else gcc, else a pinned clang it downloads once into --tools, and linked with --host's
        lp-host.o by its lp-link.sh. --game: the copy of the game files (learn-play/game). --py: a Python with
        win-x86/install/requirements.txt's packages (the setup's). Resumable; each translation is kept by its key.
        Makes WORK/out/rs2014_lp (the program), WORK/out/lp_game.exe (the image it runs) and WORK/out/dlls/ (the DLLs
        it loads), and keeps in WORK what a relink needs.
    python3 -I lp_build_linux.py relink WORK --host DIR --tools DIR [--progress-lines]
        WORK/out/rs2014_lp linked again from what the build kept, with --host's lp-host.o: an AppImage of another
        version has another one. It runs as the game starts, so it links and does nothing else: it translates and
        compiles nothing, whatever compiler or Python is there now, and downloads nothing. Exit 3 when what a relink
        needs is not there (cleaned, or never built); exit 4 when what the kept archives were compiled against has
        changed (the translator, the hook tables, the runtime's headers, the built-in fixes' list): either way, a
        build. On a failure the setup starts the program linked before, which has its own libraries.
    Both: exit 0 done, 1 failed (said on stdout), 130 stopped; with --progress-lines, "progress F LABEL" lines and
    the rest as lines to show (gamefiles.Progress's format), as the setup's own steps write them.

--host: the folder with lp-host.o and lp-link.sh (the AppImage's usr/lib/rs-rearmed/learn-play, or the build's
build/linux/learn-play); the libraries the program links with (libRSOpenGL.so) are in its parent folder, which is
LP_LIBS for lp-link.sh. --tools: <home>/learn-play/tools, where a downloaded compiler is kept between setups.
"""
import os
import sys

SCRIPT = "lp_build_linux.py"
EXIT_NO_LINK = 3  # relink: nothing to link from, build instead
EXIT_REBUILD = 4  # relink: the kept archives were translated another way, build instead
PROGRAM = "rs2014_lp"
IMAGE = "lp_game.exe"


def script():
    return os.path.join(os.path.dirname(os.path.abspath(__file__)), SCRIPT)


def build_argv(work, image, dlls, game, py, host, tools, jobs=None, lines=False):
    argv = [sys.executable, "-I", script(), "build", work, "--image", image, "--dlls", dlls, "--game", game,
            "--py", py, "--host", host, "--tools", tools]
    return argv + (["--jobs", str(jobs)] if jobs else []) + (["--progress-lines"] if lines else [])


def relink_argv(work, host, tools, lines=False):
    return [sys.executable, "-I", script(), "relink", work, "--host", host, "--tools", tools] + \
        (["--progress-lines"] if lines else [])


def out_files(work):
    """(the program, the image, the DLLs' folder) a build or relink made in WORK."""
    out = os.path.join(work, "out")
    return os.path.join(out, PROGRAM), os.path.join(out, IMAGE), os.path.join(out, "dlls")
