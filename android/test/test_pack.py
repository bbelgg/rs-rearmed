#!/usr/bin/env python3
"""android/pack_files.py, with made-up files: every file once and whole, the build's own in the last pack alone, the two
that make the game startable last of all, each game's named as its own, and nothing the game writes for itself. check.sh
runs it."""
import hashlib
import json
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import pack_files  # noqa: E402


class Pack(unittest.TestCase):
    edition, name = "lp", "learn-play"
    more = {"Rocksmith2014.exe": 9}  # (what stays behind)

    def test_packs(self):
        with tempfile.TemporaryDirectory() as t:
            home, build, out = (os.path.join(t, x) for x in ("home", "build", "out"))
            made = {"home/game/a.psarc": 900, "home/game/b.psarc": 500, "home/game/c/d.psarc": 400, "home/game/empty": 0,
                    "home/game/static.psarc.rearmed": 10, "home/game/.rearmed/manifest.json": 5, "home/game/dlc/song.psarc": 7,
                    "home/game/Tmp/x": 1, "home/game/Profile_AutoBackups/1/save": 4, "home/game/RSMods.ini.old": 2, "home/game/rearmed-mods/m": 2,
                    "home/game/c/Tmp": 6, "home/steam/crd": 3, "home/settings.env": 3,
                    "build/out/files/lib/libgame.so": 300, "build/out/files/image/x.dll": 20,
                    **{"home/game/" + n: size for n, size in self.more.items()}}
            for n, size in made.items():
                p = os.path.join(t, n)
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, "wb") as f:
                    f.write(os.urandom(size))
            with open(os.path.join(build, "out/files/lib/libgame.so.id"), "w") as f:
                f.write("SUM\nAPP\n")
            pack_files.main(["--edition", self.edition, "--home", home, "--build", build, "--most", "0.000001", out])
            seen, names = {}, sorted(os.listdir(out))
            self.assertEqual(names, ["%s-part-%d-of-3.rsfiles" % (self.name, n) for n in (1, 2, 3)])
            for n, name in enumerate(names):
                with open(os.path.join(out, name), "rb") as f:
                    self.assertEqual(f.readline(), pack_files.MAGIC)
                    h = json.loads(f.readline())
                    self.assertEqual((h["edition"], h["app"], h["pack"], h["of"]), (self.edition, "APP", n + 1, 3))
                    mine = [x for x in h["files"] if x["pack"] == n + 1]
                    for x in mine:
                        self.assertEqual(hashlib.sha256(f.read(x["size"])).hexdigest(), x["sha256"], x["path"])
                        self.assertNotIn(x["path"], seen)
                        seen[x["path"]] = n + 1
                    self.assertEqual(f.read(), b"")
            self.assertEqual([x["path"] for x in mine], ["image/x.dll", "lib/libgame.so", "lib/libgame.so.id", "game/.rearmed/manifest.json"])
            self.assertEqual(set(seen), {"game/a.psarc", "game/b.psarc", "game/c/d.psarc", "game/c/Tmp", "game/empty", "game/static.psarc.rearmed",
                                         "game/.rearmed/manifest.json", "image/x.dll", "lib/libgame.so", "lib/libgame.so.id"})


class Mac(Pack):
    """The Mac game's, whose Rocksmith.ini on the device is the device's own."""
    edition, name = "mac", "mac"
    more = {"Rocksmith2014.app/Contents/MacOS/Rocksmith2014": 9, "Rocksmith2014.app.bak/x": 1, "Rocksmith2014.orig": 1, "Rocksmith.ini": 8}


if __name__ == "__main__":
    unittest.main()
