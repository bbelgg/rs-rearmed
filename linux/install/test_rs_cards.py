#!/usr/bin/env python3
"""linux/install/rs_cards.py: the PC's graphics cards, and a start on the one the player chose, with made-up cards.

    python3 linux/install/test_rs_cards.py
"""
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import rs_cards  # noqa: E402

AMD = {"id": "1002:67b1", "at": "0000:03:00.0", "driver": "amdgpu", "node": "/dev/dri/renderD128"}
NVIDIA = {"id": "10de:1e07", "at": "0000:65:00.0", "driver": "nvidia", "node": "/dev/dri/renderD129"}
SECOND = dict(NVIDIA, at="0000:b3:00.0", node="/dev/dri/renderD130")
IDS = """# a comment
1002  Advanced Micro Devices, Inc. [AMD/ATI]
\t67b1  Hawaii PRO [Radeon R9 290/390]
\t\t1043 04d9  A board's own
10de  NVIDIA Corporation
\t1e07  TU102 [GeForce RTX 2080 Ti Rev. A]
\t2230  A card with no brackets
1a03  ASPEED Technology, Inc.
\t1e07  Another maker's
"""


def named(card):
    return {"1002:67b1": "AMD Radeon R9 390", "10de:1e07": "NVIDIA GeForce RTX 2080 Ti"}.get(card[:9], card)


class Folder(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = tmp.name

    def write(self, path, text):
        path = os.path.join(self.dir, path)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return path


class Cards(Folder):
    def device(self, at, node, vendor, number, kind, driver):
        for what, text in (("vendor", vendor), ("device", number), ("class", kind)):
            self.write("devices/%s/%s" % (at, what), text + "\n")
        os.makedirs(os.path.join(self.dir, "drivers", driver), exist_ok=True)
        os.symlink(os.path.join(self.dir, "drivers", driver), os.path.join(self.dir, "devices", at, "driver"))
        os.makedirs(os.path.join(self.dir, "class", "drm", node))
        os.symlink(os.path.join(self.dir, "devices", at), os.path.join(self.dir, "class", "drm", node, "device"))

    def test_those_a_game_can_draw_on(self):
        self.device("0000:65:00.0", "renderD129", "0x10de", "0x1e07", "0x030000", "nvidia")
        self.device("0000:03:00.0", "renderD128", "0x1002", "0x67b1", "0x030000", "amdgpu")
        self.device("0000:04:00.0", "card2", "0x1a03", "0x2000", "0x030000", "ast")         # a server's: it draws nothing
        self.device("0000:05:00.0", "renderD131", "0x1e60", "0x2864", "0x120000", "hailo")  # no graphics card
        self.device("soc:gpu", "renderD132", "", "", "", "v3d")                             # not on PCI
        self.assertEqual(rs_cards.cards(self.dir), [AMD, NVIDIA])

    def test_none(self):
        self.assertEqual(rs_cards.cards(os.path.join(self.dir, "none")), [])

    def test_the_names(self):
        ids = (os.path.join(self.dir, "none"), self.write("pci.ids", IDS))
        for card, is_named in (("10de:1e07", "NVIDIA GeForce RTX 2080 Ti"), ("10de:1e07@0000:65:00.0", "NVIDIA GeForce RTX 2080 Ti"),
                               ("1002:67b1", "AMD Radeon R9 290/390"), ("10de:2230", "NVIDIA A card with no brackets"),
                               ("10de:ffff", "NVIDIA graphics (10de:ffff)"), ("ffff:0001", "ffff:0001")):
            self.assertEqual(rs_cards.name(card, ids), is_named)
        self.assertEqual(rs_cards.name("10de:1e07", ()), "NVIDIA graphics (10de:1e07)")


class Choice(unittest.TestCase):
    def test_the_pages_list(self):
        def titles(value, found):
            return rs_cards.choices(value, found, named)
        both = [("AMD Radeon R9 390", "1002:67b1"), ("NVIDIA GeForce RTX 2080 Ti", "10de:1e07")]
        self.assertEqual(titles("", [AMD, NVIDIA]), both)
        self.assertEqual(titles("10de:1e07", [AMD, NVIDIA]), both)
        self.assertEqual(titles("10de:1e07", [AMD]), [both[0], ("NVIDIA GeForce RTX 2080 Ti (not found)", "10de:1e07")])
        self.assertEqual(titles("mine", [AMD]), [both[0], ("mine (not found)", "mine")])
        # two alike by their places, and one that has moved is the choice still, once in the list
        self.assertEqual([v for _, v in titles("", [NVIDIA, SECOND])], ["10de:1e07@0000:65:00.0", "10de:1e07@0000:b3:00.0"])
        self.assertIn("0000:b3:00.0", titles("", [NVIDIA, SECOND])[1][0])
        self.assertEqual(titles("10de:1e07@0000:b3:00.0", [AMD, NVIDIA])[1:], [(both[1][0], "10de:1e07@0000:b3:00.0")])

    def test_the_card_a_value_names(self):
        for value, card in (("10de:1e07", NVIDIA), ("10de:1e07@0000:b3:00.0", SECOND), ("10de:1e07@0000:01:00.0", NVIDIA),
                            ("1002:67b1", AMD), ("8086:5912", None), ("auto", None), ("", None), (None, None)):
            self.assertIs(rs_cards.find(value, [AMD, NVIDIA, SECOND]), card, value)


class Start(Folder):
    def start(self, env, found=(AMD, NVIDIA), works=True, value=None):
        self.tried, notes = [], []

        def starts(trial):
            self.tried.append(trial)
            return works
        rs_cards.before_start(env, notes, value, list(found), starts, named)
        return notes

    def test_automatic_changes_nothing(self):
        for value in ("", "auto"):
            env = {"RS_GRAPHICS_CARD": value, "DRI_PRIME": "1"}
            self.assertEqual(self.start(env), [])
            self.assertEqual((env, self.tried), ({"RS_GRAPHICS_CARD": value, "DRI_PRIME": "1"}, []))

    def test_nvidias(self):
        env = {"HOME": "/h", "DRI_PRIME": "1"}  # (as a desktop's own hint may have it)
        notes = self.start(env, value="10de:1e07")
        self.assertEqual(env, {"HOME": "/h", "RS_GRAPHICS_CARD": "10de:1e07", "__NV_PRIME_RENDER_OFFLOAD": "1",
                               "__NV_PRIME_RENDER_OFFLOAD_PROVIDER": "/dev/dri/renderD129"})
        self.assertEqual(self.tried, [env])  # what was tried is what the game gets
        self.assertEqual(notes, ["[graphics] the graphics card chosen: NVIDIA GeForce RTX 2080 Ti, at 0000:65:00.0 "
                                 "(RS_GRAPHICS_CARD=10de:1e07)"])

    def test_one_of_two_alike(self):
        for value, card in (("10de:1e07@0000:b3:00.0", SECOND), ("10de:1e07", NVIDIA)):
            env = {}
            self.start(env, [NVIDIA, SECOND], value=value)
            self.assertEqual((env["RS_GRAPHICS_CARD"], env["__NV_PRIME_RENDER_OFFLOAD_PROVIDER"]),
                             ("10de:1e07@" + card["at"], card["node"]))

    def test_mesas_with_a_desktops_hint_for_the_other(self):
        env = {"__NV_PRIME_RENDER_OFFLOAD": "1", "__VK_LAYER_NV_optimus": "NVIDIA_only", "__GLX_VENDOR_LIBRARY_NAME": "nvidia",
               "__EGL_VENDOR_LIBRARY_FILENAMES": "/a/system's/own.json"}
        self.start(env, value="1002:67b1")
        self.assertEqual(env, {"RS_GRAPHICS_CARD": "1002:67b1", "DRI_PRIME": "pci-0000_03_00_0",
                               "__EGL_VENDOR_LIBRARY_FILENAMES": "/a/system's/own.json"})

    def test_mesas_driver_alone_where_there_is_another(self):
        mesa = self.write("egl/50_mesa.json", "{}")
        folders = (os.path.join(self.dir, "none"), os.path.join(self.dir, "egl"))
        self.assertEqual(rs_cards.opengl_environment(AMD, folders), {"DRI_PRIME": "pci-0000_03_00_0"})
        self.write("egl/10_nvidia.json", "{}")
        self.assertEqual(rs_cards.opengl_environment(AMD, folders)["__EGL_VENDOR_LIBRARY_FILENAMES"], mesa)
        self.assertNotIn("__EGL_VENDOR_LIBRARY_FILENAMES", rs_cards.opengl_environment(NVIDIA, folders))

    def test_the_environments_goes_before_the_pages(self):
        env = {"RS_GRAPHICS_CARD": "1002:67b1"}
        self.start(env, value="10de:1e07")
        self.assertEqual(env["RS_GRAPHICS_CARD"], "1002:67b1")
        env = {"RS_GRAPHICS_CARD": "auto"}
        self.assertEqual((self.start(env, value="10de:1e07"), env), ([], {"RS_GRAPHICS_CARD": "auto"}))

    def test_a_card_that_is_gone_is_no_choice(self):
        env = {}
        notes = self.start(env, [AMD], value="10de:1e07")
        self.assertEqual((env, self.tried), ({"RS_GRAPHICS_CARD": "auto"}, []))  # (over Learn & Play's own options.env)
        self.assertIn("NVIDIA GeForce RTX 2080 Ti, isn't in this PC now", notes[0])
        env = {}
        self.assertIn("isn't in this PC", self.start(env, value="nonsense")[0])
        self.assertEqual(env, {"RS_GRAPHICS_CARD": "auto"})

    def test_opengl_that_doesnt_start_chooses_for_itself(self):
        env = {"DRI_PRIME": "1", "__VK_LAYER_NV_optimus": "NVIDIA_only"}
        notes = self.start(env, works=False, value="10de:1e07")
        self.assertEqual(env, {"DRI_PRIME": "1", "RS_GRAPHICS_CARD": "10de:1e07"})  # (Vulkan still has it)
        self.assertIn("OpenGL doesn't start on it", notes[1])

    def test_the_try(self):
        asked = []

        def run(argv, **kw):
            asked.append((argv[2:], kw["env"]))
            if kw["env"].get("hangs"):
                raise subprocess.TimeoutExpired(argv, kw["timeout"])
            return subprocess.CompletedProcess(argv, -11 if kw["env"].get("crashes") else 0)
        self.assertTrue(rs_cards.opengl_starts({"a": "1"}, run))
        self.assertEqual(asked[0], ([os.path.join(HERE, "rs_cards.py"), "--try-opengl"], {"a": "1"}))
        self.assertFalse(rs_cards.opengl_starts({"crashes": "1"}, run))
        self.assertFalse(rs_cards.opengl_starts({"hangs": "1"}, run))

    def test_no_display_no_opengl(self):
        env = {k: v for k, v in os.environ.items() if k not in ("DISPLAY", "WAYLAND_DISPLAY")}
        self.assertFalse(rs_cards.opengl_starts(env))


if __name__ == "__main__":
    unittest.main()
