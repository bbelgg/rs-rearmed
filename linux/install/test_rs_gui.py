#!/usr/bin/env python3
"""linux/install/rs_gui.py: the installer's window and its Settings and switches page, built for real with GTK 3 in a
made-up home: the page of each game, what it writes and where, the button with Learn & Play chosen, and the step line
as a setup's output comes. Needs PyGObject and a display (xvfb-run on a machine with none); skips without them.

    xvfb-run -a python3 linux/install/test_rs_gui.py
"""
import os
import re
import shutil
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

try:
    import gi
    gi.require_version("Gtk", "3.0")
    gi.require_version("Gdk", "3.0")
    from gi.repository import GLib, Gtk
    GTK = Gtk.init_check(sys.argv[:1])[0]
except (ImportError, ValueError):
    GTK = False

if GTK:
    import rs_gui
import rs_lp  # noqa: E402
import rs_mac  # noqa: E402
import rs_settings  # noqa: E402


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


@unittest.skipUnless(GTK, "no GTK 3 for Python, or no display")
class Arm64(unittest.TestCase):
    """The Game list on arm64 Linux: both games where the AppImage has the Mac game's part, Learn & Play alone where
    it hasn't (today's release); the Mac game's text says it is built here."""

    def window(self, mac_part):
        home = tempfile.mkdtemp(prefix="rs-gui-test-")
        self.addCleanup(shutil.rmtree, home, True)
        for patch in (mock.patch.object(rs_lp, "offered", return_value=True),
                      mock.patch.object(rs_settings, "usb_rule_suggested", return_value=[]),
                      mock.patch.object(rs_gui.rs_install, "MACHINE", "aarch64"),
                      mock.patch.object(rs_mac, "find_host", lambda: "/host" if mac_part else None)):
            patch.start()
            self.addCleanup(patch.stop)
        win = rs_gui.Installer(home)
        self.addCleanup(win.destroy)
        return win

    def test_with_the_mac_games_part(self):
        win = self.window(True)
        ids = [r[1] for r in win.game.get_model()]
        self.assertEqual(ids, ["mac", "learnplay"])
        self.assertEqual(win.game.get_active_id(), "mac")
        text = win.what_happens()
        self.assertIn("builds the game for this PC", text)
        self.assertIn("clang or gcc", text)
        self.assertIn("about 15 minutes", text)
        self.assertIn("a few hours on a Raspberry Pi", text)
        self.assertIn("6.4 GB", text)

    def test_without_it_learn_and_play_alone(self):
        win = self.window(False)
        self.assertEqual([r[1] for r in win.game.get_model()], ["learnplay"])
        self.assertEqual(win.game.get_active_id(), "learnplay")
        text = win.what_happens()
        self.assertIn("a few hours on a Raspberry Pi", text)
        self.assertIn("arm64 is a beta", text)


@unittest.skipUnless(GTK, "no GTK 3 for Python, or no display")
class Window(unittest.TestCase):
    def setUp(self):
        self.home = tempfile.mkdtemp(prefix="rs-gui-test-")
        self.addCleanup(shutil.rmtree, self.home, True)
        self.lp = rs_lp.home_of(self.home)
        # (Learn & Play offered, as by an AppImage with its part; no WirePlumber rule asked about)
        for patch in (mock.patch.object(rs_lp, "offered", return_value=True),
                      mock.patch.object(rs_settings, "usb_rule_suggested", return_value=[])):
            patch.start()
            self.addCleanup(patch.stop)
        self.win = rs_gui.Installer(self.home)
        self.addCleanup(self.win.destroy)

    def choose(self, game):
        self.win.game.set_active_id(game)
        self.assertEqual(self.win.learn_play(), game == "learnplay")

    def save(self, page, before=None):
        """PAGE run as a person would, BEFORE(page) done to it, then Save; whether it saved."""
        def press():
            if before:
                before(page)
            page.response(Gtk.ResponseType.OK)
            return False
        GLib.idle_add(press)
        try:
            return page.run_page()
        finally:
            page.destroy()

    def test_the_button_is_there_for_either_game(self):
        for game in ("mac", "learnplay", "mac"):
            self.choose(game)
            self.assertTrue(self.win.settings.get_sensitive(), game)
        self.choose("learnplay")
        self.win.child = object()  # (a run: nothing to change while it goes)
        self.win.update_buttons()
        self.assertFalse(self.win.settings.get_sensitive())
        self.win.child = None
        self.win.update_buttons()
        self.assertTrue(self.win.settings.get_sensitive())

    def test_what_learn_and_play_needs(self):
        self.choose("learnplay")
        text = self.win.what_happens()
        for words in ("5.5 GB", "2 GB free", "about 40 minutes", "clang or gcc"):
            self.assertIn(words, text)
        self.assertNotIn("not released", text)
        self.assertNotIn("beta", text)

    def test_learn_and_plays_page_has_what_its_program_reads(self):
        self.choose("learnplay")
        page = self.win.settings_page()
        self.addCleanup(page.destroy)
        self.assertTrue(page.lp)
        self.assertEqual(page.home, self.lp)
        self.assertEqual(set(page.controls), set(rs_settings.LP_OFFERED))
        self.assertEqual(list(page.mods), list(rs_settings.MOD_KEYS))
        self.assertTrue(all(c.is_sensitive() for c in page.controls.values()))  # (none greyed: all work there)
        for key in ("RS_LATENCY_BUFFER", "RS_METAL_MSAA", "RS_AUDIO_USB_STEADY", "RS_AUDIO_INPUT_LEAN"):
            self.assertNotIn(key, page.controls)
        self.assertIn(self.lp, page.mods["RS_MODS_INTRO"].get_tooltip_text())

    def test_the_mac_games_page_is_as_it_was(self):
        page = self.win.settings_page()
        self.addCleanup(page.destroy)
        self.assertFalse(page.lp)
        self.assertEqual(page.home, self.home)
        self.assertEqual(set(page.controls), {o.key for o in rs_settings.shown()})

    def test_learn_and_plays_page_writes_its_own_files_and_leaves_the_usb_rule(self):
        os.makedirs(self.lp)
        with open(os.path.join(self.lp, "options.env"), "w") as f:
            f.write("RS_METAL_HUD=1\nRS_FPS=30\n")  # (the game's own menu writes the overlay's line: it is kept)

        def change(page):
            page.mods["RS_MODS_INTRO"].set_active(False)
            page.controls["RS_AUDIO_BACKEND"].set_active_id("pulse")
            page.controls["RS_D3D9_DISPLAY"].set_text("1280x720")
            page.controls["RS_FPS"].set_text("")
        self.choose("learnplay")
        with mock.patch.object(rs_settings, "apply_usb_rule") as rule:
            self.assertTrue(self.save(self.win.settings_page(), change))
        rule.assert_not_called()
        self.assertEqual(rs_settings.read_mods_off(self.lp), {"RS_MODS_INTRO"})
        self.assertEqual(rs_settings.read_options(self.lp), {"RS_METAL_HUD": "1", "RS_D3D9_DISPLAY": "1280x720",
                                                             "RS_AUDIO_BACKEND": "pulse"})
        self.assertFalse(os.path.exists(rs_settings.settings_file(self.home)))
        self.assertFalse(os.path.exists(rs_settings.options_file(self.home)))
        page = self.win.settings_page()  # (opened again: where it was left)
        self.addCleanup(page.destroy)
        self.assertFalse(page.mods["RS_MODS_INTRO"].get_active())
        self.assertEqual(page.controls["RS_AUDIO_BACKEND"].get_active_id(), "pulse")
        self.assertEqual(page.controls["RS_D3D9_DISPLAY"].get_text(), "1280x720")

    def test_learn_and_plays_exclusive_mode_is_written_off(self):
        """Its default is the game's Rocksmith.ini's ExclusiveMode, on as the game comes: Off is a line of its own."""
        self.choose("learnplay")
        page = self.win.settings_page()
        self.addCleanup(page.destroy)
        control = page.controls["RS_AUDIO_EXCLUSIVE"]
        self.assertIsInstance(control, Gtk.ComboBoxText)
        self.assertEqual(control.get_active_id(), "default")
        self.assertTrue(self.save(self.win.settings_page(),
                                  lambda page: page.controls["RS_AUDIO_EXCLUSIVE"].set_active_id("0")))
        self.assertEqual(rs_settings.read_options(self.lp), {"RS_AUDIO_EXCLUSIVE": "0"})
        again = self.win.settings_page()
        self.addCleanup(again.destroy)
        self.assertEqual(again.controls["RS_AUDIO_EXCLUSIVE"].get_active_id(), "0")
        again.reset()
        self.assertEqual(again.controls["RS_AUDIO_EXCLUSIVE"].get_active_id(), "default")
        # the Mac game's page: the check box it was
        self.choose("mac")
        mac = self.win.settings_page()
        self.addCleanup(mac.destroy)
        self.assertIsInstance(mac.controls["RS_AUDIO_EXCLUSIVE"], Gtk.CheckButton)

    def test_the_usb_suggestion_names_the_page_with_the_switch(self):
        with mock.patch.object(rs_settings, "usb_rule_suggested", return_value=["An Interface"]), \
                mock.patch.object(self.win, "is_set_up", return_value=True), \
                mock.patch.object(self.win, "show_guide") as guide:
            for game in ("mac", "learnplay"):
                self.choose(game)
                self.assertTrue(self.win.suggest_usb_steady())
                words = guide.call_args[0][1]
                self.assertIn("Settings and switches can change it later", words, game)
                self.assertEqual("The Mac game's Settings and switches" in words, game == "learnplay", game)

    def test_the_mac_games_page_still_writes_the_usb_rule(self):
        with mock.patch.object(rs_settings, "apply_usb_rule", return_value=(False, None)) as rule:
            self.assertTrue(self.save(self.win.settings_page(),
                                      lambda page: page.controls["RS_AUDIO_FRAMES"].set_text("128")))
        rule.assert_called_once_with(False)
        self.assertEqual(rs_settings.read_options(self.home), {"RS_AUDIO_FRAMES": "128"})
        self.assertFalse(os.path.exists(self.lp))

    def test_the_step_line_follows_the_setups_sections(self):
        self.win.said = []
        self.win.line("progress 0.42 Copying the game files… 2.1 GB of 5.8 GB")
        self.assertEqual((self.win.step.get_text(), self.win.detail.get_text()), ("Copying the game files…",
                                                                                   "2.1 GB of 5.8 GB"))
        self.win.line("== Building the game (translating it the first time takes most of the time; a stopped run "
                      "continues)")
        self.assertEqual((self.win.step.get_text(), self.win.detail.get_text()), ("Building the game…", ""))
        self.win.line("msvcr100: translating")
        self.assertEqual(self.win.step.get_text(), "Building the game…")
        self.win.line("progress 0.10 Building the game… 1 of 6")
        self.assertEqual((self.win.step.get_text(), self.win.detail.get_text()), ("Building the game…", "1 of 6"))
        self.win.line("== Installing")
        self.assertEqual(self.win.step.get_text(), "Installing…")
        log = self.win.log.get_buffer()
        text = log.get_text(log.get_start_iter(), log.get_end_iter(), False)
        self.assertIn("== Building the game (translating", text)  # (the log keeps the whole line)

    def test_the_mac_games_build_is_a_step_too(self):
        # (rs_mac.py's section, on arm64: the step line as Learn & Play's build has it)
        self.assertEqual(rs_gui.section_step("== Building the Mac game for this PC (this can take hours on a small "
                                             "PC)"), "Building the game…")

    def test_section_step(self):
        # (the Mac installer's titles of the same steps)
        self.assertEqual(rs_gui.section_step("== The Windows game (Learn & Play)"), "Downloading the Windows game…")
        self.assertEqual(rs_gui.section_step("== Microsoft libraries"), "Getting Microsoft libraries…")
        self.assertEqual(rs_gui.section_step("== The app's own copy of the game files"), "Copying the game files…")
        self.assertEqual(rs_gui.section_step("== Code image"), "Code image…")
        self.assertIsNone(rs_gui.section_step("game: /somewhere"))
        self.assertIsNone(rs_gui.section_step("=="))
        self.assertIsNone(rs_gui.section_step("progress 0.5 Copying… 1 of 2"))

    def test_each_section_is_a_step_of_the_mac_installers(self):
        swift = os.path.join(HERE, "..", "..", "tools", "installer", "RSReARMedInstaller.swift")
        if not os.path.exists(swift):
            self.skipTest("the Mac installer's source is not here (a packaged build)")
        lp_steps = re.search(r'game == "learnplay" \{(.*?)\]', read(swift), re.S).group(1)
        titles = re.findall(r'\("([^"]+)",\s+Steps\.windows', lp_steps)
        sections = re.findall(r'say\("(== [^"]*)"\)', read(os.path.join(HERE, "rs_lp.py")))
        self.assertEqual(len(sections), 7)
        for line in sections:
            self.assertIn(rs_gui.section_step(line)[:-1], titles, line)


if __name__ == "__main__":
    unittest.main()
