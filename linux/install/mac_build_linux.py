#!/usr/bin/env python3
"""The Mac game's program on arm64 Linux, built on the PC that has the game (not released; docs/linux/ARM64.md): the
game's x86-64 code translated to C by the recompiler's 64-bit route, as the Mac's arm64 app has it
(tools/ws7/recomp/app/build-m4.sh), compiled for arm64 and linked with the rest of the program, which is built without
the game (linux/mac/mac.mk), as Learn & Play's program is (lp_build_linux.py).

    mac_build_linux.py build --image IMAGE --host DIR --work WORK --py PYTHON [--jobs N] [--clang-flags FLAGS]
                             [--from translation|thunks|link]
        1. the target's names and skip lists (tools/targets/targets.py gen) into WORK/target;
        2. the skip list of the override modules --host's modules.txt names, in its order (WORK/skip.txt): the game
           functions mac-host.o has in their place are left out of the translation, those only they called dropped,
           the hook points wrapped;
        3. IMAGE translated (gen_image.py, with the Mac's choices: the whole image in x86's memory order, -w
           -DRC_ABI_TRUST, -O2) into WORK/gen, and compiled (its build.ninja, run by lp_build.py's Ninja: no ninja
           needed) into WORK/obj/libgame_rc.a;
        4. each dropped function the translation still calls put back in, and 3 done again, until none is: at most 8
           passes, as build-m4.sh ("image pass N: K dropped addresses still referenced"), here by the ELF names
           (F_<address>; the Mac's are _F_<address>);
        5. the imports' thunks (gen_thunks.py --host linux: the Darwin layer's prototypes) into WORK/obj/thunks.o;
        6. mac-link.sh: mac-host.o, the thunks and libgame_rc.a into WORK/out/rs-rearmed, with the project's libraries
           beside it, from --host's parent folder, where they are when the program runs.
        --from thunks and --from link start at 5 and 6, from what an earlier build left in WORK: after a change to
        the program's part (make -C linux mac) or to the thunks' generator, the game is not translated again.

--host: the folder with mac-host.o, mac-link.sh, libz.a and modules.txt (make -C linux mac: build/linux/mac-game),
whose parent has the libraries the program links with and loads (SDL 3 where the system has none, the Steam
library, the renderer's and Cg's). --py: a Python with capstone (requirements.txt), for the translator and the thunks.

The compiler is $CC (default cc), which has to make arm64 Linux code (a cross compiler too: clang
--target=aarch64-linux-gnu --sysroot=DIR), and is told that plain char is signed where it isn't already, as the
shared sources expect (-fsigned-char); the archiver $AR (default ar), and $NM (default nm) reads the archive's names.
The thunks' prototypes come from clang's AST (tools/ws7/recomp/thunks/sigs.py): $CC where it is a clang, else
`clang`, with $CC's --target and --sysroot (--clang-flags in their place).

Logs in WORK/logs, the steps' times and the sizes in WORK/build.json. The generated C and all that is made from it is
the user's own game: it stays in WORK. Exit status: 0 done, 1 failed (said on stdout), 64 usage. Standard library
only (the translator's Python has capstone).
"""
import argparse
import glob
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
RECOMP = os.path.join(ROOT, "tools", "ws7", "recomp")
TARGET = "mac-x64"
EXE = "rs-rearmed"
# build-m4.sh's choices, which build.sh passes to gen_image.py: the whole image in x86's memory order (its TUs with
# -DRC_MO_TSO), the register traffic trusted to the ABI, -O2
TSO_ALL = "100000000-110000000"
TRANSLATE_CFLAGS = "-w -DRC_ABI_TRUST"
OPT = "-O2"
PASSES = 8
# The thunks as the Mac's app compiles them (tools/ws7/recomp/app/build.sh), position independent as the program is
THUNK_CFLAGS = ["-fPIE", "-O2", "-g", "-fno-strict-aliasing", "-ffp-contract=off", "-w", "-DRC_ABI_TRUST"]
# What the program loads from its own folder: the Steam library, the renderer's and Cg (src/imports.c), the renderer's
# OpenGL (libRSOpenGL's), SDL 3 where the system has none, and each sound server's module
LIBRARIES = ["libsteam_api.so", "libRSOpenGL.so", "libRSSystemGL.so", "libCg.so", "libSDL3.so.0"]
STEPS = ("translation", "thunks", "link")
GAME_NAME = re.compile(r"^F_([0-9a-f]+)$")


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
    """The lines of the modules' skip files (tools/targets: ADDRESS, ADDRESS drop, ADDRESS wrap), in the modules'
    order, comments left out. A module without one would be linked beside the translation of what it stands in for."""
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
    """What a skip list leaves out: (functions the modules stand in for, dropped, hook points)."""
    plain, drop, wrap = set(), set(), set()
    for ln in lines:
        p = ln.split()
        a = int(p[0], 16)
        (drop if len(p) > 1 and p[1] == "drop" else wrap if len(p) > 1 and p[1] == "wrap" else plain).add(a)
    return len(plain - drop - wrap), len(drop), len(wrap - drop)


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


def lp_build_ninja():
    """lp_build.py's Ninja (win-x86/install): build.ninja run with no ninja, as Learn & Play's build runs it."""
    sys.path.insert(0, os.path.join(ROOT, "win-x86", "install"))
    import lp_build
    return lp_build


# --- the build -------------------------------------------------------------------------------------------------

class Build:
    def __init__(self, image, host, work, py, jobs=None, clang_flags=None, say=say_line, run=subprocess.run,
                 ninja=None, env=None):
        self.image = os.path.abspath(image) if image else None
        self.host = os.path.abspath(host)
        self.work = os.path.abspath(work)
        self.py = py
        self.say = say
        self.runner = run
        self.env = dict(os.environ if env is None else env)
        self.cc = compiler(self.env)
        self.env["CC"] = " ".join(shlex.quote(w) for w in self.cc)  # gen_image.py's build.ninja runs it so
        self.env.setdefault("AR", "ar")
        self.env["RC_TARGET"] = TARGET
        self.nm = shlex.split(self.env.get("NM") or "nm")
        self.clang, self.clang_flags = ast_clang(self.cc, clang_flags)
        self._ninja = ninja
        self.jobs = jobs
        self.logs = os.path.join(self.work, "logs")
        self.gen = os.path.join(self.work, "gen")
        self.obj = os.path.join(self.work, "obj")
        self.out = os.path.join(self.work, "out")
        self.target_dir = os.path.join(self.work, "target")
        self.archive = os.path.join(self.obj, "libgame_rc.a")
        self.thunks_c = os.path.join(self.work, "thunks.c")
        self.thunks_o = os.path.join(self.obj, "thunks.o")
        self.record = {"steps": [], "passes": []}

    # (subprocess.run, its output into a log of WORK/logs, where a failure is said with the log's end; or captured)
    def run(self, cmd, log=None, what=None, **kw):
        kw.setdefault("env", self.env)
        if log:
            os.makedirs(self.logs, exist_ok=True)
            path = os.path.join(self.logs, log)
            with open(path, "w") as f:
                f.write(" ".join(shlex.quote(c) for c in cmd) + "\n")
                f.flush()
                r = self.runner(cmd, stdout=f, stderr=subprocess.STDOUT, **kw)
            if r.returncode:
                raise BuildError("%s failed (exit %d); the log is %s:\n%s" % (what or cmd[0], r.returncode, path,
                                                                              tail(path)))
            return r
        return self.runner(cmd, capture_output=True, text=True, **kw)

    def timed(self, name, fn, *a):
        t = time.time()
        v = fn(*a)
        self.record["steps"].append({"step": name, "seconds": round(time.time() - t, 1)})
        return v

    def ninja(self):
        if self._ninja is None:
            self._ninja = lp_build_ninja().Ninja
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
        for f in ("mac-host.o", "mac-link.sh", "libz.a", "modules.txt"):
            if not os.path.isfile(os.path.join(self.host, f)):
                raise BuildError("%s has no %s: make -C linux mac makes the program's part there" % (self.host, f))

    # 1, 2
    def target(self):
        self.run([sys.executable, "-I", os.path.join(ROOT, "tools", "targets", "targets.py"), "gen", "--target",
                  TARGET, self.target_dir], log="target.log", what="the target's tables (targets.py gen)")

    def skip_list(self):
        names = modules(self.host)
        lines = skip_lines(self.target_dir, names)
        n, d, w = summary(lines)
        self.say("skip list: the modules %s: %d game functions in mac-host.o, %d dropped, %d hook points"
                 % (" ".join(names), n, d, w))
        return lines

    def write_skip(self, lines):
        with open(os.path.join(self.work, "skip.txt"), "w") as f:
            f.write("".join(ln + "\n" for ln in lines))

    # 3
    def translate(self, n):
        tso = os.path.join(self.work, "tso-all.txt")
        with open(tso, "w") as f:
            f.write(TSO_ALL + "\n")
        cmd = [self.py, "-I", os.path.join(RECOMP, "build", "gen_image.py"), self.image, self.gen,
               "--jobs", str(self.jobs), "--tso-ranges", tso, "--obj-dir", self.obj, "--target", TARGET,
               "--cflags=" + TRANSLATE_CFLAGS, "--opt=" + OPT, "--skip", os.path.join(self.work, "skip.txt")]
        log = "translate.%d.log" % n
        self.run(cmd, log=log, what="the translation (gen_image.py)")
        last = [ln for ln in tail(os.path.join(self.logs, log), 3).splitlines() if ln.startswith("generated ")]
        if last:
            self.say("  " + last[-1])

    def compile(self, n):
        os.makedirs(self.logs, exist_ok=True)
        shown = [0]

        def progress(done, total):
            if done * 10 // total > shown[0] or done == total:
                shown[0] = done * 10 // total
                self.say("  compiled %d of %d" % (done, total))
        with open(os.path.join(self.logs, "compile.%d.log" % n), "w") as log:
            try:
                ran = self.ninja()(os.path.join(self.gen, "build.ninja")).run(self.jobs, progress, log)
            except Exception as e:  # lp_build.BuildError: the command and the compiler's words
                raise BuildError(str(e))
        self.say("  %d compiled (the rest as they were)" % ran)

    def still_referenced(self, lines):
        r = self.run(self.nm + ["-u", self.archive])
        if r.returncode:
            raise BuildError("%s -u %s failed: %s" % (" ".join(self.nm), self.archive, (r.stderr or "").strip()))
        return sorted(referenced(r.stdout) & dropped(lines))

    # 3, 4
    def image_passes(self, lines):
        for n in range(1, PASSES + 1):
            self.write_skip(lines)
            t = time.time()
            self.translate(n)
            t1 = time.time()
            self.compile(n)
            t2 = time.time()
            again = self.still_referenced(lines)
            self.record["passes"].append({"pass": n, "translation": round(t1 - t, 1), "compile": round(t2 - t1, 1),
                                          "undropped": len(again)})
            self.say("image pass %d: %d dropped addresses still referenced" % (n, len(again)))
            if not again:
                return lines
            lines = undrop(lines, set(again))
        raise BuildError("the skip list did not converge in %d passes" % PASSES)

    # 5
    def thunks(self):
        cmd = [self.py, "-I", os.path.join(RECOMP, "thunks", "gen_thunks.py"), self.image, self.thunks_c, "--host",
               "linux", "--report", os.path.join(self.work, "thunks.json"),
               "--clang-flags", " ".join(shlex.quote(w) for w in self.clang_flags)]
        env = dict(self.env, RC_SIGS_CLANG=" ".join(shlex.quote(w) for w in self.clang))
        self.run(cmd, log="thunks.log", what="the thunks (gen_thunks.py)", env=env)
        for ln in tail(os.path.join(self.logs, "thunks.log"), 400).splitlines():
            if ln.startswith("{") or ln.startswith("[gen_thunks] the Darwin layer"):
                self.say("  thunks: " + ln)
        os.makedirs(self.obj, exist_ok=True)
        self.run(self.cc + THUNK_CFLAGS + ["-I", os.path.join(RECOMP, "runtime"), "-c", self.thunks_c, "-o",
                                           self.thunks_o], log="thunks.cc.log", what="the thunks' compile")

    # 6
    def link(self):
        for f in (self.archive, self.thunks_o):
            if not os.path.isfile(f):
                raise BuildError("no %s: the build before this step has not been made (build without --from)" % f)
        libs = os.path.dirname(self.host)
        os.makedirs(self.out, exist_ok=True)
        exe = os.path.join(self.out, EXE)
        env = dict(self.env, MAC_LIBS=libs)
        # (the linker fails on a name nothing defines: none may be missing; a weak one, the HOOKS' optional
        # functions, stays 0)
        self.run(["/bin/sh", os.path.join(self.host, "mac-link.sh"), exe + ".new", os.path.join(self.host, "mac-host.o"),
                  self.thunks_o, self.archive], log="link.log", what="the link (mac-link.sh)", env=env)
        os.replace(exe + ".new", exe)
        copied, missing = [], []
        for name in LIBRARIES + sorted(os.path.basename(p) for p in glob.glob(os.path.join(libs, "libRSAudio*.so"))):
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
        self.record["sizes"] = s
        return s

    def build(self, start="translation"):
        if start not in STEPS:
            raise BuildError("--from takes %s, not %s" % (", ".join(STEPS), start))
        t0 = time.time()
        self.check_host()
        machine = self.check_compiler()
        if start != "link" and not (self.image and os.path.isfile(self.image)):
            raise BuildError("no image at %s (the decrypted game: tools/steamless/decrypt.py)" % self.image)
        if self.jobs is None:
            self.jobs = lp_build_ninja().default_jobs(compiler="clang" if "clang" in self.cc[0] else "")
        self.say("the Mac game for %s: %s, %d jobs, in %s" % (machine, self.env["CC"], self.jobs, self.work))
        os.makedirs(self.work, exist_ok=True)
        if start == "translation":
            self.timed("target", self.target)
            lines = self.skip_list()
            self.timed("image", self.image_passes, lines)
        if start in ("translation", "thunks"):
            self.timed("thunks", self.thunks)
        self.timed("link", self.link)
        s = self.sizes()
        self.record["seconds"] = round(time.time() - t0, 1)
        with open(os.path.join(self.work, "build.json"), "w") as f:
            json.dump(self.record, f, indent=1)
        self.say("done in %.0f s: libgame_rc.a %s, thunks.o %s, %s %s"
                 % (time.time() - t0, megabytes(s["libgame_rc.a"]), megabytes(s["thunks.o"]), EXE, megabytes(s[EXE])))
        return os.path.join(self.out, EXE)


def main(argv=None):
    ap = argparse.ArgumentParser(prog="mac_build_linux.py", description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build", help="translate, compile and link the Mac game's program for arm64 Linux")
    b.add_argument("--image", help="the decrypted game (Rocksmith2014_x64_decrypted)")
    b.add_argument("--host", required=True, help="the folder with mac-host.o, mac-link.sh, libz.a and modules.txt")
    b.add_argument("--work", required=True, help="the build's folder (the game's translation is made there)")
    b.add_argument("--py", default=sys.executable, help="a Python with capstone, for the translator and the thunks")
    b.add_argument("--jobs", type=int, help="compiles and translations at once (default: as many as fit)")
    b.add_argument("--clang-flags", help="the flags of the thunks' AST runs (default: $CC's --target and --sysroot)")
    b.add_argument("--from", dest="start", choices=STEPS, default="translation",
                   help="start at this step, from what an earlier build left in WORK")
    try:
        a = ap.parse_args(argv)
    except SystemExit as e:
        return 64 if e.code else 0
    if a.start != "link" and not a.image:
        print("mac_build_linux.py build: --image is needed (but with --from link)", file=sys.stderr)
        return 64
    try:
        Build(a.image, a.host, a.work, a.py, jobs=a.jobs,
              clang_flags=None if a.clang_flags is None else shlex.split(a.clang_flags)).build(a.start)
    except BuildError as e:
        print("mac_build_linux.py: %s" % e, flush=True)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
