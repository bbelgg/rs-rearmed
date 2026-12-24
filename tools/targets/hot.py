#!/usr/bin/env python3
"""tools/targets/<id>/hot.map: the functions of a target's images that take the time while its game runs. The setup on
Linux compiles the others with less care, which saves time (gen_image_pe.py --hot). A function that is missing is
only compiled that way: it runs the same.

    # comment
    image NAME SHA256            the image the lines below are of
    1559 d10 e20 f00             its functions at 0x1559d10, 0x1559e20 and 0x1559f00

usage: hot.py make --target ID --image NAME=FILE... SAMPLES...
           the list of the runs' SAMPLES (`perf script -F ip,sym -G` of a recording: a translated function's symbol is
           F_<address>), written to tools/targets/ID/hot.map: of the images given, whose SHA-256 it keeps
       hot.py show --target ID           how many functions the list has of each image
Standard library only.
"""
import argparse
import hashlib
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
HEAD = """\
# The functions of this target's images that take the time while its game runs, by address (tools/targets/hot.py, which
# has the format and how the list is made). Learn & Play's setup on Linux compiles the others at -O1, which takes gcc
# a good half of -O2's time (docs/linux/details/PERFORMANCE.md, "Learn & Play's build"). One that is missing here
# runs all the same.
"""


def read(path):
    """{an image's SHA-256: the addresses of its functions}"""
    out, page = {}, None
    with open(path) as f:
        for n, line in enumerate(f, 1):
            words = line.split("#", 1)[0].split()
            if not words:
                continue
            if words[0] == "image":
                if len(words) != 3 or not re.match(r"^[0-9a-f]{64}$", words[2]) or words[2] in out:
                    raise ValueError("%s:%d: expected image NAME SHA256, each image once" % (path, n))
                page = out[words[2]] = set()
                continue
            if page is None or len(words) < 2 or any(len(w) != 3 for w in words[1:]):
                raise ValueError("%s:%d: expected a page and the last three digits of its functions" % (path, n))
            page.update(int(words[0] + w, 16) for w in words[1:])
    return out


def names(path):
    """[(image, its SHA-256)]"""
    with open(path) as f:
        return [tuple(line.split()[1:3]) for line in f if line.startswith("image ")]


def text(images):
    """hot.map of [(name, SHA-256, addresses)]."""
    out = [HEAD]
    for name, sha, found in images:
        out.append("image %s %s\n" % (name, sha))
        pages = {}
        for a in sorted(found):
            pages.setdefault("%x" % (a >> 12), []).append("%03x" % (a & 0xfff))
        for page, rest in pages.items():
            for i in range(0, len(rest), 28):
                out.append("%s %s\n" % (page, " ".join(rest[i:i + 28])))
    return "".join(out)


def sampled(paths):
    """The translated functions that perf script's texts have a sample in (W_<address>: one with a hook around it)."""
    out = set()
    for p in paths:
        with open(p, errors="replace") as f:
            out.update(int(m.group(1), 16) for m in re.finditer(r"(?m)\s[FW]_([0-9a-f]{5,8})(?:\s|$)", f.read()))
    return out


def span(data):
    """(first address, end) of a PE image."""
    pe = struct.unpack_from("<I", data, 0x3c)[0]
    base, size = struct.unpack_from("<I", data, pe + 24 + 28)[0], struct.unpack_from("<I", data, pe + 24 + 56)[0]
    return base, base + size


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("make")
    p.add_argument("--image", action="append", default=[], metavar="NAME=FILE")
    p.add_argument("samples", nargs="+", metavar="SAMPLES")
    for q in (p, sub.add_parser("show")):
        q.add_argument("--target", required=True)
    a = ap.parse_args(argv)
    path = os.path.join(HERE, a.target, "hot.map")
    if a.cmd == "make":
        seen, images = sampled(a.samples), []
        for spec in a.image:
            name, _, f = spec.partition("=")
            with open(f, "rb") as g:
                data = g.read()
            lo, hi = span(data)
            images.append((name, hashlib.sha256(data).hexdigest(), {x for x in seen if lo <= x < hi}))
            seen -= images[-1][2]
        if seen:
            print("%d functions are of no --image: left out" % len(seen), file=sys.stderr)
        with open(path, "w") as f:
            f.write(text(images))
    lists = read(path)
    for name, sha in names(path):
        print("%-16s %6d functions" % (name, len(lists[sha])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
