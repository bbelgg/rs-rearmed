#!/usr/bin/env python3
"""The game's own videos decoded by a program (rs-rearmed --video, linux/src/video.c) and by RAD's own code, frame by
frame and block of sound by block of sound: what shows that the pictures the game gets are those its own Bink library
makes. The videos are the player's, read from their game's archives and deleted after; nothing of them is kept but
numbers.

    python3 linux/video_test.py --image IMAGE --game GAME --program PROGRAM --rad PROGRAM
                                [--translated | --native-too] [--match TEXT] [--every N] [--stream] [--jobs N] [--lines DIR]

--image: the decrypted game. --game: the game's folder or RS Re-ARMed's copy of it (etudes.psarc has the lessons'
videos, video.psarc the first run's and the credits'). --program: the one tested, with the project's library
(shims/bink) as the game uses it; it is run as it is, on arm64 or through qemu-user too. --rad: x86-64 Linux's program,
which runs RAD's code as it is with RS_NATIVE_BINK=0, and wants the game's libBink2Macx64.dylib beside the image.

A picture has to be the same to the bit, and a block of sound the same but for samples that are 1 off, whose number is
given: the two decoders' floats round in another order.

--translated: --program too with RS_NATIVE_BINK=0, for one built with RAD's library translated (arm64, RS_BUILD_BINK=1):
the sound to the bit as well. --native-too: --rad with the project's library, for the same library on another
processor: again to the bit.

Without more, every video, read whole first (--video-preload), which has no thread in it and gives the same lines each
time. --stream: as the game plays most of them, the file read ahead and the frames at the video's pace; a video whose
lines differ is then run once more on both sides, as RAD's own code loses a frame's data now and then on a PC that is
loaded, and the output says so. --every N: each Nth video of the list; --match: those with TEXT in their name.
--lines DIR keeps --rad's lines and takes them from there the next time, without --rad: made on an x86-64 PC, they are
what an arm64 PC is compared with. The lines have the sound's lengths and hashes, not its samples: from there, a block
that isn't the same to the bit is counted, not looked into.

Exit status: 0 every video the same, or skipped as something isn't here (said); 1 a difference or a failure; 2 usage.
"""
import argparse
import array
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
ARCHIVES = ("video.psarc", "etudes.psarc")
BINK = "libBink2Macx64.dylib"
SPEED = re.compile(r"^video: decoded in ([0-9.]+) s, (\d+) frames a second, the slowest frame ([0-9.]+) ms, "
                   r"by (the project's|the game's own) library$", re.M)


def videos(game):
    """(archive, entry number, name) of each video in the game's archives."""
    import psarc_extract
    out = []
    for a in ARCHIVES:
        path = os.path.join(game, a)
        if not os.path.isfile(path):
            continue
        f, block, entries, sizes = psarc_extract.read_archive(path)
        with f:
            names = psarc_extract.read_entry(f, block, sizes, entries[0]).decode().split("\n")
        out += [(path, i, n) for i, n in enumerate(names, 1) if n.endswith(".bk2")]
    return out


def extract(archive, number, dest):
    import psarc_extract
    f, block, entries, sizes = psarc_extract.read_archive(archive)
    with f, open(dest, "wb") as out:
        out.write(psarc_extract.read_entry(f, block, sizes, entries[number]))


def decode(program, image, video, home, stream, native, sound):
    """The program's lines for VIDEO (its header, each frame, the end), and its seconds; or a reason it failed. NATIVE:
    by the project's library, else by RAD's. The sound's samples go into the file SOUND."""
    cmd = [program, "--image", image, "--video", video, "--video-sound", sound] + ([] if stream else ["--video-preload"])
    env = dict(os.environ, RS_NATIVE_HOME=home, RS_LOAD_MODS="0", RS_NATIVE_BINK=str(int(native)))
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    lines = [ln for ln in r.stdout.splitlines() if ln.startswith(("video: ", "sound: ", "frame "))]
    if r.returncode or not lines or not lines[-1].startswith("video: "):
        return None, "exit %d: %s" % (r.returncode, " | ".join((r.stdout + r.stderr).strip().splitlines()[-3:]))
    m = SPEED.search(r.stderr)
    if not m or native != (m.group(4) == "the project's"):
        return None, "not decoded by %s" % ("the project's library" if native else "RAD's, " + BINK)
    return lines, float(m.group(1))


def split(lines):
    """A program's lines as (the video's header, [(frame, picture)], [(bytes of sound, its hash)]). What the two
    libraries say of a track's largest block differs, and the last line's hashes are of all of the others."""
    frames = [ln.split() for ln in lines if ln.startswith("frame ")]
    return lines[0], [(f[1], f[2]) for f in frames], [(int(f[4]), f[5]) for f in frames]


def off(want, got):
    """(how many samples differ, the most one is off by) in two files of 16-bit samples of the same length."""
    a, b = array.array("h"), array.array("h")
    for path, to in ((want, a), (got, b)):
        with open(path, "rb") as f:
            to.frombytes(f.read())
    n = most = 0
    step = 4096
    for k in range(0, len(a), step):
        x, y = a[k:k + step], b[k:k + step]
        if x != y:
            d = [abs(p - q) for p, q in zip(x, y) if p != q]
            n, most = n + len(d), max(most, max(d))
    return n, most


class Test:
    def __init__(self, a, top):
        self.a, self.top = a, top

    def wanted(self, name, path, home, sound, fresh=False):
        a = self.a
        kept = a.lines and os.path.join(a.lines, ("stream" if a.stream else "whole") + ("-native" if a.native_too else ""),
                                        name.replace("/", "_") + ".txt")
        if kept and os.path.isfile(kept) and not fresh:
            with open(kept) as f:
                return f.read().splitlines(), 0.0
        if not a.rad:
            return None, "no lines of it in %s, and no --rad" % a.lines
        lines, took = decode(a.rad, a.image, path, home, a.stream, a.native_too, sound)
        if kept and lines:
            os.makedirs(os.path.dirname(kept), exist_ok=True)
            with open(kept, "w") as f:
                f.write("\n".join(lines) + "\n")
        return lines, took

    def compare(self, want, got, sounds):
        """(what is different, or "", the samples that are 1 off, the blocks that may be)."""
        (h0, p0, s0), (h1, p1, s1) = split(want), split(got)
        if h0 != h1:
            return "%r, and %r is wanted" % (h1, h0), 0, 0
        if len(p0) != len(p1):
            return "%d frames, and %d are wanted" % (len(p1), len(p0)), 0, 0
        for a, b in zip(p0, p1):
            if a != b:
                return "another picture in frame %s" % a[0], 0, 0
        for (frame, _), a, b in zip(p0, s0, s1):
            if a[0] != b[0]:
                return "%d bytes of sound in frame %s, and %d are wanted" % (b[0], frame, a[0]), 0, 0
        blocks = sum(a != b for a, b in zip(s0, s1))
        if not blocks:
            return "", 0, 0
        if self.a.translated or self.a.native_too:
            return "another sound in %d frames" % blocks, 0, 0
        if not os.path.isfile(sounds[0]):
            return "", 0, blocks
        n, most = off(*sounds)
        return "%d samples of sound are up to %d off" % (n, most) if most > 1 else "", n, 0

    def one(self, video):
        archive, number, name = video
        d = tempfile.mkdtemp(dir=self.top)
        try:
            path, sounds = os.path.join(d, "video.bk2"), [os.path.join(d, n) for n in ("wanted.pcm", "got.pcm")]
            extract(archive, number, path)
            again, t1, n, blocks = "", 0, 0, 0
            for turn in range(2 if self.a.stream and self.a.rad else 1):
                want, t0 = self.wanted(name, path, d, sounds[0], fresh=turn > 0)
                if want is None:
                    return dict(name=name, why="what it is compared with: " + t0)
                pictures = split(want)
                found = dict(name=name, why="", frames=len(pictures[1]), bytes=sum(s for s, _ in pictures[2]), t0=t0, t1=0)
                if not self.a.program:
                    return found
                got, t1 = decode(self.a.program, self.a.image, path, d, self.a.stream, not self.a.translated, sounds[1])
                if got is None:
                    return dict(name=name, why="the program: " + t1)
                why, n, blocks = self.compare(want, got, sounds)
                if not why:
                    break
                again = " (on the second run: the first had %s)" % why
            found.update(why=why, t1=t1, off=n, blocks=blocks, note="" if why else again)
            return found
        finally:
            shutil.rmtree(d, True)


def missing(a):
    """What this has nothing to run with, or ""."""
    rads = (a.rad and not a.native_too) or a.translated
    for what, path in (("the game's image", a.image),
                       ("RAD's library", os.path.join(os.path.dirname(a.image), BINK) if rads else ""),
                       ("--rad's program", a.rad), ("the program", a.program)):
        if path and not os.path.isfile(path):
            return "%s is not at %s" % (what, path)
    if not any(os.path.isfile(os.path.join(a.game, n)) for n in ARCHIVES):
        return "there is no %s in %s" % (" or ".join(ARCHIVES), a.game or "(no game's folder given)")
    return ""


def main(argv=None):
    ap = argparse.ArgumentParser(prog="video_test.py", description=__doc__.split("\n\n")[0])
    ap.add_argument("--image", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--program", default="")
    ap.add_argument("--rad", default="")
    ap.add_argument("--translated", action="store_true")
    ap.add_argument("--native-too", action="store_true")
    ap.add_argument("--match", default="")
    ap.add_argument("--every", type=int, default=1)
    ap.add_argument("--stream", action="store_true")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--lines", default="", metavar="DIR")
    a = ap.parse_args(argv)
    if not (a.rad or a.lines) or not (a.program or a.lines):
        ap.error("--program and --rad, or --lines in the place of either")
    if a.translated and a.native_too:
        ap.error("--translated is RAD's library on both sides, --native-too the project's")
    why = missing(a)
    if why:
        print("the game's videos: not decoded: " + why)
        return 0
    a.image, a.game = os.path.abspath(a.image), os.path.abspath(a.game)
    todo = [v for v in videos(a.game) if a.match in v[2]][::a.every]
    if not todo:
        print("the game's videos: none named *%s*" % a.match)
        return 1
    whose = "the project's library's on x86-64" if a.native_too else "RAD's own"
    same = frames = sound = off_by_1 = blocks = 0
    t0 = t1 = 0.0
    with tempfile.TemporaryDirectory(prefix="video-test-") as top, \
            concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for r in pool.map(Test(a, top).one, todo):
            print("%s: %s" % (r["name"], "DIFFERS: " + r["why"] if r["why"] else
                              "%d frames the same%s" % (r["frames"], r["note"]) if a.program else "its lines kept"), flush=True)
            same += not r["why"]
            frames, sound = frames + r.get("frames", 0), sound + r.get("bytes", 0)
            t0, t1 = t0 + r.get("t0", 0), t1 + r.get("t1", 0)
            off_by_1, blocks = off_by_1 + r.get("off", 0), blocks + r.get("blocks", 0)
    print("the game's videos, %s: %d of %d %s, %d frames and %.1f MB of sound"
          % ("streamed" if a.stream else "read whole first", same, len(todo),
             "the same as " + whose if a.program else "decoded", frames, sound / 1e6))
    if off_by_1:
        print("the sound: %d samples of %d are 1 off, 1 in %d" % (off_by_1, sound / 2, sound / 2 / off_by_1))
    if blocks:
        print("the sound: as long in each frame; %d frames' not the same to the bit" % blocks)
    if t0 and t1:
        print("decoding: %s %.0f frames a second, the program's %.0f (each of %d at a time)"
              % (whose, frames / t0, frames / t1, a.jobs))
    return 0 if same == len(todo) else 1


if __name__ == "__main__":
    sys.exit(main())
