#!/usr/bin/env python3
"""The Mac game's program on arm64 Linux, built on the PC that has the game (a beta; docs/linux/ARM64.md): the
game's x86-64 code translated to C by the recompiler's 64-bit route, as the Mac's arm64 app has it
(tools/ws7/recomp/app/build-m4.sh), compiled for arm64 and linked with the rest of the program, which is built without
the game (linux/mac/mac.mk), as Learn & Play's program is (lp_build_linux.py). The setup (rs_mac.py) runs it through
mac_driver.py, which has the commands they agree on, and installs what it makes.

    mac_build_linux.py build WORK --image IMAGE --py PYTHON --host DIR --tools DIR [--bink FILE] [--jobs N]
                             [--progress-lines]
        the setup's build, as Learn & Play's: the lock (WORK/.lock), the tools copied into WORK/kit and run from
        there, the compiler chosen and kept (WORK/compiler.json), stopped with the setup, and the build's files
        deleted at the end but what a relink and a rerun need (RS_KEEP_BUILD=1 keeps everything)
    mac_build_linux.py relink WORK --host DIR --tools DIR [--progress-lines]
        WORK/out's program linked again with --host's mac-host.o (an AppImage of another version has another one),
        the thunks made again where they have changed: no translation, no compile of the game, nothing downloaded.
        Exit 3 when there is nothing to link from (cleaned, or never built), 4 when this AppImage's translator, hook
        tables, runtime headers or override modules differ from what the game was compiled against, or the thunks
        can't be made again here: either way, a build (the program installed before still runs the game)
    mac_build_linux.py build-clean WORK [--all]
        the build's files deleted as a build does; --all: WORK, all of it
    mac_build_linux.py compiler WORK --host DIR --tools DIR [--fetch]
        the compiler the build uses and why
    mac_build_linux.py kit DEST
        (the AppImage's build: linux/Makefile) the files of this repository the build reads, into DEST
    mac_build_linux.py build --image IMAGE --host DIR --work WORK --py PYTHON [--jobs N] [--clang-flags FLAGS]
                             [--bink FILE] [--from translation|thunks|link]
        a developer's build, from the repository as it is, with $CC: no lock, no copy of the tools, nothing deleted

Each build does:
        1. the target's names and skip lists (tools/targets/targets.py gen) into WORK/target;
        2. the skip list of the override modules --host's modules.txt names, in its order (WORK/skip.txt): the game
           functions mac-host.o has in their place are left out of the translation, those only they called dropped,
           the hook points wrapped; and the code nothing reaches with those modules (tools/targets/mac-x64/drops.map:
           online_code, the old online services, and crypto_code, Crypto++) dropped too, a tenth of the game's.
           RS_BUILD_ONLINE=1 builds that in all the same, for developers;
        3. IMAGE translated (gen_image.py, with the Mac's choices: the whole image in x86's memory order, -w
           -DRC_ABI_TRUST, -O2) into WORK/gen, and compiled (its build.ninja, run by lp_build.py's Ninja: no ninja
           needed) into WORK/obj/libgame_rc.a;
        4. each dropped function the translation still calls put back in, and 3 done again, until none is: at most 8
           passes, as build-m4.sh ("image pass N: K dropped addresses still referenced"), here by the ELF names
           (F_<address>; the Mac's are _F_<address>), read from the archive by this file (or $NM);
        5. with --bink, the game's own video library (its libBink2Macx64.dylib, RAD's) translated beside the image
           (tools/ws7/recomp/library/gen_library.py) into WORK/bink and compiled into WORK/obj/libbink_rc.a, with
           its own key: for comparisons, as the project's libRSBink.so plays the videos (a start with
           RS_NATIVE_BINK=0 has them played by this one). One that isn't there or can't be translated whole is left
           out, which is said;
        6. the imports' thunks (gen_thunks.py --host linux: the Darwin layer's prototypes, from --host's protos.json
           where it has one, else from clang's AST) into WORK/obj/thunks.o, and the library's into thunks_bink.o;
        7. mac-link.sh: mac-host.o, the thunks and the archives into WORK/out/rs-rearmed, with the project's libraries
           beside it, from --host's parent folder, where they are when the program runs.
        Resumable: the translation is keyed (WORK/gen/.mac-key: the image, the translator, its Python, the options,
        the skip list, the hook tables, the compiler), and so are the archive (obj/libgame_rc.a.key: and the compiler)
        and the thunks (obj/thunks.o.key); what matches is not made again, and a stopped compile goes on where it
        stopped. The skip list the passes arrive at is kept (WORK/skip.converged.json), so a rerun's first pass is
        its last. --from thunks and --from link (a developer's) start at 6 and 7, from what an earlier build left.

--host: the folder with mac-host.o, mac-link.sh, libz.a, modules.txt and protos.json (make -C linux mac:
build/linux/mac-game; the AppImage's usr/lib/rs-rearmed/mac-game), whose parent has the libraries the program links
with and loads (SDL 3 where the system has none, the Steam library, the renderer's, Cg's and the videos'). --py: a Python with
capstone, for the translator and the thunks. --tools: where a downloaded compiler is kept (<home>/tools).

The compiler of the setup's build, chosen once and kept while it works (WORK/compiler.json), as Learn & Play's: $RS_CC
(and $RS_AR) when set; else the system's clang, preferred, as a compile job takes about half gcc's memory; else its
gcc; else a clang that lp_build_linux.py downloaded, where the AppImage has the sysroot for it. Each is tried first:
a file with the translated C's headers compiled as build.ninja compiles it, put in an archive, linked as mac-link.sh
links and run. A developer's build takes $CC (default cc), which has to make arm64 Linux code (a cross compiler too:
clang --target=aarch64-linux-gnu --sysroot=DIR), and $AR (default ar). Either is told that plain char is signed where
it isn't already, as the shared sources expect (-fsigned-char). A compile runs on each processor thread, or $RS_JOBS or
--jobs of them, as far as they fit in the free memory (lp_build_linux.py's crew, as Learn & Play's do), and more once
more is free. RS_BUILD_FAST=0, or a developer's build: as many jobs as default_jobs says at the start.

Stopped (SIGTERM, SIGHUP), it stops what it started and exits with 130; the next run goes on from there. With
--progress-lines (run by the setup) it is stopped too when the setup ends, however that ends.

Logs in WORK/logs, the steps' times and the sizes in WORK/build.json. The generated C and all that is made from it is
the user's own game: it stays in WORK. Exit status: 0 done, 1 failed (said on stdout), 3 relink: nothing to link
from, 4 relink: to be built again, 64 usage, 130 stopped. Standard library only (the translator's Python has
capstone).
"""
import argparse
import glob
import hashlib
import importlib.util
import json
import os
import re
import shlex
import shutil
import signal
import struct
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
# the repository, or in the AppImage its usr/share/rs-rearmed, where this file is beside rs_install.py and the kit
ROOT = HERE if os.path.isfile(os.path.join(HERE, "tools", "ws7", "recomp", "thunks", "gen_thunks.py")) else \
    os.path.normpath(os.path.join(HERE, "..", ".."))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import lp_build_linux as lbl  # noqa: E402  (Learn & Play's driver: the lock's, the kit's, the compiler's pieces)

RECOMP = os.path.join(ROOT, "tools", "ws7", "recomp")
TARGET = "mac-x64"
EXE = "rs-rearmed"
# build-m4.sh's choices, which build.sh passes to gen_image.py: the whole image in x86's memory order (its TUs with
# -DRC_MO_TSO), the register traffic trusted to the ABI, -O2
TSO_ALL = "100000000-110000000"
TRANSLATE_CFLAGS = "-w -DRC_ABI_TRUST"
OPT = "-O2"
PASSES = 8
# The headers its C includes (the game's parts, their table, the thunks), and how it is compiled: the parts, the rest
INCLUDES = ("rc_gen.h", "rc_hook.h")
FLAGS = (("-DRC_ABI_TRUST", "-DRC_MO_TSO"), ("-DRC_ABI_TRUST",))
# The thunks as the Mac's app compiles them (tools/ws7/recomp/app/build.sh), position independent as the program is
THUNK_CFLAGS = ["-fPIE", "-O2", "-g", "-fno-strict-aliasing", "-ffp-contract=off", "-w", "-DRC_ABI_TRUST"]
# What the program loads from its own folder: the Steam library, the renderer's, Cg and the videos' (src/imports.c), the
# renderer's OpenGL (libRSOpenGL's), SDL 3 where the system has none, and each sound server's module
LIBRARIES = ["libsteam_api.so", "libRSOpenGL.so", "libRSSystemGL.so", "libCg.so", "libRSBink.so", "libSDL3.so.0"]
HOST_FILES = ("mac-host.o", "mac-link.sh", "libz.a", "modules.txt")
PROTOS = "protos.json"  # in --host: the thunks' prototypes (gen_thunks.py --write-protos, made by mac.mk)
STEPS = ("translation", "thunks", "link")
GAME_NAME = re.compile(r"^F_([0-9a-f]+)$")
# The repository's files the build reads (the translator, the thunks' generator, the runtime's headers, the target's
# tables, lp_build.py's Ninja); the AppImage carries them (kit), and the setup's build runs from a copy in WORK/kit
KIT = ["VERSION", "win-x86/install/lp_build.py", "tools/ws7/recomp/xlat/*.py", "tools/ws7/recomp/build/gen_image.py",
       "tools/ws7/recomp/build/gen_image_pe.py",  # (not run: in the translator's key, lp_build.translator_hash)
       "tools/ws7/recomp/library/gen_library.py", "tools/ws7/recomp/library/*.h",
       "tools/ws7/recomp/thunks/__init__.py", "tools/ws7/recomp/thunks/gen_thunks.py",
       "tools/ws7/recomp/thunks/sigs.py", "tools/ws7/recomp/thunks/imports.py", "tools/ws7/recomp/runtime/*.h",
       "tools/ws7/vtables/macho.py", "tools/targets/targets.py", "tools/targets/names/*.list",
       "tools/targets/names/*/*.list", "tools/targets/mac-x64/*", "linux/darwin-imports.tsv"]
EXIT_REFUSED = 5  # gen_library.py's: a library it can't translate whole
LIBRARY = "rc_library_bink"  # what the library's archive has for the runtime, which asks for it weakly (rc_library.h)
EXIT_NO_LINK = 3
EXIT_REBUILD = 4
# What a gcc job takes at the most. Measured on an M1 MacBook Air, two builds of the game at one job with gcc 16: a peak
# of 723 and 685 MB for all of the build's processes. (gcc 11, under emulation: about 0.5 GB for the largest parts.
# Learn & Play's parts take more, lp_build.default_jobs.)
GCC_JOB_MEMORY = 800 << 20
# The weights of the steps in the progress, from the build measured (docs/linux/ARM64.md): the translation (of it
# the no-return analysis, on one core, about two thirds), the compile, the thunks and the link
W_TRANSLATE, W_COMPILE = 0.22, 0.76
W_ANALYSIS = 0.64
# What a compiler is tried with: the translated C's own header (rc_gen.h, at the build's flags), and a program linked
# with it as mac-link.sh links one, position independent, with the libraries it names
PROBE_C = '#include "rc_gen.h"\n' + lbl.PROBE_C
PROBE_FLAGS = ["-fPIE", "-fno-strict-aliasing", "-ffp-contract=off", "-O2", "-w", "-DRC_ABI_TRUST"]
PROBE_LINK = ["-pie", "-rdynamic"]
PROBE_LIBS = ["-l:libGL.so.1", "-l:libasound.so.2", "-l:libstdc++.so.6", "-ldl", "-lm", "-pthread"]


class BuildError(Exception):
    pass


def say_line(msg):
    print(msg, flush=True)


# --- the pieces ------------------------------------------------------------------------------------------------

def modules(host):
    """The override modules mac-host.o has, as modules.txt names them (in build-m4.sh's order)."""
    try:
        with open(os.path.join(host, "modules.txt")) as f:
            names = f.read().split()
    except OSError as e:
        raise BuildError("%s has no modules.txt (make -C linux mac makes it): %s" % (host, e))
    if not names:
        raise BuildError("%s/modules.txt names no module" % host)
    return names


def skip_lines(target_dir, names):
    """The lines of the modules' skip files (tools/targets: ADDRESS, ADDRESS own, ADDRESS drop, ADDRESS wrap), in the
    modules' order, comments left out. A module without one would be linked beside the translation of what it stands in
    for."""
    out = []
    for m in names:
        path = os.path.join(target_dir, "skip", m + ".skip")
        try:
            with open(path) as f:
                text = f.read()
        except OSError:
            raise BuildError("no skip file for the override module %s (%s)" % (m, path))
        out += [ln.strip() for ln in text.splitlines() if ln.strip() and not ln.lstrip().startswith("#")]
    return out


def dead_code(target_dir, names, env):
    """The lines of what nothing in the game reaches once the modules NAMES are in: each MODULE_code group of drops.map
    (tools/targets: skip/MODULE_code.skip). None with RS_BUILD_ONLINE=1 (lp_build.leaves_out is Learn & Play's)."""
    if env.get("RS_BUILD_ONLINE") == "1":
        return []
    return skip_lines(target_dir, [m + "_code" for m in names
                                   if os.path.isfile(os.path.join(target_dir, "skip", m + "_code.skip"))])


def dropped(lines):
    """The addresses the skip list drops (`ADDRESS drop`: neither translated nor in the table)."""
    out = set()
    for ln in lines:
        p = ln.split()
        if len(p) > 1 and p[1] == "drop":
            out.add(int(p[0], 16))
    return out


def referenced(nm_output):
    """The game functions an archive calls and does not have, from `nm -u`: ELF's F_<address>, as gen_image.py names
    a translated function (the Mac's Mach-O names have an underscore before it, which nothing here has)."""
    out = set()
    for line in nm_output.splitlines():
        f = line.split()
        if len(f) >= 2 and f[-2] == "U":
            m = GAME_NAME.match(f[-1])
            if m:
                out.add(int(m.group(1), 16))
    return out


def undrop(lines, addresses):
    """The skip list without the `drop` of each of ADDRESSES: they are translated from the next pass on."""
    out = []
    for ln in lines:
        p = ln.split()
        if not (len(p) > 1 and p[1] == "drop" and int(p[0], 16) in addresses):
            out.append(ln)
    return out


def summary(lines):
    """What a skip list leaves out: (functions the modules stand in for, dropped, hook points, empty ones)."""
    plain, drop, wrap, empty = set(), set(), set(), set()
    kinds = {"drop": drop, "wrap": wrap, "empty": empty}
    for ln in lines:
        p = ln.split()
        kinds.get(p[1] if len(p) > 1 else "", plain).add(int(p[0], 16))
    return len(plain - drop - wrap - empty), len(drop), len(wrap - drop), len(empty)


def compiler(env=None):
    """$CC as words, told that plain char is signed (the shared sources are written for x86-64's and the Mac's arm64's
    signed char; arm64 Linux's is unsigned)."""
    env = os.environ if env is None else env
    cc = shlex.split(env.get("CC") or "cc")
    if not any(w in ("-fsigned-char", "-funsigned-char") for w in cc):
        cc.append("-fsigned-char")
    return cc


def ast_clang(cc, clang_flags=None):
    """The clang that reads the thunks' prototypes, and its flags: $CC's own where it is a clang (the same headers and
    target), else plain `clang`; and $CC's target and sysroot, the words that make it a cross compiler, unless
    CLANG_FLAGS (words) are given."""
    clang = [cc[0]] if os.path.basename(cc[0]).startswith("clang") else ["clang"]
    if clang_flags is not None:
        return clang, list(clang_flags)
    flags, i = [], 1
    while i < len(cc):
        w = cc[i]
        if w.startswith(("--target=", "--sysroot=", "--gcc-toolchain=")):
            flags.append(w)
        elif w in ("-target", "--target", "--sysroot", "-isysroot") and i + 1 < len(cc):
            flags += [w, cc[i + 1]]
            i += 1
        i += 1
    return clang, flags


def size(path):
    try:
        return os.path.getsize(path)
    except OSError:
        return 0


def megabytes(n):
    return "%.1f MB" % (n / 1e6)


def tail(path, n=30):
    try:
        with open(path, errors="replace") as f:
            return "".join(f.readlines()[-n:])
    except OSError:
        return ""


_lp_builds = {}


def lp_build_at(root):
    """lp_build.py (win-x86/install) of ROOT (the repository's, or the build's copy of the tools): build.ninja run with
    no ninja, as Learn & Play's build runs it, and its keys' pieces. Loaded under a name of its own, so that the
    repository's and another copy's never stand for each other."""
    path = os.path.join(root, "win-x86", "install", "lp_build.py")
    if path not in _lp_builds:
        spec = importlib.util.spec_from_file_location("mac_lp_build_%d" % len(_lp_builds), path)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        _lp_builds[path] = mod
    return _lp_builds[path]


# --- an archive's undefined names, without nm ---------------------------------------------------------------------

def elf_undefined(data):
    """The undefined names of an ELF object's symbol table (64-bit, little-endian: arm64's), as nm -u gives them:
    (U or w, the name), w for a weak one; [] for anything else."""
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
        return []
    shoff, = struct.unpack_from("<Q", data, 0x28)
    shentsize, shnum = struct.unpack_from("<HH", data, 0x3A)
    sections = [struct.unpack_from("<IIQQQQIIQQ", data, shoff + i * shentsize) for i in range(shnum)]
    out = []
    for sh in sections:
        if sh[1] != 2:  # SHT_SYMTAB
            continue
        off, size, link, entsize = sh[4], sh[5], sh[6], sh[9] or 24
        stroff = sections[link][4]
        for i in range(1, size // entsize):  # (0: the null symbol)
            name, info, _, shndx = struct.unpack_from("<IBBH", data, off + i * entsize)
            if shndx == 0 and info >> 4 in (1, 2) and name:  # SHN_UNDEF; STB_GLOBAL, STB_WEAK
                end = data.index(b"\0", stroff + name)
                out.append(("U" if info >> 4 == 1 else "w", data[stroff + name:end].decode("ascii", "replace")))
    return out


def archive_undefined(path):
    """nm -u's output for an ar archive of ELF objects (each member's undefined names, "U NAME" lines), read here:
    binutils come with gcc, not with every compiler the build may use."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:8] != b"!<arch>\n":
        raise BuildError("%s is not an archive" % path)
    lines, pos = [], 8
    while pos + 60 <= len(data):
        hdr = data[pos:pos + 60]
        try:
            size = int(hdr[48:58].decode().strip())
        except ValueError:
            raise BuildError("%s: a member's header can't be read" % path)
        member = data[pos + 60:pos + 60 + size]
        lines += ["                 %s %s" % u for u in elf_undefined(member)]
        pos += 60 + size + (size & 1)
    return "\n".join(lines) + "\n"


# --- keys ---------------------------------------------------------------------------------------------------------

def digest(obj):
    return hashlib.sha256(json.dumps(obj, sort_keys=True).encode()).hexdigest()


def sha256_file(path):
    return lbl.sha256_file(path)


def tables_hash(lpb):
    """The tables the translation is made from for this target: which of the game's functions are hook points and
    relaxed ones, the edits and mid points (by their places), and the override modules' lists and the drops their
    skip lists are made of (targets.py gen). As lp_build.hook_tables_hash is Learn & Play's, with mac-x64's maps. Not
    offsets.map: only this program's own code reads the game's fields by name, and it comes with the program."""
    tables = os.path.join(lpb.ROOT, "tools", "targets")
    files = [os.path.join(tables, "names", n + ".list") for n in ("hooks", "relaxed", "edits", "mids")]
    files += [os.path.join(tables, TARGET, n + ".map") for n in ("symbols", "relaxed", "edits", "mids", "drops")]
    files += sorted(glob.glob(os.path.join(tables, "names", "overrides", "*.list")))
    return lpb.tree_hash([f for f in files if os.path.isfile(f)] + [os.path.join(tables, "targets.py")])


def abi_key(lpb, host):
    """What the game's archive was compiled against that the program it is linked into has to match: the translator
    (the generated C's calls into the runtime), the tables (the hook points, edits and mid points by their places,
    the modules' skip lists), the runtime's headers (rc_ctx and the rest) and the override modules mac-host.o has
    (which functions the translation leaves out for them), and this file's options for the translation and its compile
    (the TSO range, -DRC_ABI_TRUST, the optimization); and the translator of the video library beside it. Not the
    compiler or the Python: those make the same code."""
    return digest({"translator": lpb.translator_hash(), "tables": tables_hash(lpb),
                   "runtime": lpb.tree_hash(lpb.files_in(os.path.join(lpb.RECOMP, "runtime"), (".h",))),
                   "modules": modules(host), "opts": [TSO_ALL, TRANSLATE_CFLAGS, OPT], "library": library_hash(lpb)})


def library_hash(lpb):
    """The video library's translator beside the game's own, and its header, which mac-host.o is compiled with too."""
    library = os.path.join(lpb.RECOMP, "library")
    return lpb.tree_hash([os.path.join(library, "gen_library.py"), *lpb.files_in(library, (".h",)),
                          os.path.join(lpb.ROOT, "tools", "ws7", "vtables", "macho.py")])


# --- the build -------------------------------------------------------------------------------------------------

EM_AARCH64 = 183


def elf_machine(path):
    """An ELF file's e_machine (its first 20 bytes, little-endian, as arm64 and x86-64 Linux are); None for a file
    that is not ELF."""
    try:
        with open(path, "rb") as f:
            head = f.read(20)
    except OSError:
        return None
    if len(head) < 20 or head[:4] != b"\x7fELF":
        return None
    return struct.unpack_from("<H", head, 18)[0]


def no_spaces(**paths):
    """gen_image.py's build.ninja takes these paths as single words: one with a space breaks the
    build late, after the translation, so it is refused first, as Learn & Play's build does (lp_build.py)."""
    for what, path in paths.items():
        if any(ch.isspace() for ch in path):
            raise BuildError("the %s has a space in its path (%s): choose a folder without spaces" % (what, path))


class Build:
    def __init__(self, image, host, work, py, jobs=None, clang_flags=None, say=say_line, run=subprocess.run,
                 ninja=None, env=None, root=ROOT, progress=None, protos=None, bink=None):
        self.image = os.path.abspath(image) if image else None
        self.bink = os.path.abspath(bink) if bink else None
        self.host = os.path.abspath(host)
        self.work = os.path.abspath(work)
        self.py = py
        self.say = say
        self.progress = progress or (lambda f, label: None)
        self.runner = run
        self.root = root
        self.recomp = os.path.join(root, "tools", "ws7", "recomp")
        self.env = dict(os.environ if env is None else env)
        self.cc = compiler(self.env)
        self.env["CC"] = " ".join(shlex.quote(w) for w in self.cc)  # gen_image.py's build.ninja runs it so
        self.env.setdefault("AR", "ar")
        self.env["RC_TARGET"] = TARGET
        self.nm = shlex.split(self.env["NM"]) if self.env.get("NM") else None  # (else archive_undefined)
        self.clang_flags_given = clang_flags is not None
        self.clang, self.clang_flags = ast_clang(self.cc, clang_flags)
        # the thunks' prototypes: the file given, else --host's (made with the program's part), else clang's AST
        own = os.path.join(self.host, PROTOS)
        self.protos = protos or (own if os.path.isfile(own) and not self.clang_flags_given else None)
        self._ninja = ninja
        self._lpb = None
        self._cc_id = None
        self.jobs, self.crew = jobs, None  # (the setup's: Run.build)
        self.logs = os.path.join(self.work, "logs")
        self.gen = os.path.join(self.work, "gen")
        self.obj = os.path.join(self.work, "obj")
        self.out = os.path.join(self.work, "out")
        self.target_dir = os.path.join(self.work, "target")
        self.archive = os.path.join(self.obj, "libgame_rc.a")
        self.thunks_c = os.path.join(self.work, "thunks.c")
        self.thunks_o = os.path.join(self.obj, "thunks.o")
        # the video library's: its translation, and in obj/ its archive, its file moved to its place in the image's
        # numbering (what its thunks are made from) and its thunks
        self.bink_gen = os.path.join(self.work, "bink")
        self.bink_archive = os.path.join(self.obj, "libbink_rc.a")
        self.bink_moved = os.path.join(self.obj, "libbink.macho")
        self.bink_thunks_c = os.path.join(self.work, "thunks_bink.c")
        self.bink_thunks_o = os.path.join(self.obj, "thunks_bink.o")
        self.converged = os.path.join(self.work, "skip.converged.json")
        self.record = {"steps": [], "passes": []}
        self.passes_done = 0

    # (subprocess.run, its output into a log of WORK/logs, where a failure is said with the log's end; or captured)
    def run(self, cmd, log=None, what=None, ok=(0,), **kw):
        kw.setdefault("env", self.env)
        if log:
            os.makedirs(self.logs, exist_ok=True)
            path = os.path.join(self.logs, log)
            with open(path, "w") as f:
                f.write(" ".join(shlex.quote(c) for c in cmd) + "\n")
                f.flush()
                r = self.runner(cmd, stdout=f, stderr=subprocess.STDOUT, **kw)
            if r.returncode not in ok:
                raise BuildError("%s failed (exit %d); the log is %s:\n%s" % (what or cmd[0], r.returncode, path,
                                                                              tail(path)))
            return r
        return self.runner(cmd, capture_output=True, text=True, **kw)

    def timed(self, name, fn, *a):
        t = time.time()
        v = fn(*a)
        self.record["steps"].append({"step": name, "seconds": round(time.time() - t, 1)})
        return v

    def lpb(self):
        if self._lpb is None:
            self._lpb = lp_build_at(self.root)
        return self._lpb

    def ninja(self):
        if self._ninja is None:
            self._ninja = self.lpb().Ninja
        return self._ninja

    def check_compiler(self):
        """The compiler makes arm64 Linux code: the program's part (mac-host.o) is arm64's."""
        try:
            r = self.run(self.cc + ["-dumpmachine"])
        except OSError as e:
            raise BuildError("the compiler %s can't be run: %s" % (self.env["CC"], e))
        machine = (r.stdout or "").strip()
        if r.returncode or not machine.startswith(("aarch64-", "arm64-")) or "linux" not in machine:
            raise BuildError("the compiler %s makes code for %s, not arm64 Linux (on x86-64 the game's own code runs: "
                             "make -C linux)" % (self.env["CC"], machine or "nothing it says"))
        return machine

    def check_host(self):
        for f in HOST_FILES:
            if not os.path.isfile(os.path.join(self.host, f)):
                raise BuildError("%s has no %s: make -C linux mac makes the program's part there" % (self.host, f))
        machine = elf_machine(os.path.join(self.host, "mac-host.o"))
        if machine not in (None, EM_AARCH64):  # (an x86-64 build's: found at the link otherwise, after the rest)
            raise BuildError("%s is not arm64 code (ELF machine %d): make -C linux mac, built for arm64, makes the "
                             "program's part" % (os.path.join(self.host, "mac-host.o"), machine))

    # --- keys
    def compiler_id(self):
        """What the compiler says to --version, with its words: the archive's and the thunks' keys."""
        if self._cc_id is None:
            try:
                r = self.run(self.cc + ["--version"])
                said = r.stdout or ""
            except OSError:
                said = ""
            self._cc_id = digest({"cc": self.env["CC"], "version": said})
        return self._cc_id

    def python_id(self):
        try:
            return self.lpb().python_id(self.py)
        except OSError:
            return ""

    def translation_key(self, lines):
        lpb = self.lpb()
        return digest({"image": sha256_file(self.image), "translator": lpb.translator_hash(), "py": self.python_id(),
                       "opts": [TSO_ALL, TRANSLATE_CFLAGS, OPT], "skip": digest(lines), "tables": tables_hash(lpb),
                       "cc": self.env["CC"], "ar": self.env["AR"], "obj": self.obj})

    def archive_key(self, lines):
        lpb = self.lpb()
        return digest({"translation": self.translation_key(lines), "compiler": self.compiler_id(),
                       "runtime": lpb.tree_hash(lpb.files_in(os.path.join(lpb.RECOMP, "runtime"), (".h",)))})

    def library_translation_key(self):
        lpb = self.lpb()
        return digest({"library": sha256_file(self.bink), "image": sha256_file(self.image),  # (it goes after the image)
                       "translator": [lpb.translator_hash(), library_hash(lpb)], "py": self.python_id(),
                       "opts": [TRANSLATE_CFLAGS, OPT], "cc": self.env["CC"], "ar": self.env["AR"],
                       "gen": self.bink_gen})

    def library_key(self):
        lpb = self.lpb()
        return digest({"translation": self.library_translation_key(), "compiler": self.compiler_id(),
                       "runtime": lpb.tree_hash(lpb.files_in(os.path.join(lpb.RECOMP, "runtime"), (".h",)))})

    def thunks_key(self, image):
        lpb = self.lpb()
        th = os.path.join(self.recomp, "thunks")
        return digest({"image": sha256_file(image),
                       "protos": sha256_file(self.protos) if self.protos else ["ast", self.clang, self.clang_flags],
                       "generator": lpb.tree_hash([os.path.join(th, f) for f in ("gen_thunks.py", "sigs.py",
                                                                                   "imports.py")]),
                       "runtime": lpb.tree_hash(lpb.files_in(os.path.join(lpb.RECOMP, "runtime"), (".h",))),
                       "flags": THUNK_CFLAGS, "compiler": self.compiler_id()})

    # 1, 2
    def target(self):
        self.run([sys.executable, "-I", os.path.join(self.root, "tools", "targets", "targets.py"), "gen", "--target",
                  TARGET, self.target_dir], log="target.log", what="the target's tables (targets.py gen)")

    def skip_list(self):
        names = modules(self.host)
        lines, dead = skip_lines(self.target_dir, names), dead_code(self.target_dir, names, self.env)
        n, d, w, _ = summary(lines)
        self.say("skip list: the modules %s: %d game functions in mac-host.o, %d dropped, %d hook points"
                 % (" ".join(names), n, d, w))
        _, d, _, e = summary(dead)
        self.say("the game's old online code and Crypto++, which nothing reaches: %s"
                 % ("%d functions left out, %d start-up ones empty (RS_BUILD_ONLINE=1 builds them in)" % (d, e) if dead else
                    "built in"))
        return lines + dead

    def write_skip(self, lines):
        with open(os.path.join(self.work, "skip.txt"), "w") as f:
            f.write("".join(ln + "\n" for ln in lines))

    def translators(self):
        """The translation's processes: a job each, as many as the crew's memory has room for."""
        room = self.crew.memory // self.lpb().Builder.WORKER_MEMORY if self.crew else self.jobs
        return max(1, min(self.jobs, room))

    # 3
    def translate(self, n):
        tso = os.path.join(self.work, "tso-all.txt")
        with open(tso, "w") as f:
            f.write(TSO_ALL + "\n")
        cmd = [self.py, "-I", os.path.join(self.recomp, "build", "gen_image.py"), self.image, self.gen,
               "--jobs", str(self.translators()), "--tso-ranges", tso, "--obj-dir", self.obj, "--target", TARGET,
               "--cflags=" + TRANSLATE_CFLAGS, "--opt=" + OPT, "--skip", os.path.join(self.work, "skip.txt")]
        log = "translate.%d.log" % n
        done = threading.Event()
        watcher = threading.Thread(target=self.watch_translation, args=(os.path.join(self.logs, log), done),
                                   daemon=True)
        watcher.start()
        try:
            self.run(cmd, log=log, what="the translation (gen_image.py)")
        finally:
            done.set()
            watcher.join()
        last = [ln for ln in tail(os.path.join(self.logs, log), 3).splitlines() if ln.startswith("generated ")]
        if last:
            self.say("  " + last[-1])

    def watch_translation(self, log, done):
        """The translation's progress from its log, as gen_image.py writes it: the no-return analysis (one line at
        its end), then "  N/M functions" lines."""
        base = 0.0  # (a second pass, which today's game doesn't need, goes over the same span again)
        label = "Translating the game to C"
        self.progress(base, label + "…")
        pos = 0
        while not done.wait(1.0):
            try:
                with open(log, errors="replace") as f:
                    f.seek(pos)
                    text = f.read()
                    pos = f.tell()
            except OSError:
                continue
            for line in text.splitlines():
                m = re.match(r"\s*(\d+)/(\d+) functions", line)
                if line.lstrip().startswith("no-return analysis"):
                    self.progress(base + W_TRANSLATE * W_ANALYSIS, "%s… %d%%" % (label, 100 * W_ANALYSIS))
                elif m and int(m.group(2)):
                    f = W_ANALYSIS + (1 - W_ANALYSIS) * int(m.group(1)) / int(m.group(2))
                    self.progress(base + W_TRANSLATE * f, "%s… %d%%" % (label, 100 * f))

    def compile(self, n):
        os.makedirs(self.logs, exist_ok=True)
        shown = [0]
        base = W_TRANSLATE

        def progress(done, total):
            self.progress(base + W_COMPILE * done / total, "Compiling the game… %d%%" % (100 * done // total))
            if done * 10 // total > shown[0] or done == total:
                shown[0] = done * 10 // total
                self.say("  compiled %d of %d" % (done, total))
        with open(os.path.join(self.logs, "compile.%d.log" % n), "w") as log:
            try:
                ran = self.ninja()(os.path.join(self.gen, "build.ninja")).run(self.jobs, progress, log,
                                                                              retry=compile_retry, crew=self.crew)
            except Exception as e:  # lp_build.BuildError: the command and the compiler's words
                raise BuildError(str(e))
        self.say("  %d compiled (the rest as they were)" % ran)

    def still_referenced(self, lines):
        if self.nm:
            r = self.run(self.nm + ["-u", self.archive])
            if r.returncode:
                raise BuildError("%s -u %s failed: %s" % (" ".join(self.nm), self.archive, (r.stderr or "").strip()))
            text = r.stdout
        else:
            text = archive_undefined(self.archive)
        return sorted(referenced(text) & dropped(lines))

    def image_pass(self, n, lines):
        """3 for the skip list LINES: translated and compiled, or as an earlier run left them where their keys
        match."""
        t = time.time()
        akey = self.archive_key(lines)
        if lbl.read_json(self.archive + ".key.json") == {"key": akey} and os.path.isfile(self.archive):
            self.say("image pass %d: translated and compiled already" % n)
            return 0.0, 0.0
        tkey = self.translation_key(lines)
        mark = os.path.join(self.gen, ".mac-key")
        if self.lpb().read_key(mark) == tkey and os.path.isfile(os.path.join(self.gen, "build.ninja")):
            self.say("image pass %d: translated already" % n)
        else:
            self.lpb().remove(mark)
            self.write_skip(lines)
            self.translate(n)
            self.lpb().write_key(mark, tkey)
        t1 = time.time()
        self.lpb().remove(self.archive + ".key.json")  # (a stopped compile leaves no old key beside new objects)
        self.compile(n)
        lbl.write_json(self.archive + ".key.json", {"key": akey})
        return t1 - t, time.time() - t1

    # 3, 4
    def image_passes(self, lines):
        start = lines
        known = lbl.read_json(self.converged)
        if known and known.get("from") == digest(start) and isinstance(known.get("lines"), list):
            lines = known["lines"]
        for n in range(1, PASSES + 1):
            self.write_skip(lines)
            tr, co = self.image_pass(n, lines)
            again = self.still_referenced(lines)
            self.passes_done += 1
            self.record["passes"].append({"pass": n, "translation": round(tr, 1), "compile": round(co, 1),
                                          "undropped": len(again)})
            self.say("image pass %d: %d dropped addresses still referenced" % (n, len(again)))
            if not again:
                lbl.write_json(self.converged, {"from": digest(start), "lines": lines})
                return lines
            lines = undrop(lines, set(again))
        raise BuildError("the skip list did not converge in %d passes" % PASSES)

    # 5
    def has_library(self):
        """The program has the video library's translation (an earlier step's, or an earlier run's)."""
        return all(os.path.isfile(f) for f in (self.bink_archive, self.bink_archive + ".key.json", self.bink_moved))

    def no_library(self, why=None):
        for f in (self.bink_archive, self.bink_archive + ".key.json", self.bink_moved, self.bink_thunks_o,
                  self.bink_thunks_o + ".key.json"):
            self.lpb().remove(f)
        if why:
            self.say("the game's own video library: not in this build: " + why)

    def library(self):
        """The game's own video library translated and compiled, where the build was asked for it (--bink)."""
        if not self.bink:
            return self.no_library()
        if not os.path.isfile(self.bink):
            return self.no_library("there is no %s" % self.bink)
        key = self.library_key()
        if self.has_library() and lbl.read_json(self.bink_archive + ".key.json") == {"key": key}:
            self.say("the game's own video library: translated and compiled already")
            return None
        self.lpb().remove(self.bink_archive + ".key.json")
        label = "Making the game's own video library"
        base = W_TRANSLATE + W_COMPILE
        self.progress(base, label + "…")
        obj, tkey = os.path.join(self.bink_gen, "obj"), self.library_translation_key()
        mark = os.path.join(self.bink_gen, ".key")
        if not (self.lpb().read_key(mark) == tkey and os.path.isfile(os.path.join(self.bink_gen, "build.ninja"))):
            self.lpb().remove(mark)
            r = self.run([self.py, "-I", os.path.join(self.recomp, "library", "gen_library.py"), self.bink,
                          self.bink_gen, "--image", self.image, "--obj-dir", obj, "--target", TARGET,
                          "--cflags=" + TRANSLATE_CFLAGS, "--opt=" + OPT], log="bink.log",
                         what="the video library's translation (gen_library.py)", ok=(0, EXIT_REFUSED))
            if r.returncode == EXIT_REFUSED:
                log = os.path.join(self.logs, "bink.log")
                why = re.search(r": refused: (.*)", tail(log, 400))
                return self.no_library("%s was refused: %s; the log is %s"
                                       % (self.bink, why.group(1).rstrip(":") if why else "see the log", log))
            self.lpb().write_key(mark, tkey)
        os.makedirs(obj, exist_ok=True)
        with open(os.path.join(self.logs, "bink.compile.log"), "w") as log:
            try:
                self.ninja()(os.path.join(self.bink_gen, "build.ninja")).run(
                    self.jobs, lambda done, total: self.progress(base + 0.005 * done / total, "%s… %d%%"
                                                                 % (label, 100 * done // total)), log,
                    retry=compile_retry, crew=self.crew)
            except Exception as e:  # lp_build.BuildError, as in compile()
                raise BuildError(str(e))
        os.makedirs(self.obj, exist_ok=True)
        shutil.copyfile(os.path.join(obj, os.path.basename(self.bink_archive)), self.bink_archive)
        shutil.copyfile(os.path.join(self.bink_gen, "library.macho"), self.bink_moved)
        lbl.write_json(self.bink_archive + ".key.json", {"key": key})
        self.say("the game's own video library (%s): translated and compiled" % os.path.basename(self.bink))

    # 6
    def thunks(self):
        self.make_thunks("thunks", self.image, self.thunks_c, self.thunks_o)
        if self.has_library():
            self.make_thunks("thunks_bink", self.bink_moved, self.bink_thunks_c, self.bink_thunks_o, ["--library"])

    def make_thunks(self, name, image, c, o, more=()):
        key = self.thunks_key(image)
        if lbl.read_json(o + ".key.json") == {"key": key} and os.path.isfile(o):
            self.say("  %s: made already" % name)
            return
        self.lpb().remove(o + ".key.json")
        cmd = [self.py, "-I", os.path.join(self.recomp, "thunks", "gen_thunks.py"), image, c,
               "--host", "linux", "--report", os.path.join(self.work, name + ".json"), *more]
        env = self.env
        if self.protos:
            cmd += ["--protos", self.protos]
        else:
            cmd += ["--clang-flags=" + " ".join(shlex.quote(w) for w in self.clang_flags)]  # (=: a lone --target)
            env = dict(self.env, RC_SIGS_CLANG=" ".join(shlex.quote(w) for w in self.clang))
        self.run(cmd, log=name + ".log", what="the thunks (gen_thunks.py)", env=env)
        for ln in tail(os.path.join(self.logs, name + ".log"), 400).splitlines():
            if ln.startswith("{") or ln.startswith("[gen_thunks] the Darwin layer"):
                self.say("  %s: %s" % (name, ln))
        os.makedirs(self.obj, exist_ok=True)
        self.run(self.cc + THUNK_CFLAGS + ["-I", os.path.join(self.recomp, "runtime"), "-c", c, "-o", o],
                 log=name + ".cc.log", what="the thunks' compile")
        lbl.write_json(o + ".key.json", {"key": key})

    def thunks_current(self):
        made = [(self.image, self.thunks_o)] + ([(self.bink_moved, self.bink_thunks_o)] if self.has_library() else [])
        return all(os.path.isfile(o) and lbl.read_json(o + ".key.json") == {"key": self.thunks_key(image)}
                   for image, o in made)

    # 7
    def link(self):
        videos = self.has_library()
        # (-u: the runtime's reference to the library is weak, and takes no member out of an archive)
        bink = [self.bink_thunks_o, "-Wl,-u," + LIBRARY, self.bink_archive] if videos else []
        for f in (self.archive, self.thunks_o) + ((self.bink_thunks_o,) if videos else ()):
            if not os.path.isfile(f):
                raise BuildError("no %s: the build before this step has not been made (build without --from)" % f)
        libs = os.path.dirname(self.host)
        os.makedirs(self.out, exist_ok=True)
        exe = os.path.join(self.out, EXE)
        env = dict(self.env, MAC_LIBS=libs)
        self.progress(W_TRANSLATE + W_COMPILE + 0.01 if self.passes_done else 0.5, "Linking the game's program")
        # (the linker fails on a name nothing defines: none may be missing; a weak one, the HOOKS' optional
        # functions, stays 0)
        self.run(["/bin/sh", os.path.join(self.host, "mac-link.sh"), exe + ".new", os.path.join(self.host, "mac-host.o"),
                  self.thunks_o, *bink, self.archive], log="link.log", what="the link (mac-link.sh)", env=env)
        os.replace(exe + ".new", exe)
        self.record["videos"] = videos
        copied, missing = [], []
        # (and those a build may have: the sound servers' modules, the Vulkan renderer)
        for name in LIBRARIES + sorted(os.path.basename(p) for m in ("libRSAudio*.so", "libRSVulkan.so")
                                       for p in glob.glob(os.path.join(libs, m))):
            src = os.path.join(libs, name)
            if os.path.isfile(src):
                shutil.copy2(src, os.path.join(self.out, name))
                copied.append(name)
            else:
                missing.append(name)
        self.say("  %s, with %s beside it%s" % (exe, ", ".join(copied) or "no library",
                                              "; not in %s: %s" % (libs, ", ".join(missing)) if missing else ""))

    def sizes(self):
        s = {"libgame_rc.a": size(self.archive), "thunks.o": size(self.thunks_o),
             EXE: size(os.path.join(self.out, EXE))}
        if self.has_library():
            s["libbink_rc.a"] = size(self.bink_archive)
        self.record["sizes"] = s
        return s

    def build(self, start="translation"):
        if start not in STEPS:
            raise BuildError("--from takes %s, not %s" % (", ".join(STEPS), start))
        t0 = time.time()
        no_spaces(**{"build folder": self.work})
        self.check_host()
        machine = self.check_compiler()
        if start != "link" and not (self.image and os.path.isfile(self.image)):
            raise BuildError("no image at %s (the decrypted game: tools/steamless/decrypt.py)" % self.image)
        if self.jobs is None:
            self.jobs = default_jobs(self.lpb(), "clang" if "clang" in self.cc[0] else "gcc")
        self.say("the Mac game for %s: %s, %d jobs, in %s" % (machine, self.env["CC"], self.jobs, self.work))
        os.makedirs(self.work, exist_ok=True)
        if start == "translation":
            self.timed("target", self.target)
            lines = self.skip_list()
            self.timed("image", self.image_passes, lines)
            self.timed("library", self.library)
        if start in ("translation", "thunks"):
            self.progress(W_TRANSLATE + W_COMPILE + 0.005 if self.passes_done else 0.0, "Making the game's thunks")
            self.timed("thunks", self.thunks)
        self.timed("link", self.link)
        s = self.sizes()
        self.record["seconds"] = round(time.time() - t0, 1)
        with open(os.path.join(self.work, "build.json"), "w") as f:
            json.dump(self.record, f, indent=1)
        self.say("done in %.0f s: libgame_rc.a %s, thunks.o %s, %s %s"
                 % (time.time() - t0, megabytes(s["libgame_rc.a"]), megabytes(s["thunks.o"]), EXE, megabytes(s[EXE])))
        return os.path.join(self.out, EXE)


def compile_retry(cmd, output):
    """A part the compiler failed on with an error of its own compiled again at -O1, as Learn & Play's are."""
    if "internal compiler error" in output and " -O2 " in cmd:
        return cmd.replace(" -O2 ", " -O1 ", 1)
    return None


# --- the setup's build: the lock, the kit, the compiler, the cleanup ----------------------------------------------

def host_dir():
    """--host's default: the AppImage's usr/lib/rs-rearmed/mac-game, else the repository's build (make -C linux
    mac)."""
    for p in (os.path.join(ROOT, "..", "..", "lib", "rs-rearmed", "mac-game"),
              os.path.join(os.environ.get("RS_BUILD_DIR") or os.path.join(ROOT, "build"), "linux", "mac-game")):
        if os.path.isfile(os.path.join(p, "mac-host.o")):
            return os.path.abspath(p)
    return None


def sysroot_for(host):
    """The sysroot a downloaded clang would build with: Learn & Play's, beside --host (the AppImage carries it only
    when built with LP_SYSROOT=1)."""
    return os.path.join(os.path.dirname(host), "learn-play", "sysroot")


def compiler_tester(runtime):
    def tester(cc, ar, run=subprocess.run):
        return lbl.probe(cc, ar, run, source=PROBE_C, cflags=PROBE_FLAGS + ["-I", runtime], link=PROBE_LINK,
                         libs=PROBE_LIBS)
    return tester


def choose_compiler(work, tools, host, kit, fetch=False, progress=None, say=lbl.say_nothing, run=subprocess.run,
                    fetcher=None):
    return lbl.choose_compiler(work, tools, host, fetch, progress, say, run, fetcher, own=("RS_CC", "RS_AR"),
                               what="the Mac game's code",
                               tester=compiler_tester(os.path.join(kit, "tools", "ws7", "recomp", "runtime")),
                               sysroot=sysroot_for(host),
                               install="install clang or gcc from your distribution's packages, then install again")


def default_jobs(lpb, compiler, cores=None, memory=None):
    """Learn & Play's rule (LPB, lp_build.default_jobs): one job per core, as many as fit in half the free memory. With
    gcc a job counts GCC_JOB_MEMORY, so that an 8 GB PC gets more than one."""
    if "clang" in compiler:
        return lpb.default_jobs(cores, memory, compiler)
    if memory is None:
        memory = lpb.available_memory()
    return max(1, min(cores or os.cpu_count() or 4, memory // 2 // GCC_JOB_MEMORY))


def compiler_kind(c):
    """What default_jobs is told of the compiler, whose jobs take more memory with gcc."""
    if c.kind in ("clang", "pinned"):
        return "clang"
    if c.kind == "gcc":
        return "gcc"
    try:
        r = subprocess.run(shlex.split(c.cc)[:1] + ["--version"], capture_output=True, text=True)
        return r.stdout
    except OSError:
        return ""


class Run:
    """One run of the setup's build: the lock held, the tools copied, the compiler chosen."""

    def __init__(self, work, host, tools, progress=None, say=lbl.say_nothing, fetch=False, runner=subprocess.run,
                 fetcher=None):
        self.work = os.path.abspath(work)
        self.host = os.path.abspath(host)
        self.progress = progress or (lambda f, label: None)
        self.say = say
        self.runner = runner
        no_spaces(**{"build folder": self.work})
        for f in HOST_FILES:
            if not os.path.isfile(os.path.join(self.host, f)):
                raise BuildError("no %s in %s (make -C linux mac)" % (f, self.host))
        os.makedirs(self.work, exist_ok=True)
        import fcntl
        self.lock = open(os.path.join(self.work, ".lock"), "w")
        try:
            fcntl.flock(self.lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            self.lock.close()
            raise BuildError("another build of the Mac game is running in %s" % self.work)
        try:
            self.kit = os.path.join(self.work, "kit")
            lbl.copy_kit(self.kit, ROOT, kit=KIT, headers=False)
            self.compiler = choose_compiler(self.work, os.path.abspath(tools), self.host, self.kit, fetch,
                                            self.progress, say, runner, fetcher)
            lbl.kit_headers(self.kit, lp_build_at(self.kit), ROOT, cc=self.compiler.cc, include=INCLUDES, flags=FLAGS)
        except BaseException:
            self.lock.close()
            raise
        say("  the compiler: %s" % self.compiler.describe())

    def env(self):
        return dict(os.environ, CC=self.compiler.cc, AR=self.compiler.ar)

    def builder(self, image, py, jobs=None, bink=None):
        return Build(image, self.host, self.work, py, jobs=jobs, say=self.say, run=self.runner, env=self.env(),
                     root=self.kit, progress=self.progress, bink=bink)

    def build(self, image, py, jobs=None, bink=None):
        b = self.builder(image, py, jobs, bink)
        if lbl.fast():
            b.crew = lbl.crew(b.lpb(), jobs, compiler=compiler_kind(self.compiler))
            lbl.CREWS[:] = [b.crew]
            os.nice(10)   # (it takes every processor: the desktop goes first)
        b.jobs = b.crew.jobs if b.crew else jobs or default_jobs(b.lpb(), compiler_kind(self.compiler))
        self.say("  %d jobs at a time%s" % (b.jobs, ", " + lbl.within(b.crew) if b.crew else ""))
        b.build()
        rec = dict(b.record, image=os.path.abspath(image), py=py, abi=abi_key(b.lpb(), self.host))
        lbl.write_json(os.path.join(self.work, "build.json"), rec)
        if os.environ.get("RS_KEEP_BUILD") != "1":
            freed = clean(self.work)
            self.say("  build files deleted: %d MB freed (the translated game is kept, to make a rerun quick)"
                     % (freed >> 20))
        return rec["seconds"]

    def close(self):
        self.lock.close()


def build(work, image, py, host, tools, jobs=None, progress=None, say=lbl.say_nothing, bink=None, **kw):
    run = Run(work, host, tools, progress, say, **kw)
    try:
        secs = run.build(image, py, jobs, bink)
    finally:
        run.close()
    say("Built %s in %d min" % (os.path.join(os.path.abspath(work), "out", EXE), round(secs / 60)))


def relink_inputs(work):
    """What the last build recorded, when what a link needs is still there; else None."""
    rec = lbl.read_json(os.path.join(work, "build.json"))
    if not rec or not all(k in rec for k in ("image", "py", "abi")):
        return None
    kept = KEPT_VIDEOS if rec.get("videos") else ()
    if not all(os.path.isfile(os.path.join(work, "obj", f)) for f in ("libgame_rc.a", "libgame_rc.a.key.json") + kept):
        return None
    return rec


def relink(work, host, tools, progress=None, say=lbl.say_nothing, **kw):
    """0 when WORK/out's program was linked again; EXIT_NO_LINK when there is nothing to link it from; EXIT_REBUILD
    when the archive was made against another translator, tables, runtime or modules than this AppImage's, or the
    thunks have changed and can't be made again here (no image, no Python). No translation, no compile of the game,
    nothing downloaded."""
    work = os.path.abspath(work)
    rec = relink_inputs(work)
    if not rec:
        return EXIT_NO_LINK
    t0 = time.time()
    run = Run(work, host, tools, progress, say, fetch=False, **kw)
    try:
        b = run.builder(rec["image"], rec["py"], jobs=1)
        if rec.get("abi") != abi_key(b.lpb(), run.host):
            return EXIT_REBUILD
        if not os.path.isfile(rec["image"]) or not b.thunks_current():
            if not (os.path.isfile(rec["image"]) and os.path.isfile(rec["py"])):
                return EXIT_REBUILD
            run.progress(0.2, "Making the game's thunks")
            b.thunks()
        b.link()
        run.progress(1.0, "Linked")
    finally:
        run.close()
    say("Linked %s again in %d s" % (os.path.join(work, "out", EXE), round(time.time() - t0)))
    return 0


KEPT_VIDEOS = ("libbink_rc.a", "libbink_rc.a.key.json", "libbink.macho")
KEPT = ("libgame_rc.a", "libgame_rc.a.key.json", "thunks.o", "thunks.o.key.json", "thunks_bink.o",
        "thunks_bink.o.key.json") + KEPT_VIDEOS


def clean(work, everything=False):
    """The build's files deleted (the generated C, the game's objects, the translator's lists); kept: WORK/out, the
    game's and the video library's archives and the thunks with their keys, the converged skip list, the tools' copy, the compiler's and the
    build's records and the logs, which a relink and a rerun take. everything: WORK, all of it. Returns the bytes
    freed."""
    work = os.path.abspath(work)
    if not os.path.isdir(work):
        return 0
    if not any(os.path.exists(os.path.join(work, d)) for d in ("gen", "obj", "out", "kit")) or \
            work in ("/", os.path.realpath(os.path.expanduser("~"))):
        raise BuildError("%s does not look like the Mac game's build folder; nothing deleted" % work)
    before = lbl.du(work)
    if everything:
        shutil.rmtree(work)
        return before
    for d in ("gen", "bink"):
        shutil.rmtree(os.path.join(work, d), ignore_errors=True)
    obj = os.path.join(work, "obj")
    for f in os.listdir(obj) if os.path.isdir(obj) else ():
        if f not in KEPT:
            p = os.path.join(obj, f)
            shutil.rmtree(p) if os.path.isdir(p) else os.remove(p)
    for f in ("thunks.json", "thunks_bink.json", "skip.txt", "tso-all.txt"):
        lbl_remove(os.path.join(work, f))
    return before - lbl.du(work)


def lbl_remove(path):
    try:
        os.remove(path)
    except FileNotFoundError:
        pass


# --- the command ---------------------------------------------------------------------------------------------

def main(argv=None):
    ap = argparse.ArgumentParser(prog="mac_build_linux.py", description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build", help="translate, compile and link the Mac game's program for arm64 Linux")
    b.add_argument("workdir", nargs="?", help="the build's folder (the setup's build)")
    b.add_argument("--image", help="the decrypted game (Rocksmith2014_x64_decrypted)")
    b.add_argument("--bink", metavar="FILE",
                   help="the game's own video library (libBink2Macx64.dylib), translated too, for RS_NATIVE_BINK=0")
    b.add_argument("--host",
                   help="the folder with mac-host.o, mac-link.sh, libz.a, modules.txt and protos.json")
    b.add_argument("--work", help="the build's folder (a developer's build)")
    b.add_argument("--py", default=sys.executable, help="a Python with capstone, for the translator and the thunks")
    b.add_argument("--jobs", type=int, default=int(os.environ.get("RS_JOBS") or 0) or None,
                   help="compiles and translations at once (default: as many as fit)")
    b.add_argument("--clang-flags", help="the flags of the thunks' AST runs (default: $CC's --target and --sysroot)")
    b.add_argument("--from", dest="start", choices=STEPS, default="translation",
                   help="start at this step, from what an earlier build left in WORK")
    b.add_argument("--tools", help="where a downloaded compiler is kept (the setup's build)")
    b.add_argument("--progress-lines", action="store_true")
    for name in ("relink", "compiler"):
        p = sub.add_parser(name)
        p.add_argument("workdir")
        p.add_argument("--host")
        p.add_argument("--tools", required=True)
        p.add_argument("--progress-lines", action="store_true")
        if name == "compiler":
            p.add_argument("--fetch", action="store_true")
    p = sub.add_parser("build-clean")
    p.add_argument("workdir")
    p.add_argument("--all", action="store_true")
    sub.add_parser("kit").add_argument("dest")
    try:
        a = ap.parse_args(argv)
    except SystemExit as e:
        return 64 if e.code else 0
    if a.cmd == "kit":
        lbl.copy_kit(os.path.abspath(a.dest), ROOT, prune=False, kit=KIT)
        return 0
    if a.cmd == "build" and not (a.tools or a.progress_lines):
        return developer_build(a)
    if a.cmd in ("build", "relink", "compiler"):
        a.host = a.host or host_dir()
    if a.cmd in ("build", "relink", "compiler") and not a.host:
        print("mac_build_linux.py %s: --host is needed (no mac-game folder beside this program)" % a.cmd,
              file=sys.stderr)
        return 64
    import gamefiles
    progress = gamefiles.Progress(getattr(a, "progress_lines", False))
    say = progress.say
    old = None
    if a.cmd in ("build", "relink", "compiler") and sys.platform.startswith("linux"):
        old = signal.signal(signal.SIGTERM, lbl.on_stop), signal.signal(signal.SIGHUP, lbl.on_stop)
        if a.progress_lines:
            lbl.stop_with_parent()
    try:
        return command(a, progress, say)
    finally:
        if old:
            signal.signal(signal.SIGTERM, old[0])
            signal.signal(signal.SIGHUP, old[1])


def developer_build(a):
    work = a.workdir or a.work
    if not work:
        print("mac_build_linux.py build: WORK or --work is needed", file=sys.stderr)
        return 64
    if a.start != "link" and not a.image:
        print("mac_build_linux.py build: --image is needed (but with --from link)", file=sys.stderr)
        return 64
    if not a.host:
        print("mac_build_linux.py build: --host is needed", file=sys.stderr)
        return 64
    try:
        Build(a.image, a.host, work, a.py, jobs=a.jobs, bink=a.bink,
              clang_flags=None if a.clang_flags is None else shlex.split(a.clang_flags)).build(a.start)
    except BuildError as e:
        print("mac_build_linux.py: %s" % e, flush=True)
        return 1
    return 0


def command(a, progress, say):
    try:
        if a.cmd == "build":
            work = a.workdir or a.work
            if not (work and a.image and a.tools):
                say("error: the setup's build takes WORK, --image and --tools")
                return 64
            build(work, a.image, a.py, a.host, a.tools, a.jobs, progress, say, bink=a.bink)
        elif a.cmd == "relink":
            code = relink(a.workdir, a.host, a.tools, progress, say)
            if code == EXIT_NO_LINK:
                say("error: nothing to link the Mac game's program from in %s: it is to be built again" % a.workdir)
            elif code == EXIT_REBUILD:
                say("error: this version of RS Re-ARMed builds the Mac game another way: it is to be built again")
            return code
        elif a.cmd == "build-clean":
            freed = clean(a.workdir, a.all)
            say("Build files deleted: %d MB freed%s" % (freed >> 20, "" if a.all else
                                                         " (the translated game is kept, to make a rerun quick)"))
        elif a.cmd == "compiler":
            work = os.path.abspath(a.workdir)
            os.makedirs(work, exist_ok=True)
            kit = os.path.join(work, "kit")
            lbl.copy_kit(kit, ROOT, kit=KIT)
            print(choose_compiler(work, os.path.abspath(a.tools), os.path.abspath(a.host), kit, a.fetch, progress,
                                  say).describe())
    except (BuildError, lbl.BuildError, OSError) as e:
        say("error: %s" % e)
        return 1
    except KeyboardInterrupt:
        say("stopped: the next run continues from here")
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
