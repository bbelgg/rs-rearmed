#!/usr/bin/env python3
"""HDR's window (linux/src/hdr_window.c) on a desktop of the test's own, hdr_compositor.py: what the window says of itself
over Wayland's color-management-v1, on the desktops there are, and the light its frames come to, against rsp_hdr.h's.

    python3 linux/test/test_hdr.py        after `make -C linux all gl` and check-hdr's hdr_gl_test

RS_LINUX_OUT is the build's folder (build/linux). Skipped where OpenGL in software can't open a Wayland window.
"""
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hdr_look  # noqa: E402

OUT = os.path.abspath(os.environ.get("RS_LINUX_OUT", os.path.join(HERE, "..", "..", "build", "linux")))
PROGRAM, WINDOW = os.path.join(OUT, "rs-rearmed"), os.path.join(OUT, "hdr_gl_test")
LP_WINDOW = os.path.join(OUT, "lp", "lp_window_test")
# where the test picture (1280 x 720) has its ordinary white, its peak, and its step of 50 nits
WHITE, PEAK, FIFTY = (300, 205), (700, 205), (60, 300)
PQ, BT2020, GAMMA22, SRGB = 11, 6, 2, 1


class Run:
    """A program's window on the compositor: what it printed, what the compositor saw, and its last frame."""

    def __init__(self, folder, program, options=(), env=()):
        runtime = tempfile.mkdtemp(prefix="hdr-", dir="/tmp")  # (a socket's path is short)
        kept = os.path.join(folder, "frame")
        try:
            desk = subprocess.Popen([sys.executable, "-I", os.path.join(HERE, "hdr_compositor.py"),
                                     os.path.join(runtime, "w"), kept] + list(options), stdout=subprocess.PIPE, text=True)
            desk.stdout.readline()
            e = {k: v for k, v in os.environ.items() if not re.match(r"RS_|DISPLAY$|WAYLAND|SDL_|MANGOHUD", k)}
            # (no session's bus: SDL's window frames would ask it of the desktop's theme)
            e.update(XDG_RUNTIME_DIR=runtime, WAYLAND_DISPLAY="w", SDL_VIDEODRIVER="wayland", LIBGL_ALWAYS_SOFTWARE="1",
                     SDL_VIDEO_WAYLAND_ALLOW_LIBDECOR="0", DBUS_SESSION_BUS_ADDRESS="unix:path=/nonexistent", **dict(env))
            r = subprocess.run(program, env=e, capture_output=True, text=True, timeout=120)
            if desk.poll() is None and not r.stdout and "no display" in r.stderr:
                desk.kill()
            self.seen = desk.communicate(timeout=30)[0]
            self.status, self.said = r.returncode, r.stdout + r.stderr
            self.frame = hdr_look.Frame(kept) if os.path.exists(os.path.join(kept, "last.json")) else None
            with open(os.path.join(kept, "last.json")) if self.frame else open(os.devnull) as f:
                self.kept = json.load(f) if self.frame else {}
        finally:
            shutil.rmtree(runtime, True)


class HDR(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not (os.path.exists(PROGRAM) and os.path.exists(WINDOW)):
            raise unittest.SkipTest("rs-rearmed and hdr_gl_test are not built in " + OUT)
        cls.folder = tempfile.mkdtemp(prefix="hdr-test-")
        r = Run(cls.folder, [WINDOW, "window"])
        if not r.frame:
            shutil.rmtree(cls.folder, True)
            raise unittest.SkipTest("no Wayland window with OpenGL in software here: " + r.said[-300:])

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.folder, True)

    def picture(self, options=(), env=(), args=(), frames=12):
        """The test picture's window."""
        r = Run(self.folder, [PROGRAM, "--hdr-test", "--size", "1280x720", "--frames", str(frames)] + list(args), options, env)
        self.assertNotIn("PROTOCOL ERROR", r.seen)
        return r

    def light(self, r, at, want, by=0.012):
        got = r.frame.nits(*at)
        for v in got:
            self.assertLessEqual(abs(v - want), want * by, "%s: %s nits, not %s" % (at, got, want))

    def test_off(self):
        """Without RS_HDR nothing is said of the window, and it is the one there always was."""
        r = Run(self.folder, [WINDOW, "window"])
        self.assertNotIn("colour management", r.seen)
        self.assertNotIn("HDR", r.said)
        self.assertIn("window: 8 bits", r.said)
        self.assertEqual(r.kept["format"], "ARGB8888")

    def test_ten_bits(self):
        r = self.picture()
        self.assertEqual(r.kept["format"], "XR30")
        self.assertEqual(r.kept["description"], {"tf": PQ, "primaries": BT2020, "luminances": [50, 812, 203],
                                                 "mastering": [50, 812], "max_cll": 812})
        self.light(r, WHITE, 200)
        self.light(r, PEAK, 800)
        self.light(r, FIFTY, 50)
        self.assertRegex(r.said, r"HDR \(Auto HDR, RS_HDR=auto\): the window has 10 bits a colour, BT.2020 PQ")
        self.assertIn("its white at 200 nits, its brightest 800", r.said)

    def test_eight_bits(self):
        """No window of 10 bits, as with NVIDIA's driver before 610: a gamma up to the peak, whose steps are finer."""
        r = self.picture(["--eight"])
        self.assertEqual(r.kept["description"], {"tf": GAMMA22, "primaries": SRGB, "luminances": [0, 800, 200]})
        self.light(r, WHITE, 200, 0.02)  # (a step there is 1.6%)
        self.light(r, PEAK, 800)
        self.light(r, FIFTY, 50, 0.03)
        self.assertIn("8 bits a colour, gamma 2.2", r.said)

    def test_eight_bits_without_luminances(self):
        """sway: PQ in 8 bits."""
        r = self.picture(["--eight", "--features", "1,5"])
        self.assertEqual(r.kept["description"], {"tf": PQ, "primaries": BT2020, "mastering": [50, 812], "max_cll": 812})
        self.light(r, WHITE, 200, 0.03)
        self.light(r, PEAK, 800, 0.03)

    def test_a_desktop_without_the_screens_peak(self):
        """Mutter: no mastering luminance to state, and PQ's 10,000 nits for the screen's peak."""
        r = self.picture(["--features", "1,2,4", "--white", "203", "--peak", "10000"])
        self.assertEqual(r.kept["description"], {"tf": PQ, "primaries": BT2020, "luminances": [50, 1000, 203], "max_cll": 1000})
        self.light(r, WHITE, 203)
        self.light(r, PEAK, 1000)
        self.assertIn("its brightest not told", r.said)

    def test_the_players_white_and_peak(self):
        """A dim projector's: the nits are the screen's, whatever the desktop's white."""
        r = self.picture(env={"RS_HDR_WHITE": "120", "RS_HDR_PEAK": "500"}.items())
        self.assertEqual(r.kept["description"]["mastering"], [50, 508])
        self.light(r, WHITE, 120)
        self.light(r, PEAK, 500)
        self.light(r, FIFTY, 50)

    def test_a_peak_past_the_screens(self):
        r = self.picture(env={"RS_HDR_PEAK": "2000"}.items())
        self.light(r, PEAK, 800)

    def test_a_peak_below_the_desktops_white(self):
        """A dim projector's white and peak: no luminances that end below the desktop's white, for which Mutter ends the
        program."""
        desk, dim = ["--features", "1,2,4", "--white", "203", "--peak", "10000"], {"RS_HDR_WHITE": "100", "RS_HDR_PEAK": "150"}
        r = self.picture(desk, dim.items())
        self.assertEqual(r.kept["description"]["luminances"], [50, 203, 203])
        self.light(r, WHITE, 100)
        self.light(r, PEAK, 150)
        r = self.picture(desk + ["--eight"], dim.items())
        self.assertEqual(r.kept["description"]["luminances"], [0, 203, 203])
        self.light(r, WHITE, 100, 0.02)
        self.light(r, PEAK, 150, 0.02)

    def test_a_desktops_white_as_bright_as_the_screen(self):
        """KWin has white at 200 nits and up, and a projector may show no more: the player's white makes the room."""
        desk = ["--white", "200", "--peak", "200"]
        r = self.picture(desk)
        self.assertIsNone(r.kept["description"])
        self.assertIn("It is in HDR: a lower white (RS_HDR_WHITE) leaves room above it", r.said)
        r = self.picture(desk, {"RS_HDR_WHITE": "100", "RS_HDR_PEAK": "500"}.items())
        self.light(r, WHITE, 100)
        self.light(r, PEAK, 200)
        r = self.picture(desk, args=["--keys", "3:left"], frames=20)
        self.assertRegex(r.said, "from now on white at 180 nits, the brightest 200")
        self.light(r, WHITE, 180)
        # a white saved for the projector darkens nothing on a screen that is not in HDR
        r = self.picture(["--ordinary"], {"RS_HDR_WHITE": "60"}.items())
        self.assertIsNone(r.kept["description"])
        self.assertNotIn("It is in HDR", r.said)

    def test_set_by_the_keys(self):
        path = os.path.join(self.folder, "set.env")
        r = self.picture(args=["--keys", "3:left,5:left,7:down,20:return", "--hdr-save", path], frames=40)
        self.assertEqual(r.status, 0)
        with open(path) as f:
            self.assertEqual(f.read(), "RS_HDR_WHITE=180\nRS_HDR_PEAK=750\n")
        self.light(r, WHITE, 180)
        self.light(r, PEAK, 750)
        r = self.picture(args=["--keys", "3:left,9:escape", "--hdr-save", path + "2"], frames=40)
        self.assertFalse(os.path.exists(path + "2"))

    def test_an_ordinary_screen_turned_hdr(self):
        r = self.picture(["--ordinary", "--turn", "0.7"], frames=400)
        self.assertIn("the ordinary picture", r.said)
        self.assertRegex(r.said, "from now on white at 200 nits, the brightest 800")
        self.light(r, WHITE, 200)
        self.light(r, PEAK, 800)

    def test_an_hdr_screen_turned_ordinary(self):
        r = self.picture(["--turn", "0.7"], frames=400)
        self.assertIsNone(r.kept["description"])
        self.assertRegex(r.said, "from now on the screen shows no more than white")
        self.light(r, WHITE, 80)
        self.light(r, PEAK, 80)

    def test_hyprland(self):
        """Its screen is an ordinary one till a full-screen window says that it is HDR: that window says so, with nothing in
        it above white."""
        def desk(*options):
            return Run(self.folder, [PROGRAM, "--hdr-test", "--frames", "30"], ["--ordinary"] + list(options),
                       {"HYPRLAND_INSTANCE_SIGNATURE": "x"}.items())
        r = desk()
        self.assertEqual(r.kept["description"]["mastering"], [50, 203])
        self.assertLessEqual(max(r.frame.values), 595)  # (PQ's white, 594.04, dithered)
        r = desk("--eight")  # (it takes no notice of a gamma's range)
        self.assertEqual((r.kept["description"]["tf"], r.kept["description"]["mastering"]), (PQ, [50, 203]))

    def test_no_colour_management(self):
        r = self.picture(["--no-management"])
        self.assertEqual(r.status, 1)
        self.assertIn("not to be had: the desktop doesn't offer Wayland's colour management", r.said)

    def test_vivid(self):
        """The ordinary window, in the screen's own colours."""
        r = Run(self.folder, [WINDOW, "window"], (), {"RS_HDR": "vivid"}.items())
        self.assertNotIn("PROTOCOL ERROR", r.seen)
        self.assertIn("window: 8 bits", r.said)
        self.assertEqual(r.kept["format"], "ARGB8888")
        self.assertEqual(r.kept["description"], {"tf": GAMMA22, "primaries": [680000, 320000, 265000, 690000, 150000, 60000,
                                                                               312700, 329000]})
        r = Run(self.folder, [WINDOW, "window"], (), {"RS_METAL_COLORS": "vivid"}.items())  # (the Mac's switch)
        self.assertIsNotNone(r.kept["description"])
        r = Run(self.folder, [WINDOW, "window"], ["--features", "1,5"], {"RS_HDR": "vivid"}.items())
        self.assertIsNone(r.kept["description"])
        self.assertIn("not to be had: the desktop's colour management takes no screen's own colours", r.said)

    def test_mangohuds_colours(self):
        """Given to it as the window's values: its white at ordinary white, not at PQ's 10,000 nits."""
        def config(**env):
            r = Run(self.folder, ["/bin/sh", "-c", '"$0" window; :', WINDOW], (), dict(env, RS_HDR="auto").items())
            return r.said
        self.assertRegex(config(MANGOHUD="1"), r"MangoHud's colours given to it as this window's \(MANGOHUD_CONFIG\)\n")
        self.assertIn("MANGOHUD_CONFIG is set", config(MANGOHUD="1", MANGOHUD_CONFIG="fps_only"))
        self.assertNotIn("MangoHud", config())
        # a screen that is an ordinary one so far may turn HDR, and MangoHud reads its colours once
        r = Run(self.folder, [WINDOW, "window"], ["--ordinary"], {"MANGOHUD": "1", "RS_HDR": "auto"}.items())
        self.assertIn("(MANGOHUD_CONFIG), for when the screen turns HDR", r.said)

    @unittest.skipUnless(os.path.exists(LP_WINDOW), "lp_window_test is not built")
    def test_learn_and_plays_window(self):
        """It is made hidden, and KWin tells a hidden window of an ordinary screen: the screen is asked about once it is
        shown. (The rest of what that test looks at needs a whole desktop.)"""
        r = Run(self.folder, [LP_WINDOW], ["--late"], {"RS_HDR": "auto", "MANGOHUD": "1"}.items())
        self.assertNotIn("PROTOCOL ERROR", r.seen)
        self.assertRegex(r.said, r"the window has 10 bits .*; its white at 200 nits, its brightest 800\n")
        self.assertRegex(r.said, r"MangoHud's colours given to it as this window's \(MANGOHUD_CONFIG\)\n")

    # --- the Vulkan renderer's window, on Mesa's software driver ---
    def vulkan(self, options=(), **env):
        """Its white frames. (Without the system's own layers: one of Mesa's opens a display of its own, for which this
        compositor has no place.)"""
        soft = sorted(f for f in glob.glob("/usr/share/vulkan/icd.d/lvp_icd*.json"))
        if not soft or not os.path.exists(os.path.join(OUT, "libRSVulkan.so")):
            self.skipTest("no Vulkan renderer in %s, or no software driver" % OUT)
        e = dict(HDR_TEST_VULKAN="1", RS_GL_BACKEND="vulkan", VK_DRIVER_FILES=soft[0], RS_VK_DEVICE="llvmpipe",
                 RS_METAL_CACHE="0", VK_LOADER_LAYERS_DISABLE="~implicit~")
        r = Run(self.folder, [WINDOW, "window"], options, dict(e, **env).items())
        self.assertNotIn("PROTOCOL ERROR", r.seen)
        self.assertEqual(r.status, 0, r.said)
        self.assertEqual(r.kept["frames"], 60)
        return r

    MIDDLE = (320, 180)

    def test_vulkan_off(self):
        r = self.vulkan()
        self.assertNotIn("colour management", r.seen)
        self.assertNotIn("HDR", r.said)
        self.assertEqual(r.kept["format"], "XRGB8888")

    def test_vulkan_the_drivers_hdr10(self):
        """The driver describes the window: a second description of ours would be an error of the protocol's."""
        r = self.vulkan(RS_HDR="auto")
        self.assertIn("10 bits a colour, the Vulkan driver's HDR10", r.said)
        self.assertIn("lights above white are on", r.said)
        d = r.kept["description"]
        self.assertEqual((r.kept["format"], d["tf"], d["primaries"], d["max_cll"]), ("XB30", PQ, BT2020, 812))
        self.light(r, self.MIDDLE, 200)

    def test_vulkan_a_desktops_white_as_bright_as_the_screen(self):
        """A projector's on KWin, as on OpenGL: the player's white makes the room."""
        desk = ["--white", "200", "--peak", "200"]
        r = self.vulkan(desk, RS_HDR="glow")
        self.assertIsNone(r.kept["description"])
        self.assertIn("It is in HDR: a lower white (RS_HDR_WHITE) leaves room above it", r.said)
        r = self.vulkan(desk, RS_HDR="glow", RS_HDR_WHITE="100")
        self.assertIn("white at 100 nits, the brightest 200 (2.0 times white): lights above white are on", r.said)
        self.light(r, self.MIDDLE, 100)

    def test_vulkan_eight_bits(self):
        """A driver without HDR10 on this desktop: the window is described here."""
        r = self.vulkan(["--eight"], RS_HDR="auto")
        self.assertEqual(r.kept["description"], {"tf": GAMMA22, "primaries": SRGB, "luminances": [0, 800, 200]})
        self.light(r, self.MIDDLE, 200, 0.02)

    def test_vulkan_vivid(self):
        r = self.vulkan(RS_HDR="vivid")
        self.assertEqual(r.kept["format"], "XRGB8888")
        self.assertEqual(r.kept["description"]["primaries"][:4], [680000, 320000, 265000, 690000])

    def test_vulkan_the_ordinary_picture(self):
        """An ordinary screen, one that turns so, and a desktop without colour management."""
        r = self.vulkan(["--ordinary"], RS_HDR="auto")
        self.assertEqual((r.kept["format"], r.kept["description"]), ("XRGB8888", None))
        r = self.vulkan(["--turn", "0.6"], RS_HDR="auto")
        self.assertRegex(r.said, "from now on the screen shows no more than white")
        self.assertEqual((r.kept["format"], r.kept["description"]), ("XRGB8888", None))
        r = self.vulkan(["--no-management"], RS_HDR="auto")
        self.assertIn("not to be had: the desktop doesn't offer Wayland's colour management", r.said)
        self.assertEqual((r.kept["format"], r.kept["description"]), ("XRGB8888", None))

    def test_vulkan_a_screen_turned_hdr(self):
        r = self.vulkan(["--ordinary", "--turn", "0.4"], RS_HDR="auto")
        self.assertRegex(r.said, "from now on white at 200 nits, the brightest 800")
        self.assertEqual(r.kept["format"], "XB30")
        self.light(r, self.MIDDLE, 200)

    def test_vulkan_a_desktop_without_a_queue(self):
        """No wp_fifo_v1: with vertical sync Mesa's present waits for the last frame, behind another window for good.
        This driver doesn't tell when a frame is shown, so no present may wait."""
        for hdr in ("0", "auto"):
            r = self.vulkan(["--no-fifo", "--covered"], RS_HDR=hdr)
            self.assertIn("the newest frame shown (with it this desktop could hold the game)", r.said)
        self.assertNotIn("could hold the game", self.vulkan().said)


if __name__ == "__main__":
    unittest.main()
