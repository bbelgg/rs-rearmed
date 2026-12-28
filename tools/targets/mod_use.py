#!/usr/bin/env python3
"""What the released mods of other projects use of the tables and of the runtime, and whether it is still there.

usage: mod_use.py [--program FILE ...]           check mods/*.use against the tables (and against built programs)
       mod_use.py --read NAME VERSION LIB        write mods/NAME.use from a released library

A player's mods were built with an earlier RS Re-ARMed, and nothing here builds or runs them (AGENTS.md, "Projects
that build on this one"). So each one's newest release has a file in mods/: every name of tools/targets that its
library holds, with the games that had it then, and the runtime's functions it calls. The check fails when

  - a name is gone from names/ (a hook point, an offset, a symbol, an edit group, a mid point);
  - a game no longer has one it had: `unsupported` where it was resolved;
  - a hook point's arguments or result changed: the prototype it had is kept in the file;
  - a runtime function is no longer declared in the headers, or not exported by a --program.

It reads the library's strings, not its code: a name that is only part of a longer text isn't seen, and a name a
library holds but doesn't use counts. After a mod's release, run --read on its library and commit the file.
"""
import argparse
import glob
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import targets  # noqa: E402

USE = os.path.join(HERE, "mods")
RUNTIME = os.path.join(targets.ROOT, "tools/ws7/recomp/runtime")
HEADERS = [os.path.join(RUNTIME, "rc_*.h"), os.path.join(targets.ROOT, "tools/ws7/recomp/overrides/rc_ov.h"),
           os.path.join(targets.ROOT, "shims/include/rs_overlay.h"), os.path.join(targets.ROOT, "shims/include/rs_render.h")]
KINDS = ("hook", "offset", "symbol", "edit", "mid")


def shown(proto):
    """A hook point's prototype as a mod sees the call: not which register the game's own code takes a value in"""
    return re.sub(r"@\w+", "", " ".join(proto.split())) or "-"


def tables():
    """{kind: {name: {target: what it is there, or None where unsupported}}}"""
    out = {k: {} for k in KINDS}
    hooks, offsets, edits = (set(targets.read_list(os.path.join(HERE, "names", f + ".list")))
                             for f in ("hooks", "offsets", "edits"))
    for tid in targets.target_ids():
        t = targets.Target(tid)

        def put(kind, name, value):
            out[kind].setdefault(name, {})[tid] = value

        for name, (_, _, proto) in t.symbols.items():
            put("hook" if name in hooks else "symbol", name,
                shown(proto) if name in hooks else "yes")
        for name in t.offsets:
            put("offset", name, "yes")
        for name in t.unsupported:
            kind = "hook" if name in hooks else "offset" if name in offsets else "symbol"
            put(kind, name, None)
        for name in {e[0] for e in t.edits}:
            put("edit", name, "yes")
        for name in t.mids:
            put("mid", name, "yes")
        for name in t.inner_none:
            put("mid", name, "none")
        for name in t.inner_unsupported:
            put("edit" if name in edits else "mid", name, None)
    return out


def strings(path):
    with open(path, "rb") as f:
        names = {s.decode() for s in re.findall(rb"(?<=\0)[A-Za-z_][A-Za-z0-9_]{2,}(?=\0)", f.read())}
    return names | {n[1:] for n in names if n.startswith("_")}   # a Mach-O symbol has an underscore before it


def declared():
    names = set()
    for pat in HEADERS:
        for path in glob.glob(pat):
            with open(path) as f:
                names.update(re.findall(r"\b((?:rc|rs|ov)_\w+)\b", f.read()))
    return names


def read(path):
    """[(kind, name, {target: value})] of a .use file"""
    rows = []
    with open(path) as f:
        for ln in f:
            ln = ln.rstrip("\n")
            if not ln or ln.startswith("#"):
                continue
            p = ln.split("\t")
            rows.append((p[0], p[1], dict(x.split("=", 1) for x in p[2:])))
    return rows


def write(name, version, lib):
    held, have = strings(lib), tables()
    # a C library's function the game has a copy of (zlib's): the mod's own is the system's, by the same name
    libs = set(targets.read_list(os.path.join(HERE, "names", "overrides", "zlib.list")))
    rows = [(kind, n, have[kind][n]) for kind in KINDS for n in sorted(held & set(have[kind]) - libs)]
    known = declared()
    # its undefined symbols, and those it looks up with dlsym
    calls = sorted((held & known) - {n for _, n, _ in rows})
    os.makedirs(USE, exist_ok=True)
    with open(os.path.join(USE, name + ".use"), "w") as f:
        f.write("# What %s %s uses: made by mod_use.py --read from its released library.\n" % (name, version))
        f.write("# KIND, NAME and what each game had then, a tab between; not by hand.\n")
        for kind, n, t in rows:
            f.write("\t".join([kind, n] + ["%s=%s" % (k, v) for k, v in sorted(t.items()) if v is not None]) + "\n")
        for n in calls:
            f.write("call\t%s\n" % n)
    return len(rows), len(calls)


def exported(program):
    cmd = ["nm", "-gU", program] if sys.platform == "darwin" else ["nm", "-D", "--defined-only", program]
    out = subprocess.run(cmd, capture_output=True, text=True, check=True).stdout
    return {ln.split()[-1].split("@")[0].lstrip("_") for ln in out.splitlines() if ln.strip()}


def check(rows, have, known, programs=()):
    """The problems, one line each. `have` is tables(), `known` declared(), `programs` [(path, exported())]"""
    bad = []
    for kind, name, was in rows:
        if kind == "call":
            if name not in known:
                bad.append("%s: no header has it any more" % name)
            for path, names in programs:
                if name not in names and name.startswith(("rc_", "ov_")):
                    bad.append("%s: not exported by %s" % (name, os.path.basename(path)))
            continue
        now = have[kind].get(name)
        if now is None:
            bad.append("%s %s: gone from names/" % (kind, name))
            continue
        for tid, v in was.items():
            if now.get(tid) is None:
                bad.append("%s %s: %s had it, and no longer does" % (kind, name, tid))
            elif kind in ("hook", "mid") and now[tid] != v:
                bad.append("%s %s: on %s it was %s, now %s" % (kind, name, tid, v, now[tid]))
    return bad


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--read", nargs=3, metavar=("NAME", "VERSION", "LIB"))
    ap.add_argument("--program", action="append", default=[])
    a = ap.parse_args(argv)
    if a.read:
        print("mods/%s.use: %d names, %d calls" % ((a.read[0],) + write(*a.read)))
        return 0
    have, known = tables(), declared()
    programs = [(p, exported(p)) for p in a.program]
    failed = 0
    files = sorted(glob.glob(os.path.join(USE, "*.use")))
    for path in files:
        rows = read(path)
        bad = check(rows, have, known, programs)
        failed += bool(bad)
        print("%s: %d names and calls, %s" % (os.path.basename(path)[:-4], len(rows),
                                              "%d no longer as its release has them" % len(bad) if bad else "all there"))
        for b in bad:
            print("  " + b)
    return 1 if failed or not files else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
