#!/usr/bin/env python3
"""What the build scripts download (the sources of libpng and libjpeg-turbo, zlib-ng, FFmpeg and Wine): a file that
isn't the one expected is refused and not kept, so that the next run asks for it again, and so is one that an earlier
run left.

A stand-in for curl writes a short page and says that it went well: no network, and nothing is compiled. Each script
ends at its download or, where the page is made the file it expects, as it unpacks that.

    python3 linux/test_downloads.py
"""
import hashlib
import os
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PAGE = b"<html>This is not the file.</html>\n"
CURL = """#!/bin/sh
while [ $# -gt 0 ]; do
    case $1 in
    -o) out=$2; shift ;;
    http*) url=$1 ;;
    esac
    shift
done
echo "$url" >> "$ASKED"
printf '<html>This is not the file.</html>\\n' > "$out"
"""
# the script, and what follows the folder it works in
SCRIPTS = (("linux/pictures/build-pictures.sh", ("zlib",)), ("linux/zlib/build-zlib-ng.sh", ()),
           ("shims/bink/build-ffmpeg.sh", ("linux-x86_64",)), ("win-x86/crt/wine/build.sh", ()))


def needed(script):
    """The program SCRIPT reads a sum with is here (macOS has shasum always, sha256sum in newer versions)."""
    return shutil.which("sha256sum") or ("shims/bink" in script and shutil.which("shasum"))


class TestDownloads(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="rs-downloads-")
        self.addCleanup(shutil.rmtree, self.tmp)
        os.mkdir(os.path.join(self.tmp, "bin"))
        curl = os.path.join(self.tmp, "bin", "curl")
        with open(curl, "w") as f:
            f.write(CURL)
        os.chmod(curl, 0o755)

    def run_script(self, path, out, more):
        """PATH run for the folder OUT: how it ended, and what it asked curl for."""
        asked = os.path.join(self.tmp, "asked")
        open(asked, "w").close()
        env = dict(os.environ, ASKED=asked, PATH=os.path.join(self.tmp, "bin") + os.pathsep + os.environ["PATH"])
        os.makedirs(os.path.join(self.tmp, "zlib"), exist_ok=True)
        r = subprocess.run([path, out, *(os.path.join(self.tmp, "zlib") if m == "zlib" else m for m in more)], env=env,
                           cwd=self.tmp, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True, timeout=60)
        with open(asked) as f:
            return r, f.read().split()

    @staticmethod
    def downloads(out):
        """The archives under OUT, and what is left of one."""
        return [os.path.join(d, n) for d, _, names in os.walk(out) for n in names if re.search(r"\.tar\.[gx]z", n)]

    def test_a_wrong_answer_is_not_kept(self):
        for script, more in SCRIPTS:
            with self.subTest(script):
                if not needed(script):
                    self.skipTest("no sha256sum")
                out = os.path.join(self.tmp, os.path.basename(script) + ".out")
                for _ in range(2):  # (and so the second run asks again)
                    r, asked = self.run_script(os.path.join(ROOT, script), out, more)
                    self.assertNotEqual(r.returncode, 0, r.stdout)
                    self.assertEqual(len(asked), 1, r.stdout)
                    self.assertIn(asked[0] + " is not the file expected", r.stdout)
                    self.assertIn(hashlib.sha256(PAGE).hexdigest(), r.stdout)
                    self.assertEqual(self.downloads(out), [])

    def page_is_right(self, script):
        """A copy of SCRIPT that expects the page, so that it gets as far as unpacking that."""
        copy = os.path.join(self.tmp, os.path.basename(script))
        with open(os.path.join(ROOT, script)) as f:
            text, n = re.subn(r"\b[0-9a-f]{64}\b", hashlib.sha256(PAGE).hexdigest(), f.read())
        self.assertGreater(n, 0)
        with open(copy, "w") as f:
            f.write(text)
        os.chmod(copy, 0o755)
        return copy

    def test_a_wrong_file_there_is_fetched_again_and_the_right_one_is_not(self):
        for script, more in SCRIPTS:
            with self.subTest(script):
                if not needed(script):
                    self.skipTest("no sha256sum")
                copy = self.page_is_right(script)
                out = copy + ".out"
                r, asked = self.run_script(copy, out, more)
                self.assertEqual(len(asked), 1, r.stdout)
                self.assertNotIn("is not the file expected", r.stdout)
                there = self.downloads(out)
                self.assertEqual(len(there), 1, there)
                self.assertFalse(there[0].endswith(".part"))
                self.assertEqual(self.run_script(copy, out, more)[1], [])  # it is there
                with open(there[0], "w") as f:
                    f.write("damaged since")
                r, asked = self.run_script(copy, out, more)
                self.assertEqual(len(asked), 1, r.stdout)
                with open(there[0], "rb") as f:
                    self.assertEqual(f.read(), PAGE)

    def test_an_ffmpeg_made_before_the_script_changed_is_as_new_as_it_after_a_run(self):
        """Or make and ninja, for which the library depends on the script, would run it again at every build."""
        script = "shims/bink/build-ffmpeg.sh"
        if not needed(script):
            self.skipTest("no sha256sum")
        copy = self.page_is_right(script)
        made = os.path.join(copy + ".out", "linux-x86_64")
        lib, stamp = os.path.join(made, "lib", "libavcodec.a"), os.path.join(made, ".stamp")
        os.makedirs(os.path.dirname(lib))
        for path in (lib, stamp):
            open(path, "w").close()
            os.utime(path, (1e9, 1e9))
        for _ in range(2):
            r, _ = self.run_script(copy, copy + ".out", ("linux-x86_64",))
            self.assertEqual(r.returncode, 0, r.stdout)
            self.assertIn("up to date", r.stdout)
            self.assertGreaterEqual(os.stat(lib).st_mtime, os.stat(copy).st_mtime)
            self.assertEqual(os.stat(stamp).st_mtime, 1e9)  # (it was not made again)


if __name__ == "__main__":
    unittest.main()
