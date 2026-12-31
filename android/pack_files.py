#!/usr/bin/env python3
"""The game's files for a phone that isn't at the PC, as a few large files to download to it: what deploy.py's `files`
copies over a cable, but for settings and saves. The app takes them in from the phone's storage, in any order (Choose
Files, on the screen it shows while it has no game: app/java/.../RsImport.java, which also says what is in one).

    pack_files.py [--edition lp|mac] [--build DIR] [--home DIR] [--most GB] [--last] OUT

--build, --home: as deploy.py's. --most: the size a pack isn't filled past (1.5; a file is never split, so one can be
larger). --last: the last one alone, all that a phone with the files needs after an update of the app. OUT: a folder. They
hold the game: for the owner's own phone alone, over their own network, and to be deleted after. The songs of the game's
dlc/ go along with RS_ANDROID_DLC=1.
"""
import argparse
import json
import os
import sys

import deploy

MAGIC = b"RS Re-ARMed files 1\n"


def packs(files, last, most):
    """[[path...]...]: the game's own files, the large ones first. What is made for the app (its library, the image) and LAST
    are a pack of their own, the last: after an update of the app that one alone is new."""
    size = {p: os.path.getsize(s) for p, s in files.items()}
    out, room = [], []
    made = sorted(p for p in files if p not in last and not p.startswith("game/"))
    for p in sorted((p for p in files if p not in last and p not in made), key=lambda p: (-size[p], p)):
        n = next((i for i, r in enumerate(room) if r >= size[p]), None)
        if n is None:
            n = len(out)
            out.append([]), room.append(most)
        out[n].append(p)
        room[n] -= size[p]
    return out + [made + last]


def main(argv):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--edition", choices=sorted(deploy.IDS), default="lp")
    p.add_argument("--build")
    p.add_argument("--home")
    p.add_argument("--most", type=float, default=1.5)
    p.add_argument("--last", action="store_true")
    p.add_argument("out")
    a = p.parse_args(argv)
    deploy.folders(a)
    files, last = deploy.what_goes(a)
    if not all(x in files for x in last):
        sys.exit("not a whole build and game: no %s" % " or ".join(last))
    with open(files["lib/libgame.so.id"]) as f:
        app = f.read().split("\n")[1]
    every = packs(files, last, int(a.most * 1e9))
    index = []
    for n, paths in enumerate(every):
        for path in paths:
            st = os.stat(files[path])
            index.append({"pack": n + 1, "path": path, "size": st.st_size, "mtime": int(st.st_mtime), "sha256": deploy.sha256(files[path])})
    os.makedirs(a.out, exist_ok=True)
    for n, paths in enumerate(every):
        if a.last and n + 1 < len(every):
            continue
        out = os.path.join(a.out, "%s-part-%d-of-%d.rsfiles" % (deploy.BUILDS[a.edition][1], n + 1, len(every)))
        with open(out + ".tmp", "wb") as f:
            f.write(MAGIC + json.dumps({"edition": a.edition, "app": app, "pack": n + 1, "of": len(every), "files": index}).encode() + b"\n")
            for x in index:
                if x["pack"] != n + 1:
                    continue
                left = x["size"]
                with open(files[x["path"]], "rb") as g:
                    for b in iter(lambda: g.read(min(left, 1 << 20)), b""):
                        f.write(b)
                        left -= len(b)
                if left:
                    sys.exit("%s changed while it was read" % files[x["path"]])
        os.replace(out + ".tmp", out)
        print("%s  %.2f GB, %d files" % (out, os.path.getsize(out) / 1e9, len(paths)))


if __name__ == "__main__":
    main(sys.argv[1:])
