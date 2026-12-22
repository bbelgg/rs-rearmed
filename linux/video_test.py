#!/usr/bin/env python3
"""The game's own videos decoded by the arm64 program and by RAD's own code, frame by frame and block of sound by block
of sound (rs-rearmed --video, linux/src/video.c): what shows that the translation of the game's Bink library
(tools/ws7/recomp/library) decodes as the library does. The videos are the player's, read from their game's archives
and deleted after; nothing of them is kept but numbers.

    python3 linux/video_test.py --image IMAGE --game GAME --native PROGRAM --translated PROGRAM
                                [--match TEXT] [--every N] [--stream] [--jobs N] [--lines DIR]

--image: the decrypted game, with libBink2Macx64.dylib beside it. --game: the game's folder or RS Re-ARMed's copy of it
(etudes.psarc has the lessons' videos, video.psarc the first run's and the credits'). --native: x86-64 Linux's program,
which runs RAD's code as it is (build/linux/rs-rearmed). --translated: the program the Mac game's arm64 build made
(WORK/out/rs-rearmed), run as it is on arm64 or through qemu-user.

Without more, every video, read whole first (--video-preload), which has no thread in it and gives the same lines each
time. --stream: as the game plays most of them, a thread of the library's reading ahead and the frames at the video's
pace; a video whose lines differ is then run once more on both sides, as RAD's own code loses a frame's data now and
then on a PC that is loaded, and the output says so. --every N: each Nth video of the list; --match: those with TEXT in their
name. --lines DIR keeps the native program's lines and takes them from there the next time, without --native: made on an
x86-64 PC, they are what an arm64 PC is compared with.

Exit status: 0 every video the same, or skipped as something isn't here (said); 1 a difference or a failure; 2 usage.
"""
import argparse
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
SPEED = re.compile(r"^video: decoded in ([0-9.]+) s, (\d+) frames a second, the slowest frame ([0-9.]+) ms$", re.M)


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


def decode(program, image, video, home, stream):
    """The program's lines for VIDEO (its header, each frame, the end), and its seconds; or a reason it failed."""
    cmd = [program, "--image", image, "--video", video] + ([] if stream else ["--video-preload"])
    env = dict(os.environ, RS_NATIVE_HOME=home, RS_LOAD_MODS="0")
    r = subprocess.run(cmd, capture_output=True, text=True, env=env)
    lines = [ln for ln in r.stdout.splitlines() if ln.startswith(("video: ", "sound: ", "frame "))]
    if r.returncode or not lines or not lines[-1].startswith("video: "):
        return None, "exit %d: %s" % (r.returncode, " | ".join((r.stdout + r.stderr).strip().splitlines()[-3:]))
    m = SPEED.search(r.stderr)
    return lines, float(m.group(1)) if m else 0.0


def counts(lines):
    """(frames, bytes of sound) of a program's lines."""
    sounds = [int(ln.split()[4]) for ln in lines if ln.startswith("frame ")]
    return len(sounds), sum(sounds)


def difference(want, got):
    """Where two programs' lines part; "" where they don't."""
    for a, b in zip(want, got):
        if a != b:
            return "%r, and RAD's code has %r" % (b, a)
    return "" if len(want) == len(got) else "%d lines, and RAD's code has %d" % (len(got), len(want))


class Test:
    def __init__(self, a, top):
        self.a, self.top = a, top

    def native(self, name, path, home, fresh=False):
        kept = self.a.lines and os.path.join(self.a.lines, ("stream" if self.a.stream else "whole"),
                                             name.replace("/", "_") + ".txt")
        if kept and os.path.isfile(kept) and not fresh:
            with open(kept) as f:
                return f.read().splitlines(), 0.0
        if not self.a.native:
            return None, "no lines of RAD's code in %s, and no --native" % self.a.lines
        lines, took = decode(self.a.native, self.a.image, path, home, self.a.stream)
        if kept and lines:
            os.makedirs(os.path.dirname(kept), exist_ok=True)
            with open(kept, "w") as f:
                f.write("\n".join(lines) + "\n")
        return lines, took

    def one(self, video):
        archive, number, name = video
        d = tempfile.mkdtemp(dir=self.top)
        try:
            path = os.path.join(d, "video.bk2")
            extract(archive, number, path)
            again = ""
            for turn in range(2 if self.a.stream and self.a.native else 1):
                want, t0 = self.native(name, path, d, fresh=turn > 0)
                if want is None:
                    return name, "RAD's code: " + t0, 0, 0, 0, 0, ""
                if not self.a.translated:
                    return name, "", *counts(want), t0, 0, ""
                got, t1 = decode(self.a.translated, self.a.image, path, d, self.a.stream)
                if got is None:
                    return name, "the translation: " + t1, 0, 0, 0, 0, ""
                why = difference(want, got)
                if not why:
                    break
                again = " (on the second run: the first had %s)" % why
            return name, why, *counts(got), t0, t1, "" if why else again
        finally:
            shutil.rmtree(d, True)


def missing(a):
    """What this has nothing to run with, or ""."""
    for what, path in (("the game's image", a.image), ("RAD's library", os.path.join(os.path.dirname(a.image), BINK)),
                       ("RAD's code's program", a.native), ("the translated program", a.translated)):
        if path and not os.path.isfile(path):
            return "%s is not at %s" % (what, path)
    if not any(os.path.isfile(os.path.join(a.game, n)) for n in ARCHIVES):
        return "there is no %s in %s" % (" or ".join(ARCHIVES), a.game or "(no game's folder given)")
    return ""


def main(argv=None):
    ap = argparse.ArgumentParser(prog="video_test.py", description=__doc__.split("\n\n")[0])
    ap.add_argument("--image", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--native", default="")
    ap.add_argument("--translated", default="")
    ap.add_argument("--match", default="")
    ap.add_argument("--every", type=int, default=1)
    ap.add_argument("--stream", action="store_true")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 1)
    ap.add_argument("--lines", default="", metavar="DIR")
    a = ap.parse_args(argv)
    if not (a.native or a.lines) or not (a.translated or a.lines):
        ap.error("--native and --translated, or --lines in the place of either")
    why = missing(a)
    if why:
        print("the game's videos: not decoded: " + why)
        return 0
    a.image, a.game = os.path.abspath(a.image), os.path.abspath(a.game)
    todo = [v for v in videos(a.game) if a.match in v[2]][::a.every]
    if not todo:
        print("the game's videos: none named *%s*" % a.match)
        return 1
    same = frames = sound = 0
    native = translated = 0.0
    with tempfile.TemporaryDirectory(prefix="video-test-") as top, \
            concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        for name, why, n, bytes_, t0, t1, note in pool.map(Test(a, top).one, todo):
            print("%s: %s" % (name, "DIFFERS: " + why if why else "%d frames the same%s" % (n, note) if a.translated
                              else "RAD's lines kept"), flush=True)
            same += not why
            frames, sound, native, translated = frames + n, sound + bytes_, native + t0, translated + t1
    print("the game's videos, %s: %d of %d %s, %d frames and %.1f MB of sound"
          % ("streamed" if a.stream else "read whole first", same, len(todo),
             "the same as RAD's own code" if a.translated else "decoded by RAD's own code", frames, sound / 1e6))
    if native and translated:
        print("decoding: RAD's code %.0f frames a second, the translation %.0f (each of %d at a time)"
              % (frames / native, frames / translated, a.jobs))
    return 0 if same == len(todo) else 1


if __name__ == "__main__":
    sys.exit(main())
