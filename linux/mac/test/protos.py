#!/usr/bin/env python3
"""The thunks' prototype file (mac.mk's protos.json, gen_thunks.py --write-protos) held to what the game's build on a
player's PC reads from it: a prototype for each function the Darwin layer registers, and each C++ import of
darwin-imports.tsv demangled. A file short of one would leave that import's thunk universal on every PC.

    python3 linux/mac/test/protos.py build/linux/mac-game/protos.json linux/darwin-imports.tsv
"""
import json
import sys


def main(protos, imports):
    with open(protos) as f:
        d = json.load(f)
    with open(imports) as f:
        cxx = {p[1][1:] for p in (line.rstrip("\n").split("\t") for line in f if not line.startswith("#"))
               if len(p) > 1 and p[1].startswith("__Z")}
    print("protos.json: %d of the Darwin layer's functions, %d of %d C++ imports demangled, by %s"
          % (len(d["dw_found"]), len(set(d["demangled"]) & cxx), len(cxx), d["clang"]))
    bad = sorted(d["dw_missing"]) + sorted(n for n in cxx if d["demangled"].get(n, n) == n)
    for n in bad:
        print("  missing: %s" % n)
    if bad:
        print("protos.json lacks a prototype or a C++ name: make it again (make -C linux mac)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:3]))
