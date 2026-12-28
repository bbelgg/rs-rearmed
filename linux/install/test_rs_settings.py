#!/usr/bin/env python3
"""linux/install/rs_settings.py: the installer's Settings and switches on Linux. Its lists against the Mac
installer's own (tools/installer/RSReARMedInstaller.swift), and the two files it reads and writes.

    python3 linux/install/test_rs_settings.py
"""
import os
import re
import shutil
import sys
import subprocess
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import rs_settings  # noqa: E402

SWIFT = os.path.join(HERE, "..", "..", "tools", "installer", "RSReARMedInstaller.swift")


def setUpModule():
    # (the page has the renderer's row where the build has the Vulkan renderer: here whether this folder's does or not)
    p = mock.patch.object(rs_settings, "has_vulkan", lambda: False)
    p.start()
    unittest.addModuleCleanup(p.stop)


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


class TheMacsLists(unittest.TestCase):
    def setUp(self):
        if not os.path.exists(SWIFT):
            self.skipTest("the Mac installer's source is not here (a packaged build)")
        self.swift = read(SWIFT)

    def test_the_built_in_mods_are_the_macs(self):
        mods = re.findall(r'BuiltInMod\(key: "(\w+)", title: "([^"]+)",\s*detail: "([^"]+)"', self.swift)
        self.assertEqual(len(mods), 14)
        self.assertEqual([(m.key, m.title, m.detail) for m in rs_settings.MODS], mods)

    def test_the_options_are_the_macs_in_their_order(self):
        specs = re.findall(r'OptionSpec\(key: "(\w+)", title: "([^"]+)", detail: "([^"]*)",\s*kind: \.(\w+)\(.*?'
                           r'editions: "(\w+)", group: "([^"]+)", advanced: (true|false)\)', self.swift, re.S)
        self.assertGreater(len(specs), 35)
        mine = [(o.key, o.title, o.detail, o.kind[0], o.group, "true" if o.advanced else "false") for o in rs_settings.OPTIONS]
        # where Linux's default is its own (mods_shared.h's RS_MODS_BUDGET_DEFAULT_S), the Mac's words but for it
        linux_default = {"RS_MODS_BUDGET_MS": ("Default 50.", "Default 16.")}
        specs = [(k, t, d.replace(*linux_default[k]) if k in linux_default else d, kind, e, g, a)
                 for k, t, d, kind, e, g, a in specs]
        self.assertEqual(mine, [(k, t, d, kind, g, a) for k, t, d, kind, _, g, a in specs])

    def test_what_is_only_learn_and_plays_or_apples_is_not_called_there(self):
        editions = dict(re.findall(r'OptionSpec\(key: "(\w+)".*?editions: "(\w+)"', self.swift, re.S))
        for o in rs_settings.OPTIONS:
            if o.key.startswith(("RS_METAL_", "RS_D3D9_")):
                self.assertEqual(o.linux, "yes" if o.key in rs_settings.LINUX_PICTURE else "no", o.key)
            if editions[o.key] == "lp" and o.key != "RS_FULLSCREEN":  # (Linux has a window mode to choose too)
                self.assertEqual(o.linux, "no", o.key)

    def test_the_toggles_defaults_and_the_choices_are_the_macs(self):
        for key, on in re.findall(r'OptionSpec\(key: "(\w+)"[^\n]*\n\s*kind: \.toggle\(defaultOn: (true|false)\)', self.swift):
            self.assertEqual(rs_settings.OPTION[key].kind, ("toggle", on == "true"), key)
        for key, body in re.findall(r'OptionSpec\(key: "(\w+)"[^\n]*\n\s*kind: \.choice\(\[(.*?)\]\)', self.swift):
            self.assertEqual(list(rs_settings.OPTION[key].kind[1]), re.findall(r'\("([^"]*)", "([^"]*)"\)', body), key)


class Lists(unittest.TestCase):
    def test_every_option_says_whether_linux_has_it(self):
        for o in rs_settings.OPTIONS:
            self.assertIn(o.linux, ("yes", "soon", "no"), o.key)
            self.assertIn(o.group, rs_settings.GROUPS)
        self.assertEqual(len({o.key for o in rs_settings.OPTIONS}), len(rs_settings.OPTIONS))
        self.assertTrue(all(o.linux != "no" for o in rs_settings.shown()))
        self.assertIn("RS_AUDIO_FRAMES", [o.key for o in rs_settings.shown()])
        self.assertNotIn("RS_METAL_COLORS", [o.key for o in rs_settings.shown()])
        self.assertIn("RS_METAL_RETINA", [o.key for o in rs_settings.shown()])  # (full resolution, on Linux)
        self.assertIn("RS_METAL_HUD", [o.key for o in rs_settings.shown()])  # (MangoHud's, on Linux)
        for key, offered in rs_settings.LINUX_CHOICES.items():  # Linux's own default, and otherwise the Mac's values
            self.assertEqual({v for _, v in offered} - {""}, {v for _, v in rs_settings.OPTION[key].kind[1]} - {"", "1"}, key)

    def test_a_raspberry_pis_own_default(self):
        """Texture filtering, whose default the renderer takes by its graphics (picture_gl.c, aniso_default)."""
        with tempfile.TemporaryDirectory() as drm:
            self.assertFalse(rs_settings.raspberry_pi_graphics(os.path.join(drm, "none")))
            self.assertFalse(rs_settings.raspberry_pi_graphics(drm))
            for node, driver in (("card0", "vc4"), ("renderD128", "v3d"), ("renderD129", "amdgpu")):
                os.makedirs(os.path.join(drm, "drivers", driver))
                os.makedirs(os.path.join(drm, node, "device"))
                os.symlink(os.path.join(drm, "drivers", driver), os.path.join(drm, node, "device", "driver"))
                self.assertEqual(rs_settings.raspberry_pi_graphics(drm), node == "renderD128", node)
        o = rs_settings.OPTION["RS_METAL_ANISO"]
        for pi, default in ((False, "Default (16x)"), (True, "Default (the game's)")):
            with mock.patch.object(rs_settings, "raspberry_pi_graphics", return_value=pi):
                self.assertEqual(rs_settings.choices(o)[0], (default, ""))
                self.assertEqual([v for _, v in rs_settings.choices(o)], [v for _, v in o.kind[1]])
        self.assertIn("Raspberry Pi", rs_settings.detail(o))

    def test_a_steam_deck_is_known_by_its_firmware(self):
        with tempfile.TemporaryDirectory() as dmi:
            self.assertFalse(rs_settings.steam_deck(os.path.join(dmi, "none")))
            for vendor, product, deck in (("Valve", "Jupiter", True), ("Valve", "Galileo", True),
                                          ("Valve", "Fremont", False), ("LENOVO", "Jupiter", False)):
                for name, words in (("sys_vendor", vendor), ("product_name", product)):
                    with open(os.path.join(dmi, name), "w", encoding="utf-8") as f:
                        f.write(words + "\n")
                self.assertEqual(rs_settings.steam_deck(dmi), deck, product)

    def test_a_steam_decks_own_defaults(self):
        """On there in both games, unless the page or the environment says off; anywhere else as before."""
        for deck in (False, True):
            with mock.patch.object(rs_settings, "steam_deck", return_value=deck), tempfile.TemporaryDirectory() as home:
                for key in rs_settings.DECK_ON:
                    for lp in (False, True):
                        self.assertEqual(rs_settings.kind(rs_settings.OPTION[key], lp), ("toggle", deck))
                    self.assertEqual(rs_settings.machine_default(key), "1" if deck else "")
                    self.assertEqual(rs_settings.start_environment(home, {})[0].get(key), "1" if deck else None)
                    self.assertEqual(rs_settings.start_environment(home, {key: "0"})[0][key], "0")
                self.assertEqual(rs_settings.machine_default("RS_AUDIO_USB_STEADY"), "")
                rs_settings.save_options(home, {k: "0" for k in rs_settings.DECK_ON})
                env, notes = rs_settings.start_environment(home, {})
                self.assertEqual([env[k] for k in rs_settings.DECK_ON], ["0", "0"])
                self.assertFalse([n for n in notes if "Steam Deck" in n])

    def test_no_detail_shown_names_the_macs_things(self):
        for o in rs_settings.shown():
            for word in ("Metal", "launchctl", "CoreAudio", "Retina", "Apple"):
                self.assertNotIn(word, rs_settings.detail(o), o.key)
                self.assertNotIn(word, rs_settings.brief(o), o.key)
                self.assertNotIn(word, rs_settings.title(o), o.key)

    def test_no_detail_shown_is_about_one_machine(self):  # (what one test machine measured is for the notes)
        for o in rs_settings.shown():
            deck = () if o.key in rs_settings.DECK_ON else ("Steam Deck",)  # (those two are for it)
            for word in ("Ryzen", "Radeon", "GeForce", "Intel", "Bazzite", "Blender") + deck:
                self.assertNotIn(word, rs_settings.detail(o), o.key)
                self.assertNotIn(word, rs_settings.brief(o), o.key)


class Page(unittest.TestCase):
    """The page's own layout: a short line for each option, the rest behind its information button, and the groups."""
    def test_every_line_under_an_option_is_short(self):
        for o in rs_settings.shown() + list(rs_settings.MODS):
            self.assertLessEqual(len(rs_settings.brief(o)), rs_settings.BRIEF_MAX, o.key)
        shown = {o.key for o in rs_settings.shown(builds=True)}
        for key, line in rs_settings.LINUX_BRIEF.items():
            self.assertIn(key, shown | {"renderer"})
            self.assertNotEqual(line, rs_settings.detail(rs_settings.OPTION[key]), key)  # (else no button to it)
        for mod in rs_settings.MODS:
            self.assertNotEqual(rs_settings.MOD_BRIEF.get(mod.key), mod.detail, mod.key)
        self.assertLessEqual(set(rs_settings.MOD_BRIEF), set(rs_settings.MOD_KEYS))

    def test_every_option_once_in_its_group_or_under_advanced(self):
        rows = [o.key for g in rs_settings.GROUPS for a in (False, True) for o in rs_settings.in_group(g, a)]
        self.assertEqual(sorted(rows), sorted(o.key for o in rs_settings.shown()))
        for g in rs_settings.GROUPS:
            self.assertTrue(all(o.group == g for o in rs_settings.in_group(g) + rs_settings.in_group(g, True)))
        for key in rs_settings.LINUX_NOT_ADVANCED:  # (the Mac's Advanced, which this page shows in the group)
            self.assertTrue(rs_settings.OPTION[key].advanced, key)
        self.assertEqual(len(set(rs_settings.LINUX_ORDER)), len(rs_settings.LINUX_ORDER))
        alone = {rs_settings.RENDERER.key}
        self.assertTrue(set(rs_settings.LINUX_ORDER) <= {o.key for o in rs_settings.shown()} | alone)

    def test_the_logs_are_together_whatever_is_added(self):
        new = rs_settings.Option("RS_NEW", "Something new", "What it does.", rs_settings.toggle(False),
                                 rs_settings.STARTUP, False, "yes")
        for lp in (False, True):
            shown = rs_settings.shown(lp)
            log = [o.key for o in shown if o.title.startswith("Log ")]
            self.assertGreater(len(log), 3)
            with mock.patch.object(rs_settings, "shown", lambda *_: shown + [new]):
                keys = [o.key for o in rs_settings.in_group(rs_settings.STARTUP, lp=lp)]
            self.assertEqual(keys[0], "RS_LOAD_MODS")
            self.assertEqual(sorted(keys[-len(log):]), sorted(log))
            self.assertIn("RS_NEW", keys)

    def test_the_switches_tried_for_delay_or_the_picture_are_in_their_groups(self):
        groups = {g: [o.key for o in rs_settings.in_group(g)] for g in rs_settings.GROUPS}
        for key in ("RS_METAL_SCALE", "RS_METAL_ANISO", "RS_METAL_DRAWABLES"):
            self.assertIn(key, groups[rs_settings.PICTURE])
        for key in ("RS_AUDIO_EXCLUSIVE_OUTPUT", "RS_AUDIO_INPUT_LEAN", "RS_AUDIO_INPUT_TRIM", "RS_AUDIO_RT",
                    "RS_AUDIO_INPUT_LEVEL"):
            self.assertIn(key, groups[rs_settings.AUDIO])
        self.assertEqual(groups[rs_settings.AUDIO][:3], ["RS_AUDIO_BACKEND", "RS_AUDIO_EXCLUSIVE",
                                                         "RS_AUDIO_EXCLUSIVE_OUTPUT"])
        for lp in (False, True):  # (each log under the heading that names them, in both games)
            logs = [o.key for o in rs_settings.in_group(rs_settings.STARTUP, lp=lp)]
            for key in ("RS_MODS_LOG", "RS_AUDIO_LOG", "RS_STEAM_LOG", "RS_FILE_LOG"):
                self.assertIn(key, logs)

    def test_the_values_an_option_takes(self):
        v, o = rs_settings.valid, rs_settings.OPTION
        self.assertTrue(v(o["RS_AUDIO_FRAMES"], "128") and v(o["RS_AUDIO_FRAMES"], "0") and v(o["RS_AUDIO_FRAMES"], ""))
        self.assertFalse(v(o["RS_AUDIO_FRAMES"], "9000") or v(o["RS_AUDIO_FRAMES"], "-1") or v(o["RS_AUDIO_FRAMES"], "x"))
        self.assertTrue(v(o["RS_AUDIO_INPUT_GAIN_DB"], "-12.5") and v(o["RS_AUDIO_INPUT_GAIN_DB"], "36"))
        self.assertFalse(v(o["RS_AUDIO_INPUT_GAIN_DB"], "40") or v(o["RS_AUDIO_INPUT_GAIN_DB"], "loud"))
        self.assertTrue(v(o["RS_NOTE_TIMING"], "-300") and v(o["RS_NOTE_TIMING"], "25") and v(o["RS_NOTE_TIMING"], ""))
        self.assertFalse(v(o["RS_NOTE_TIMING"], "301") or v(o["RS_NOTE_TIMING"], "2.5") or v(o["RS_NOTE_TIMING"], "+5"))
        self.assertTrue(v(o["RS_FULLSCREEN"], "1") and not v(o["RS_FULLSCREEN"], "2"))
        self.assertTrue(v(o["RS_MODS_LOG"], "1") and not v(o["RS_MODS_LOG"], "yes"))
        self.assertTrue(v(o["RS_STEAM_ID"], "76561197960265729") and not v(o["RS_STEAM_ID"], "me"))
        self.assertTrue(v(o["RS_STEAM_PERSONA"], "Any Name At All"))


class Files(unittest.TestCase):
    def setUp(self):
        self.home = tempfile.mkdtemp(prefix="rs-settings-test-")
        self.addCleanup(shutil.rmtree, self.home, True)

    def write(self, name, text):
        with open(os.path.join(self.home, name), "w", encoding="utf-8") as f:
            f.write(text)

    def test_the_mods_switched_off(self):
        self.assertEqual(rs_settings.read_mods_off(self.home), set())
        rs_settings.save_mods_off(self.home, {"RS_REARMED", "RS_MODS_INTRO"})
        text = read(rs_settings.settings_file(self.home))
        self.assertTrue(text.endswith("RS_MODS_INTRO=0\nRS_REARMED=0\n"))  # in the page's order
        self.assertTrue(text.startswith("# "))
        self.assertEqual(rs_settings.read_mods_off(self.home), {"RS_REARMED", "RS_MODS_INTRO"})
        rs_settings.save_mods_off(self.home, set())
        self.assertFalse(os.path.exists(rs_settings.settings_file(self.home)))  # every mod on: no file

    def test_the_settings_file_as_the_launchers_read_it(self):
        self.write("settings.env", " RS_MODS_INTRO = 0 \n# RS_MODS_BYPASS=0\nRS_MODS_FIXES=1\nRS_MODS_FIXES=0\n"
                                   "RS_MODS_OVERLAY=off\nRS_FPS=0\nPATH=0\n")
        self.assertEqual(rs_settings.read_mods_off(self.home), {"RS_MODS_INTRO"})

    def test_the_options(self):
        self.assertEqual(rs_settings.read_options(self.home), {})
        rs_settings.save_options(self.home, {"RS_MODS_LOG": "1", "RS_AUDIO_FRAMES": "128", "RS_FPS": "", "RS_NONE": "1"})
        text = read(rs_settings.options_file(self.home))
        self.assertTrue(text.endswith("RS_AUDIO_FRAMES=128\nRS_MODS_LOG=1\n"))
        self.assertEqual(rs_settings.read_options(self.home), {"RS_AUDIO_FRAMES": "128", "RS_MODS_LOG": "1"})
        rs_settings.save_options(self.home, {})
        self.assertFalse(os.path.exists(rs_settings.options_file(self.home)))

    def test_the_headings_left_open_or_folded(self):
        """One file for both games' pages, in the Mac game's home, which is there before a setup or not."""
        lp = os.path.join(self.home, "new", "learn-play")
        self.assertEqual(rs_settings.read_folds(lp, True), {})
        rs_settings.save_folds(lp, {"Built-in mods": False, "Picture": True}, True)
        self.assertEqual(rs_settings.read_folds(os.path.dirname(lp)), {"Built-in mods": False, "Picture": True})
        self.assertFalse(os.path.exists(lp))
        self.write("settings-page", "# x\nPicture=no\n=\nMultiplayer=folded\n")
        self.assertEqual(rs_settings.read_folds(self.home)["Multiplayer"], False)
        self.assertNotIn("Picture", rs_settings.read_folds(self.home))
        self.write("file", "")
        rs_settings.save_folds(os.path.join(self.home, "file"), {"Picture": True})  # (no place for it: no failure)

    def test_linux_only_options(self):
        """Linux's own (exclusive mode): keys the Mac's list has not got, on the page, written and read as the others."""
        mac = {o.key for o in rs_settings.OPTIONS}
        for o in rs_settings.LINUX_ONLY:
            self.assertNotIn(o.key, mac)
            self.assertIn(o, rs_settings.shown(builds=True))
            self.assertIn(o.group, rs_settings.GROUPS)
        rs_settings.save_options(self.home, {"RS_AUDIO_EXCLUSIVE": "1", "RS_AUDIO_EXCLUSIVE_OUTPUT": "Blender"})
        self.assertEqual(rs_settings.read_options(self.home),
                         {"RS_AUDIO_EXCLUSIVE": "1", "RS_AUDIO_EXCLUSIVE_OUTPUT": "Blender"})
        env, _ = rs_settings.start_environment(self.home, {})
        self.assertEqual(env.get("RS_AUDIO_EXCLUSIVE"), "1")

    def test_the_builds_options(self):
        """What the setup reads, under Advanced and off: where this PC builds a game, Learn & Play's page and the Mac
        game's on arm64. They go into the build driver's environment, where a value that is there already stays."""
        o = rs_settings.OPTION["RS_BUILD_ONLINE"]
        self.assertEqual((o.kind, rs_settings.advanced(o), rs_settings.BUILD_OPTIONS), (("toggle", False), True, (o.key,)))
        self.assertIn(o, rs_settings.shown(True))
        self.assertIn(o, rs_settings.shown(builds=True))
        self.assertNotIn(o, rs_settings.shown(builds=False))   # (x86-64's Mac game: its own code runs, nothing is built)
        self.assertIn("Install Again", rs_settings.brief(o))    # (the page says a change needs no reinstall)
        env = {}
        rs_settings.build_environment(self.home, env)
        self.assertEqual(env, {})
        rs_settings.save_options(self.home, {"RS_BUILD_ONLINE": "1", "RS_FPS": "60"})
        rs_settings.build_environment(self.home, env)
        self.assertEqual(env, {"RS_BUILD_ONLINE": "1"})
        for there, after in (("0", "0"), ("", "1")):
            env = {"RS_BUILD_ONLINE": there}
            rs_settings.build_environment(self.home, env)
            self.assertEqual(env, {"RS_BUILD_ONLINE": after})

    def test_the_sound_engines_block(self):
        """Both games', each with its own size as the default, for which nothing is written."""
        o = rs_settings.OPTION["RS_WWISE_BLOCK"]
        self.assertEqual([v for _, v in rs_settings.choices(o)], ["", "128", "64", "32"])
        self.assertEqual([v for _, v in rs_settings.choices(o, lp=True)], ["", "64", "32"])
        for lp, size in ((False, "256"), (True, "128")):
            self.assertTrue(rs_settings.choices(o, lp=lp)[0][0].startswith(size + ","))
            self.assertIn(size, rs_settings.detail(o, lp))
        rs_settings.save_options(self.home, {"RS_WWISE_BLOCK": "64"})
        self.assertEqual(rs_settings.start_environment(self.home, {})[0].get("RS_WWISE_BLOCK"), "64")

    def test_the_render_when_it_is_needed_can_be_set_off(self):
        """Its default is the program's (on with PulseAudio, and with the USB rule): Off is a value of its own."""
        o = rs_settings.OPTION["RS_AUDIO_ONE_CALLBACK"]
        self.assertEqual(rs_settings.choices(o), (("Automatic", ""), ("On", "1"), ("Off", "0")))
        rs_settings.save_options(self.home, {"RS_AUDIO_ONE_CALLBACK": "0"})
        self.assertEqual(read(rs_settings.options_file(self.home)).splitlines()[-1], "RS_AUDIO_ONE_CALLBACK=0")
        self.assertEqual(rs_settings.read_options(self.home), {"RS_AUDIO_ONE_CALLBACK": "0"})
        env, _ = rs_settings.start_environment(self.home, {})
        self.assertEqual(env.get("RS_AUDIO_ONE_CALLBACK"), "0")

    def test_the_trials_for_less_guitar_delay(self):
        """Each off until it is chosen, one switch for one number; the same ones for both games."""
        four = ["RS_AUDIO_GUITAR_START", "RS_AUDIO_GUITAR_LIMITERS", "RS_AUDIO_GUITAR_GATE", "RS_AUDIO_LAST_LIMITER"]
        env, _ = rs_settings.start_environment(self.home, {})
        self.assertEqual(set(env) & set(four + ["RS_WWISE_BLOCK"]), set())
        rs_settings.save_options(self.home, {"RS_AUDIO_GUITAR_GATE": "1", "RS_WWISE_BLOCK": "128"})
        env, _ = rs_settings.start_environment(self.home, {})
        self.assertEqual({k: env.get(k) for k in four + ["RS_WWISE_BLOCK"]},
                         {"RS_AUDIO_GUITAR_START": None, "RS_AUDIO_GUITAR_LIMITERS": None, "RS_AUDIO_GUITAR_GATE": "1",
                          "RS_AUDIO_LAST_LIMITER": None, "RS_WWISE_BLOCK": "128"})
        lp = [o.key for o in rs_settings.lp_options()]
        self.assertLessEqual(set(four + ["RS_WWISE_BLOCK", "RS_AUDIO_ONE_CALLBACK", "RS_AUDIO_INPUT_LEAN"]), set(lp))

    def test_the_trials_one_switch_is_read_as_the_two_it_is(self):
        """RS_AUDIO_LAST_MOMENT, of Learn & Play's trial builds: on neither page, but a file that has it still counts."""
        self.assertNotIn("RS_AUDIO_LAST_MOMENT", rs_settings.OPTION)
        self.write("options.env", "RS_AUDIO_LAST_MOMENT=1\nRS_AUDIO_INPUT_LEAN=0\n")
        both = {"RS_AUDIO_ONE_CALLBACK": "1", "RS_AUDIO_INPUT_LEAN": "0"}  # (one of the two set on its own: as set)
        self.assertEqual(rs_settings.read_options(self.home), both)
        rs_settings.save_options(self.home, both)
        self.assertNotIn("LAST_MOMENT", read(rs_settings.options_file(self.home)))
        self.write("options.env", "RS_AUDIO_LAST_MOMENT=0\n")
        self.assertEqual(rs_settings.read_options(self.home), {})

    def test_the_options_file_as_the_launchers_read_it(self):
        self.write("options.env", "# a note\n  RS_STEAM_PERSONA = A Name With Spaces  \nRS_MODS_LOG=yes\nRS_AUDIO_LOG=1\n"
                                  "RS_AUDIO_LOG=0\nRS_FPS=\nRS_UNKNOWN=1\nRS_METAL_HUD=1\n")
        self.assertEqual(rs_settings.read_options(self.home),
                         {"RS_STEAM_PERSONA": "A Name With Spaces", "RS_AUDIO_LOG": "1", "RS_METAL_HUD": "1"})

    def test_a_starts_environment(self):
        self.write("settings.env", "RS_MODS_INTRO=0\nRS_MODS_BYPASS=1\n")
        self.write("options.env", "RS_AUDIO_FRAMES=128\nRS_MODS_LOG=1\n")
        env, notes = rs_settings.start_environment(self.home, {"RS_MODS_LOG": "0", "HOME": "/h"})
        self.assertEqual(env, {"RS_MODS_LOG": "0", "HOME": "/h", "RS_MODS_INTRO": "0", "RS_AUDIO_FRAMES": "128"})
        self.assertEqual(notes, ["[settings] RS_MODS_INTRO=0", "[options] RS_AUDIO_FRAMES=128",
                                 "[options] RS_MODS_LOG=1 not used: the environment has RS_MODS_LOG=0"])

    def test_an_empty_environment_value_is_not_set(self):
        """As the Mac launcher's test_empty_environment_value_is_unset: the file's value is used, and so logged."""
        self.write("settings.env", "RS_MODS_MULTIPLAYER=0\n")
        self.write("options.env", "RS_AUDIO_FRAMES=128\n")
        env, notes = rs_settings.start_environment(self.home, {"RS_MODS_MULTIPLAYER": "", "RS_AUDIO_FRAMES": ""})
        self.assertEqual(env, {"RS_MODS_MULTIPLAYER": "0", "RS_AUDIO_FRAMES": "128"})
        self.assertEqual(notes, ["[settings] RS_MODS_MULTIPLAYER=0", "[options] RS_AUDIO_FRAMES=128"])


class Renderer(unittest.TestCase):
    """The renderer's row, in the installer's window where the build has the Vulkan renderer, and its file,
    <home>/renderer, which both programs read (linux/src/renderer.c)."""
    def setUp(self):
        self.home = tempfile.mkdtemp(prefix="rs-settings-test-")
        self.addCleanup(shutil.rmtree, self.home, True)
        self.file = rs_settings.renderer_file(self.home)

    def test_the_row_is_there_with_the_library_alone(self):
        o = rs_settings.RENDERER
        for lp in (False, True):
            for there in (False, True):  # (on the page too, first in Picture, with what is OpenGL's alone under it)
                with mock.patch.object(rs_settings, "has_vulkan", lambda: there):
                    first = [o.key for o in rs_settings.in_group(rs_settings.PICTURE, lp=lp)][:1 + there]
                    self.assertEqual(first, ["renderer"] * there + ["RS_GL_MTENGINE"])
        self.assertEqual(rs_settings.choices(o), (("OpenGL (default)", ""), ("Vulkan", "vulkan")))
        self.assertLessEqual(len(rs_settings.brief(o)), rs_settings.BRIEF_MAX)
        self.assertEqual(rs_settings.where(o, self.home), self.file)

    def test_its_file(self):
        rs_settings.save_options(self.home, {"RS_FPS": "60"})
        self.assertFalse(os.path.exists(self.file))  # OpenGL from the start: nothing to write
        rs_settings.save_options(self.home, {"RS_FPS": "60", "renderer": "vulkan"})
        self.assertEqual(read(self.file), "vulkan\n")
        self.assertNotIn("renderer", read(rs_settings.options_file(self.home)))
        self.assertEqual(rs_settings.read_options(self.home), {"RS_FPS": "60", "renderer": "vulkan"})
        env, notes = rs_settings.start_environment(self.home, {})
        self.assertEqual((env, notes), ({"RS_FPS": "60"}, ["[options] RS_FPS=60"]))  # (the program reads it itself)
        rs_settings.save_options(self.home, {})
        self.assertEqual(read(self.file), "opengl\n")
        self.assertFalse(os.path.exists(rs_settings.options_file(self.home)))
        self.assertEqual(rs_settings.read_options(self.home), {})

    def test_the_library_is_looked_for_beside_the_program(self):
        real = rs_settings.has_vulkan  # (setUpModule's: the function itself is asked for below)
        self.assertFalse(real())
        spec = __import__("importlib.util").util.spec_from_file_location("settings_again", rs_settings.__file__)
        again = __import__("importlib.util").util.module_from_spec(spec)
        spec.loader.exec_module(again)
        with mock.patch.dict(os.environ, {"RS_REARMED_BIN": os.path.join(self.home, "rs-rearmed")}):
            here = again.has_vulkan()
            open(os.path.join(self.home, "libRSVulkan.so"), "w").close()
            self.assertTrue(again.has_vulkan())
        self.assertIn(here, (False, True))  # (a build of this folder may have it)


class RendererChoice(unittest.TestCase):
    """linux/src/renderer.c, which both programs ask at a start: the environment, the setting, the crash count."""
    HARNESS = r"""
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "rsl.h"
int main(int argc, char **argv) {
  const char *how = argc > 2 ? argv[2] : "ask";
  printf("%s", rsl_renderer(argv[1]));
  fflush(stdout);
  if (!strcmp(how, "ask")) return 0;
  rsl_renderer_opens();
  if (!strcmp(how, "crash in the driver")) _exit(1);
  if (!strcmp(how, "no game")) return 1;
  if (!strcmp(how, "OpenGL after all")) return rsl_renderer_ended(), 0;
  rsl_renderer_begun();
  if (!strcmp(how, "well")) rsl_renderer_ended();
  return 0;
}
"""

    def setUp(self):
        source = os.path.join(HERE, "..", "src", "renderer.c")
        cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cc or not os.path.exists(source) or not sys.platform.startswith("linux"):
            self.skipTest("needs a C compiler, the sources and Linux")
        self.home = tempfile.mkdtemp(prefix="rs-renderer-test-")
        self.addCleanup(shutil.rmtree, self.home, True)
        with open(os.path.join(self.home, "t.c"), "w") as f:
            f.write(self.HARNESS)
        self.exe = os.path.join(self.home, "t")
        r = subprocess.run([cc, "-Wall", "-Werror", "-D_GNU_SOURCE", "-I", os.path.dirname(source), os.path.join(self.home, "t.c"),
                            source, "-o", self.exe], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)

    def start(self, how="ask", env=None):
        r = subprocess.run([self.exe, self.home, how], capture_output=True, text=True, env=dict(env or {}, PATH="/usr/bin:/bin"))
        self.said = r.stderr
        return r.stdout

    def set(self, text):
        with open(os.path.join(self.home, "renderer"), "w") as f:
            f.write(text)

    def test_the_setting_and_the_environment(self):
        self.assertEqual(self.start(), "gl")
        for text, want in (("vulkan\n", "vulkan"), (" Vulkan ", "vulkan"), ("opengl\n", "gl"), ("", "gl")):
            self.set(text)
            self.assertEqual((self.start(), self.said), (want, ""), text)
        self.set("metal\n")
        self.assertEqual(self.start(), "gl")
        self.assertIn('says "metal"', self.said)
        self.assertEqual(self.start(env={"RS_GL_BACKEND": "vulkan"}), "vulkan")
        self.set("vulkan\n")
        self.assertEqual(self.start(env={"RS_GL_BACKEND": "gl"}), "gl")
        self.assertEqual(self.start(env={"RS_GL_BACKEND": "metal"}), "vulkan")  # (not Linux's: the setting)

    def test_two_crashes_in_a_row(self):
        self.set("vulkan\n")
        self.assertEqual(self.start("crash"), "vulkan")
        self.assertEqual(self.start("well"), "vulkan")  # one that ends as it should: the count begins again
        self.assertEqual(self.start("crash"), "vulkan")
        self.assertEqual(self.start("crash"), "vulkan")
        self.assertEqual(self.start("ask", {"RS_GL_BACKEND": "vulkan"}), "vulkan")  # the environment wins over it
        self.assertEqual(self.start("ask"), "gl")
        self.assertIn("renderer: OpenGL (Vulkan was chosen, but the last two games", self.said)
        self.assertEqual(read(os.path.join(self.home, "renderer")), "opengl\n")
        self.assertIn("Renderer in the RS Re-ARMed Installer", read(os.path.join(self.home, "renderer-fallback.txt")))
        self.assertFalse(os.path.exists(os.path.join(self.home, "vulkan-session")))
        self.set("vulkan\n")  # chosen again: tried again
        self.assertEqual((self.start("ask"), self.said), ("vulkan", ""))

    def test_a_driver_that_crashes_as_it_is_opened(self):
        self.set("vulkan\n")
        self.assertEqual(self.start("crash in the driver"), "vulkan")
        self.assertEqual(self.start("crash in the driver"), "vulkan")
        self.assertEqual(self.start("crash in the driver"), "gl")

    def test_a_start_that_did_not_draw_with_it_says_nothing_about_it(self):
        session = os.path.join(self.home, "vulkan-session")
        self.set("vulkan\n")
        for how in ("no game", "OpenGL after all"):
            self.assertEqual(self.start(how), "vulkan")
            self.assertFalse(os.path.exists(session), how)
        self.assertEqual(self.start("crash"), "vulkan")
        for how in ("no game", "OpenGL after all"):  # (the crash before it still counts)
            self.assertEqual(self.start(how), "vulkan")
            self.assertEqual(read(session), "0\n", how)
        self.assertEqual(self.start("crash"), "vulkan")
        self.assertEqual(self.start("ask"), "gl")


class LearnAndPlay(unittest.TestCase):
    """Learn & Play's page: what its program on Linux reads, of the Mac installer's Learn & Play sheet and of Linux's
    own, in the same files of its own folder."""
    ROOT = os.path.join(HERE, "..", "..")
    # Left out, each for a reason rs_settings.py's LP_OFFERED says: the Mac game's audio, Apple's, and the one rule of
    # WirePlumber's, which the Mac game's page has
    LEFT_OUT = ("RS_AUDIO_STABLE_UIDS", "RS_AUDIO_SET_RATE", "RS_AUDIO_INPUTS_FIRST", "RS_METAL_COLORS",
                "RS_AUDIO_USB_STEADY")

    def lp_settings_c(self):
        path = os.path.join(self.ROOT, "win-x86", "app", "lp_settings.c")
        if not os.path.exists(path):
            self.skipTest("Learn & Play's source is not here (a packaged build)")
        return read(path)

    def test_every_option_offered_is_read_where_it_says(self):
        for key, source in rs_settings.LP_OFFERED.items():
            path = os.path.join(self.ROOT, source)
            if not os.path.exists(path):
                self.skipTest("the sources are not here (a packaged build)")
            self.assertIn('"%s"' % key, read(path), key)

    def test_every_option_offered_is_one_the_programs_reader_takes(self):
        src = self.lp_settings_c()
        shared = re.findall(r'"([A-Z0-9_]+)"', re.search(r"lp_options_keys\[\] = \{(.*?)\};", src, re.S).group(1))
        own = re.findall(r'"([A-Z0-9_]+)"', re.search(r"#ifdef __linux__\n.*?lp_linux_options_keys\[\] = \{(.*?)\};",
                                                      src, re.S).group(1))
        linux = {o.key for o in rs_settings.LINUX_ONLY}
        for o in rs_settings.lp_options():
            if o is rs_settings.RESOLUTION:  # (its own Rocksmith.ini's: rs_in_effect.set_resolution)
                continue
            self.assertIn(o.key, own if o.key in linux else shared, o.key)
        self.assertEqual(set(own) - set(rs_settings.RENAMED), {o.key for o in rs_settings.lp_options()} & linux)
        mods = re.findall(r'"([A-Z0-9_]+)"', re.search(r"lp_settings_keys\[\] = \{(.*?)\};", src, re.S).group(1))
        self.assertEqual(list(rs_settings.MOD_KEYS), mods)  # (the page's mods: the same list)

    def test_what_is_offered_and_left_out(self):
        offered = [o.key for o in rs_settings.lp_options()]
        self.assertEqual(set(offered), set(rs_settings.LP_OFFERED) | {"RS_RESOLUTION"})
        self.assertEqual(len(offered), len(set(offered)))
        for key in self.LEFT_OUT:
            self.assertIn(key, rs_settings.OPTION, key)
            self.assertNotIn(key, offered, key)
        self.assertEqual(set(offered) | set(self.LEFT_OUT) | {rs_settings.RENDERER.key},
                         set(rs_settings.OPTION))  # (every option is one or other)
        for key in ("RS_AUDIO_BACKEND", "RS_AUDIO_EXCLUSIVE", "RS_FULLSCREEN", "RS_D3D9_DISPLAY", "RS_AUDIO_RS_NAMES"):
            self.assertIn(key, offered)
        # the Mac game's page as it was
        self.assertNotIn("RS_D3D9_DISPLAY", [o.key for o in rs_settings.shown()])
        self.assertIn("RS_AUDIO_USB_STEADY", [o.key for o in rs_settings.shown()])
        self.assertIn("RS_LATENCY_BUFFER", [o.key for o in rs_settings.shown()])

    def test_the_macs_learn_and_play_sheet(self):
        """What the Mac installer's sheet has for Learn & Play is here but for what its program on Linux does not read,
        and what it has for the Mac game alone is not, but Mesa's own thread, which Learn & Play's window here has, and
        the latency buffer, which its start here writes."""
        if not os.path.exists(SWIFT):
            self.skipTest("the Mac installer's source is not here (a packaged build)")
        swift = read(SWIFT)
        editions = dict(re.findall(r'OptionSpec\(key: "(\w+)".*?editions: "(\w+)"', swift, re.S))
        offered = set(rs_settings.LP_OFFERED)
        for key, e in editions.items():
            if e == "mac":
                self.assertEqual(key in offered, key in ("RS_GL_MTENGINE", "RS_LATENCY_BUFFER"), key)
            else:
                self.assertEqual(key in offered, key not in self.LEFT_OUT, key)
        # the choices Learn & Play has of its own, there and here
        own = re.findall(r'OptionSpec\(key: "(\w+)"(?:(?!OptionSpec\().)*?lpKind: \.choice\(\[(.*?)\]\)', swift, re.S)
        self.assertEqual([k for k, _ in own], ["RS_WWISE_BLOCK"])
        for key, body in own:
            self.assertEqual(list(rs_settings.LP_CHOICES[key]), re.findall(r'\("([^"]*)", "([^"]*)"\)', body), key)
        lp_details = dict(re.findall(r'BuiltInMod\(key: "(\w+)"(?:(?!BuiltInMod\().)*?lpDetail: "([^"]+)"', swift, re.S))
        self.assertEqual(rs_settings.detail(rs_settings.MODS[1], True), lp_details["RS_MODS_FIXES"])

    def test_the_lines_and_words(self):
        for o in rs_settings.lp_options() + list(rs_settings.MODS):
            self.assertLessEqual(len(rs_settings.brief(o, True)), rs_settings.BRIEF_MAX, o.key)
            for word in ("Metal", "launchctl", "CoreAudio", "Retina", "Apple", "Dock", "LatencyBuffer"):
                self.assertNotIn(word, rs_settings.detail(o, True), o.key)
                self.assertNotIn(word, rs_settings.brief(o, True), o.key)
                self.assertNotIn(word, rs_settings.title(o), o.key)
            if o.key in rs_settings.OPTION:  # (none greyed: all of them work there)
                self.assertTrue(rs_settings.available(o, True), o.key)
        for key in rs_settings.LP_BRIEF:
            self.assertIn(key, rs_settings.LP_DETAIL)
        o = rs_settings.OPTION["RS_AUDIO_MIN_QUANTUM"]  # (no effect in exclusive mode, on by default there: said)
        for words in (rs_settings.brief(o, True), rs_settings.detail(o, True)):
            self.assertIn("with Exclusive mode", words)
        self.assertNotIn("Exclusive mode", rs_settings.detail(o))
        # the Mac game's page keeps its own words
        o = rs_settings.OPTION["RS_AUDIO_FRAMES"]
        self.assertEqual(rs_settings.detail(o), rs_settings.LINUX_DETAIL["RS_AUDIO_FRAMES"])
        self.assertEqual(rs_settings.brief(o), rs_settings.LINUX_BRIEF["RS_AUDIO_FRAMES"])
        self.assertEqual(rs_settings.detail(rs_settings.MODS[1]), rs_settings.MODS[1].detail)

    def test_exclusive_mode_can_be_switched_off(self):
        """Without the switch its program follows ExclusiveMode in Learn & Play's Rocksmith.ini (lp_audio.c), on as the
        Windows game comes: its page offers the default, on and off, and off is written; the Mac game's, a toggle."""
        o = rs_settings.OPTION["RS_AUDIO_EXCLUSIVE"]
        self.assertEqual(rs_settings.kind(o), o.kind)
        self.assertEqual(o.kind, ("toggle", False))
        kind = rs_settings.kind(o, True)
        self.assertEqual(kind[0], "choice")
        self.assertEqual([v for _, v in kind[1]], ["", "1", "0"])
        self.assertEqual(rs_settings.choices(o, lp=True), kind[1])
        for value in ("", "0", "1"):
            self.assertTrue(rs_settings.valid(o, value, True), value)
        self.assertFalse(rs_settings.valid(o, "2", True))
        self.assertIn("ExclusiveMode", rs_settings.detail(o, True))
        self.assertNotIn("ExclusiveMode", rs_settings.detail(o))
        for key in rs_settings.LP_CHOICES:
            self.assertIn(key, rs_settings.LP_OFFERED)
            self.assertIn(key, rs_settings.LP_DETAIL)  # (what its default is, in its words)
        lp_audio = os.path.join(self.ROOT, "linux", "lp", "lp_audio.c")
        if os.path.exists(lp_audio):
            self.assertIn("rsl_audio_exclusive_ini(", read(lp_audio))
        home = tempfile.mkdtemp(prefix="rs-settings-test-")
        self.addCleanup(shutil.rmtree, home, True)
        rs_settings.save_options(home, {"RS_AUDIO_EXCLUSIVE": "0"})
        self.assertEqual(rs_settings.read_options(home), {"RS_AUDIO_EXCLUSIVE": "0"})

    def test_every_option_once_in_its_group_or_under_advanced(self):
        rows = [o.key for g in rs_settings.GROUPS for a in (False, True) for o in rs_settings.in_group(g, a, True)]
        self.assertEqual(sorted(rows), sorted({"RS_RESOLUTION"} | set(rs_settings.LP_OFFERED)))
        groups = {g: [o.key for o in rs_settings.in_group(g, lp=True)] for g in rs_settings.GROUPS}
        self.assertEqual(groups[rs_settings.AUDIO][:4], ["RS_AUDIO_BACKEND", "RS_AUDIO_EXCLUSIVE",
                                                         "RS_AUDIO_EXCLUSIVE_OUTPUT", "RS_AUDIO_FRAMES"])
        self.assertEqual(groups[rs_settings.PICTURE][:3],
                         ["RS_GL_MTENGINE", "RS_GRAPHICS_CARD", "RS_FULLSCREEN"])
        self.assertIn("RS_D3D9_DISPLAY", [o.key for o in rs_settings.in_group(rs_settings.PICTURE, True, True)])

    def test_its_files_are_in_its_own_folder(self):
        """Saved and read in learn-play/, as its program reads them (lp_main.c: settings.env and options.env in its
        home), the Mac game's files as they were."""
        import rs_lp
        home = tempfile.mkdtemp(prefix="rs-settings-test-")
        self.addCleanup(shutil.rmtree, home, True)
        lp = rs_lp.home_of(home)
        rs_settings.save_mods_off(home, {"RS_MODS_INTRO"})
        rs_settings.save_mods_off(lp, {"RS_REARMED"})
        rs_settings.save_options(lp, {"RS_AUDIO_BACKEND": "pulse", "RS_D3D9_DISPLAY": "1280x720", "RS_FPS": "60"})
        self.assertEqual(read(os.path.join(lp, "settings.env")).splitlines()[-1], "RS_REARMED=0")
        self.assertEqual(read(os.path.join(lp, "options.env")).splitlines()[-3:],
                         ["RS_FPS=60", "RS_D3D9_DISPLAY=1280x720", "RS_AUDIO_BACKEND=pulse"])
        self.assertEqual(rs_settings.read_mods_off(lp), {"RS_REARMED"})
        self.assertEqual(rs_settings.read_options(lp), {"RS_AUDIO_BACKEND": "pulse", "RS_D3D9_DISPLAY": "1280x720",
                                                        "RS_FPS": "60"})
        self.assertEqual(rs_settings.read_mods_off(home), {"RS_MODS_INTRO"})
        self.assertFalse(os.path.exists(rs_settings.options_file(home)))


class UsbRule(unittest.TestCase):
    """Steady latency for USB audio: WirePlumber's rule, written and removed with a stand-in for the commands."""
    def setUp(self):
        self.config = tempfile.mkdtemp(prefix="rs-settings-test-")
        self.addCleanup(shutil.rmtree, self.config, True)
        self.env = {"XDG_CONFIG_HOME": self.config, "HOME": "/nowhere"}
        self.calls, self.version, self.restart = [], "Compiled with libwireplumber 0.5.18\n", 0

    def run_(self, argv, **kw):
        self.calls.append(argv[0])
        if argv[0] == "wireplumber":
            if self.version is None:
                raise FileNotFoundError(argv[0])
            return subprocess.CompletedProcess(argv, 0, self.version, "")
        return subprocess.CompletedProcess(argv, self.restart, "", "")

    def test_on_writes_the_rule_and_restarts_wireplumber_once(self):
        path = rs_settings.usb_rule_path(self.env)
        self.assertEqual(path, os.path.join(self.config, "wireplumber", "wireplumber.conf.d", "51-rs-rearmed-usb-audio.conf"))
        self.assertEqual(rs_settings.apply_usb_rule(True, self.env, self.run_), (True, None))
        self.assertEqual(read(path), rs_settings.USB_RULE)
        self.assertTrue(rs_settings.usb_rule_installed(self.env))
        self.assertEqual(self.calls, ["wireplumber", "systemctl"])
        self.assertEqual(rs_settings.apply_usb_rule(True, self.env, self.run_), (False, None))  # already so: nothing
        self.assertEqual(self.calls, ["wireplumber", "systemctl"])
        with open(path, "wb") as f:
            f.write(b"\xff\xfe\x80")  # (damaged: another's, and written again)
        self.assertFalse(rs_settings.usb_rule_installed(self.env))
        self.assertEqual(rs_settings.apply_usb_rule(True, self.env, self.run_), (True, None))
        self.assertEqual(read(path), rs_settings.USB_RULE)

    def test_off_removes_it(self):
        rs_settings.apply_usb_rule(True, self.env, self.run_)
        self.assertEqual(rs_settings.apply_usb_rule(False, self.env, self.run_), (True, None))
        self.assertFalse(os.path.exists(rs_settings.usb_rule_path(self.env)))
        self.calls = []
        self.assertEqual(rs_settings.apply_usb_rule(False, self.env, self.run_), (False, None))
        self.assertEqual(self.calls, [])

    def test_no_rule_for_an_older_wireplumber_or_none(self):
        self.version = "wireplumber\nCompiled with libwireplumber 0.4.8\nLinked with libwireplumber 0.4.8\n"
        changed, note = rs_settings.apply_usb_rule(True, self.env, self.run_)
        self.assertFalse(changed)
        self.assertIn("0.4.8", note)
        self.version = None
        changed, note = rs_settings.apply_usb_rule(True, self.env, self.run_)
        self.assertFalse(changed)
        self.assertIn("not found", note)
        self.assertFalse(os.path.exists(rs_settings.usb_rule_path(self.env)))

    def test_a_wireplumber_that_did_not_restart_is_said(self):
        self.restart = 1
        changed, note = rs_settings.apply_usb_rule(True, self.env, self.run_)
        self.assertTrue(changed)
        self.assertIn("plugged in again", note)

    CARDS = (" 0 [Generic        ]: HDA-Intel - HD-Audio Generic\n"
             "                      HD-Audio Generic at 0x803c0000 irq 68\n"
             " 2 [Adapter        ]: USB-Audio - Rocksmith USB Guitar Adapter\n"
             "                      Hercules Rocksmith USB Guitar Adapter at usb-0000:04:00.3-1.2, full speed\n"
             " 3 [Blender        ]: USB-Audio - Blender\n"
             "                      TC-Helicon Blender at usb-0000:04:00.3-1.3, high speed\n")

    def cards(self, text):
        path = os.path.join(self.config, "cards")
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return path

    def test_the_usb_audio_devices_plugged_in(self):
        self.assertEqual(rs_settings.usb_audio_devices(self.cards(self.CARDS)), ["Rocksmith USB Guitar Adapter", "Blender"])
        self.assertEqual(rs_settings.usb_audio_devices(self.cards("--- no soundcards ---\n")), [])
        self.assertEqual(rs_settings.usb_audio_devices(os.path.join(self.config, "none")), [])

    def test_suggested_while_a_usb_device_is_in_and_the_player_has_not_chosen(self):
        home = tempfile.mkdtemp(prefix="rs-settings-home-")
        self.addCleanup(shutil.rmtree, home, True)
        cards = self.cards(self.CARDS)
        suggested = lambda: rs_settings.usb_rule_suggested(home, self.env, self.run_, cards)  # noqa: E731
        self.assertEqual(suggested(), ["Rocksmith USB Guitar Adapter", "Blender"])
        self.version = "Compiled with libwireplumber 0.4.8\n"
        self.assertEqual(suggested(), [])
        self.version = None
        self.assertEqual(suggested(), [])
        self.version = "Compiled with libwireplumber 0.5.18\n"
        rs_settings.save_options(home, {rs_settings.USB_RULE_KEY: "0"})  # the window's No Thanks
        self.assertEqual(suggested(), [])
        rs_settings.save_options(home, {})
        rs_settings.apply_usb_rule(True, self.env, self.run_)  # in place already
        self.assertEqual(suggested(), [])
        rs_settings.apply_usb_rule(False, self.env, self.run_)
        self.assertEqual(suggested(), ["Rocksmith USB Guitar Adapter", "Blender"])
        self.cards(self.CARDS.split(" 2 [")[0])
        self.assertEqual(suggested(), [])

    def test_the_rule_is_for_usb_nodes(self):
        self.assertIn('node.name = "~alsa_(input|output)[.]usb-.*"', rs_settings.USB_RULE)
        self.assertIn("api.alsa.disable-tsched = false", rs_settings.USB_RULE)
        self.assertIn("api.alsa.disable-batch = true", rs_settings.USB_RULE)


class TheOutputsList(unittest.TestCase):
    """The ALSA output's list (rs_settings.alsa_outputs): every card's outputs as ALSA lists them, a monitor's with
    its name, in the values the game takes (linux/src/audio_exclusive.c: output_named)."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        with open(os.path.join(self.tmp.name, "cards"), "w") as f:
            f.write(" 0 [Loopback       ]: Loopback - Loopback\n                      Loopback 1\n"
                    " 1 [NVidia         ]: HDA-Intel - HDA NVidia\n                      HDA NVidia at 0xfc080000 irq 17\n"
                    " 2 [Generic        ]: HDA-Intel - HD-Audio Generic\n                      HD-Audio Generic at 0xfc\n"
                    " 3 [Blender        ]: USB-Audio - Blender\n                      TC-Helicon Blender at usb-1\n")
        with open(os.path.join(self.tmp.name, "pcm"), "w") as f:
            f.write("00-00: Loopback PCM : Loopback PCM : playback 8 : capture 8\n"
                    "01-03: HDMI 0 : HDMI 0 : playback 1\n"
                    "01-07: HDMI 1 : HDMI 1 : playback 1\n"
                    "01-08: HDMI 2 : HDMI 2 : playback 1\n"
                    "02-00: ALC1220 Analog : ALC1220 Analog : playback 1 : capture 1\n"
                    "02-02: ALC1220 Alt Analog : ALC1220 Alt Analog : capture 1\n"
                    "03-00: USB Audio : USB Audio : playback 1 : capture 1\n")
        self.asked = []

    def tearDown(self):
        self.tmp.cleanup()

    def display(self, card, device):
        self.asked.append((card, device))
        return {(1, 3): (False, ""), (1, 7): (True, "DELL U2720Q"), (1, 8): (None, "")}[(card, device)]

    def test_every_output_by_a_short_name_the_disconnected_last(self):
        self.assertEqual(rs_settings.alsa_outputs(self.tmp.name, self.display), [
            ("DELL U2720Q (HDMI 1)", "NVidia,7"),
            ("HDMI 2", "NVidia,8"),  # (one whose card can't say)
            ("ALC1220 Analog", "Generic,0"),
            ("Blender", "Blender,0"),  # (a USB device's one output: its name)
            ("HDMI 0 (disconnected)", "NVidia,3")])
        # only a display's outputs are asked about, and not the loopback card, which plays nowhere, nor a recording
        self.assertEqual(self.asked, [(1, 3), (1, 7), (1, 8)])

    def test_outputs_of_the_same_name_on_two_cards_say_their_card(self):
        with open(os.path.join(self.tmp.name, "cards"), "a") as f:
            f.write(" 4 [Generic_1      ]: HDA-Intel - HD-Audio Generic\n                      HD-Audio Generic at 0\n")
        with open(os.path.join(self.tmp.name, "pcm"), "a") as f:
            f.write("04-03: HDMI 0 : HDMI 0 : playback 1\n")
        titles = [t for t, _ in rs_settings.alsa_outputs(self.tmp.name, lambda card, device: (False, ""))]
        self.assertIn("HDA NVidia HDMI 0 (disconnected)", titles)
        self.assertIn("HD-Audio Generic HDMI 0 (disconnected)", titles)

    def test_no_sound_cards_no_outputs(self):
        self.assertEqual(rs_settings.alsa_outputs(os.path.join(self.tmp.name, "none"), self.display), [])

    def test_the_page_offers_automatic_first_and_keeps_a_value_it_did_not_find(self):
        o = rs_settings.OPTION["RS_AUDIO_EXCLUSIVE_OUTPUT"]
        found = [("Blender: USB Audio", "Blender,0")]
        with mock.patch.object(rs_settings, "alsa_outputs", lambda: list(found)):
            self.assertEqual(rs_settings.choices(o, "Blender,0")[1:], found)
            pairs = rs_settings.choices(o, "3")
        self.assertEqual(pairs[0][1], "")
        self.assertEqual(pairs[0], ("Automatic", ""))
        self.assertEqual(pairs[-1], ("3 (not found)", "3"))
        v = rs_settings.valid
        self.assertTrue(v(o, "NVidia,3") and v(o, "3") and v(o, "hw:1,3") and v(o, "Blender"))
        self.assertFalse(v(o, "a\nb") or v(o, "A=B"))

    def test_the_graphics_cards_list(self):
        o = rs_settings.OPTION["RS_GRAPHICS_CARD"]
        with mock.patch.object(rs_settings.rs_cards, "cards", lambda: []):
            self.assertEqual(rs_settings.choices(o), [("Automatic", "")])
            self.assertEqual([v for _, v in rs_settings.choices(o, "10de:1e07")], ["", "10de:1e07"])
        self.assertTrue(rs_settings.valid(o, "10de:1e07@0000:65:00.0") and rs_settings.valid(o, ""))
        self.assertFalse(rs_settings.valid(o, "GeForce"))

    def test_the_cards_own_words_where_alsa_lib_is(self):
        # this machine's: a card it hasn't got, or alsa-lib missing (a Mac), is "can't tell", never an error
        self.assertEqual(rs_settings.alsa_display(99, 3), (None, ""))


if __name__ == "__main__":
    unittest.main()
