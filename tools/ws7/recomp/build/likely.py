#!/usr/bin/env python3
"""A target's likely.map from recordings of its game: what its calls through a pointer mostly reach.

  likely.py FILE... [--keep MAP] [--least SHARE] [--share SHARE] [--most N] > tools/targets/win-x86/likely.map

FILE is what a run with LP_PROF_CALLS=FILE wrote (win-x86/shims/win32_dispatch.c): "RETURN-ADDRESS FUNCTION CALLS" a line. The
program has to be one translated with RC_LIKELY=0, so that every call is counted. Each file weighs the same, however long its run was.

A site is in the map when it makes at least --least of a recording's calls (0.00002, about one call in a frame of a song),
with the functions that get at least --share of its calls (0.05), --most of them (4), the most called first. The translator
compares the pointer with each in turn (xlat/x86_32.py: call_pointer), so a function further down costs those above it. A
line ends in `...` when more than --rest of the site's calls (0.05) reach something else: those are looked up on the spot,
which is faster and takes more room than the look-up every other call has.

The comment lines a map starts with are its own: they stay when it is made again (--keep MAP).
"""
import argparse
import collections
import sys


def read(path):
    """{site: Counter of its functions} of a recording, as shares of all its calls"""
    sites, total = collections.defaultdict(collections.Counter), 0
    with open(path) as f:
        for line in f:
            w = line.split()
            if len(w) == 3:
                sites[int(w[0], 16)][int(w[1], 16)] += int(w[2])
                total += int(w[2])
    return {s: {t: n / total for t, n in c.items()} for s, c in sites.items()}


def likely(recordings, least, share, most, rest=0.05):
    """[(site, [functions], others)], and how much of each recording's calls the functions are"""
    out = []
    for s in sorted({s for r in recordings for s in r}):
        if max(sum(r.get(s, {}).values()) for r in recordings) < least:
            continue
        c = collections.Counter()
        for r in recordings:
            for t, n in r.get(s, {}).items():
                c[t] += n
        whole = sum(c.values())
        fns = [t for t, n in sorted(c.items(), key=lambda x: (-x[1], x[0])) if n >= share * whole][:most]
        out.append((s, fns, whole - sum(c[t] for t in fns) > rest * whole))
    known = {s: fns for s, fns, _ in out}
    return out, [sum(n for s, c in r.items() for t, n in c.items() if t in known.get(s, ())) for r in recordings]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="+")
    ap.add_argument("--least", type=float, default=0.00002)
    ap.add_argument("--share", type=float, default=0.05)
    ap.add_argument("--most", type=int, default=4)
    ap.add_argument("--rest", type=float, default=0.05)
    ap.add_argument("--keep", help="a map whose first comment lines to take over")
    a = ap.parse_args()
    rows, covered = likely([read(p) for p in a.files], a.least, a.share, a.most, a.rest)
    if a.keep:
        with open(a.keep) as f:
            for line in f:
                if not line.startswith("#"):
                    break
                sys.stdout.write(line)
    for s, fns, others in rows:
        print(" ".join(["0x%x" % s] + ["0x%x" % t for t in fns] + ["..."] * others))
    for p, n in zip(a.files, covered):
        print("%s: %d sites have %.1f%% of its calls" % (p, len(rows), 100 * n), file=sys.stderr)


if __name__ == "__main__":
    main()
