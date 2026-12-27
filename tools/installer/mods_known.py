#!/usr/bin/env python3
"""The third-party mods an RS Re-ARMed release can't run, as the game's programs have them: rc_mods_known.inc, made of
mods.json, which both installers read.

    tools/installer/mods_known.py            write tools/ws7/recomp/runtime/rc_mods_known.inc
    tools/installer/mods_known.py --check    fail when the one there is not what mods.json makes (test_mods_known.py)

mods.json: "mods" are the ones the installers install, "others" the ones they only know. For a change here that breaks a
mod's older versions, its "oldest" is the oldest version that works and "since" the RS Re-ARMed release the change is in.
The game then starts without an older one, and the game and the installers tell the player to update or remove it.
Neither: every version works. A library that doesn't say its version (no "version_tag" in it) counts as older than any.

(.inc, not .h: a change to a header of the runtime has the game translated again, win-x86/install/lp_build.py and
linux/install/lp_build_linux.py. This one changes nothing of what is translated.)
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LIST = os.path.join(HERE, "mods.json")
HEADER = os.path.join(HERE, "..", "ws7", "recomp", "runtime", "rc_mods_known.inc")
# (as both installers compare them: numbers with dots between, ThirdPartyMods.swift isVersion, rs_mods.py VERSION)
VERSION = re.compile(r"[0-9]+(\.[0-9]+){1,3}")
PLAIN = re.compile(r"[A-Za-z0-9 .:_-]+")  # what a C string takes as it is


def header(listed):
    rows = []
    for m in listed["mods"] + listed.get("others", []):
        row = [m["library"], m["name"], m["version_tag"], m.get("oldest", "")]
        for text in row[:3]:
            if not PLAIN.fullmatch(text):
                raise ValueError("%s: %r is not plain text" % (m["id"], text))
        if ("oldest" in m) != ("since" in m):
            raise ValueError("%s: oldest and since go together" % m["id"])
        for key in ("oldest", "since"):
            if key in m and not (isinstance(m[key], str) and VERSION.fullmatch(m[key])):
                raise ValueError("%s: %s %r is not a version" % (m["id"], key, m[key]))
        rows.append("    {%s}," % ", ".join('"%s"' % text for text in row))
    return ("// The third-party mods RS Re-ARMed knows, and the oldest version of each that works with this one (\"\": every one\n"
            "// does). Made of tools/installer/mods.json by tools/installer/mods_known.py: not by hand. Read by rc_mods.c.\n"
            "static const rc_known_mod rc_known_mods[] = {\n"
            "    // library, name, what stands before the version in it, oldest\n%s\n};\n" % "\n".join(rows))


def main(argv):
    with open(LIST, encoding="utf-8") as f:
        made = header(json.load(f))
    if argv == ["--check"]:
        with open(HEADER, encoding="utf-8") as f:
            if f.read() == made:
                return 0
        sys.stderr.write("rc_mods_known.inc is not what mods.json makes: run tools/installer/mods_known.py\n")
        return 1
    if argv:
        sys.stderr.write(__doc__)
        return 2
    with open(HEADER, "w", encoding="utf-8") as f:
        f.write(made)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
