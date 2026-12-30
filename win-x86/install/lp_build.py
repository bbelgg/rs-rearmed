"""Build and install steps for the Windows game (lp_install.py build, app-install, build-clean).

    build WORK --image EXE --dlls DIR --game DIR [--py PYTHON] [--jobs N]
        translate the game image and the DLLs it runs with (gen_image_pe.py), compile them, build
        libRSOpenGL (build_gl.sh), the Win32 seam, the runtime and the app, link
        WORK/out/rs2014_lp (win-x86/build/build.sh), and make the Metal shader corpus
        WORK/out/rsmsl-corpus.bin from the game files (tools/metal/make-corpus.sh --learn-play; without it
        the app works, it compiles its shaders while it plays). Each translation is keyed by the SHA-256 of its
        input and of the translator; a step whose key matches what is there is skipped, so a run
        that was stopped continues where it was, and a rerun after an update redoes only what the
        update changed.
    app-install WORK --game DIR [--app APP]
        the app bundle (default ~/Applications/RS Re-ARMed Learn & Play.app; $LP_NATIVE_APP) from
        WORK/out, ad-hoc signed, and its folder ~/Library/Application Support/RS Re-ARMed/learn-play
        ($LP_HOME): game-dir (the game folder the app reads: its own copy, game/), gamefiles.py,
        cache_overlay.py, bank_players.py and psarc_key.py, userdata/, steam/, logs/ (win-x86/app/lp_main.c).
    build-clean WORK [--all]
        delete the build's intermediates; keep each translated library and its key (a cache that
        makes a rerun skip the translation), or nothing with --all.

The tools are the Xcode command line tools' (clang, make, libtool, xcrun) and the system's (codesign,
python3): no CMake, no Ninja, no Homebrew, no Rosetta. The translator needs a Python with capstone (--py).
Build output is derived from the user's own game and DLLs: it stays on this Mac."""
import contextlib
import hashlib
import heapq
import json
import os
import plistlib
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
RECOMP = os.path.join(ROOT, "tools", "ws7", "recomp")
RUNTIME = os.path.join(RECOMP, "runtime")
WINBUILD = os.path.join(ROOT, "win-x86", "build")
APP_NAME = "RS Re-ARMed Learn & Play"
ORIGINAL_NAME = "Rocksmith 2014 Learn & Play"  # RS_REARMED=0: the game's own Dock and menu name
APP_SHORT_NAME = "RS Re-ARMed LP"
ORIGINAL_SHORT_NAME = "Rocksmith 2014 LP"  # RS_REARMED=0: the game's own short bundle and menu name
BUNDLE_ID = "io.github.bbelgg.rs-rearmed.learn-play"
EXE = "rs2014_lp"
TARGET = "win-x86"  # tools/targets
HOT = os.path.join(ROOT, "tools", "targets", TARGET, "hot.map")  # the functions that take the time while the game runs
FALSE_RELOCS = os.path.join(ROOT, "tools", "targets", TARGET, "false_relocs.map")  # (gen_image_pe.py --no-gaps reads it)


class BuildError(Exception):
    pass


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def tree_hash(paths):
    """SHA-256 over the names and contents of files (sorted), for keys."""
    h = hashlib.sha256()
    for p in sorted(paths):
        h.update(os.path.relpath(p, ROOT).encode() + b"\0")
        with open(p, "rb") as f:
            h.update(hashlib.sha256(f.read()).digest())
    return h.hexdigest()


def files_in(d, exts):
    return [os.path.join(d, f) for f in os.listdir(d) if f.endswith(exts) and not f.startswith("._")]


def hook_tables_hash():
    """The tables the translation is made from (gen_image_pe.py --target): which of the game's functions are hook
    points and relaxed ones, and the edits and mid points, which the generated code holds by their places in
    names/edits.list and names/mids.list (xlat/inner.py). A change to one that kept the translated code would
    leave a new point without its call, or an old one calling another's hooks."""
    tables = os.path.join(ROOT, "tools", "targets")
    return tree_hash([os.path.join(tables, "names", n + ".list") for n in ("hooks", "relaxed", "edits", "mids")] +
                     [os.path.join(tables, TARGET, n + ".map") for n in ("symbols", "relaxed", "edits", "mids", "likely")] +
                     [os.path.join(tables, "targets.py")])


def translator_hash():
    """The translator's sources: a change to any of them is a new translation."""
    return tree_hash(files_in(os.path.join(RECOMP, "xlat"), (".py",)) +
                     [os.path.join(RECOMP, "build", f) for f in ("gen_image_pe.py", "gen_image.py")])


def host_cc():
    """The compiler gen_image.py's build.ninja runs (its host_tools): clang on the Mac; on Linux $CC, default cc."""
    return "clang" if sys.platform == "darwin" else os.environ.get("CC") or "cc"


_cc_version = []


def compiler_version():
    """What the compiler says to --version."""
    if not _cc_version:
        r = subprocess.run(shlex.split(host_cc()) + ["--version"], capture_output=True, text=True)
        _cc_version.append(r.stdout)
    return _cc_version[0]


def compiler_hash(headers=None):
    """What compiling the generated C depends on besides the C: the runtime headers (or HEADERS) and the compiler."""
    return headers_hash(runtime_headers() if headers is None else headers) + hashlib.sha256(
        compiler_version().encode()).hexdigest()


# --- what a change of the runtime's headers reaches --------------------------------------------------------
#
# Every generated file includes all of the runtime's headers and uses few of their helpers. So after a change of a
# helper most objects are what compiling them again would make them. headers_changed says which:
#
#   * It compares the headers as this PC's compiler has them. A change for another processor, or of a comment, is none.
#   * Their macros and inline functions are compared by name. What uses one that changed counts as changed, and so does
#     a macro that puts names together (##), as what it names can't be told.
#   * All else they declare (rc_ctx, the runtime's functions) has to be the same, or everything is compiled again.
#
# A file with none of the changed names in it is then the same file to the compiler as before (Builder.reuse).


def runtime_headers(folder=None):
    """{name: text} of the runtime's headers, or of those in FOLDER."""
    out = {}
    for p in files_in(folder or RUNTIME, (".h",)):
        with open(p, encoding="utf-8") as f:
            out[os.path.basename(p)] = f.read()
    return out


def headers_hash(headers):
    """tree_hash of the runtime's headers, had they been these."""
    h = hashlib.sha256()
    for n in sorted(headers):
        h.update(b"tools/ws7/recomp/runtime/" + n.encode() + b"\0" + hashlib.sha256(headers[n].encode()).digest())
    return h.hexdigest()


C_TOKEN = re.compile(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[A-Za-z_]\w*|\.?\d[\w.]*|\S')
C_NAME = re.compile(r"[A-Za-z_]\w*")


def function_name(head):
    """The name a function's tokens before its body define, or None: the word before its parameters."""
    k = len(head) - 1
    while k > 0 and head[k] == ")":
        depth = 0
        while k >= 0:
            depth += {")": 1, "(": -1}.get(head[k], 0)
            k -= 1
            if depth == 0:
                break
        if k >= 0 and C_NAME.fullmatch(head[k]):
            if head[k] not in ("__attribute__", "__asm__", "asm"):
                return head[k]
            k -= 1      # an attribute after the parameters
    return None


def header_items(text, folder):
    """TEXT (cc -E -dD) as {name: (macro, function)}, each as it stands at the end, the list of all else in it, and the
    macros of FOLDER's headers that put names together (##)."""
    named, rest, pasting = {}, [], set()
    item, depth, fn, ours = [], 0, None, False
    for line in text.splitlines():
        if line.startswith("#"):
            m = re.match(r"#\s*(?:define|undef)\s+(\w+)", line)
            at = re.match(r'#\s*(?:line\s+)?\d+\s*(?:"([^"]*)")?', line)   # where the lines after it are from
            if m:
                named[m.group(1)] = (" ".join(line.split()), named.get(m.group(1), ("", ""))[1])
                if ours and "##" in line:
                    pasting.add(m.group(1))
            elif at:
                ours = (at.group(1) or "").startswith(folder + os.sep)
            else:   # a pragma
                rest.append(line)
            continue
        for t in C_TOKEN.findall(line):
            if t == "{" and depth == 0:
                fn = function_name(item)
            item.append(t)
            depth += {"(": 1, "[": 1, "{": 1, ")": -1, "]": -1, "}": -1}.get(t, 0)
            if depth == 0 and (t == ";" or (t == "}" and fn)):
                if t == "}":
                    named[fn] = (named.get(fn, ("", ""))[0], " ".join(item))
                else:
                    rest.append(" ".join(item))
                item, fn = [], None
    return named, rest + ([" ".join(item)] if item else []), pasting


# What the generated C includes (the parts, their table.c), and how it is compiled: the parts, and the rest
INCLUDES = ("rc32_gen.h", "rc_hook.h")
FLAGS = (("-DRC_GUEST32", "-DRC_MO_TSO"), ("-DRC_GUEST32",))


def headers_seen(headers, cc, include, flags):
    """header_items of HEADERS as a file that includes INCLUDE has them, compiled by CC with FLAGS; None when it doesn't
    take them."""
    arch = ["-arch", "arm64"] if sys.platform == "darwin" else ["-fPIE"]
    opt = shlex.split(TRANSLATE_OPTS[-1].partition("=")[2])
    with tempfile.TemporaryDirectory(prefix="lp-headers-") as d:
        for n, t in headers.items():
            with open(os.path.join(d, n), "w", encoding="utf-8") as f:
                f.write(t)
        src = os.path.join(d, "all.c")
        with open(src, "w") as f:
            f.write("".join('#include "%s"\n' % n for n in include))
        r = subprocess.run(shlex.split(cc) + arch + list(flags) + opt + ["-w", "-I", d, "-E", "-dD", src],
                           capture_output=True, text=True, errors="replace")
    return header_items(r.stdout, d) if r.returncode == 0 else None


def headers_changed(old, new, cc=None, include=INCLUDES, flags=FLAGS):
    """The names of what differs between two sets of headers, and of what uses it, compiled in any of the ways of FLAGS.
    None of them: the compiler has the same of both. None: everything made with the one is to be compiled again with the
    other."""
    out = set()
    for way in flags if old != new else ():
        a, b = (headers_seen(h, cc or host_cc(), include, way) for h in (old, new))
        if a is None or b is None or a[1] != b[1]:
            return None
        names = set(a[0]) | set(b[0])
        changed = {n for n in names if a[0].get(n) != b[0].get(n)}
        if changed:
            changed |= a[2] | b[2]
        uses = {n: set(C_NAME.findall(" ".join(a[0].get(n, ()) + b[0].get(n, ())))) for n in names}
        more = changed
        while more:
            more = {n for n in names - changed if uses[n] & changed}
            changed |= more
        out |= changed
    return out


_not_in_names = bytes(c if c < 128 and (chr(c).isalnum() or c == 0x5f) else 0x20 for c in range(256))


def names_in(text):
    """The words of a C file (bytes): every name in it, among others."""
    return {w.decode() for w in set(text.translate(_not_in_names).split())}


def read_key(path):
    try:
        with open(path) as f:
            return f.read().strip()
    except OSError:
        return ""


def remove(path):
    try:
        os.remove(path)
    except FileNotFoundError:
        pass


def write_key(path, key):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".tmp", "w") as f:
        f.write(key + "\n")
    os.replace(path + ".tmp", path)


# --- build.ninja, without Ninja --------------------------------------------------------------------------

class Ninja:
    """The subset of build.ninja that gen_image.py's write_ninja writes: top-level variables, rules with a
    command (and a depfile), `build OUT: RULE IN... [| IMPLICIT...]` with indented bindings, `default`.
    An output is rebuilt when it is missing, its command changed (OUT.cmd holds the last one), or an
    input, an implicit input or a header in its depfile is newer."""

    def __init__(self, path):
        self.dir = os.path.dirname(os.path.abspath(path))
        self.vars, self.rules, self.edges = {}, {}, []
        cur = None
        with open(path) as f:
            for raw in f:
                line = raw.rstrip("\n")
                if not line.strip() or line.lstrip().startswith("#"):
                    continue
                if line.startswith("  ") and cur is not None:
                    k, _, v = line.strip().partition("=")
                    cur[k.strip()] = v.strip()
                    continue
                cur = None
                if line.startswith("rule "):
                    cur = self.rules.setdefault(line[5:].strip(), {})
                elif line.startswith("build "):
                    outs, _, rest = line[6:].partition(":")
                    parts = rest.split()
                    rule, deps = parts[0], parts[1:]
                    implicit = []
                    if "|" in deps:
                        k = deps.index("|")
                        deps, implicit = deps[:k], deps[k + 1:]
                    cur = {}
                    self.edges.append({"out": outs.strip(), "rule": rule, "in": deps, "implicit": implicit,
                                       "vars": cur})
                elif line.startswith("default ") or line.startswith("ninja_required_version"):
                    pass
                else:
                    k, _, v = line.partition("=")
                    self.vars[k.strip()] = v.strip()

    def expand(self, s, scope):
        def sub(m):
            name = m.group(1) or m.group(2)
            if name is None:
                return "$"
            v = scope.get(name)
            if v is None:
                v = self.vars.get(name, "")
            return self.expand(v, scope) if "$" in v else v
        return re.sub(r"\$(?:\{(\w+)\}|(\w+)|\$)", sub, s)

    def command(self, e):
        scope = dict(e["vars"])
        scope["in"] = " ".join(e["in"])
        scope["out"] = e["out"]
        rule = self.rules[e["rule"]]
        cmd = self.expand(rule["command"], scope)
        return cmd, (self.expand(rule["depfile"], scope) if "depfile" in rule else None)

    @staticmethod
    def depfile_inputs(path):
        try:
            with open(path) as f:
                text = f.read().replace("\\\n", " ")
        except OSError:
            return None
        _, _, deps = text.partition(":")
        return [d.replace("\\ ", " ") for d in re.findall(r"(?:\\ |[^\s])+", deps)]

    def dirty(self, e, cmd, depfile):
        out = e["out"]
        try:
            t = os.stat(out).st_mtime_ns
        except OSError:
            return True
        if read_key(out + ".cmd") != hashlib.sha256(cmd.encode()).hexdigest():
            return True
        ins = e["in"] + e["implicit"]
        if depfile:
            more = self.depfile_inputs(depfile)
            if more is None:
                return True
            ins = ins + more
        for p in ins:
            try:
                if os.stat(p).st_mtime_ns > t:
                    return True
            except OSError:
                return True
        return False

    @staticmethod
    def size(e):
        """The bytes of what a command reads."""
        return sum(os.path.getsize(p) for p in e["in"])

    def run(self, jobs, progress=None, log=None, retry=None, crew=None):
        """Build every edge (the compiles in parallel, then what depends on them). Returns how many ran. retry: for a
        command that failed, retry(cmd, output) is another to try once instead, or None (on the Mac, none). crew: the
        Crew whose places the commands take, the largest file's first; None: JOBS at a time, as they come."""
        produced = {e["out"] for e in self.edges}
        first = [e for e in self.edges if not any(i in produced for i in e["in"])]
        later = [e for e in self.edges if e not in first]
        ran = 0
        for group in (first, later):
            todo = []
            for e in group:
                cmd, dep = self.command(e)
                if group is later and ran:
                    todo.append((e, cmd))  # an input was rebuilt
                elif self.dirty(e, cmd, dep):
                    todo.append((e, cmd))
            if not todo:
                continue
            done = [0]
            lock = threading.Lock()
            failed = []
            if crew:
                todo.sort(key=lambda item: -self.size(item[0]))

            def one(item):
                if crew is None:
                    return command(item)
                size = self.size(item[0])
                archive = group is later   # (takes nothing worth counting)
                with crew.place(0 if archive else crew.memory_of(size), crew.SOON if archive else size):
                    t0 = time.time()
                    command(item, lambda: "%.1f s, %.1f MB: " % (time.time() - t0, size / 1e6))

            def command(item, took=lambda: ""):
                e, cmd = item
                if failed:
                    return
                os.makedirs(os.path.dirname(e["out"]) or ".", exist_ok=True)
                r = subprocess.run(["/bin/sh", "-c", cmd], cwd=self.dir, capture_output=True, text=True,
                                   errors="replace")
                first = r.stdout + r.stderr + ("\nKilled" if r.returncode in (-9, 128 + 9) else "")
                again = retry(cmd, first) if r.returncode and retry else None
                if again:
                    r = subprocess.run(["/bin/sh", "-c", again], cwd=self.dir, capture_output=True, text=True,
                                       errors="replace")
                    r.stdout = "%s\n(failed; tried again as: %s)\n%s" % (first, again, r.stdout)
                with lock:
                    done[0] += 1
                    if log:
                        log.write("[%d/%d] %s%s\n%s%s" % (done[0], len(todo), took(), cmd, r.stdout, r.stderr))
                        log.flush()
                    if r.returncode:
                        failed.append((e["out"], cmd, (r.stdout + r.stderr)[-4000:]))
                        return
                    write_key(e["out"] + ".cmd", hashlib.sha256(cmd.encode()).hexdigest())
                    if progress:
                        progress(done[0], len(todo))

            with ThreadPoolExecutor(max(1, jobs)) as pool:
                list(pool.map(one, todo))
            if failed:
                out, cmd, text = failed[0]
                raise BuildError("compiling %s failed:\n%s\n%s" % (out, cmd, text))
            ran += len(todo)
        return ran


# --- a whole build's commands, side by side ---------------------------------------------------------------

class Stopped(Exception):
    """The build has failed elsewhere: nothing new is to start."""


class Crew:
    """The places at which a build's commands run: JOBS of them, taken only while what all are expected to need fits in
    MEMORY (bytes) and FREE(), what the PC has free at that moment, has room for the next; one always runs. The largest
    command waiting is the next, so that no long one is left for the end, and a translation goes before any compile.
    A_JOB: (bytes, bytes for each byte of C) a compile takes at its peak. MORE(): what MEMORY would be if the build
    started now; it grows to that when a program that was open at the start (Steam, after its downloads) has ended."""

    FIRST, SOON = 1 << 62, 1 << 61   # the ranks of the translations; a compile's is the size of its file
    LOOK_AGAIN = 1.0                 # seconds, when FREE() is what there is to wait for

    def __init__(self, jobs, memory, a_job, free=None, more=None):
        self.jobs, self.memory, self.a_job = max(1, jobs), memory, a_job
        self.free, self.more = free or (lambda: memory), more or (lambda: memory)
        self.turn = threading.Condition()
        self.waiting, self.number, self.used, self.running, self.held, self.stopped = [], 0, 0, 0, 0, False

    def memory_of(self, size):
        return int(self.a_job[0] + self.a_job[1] * size)

    def fits(self, need):
        """NEED bytes fit beside what runs, by what the build may take and by what is free."""
        if self.used + need > self.memory:
            self.memory = max(self.memory, self.more())
        return self.used + need <= self.memory and self.free() >= need

    @contextlib.contextmanager
    def place(self, need, rank):
        """A place for one command that needs NEED bytes, by its RANK: the highest goes first."""
        with self.turn:
            self.number += 1
            me = (-rank, self.number)
            heapq.heappush(self.waiting, me)
            while not self.stopped and not (
                    self.waiting[0] == me and self.running < self.jobs and not self.held and
                    (not self.running or self.fits(need))):
                self.turn.wait(self.LOOK_AGAIN)
            self.waiting.remove(me)
            heapq.heapify(self.waiting)
            self.turn.notify_all()
            if self.stopped:
                raise Stopped()
            self.running += 1
            self.used += need
        try:
            yield
        finally:
            with self.turn:
                self.running -= 1
                self.used -= need
                self.turn.notify_all()

    @contextlib.contextmanager
    def alone(self, need):
        """For a command that has a place and goes on to every processor, NEED bytes more: nothing starts beside it, and
        it waits for what runs until it fits."""
        with self.turn:
            self.held += 1
            while not self.stopped and self.running > 1 and self.used + need > self.memory:
                self.turn.wait()
            self.used += need
        try:
            yield
        finally:
            with self.turn:
                self.held -= 1
                self.used -= need
                self.turn.notify_all()

    def stop(self):
        with self.turn:
            self.stopped = True
            self.turn.notify_all()


# --- the build -------------------------------------------------------------------------------------------

# name, the file in --dlls (None: from the game folder), the base to rebase it to (None: as it is)
MODULES = [
    ("msvcr100", "msvcr100.dll", None),
    ("msvcp100", "msvcp100.dll", None),
    ("d3dx9_42", "d3dx9_42.dll", None),
    ("d3dcompiler_42", "D3DCompiler_42.dll", 0x11000000),  # lp_install.py redist writes it rebased already
    ("bink2w32", None, 0x12000000),
]

# The DLLs that this build does without, each with the switch that has it translated and linked in all the same, to
# compare the two: native code of the program stands in for all five (win-x86/shims). On Linux alone so far: the Mac's
# build has every DLL until the native ones have been run there (docs/windows/details/PLAN.md).
CRT = ("msvcr100", "msvcp100")
NATIVE = {"msvcr100": "LP_MSCRT", "msvcp100": "LP_MSCRT", "d3dx9_42": "LP_BUILD_D3DX", "d3dcompiler_42": "LP_BUILD_D3DX",
          "bink2w32": "LP_BUILD_BINK"}


def translated(name):
    """Whether this build translates the DLL, not leaving it to what stands in for it."""
    return sys.platform != "linux" or name not in NATIVE or os.environ.get(NATIVE[name]) == "1"


def modules():
    return [m for m in MODULES if translated(m[0])]


def left_out():
    return [m[0] for m in MODULES if not translated(m[0])]


def find_case(folder, name):
    try:
        for f in os.listdir(folder):
            if f.lower() == name.lower():
                return os.path.join(folder, f)
    except OSError:
        pass
    return None


def leaves_out(env=None):
    """Whether the translation leaves out what nothing in the game reaches: the old online services' code
    (tools/targets/win-x86/drops.map, `online_code`) and the pieces of code nothing refers to (gen_image_pe.py --no-gaps),
    a quarter of the C together (docs/windows/DESIGN.md, "What the build leaves out"). RS_BUILD_ONLINE=1 builds all of it
    in all the same, for developers, and 0 leaves it out. Unset, Linux leaves it out; the Mac's build has all of it until
    it has been built and played without there (docs/windows/details/PLAN.md)."""
    said = (os.environ if env is None else env).get("RS_BUILD_ONLINE")
    return said == "0" if said in ("0", "1") else sys.platform != "darwin"


# what translate() passes gen_image_pe.py besides the paths (part of each translation's key). -mno-outline is for
# clang on arm64, the Mac's (win-x86/build/translate.sh); gcc doesn't take it, so Linux leaves it out.
TRANSLATE_OPTS = ["--cflags=-w", "--opt=-O2 -mno-outline" if sys.platform == "darwin" else "--opt=-O2"]


_py_ids = {}


def python_id(py):
    """The translator's Python and capstone versions (capstone decodes the code: part of the key). A
    Python without capstone fails in the translation itself, with its log."""
    if py not in _py_ids:
        code = ("import sys\ntry:\n import capstone; v = capstone.__version__\nexcept Exception:\n v = 'none'\n"
                "print(sys.version.split()[0], v)")
        r = subprocess.run([py, "-I", "-c", code], capture_output=True, text=True)
        _py_ids[py] = r.stdout.strip() if r.returncode == 0 else ""
    return _py_ids[py]


JOB_MEMORY = 600 << 20   # a translation worker peaks at 0.37 GB, a compile at 0.8 GB and about 0.35 on average


def available_memory(meminfo="/proc/meminfo"):
    """Linux: the memory free for a new program (the kernel's MemAvailable, the page cache it can give back with it),
    else all of it."""
    try:
        with open(meminfo) as f:
            for line in f:
                if line.startswith("MemAvailable:"):
                    return int(line.split()[1]) << 10
    except (OSError, ValueError, IndexError):
        pass
    try:
        return os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES")
    except (ValueError, OSError):
        return 8 << 30


def default_jobs(cores=None, memory=None, compiler=None):
    """One job per core, as many as fit in half the memory: an 8 GB Mac gets 6, with the system and whatever else
    is open. Measured on the game: docs/windows/details/PERFORMANCE.md. gcc, the cc of most Linux systems, takes
    about twice clang's memory on the same C (measured on x86-64 Linux, on a 10 MB part of a translated DLL: 1.3 GB
    against 0.65), so with it a job counts double. COMPILER is what the compiler says to --version; on the Mac it is
    clang. On Linux the memory counted is what is free (available_memory), not all of it: the build runs from the
    setup, with the desktop and whatever else is open."""
    if memory is None:
        if sys.platform == "darwin":
            r = subprocess.run(["sysctl", "-n", "hw.memsize"], capture_output=True, text=True)
            memory = int(r.stdout) if r.stdout.strip().isdigit() else 8 << 30
        else:
            memory = available_memory()
    if compiler is None and sys.platform != "darwin":
        try:
            compiler = compiler_version()
        except OSError:
            compiler = ""
    job = JOB_MEMORY if compiler is None or "clang" in compiler else 2 * JOB_MEMORY
    return max(1, min(cores or os.cpu_count() or 4, memory // 2 // job))


class Unit:
    """One image to translate: the game (module None) or a DLL. lean: without what nothing reaches (leaves_out), drop
    the game's lists of it. cold_opt: the compiler's flags for the functions HOT hasn't, None: every one at -O2."""

    def __init__(self, name, src, module, gen, obj, wrappers=None, skip=None, lean=False, drop=(), cold_opt=None):
        self.name, self.src, self.module, self.gen, self.obj = name, src, module, gen, obj
        self.wrappers, self.skip, self.lean, self.drop, self.cold_opt = wrappers, skip, lean, drop, cold_opt
        self.lib = os.path.join(obj, "libgame_rc.a")
        self.record = self.lib + ".made"  # what the library was made from (Builder.made)

    def translate_key(self, py_id=""):
        k = {"src": sha256_file(self.src), "module": self.module, "translator": translator_hash(), "py": py_id,
             "opts": TRANSLATE_OPTS,
             "wrappers": sha256_file(self.wrappers) if self.wrappers else None,
             "skip": sha256_file(self.skip) if self.skip else None, "obj": self.obj,
             "hooks": hook_tables_hash() if self.module is None else None}
        if self.lean:
            k["lean"] = [sha256_file(f) for f in (*self.drop, FALSE_RELOCS)] if self.drop else True
        if self.cold_opt:
            k["cold"] = [sha256_file(HOT), self.cold_opt]
        if sys.platform != "darwin":
            k["cc"] = host_cc()  # build.ninja names it: another $CC is another translation (on the Mac, always clang)
        k.update({v: os.environ[v] for v in ("RC_FORMS", "RC_LIKELY") if os.environ.get(v)})  # (docs/recompiler/README.md)
        return hashlib.sha256(json.dumps(k, sort_keys=True).encode()).hexdigest()

    def lib_key(self, tkey, headers=None):
        return hashlib.sha256((tkey + compiler_hash(headers)).encode()).hexdigest()


class Builder:
    """lp_install.py build: see the module's doc. progress: lp_install.Progress."""

    # shares of the whole build, for the progress bar (measured: the game's translation and its compile
    # are almost all of it)
    WEIGHTS = {"translate:game": 0.50, "compile:game": 0.36, "modules": 0.08, "app": 0.06}
    DISCOVERY, DISCOVERY_SECS = 0.8, 640.0  # the game's translation: share and time of finding its functions
    # What a translator takes while it finds the functions, the game's and a DLL's, and each of its workers after that
    TRANSLATOR_MEMORY, WORKER_MEMORY = (800 << 20, 250 << 20), 300 << 20
    ALIVE_SECS = 60.0
    compile_retry = None  # Ninja.run's retry (Linux's build has one: lp_build_linux.py)
    cold_opt = None  # Unit's (Linux's: lp_build_linux.py)
    crew = None  # the Crew that builds the images side by side (Linux's: lp_build_linux.py), or None: one after another

    def __init__(self, work, image, dlls, game, py, jobs=None, progress=None, say=None, run=subprocess.run,
                 translator=None):
        self.work, self.image, self.dlls, self.game = work, image, dlls, game
        self.py = py
        self.jobs = jobs or default_jobs()
        self.progress = progress or (lambda f, label: None)
        self.say = say or (lambda msg: None)
        self.runner = run
        self.translator = translator or os.path.join(RECOMP, "build", "gen_image_pe.py")
        self.logs = os.path.join(work, "logs")
        self.base = 0.0
        self.done = {}      # with a crew: part -> how much of it is done
        self.translators = []   # those started
        self.lock = threading.Lock()

    def frac(self, part, f):
        f = min(max(f, 0.0), 1.0)
        if not self.crew:
            return self.progress(self.base + self.WEIGHTS[part] * f, "%s… %d%%" % (self.label, int(f * 100)))
        with self.lock:   # the parts go on beside each other; the label is the game's, which takes longest
            self.done[part] = f
            label = self.label if part == "modules" else "%s… %d%%" % (self.label, int(f * 100))
            self.progress(sum(self.WEIGHTS[p] * v for p, v in self.done.items()), label)

    def step(self, u, label):
        """What the progress says from here on; of images built side by side, what the game's build does."""
        if not self.crew or u.module is None:
            self.label = label

    def units(self):
        mods, lean = os.path.join(self.work, "modules"), leaves_out()
        out = []
        for name, file, base in modules():
            src = os.path.join(mods, "in", name + ".dll")
            out.append(Unit(name, src, name, os.path.join(mods, name, "gen"), os.path.join(mods, name, "obj"), lean=lean,
                            cold_opt=self.cold_opt))
        wrappers = os.path.splitext(self.image)[0] + ".wrappers.tsv"
        skip, drop = self.skip_lists()
        out.append(Unit("game", self.image, None, os.path.join(self.work, "game", "gen"),
                        os.path.join(self.work, "game", "obj"),
                        wrappers if os.path.isfile(wrappers) else None, skip, lean, drop if lean else (),
                        self.cold_opt))
        return out

    def skip_lists(self):
        """The functions the built-in fixes replace (win-x86/shims/win32_overrides.c), which the translation leaves
        out or keeps as W_<addr>: tools/targets/names/overrides/win32.list with this game's addresses, written to
        WORK/game/target/skip/win32.skip, as win-x86/build/translate.sh does; and beside it the lists a lean translation
        leaves out: online_code.skip, and on Linux crypto_code.skip. (Crypto++'s calls are native there, and the program
        links without the originals, W32_OWN in win32_native.h. On the Mac they still run.)"""
        sys.path.insert(0, os.path.join(ROOT, "tools", "targets"))
        import targets
        tgt = os.path.join(self.work, "game", "target")
        targets.gen(TARGET, tgt)
        drop = ["online_code"] + (["crypto_code"] if sys.platform == "linux" else [])
        return os.path.join(tgt, "skip", "win32.skip"), [os.path.join(tgt, "skip", n + ".skip") for n in drop]

    def check_inputs(self):
        if not os.path.isfile(self.image):
            raise BuildError("no game image at %s (the code image step makes it)" % self.image)
        for name, file, base in modules():
            if file and not find_case(self.dlls, file):
                raise BuildError("no %s in %s (lp_install.py redist)" % (file, self.dlls))
            if not file and not find_case(self.game, "bink2w32.dll"):
                raise BuildError("no bink2w32.dll in the game folder %s" % self.game)

    def stage_dlls(self):
        """WORK/modules/in/<name>.dll: the DLL images the translation reads and the game maps at run time."""
        sys.path.insert(0, os.path.join(ROOT, "win-x86", "d3dx"))
        from rebase_pe import rebase
        d = os.path.join(self.work, "modules", "in")
        os.makedirs(d, exist_ok=True)
        for name, file, base in modules():
            src = find_case(self.dlls, file) if file else find_case(self.game, "bink2w32.dll")
            with open(src, "rb") as f:
                data = f.read()
            if base and struct.unpack_from("<I", data, struct.unpack_from("<I", data, 0x3c)[0] + 24 + 28)[0] != base:
                data = bytes(rebase(data, base)[0])
            dst = os.path.join(d, name + ".dll")
            try:
                with open(dst, "rb") as f:
                    if f.read() == data:
                        continue
            except OSError:
                pass
            with open(dst + ".tmp", "wb") as f:
                f.write(data)
            os.replace(dst + ".tmp", dst)

    def translate(self, u, part):
        """gen_image_pe.py into u.gen, with its "  N/M functions" lines as progress."""
        if not self.crew:
            return self.translate_image(u, part, self.jobs)
        # the game's before any other: it takes the longest, on one processor for most of it
        game = u.module is None
        with self.crew.place(self.TRANSLATOR_MEMORY[not game], Crew.FIRST if game else Crew.SOON):
            self.translate_image(u, part, max(1, min(self.jobs if game else min(self.jobs, 2),
                                                     self.crew.memory // self.WORKER_MEMORY - 2)))

    def translate_image(self, u, part, jobs):
        os.makedirs(self.logs, exist_ok=True)
        cmd = [self.py, "-I", self.translator, u.src, u.gen,
               "--jobs", str(jobs), "--obj-dir", u.obj] + TRANSLATE_OPTS
        if u.module:
            cmd += ["--module", u.module]
        if u.wrappers:
            cmd += ["--wrappers", u.wrappers]
        if u.skip:
            cmd += ["--skip", u.skip]
        for f in u.drop:
            cmd += ["--skip", f]
        if u.lean:
            cmd += ["--no-gaps"]
        if u.cold_opt:
            cmd += ["--hot", HOT, "--cold-opt=" + u.cold_opt]
        if not u.module:
            cmd += ["--target", TARGET]
        logp = os.path.join(self.logs, "translate-%s.log" % u.name)
        with open(logp, "w") as log:
            log.write(" ".join(shlex.quote(c) for c in cmd) + "\n")
            log.flush()
            # Finding the functions (one process, no progress lines) is most of a translation: about 11 of
            # the game's 13-14 minutes on an M2. Until the first "0/N functions" the bar moves with the time.
            counting = threading.Event()
            stop = threading.Event()
            t0 = time.time()

            def tick():
                while not stop.wait(2.0) and not counting.is_set():
                    self.frac(part, self.DISCOVERY * min((time.time() - t0) / self.DISCOVERY_SECS, 0.98))

            ticker = threading.Thread(target=tick, daemon=True) if part else None
            if ticker:
                ticker.start()
            alone = contextlib.ExitStack()
            if self.crew and not u.module:
                cmd += ["--ask"]
            try:
                with alone, subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                             stdin=subprocess.PIPE if "--ask" in cmd else None, errors="replace") as p:
                    self.translators.append(p)
                    for line in p.stdout:
                        log.write(line)
                        log.flush()
                        m = re.match(r"^\s+(\d+)/(\d+) functions", line)
                        if m and p.stdin and not p.stdin.closed:   # now it goes on to every processor
                            alone.enter_context(self.crew.alone(jobs * self.WORKER_MEMORY))
                            p.stdin.close()
                        if m and part:
                            counting.set()
                            self.frac(part, self.DISCOVERY + (1 - self.DISCOVERY) * int(m.group(1)) /
                                      max(int(m.group(2)), 1))
            finally:
                stop.set()
                if ticker:
                    ticker.join()
        if self.crew and self.crew.stopped:
            raise Stopped()
        if p.returncode:
            raise BuildError("translating %s failed (exit %d); the log is %s:\n%s"
                             % (u.name, p.returncode, logp, tail(logp)))

    def compile(self, u, part):
        os.makedirs(self.logs, exist_ok=True)
        with open(os.path.join(self.logs, "compile-%s.log" % u.name), "w") as log:
            Ninja(os.path.join(u.gen, "build.ninja")).run(
                self.jobs, (lambda n, total: self.frac(part, n / total)) if part else None, log, self.compile_retry,
                self.crew)

    # What each kept library was made from (u.record), so that after a change only the files it reaches are compiled
    # again: the translation's key, the headers, the compiler, and each file's text and command by their SHA-256.

    def made(self, u, tkey):
        """The record of the library that is there, or None: no record, another compiler, or not that library. A record
        with the headers alone (lp_build_linux.py: kit_headers) is of a library made before there were records: its
        key says whether this translation made it, with those headers and this compiler."""
        try:
            with open(u.record) as f:
                rec = json.load(f)
            if "lib" not in rec:
                if read_key(u.lib + ".key") != u.lib_key(tkey, rec["headers"]):
                    return None
                rec = {"translation": tkey, "headers": rec["headers"], "parts": None}
                self.note(u, rec)  # (the key goes before anything is made again)
                return rec
            if rec["compiler"] == compiler_version() and rec["lib"] == sha256_file(u.lib):
                return rec
        except (OSError, ValueError, KeyError):
            pass
        return None

    @staticmethod
    def note(u, rec):
        with open(u.record + ".tmp", "w") as f:
            json.dump(dict(rec, compiler=compiler_version(), lib=sha256_file(u.lib)), f)
        os.replace(u.record + ".tmp", u.record)

    @staticmethod
    def parts(u):
        """{object: [SHA-256 of its C file, of its command]} of a translation."""
        n = Ninja(os.path.join(u.gen, "build.ninja"))
        return {os.path.basename(e["out"]): [sha256_file(e["in"][0]),
                                             hashlib.sha256(n.command(e)[0].encode()).hexdigest()]
                for e in n.edges if e["rule"] == "cc"}

    def reuse(self, u, made, changed):
        """The objects compiling would make the same again, taken out of the library that is there: each whose C file is
        the text it was made from, names nothing that CHANGED in the headers and includes nothing else of the
        translation's (decls.h). Returns how many, and of how many."""
        n = Ninja(os.path.join(u.gen, "build.ninja"))
        edges = [e for e in n.edges if e["rule"] == "cc"]
        was = made["parts"]
        if was is None:     # (the same translation: the same files)
            was = self.parts(u) if made["translation"] == read_key(os.path.join(u.gen, ".lp-key")) else {}
        same, out = 0, []
        for e in edges:
            with open(e["in"][0], "rb") as f:
                text = f.read()
            cmd, dep = n.command(e)
            now = [hashlib.sha256(x).hexdigest() for x in (text, cmd.encode())]
            if was.get(os.path.basename(e["out"])) == now and not names_in(text) & changed and \
                    {m.decode() for m in re.findall(rb'^#include "([^"]*)"', text, re.M)} <= set(INCLUDES):
                same += 1
                if n.dirty(e, cmd, dep):    # (else a build that was stopped has it)
                    out.append((e, now[1], dep))
        ar = shlex.split(os.environ.get("AR") or "ar") if sys.platform != "darwin" else ["ar"]
        names = [os.path.basename(e["out"]) for e, _, _ in out]
        if names and subprocess.run(ar + ["x", u.lib] + names, cwd=u.obj, capture_output=True).returncode:
            return 0, len(edges)
        headers = sorted(files_in(RUNTIME, (".h",)))
        for e, cmd, dep in out:     # as Ninja leaves an object it compiled
            t = max([time.time_ns()] + [os.stat(p).st_mtime_ns for p in e["in"] + e["implicit"] + headers])
            os.utime(e["out"], ns=(t, t))
            with open(dep, "w") as f:
                f.write("%s: %s\n" % (e["out"], " ".join(e["in"] + headers)))
            write_key(e["out"] + ".cmd", cmd)
        return same, len(edges)

    @contextlib.contextmanager
    def alive(self, what):
        """A line a minute while a step without progress of its own runs: d3dcompiler_42 takes three minutes, and the
        installer app takes two minutes of silence for a system window it can't see."""
        done = threading.Event()

        def tick():
            while not done.wait(self.ALIVE_SECS):
                self.say("  %s: still working" % what)

        ticker = threading.Thread(target=tick, daemon=True)
        ticker.start()
        try:
            yield
        finally:
            done.set()
            ticker.join()

    def unit(self, u, part_t=None, part_c=None, what=None):
        """Translate and compile one image unless its library is up to date. True if anything ran."""
        what = what or u.name
        tkey = u.translate_key(python_id(self.py))
        lkey = u.lib_key(tkey)
        if read_key(u.lib + ".key") == lkey and os.path.isfile(u.lib):
            self.say("  %s: up to date" % what)
            return False
        made = self.made(u, tkey)
        changed = headers_changed(made["headers"], runtime_headers()) if made else None
        if changed is not None and not changed and made["translation"] == tkey:
            self.note(u, dict(made, headers=runtime_headers()))
            write_key(u.lib + ".key", lkey)
            self.say("  %s: up to date (nothing its compiler sees of the runtime's headers changed)" % what)
            return False
        t0 = time.time()
        # A key is removed before what it vouches for is redone, so a run stopped halfway never leaves an
        # old key next to half-new files (a later run with the old inputs would take them as done).
        remove(u.lib + ".key")
        if read_key(os.path.join(u.gen, ".lp-key")) != tkey or not os.path.isfile(os.path.join(u.gen, "build.ninja")):
            remove(os.path.join(u.gen, ".lp-key"))
            self.say("  %s: translating%s" % (what, " (the long part)" if u.module is None else ""))
            self.step(u, "Translating %s to C" % what)
            self.translate(u, part_t)
            write_key(os.path.join(u.gen, ".lp-key"), tkey)
        else:
            self.say("  %s: translated already" % what)
        if part_t:
            self.base += self.WEIGHTS[part_t]
        kept, files = self.reuse(u, made, changed) if changed is not None else (0, 0)
        self.say("  %s: compiling%s" % (what, " %d of its %d files (the rest is as it was)" % (files - kept, files)
                                        if kept else ""))
        self.step(u, "Compiling %s" % what)
        self.compile(u, part_c)
        self.note(u, {"translation": tkey, "headers": runtime_headers(), "parts": self.parts(u)})
        write_key(u.lib + ".key", lkey)
        self.say("  %s: done (%d min)" % (what, round((time.time() - t0) / 60)))
        return True

    def run(self):
        # The generated build.ninja and the shell build scripts take these paths as single words.
        for what, path in (("the build folder", self.work), ("the source folder", ROOT)):
            if any(ch.isspace() for ch in path):
                raise BuildError("%s has a space in its path (%s); choose one without spaces (RS_BUILD_DIR, or the "
                                 "installer's build folder)" % (what, path))
        self.check_inputs()
        os.makedirs(self.work, exist_ok=True)
        self.stage_dlls()
        units = self.units()
        self.say("  the game's old online code, which nothing reaches: %s" % (
            "left out (RS_BUILD_ONLINE=1 builds it in)" if units[-1].lean else "built in"))
        if len(units) == 1:   # (no DLL to build, as on Linux: the game's parts have the DLLs' share of the progress)
            rest = 1 - self.WEIGHTS["modules"]
            self.WEIGHTS = {p: 0.0 if p == "modules" else w / rest for p, w in self.WEIGHTS.items()}
        t0 = time.time()
        self.base = 0.0
        if self.crew:
            self.side_by_side(units)
        else:
            self.one_by_one(units)
        self.crew, self.base = None, 1.0 - self.WEIGHTS["app"]
        self.label = "Building the app"
        self.frac("app", 0.0)
        self.say("  libRSOpenGL, the Win32 seam, the runtime, the link")
        self.app()
        self.label = "Preparing the shader corpus"
        self.frac("app", 0.8)
        self.corpus()
        self.progress(1.0, "Built")
        return time.time() - t0

    def one_by_one(self, units):
        # the DLLs first: a minute or two, and a broken setup shows before the long part
        mods = [u for u in units if u.module]
        for k, u in enumerate(mods):
            with self.alive(u.name):
                self.unit(u)
            self.label = "Translating the Microsoft libraries"
            self.frac("modules", (k + 1) / len(mods))
        self.base = self.WEIGHTS["modules"]
        self.unit(units[-1], "translate:game", "compile:game", "the game")

    def side_by_side(self, units):
        """All images at once, at the crew's places: the DLLs are translated and compiled while the translator finds
        the game's functions on one processor. The first failure stops the rest."""
        self.label = "Translating the game to C"
        mods, failed, finished = [u for u in units if u.module], [], []

        def one(u):
            try:
                if u.module is None:
                    self.unit(u, "translate:game", "compile:game", "the game")
                else:
                    self.unit(u)
                    with self.lock:
                        finished.append(u)
                    self.frac("modules", len(finished) / len(mods))
            except Stopped:
                pass
            except BaseException as e:
                failed.append(e)
                self.stop()
        threads = [threading.Thread(target=one, args=(u,)) for u in units]
        for t in threads:
            t.start()
        try:
            for t in threads:
                t.join()
        except BaseException:   # (Ctrl-C)
            self.stop()
            raise
        if failed:
            raise failed[0]

    def stop(self):
        """No new command, and the translators ended; a compile at work ends by itself."""
        self.crew.stop()
        for p in self.translators:
            if p.poll() is None:
                p.terminate()

    def app(self):
        env = dict(os.environ, LP_BUILD=self.work, LP_OUT=os.path.join(self.work, "out"), LP_IMAGE=self.image,
                   LP_GL_DIR=os.path.join(self.work, "gl"), OUT_DIR=os.path.join(self.work, "gl"),
                   LP_JOBS=str(self.jobs), LP_TRANSLATE="0", LP_MODULES_BUILD="0")
        os.makedirs(self.logs, exist_ok=True)
        for script, logname in (("build_gl.sh", "gl"), ("build.sh", "link")):
            logp = os.path.join(self.logs, logname + ".log")
            with open(logp, "w") as log:
                r = self.runner(["/bin/sh", os.path.join(WINBUILD, script)], env=env, stdout=log,
                                stderr=subprocess.STDOUT)
            if r.returncode:
                raise BuildError("%s failed (exit %d); the log is %s:\n%s" % (script, r.returncode, logp, tail(logp)))
            self.frac("app", 0.5)

    def corpus(self):
        """WORK/out/rsmsl-corpus.bin; a build without one is a working build, so this never fails it. Under a minute.
        As on the Mac, RS_MSL_CORPUS_FILE bundles that file instead and RS_SHADER_CORPUS=0 makes none."""
        out = os.path.join(self.work, "shaders")
        made = os.environ.get("RS_MSL_CORPUS_FILE") or os.path.join(out, "msl", "rsmsl-corpus.bin")
        dest = os.path.join(self.work, "out", "rsmsl-corpus.bin")
        remove(dest)
        if os.environ.get("RS_SHADER_CORPUS") == "0":
            return False
        if os.environ.get("RS_MSL_CORPUS_FILE"):
            return self.corpus_copy(made, dest, made)
        env = dict(os.environ, RC_IMAGE=self.image, RS_GAME_DIR=self.game,
                   MSL_VERIFY=os.path.join(self.work, "gl", "msl_verify"),
                   LP_SHADERS=os.path.join(self.work, "obj", "lp_shaders"))
        logp = os.path.join(self.logs, "shaders.log")
        with open(logp, "w") as log:
            r = self.runner(["/bin/sh", os.path.join(ROOT, "tools", "metal", "make-corpus.sh"), "--learn-play", out],
                            env=env, stdout=log, stderr=subprocess.STDOUT)
        return self.corpus_copy(made, dest, logp) if not r.returncode else self.no_corpus(logp)

    def corpus_copy(self, made, dest, where):
        try:
            shutil.copy2(made, dest)
        except OSError:
            return self.no_corpus(where)
        return True

    def no_corpus(self, where):
        self.say("  no shader corpus (not fatal: the game compiles its shaders while it plays); see %s" % where)
        return False


def tail(path, n=30):
    try:
        with open(path, errors="replace") as f:
            return "".join(f.readlines()[-n:])
    except OSError:
        return ""


# --- clean -----------------------------------------------------------------------------------------------

def clean(work, everything=False):
    """Delete WORK's intermediates. Kept unless everything: each libgame_rc.a with its key (a rerun with the
    same inputs and translator skips the translation and the compile), modules/in (small). Returns bytes freed."""
    if not os.path.isdir(work):
        return 0
    real, home = os.path.realpath(work), os.path.realpath(default_home())
    if real in ("/", os.path.realpath(os.path.expanduser("~"))) or home == real or home.startswith(real + os.sep) \
            or not any(os.path.exists(os.path.join(work, d)) for d in ("game", "modules", "out", "gl", "obj", "logs")):
        raise BuildError("%s does not look like a build folder; nothing deleted" % work)
    before = du(work)
    if everything:
        shutil.rmtree(work)
        return before
    for d, subdirs, files in os.walk(work, topdown=True):
        if os.path.basename(d) == "gen":
            shutil.rmtree(d)
            subdirs[:] = []
            continue
        for f in files:
            if f.startswith("libgame_rc.a") or os.path.basename(d) == "in":
                continue
            os.remove(os.path.join(d, f))
    for sub in ("out", "obj", "gl", "logs"):
        shutil.rmtree(os.path.join(work, sub), ignore_errors=True)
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


# --- the app ---------------------------------------------------------------------------------------------

def default_home():
    return os.environ.get("LP_HOME") or os.path.expanduser("~/Library/Application Support/RS Re-ARMed/learn-play")


def default_app():
    return os.environ.get("LP_NATIVE_APP") or os.path.expanduser("~/Applications/%s.app" % APP_NAME)


def pe_icon(data):
    """The first icon group of a PE's resources as an .ico file, or None."""
    try:
        pe = struct.unpack_from("<I", data, 0x3c)[0]
        nsect, optsz = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
        opt = pe + 24
        dd = opt + (96 if struct.unpack_from("<H", data, opt)[0] == 0x10b else 112)
        rva = struct.unpack_from("<I", data, dd + 16)[0]
        sects = [struct.unpack_from("<IIII", data, opt + optsz + 40 * k + 8) for k in range(nsect)]

        def off(r):
            for vs, va, rs, ro in sects:
                if va <= r < va + max(vs, rs) and r - va < rs:
                    return ro + r - va
            raise ValueError("rva 0x%x" % r)

        root = off(rva)

        def entries(o):
            nn, ni = struct.unpack_from("<HH", data, o + 12)
            return [struct.unpack_from("<II", data, o + 16 + 8 * k) for k in range(nn + ni)]

        def leaf(t):
            while t & 0x80000000:
                t = entries(root + (t & 0x7fffffff))[0][1]
            drva, dsz = struct.unpack_from("<II", data, root + t)
            return data[off(drva):off(drva) + dsz]

        def resources(rtype):
            for name, t in entries(root):
                if name == rtype and t & 0x80000000:
                    return {n: leaf(tt) for n, tt in entries(root + (t & 0x7fffffff))}
            return {}

        groups = resources(14)  # RT_GROUP_ICON
        if not groups:
            return None
        icons = resources(3)  # RT_ICON
        g = groups[sorted(groups)[0]]
        ents = []
        for k in range(struct.unpack_from("<H", g, 4)[0]):
            w, h, cc, res, planes, bc, _, ident = struct.unpack_from("<BBBBHHIH", g, 6 + 14 * k)
            if ident in icons:
                ents.append(((w, h, cc, res, planes, bc), icons[ident]))
        if not ents:
            return None
        o = 6 + 16 * len(ents)
        head, body = struct.pack("<HHH", 0, 1, len(ents)), b""
        for e, b in ents:
            head += struct.pack("<BBBBHHII", *e, len(b), o + len(body))
            body += b
        return head + body
    except (struct.error, ValueError, IndexError):
        return None


def make_icns(exe, dest, run=subprocess.run):
    """dest (.icns) from the game exe's icon, with sips. False if there is none or sips cannot read it."""
    try:
        with open(exe, "rb") as f:
            ico = pe_icon(f.read())
    except OSError:
        return False
    if not ico:
        return False
    tmp = dest + ".ico"
    with open(tmp, "wb") as f:
        f.write(ico)
    try:
        r = run(["/usr/bin/sips", "-s", "format", "icns", tmp, "--out", dest], capture_output=True)
        return r.returncode == 0 and os.path.isfile(dest)
    finally:
        os.remove(tmp)


def display_name(home=None):
    """The branding (RS_REARMED=0 keeps the game's own): the Dock and menu name, with the title logo and as
    the Mac install names it. The environment wins, else the installed settings.env, else the Re-ARMed one."""
    env = os.environ.get("RS_REARMED")
    if env is not None and env != "":
        return ORIGINAL_NAME if env == "0" else APP_NAME
    if home:
        try:
            with open(os.path.join(home, "settings.env")) as f:
                for raw in f:
                    line = "".join(raw.split())
                    if not line or line.startswith("#"):
                        continue
                    if line == "RS_REARMED=0":
                        return ORIGINAL_NAME
                    if line == "RS_REARMED=1":
                        return APP_NAME
        except OSError:
            pass
    return APP_NAME


def info_plist(version, icon, file_name=APP_NAME, bundle_name=APP_SHORT_NAME):
    p = {
        "CFBundleDevelopmentRegion": "en",
        "CFBundleExecutable": EXE,
        "CFBundleIdentifier": BUNDLE_ID,
        # The menu's name: AppKit stamps this over the title the game sets, so install_app rewrites it
        # with the branding, as the Mac install rewrites the game bundle's.
        "CFBundleName": bundle_name,
        # The bundle's file name: the Dock and Finder only show the localized display name (written by
        # install_app) when this matches it.
        "CFBundleDisplayName": file_name,
        "CFBundlePackageType": "APPL",
        "CFBundleShortVersionString": version,
        "CFBundleVersion": version,
        "LSMinimumSystemVersion": "11.0",
        # Not a game category: macOS turns Game Mode on for one in full screen, whatever LSSupportsGameMode says, and
        # the audio of a plug-in host (rs-tonehost) then crackles while the game has focus
        "LSApplicationCategoryType": "public.app-category.music",
        "LSSupportsGameMode": False,
        "NSHighResolutionCapable": True,
        "NSMicrophoneUsageDescription": "Rocksmith listens to your guitar through the Real Tone cable or another input.",
    }
    if icon:
        p["CFBundleIconFile"] = "RS2014.icns"
    return p


def running(app):
    """Is the installed game running (a process whose executable is in app)?"""
    r = subprocess.run(["/usr/bin/pgrep", "-f", os.path.join(app, "Contents", "MacOS", EXE)],
                       capture_output=True, text=True)
    return r.returncode == 0 and bool(r.stdout.strip())


def install_app(work, game, app=None, home=None, run=subprocess.run, say=None):
    """The bundle from WORK/out and the user folder; returns (app, home)."""
    say = say or (lambda m: None)
    app = os.path.abspath(app or default_app())
    home = os.path.abspath(home or default_home())
    out = os.path.join(work, "out")
    for f in (EXE, "libRSOpenGL.dylib", "lp_game.exe"):
        if not os.path.isfile(os.path.join(out, f)):
            raise BuildError("no %s in %s (lp_install.py build)" % (f, out))
    if running(app):
        raise BuildError("quit the game first (%s is running)" % app)
    parent = os.path.dirname(app)
    while parent and not os.path.exists(parent):
        parent = os.path.dirname(parent)
    st = os.statvfs(parent or "/")
    need = du(out) + (64 << 20)
    if st.f_bavail * st.f_frsize < need:
        raise BuildError("not enough free space for the app in %s: about %d MB needed" % (parent, need >> 20))
    new = app + ".new"
    shutil.rmtree(new, ignore_errors=True)
    macos, res = os.path.join(new, "Contents", "MacOS"), os.path.join(new, "Contents", "Resources")
    os.makedirs(macos)
    os.makedirs(os.path.join(res, "dlls"))
    shutil.copy2(os.path.join(out, EXE), macos)
    shutil.copy2(os.path.join(out, "libRSOpenGL.dylib"), macos)
    guard = os.path.join(out, "libnetguard.dylib")  # without it the app loads no mods
    if os.path.isfile(guard):
        shutil.copy2(guard, macos)
    shutil.copy2(os.path.join(out, "lp_game.exe"), res)
    corpus = os.path.join(out, "rsmsl-corpus.bin")  # the warm-up compiles it; libRSOpenGL looks up shaders in it
    if os.path.isfile(corpus):
        shutil.copy2(corpus, res)
    for f in sorted(os.listdir(os.path.join(out, "dlls"))):
        if f.lower().endswith(".dll") and not f.startswith("._"):
            shutil.copy2(os.path.join(out, "dlls", f), os.path.join(res, "dlls", f))
    icon = make_icns(os.path.join(out, "lp_game.exe"), os.path.join(res, "RS2014.icns"), run)
    with open(os.path.join(ROOT, "VERSION")) as f:
        version = f.readline().strip()
    name = display_name(home)
    file_name = os.path.splitext(os.path.basename(app))[0]
    bundle_name = APP_SHORT_NAME if name == APP_NAME else ORIGINAL_SHORT_NAME
    with open(os.path.join(new, "Contents", "Info.plist"), "wb") as f:
        plistlib.dump(info_plist(version, icon, file_name, bundle_name), f)
    # The Dock and Finder's name: this localized string (shown only when CFBundleDisplayName above is
    # the bundle's file name). Only under the release's own file name: an app installed under another name
    # (a test install such as ... Test.app) keeps showing its own file name.
    if file_name == APP_NAME:
        lproj = os.path.join(res, "en.lproj")
        os.makedirs(lproj)
        with open(os.path.join(lproj, "InfoPlist.strings"), "w") as f:
            f.write('"CFBundleDisplayName" = "%s";\n' % name.replace("\\", "\\\\").replace('"', '\\"'))
    # From a drive without extended attributes, cp leaves "._" files that break the seal.
    for d, _, files in os.walk(new):
        for f in files:
            if f.startswith("._"):
                os.remove(os.path.join(d, f))
    guard = os.path.join(macos, "libnetguard.dylib")
    for target in [os.path.join(macos, "libRSOpenGL.dylib")] + ([guard] if os.path.isfile(guard) else []) + [new]:
        r = run(["/usr/bin/codesign", "--force", "--sign", "-", target], capture_output=True, text=True)
        if r.returncode:
            raise BuildError("codesign %s failed: %s" % (target, (r.stderr or "").strip()))
    old = app + ".old"
    shutil.rmtree(old, ignore_errors=True)
    os.makedirs(os.path.dirname(app), exist_ok=True)
    if os.path.exists(app):
        os.rename(app, old)
    os.rename(new, app)
    shutil.rmtree(old, ignore_errors=True)
    # the user's folder: never replaced, only made and pointed at the game (the copy lp_install.py game-copy
    # made), with the copy's tool for a refresh without the repository
    for sub in ("userdata", "steam", "logs"):
        os.makedirs(os.path.join(home, sub), exist_ok=True)
    with open(os.path.join(home, "game-dir"), "w") as f:
        f.write(os.path.abspath(game) + "\n")
    for tool in ("gamefiles.py", "cache_overlay.py", "bank_players.py", "psarc_key.py"):
        shutil.copy2(os.path.join(ROOT, "tools", "play-native", tool), os.path.join(home, tool))
    lsregister = ("/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/"
                  "Support/lsregister")
    if os.path.exists(lsregister):
        run([lsregister, "-f", app], capture_output=True)
    return app, home
