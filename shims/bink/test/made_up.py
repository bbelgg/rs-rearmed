#!/usr/bin/env python3
"""Decodes made-up Bink 2 videos (make_bk2.py) and compares the pictures with those RAD's own decoder makes of them.

    made_up.py PLAYER...        PLAYER FILE prints "N frames HASH sound BYTES HASH": bink_play --io --hash
                                (the 64-bit face, the Mac game's)
    made_up.py --dll PLAYER...  the videos Learn & Play's library plays: bink_probe -hash - (its face, win-x86/bink/tests),
                                or bink_play --as-dll --io --hash
    made_up.py --write DIR      the videos alone

The hashes of the pictures are those of RAD's two decoders. For DLL's, the game's bink2w32.dll, translated, printed them
(bink_probe -dll -hash). For the others, and for DLL's in KB2g too, the planes were compared with those the Mac game's
library makes of the same files (rs-rearmed --video, linux/src/video.c, with RS_NATIVE_BINK=0). The sound's is this
decoder's own on Linux (FFmpeg's C, whose rounding is another now and then: one sample in about a thousand is one off
from the DLL's), so it is compared there alone; its length is compared everywhere.

One file ends half way, as a damaged one does. What there is of it plays, and the last picture stays: 19 frames as the
DLL's, which makes half of the 20th too. So these hashes are this decoder's own."""
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_bk2  # noqa: E402

# name: kind, size, frames, seed, the frames' flags in turn, sound (how far outside vectors point, alpha, and where the file
# ends, cut short); the pictures' hash, the sound's bytes and its hash
DLL = {
    "kb2g": (("g", (256, 192), 40, 1, (0x2018,), True),
        ("f180138a35481002", 341920, "a87d58a814e8d800")),
    "kb2g-small": (("g", (96, 128), 12, 2, (0x2018,), False),
        ("9923ab6e553713ff", 0, "0000000000000001")),
    "kb2g-wide": (("g", (512, 256), 12, 3, (0x2018,), False),
        ("4c507f2b0f5825a5", 0, "0000000000000001")),
    "kb2g-filters-off": (("g", (256, 192), 12, 4, (0xe000, 0x2018, 0x6018, 0xa018), False),
        ("295f450b8916621a", 0, "0000000000000001")),
    "kb2g-smooth": (("g", (256, 192), 12, 5, (0x20ff,), False),
        ("18370d1a1f4d2027", 0, "0000000000000001")),
    "kb2f": (("f", (256, 192), 40, 6, (0x20,), True),
        ("aca8438554f6f7c9", 341920, "d967d77923a69277")),
    "kb2f-filters-off": (("f", (256, 192), 12, 7, (0xc000, 0x20, 0x4020, 0x8020), False),
        ("dda7c86d7afc4ad4", 0, "0000000000000001")),
    "kb2f-wide": (("f", (512, 256), 12, 8, (0x20,), False),
        ("d99c1852731f9bba", 0, "0000000000000001")),
    "cut-short": (("g", (256, 192), 40, 1, (0x2018,), True, 0, False, 38262),
        ("717f929e909addf0", 184320, "3fde612afec1714a")),
}
# What the DLL can't play (KB2j), or reads outside its memory for (vectors), or this can't ask it for (alpha)
VIDEOS = dict(DLL, **{
    "kb2g-outside": (("g", (256, 192), 24, 9, (0x2018,), False, 60),
        ("8e47873c64aa5cbd", 0, "0000000000000001")),
    "kb2g-alpha": (("g", (256, 192), 12, 10, (0x2018,), False, 0, True),
        ("1d32cf10e65eb60c", 0, "0000000000000001")),
    "kb2j": (("j", (256, 192), 40, 11, (0x72018, 0x7a018, 0x76018, 0x6e000), True),
        ("6eced6f89cac9d11", 341920, "6175b67dd6884d01")),
    "kb2j-outside": (("j", (256, 192), 24, 12, (0x72018,), False, 60),
        ("d21fa97cbb30e6eb", 0, "0000000000000001")),
    "kb2j-alpha": (("j", (256, 192), 12, 13, (0x72018,), False, 9, True),
        ("6c131bfef4681180", 0, "0000000000000001")),
})


def write(path, kind, size, frames, seed, flags, sound, outside=0, alpha=False, end=None):
    v = make_bk2.Video(kind, size[0], size[1], seed, outside, alpha)
    with open(path, "wb") as f:
        f.write(v.file([(k == 0, flags[k % len(flags)]) for k in range(frames)], sound)[:end])


def main(argv):
    if argv[:1] == ["--write"]:
        for name, (args, _) in VIDEOS.items():
            write(os.path.join(argv[1], name + ".bk2"), *args)
        return 0
    bad, videos = 0, VIDEOS
    if argv[:1] == ["--dll"]:
        videos, argv = DLL, argv[1:]
    with tempfile.TemporaryDirectory(prefix="made-up-") as d:
        for name, (args, want) in videos.items():
            path = os.path.join(d, name + ".bk2")
            write(path, *args)
            r = subprocess.run(argv + [path], stdout=subprocess.PIPE, universal_newlines=True)
            m = re.search(r"^(\d+) frames (\w+) sound (\d+) (\w+)$", r.stdout, re.M)
            got = m and (int(m.group(1)), m.group(2), int(m.group(3)), m.group(4))
            n = len(want) if sys.platform.startswith("linux") else 2
            ok = (r.returncode == 0 or name == "cut-short") and got and got[0] == args[2] and got[1:1 + n] == want[:n]
            print("%s: %s" % (name, "ok" if ok else "%s, not %s frames %s" % (got or r.stdout[-300:], args[2], want)))
            bad += not ok
    print("made-up videos: %d of %d as they should be" % (len(videos) - bad, len(videos)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
