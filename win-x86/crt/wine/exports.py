#!/usr/bin/env python3
"""The export list of one of Wine's two DLLs, cut to the names that something asks for.

  exports.py WINE.spec NAMES > SPEC        (msvcr100.names, msvcp100.names beside this file)

Each export is without winebuild's relay entry, a tool of Wine's for its debugging, which would be more code to translate.
The two that Wine 11.0 has as stubs get the functions that wine-11.0-lp.patch gives them. It stops at a name that Wine
has not, or has as a stub.
"""
import re
import sys

ENTRY = re.compile(r"(\s*(?:@|\d+)\s+)(stub|cdecl|stdcall|thiscall|varargs|fastcall|extern)((?:\s+-\S+)*)\s+([^\s(]+)(.*)", re.S)
FILLED = {"?_type_info_dtor_internal_method@type_info@@QAEXXZ": ("thiscall", "(ptr) type_info_dtor_internal_method"),
          "_invoke_watson": ("cdecl", "(wstr wstr wstr long long)")}


def names(path):
    """A list's names: one a line, without the blank lines and the comments."""
    with open(path) as f:
        return [s for s in (line.split("#")[0].strip() for line in f) if s]


def cut(lines, wanted):
    """The spec's lines for the names wanted, and those of them it has no function for."""
    out, missing = [], set(wanted)
    for line in lines:
        m = ENTRY.match(line)
        if not m:
            continue                      # a comment, a blank line
        at, kind, flags, name, rest = m.groups()
        arch = re.search(r"-arch=(\S+)", flags)
        if name not in missing or (arch and not {"i386", "win32"} & set(arch.group(1).split(","))):
            continue
        if kind == "stub" and name in FILLED:
            kind, rest = FILLED[name]
        if kind == "stub":
            continue
        missing.discard(name)
        flags = [f for f in flags.split() if f != "-norelay"] + ["-norelay"] * (kind != "extern")
        out.append(" ".join([at.strip(), kind, *flags, name + rest.split("#")[0].rstrip()]) + "\n")
    return out, sorted(missing)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    with open(sys.argv[1]) as f:
        out, missing = cut(f, names(sys.argv[2]))
    if missing:
        sys.exit("exports.py: %s has no function for: %s" % (sys.argv[1], " ".join(missing)))
    sys.stdout.write("".join(out))


if __name__ == "__main__":
    main()
