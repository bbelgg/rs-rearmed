#!/usr/bin/env python3
"""Adds what runs drew with to the list of pipelines the Vulkan renderer makes before play (vk_ready.c).

    record_pipelines.py [--list shims/opengl/src/vk/known_pipelines.tsv] PIPELINES.TXT...

PIPELINES.TXT is what the renderer keeps in its cache folder: the pipelines runs drew with that the list hasn't got, those of
the last run first. A line of the list has the hashes of two shaders' GLSL and the state they are drawn with, as
vk_ready.c reads it (rsm_line_read): no shader text, so the list can be in the repository. What is there stays where it
is, and what is new comes after it, in the order it was first needed. Shaders of the renderer's own aren't the games': give
the games' (shaders.glsl of the same folder) with --shaders, and only their pipelines are taken.
"""
import argparse
import os

HERE = os.path.dirname(os.path.abspath(__file__))
LIST = os.path.join(HERE, "..", "shims", "opengl", "src", "vk", "known_pipelines.tsv")
HEADER = ("# The pipelines the two games were seen to draw with, in the order they first need them: vk_ready.c makes them before\n"
          "# play. A line: the hashes of the two shaders' GLSL, topology, textures, blending, colour mask, alpha test, the formats of\n"
          "# colours and depth, edges, instanced inputs, and each input's format/stride (vk_ready.c, rsm_line_write). No shader\n"
          "# text. Add to it with linux/record_pipelines.py.\n")
MASK = (1 << 64) - 1


def rs_hash(b):
    """shims/opengl/src/rs_hash.h"""
    h, i = 1469598103934665603, 0
    while i + 8 <= len(b):
        h = (h ^ int.from_bytes(b[i:i + 8], "little")) * 1099511628211 & MASK
        h ^= h >> 29
        i += 8
    for c in b[i:]:
        h = (h ^ c) * 1099511628211 & MASK
    h ^= h >> 32
    return h or 1


def shaders(path):
    """The hashes of the shaders in a shaders.glsl (linux/install/rs_shaders.py)."""
    with open(path, "rb") as f:
        b = f.read()
    at, out = b.index(b"\n") + 1, set()
    while at < len(b):
        end = b.index(b"\n", at)
        n = int(b[at + 2:end])
        out.add("%016x" % rs_hash(b[end + 1:end + 1 + n].rstrip(b"\n")))  # (rsm_source_hash)
        at = end + 1 + n + 1
    return out


def lines_of(path):
    with open(path) as f:
        text = f.read().split("\n")
    if not text[0].startswith("RSVKPIPE1 "):
        raise SystemExit("%s is no list of the renderer's" % path)
    return [" ".join(l.split(" ")[2:]) for l in text[1:] if l]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", default=LIST)
    ap.add_argument("--shaders", action="append", default=[])
    ap.add_argument("runs", nargs="*")
    a = ap.parse_args()
    have = []
    if os.path.exists(a.list):
        with open(a.list) as f:
            have = [l.rstrip("\n") for l in f if l.strip() and not l.startswith("#")]
    games = set().union(*(shaders(p) for p in a.shaders)) if a.shaders else None
    before, seen, other, hdr = len(have), set(have), 0, 0
    for path in a.runs:
        for l in lines_of(path):
            if int(l.split(" ")[6]) > 7:  # (a run with HDR: with it the renderer makes each line for its targets by itself)
                hdr += 1
            elif games is not None and not set(l.split(" ")[:2]) <= games:
                other += 1
            elif l not in seen:
                seen.add(l)
                have.append(l)
    with open(a.list, "w") as f:
        f.write(HEADER)
        f.writelines(l + "\n" for l in have)
    print("%d pipelines, %d new; %d of other shaders and %d of HDR's left out" % (len(have), len(have) - before, other, hdr))


if __name__ == "__main__":
    main()
