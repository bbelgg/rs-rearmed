#!/usr/bin/env python3
"""The Vorbis decoder both games share (shims/game/src/ak_vorbis.c) on the game's own sounds, sample by sample.

    python3 linux/vorbis_test.py --image IMAGE --game GAME --test VORBIS_TEST [--other VORBIS_TEST]
                                 [--songs FOLDER] [--every N] [--jobs N]

--image: the decrypted Mac game, whose tables and codebooks the decoder reads. --game: the game's folder, or RS
Re-ARMed's copy of it: every Nth sound of its archives and of the sound banks in them (--every, 400). --songs: a folder of
songs' archives (.psarc), all of them. --test: linux/test/vorbis_test.c built.

On x86-64 each sound is decoded by the game's own code too, called where it is in the image, with places moved to at
random: every sample, and what the two say of each call, has to be the same. With --other, both programs decode them and
their sums are compared: another processor's program against x86-64's (either may run through qemu-user).

The sounds are the player's, read from their archives and deleted after. Exit status: 0 the same, or skipped as something
isn't here (said); 1 a difference or a failure.
"""
import argparse
import concurrent.futures
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
ARCHIVES = ("audio.psarc", "etudes.psarc", "gears.psarc", "session.psarc", "songs.psarc")


def in_bank(data):
    """The sounds in a sound bank (.bnk): its DIDX says where each is in its DATA."""
    parts, at = {}, 0
    while at + 8 <= len(data):
        name, size = struct.unpack_from("<4sI", data, at)
        parts[name] = data[at + 8:at + 8 + size]
        at += 8 + size
    index, sounds = parts.get(b"DIDX", b""), parts.get(b"DATA", b"")
    for i in range(0, len(index) - 11, 12):
        _, start, size = struct.unpack_from("<III", index, i)
        yield sounds[start:start + size]


def sounds(archives):
    import psarc_extract
    for path in archives:
        try:
            f, block, entries, sizes = psarc_extract.read_archive(path)
        except Exception as e:  # (one that can't be read is said, and the rest go on)
            print("%s: not read: %s" % (os.path.basename(path), e))
            continue
        with f:
            names = psarc_extract.read_entry(f, block, sizes, entries[0]).decode("utf-8", "replace").split("\n")
            for name, entry in zip(names, entries[1:]):
                if name.endswith(".wem"):
                    yield psarc_extract.read_entry(f, block, sizes, entry)
                elif name.endswith(".bnk"):
                    yield from in_bank(psarc_extract.read_entry(f, block, sizes, entry))


def vorbis(data):
    at = 12
    while at + 10 <= len(data):
        name, size, tag = struct.unpack_from("<4sIH", data, at)
        if name == b"fmt ":
            return tag == 0xffff
        at += 8 + size + (size & 1)
    return False


def run(program, how, image, files):
    r = subprocess.run([program, how, image] + files, capture_output=True, text=True)
    return r.returncode, r.stdout.strip().split("\n"), r.stderr.strip()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--image", required=True)
    ap.add_argument("--game", required=True)
    ap.add_argument("--test", required=True)
    ap.add_argument("--other")
    ap.add_argument("--songs")
    ap.add_argument("--every", type=int, default=400)
    ap.add_argument("--jobs", type=int, default=2)
    o = ap.parse_args()
    archives = [os.path.join(o.game, a) for a in ARCHIVES if os.path.isfile(os.path.join(o.game, a))]
    songs = sorted(os.path.join(o.songs, n) for n in os.listdir(o.songs) if n.endswith(".psarc")) if o.songs else []
    if not os.path.isfile(o.image) or not archives + songs:
        print("Vorbis: no image, or no archive of the game: skipped")
        return 0
    os.environ.setdefault("RS_PSARC_KEY_IMAGE", o.image)

    def batch(files):
        if not o.other:
            code, lines, err = run(o.test, "compare", o.image, files)
            bad = code or err
        else:
            (code, lines, err), (code2, lines2, err2) = (run(p, "hash", o.image, files) for p in (o.test, o.other))
            bad = code or code2 or err or err2 or lines != lines2
            lines = [a + " | " + b for a, b in zip(lines, lines2) if a != b] + \
                    ["Vorbis: %d sounds with one sum each from both" % sum(a == b for a, b in zip(lines, lines2))]
        for f in files:
            os.remove(f)
        return bad, lines, err

    failed = False
    with tempfile.TemporaryDirectory(prefix="vorbis-") as tmp, concurrent.futures.ThreadPoolExecutor(o.jobs) as pool:
        waiting, files, k = [], [], 0

        def drain(least):
            nonlocal failed
            while len(waiting) > least:
                bad, lines, err = waiting.pop(0).result()
                failed |= bool(bad)
                print("\n".join(lines[-1:] if not bad else lines + [err]), flush=True)

        def add(data):
            nonlocal files
            files.append(os.path.join(tmp, "%d.wem" % k))
            with open(files[-1], "wb") as f:
                f.write(data)
            if len(files) >= 40:
                waiting.append(pool.submit(batch, files))
                files = []
                drain(o.jobs)

        for data in sounds(archives):
            if vorbis(data):
                if k % o.every == 0:
                    add(data)
                k += 1
        for data in sounds(songs):
            if vorbis(data):
                add(data)
                k += 1
        if files:
            waiting.append(pool.submit(batch, files))
        drain(0)
    print("Vorbis: %s" % ("NOT the same" if failed else "the same"))
    return failed


if __name__ == "__main__":
    sys.exit(main())
