#!/usr/bin/env python3
"""Learn & Play's build on Linux: the Windows game translated, compiled on this PC and linked with the rest of its
program. The Linux side of the Mac's lp_install.py build and build-clean: the translation and the
compile are lp_build.py's (win-x86/install), resumable and keyed as on the Mac; the link is lp-link.sh's, with the
AppImage's lp-host.o (linux/lp/lp.mk). The setup (rs_lp.py) runs it through lp_driver.py, which has the commands
they agree on, and installs what it makes.

    lp_build_linux.py build WORK --image EXE --dlls DIR --game DIR --py PYTHON --host DIR --tools DIR [--jobs N]
                            [--progress-lines]
        the game's code image EXE translated, compiled and linked with --host's lp-host.o (and lp-crt.o, where it has
        one) by its lp-link.sh into WORK/out: rs2014_lp (the program), lp_game.exe (the image it runs), dlls/ (the
        DLLs it loads, if any). --dlls: Microsoft's DLLs, for a build that translates any (below). --game: the copy of
        the game files (Bink 2's DLL is read from it). --py: a Python with win-x86/install/requirements.txt's packages. --host:
        the folder with lp-host.o, lp-link.sh and sysroot/ (the
        AppImage's usr/lib/rs-rearmed/learn-play, or the repository's build/linux/learn-play), whose parent has the
        libraries the program links with. --tools: where a downloaded compiler is kept (<home>/learn-play/tools).
        Resumable: each translation is keyed by the SHA-256 of its input and of the translator, and one whose key
        matches is not redone. Then the build's intermediates are deleted but WORK/out, the translated libraries and
        what a relink needs (LP_KEEP_BUILD=1 keeps everything). A DLL that the program has something else in the place of
        is not in it (lp_build.NATIVE has them, and the switch for each that puts it in, to compare the two:
        LP_MSCRT=1 for Microsoft's C runtime, which a build with LP_BUILD_D3DX=1 takes too: lp_driver.choose_crt).
    lp_build_linux.py relink WORK --host DIR --tools DIR [--progress-lines]
        WORK/out's program linked again from the translated libraries the last build kept, with --host's lp-host.o:
        the link alone, in seconds, whatever compiler or Python the PC has now (any that links; none is downloaded).
        Exit 3 when what it needs is not there (cleaned, or never built), 4 when this AppImage's translator, hook
        tables, runtime headers or list of built-in fixes differ from what the libraries were made with: either
        way, a build (the program installed before still runs the game).
    lp_build_linux.py build-clean WORK [--all]
        the intermediates deleted as a build does; --all: WORK, all of it
    lp_build_linux.py compiler WORK --host DIR --tools DIR [--fetch]
        the compiler the build uses and why (--fetch: the pinned one downloaded if it is the one)
    lp_build_linux.py kit DEST
        (the AppImage's build: linux/Makefile) the files of this repository the build reads, into DEST

The compiler, chosen once and kept while it works (WORK/compiler.json): $LP_CC (and $LP_AR) when set; else the
system's clang, preferred, as a compile job takes about half gcc's memory; else its gcc; else clang PINNED_CLANG from
LLVM's own release for this PC's architecture (x86-64 or arm64), downloaded once into --tools (about 1.9 GB, checked
by its SHA-256; 0.6 GB of it is kept), with a copy of the AppImage's sysroot (linux/lp/lp-sysroot.sh: the C
library's headers and start files a PC with no compiler lacks). On an arm64 PC each is told that plain char is signed
(CHAR_FLAG), as it is on x86-64 and the Mac, which the shared sources are written for; an $LP_CC that cross-compiles
for arm64 elsewhere says so itself. Each is tried first: a file with the translated C's headers compiled as
build.ninja compiles them, put in an archive, linked as lp-link.sh links and run. (cross, android/build_lp.py's: an
$LP_CC for another system, whose try ends at the link, with the C library's own libraries alone.)

A command runs on each processor thread, or --jobs of them, as far as they fit in the free memory (crew): the game and
the DLLs are translated and compiled side by side, and the functions that take no time in the game are compiled at
COLD_OPT. RS_BUILD_FAST=0: one image after another, everything at -O2, as many jobs as lp_build.default_jobs says.

The build runs from a copy of its tools (WORK/kit): the AppImage is mounted at another path each time it runs, and
the build's keys and commands name the tools' paths.

Stopped (SIGTERM, SIGHUP), it stops what it started, the translator and the compiles, and exits with 130; the next
run goes on from there. With --progress-lines (run by the setup) it is stopped too when the setup ends, however that
ends, so no build is left running for the next setup to find holding WORK/.lock.

Exit status: 0 done, 1 failed (said on stdout), 3 relink: nothing to link from, 4 relink: to be built again, 64
usage, 130 stopped. Standard library
only; the network only for the pinned compiler.
"""
import argparse
import fcntl
import glob
import hashlib
import json
import os
import shlex
import shutil
import signal
import subprocess
import sys
import tarfile
import tempfile
import platform
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
# the repository, or in the AppImage its usr/share/rs-rearmed, where this file is beside rs_install.py and the kit
ROOT = HERE if os.path.isfile(os.path.join(HERE, "win-x86", "install", "lp_build.py")) else \
    os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "play-native"))
sys.path.insert(0, HERE)
import lp_driver  # noqa: E402

EXE = "rs2014_lp"
# The repository's files the build reads (lp_build.py, the translator, the runtime's headers, the target's tables);
# the AppImage carries them (kit), and the build runs from a copy of them in WORK/kit.
KIT = ["VERSION", "win-x86/install/lp_build.py", "win-x86/d3dx/rebase_pe.py", "tools/ws7/recomp/xlat/*.py",
       "tools/ws7/recomp/build/gen_image.py", "tools/ws7/recomp/build/gen_image_pe.py",
       "tools/ws7/recomp/runtime/*.h", "tools/ws7/vtables/macho.py", "tools/targets/targets.py", "tools/targets/hot.py",
       "tools/targets/names/*.list", "tools/targets/names/*/*.list", "tools/targets/win-x86/*",
       "tools/targets/mac-x64/*"]
HEADERS = "tools/ws7/recomp/runtime"  # in the kit: the headers the translated C includes
EXIT_NO_LINK = 3
EXIT_REBUILD = 4
# The clang a PC with no compiler gets: LLVM's release for x86-64 Linux, or for arm64 Linux on an arm64 PC (each glibc
# 2.34 and up), the files of it the build runs (compiler, linker, archiver: about 0.6 GB) and clang's own headers
PINNED_CLANGS = {
    "x86_64": {
        "version": "23.1.8",
        "url": "https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.8/LLVM-23.1.8-Linux-X64.tar.xz",
        "sha256": "086f7f95f2273575072ad9adaabb5336eaa81ea3a9636543c08ef956de4e3d9e",
        "size": 2015234364,
        "files": ["bin/clang-23", "bin/lld", "bin/llvm-ar"],
        "dirs": ["lib/clang/23/include/"],
        "links": {"bin/clang": "clang-23", "bin/ld.lld": "lld"},
    },
    "aarch64": {
        "version": "23.1.8",
        "url": "https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.8/LLVM-23.1.8-Linux-ARM64.tar.xz",
        "sha256": "958455419baa6365f0cf410432cc909787a39a23ad36a94b1feef65fef7f5b2b",
        "size": 1828407308,
        "files": ["bin/clang-23", "bin/lld", "bin/llvm-ar"],
        "dirs": ["lib/clang/23/include/"],
        "links": {"bin/clang": "clang-23", "bin/ld.lld": "lld"},
    },
}
MACHINE = platform.machine()
PINNED_CLANG = PINNED_CLANGS.get(MACHINE, PINNED_CLANGS["x86_64"])
# Plain char is unsigned on arm64 Linux, signed on x86-64 and on the Mac's arm64: each compiler is told it is signed
CHAR_FLAG = " -fsigned-char" if MACHINE == "aarch64" else ""
PINNED_KEEP = 650 << 20
# What a compiler is tried with: the headers the translated C includes (rc.h, rc32_x87.h, rc_sse.h), compiled as
# build.ninja compiles it, and a program linked with it as lp-link.sh links one, with the libraries it names
# (on arm64 rc_sse.h's NEON in emmintrin.h's place)
PROBE_C = ('#include <string.h>\n#include <stdint.h>\n#include <math.h>\n'
           '#if defined(__aarch64__)\n#include <arm_neon.h>\n'
           'int lp_probe(double x) { float64x2_t v = vdupq_n_f64(x); return (int)sqrt(vgetq_lane_f64(v, 0)) + '
           '(int)strlen("x"); }\n#else\n#include <emmintrin.h>\n'
           'int lp_probe(double x) { __m128d v = _mm_set1_pd(x); return (int)sqrt(_mm_cvtsd_f64(v)) + '
           '(int)strlen("x"); }\n#endif\n')
PROBE_MAIN = 'int lp_probe(double);\nint main(void) { return lp_probe(4.0) != 3; }\n'
PROBE_LIBS = ["-l:libstdc++.so.6", "-l:libasound.so.2", "-ldl", "-lm", "-pthread"]


# What gcc and clang say when the system has killed the compiler proper, most likely as the memory ran out
KILLED = ("Killed signal terminated program", "unable to execute command: Killed", "\nKilled")


class BuildError(Exception):
    pass


def say_nothing(msg):
    pass


# --- folders -------------------------------------------------------------------------------------------------

def host_dir():
    """--host's default: the AppImage's usr/lib/rs-rearmed/learn-play, else the repository's build (make -C linux
    lp)."""
    for p in (os.path.join(ROOT, "..", "..", "lib", "rs-rearmed", "learn-play"),
              os.path.join(os.environ.get("RS_BUILD_DIR") or os.path.join(ROOT, "build"), "linux", "learn-play")):
        if os.path.isfile(os.path.join(p, "lp-host.o")):
            return os.path.abspath(p)
    return None


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def read_json(path):
    try:
        with open(path) as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def write_json(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".tmp", "w") as f:
        json.dump(data, f, indent=1, sort_keys=True)
        f.write("\n")
    os.replace(path + ".tmp", path)


# --- the build's tools ---------------------------------------------------------------------------------------

def kit_files(root=ROOT, kit=None):
    """KIT's files (or another list's: the Mac game's build, mac_build_linux.py) in root."""
    out = []
    for pat in KIT if kit is None else kit:
        found = sorted(glob.glob(os.path.join(root, pat)))
        if not found:
            raise BuildError("the build's tools are incomplete: nothing in %s matches %s" % (root, pat))
        out += [os.path.relpath(p, root) for p in found if os.path.isfile(p)]
    return out


def kit_hash(root=ROOT, kit=None):
    """A hash of KIT's files' names and contents."""
    h = hashlib.sha256()
    for rel in kit_files(root, kit):
        with open(os.path.join(root, rel), "rb") as f:
            h.update(rel.encode() + b"\0" + hashlib.sha256(f.read()).digest())
    return h.hexdigest()


def copy_kit(dest, root=ROOT, prune=True, kit=None, headers=True):
    """KIT's files from root into dest, each only when it differs; with prune, a file of dest's that is not one of
    them removed (the build's copy: dest is the kit alone). Without HEADERS, the runtime's headers stay the last
    build's when dest has them: kit_headers sees to those. Returns kit_hash."""
    files = kit_files(root, kit)
    if not headers and glob.glob(os.path.join(dest, HEADERS, "*.h")):
        files = [f for f in files if os.path.dirname(f) != HEADERS]
        files += [os.path.relpath(p, dest) for p in glob.glob(os.path.join(dest, HEADERS, "*.h"))]
    for rel in files:
        if os.path.dirname(rel) == HEADERS and not headers and os.path.isfile(os.path.join(dest, rel)):
            continue
        src, dst = os.path.join(root, rel), os.path.join(dest, rel)
        with open(src, "rb") as f:
            data = f.read()
        try:
            with open(dst, "rb") as f:
                if f.read() == data:
                    continue
        except OSError:
            pass
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst + ".tmp", "wb") as f:
            f.write(data)
        os.replace(dst + ".tmp", dst)
    keep = set(files)
    for d, _, names in os.walk(dest) if prune else ():
        for n in names:
            rel = os.path.relpath(os.path.join(d, n), dest)
            if rel not in keep and "__pycache__" not in rel:
                os.remove(os.path.join(d, n))
    return kit_hash(dest, kit)


def kit_headers(kit, lpb, root=ROOT, work=None, **how):
    """The runtime's headers in KIT, which copy_kit left as the last build had them, made this version's, unless this
    PC's compiler has the same of both (lp_build.py, headers_changed: HOW). A change for another processor, or of a
    comment, leaves them, and so the keys of what was made with them. WORK: beside each library there that has no
    record of what it was made from, as 1.24.0's builds leave them, the headers it was made with (Builder.made)."""
    here = os.path.join(kit, HEADERS)
    old, new = lpb.runtime_headers(here), lpb.runtime_headers(os.path.join(root, HEADERS))
    if old == new or lpb.headers_changed(old, new, **how) == set():
        return
    for lib in glob.glob(os.path.join(work, "game", "obj", "libgame_rc.a")) + \
            glob.glob(os.path.join(work, "modules", "*", "obj", "libgame_rc.a")) if work else ():
        if os.path.exists(lib + ".key") and not os.path.exists(lib + ".made"):
            write_json(lib + ".made", {"headers": old})
    for n in set(old) - set(new):
        os.remove(os.path.join(here, n))
    for n in new:
        shutil.copyfile(os.path.join(root, HEADERS, n), os.path.join(here, n + ".tmp"))
        os.replace(os.path.join(here, n + ".tmp"), os.path.join(here, n))


_lp_build = []


def lp_build_module(kit):
    """lp_build.py from the copy of the tools (its ROOT is the copy's)."""
    if not _lp_build:
        here = os.path.join(kit, "win-x86", "install")
        sys.path.insert(0, here)
        # another folder's, imported before (lp_install.py's, in a test run with the setup's tests): not the build's
        old = sys.modules.get("lp_build")
        if old is not None and os.path.dirname(os.path.abspath(old.__file__)) != here:
            del sys.modules["lp_build"]
        import lp_build
        if os.path.dirname(os.path.abspath(lp_build.__file__)) != here:
            raise BuildError("lp_build.py was loaded from %s, not the build's tools" % lp_build.__file__)
        _lp_build.append(lp_build)
    return _lp_build[0]


# --- the compiler --------------------------------------------------------------------------------------------

class Compiler:
    def __init__(self, kind, cc, ar, why="", own="$LP_CC"):
        self.kind, self.cc, self.ar, self.why, self.own = kind, cc, ar, why, own

    def record(self):
        return {"kind": self.kind, "cc": self.cc, "ar": self.ar}

    def describe(self):
        name = {"own": self.own, "clang": "the system's clang", "gcc": "the system's gcc",
                "pinned": "clang %s (LLVM's release, downloaded once)" % PINNED_CLANG["version"]}[self.kind]
        return "%s: %s" % (name, self.cc) + (" (%s)" % self.why if self.why else "")


def which(name):
    return shutil.which(name)


def probe(cc, ar, run=subprocess.run, source=None, cflags=None, link=None, libs=None):
    """None when cc and ar compile, archive, link and run what the build does; else what failed. SOURCE, CFLAGS,
    LINK and LIBS: another build's file and flags (the Mac game's, mac_build_linux.py) in Learn & Play's place."""
    link = ["-rdynamic"] if link is None else link
    with tempfile.TemporaryDirectory(prefix="lp-probe-") as d:
        with open(os.path.join(d, "p.c"), "w") as f:
            f.write(PROBE_C if source is None else source)
        with open(os.path.join(d, "m.c"), "w") as f:
            f.write(PROBE_MAIN)
        cmd = shlex.split(cc)
        steps = [cmd + (["-fPIE", "-fno-strict-aliasing", "-O2", "-w"] if cflags is None else cflags)
                 + ["-c", "p.c", "-o", "p.o"],
                 shlex.split(ar) + ["crs", "libp.a", "p.o"],
                 cmd + (["-fPIE"] if "-pie" in link else []) + ["-c", "m.c", "-o", "m.o"],
                 cmd + link + ["-o", "probe", "m.o", "-Wl,--start-group", "libp.a", "-Wl,--end-group"]
                 + (PROBE_LIBS if libs is None else libs),
                 [os.path.join(d, "probe")]]
        for argv in steps:
            try:
                r = run(argv, cwd=d, capture_output=True, text=True, errors="replace", timeout=120)
            except (OSError, subprocess.TimeoutExpired) as e:
                return "%s: %s" % (argv[0], e)
            if r.returncode:
                return "%s (exit %d): %s" % (" ".join(argv[:2]), r.returncode, (r.stderr or r.stdout).strip()[-400:])
    return None


def probe_cross(cc, ar, run=subprocess.run):
    """probe for a compiler whose programs run on another system (Android's NDK): all but the last step."""
    def all_but_the_program(argv, **kw):
        return subprocess.CompletedProcess(argv, 0, "", "") if len(argv) == 1 else run(argv, **kw)
    return probe(cc, ar, all_but_the_program, link=["-pie"], libs=["-lm"])


def ar_for(cc):
    """The archiver beside a compiler: the system's ar, else LLVM's (llvm-ar on the PATH or beside clang)."""
    if which("ar"):
        return "ar"
    if which("llvm-ar"):
        return "llvm-ar"
    exe = which(shlex.split(cc)[0])
    if exe:
        beside = os.path.join(os.path.dirname(os.path.realpath(exe)), "llvm-ar")
        if os.path.isfile(beside):
            return beside
    return "ar"


def pinned_dir(tools):
    return os.path.join(tools, "llvm-" + PINNED_CLANG["version"])


def pinned_compiler(tools, host, sysroot=None):
    """The pinned clang, if it is here, with a copy of the AppImage's sysroot beside it (a stable path: the
    compiler's command is part of the build's keys). SYSROOT: the AppImage's, where it is not host's sysroot/."""
    d = pinned_dir(tools)
    if not os.path.isfile(os.path.join(d, ".complete")):
        return None
    sysroot = stage_sysroot(sysroot or os.path.join(host, "sysroot"), os.path.join(tools, "sysroot"))
    if not sysroot:
        return None
    return Compiler("pinned", "%s --sysroot=%s -fuse-ld=lld%s" % (os.path.join(d, "bin", "clang"), sysroot, CHAR_FLAG),
                    os.path.join(d, "bin", "llvm-ar"))


def stage_sysroot(src, dest):
    """dest, a copy of the AppImage's sysroot, made again when that differs (its files' names and sizes)."""
    def manifest(top):
        out = []
        for d, _, names in os.walk(top):
            for n in sorted(names):
                p = os.path.join(d, n)
                out.append("%s %d" % (os.path.relpath(p, top), os.path.getsize(p)))
        return "\n".join(sorted(out))
    if not os.path.isdir(src):
        return None
    want = hashlib.sha256(manifest(src).encode()).hexdigest()
    stamp = os.path.join(dest, ".lp-sysroot")
    try:
        with open(stamp) as f:
            if f.read().strip() == want:
                return dest
    except OSError:
        pass
    shutil.rmtree(dest, ignore_errors=True)
    shutil.copytree(src, dest, symlinks=True)
    with open(stamp, "w") as f:
        f.write(want + "\n")
    return dest


NO_COMPILER = ("%s. Install clang or gcc with your distribution's package manager (on Ubuntu or Linux Mint: "
               "sudo apt install build-essential), then try again.")


def choose_compiler(work, tools, host, fetch=False, progress=None, say=say_nothing, run=subprocess.run,
                    fetcher=None, own=("LP_CC", "LP_AR"), what="Learn & Play's code", tester=None, sysroot=None,
                    install=None):
    """The compiler (see the module's doc): the recorded one while it still works, else the first that does. OWN,
    WHAT, TESTER, SYSROOT and INSTALL: another build's (the Mac game's, mac_build_linux.py): its variables for the
    compiler and the archiver, what it builds, its probe (probe's arguments), the sysroot for the pinned clang, and
    what to do when none works, for a build that never downloads one."""
    rec = read_json(os.path.join(work, "compiler.json"))
    tried = []
    test = tester or probe
    cc_env, ar_env = own
    sysroot = sysroot or os.path.join(host, "sysroot")
    if os.environ.get(cc_env):
        mine = os.environ[cc_env]
        cands = [Compiler("own", mine + CHAR_FLAG, os.environ.get(ar_env) or ar_for(mine), own="$" + cc_env)]
    else:
        cands = []
        if which("clang"):
            cands.append(Compiler("clang", "clang" + CHAR_FLAG, ar_for("clang")))
        for g in ("gcc", "cc"):
            if which(g):
                cands.append(Compiler("gcc", g + CHAR_FLAG, "ar"))
                break
        p = pinned_compiler(tools, host, sysroot)
        if p:
            cands.append(p)
        if rec:  # the recorded one first, when it is still among them
            cands.sort(key=lambda c: c.record() != rec)
    for c in cands:
        why = test(c.cc, c.ar, run)
        if why is None:
            write_json(os.path.join(work, "compiler.json"), c.record())
            return c
        tried.append("%s: %s" % (c.describe(), why))
        say("  %s does not build %s: %s" % (c.describe(), what, why))
    if os.environ.get(cc_env):
        raise BuildError("%s (%s) does not build %s: %s" % (cc_env, os.environ[cc_env], what, tried[0]))
    if install:
        raise BuildError("no compiler here builds %s%s: %s" % (what, "" if not tried else " (" + "; ".join(tried) + ")",
                                                             install))
    if not os.path.isfile(os.path.join(pinned_dir(tools), ".complete")):
        if not os.path.isdir(sysroot):  # (an AppImage built without LP_SYSROOT=1, as a release's is: a downloaded
            # compiler would have no headers to build with)
            raise BuildError(NO_COMPILER % ("The compiler on this PC can't build %s (the log says why)" % what if tried
                                            else "No compiler found"))
        if not fetch:
            raise BuildError("no compiler here builds %s%s; the setup downloads one (about %d GB)"
                             % (what, "" if not tried else " (" + "; ".join(tried) + ")", PINNED_CLANG["size"] >> 30))
        (fetcher or fetch_clang)(pinned_dir(tools), progress, say)
        p = pinned_compiler(tools, host, sysroot)
        if not p:
            raise BuildError("the AppImage has no sysroot for the downloaded compiler (%s)" % sysroot)
        why = test(p.cc, p.ar, run)
        if why is None:
            write_json(os.path.join(work, "compiler.json"), p.record())
            return p
        tried.append("%s: %s" % (p.describe(), why))
    raise BuildError("no compiler builds %s: %s" % (what, "; ".join(tried)))


def compiler_problem(tools, host, say=say_nothing, run=subprocess.run):
    """Why the build would find no compiler, or None: asked before Steam downloads the game, as the build comes last.
    SAY is told what each compiler tried failed on."""
    if not os.environ.get("LP_CC") and os.path.isdir(os.path.join(host, "sysroot")):
        return None  # (the build downloads one)
    with tempfile.TemporaryDirectory(prefix="lp-compiler-") as work:
        try:
            choose_compiler(work, tools, host, say=say, run=run)
        except BuildError as e:
            return str(e)
    return None


def fetch_clang(dest, progress=None, say=say_nothing, urlopen=urllib.request.urlopen, spec=PINNED_CLANG):
    """spec's archive downloaded beside dest (continuing a partial one), checked by its SHA-256, and the files the
    build runs taken out of it into dest; the archive is then deleted."""
    progress = progress or (lambda f, label: None)
    parent = os.path.dirname(dest)
    os.makedirs(parent, exist_ok=True)
    part = os.path.join(parent, os.path.basename(spec["url"]) + ".part")
    have = os.path.getsize(part) if os.path.isfile(part) else 0
    st = os.statvfs(parent)
    need = spec["size"] - have + PINNED_KEEP
    if st.f_bavail * st.f_frsize < need:
        raise BuildError("not enough free space for the compiler's download in %s: about %d MB needed"
                         % (parent, need >> 20))
    label = "Downloading clang %s (once)" % spec["version"]
    say("  the compiler: clang %s from LLVM's release, %d MB, once" % (spec["version"], spec["size"] >> 20))
    if have < spec["size"]:
        req = urllib.request.Request(spec["url"], headers={"User-Agent": "rs-rearmed-setup"})
        if have:
            req.add_header("Range", "bytes=%d-" % have)
        with urlopen(req, timeout=60) as r:
            if have and getattr(r, "status", 206) != 206:
                have = 0  # the server sends it all
            with open(part, "ab" if have else "wb") as f:
                n = have
                for b in iter(lambda: r.read(1 << 20), b""):
                    f.write(b)
                    n += len(b)
                    progress(0.8 * n / spec["size"], "%s… %d%%" % (label, 100 * n // spec["size"]))
    got = sha256_file(part)
    if got != spec["sha256"]:
        os.remove(part)
        raise BuildError("the compiler's download is not the one expected (SHA-256 %s, expected %s); it was deleted, "
                         "and the next run downloads it again" % (got, spec["sha256"]))
    tmp = dest + ".new"
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp)
    top = None
    want = set(spec["files"])
    done = 0
    with tarfile.open(part, "r|xz") as tf:
        for m in tf:
            top = top or m.name.split("/", 1)[0]
            rel = m.name[len(top) + 1:] if m.name.startswith(top + "/") else None
            if not rel or ".." in rel.split("/") or not (rel in want or any(rel.startswith(d) for d in spec["dirs"])):
                continue
            out = os.path.join(tmp, rel)
            if m.isdir():
                os.makedirs(out, exist_ok=True)
            elif m.isfile():
                os.makedirs(os.path.dirname(out), exist_ok=True)
                with tf.extractfile(m) as src, open(out, "wb") as f:
                    shutil.copyfileobj(src, f, 1 << 20)
                os.chmod(out, 0o755 if m.mode & 0o111 else 0o644)
                done += 1
                progress(0.8 + 0.2 * min(done / 400, 1.0), "Unpacking clang %s…" % spec["version"])
    missing = [f for f in spec["files"] if not os.path.isfile(os.path.join(tmp, f))]
    if missing:
        raise BuildError("the compiler's archive has no %s" % ", ".join(missing))
    for link, target in spec["links"].items():
        os.symlink(target, os.path.join(tmp, link))
    with open(os.path.join(tmp, ".complete"), "w") as f:
        f.write(spec["sha256"] + "\n")
    shutil.rmtree(dest, ignore_errors=True)
    os.replace(tmp, dest)
    os.remove(part)
    progress(1.0, "clang %s ready" % spec["version"])
    return dest


def use_compiler(c):
    """The build's compiler and archiver: gen_image.py's build.ninja and lp_build.py read $CC and $AR."""
    os.environ["CC"], os.environ["AR"] = c.cc, c.ar




# --- the build -----------------------------------------------------------------------------------------------

def module_library(work, name):
    """The translated library of a DLL in WORK."""
    return os.path.join(work, "modules", name, "obj", "libgame_rc.a")


def linux_builder(lp_build):
    class LinuxBuilder(lp_build.Builder):
        """lp_build.Builder with Linux's last step: lp-link.sh, not build.sh, and no Metal shaders."""
        WEIGHTS = {"translate:game": 0.23, "compile:game": 0.60, "modules": 0.15, "app": 0.02}
        DISCOVERY, DISCOVERY_SECS = 0.65, 100.0

        def __init__(self, *a, host, crew=None, cold_opt=None, **kw):
            super().__init__(*a, **kw)
            self.host, self.crew, self.cold_opt = host, crew, cold_opt

        def stage_dlls(self):
            """What an earlier build left of a DLL that this one does without goes: the link takes every library that is
            there. (A relink leaves it: an earlier version, whose program has no native code in the DLL's place, can
            then be gone back to.)"""
            for n in lp_build.left_out():
                shutil.rmtree(os.path.join(self.work, "modules", n), ignore_errors=True)
                for d in (os.path.join("modules", "in"), os.path.join("out", "dlls")):
                    lp_build.remove(os.path.join(self.work, d, n + ".dll"))
            super().stage_dlls()

        def app(self):
            out = os.path.join(self.work, "out")
            os.makedirs(os.path.join(out, "dlls"), exist_ok=True)
            # the game first, then a C runtime that isn't ours (the AppImage's object, or Microsoft's two), and each
            # other DLL whose library is there; those are weak in lp_main.c, so named (-u) to be taken from their archives
            crt = lp_driver.choose_crt(self.host)
            libs = {n: module_library(self.work, n) for n, _, _ in lp_build.MODULES if not (crt and n in lp_build.CRT)}
            there = [n for n in libs if os.path.isfile(libs[n])]
            args = [os.path.join(self.work, "game", "obj", "libgame_rc.a")] + \
                ([crt] if crt and crt != lp_driver.OURS else []) + \
                [libs[n] for n in there] + ["-Wl,-u,%s_rc32_mod" % n for n in there if n not in lp_build.CRT]
            exe = os.path.join(out, EXE)
            env = dict(os.environ, LP_LIBS=os.path.dirname(os.path.abspath(self.host)))
            os.makedirs(self.logs, exist_ok=True)
            logp = os.path.join(self.logs, "link.log")
            cmd = ["/bin/sh", os.path.join(self.host, "lp-link.sh"), exe + ".new",
                   os.path.join(self.host, "lp-host.o")] + args
            with open(logp, "w") as log:
                log.write(" ".join(shlex.quote(c) for c in cmd) + "\n")
                log.flush()
                r = self.runner(cmd, env=env, stdout=log, stderr=subprocess.STDOUT)
            if r.returncode:
                raise lp_build.BuildError("the link failed (exit %d); the log is %s:\n%s"
                                          % (r.returncode, logp, lp_build.tail(logp)))
            os.replace(exe + ".new", exe)
            if os.path.abspath(self.image) != os.path.join(out, "lp_game.exe"):
                shutil.copy2(self.image, os.path.join(out, "lp_game.exe"))
            for n, _, _ in lp_build.MODULES:
                src = os.path.join(self.work, "modules", "in", n + ".dll")
                if os.path.isfile(src):
                    shutil.copy2(src, os.path.join(out, "dlls", n + ".dll"))
            self.frac("app", 0.8)

        def corpus(self):
            """No Metal: the D3D9 layer's shaders are OpenGL's, made as the game plays."""
            return False

        @staticmethod
        def compile_retry(cmd, output):
            """A part the compiler failed on with an error of its own (gcc 16 on msvcr100's functions that set a
            resume point, rc32_gen.h's _setjmp: "SSA corruption") compiled again at -O1; one the system ended for want
            of memory once more as it was."""
            if "internal compiler error" in output and " -O2 " in cmd:
                return cmd.replace(" -O2 ", " -O1 ", 1)
            if any(s in output for s in KILLED):
                return cmd
            return None

    return LinuxBuilder


class Run:
    """One run of the build: the lock held, the tools copied, the compiler chosen."""

    def __init__(self, work, host, tools, progress=None, say=say_nothing, fetch=True, runner=subprocess.run,
                 fetcher=None, cross=False):
        self.work = os.path.abspath(work)
        self.host = os.path.abspath(host)
        self.progress = progress or (lambda f, label: None)
        self.say = say
        self.runner = runner
        for f in ("lp-host.o", "lp-link.sh"):
            if not os.path.isfile(os.path.join(self.host, f)):
                raise BuildError("no %s in %s (make -C linux lp)" % (f, self.host))
        os.makedirs(self.work, exist_ok=True)
        self.lock = open(os.path.join(self.work, ".lock"), "w")
        try:
            fcntl.flock(self.lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            self.lock.close()
            raise BuildError("another build of Learn & Play is running in %s" % self.work)
        try:
            self.kit = os.path.join(self.work, "kit")
            copy_kit(self.kit, headers=False)
            self.lp_build = lp_build_module(self.kit)
            self.compiler = choose_compiler(self.work, os.path.abspath(tools), self.host, fetch, self.progress, say,
                                            runner, fetcher, tester=probe_cross if cross else None)
            use_compiler(self.compiler)
            kit_headers(self.kit, self.lp_build, work=self.work)
        except BaseException:
            self.lock.close()
            raise
        say("  the compiler: %s" % self.compiler.describe())

    def builder(self, image, dlls, game, py, jobs=None):
        lpb = self.lp_build
        team = crew(lpb, jobs) if fast() else None
        if team:
            CREWS[:] = [team]
            os.nice(10)   # (it takes every processor: the desktop goes first)
        jobs = team.jobs if team else jobs or lpb.default_jobs()
        self.say("  %d jobs at a time%s" % (jobs, ", " + within(team) if team else ""))
        return linux_builder(lpb)(self.work, image, dlls, game, py, jobs, self.progress, self.say, self.runner,
                                  host=self.host, crew=team, cold_opt=COLD_OPT if fast() else None)

    def build(self, image, dlls, game, py, jobs=None):
        lpb = self.lp_build
        crt = lp_driver.choose_crt(self.host)
        self.say("  the C runtime: %s" % ("our own" if crt == lp_driver.OURS else "Wine's (%s)" % crt if crt else
                                          "Microsoft's, translated with the game"))
        without = lpb.left_out()
        rec = {"image": os.path.abspath(image), "dlls": os.path.abspath(dlls), "game": os.path.abspath(game),
               "py": py, "without": without, "abi": abi_key(lpb, without)}
        b = self.builder(rec["image"], rec["dlls"], rec["game"], py, jobs)
        try:
            secs = b.run()
        except lpb.BuildError as e:
            raise BuildError(str(e))
        write_json(os.path.join(self.work, "build.json"), rec)
        if os.environ.get("LP_KEEP_BUILD") != "1":
            freed = clean(self.work)
            self.say("  build files deleted: %d MB freed (the translated libraries are kept, to make a rerun quick)"
                     % (freed >> 20))
        return secs

    def link(self, rec):
        """The program linked again from the kept libraries, as the build's last step links it (relink)."""
        b = linux_builder(self.lp_build)(self.work, rec["image"], rec["dlls"], rec["game"], rec["py"], 1,
                                         self.progress, self.say, self.runner, host=self.host)
        b.label = "Linking Learn & Play's program"
        try:
            b.app()
        except self.lp_build.BuildError as e:
            raise BuildError(str(e))
        self.progress(1.0, "Linked")

    def close(self):
        self.lock.close()


def fast(env=None):
    """Whether the build takes its short ways (docs/linux/DESIGN.md): the images side by side, and the lighter -O1 for
    the functions that take no time in the game. RS_BUILD_FAST=0: one image after another, everything at -O2."""
    return (os.environ if env is None else env).get("RS_BUILD_FAST") != "0"


# The flags for the functions that aren't in hot.map: gcc takes 0.6 of -O2's time with them, clang 0.9. The second is one
# of -O2's: a jump from one of the game's functions to another stays a jump, so that a loop of them doesn't fill the
# thread's stack.
COLD_OPT = "-O1 -foptimize-sibling-calls"


# What a compile takes at its peak: so many bytes, and so many more for each byte of its C (docs/linux/details/PERFORMANCE.md)
COMPILE_MEMORY = {"gcc": (100 << 20, 120), "clang": (100 << 20, 80)}


def processors():
    """The processor threads this program may use (all there are where Python can't say: a Mac, which runs the tests)."""
    return len(os.sched_getaffinity(0)) if hasattr(os, "sched_getaffinity") else os.cpu_count() or 1


def crew(lpb, jobs=None, memory=None, compiler=None):
    """The places for the build's commands: one for each processor thread (or JOBS), within three quarters of the
    memory that is free now, the rest being for the desktop and what else is open; more, once more is free. COMPILER:
    what it says it is; None: lp_build's own."""
    memory = lpb.available_memory() if memory is None else memory
    return lpb.Crew(jobs or processors(), memory // 4 * 3,
                    COMPILE_MEMORY["clang" if "clang" in (compiler or lpb.compiler_version()) else "gcc"],
                    lpb.available_memory, lambda: lpb.available_memory() // 4 * 3)


def within(crew):
    """The CREW's memory, in the log's words."""
    return "as far as they fit in %.1f GB of memory, and in more once more is free" % (crew.memory / 1e9)


def abi_key(lpb, without=()):
    """What the translated libraries were made against that the program they are linked into has to match: the
    translator (the generated C's calls into the runtime), the hook tables (the hook points, edits and mid points by
    their places), the runtime's headers (rc_ctx and the rest), the built-in fixes' list (which functions the
    translation leaves out for the program's own) and the list of dead code it leaves out (a game that reached some of it
    is to be built again by the version that has the list put right). Not the compiler or the Python: those make the same
    code. WITHOUT: the DLLs that build left to the program's native code. A key without them is what an earlier version,
    which has no such code, looks for: it asks for a new build, where it would link a program that lacks them."""
    overrides = os.path.join(lpb.ROOT, "tools", "targets", "names", "overrides")
    k = {"translator": lpb.translator_hash(), "hooks": lpb.hook_tables_hash(),
         "runtime": lpb.tree_hash(lpb.files_in(os.path.join(lpb.RECOMP, "runtime"), (".h",))),
         "overrides": lpb.tree_hash(lpb.files_in(overrides, (".list",))),
         "drops": lpb.tree_hash([os.path.join(lpb.ROOT, "tools", "targets", lpb.TARGET, "drops.map")])}
    if without:
        k["without"] = sorted(without)
    return hashlib.sha256(json.dumps(k, sort_keys=True).encode()).hexdigest()


def relink_inputs(work):
    """What the last build recorded, when all of it is still there; else None."""
    rec = read_json(os.path.join(work, "build.json"))
    if not rec or not all(k in rec for k in ("image", "dlls", "game", "py")):
        return None
    if not os.path.isfile(rec["image"]):
        # the image the build copied (the setup's may be gone): the same bytes, the same key
        rec["image"] = os.path.join(work, "out", "lp_game.exe")
    if not (os.path.isfile(rec["image"]) and os.path.isfile(os.path.join(work, "game", "obj", "libgame_rc.a"))):
        return None
    return rec


def build(work, image, dlls, game, py, host, tools, jobs=None, progress=None, say=say_nothing, **kw):
    run = Run(work, host, tools, progress, say, **kw)
    try:
        secs = run.build(image, dlls, game, py, jobs)
    finally:
        run.close()
    say("Built %s in %d min" % (os.path.join(os.path.abspath(work), "out", EXE), round(secs / 60)))


def relink(work, host, tools, progress=None, say=say_nothing, **kw):
    """0 when WORK/out's program was linked again; EXIT_NO_LINK when there is nothing to link it from; EXIT_REBUILD
    when the kept libraries were made against another translator, hook tables, runtime or fixes than this AppImage's.
    The link alone: no translation or compile, and no compiler downloaded (fetch=False)."""
    work = os.path.abspath(work)
    rec = relink_inputs(work)
    if not rec:
        return EXIT_NO_LINK
    t0 = time.time()
    kw.setdefault("fetch", False)
    run = Run(work, host, tools, progress, say, **kw)
    try:
        if rec.get("abi") != abi_key(run.lp_build, rec.get("without") or ()):
            return EXIT_REBUILD
        if not lp_driver.choose_crt(run.host) and \
                not all(os.path.isfile(module_library(work, n)) for n in run.lp_build.CRT):
            say("  Microsoft's C runtime is not in what was built here (a setup with LP_MSCRT=1 puts it in)")
            return EXIT_REBUILD
        run.link(rec)
    finally:
        run.close()
    say("Linked %s again in %d s" % (os.path.join(work, "out", EXE), round(time.time() - t0)))
    return 0


def clean(work, everything=False):
    """The build's intermediates deleted (the generated C, the objects, the logs); kept: WORK/out, each translated
    library with its key, the DLLs as staged (modules/in) and the build's records, which a relink takes. everything:
    WORK, all of it. Returns the bytes freed."""
    work = os.path.abspath(work)
    if not os.path.isdir(work):
        return 0
    if not any(os.path.exists(os.path.join(work, d)) for d in ("game", "modules", "out", "kit")) or \
            work in ("/", os.path.realpath(os.path.expanduser("~"))):
        raise BuildError("%s does not look like Learn & Play's build folder; nothing deleted" % work)
    before = du(work)
    if everything:
        shutil.rmtree(work)
        return before
    for sub in ("game", "modules"):
        for d, subdirs, files in os.walk(os.path.join(work, sub), topdown=True):
            if os.path.basename(d) == "gen":
                shutil.rmtree(d)
                subdirs[:] = []
                continue
            for f in files:
                if not (f.startswith("libgame_rc.a") or os.path.basename(d) == "in"):
                    os.remove(os.path.join(d, f))
    for d, subdirs, files in os.walk(work, topdown=False):
        if d != work and not os.listdir(d):
            os.rmdir(d)
    return before - du(work)


def du(top):
    n = 0
    for d, _, files in os.walk(top):
        for f in files:
            try:
                n += os.lstat(os.path.join(d, f)).st_size
            except OSError:
                pass
    return n


# --- stopping ------------------------------------------------------------------------------------------------

def descendants(pid, proc="/proc"):
    """The processes under pid (its children, theirs, ...), deepest first."""
    kids = {}
    for d in os.listdir(proc) if os.path.isdir(proc) else ():
        if not d.isdigit():
            continue
        try:
            with open(os.path.join(proc, d, "stat")) as f:
                stat = f.read()
        except OSError:
            continue
        try:  # pid (comm) state ppid ...: comm may hold spaces and brackets
            state, ppid = stat[stat.rindex(")") + 2:].split()[:2]
        except ValueError:
            continue
        if state == "Z":   # (it has ended)
            continue
        kids.setdefault(int(ppid), []).append(int(d))
    out = []

    def walk(p):
        for c in kids.get(p, ()):
            walk(c)
            out.append(c)
    walk(pid)
    return out


CREWS = []   # the build's, whose waiting commands on_stop keeps from starting


def stop_children(proc="/proc", kill=os.kill, sleep=time.sleep):
    """SIGTERM to everything this process started (the translator and its workers, the compiles' shells and
    compilers), until none is left: a compile's thread may start one more between a look and the next. What is still
    there after a second gets SIGKILL."""
    for look in range(20):
        found = descendants(os.getpid(), proc)
        if not found and look:
            return
        for pid in found:
            try:
                kill(pid, signal.SIGTERM if look < 10 else signal.SIGKILL)
            except OSError:
                pass
        sleep(0.1)


def on_stop(signum, frame):
    # (not SIG_IGN: a command that starts at this moment would have it too, and go on alone beside the next build)
    signal.signal(signal.SIGTERM, lambda *a: None)
    signal.signal(signal.SIGHUP, lambda *a: None)
    for c in CREWS:
        c.stop()
    stop_children()
    try:
        # (not print: the signal may have come in the middle of one, and Python refuses a second then)
        os.write(1, b"stopped: the next run continues from here\n")
    except OSError:
        pass
    os._exit(130)  # the threads' pool would wait for its jobs; the lock goes with the process


def stop_with_parent():
    """SIGTERM when the process that started this one ends (Linux's PR_SET_PDEATHSIG), and now if it has already."""
    parent = os.getppid()
    try:
        import ctypes
        ctypes.CDLL(None, use_errno=True).prctl(1, signal.SIGTERM, 0, 0, 0)  # PR_SET_PDEATHSIG
    except (OSError, AttributeError):
        return
    if os.getppid() != parent:
        os.kill(os.getpid(), signal.SIGTERM)


# --- the command ---------------------------------------------------------------------------------------------

def main(argv=None):
    ap = argparse.ArgumentParser(prog="lp_build_linux.py", description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)

    def with_host(p):
        p.add_argument("work")
        p.add_argument("--host", default=host_dir(), required=host_dir() is None,
                       help="the folder with lp-host.o, lp-link.sh and sysroot/")
        p.add_argument("--tools", required=True, help="where a downloaded compiler is kept")
        p.add_argument("--progress-lines", action="store_true")
        return p

    p = with_host(sub.add_parser("build"))
    p.add_argument("--image", required=True)
    p.add_argument("--dlls", required=True)
    p.add_argument("--game", required=True)
    p.add_argument("--py", default=sys.executable)
    p.add_argument("--jobs", type=int, default=int(os.environ.get("LP_JOBS") or 0))
    with_host(sub.add_parser("relink"))
    with_host(sub.add_parser("compiler")).add_argument("--fetch", action="store_true")
    p = sub.add_parser("build-clean")
    p.add_argument("work")
    p.add_argument("--all", action="store_true")
    sub.add_parser("kit").add_argument("dest")
    try:
        a = ap.parse_args(argv)
    except SystemExit as e:
        return 64 if e.code else 0
    if a.cmd == "kit":
        copy_kit(os.path.abspath(a.dest), prune=False)
        return 0
    import gamefiles
    progress = gamefiles.Progress(getattr(a, "progress_lines", False))
    say = progress.say
    old = None
    if a.cmd in ("build", "relink", "compiler") and sys.platform.startswith("linux"):
        old = signal.signal(signal.SIGTERM, on_stop), signal.signal(signal.SIGHUP, on_stop)
        if a.progress_lines:
            stop_with_parent()
    try:
        return command(a, progress, say)
    finally:
        if old:
            signal.signal(signal.SIGTERM, old[0])
            signal.signal(signal.SIGHUP, old[1])


def command(a, progress, say):
    try:
        if a.cmd == "build":
            build(a.work, a.image, a.dlls, a.game, a.py, a.host, a.tools, a.jobs or None, progress, say)
        elif a.cmd == "relink":
            code = relink(a.work, a.host, a.tools, progress, say)
            if code == EXIT_NO_LINK:
                say("error: nothing to link Learn & Play's program from in %s: it is to be built again" % a.work)
            elif code == EXIT_REBUILD:
                say("error: this version of RS Re-ARMed translates Learn & Play another way: it is to be built again")
            return code
        elif a.cmd == "build-clean":
            freed = clean(a.work, a.all)
            say("Build files deleted: %d MB freed%s" % (freed >> 20, "" if a.all else
                                                         " (the translated libraries are kept, to make a rerun quick)"))
        elif a.cmd == "compiler":
            work = os.path.abspath(a.work)
            os.makedirs(work, exist_ok=True)
            print(choose_compiler(work, os.path.abspath(a.tools), os.path.abspath(a.host), a.fetch, progress,
                                  say).describe())
    except BuildError as e:
        say("error: %s" % e)
        return 1
    except OSError as e:
        say("error: %s" % e)
        return 1
    except KeyboardInterrupt:
        say("stopped: the next run continues from here")
        return 130
    return 0


if __name__ == "__main__":
    sys.exit(main())
