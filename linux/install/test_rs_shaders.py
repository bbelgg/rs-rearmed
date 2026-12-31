#!/usr/bin/env python3
"""linux/install/rs_shaders.py: the games' shaders for the Vulkan renderer, with the steps that read a game's files made
up; and the list of pipelines built into the renderer (shims/opengl/src/vk/known_pipelines.tsv) with what adds to it,
linux/record_pipelines.py. No game bytes are here. Runs on any machine.

    python3 linux/install/test_rs_shaders.py
"""
import os
import re
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..")]
import record_pipelines  # noqa: E402
import rs_shaders  # noqa: E402


def write(path, data=b""):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    return path


class Case(unittest.TestCase):
    def setUp(self):
        t = tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.home, self.host = os.path.join(t.name, "home"), os.path.join(t.name, "host")
        self.image = write(os.path.join(t.name, "image"), b"an image")
        self.game = os.path.dirname(write(os.path.join(t.name, "game", "static.psarc"), b"an archive"))
        for p in rs_shaders.PROGRAMS.values():
            write(os.path.join(self.host, p), b"a program")
        self.lib = write(os.path.join(self.host, rs_shaders.VULKAN))
        write(os.path.join(self.home, "renderer"), b"vulkan\n")
        self.n, self.calls, self.said = 60, 0, 0

        def sources(edition, image, game, host, work):
            self.calls += 1
            return [(b"v" if i % 2 else b"f", write(os.path.join(work, "%d" % i), b"void main() { %d; }\n" % i + b"x" * (i % 9)))
                    for i in range(self.n)]
        p = mock.patch.object(rs_shaders, "sources", sources)
        p.start()
        self.addCleanup(p.stop)
        self.out = os.path.join(self.home, "cache", "vulkan", rs_shaders.FILE)

    def start(self, edition="mac", **env):
        def say():
            self.said += 1
        return rs_shaders.before_start(env, self.home, edition, self.image, self.game, self.host, say)


class Shaders(Case):
    def test_once_and_again_when_something_changed(self):
        self.assertIn("60 shaders", self.start())
        self.assertIsNone(self.start())
        self.assertEqual((self.calls, self.said), (1, 1))
        write(self.image, b"another version's image")
        self.assertIn("60 shaders", self.start())
        write(os.path.join(self.host, "cg_corpus_load"), b"another program")
        self.assertIn("60 shaders", self.start())
        os.unlink(self.out)
        self.assertIn("60 shaders", self.start())
        self.assertIsNone(self.start())
        self.assertEqual(self.calls, 4)

    def test_only_with_vulkan(self):
        for env in ({"RS_GL_BACKEND": "gl"}, {"RS_METAL_CACHE": "0"}):
            self.assertIsNone(self.start(**env))
        write(os.path.join(self.home, "renderer"), b"opengl\n")
        self.assertIsNone(self.start())
        os.unlink(os.path.join(self.home, "renderer"))
        self.assertIsNone(self.start())
        self.assertIn("60 shaders", self.start(RS_GL_BACKEND="vulkan"))
        os.unlink(self.lib)
        os.unlink(self.out)
        self.assertIsNone(self.start(RS_GL_BACKEND="vulkan"))
        self.assertEqual(self.calls, 1)

    def test_a_start_never_fails(self):
        self.n = 7  # (a file of another version of the game: it holds something else)
        self.assertIn("only 7 shaders", self.start())
        self.assertFalse(os.path.exists(self.out))
        self.n = 60
        self.assertIn("60 shaders", self.start())
        os.unlink(self.image)
        self.assertIn("were not taken", self.start())
        self.assertTrue(os.path.exists(self.out))

    def test_a_damaged_stamp_is_made_again(self):
        self.start()
        write(os.path.join(os.path.dirname(self.out), rs_shaders.STAMP), b"\xff\xfe\x80")
        self.assertIn("60 shaders", self.start())
        self.assertIsNone(self.start())

    def test_where(self):
        other = os.path.join(self.home, "elsewhere")
        self.assertIn("60 shaders", self.start("learn-play", RS_METAL_CACHE_DIR=other))
        self.assertEqual(sorted(os.listdir(other)), [rs_shaders.FILE, rs_shaders.STAMP])

    def test_the_file(self):
        self.start()
        with open(self.out, "rb") as f:
            b = f.read()
        self.assertTrue(b.startswith(rs_shaders.HEAD))
        # (the renderer's reader, vk_ready.c rsm_glsl_open, goes by the same lengths)
        self.assertEqual(len(record_pipelines.shaders(self.out)), 60)
        self.assertEqual(len(re.findall(rb"^[vf] \d+$", b, re.M)), 60)

    def test_what_the_steps_need_is_in_the_repository(self):
        for parts in rs_shaders.PARTS.values():
            for p in parts:
                self.assertTrue(os.path.isfile(os.path.join(rs_shaders.root(), p)), p)


LINE = re.compile(r"[0-9a-f]{16} [0-9a-f]{16} \d+ \d+ \d+(,\d+){6} \d+ \d+ \d+ \d+ [01] [0-9a-f]+( \d+/\d+)*$")


class Pipelines(unittest.TestCase):
    def test_the_hash(self):
        # (what shims/opengl/src/rs_hash.h gives, compiled)
        for text, want in ((b"", 0x14650fb067f80c33), (b"abc", 0xe1680151ecd09fac),
                           (b"void main() { gl_FragColor = vec4(1.0); }\n", 0xeaadb91beaa91ccc)):
            self.assertEqual(record_pipelines.rs_hash(text), want)

    def test_the_list(self):
        with open(record_pipelines.LIST) as f:
            text = f.read()
        self.assertTrue(text.startswith(record_pipelines.HEADER))
        lines = text[len(record_pipelines.HEADER):].splitlines()
        self.assertEqual(len(set(lines)), len(lines))
        for l in lines:
            self.assertRegex(l, LINE)

    def test_adding(self):
        with tempfile.TemporaryDirectory() as t:
            a, b = "a" * 16, "b" * 16
            state = " 3 1 0,0,0,0,0,0,0 15 7 44 1 0 0 3/12"
            run = write(os.path.join(t, "pipelines.txt"), ("RSVKPIPE1 0\n%s %s %s %s%s\n%s %s %s %s%s\n" % (
                b, b, a, b, state, b, b, b, b, state)).encode())
            glsl = write(os.path.join(t, "shaders.glsl"), b"RSVKGLSL1\nv 1\nx\n")
            out = os.path.join(t, "list")
            for argv, n in (([run], 2), ([run], 2), (["--shaders", glsl, run], 2)):
                with mock.patch.object(sys, "argv", ["record_pipelines.py", "--list", out] + argv), mock.patch("builtins.print"):
                    record_pipelines.main()
                with open(out) as f:
                    self.assertEqual(f.read(), record_pipelines.HEADER + "%s %s%s\n%s %s%s\n" % (a, b, state, b, b, state))
                self.assertEqual(n, 2)


if __name__ == "__main__":
    unittest.main()
