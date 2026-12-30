#!/usr/bin/env python3
"""Whether a pair of C runtime DLLs answers the game as Microsoft's does (pair_probe.c, pair_cases.cpp).

  pair.py [--built lp-crt.o] CRT OUT
                                  builds the probe with the pair CRT into OUT, runs it, and compares its lines. --built:
                                  CRT compiled already, with its two files in it (linux/lp/lp.mk): what a game links
  pair.py --own OUT               the same with this project's own pair (win32_crtown.c), which has no translated code: the
                                  native functions on top of it say what they say of Microsoft's
  pair.py --record MS.txt WINE.txt [WINE-NATIVE.txt] > pair_answers.txt

CRT is lp-crt.tar.xz (win-x86/crt/wine/make.sh), or a folder laid out as it is inside: msvcr100.dll and msvcp100.dll, and
in msvcr100/ and msvcp100/ their translations, as C files or built (obj/libgame_rc.a). A copy of Microsoft's pair that a
user has can be put into such a folder by hand; --pair ms compares it with its own lines.

pair_answers.txt has what the probe says, recorded once: a line that begins with "ms: " only with Microsoft's pair, one
with "wine: " only with Wine's, and the others with both. OUT/said.txt is what it said this time. It runs twice, the
second time with the native functions on top (said-native.txt), which mustn't change a line, but for those where they
answer as Microsoft's and Wine's doesn't: "ms, native: " and "wine alone: ", the sections of NATIVE, and with Wine's pair a
word that then reads as Microsoft's, as a number's digits do. This project's own pair says what Microsoft's says, but for
the sections "..., own". Then once more for a runtime error, which has to get its
message box.

The C++ cases need clang, lld-link and a Python with capstone (PY names another), and are left out, with a line that
says so, where one is missing. CC: the C compiler (cc; on the Mac clang). JOBS: how many at once (2). RUN: what to start
the probe with, an emulator when CC compiles for another processor.

Exit 1 when a line differs, 2 when something can't be built or run.
"""
import argparse
import concurrent.futures
import difflib
import glob
import hashlib
import os
import platform
import re
import shutil
import subprocess
import sys
import tarfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "../../.."))
RECOMP, SHIMS, COMPAT = (os.path.join(ROOT, p) for p in ("tools/ws7/recomp", "win-x86/shims", "linux/compat"))
RUNTIME = os.path.join(RECOMP, "runtime")
MAC = platform.system() == "Darwin"
# the runtime, and the part of the Windows layer that a C runtime asks
SOURCES = [os.path.join(RUNTIME, f + ".c") for f in (
               "rc32_mem", "rc32_image", "rc32_teb", "rc32_seh", "rc32_wrappers", "rc_file",
               *([] if MAC else ["rc_folder"]))] + \
          [os.path.join(SHIMS, "win32_%s.c" % f) for f in (
               "dispatch", "kernel32", "kfile", "ksync", "ntdll", "user32", "misc", "guestobj", "heap", "heap_old", "crtmath",
               "crtfmt", "crtheap", "crt", "crtstr", "crtnum", "crttime", "crtmisc", "crteh", "crtstart",
               "crtstream", "crtfile", "crtown", "crtcpp")]
# the translated C's flags, as in every build of it (gen_image.py, write_ninja): x86's order of memory accesses among them
TRANSLATED = ["-O2", "-w", "-fPIE", "-fno-strict-aliasing", "-ffp-contract=off", "-DRC_MO_TSO"]
LIMIT = 300      # seconds that a run may take
NO_CXX = ("start-up", "heap", "files", "texts", "other locales", "program", "names of several functions", "the end")    # those without the cases
# the sections that the native functions say as Microsoft's pair does, over Wine's too
NATIVE = ("files", "C++ exceptions", "structured exceptions", "C++ exceptions, more", "casts, more")

# pair_cases_eh.h, ends: how the probe ended, what it said, and what the Windows layer was told
ABORT = {"ms": (-11, "", ["UnhandledExceptionFilter: exception 0x40000015"]), "wine": (3, "", []),
         "own": (3, "", ["UnhandledExceptionFilter: exception 0x40000015"])}
ENDS = {1: ABORT, 2: (-6, "", ["unhandled exception 0xe06d7363"]), 3: ABORT, 4: ABORT,
        5: (0, "a jump out of a destructor 11, uncaught 0", []), 6: ABORT, 7: (0, "caught\n  0x2 went on", []),
        8: (0, "the object's end throws\n  no", []), 9: ABORT, 10: ABORT, 11: ABORT, 12: ABORT,
        13: (0, "0x2 went on", [])}


def fail(what):
    print("pair.py: " + what, file=sys.stderr)
    sys.exit(2)


def run(cmd, **more):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, **more)
    if r.returncode:
        fail("%s\n%s" % (" ".join(cmd), "\n".join(r.stdout.splitlines()[-40:])))
    return r.stdout


def compile_all(cc, jobs):
    """jobs: (source, object, flags); what is older than its source is compiled, or, of ours, than any header."""
    headers = max(os.path.getmtime(h) for d in (SHIMS, RUNTIME, COMPAT) for h in glob.glob(os.path.join(d, "*.h")))
    def one(job):
        src, obj, flags = job
        newest = max(os.path.getmtime(src), 0 if flags[:len(TRANSLATED)] == TRANSLATED else headers)
        if not os.path.exists(obj) or os.path.getmtime(obj) < newest:
            run([*cc, *flags, "-c", src, "-o", obj])
    with concurrent.futures.ThreadPoolExecutor(int(os.environ.get("JOBS", "2"))) as pool:
        list(pool.map(one, jobs))


def unpack(crt, out):
    """The folder with the pair in it. A pack's is named after its contents, as all of its files have one date."""
    if os.path.isdir(crt):
        return os.path.abspath(crt)
    with open(crt, "rb") as f:
        to = os.path.join(out, "pack-" + hashlib.sha256(f.read()).hexdigest()[:12])
    if os.path.isdir(to):
        return os.path.join(to, "lp-crt")
    for old in glob.glob(os.path.join(out, "pack-*")):
        shutil.rmtree(old)
    with tarfile.open(crt) as t:
        for m in t.getmembers():
            if not (m.isfile() or m.isdir()) or not re.fullmatch(r"lp-crt(/[\w.]+)*", m.name) or ".." in m.name:
                fail("%s has something else in it: %s" % (crt, m.name))
        t.extractall(to)
    return os.path.join(to, "lp-crt")


def module(folder, name):
    """The objects of a translated DLL: those that were built with it, or its C files compiled, into obj/ beside them."""
    obj = os.path.join(folder, name, "obj")
    if os.path.exists(os.path.join(obj, "libgame_rc.a")):
        return [os.path.join(obj, "libgame_rc.a")], []
    os.makedirs(obj, exist_ok=True)
    jobs = [(src, os.path.join(obj, os.path.basename(src)[:-2] + ".o"), [*TRANSLATED, "-I" + os.path.join(folder, name)])
            for src in sorted(glob.glob(os.path.join(folder, name, "*.c")))]
    if not jobs:
        fail("%s has no translation of %s.dll" % (folder, name))
    return [j[1] for j in jobs], jobs


def cases(out):
    """The C++ cases translated: their folder, or None and why not."""
    dll, py = os.path.join(out, "cases.dll"), os.environ.get("PY", sys.executable)
    r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "pair_cases.py"), dll], capture_output=True, text=True)
    if r.returncode == 3:
        return None, r.stdout.strip()
    if r.returncode:
        fail(r.stderr)
    if subprocess.run([py, "-c", "import capstone, pefile"], capture_output=True).returncode:
        return None, "no capstone and pefile in " + py
    run([py, "-I", os.path.join(RECOMP, "build/gen_image_pe.py"), dll, os.path.join(out, "cases"), "--module", "cases",
         "--jobs", os.environ.get("JOBS", "2")])
    return dll, None


def build(folder, out, built=None):
    os.makedirs(os.path.join(out, "obj"), exist_ok=True)
    cc = [*os.environ.get("CC", "clang" if MAC else "cc").split(), "-fsigned-char", "-DRC_GUEST32", "-pthread", "-I" + RUNTIME,
          "-I" + SHIMS, *([] if MAC else ["-I" + COMPAT])]
    first = [] if MAC else ["-include", os.path.join(COMPAT, "rs_linux.h")]
    dll, why = cases(out)
    modules, jobs = [os.path.abspath(built)] if built else [], []
    for name in () if built or not folder else ("msvcr100", "msvcp100"):
        o, j = module(folder, name)
        modules, jobs = modules + o, jobs + j
    if dll:
        c = os.path.join(out, "cases")
        for src in glob.glob(os.path.join(c, "*.c")):
            modules.append(src[:-2] + ".o")
            jobs.append((src, src[:-2] + ".o", [*TRANSLATED, "-I" + c]))
    own = []
    for src in SOURCES + [os.path.join(HERE, f) for f in ("pair_probe.c", "heap_probe.c", "eh_probe.c", "file_probe.c", "start_probe.c", "stream_probe.c",
                                                          "left_probe.c", "api_probe.c", "fmt_probe.c")] + \
            ([] if MAC else [os.path.join(COMPAT, "compat.c")]):
        own.append(os.path.join(out, "obj", os.path.basename(src)[:-2] + ".o"))
        flags = ["-O1", "-g", "-w", *(first if "compat.c" not in src else [])]
        jobs.append((src, own[-1], flags + (["-DWITH_CASES"] if dll and "pair_probe" in src else [])))
    compile_all(cc, jobs)
    archives = [m for m in modules if m.endswith(".a")]
    whole = ["-Wl,-all_load", *archives] if MAC else ["-Wl,--whole-archive", *archives, "-Wl,--no-whole-archive"]
    probe = os.path.join(out, "pair_probe")
    run([*cc, *own, *[m for m in modules if m.endswith(".o")], *whole, "-o", probe, *([] if MAC else ["-lm", "-ldl"])])
    return probe, dll, why


def answers(pair, native=False):
    """What the pair should say, with the native functions on top or not: {section: lines}."""
    out = {}
    lines = []
    ours = ("ms: ", "ms, native: ") if pair in ("ms", "own") else ("wine: ", "ms, native: " if native else "wine alone: ")
    with open(os.path.join(HERE, "pair_answers.txt"), encoding="utf-8") as f:
        for line in f.read().splitlines():
            if line.startswith("#"):
                continue
            mark = re.match("(ms|ms, native|wine|wine alone): ", line)
            if mark and mark.group() not in ours:
                continue
            line = line[mark.end():] if mark else line
            if line.startswith("== "):
                lines = out.setdefault(line, [])
            else:
                lines.append(line)
    apart = {k: out.pop(k) for k in list(out) if k.endswith(", own")}
    if pair == "own":
        out.update({k[:-5]: v for k, v in apart.items()})
    return out


def sections(text):
    out, lines = {}, []
    for line in text.splitlines():
        if line.startswith("== "):
            lines = out.setdefault(line, [])
        else:
            lines.append(line)
    return out


def as_either(lines, right, also):
    """Whether the lines are `right`'s, but for words that are those of the line `also` has in that place."""
    other = {}
    for kind, a0, a1, b0, b1 in difflib.SequenceMatcher(None, right, also, autojunk=False).get_opcodes():
        if kind == "replace" and a1 - a0 == b1 - b0:
            other.update(zip(range(a0, a1), also[b0:b1]))
    if len(lines) != len(right):
        return False
    for i, line in enumerate(lines):
        a, b, c = line.split(), right[i].split(), other.get(i, right[i]).split()
        if line != right[i] and (len(a) != len(b) or len(b) != len(c) or any(x not in (y, z) for x, y, z in zip(a, b, c))):
            return False
    return True


def compare(said, wanted, what, also=None):
    """The number of sections that differ; what differs is printed. `also`: the other pair's lines, as good in a word."""
    bad = 0
    for name in wanted:
        if name in said and said[name] == wanted[name]:
            continue
        if also and name in said and as_either(said[name], wanted[name], also.get(name, [])):
            continue
        bad += 1
        print("%s, %s: it differs" % (what, name[3:]))
        for line in list(difflib.unified_diff(wanted[name], said.get(name, []), "expected", "said", lineterm="", n=1))[:60]:
            print("  " + line)
    return bad


def record(ms, wine, native):
    """The outputs as one file. native: Wine's with the native functions; without it none answers otherwise than Wine's."""
    a, b, n = (open(p, encoding="utf-8").read().splitlines() for p in (ms, wine, native or wine))
    only = [x for x in difflib.ndiff(b, n) if x[:1] in "+-"]    # what the native functions change of Wine's
    more, less = [x[2:] for x in only if x[0] == "+"], [x[2:] for x in only if x[0] == "-"]
    with open(os.path.join(HERE, "pair_answers.txt"), encoding="utf-8") as f:
        apart = re.findall(r"^== [^\n]*, own\n(?:(?!== ).*\n)*", f.read(), re.M)
    print("# What pair_probe says, recorded from a copy of Microsoft's pair and from Wine's (pair.py --record): the lines are\n"
          "# this test's own. \"ms: \" and \"wine: \" lines are said with that pair alone; \"wine alone: \" with Wine's without the\n"
          "# native functions, and \"ms, native: \" with Microsoft's, and with Wine's and them.")
    for kind, a0, a1, b0, b1 in difflib.SequenceMatcher(None, a, b, autojunk=False).get_opcodes():
        if kind == "equal":
            print("\n".join(a[a0:a1]))
        else:
            for line in a[a0:a1]:
                print(("ms, native: " if line in more else "ms: ") + line)
            for line in b[b0:b1]:
                print(("wine alone: " if line in less else "wine: ") + line)
    print("".join(apart), end="")    # (what our own pair says otherwise is written by hand)


def start(cmd, said):
    """The probe run: its exit code, what it said (in said.txt), and the Windows layer's own lines (said.log)."""
    with open(said + ".log", "wb") as log:
        try:
            r = subprocess.run([*os.environ.get("RUN", "").split(), *cmd], stdout=subprocess.PIPE, stderr=log, timeout=LIMIT)
        except subprocess.TimeoutExpired:
            fail("%s: not done in %d seconds" % (" ".join(cmd), LIMIT))
    text = r.stdout.decode("utf-8", "backslashreplace").replace("\r\n", "\n")
    with open(said + ".txt", "w", encoding="utf-8") as f:
        f.write(text)
    with open(said + ".log", encoding="utf-8", errors="backslashreplace") as log:
        return r.returncode, text, log.read()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--record", action="store_true")
    ap.add_argument("--pair", choices=("wine", "ms"), default="wine")
    ap.add_argument("--built", metavar="lp-crt.o")
    ap.add_argument("--own", action="store_true")
    ap.add_argument("crt", nargs="?")
    ap.add_argument("out")
    ap.add_argument("native", nargs="?")
    args = ap.parse_args()
    if args.record:
        return record(args.crt, args.out, args.native)
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)
    folder = None if args.own else unpack(args.crt, out)
    if args.own:
        args.pair = "own"
    probe, dll, why = build(folder, out, args.built)
    if not dll:
        print("the C++ cases were not run: " + why)
    bad, ms = 0, answers("ms")
    for native in (["-native"],) if args.own else ([], ["-native"]):
        wanted = {k: v for k, v in answers(args.pair, bool(native)).items() if dll or k[3:] in NO_CXX}
        if native:    # what the native functions make themselves they make as Microsoft's do, over Wine's pair too
            wanted.update({k: ms[k] for k in wanted if k[3:] in NATIVE and k in ms})
        what = "with the native functions" if native else "alone"
        code, text, log = start([probe, folder or "own", *([dll] if dll else []), *native], os.path.join(out, "said" + "".join(native)))
        bad += compare(sections(text), wanted, what, ms if native else None)
        if code:
            bad += 1
            print("%s, it ended with %d:\n%s" % (what, code, "".join(log.splitlines(True)[-20:])))
    # a runtime error: a message box, which the layer puts in the log, and the end
    code, _, log = start([probe, folder or "own", "-purecall"], os.path.join(out, "purecall"))
    if code in (0, 2) or not re.search(r"MessageBox.*R6025", log, re.S):
        bad += 1
        print("a pure virtual call: no message box with R6025, or no end (%d):\n%s" % (code, log[-2000:]))
    # an exception that nothing may take: the end that Microsoft's pair makes of it, native over either pair. (Wine's alone
    # lets some of them go by)
    for k in range(1, 14) if dll else ():
        for native in (["-native"],) if args.own else ([], ["-native"]):
            code, text, log = start([probe, folder or "own", dll, "-ends", str(k), *native], os.path.join(out, "ends"))
            said = (code, text.strip(), re.findall(r"unhandled exception 0x\w+|UnhandledExceptionFilter: exception 0x\w+", log))
            want = ENDS[k] if type(ENDS[k]) is tuple else ENDS[k][args.pair]
            if said != want and (native or args.pair == "ms"):
                bad += 1
                print("the end %d, %s: %r, not %r" % (k, "native" if native else "alone", said, want))
    n = sum(len(v) for v in wanted.values())
    print("pair.py: %s" % ("%d parts differ" % bad if bad else "%d lines, twice: as Microsoft's pair, but for what is known" % n
                           if args.pair == "wine" else "%d lines, twice: as recorded" % n if args.pair == "ms" else
                           "%d lines: as Microsoft's pair" % n))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
