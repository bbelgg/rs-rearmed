#!/usr/bin/env python3
"""linux/install/rs_gui.py: the installer's window and its Settings and switches page, built for real with GTK 3 in a
made-up home: the page of each game, what it writes and where, the button with Learn & Play chosen, the step line
as a setup's output comes, and the third-party mods' page and offer. Needs PyGObject and a display with a screen
(xvfb-run on a machine with none); skips without them.

    GDK_BACKEND=x11 xvfb-run -a python3 linux/install/test_rs_gui.py

(GDK_BACKEND: GTK 3 draws on the Wayland session of a logged-in user before xvfb-run's X, and a session whose screen is
off has no monitor, where a list gets no size.)
"""
import gc
import json
import os
import re
import shutil
import sys
import tempfile
import threading
import time
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

try:
    import gi
    gi.require_version("Gtk", "3.0")
    gi.require_version("Gdk", "3.0")
    from gi.repository import Gdk, GLib, Gtk
    GTK = Gtk.init_check(sys.argv[:1])[0] and Gdk.Display.get_default().get_n_monitors() > 0
except (ImportError, ValueError):
    GTK = False

if GTK:
    import rs_android
    import rs_dropdown
    import rs_gui
    import rs_mods
import rs_cards  # noqa: E402
import rs_install  # noqa: E402
import rs_lp  # noqa: E402
import rs_mac  # noqa: E402
import rs_settings  # noqa: E402
from rs_install import Failure, Release  # noqa: E402


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


@unittest.skipUnless(GTK, "no GTK 3 for Python, or no display")
class Arm64(unittest.TestCase):
    """The Game list on arm64 Linux: both games where the AppImage has the Mac game's part (a release's has), Learn &
    Play alone where it hasn't (MAC_GAME=0); the Mac game's text says it is built here."""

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
        self.assertIn("about 20 minutes on an M1 MacBook Air", text)
        self.assertIn("arm64 is a beta", text)
        self.assertIn("6.4 GB", text)

    def test_without_it_learn_and_play_alone(self):
        win = self.window(False)
        self.assertEqual([r[1] for r in win.game.get_model()], ["learnplay"])
        self.assertEqual(win.game.get_active_id(), "learnplay")
        text = win.what_happens()
        self.assertIn("On a Raspberry Pi 5 the whole setup takes about 4 hours", text)
        self.assertIn("arm64 is a beta", text)


    def test_steam_missing_opens_the_install_guide(self):
        # (Steam's website has nothing for arm64)
        win = self.window(True)
        win.line("guide\tsteam-missing\t%s\t%s" % rs_gui.rs_install.GUIDE_ARM64["steam-missing"])
        self.assertEqual(win.guide_action.get_label(), "Open the Guide")
        with mock.patch.object(win, "child", mock.Mock()), mock.patch.object(win, "open_uri") as opened:
            win.guide_clicked(None)
        opened.assert_called_once_with("https://github.com/bbelgg/rs-rearmed/blob/main/docs/linux/INSTALL.md#arm64-beta")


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

    def test_the_build_folder_and_the_clean_up_are_for_a_game_built_here(self):
        rows = (self.win.build_label, self.win.build_row, self.win.cleanup)
        with mock.patch.object(rs_install, "MACHINE", "x86_64"):
            for game, there in (("learnplay", True), ("mac", False), ("learnplay", True)):
                self.choose(game)
                self.assertEqual([w.get_visible() for w in rows], [there] * 3, game)
                self.assertTrue(self.win.place_row.get_visible(), game)
                self.assertEqual(self.win.install.get_label(), "Build & Install" if there else "Install")
                self.assertEqual("--build-dir" in self.win.command("install"), there)
        with mock.patch.object(rs_install, "MACHINE", "aarch64"):
            self.choose("mac")
            self.assertEqual([w.get_visible() for w in rows], [True] * 3)

    def test_the_build_folder_as_the_setup_gets_it(self):
        self.choose("learnplay")

        def given():
            argv = self.win.command("install")
            return argv[argv.index("--build-dir") + 1]
        self.assertEqual(self.win.build_dir.get_text(), rs_install.tilde(os.path.join(self.lp, "build")))
        self.assertEqual(given(), "home")
        self.win.build_dir.set_text("/mnt/disk")  # (a folder of the installer's own in it, as on the Mac)
        self.assertEqual(given(), "/mnt/disk/rs-rearmed-build")
        self.win.build_dir.set_text("/mnt/disk/rs-rearmed-build/")
        self.assertEqual(given(), "/mnt/disk/rs-rearmed-build")
        self.win.build_dir.set_text("")
        self.assertEqual(given(), "home")
        self.assertNotIn("--delete-build", self.win.command("install"))
        self.win.cleanup.set_active(True)
        self.assertIn("--delete-build", self.win.command("install"))
        self.assertFalse({"--build-dir", "--delete-build"} & set(self.win.command("refresh")))
        # the last setup's, one given with RS_BUILD_DIR too, stays as it is
        os.makedirs(self.lp)
        for name, text in (("build-dir", "/srv/build/win-x86\n"), ("build-deleted", "")):
            with open(os.path.join(self.lp, name), "w") as f:
                f.write(text)
        self.win.load_places()
        self.assertEqual((self.win.build_dir.get_text(), given()), ("/srv/build", "/srv/build"))
        self.assertTrue(self.win.cleanup.get_active())

    def test_a_build_folder_with_a_space_starts_nothing(self):
        self.choose("learnplay")
        self.win.build_dir.set_text("/mnt/My Disk")
        with mock.patch.object(rs_gui, "alert") as alert, mock.patch.object(rs_gui.subprocess, "Popen") as run:
            self.win.start("install")
        run.assert_not_called()
        self.assertEqual(alert.call_args[0][1], "Choose a folder without spaces")

    def test_the_game_files_place(self):
        for game, home, folder, given in (("mac", self.home, "/mnt/d/RS Re-ARMed", "/mnt/d/RS Re-ARMed"),
                                          ("learnplay", self.lp, "/mnt/d/RS Re-ARMed/learn-play",
                                           "/mnt/d/RS Re-ARMed")):
            self.choose(game)
            self.assertEqual(self.win.place.get_active_id(), "home")
            self.assertNotIn("--game-files", self.win.command("refresh"))
            with mock.patch.object(self.win, "choose_folder", return_value=None):
                self.win.pick_place()  # (cancelled)
            self.assertEqual(self.win.place.get_active_id(), "home")
            with mock.patch.object(self.win, "choose_folder", return_value="/mnt/d"):
                self.win.pick_place()
            self.assertEqual(self.win.place.get_active_id(), folder)
            for what in ("install", "refresh"):
                argv = self.win.command(what)
                self.assertEqual(argv[argv.index("--game-files") + 1], given)
            # a copy that is there, its drive not connected
            os.makedirs(home, exist_ok=True)
            os.symlink(folder + "/game", os.path.join(home, "game"))
            self.win.load_places()
            self.assertEqual(self.win.place.get_active_id(), folder)
            self.assertNotIn("--game-files", self.win.command("refresh"))
            self.assertIn("Connect the drive", self.win.what_happens())
            self.win.place.set_active_id("home")
            argv = self.win.command("refresh")
            self.assertEqual(argv[argv.index("--game-files") + 1], "home")
            os.unlink(os.path.join(home, "game"))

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
        for words in ("5.5 GB", "2 GB free", "about 8 minutes", "clang or gcc"):
            self.assertIn(words, text)
        self.assertNotIn("not released", text)
        self.assertNotIn("beta", text)

    def test_learn_and_plays_page_has_what_its_program_reads(self):
        self.choose("learnplay")
        page = self.win.settings_page()
        self.addCleanup(page.destroy)
        self.assertTrue(page.lp)
        self.assertEqual(page.home, self.lp)
        self.assertEqual(set(page.controls) | {"RS_GRAPHICS_CARD"},  # (there with more than one card)
                         ({"renderer"} if rs_settings.has_vulkan() else set()) | {"RS_RESOLUTION"}
                         | set(rs_settings.LP_OFFERED))
        self.assertEqual(list(page.mods), list(rs_settings.MOD_KEYS))
        # (none greyed, as all work there, but the sound system: exclusive mode is on as the game comes. And the
        # resolution, which is a line of the game's own file, not there yet)
        self.assertEqual([k for k, c in page.controls.items() if not c.is_sensitive()],
                         ["RS_AUDIO_BACKEND", "RS_RESOLUTION"])
        for key in ("RS_AUDIO_USB_STEADY", "RS_AUDIO_STABLE_UIDS"):
            self.assertNotIn(key, page.controls)
        self.assertIn(self.lp, page.mods["RS_MODS_INTRO"].get_tooltip_text())

    def rows(self):
        """Which of the window's own choices have a row, and whether the settings' button is in one of its own."""
        there = {key for key, row in self.win.choice_rows.items() if row.get_visible()}
        self.assertEqual(self.win.options_row.get_visible(), "renderer" not in there)
        return there

    def test_the_renderer_is_in_the_window(self):
        """As in the Mac installer's: each game's own, in its file as soon as it is chosen, with the rest as it was."""
        self.assertEqual(self.rows(), {"renderer"} if rs_settings.has_vulkan() else set())
        renderer = self.win.choices["renderer"]
        with mock.patch.object(rs_settings, "has_vulkan", return_value=True):
            for game, home in (("mac", self.home), ("learnplay", self.lp)):
                rs_settings.save_options(home, {"RS_FPS": "60"})
                self.win.game.set_active_id("learnplay" if game == "mac" else "mac")
                self.choose(game)
                self.assertIn("renderer", self.rows())
                self.assertEqual(renderer.get_active_id(), "default")
                self.assertFalse(os.path.exists(rs_settings.renderer_file(home)))  # (showing a game writes nothing)
                self.assertIn(rs_settings.renderer_file(home), renderer.get_tooltip_text())
                renderer.set_active_id("vulkan")
                self.assertEqual(rs_settings.read_options(home), {"RS_FPS": "60", "renderer": "vulkan"})
            renderer.set_active_id("default")  # Learn & Play's alone goes back
            self.assertEqual(read(rs_settings.renderer_file(self.lp)), "opengl\n")
            self.choose("mac")
            self.assertEqual(renderer.get_active_id(), "vulkan")
            # Settings and switches has it too: the same setting, which Cancel leaves and Save changes in the window
            for answer, chosen in ((Gtk.ResponseType.CANCEL, "vulkan"), (Gtk.ResponseType.OK, "default")):
                page = self.win.settings_page()
                self.addCleanup(page.destroy)
                self.assertEqual(page.controls["renderer"].get_active_id(), "vulkan")

                def press():
                    page.controls["renderer"].set_active_id("default")
                    page.response(answer)
                    return False
                GLib.idle_add(press)
                with mock.patch.object(self.win, "settings_page", return_value=page):
                    self.win.show_settings(None)
                self.assertEqual(renderer.get_active_id(), chosen)
                self.assertEqual(rs_settings.read_options(self.home).get("renderer", "default"), chosen)
            renderer.set_active_id("vulkan")
            # a game that went back to OpenGL by itself, with the window open: seen when the user is back in it
            with open(rs_settings.renderer_file(self.home), "w") as f:
                f.write("opengl\n")
            self.win.load_choices(changed_only=True)
            self.assertEqual(renderer.get_active_id(), "default")

    def test_opengls_threads_are_under_the_renderer(self):
        """On the page alone, greyed with Vulkan, and kept as they were set."""
        self.assertFalse(hasattr(self.win, "threads"))
        key, both = "RS_GL_MTENGINE", {"RS_GL_MTENGINE": "1", "renderer": "vulkan"}
        with mock.patch.object(rs_settings, "has_vulkan", return_value=True):
            for game, home in (("mac", self.home), ("learnplay", self.lp)):
                page = self.page(game)
                renderer, threads = page.controls["renderer"], page.controls[key]
                threads.set_active(True)
                renderer.set_active_id("vulkan")
                self.assertEqual((threads.is_sensitive(), threads.get_active()), (False, True))
                self.assertEqual(page.lines[key].hint.get_text(), "For OpenGL only.")
                self.assertTrue(self.save(page))
                self.assertEqual({k: rs_settings.read_options(home).get(k) for k in both}, both)
                page = self.page(game)
                renderer, threads = page.controls["renderer"], page.controls[key]
                self.assertEqual((threads.is_sensitive(), threads.get_active()), (False, True))
                renderer.set_active_id("default")
                self.assertEqual((threads.is_sensitive(), threads.get_active()), (True, True))
                page.reset()
                self.assertEqual((threads.is_sensitive(), threads.get_active()), (True, False))

    def test_the_graphics_cards_are_this_pcs(self):
        """On each game's page, not in the window, there with two cards or one chosen: the cards here, and the one set
        where it was taken out. A choice made earlier, in the window, is the page's."""
        amd = {"id": "1002:67b1", "at": "0000:03:00.0", "driver": "amdgpu", "node": "/dev/dri/renderD128"}
        nvidia = {"id": "10de:1e07", "at": "0000:65:00.0", "driver": "nvidia", "node": "/dev/dri/renderD129"}
        key = "RS_GRAPHICS_CARD"
        self.assertNotIn(key, self.win.choices)
        for game, home in (("mac", self.home), ("learnplay", self.lp)):
            with mock.patch.object(rs_cards, "cards", return_value=[amd]):
                self.assertNotIn(key, self.page(game).controls)
            with mock.patch.object(rs_cards, "cards", return_value=[amd, nvidia]):
                page = self.page(game)
                control = page.controls[key]
                self.assertEqual([r[1] for r in control.get_model()], ["default", "1002:67b1", "10de:1e07"])
                self.assertTrue(self.save(page, lambda page: page.controls[key].set_active_id("10de:1e07")))
                self.assertEqual(rs_settings.read_options(home), {key: "10de:1e07"})
            with mock.patch.object(rs_cards, "cards", return_value=[amd]):  # taken out: still the choice
                control = self.page(game).controls[key]
                self.assertEqual(control.get_active_id(), "10de:1e07")
                self.assertIn("not found", control.get_active_text())
                self.assertTrue(self.save(self.win.settings_page(), lambda page: None))
                self.assertEqual(rs_settings.read_options(home), {key: "10de:1e07"})
                # Automatic: nothing is written
                self.assertTrue(self.save(self.win.settings_page(), lambda page: page.controls[key].set_active(0)))
                self.assertEqual(rs_settings.read_options(home), {})

    def test_the_close_button_is_for_a_window_without_an_x(self):
        self.assertEqual(self.win.close_button.get_visible(), rs_gui.no_title_bars())
        for env, there in (({}, False), ({"XDG_CURRENT_DESKTOP": "KDE"}, False),
                           ({"XDG_CURRENT_DESKTOP": "gamescope"}, True),
                           ({"GAMESCOPE_WAYLAND_DISPLAY": "gamescope-0"}, True)):
            self.assertEqual(rs_gui.no_title_bars(env), there, env)
            with mock.patch.object(rs_gui, "no_title_bars", return_value=there):
                win = rs_gui.Installer(self.home)
                self.addCleanup(win.destroy)
                self.assertEqual(win.close_button.get_visible(), there)

    def test_closing_while_a_setup_runs_asks_first(self):
        """The window's X (delete-event): Keep Going leaves both as they are."""
        with mock.patch.object(rs_gui.Gtk, "main_quit") as quit, mock.patch.object(self.win, "stop") as stop, \
                mock.patch.object(rs_gui.Gtk, "MessageDialog") as ask:
            self.win.child = object()
            ask.return_value.run.return_value = Gtk.ResponseType.CANCEL
            self.assertTrue(self.win.emit("delete-event", rs_gui.Gdk.Event.new(rs_gui.Gdk.EventType.DELETE)))
            self.assertFalse(quit.called or stop.called)
            ask.return_value.run.return_value = Gtk.ResponseType.OK
            self.assertFalse(self.win.closing())
            self.assertTrue(quit.called and stop.called)
            self.win.child = None

    def test_the_choices_wait_while_a_setup_runs(self):
        self.win.child = object()
        self.win.update_buttons()
        self.assertFalse(any(c.get_sensitive() for c in self.win.choices.values()))
        self.win.child = None
        self.win.update_buttons()
        self.assertTrue(all(c.get_sensitive() for c in self.win.choices.values()))

    def test_a_choice_that_cannot_be_saved(self):
        renderer = self.win.choices["renderer"]
        with mock.patch.object(rs_settings, "save_options", side_effect=OSError("full")), \
                mock.patch.object(rs_gui, "alert") as alert:
            renderer.set_active_id("vulkan")
        alert.assert_called_once()
        self.assertEqual(renderer.get_active_id(), "default")

    def test_the_mac_games_page_is_as_it_was(self):
        page = self.win.settings_page()
        self.addCleanup(page.destroy)
        self.assertFalse(page.lp)
        self.assertEqual(page.home, self.home)
        self.assertEqual(set(page.controls) | {"RS_GRAPHICS_CARD"},  # (there with more than one card)
                         {o.key for o in rs_settings.shown()})

    def test_learn_and_plays_page_writes_its_own_files_and_leaves_the_usb_rule(self):
        os.makedirs(self.lp)
        with open(os.path.join(self.lp, "options.env"), "w") as f:
            f.write("RS_METAL_HUD=1\nRS_FPS=30\n")  # (the game's own menu writes the overlay's line: it is kept)

        def change(page):
            page.mods["RS_MODS_INTRO"].set_active(False)
            page.controls["RS_AUDIO_EXCLUSIVE"].set_active_id("0")
            page.controls["RS_AUDIO_BACKEND"].set_active_id("pulse")
            page.controls["RS_D3D9_DISPLAY"].set_text("1280x720")
            page.controls["RS_FPS"].set_text("")
        self.choose("learnplay")
        with mock.patch.object(rs_settings, "apply_usb_rule") as rule:
            self.assertTrue(self.save(self.win.settings_page(), change))
        rule.assert_not_called()
        self.assertEqual(rs_settings.read_mods_off(self.lp), {"RS_MODS_INTRO"})
        self.assertEqual(rs_settings.read_options(self.lp), {"RS_METAL_HUD": "1", "RS_D3D9_DISPLAY": "1280x720",
                                                             "RS_AUDIO_EXCLUSIVE": "0", "RS_AUDIO_BACKEND": "pulse"})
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
        self.assertIsInstance(mac.controls["RS_AUDIO_EXCLUSIVE"], Gtk.Switch)

    def test_the_other_games_settings_imported(self):
        """Into the page, and into the files with Save alone; what only this page has stays, changed or not."""
        lp = rs_gui.rs_lp.home_of(self.home)
        rs_settings.save_mods_off(lp, {"RS_MODS_FRAME_RATE"})
        rs_settings.save_options(lp, {"RS_AUDIO_FRAMES": "128", "RS_AUDIO_EXCLUSIVE": "1", "RS_AUDIO_RS_NAMES": "0",
                                      "RS_METAL_ANISO": "3", "renderer": "vulkan", "RS_GRAPHICS_CARD": "1002:67b1"})
        rs_settings.save_mods_off(self.home, {"RS_REARMED"})
        rs_settings.save_options(self.home, {"RS_AUDIO_USB_STEADY": "1", "RS_FPS": "90", "RS_AUDIO_FRAMES": "512"})
        self.choose("mac")
        two = [{"id": i, "at": "0000:0%d:00.0" % n, "driver": "amdgpu", "node": "/dev/dri/renderD12%d" % n}
               for n, i in enumerate(("1002:67b1", "1002:1638"))]
        p = mock.patch.object(rs_settings, "has_vulkan", return_value=True)
        p.start()
        self.addCleanup(p.stop)
        with mock.patch.object(rs_cards, "cards", return_value=two):
            page = self.win.settings_page()
        self.addCleanup(page.destroy)
        page.import_other()
        self.assertEqual({k for k, c in page.mods.items() if not c.get_active()}, {"RS_MODS_FRAME_RATE"})
        wanted = {"RS_AUDIO_USB_STEADY": "1", "RS_AUDIO_FRAMES": "128", "RS_AUDIO_EXCLUSIVE": "1",
                  "RS_METAL_ANISO": "3", "RS_GRAPHICS_CARD": "1002:67b1", "renderer": "vulkan"}
        self.assertEqual(page.shown_values(), wanted)
        self.assertEqual(rs_settings.read_options(self.home)["RS_AUDIO_FRAMES"], "512")
        # the other way round, where the page has a switch of its own set and not saved
        self.choose("learnplay")
        page = self.win.settings_page()
        self.addCleanup(page.destroy)
        self.assertFalse(page.controls["RS_AUDIO_RS_NAMES"].get_active())
        page.import_other()
        self.assertEqual({k for k, c in page.mods.items() if not c.get_active()}, {"RS_REARMED"})
        self.assertEqual(page.shown_values(), {"RS_AUDIO_RS_NAMES": "0", "RS_FPS": "90", "RS_AUDIO_FRAMES": "512"})
        # (the renderer and the card too: the Mac game's have no choice here)
        self.assertEqual(page.controls["renderer"].get_active_id(), "default")
        self.assertIsNone(page.read()[2])

    def test_import_then_save_or_cancel(self):
        """The button pressed in the open page, which stays open until the next answer."""
        rs_settings.save_options(rs_gui.rs_lp.home_of(self.home), {"RS_FPS": "90"})
        self.choose("mac")
        for answer, there in ((Gtk.ResponseType.CANCEL, {}), (Gtk.ResponseType.OK, {"RS_FPS": "90"})):
            page = self.win.settings_page()
            self.addCleanup(page.destroy)
            GLib.idle_add(lambda: page.response(Gtk.ResponseType.APPLY) and False)
            GLib.timeout_add(200, lambda: page.response(answer) and False)
            self.assertEqual(page.run_page(), answer == Gtk.ResponseType.OK)
            self.assertEqual(rs_settings.read_options(self.home), there)

    def test_nothing_to_import(self):
        for game, other in (("mac", "Learn & Play"), ("learnplay", "for Mac")):
            self.choose(game)
            page = self.win.settings_page()
            self.addCleanup(page.destroy)
            page.controls["RS_AUDIO_FRAMES"].set_text("300")
            with mock.patch.object(rs_gui, "alert") as alert:
                page.import_other()
            self.assertEqual(alert.call_args[0][1], "Nothing to import")
            self.assertIn("Rocksmith 2014 %s has no settings of its own" % other, alert.call_args[0][2])
            self.assertEqual(page.controls["RS_AUDIO_FRAMES"].get_text(), "300")

    def test_an_imported_advanced_option_is_in_sight(self):
        rs_settings.save_options(rs_gui.rs_lp.home_of(self.home), {"RS_STEAM_LANGUAGE": "german"})
        self.choose("mac")
        page = self.win.settings_page()
        self.addCleanup(page.destroy)
        self.assertFalse(page.advanced_check.get_expanded())
        page.import_other()
        self.assertTrue(page.advanced_check.get_expanded())

    def page(self, game="mac"):
        self.choose(game)
        page = self.win.settings_page()
        self.addCleanup(page.destroy)
        return page

    def test_every_heading_folds_and_stays_as_it_was_left(self):
        page = self.page()
        groups = {g for g in rs_settings.GROUPS if rs_settings.in_group(g)}
        self.assertEqual(set(page.sections), {"Built-in mods", "Advanced"} | groups)
        self.assertEqual([n for n, h in page.sections.items() if not h.get_expanded()], ["Advanced"])
        for head, body in page.folds:
            self.assertEqual(body.get_visible(), head.get_expanded())
        self.assertTrue(page.mods["RS_MODS_INTRO"].is_visible())
        page.sections["Built-in mods"].set_expanded(False)
        page.sections["Advanced"].set_expanded(True)
        self.assertFalse(page.mods["RS_MODS_INTRO"].is_visible())
        self.assertTrue(page.controls["RS_STEAM_LANGUAGE"].is_visible())
        page.sections["Advanced"].set_expanded(False)
        rs_settings.save_options(self.lp, {"RS_STEAM_LANGUAGE": "german"})  # (folded by hand: not opened, though one is set)
        for game in ("mac", "learnplay"):
            page = self.page(game)
            self.assertEqual([n for n, h in page.sections.items() if not h.get_expanded()], ["Built-in mods", "Advanced"])
        self.assertTrue(self.save(page, lambda p: p.mods["RS_MODS_INTRO"].set_active(False)))  # (folded, and saved)
        self.assertEqual(rs_settings.read_mods_off(self.lp), {"RS_MODS_INTRO"})

    def test_the_switches_and_the_fields_are_in_line_at_the_right(self):
        for game in ("mac", "learnplay"):
            page = self.page(game)
            page.show()
            for _ in range(200):
                Gtk.main_iteration_do(False)
            ends = set()
            others = [page.controls[k] for k in ("RS_AUDIO_RT", "RS_AUDIO_FRAMES", "RS_FULLSCREEN")]
            for w in list(page.mods.values()) + others:
                x, _ = w.translate_coordinates(page, 0, 0)
                ends.add(x + w.get_allocated_width())
            self.assertEqual(len(ends), 1, game)

    def test_a_switch_turns_by_the_keyboard_and_by_its_words(self):
        page = self.page()
        switch = page.mods["RS_MODS_INTRO"]
        page.show()
        switch.grab_focus()
        self.assertEqual(page.get_focus(), switch)
        self.assertTrue(Gtk.bindings_activate(page, Gdk.KEY_space, 0))  # (it turns as the slide ends)
        end = GLib.get_monotonic_time() + 2000000
        while switch.get_active() and GLib.get_monotonic_time() < end:
            Gtk.main_iteration_do(False)
        self.assertFalse(switch.get_active())
        words = switch.get_parent().get_children()[0]
        words.click.emit("released", 1, 1.0, 1.0)
        self.assertTrue(switch.get_active())

    def test_a_value_that_isnt_taken_is_brought_in_sight(self):
        """For that time: how its heading was left is kept."""
        page = self.page()
        page.sections[rs_settings.PICTURE].set_expanded(False)
        page.controls["RS_HDR_WHITE"].set_text("5")
        GLib.idle_add(lambda: page.response(Gtk.ResponseType.OK) and False)
        GLib.timeout_add(200, lambda: page.response(Gtk.ResponseType.CANCEL) and False)
        with mock.patch.object(rs_gui, "alert") as alert:
            self.assertFalse(page.run_page())
        self.assertIn("HDR white", alert.call_args[0][1])
        self.assertTrue(page.controls["RS_HDR_WHITE"].is_visible())
        self.assertFalse(self.page().sections[rs_settings.PICTURE].get_expanded())

    def test_a_steam_decks_two_are_on_until_switched_off(self):
        keys = rs_settings.DECK_ON
        with mock.patch.object(rs_settings, "steam_deck", return_value=True):
            for game, home in (("mac", self.home), ("learnplay", self.lp)):
                page = self.page(game)
                self.assertTrue(all(page.controls[k].get_active() for k in keys))
                self.assertEqual(page.shown_values(), {})
                self.assertTrue(self.save(page, lambda p: [p.controls[k].set_active(False) for k in keys]))
                self.assertEqual(rs_settings.read_options(home), {k: "0" for k in keys})
                self.assertFalse(any(self.page(game).controls[k].get_active() for k in keys))

    def test_hdrs_two_values_wait_until_it_is_on(self):
        for game, home in (("mac", self.home), ("learnplay", self.lp)):
            page = self.page(game)
            hdr, others = page.controls["RS_HDR"], [page.controls[k] for k in ("RS_HDR_WHITE", "RS_HDR_PEAK")]

            def seen():
                return [w.is_visible() for w in others]
            self.assertEqual(seen(), [False, False])
            hdr.set_active_id("auto")
            self.assertEqual(seen(), [True, True])
            hdr.set_active_id("default")
            self.assertEqual(seen(), [False, False])
            page.unders["RS_HDR"].set_expanded(True)  # (by its arrow, HDR off)
            self.assertEqual(seen(), [True, True])
            page.reset()
            rs_settings.save_options(home, {"RS_HDR": "glow", "RS_HDR_PEAK": "800"})
            page = self.page(game)
            self.assertTrue(page.controls["RS_HDR_PEAK"].is_visible())
            self.assertEqual(page.shown_values(), {"RS_HDR": "glow", "RS_HDR_PEAK": "800"})

    def ini(self, text, lp=False):
        folder = os.path.join(self.lp, "userdata", "game") if lp else os.path.join(self.home, "game")
        os.makedirs(folder, exist_ok=True)
        with open(os.path.join(folder, "Rocksmith.ini"), "w", encoding="utf-8") as f:
            f.write(text)

    def test_exclusive_mode_greys_the_sound_system(self):
        """It shows ALSA then; what it was set to is kept, saved, and back when exclusive mode is off again."""
        rs_settings.save_options(self.home, {"RS_AUDIO_BACKEND": "jack"})
        page = self.page()
        system, exclusive = page.controls["RS_AUDIO_BACKEND"], page.controls["RS_AUDIO_EXCLUSIVE"]
        self.assertTrue(system.is_sensitive())
        exclusive.set_active(True)
        self.assertEqual((system.is_sensitive(), system.get_active_text()), (False, "ALSA"))
        self.assertIn("Exclusive mode", page.lines["RS_AUDIO_BACKEND"].hint.get_text())
        both = {"RS_AUDIO_BACKEND": "jack", "RS_AUDIO_EXCLUSIVE": "1"}
        self.assertEqual(page.shown_values(), both)
        exclusive.set_active(False)
        self.assertEqual((system.is_sensitive(), system.get_active_id()), (True, "jack"))
        self.assertEqual(page.lines["RS_AUDIO_BACKEND"].hint.get_text(), "Automatic suits most systems.")
        rs_settings.save_options(self.home, both)
        page = self.page()
        system = page.controls["RS_AUDIO_BACKEND"]
        self.assertEqual((system.is_sensitive(), system.get_active_id(), page.shown_values()), (False, "alsa", both))
        page.reset()
        self.assertEqual((system.is_sensitive(), system.get_active_id(), page.shown_values()), (True, "default", {}))
        # Learn & Play: without a choice as its Rocksmith.ini says, and on where that isn't there yet
        for text, on in ((None, True), ("[Audio]\nExclusiveMode=1\n", True), ("[Audio]\nExclusiveMode=0\n", False)):
            if text:
                self.ini(text, True)
            page = self.page("learnplay")
            self.assertEqual(page.controls["RS_AUDIO_BACKEND"].is_sensitive(), not on)
            self.assertEqual(page.controls["RS_AUDIO_EXCLUSIVE"].get_active_text(),
                             "Default (%s)" % ("on" if on else "off"))
            self.assertEqual(page.shown_values(), {})
            page.controls["RS_AUDIO_EXCLUSIVE"].set_active_id("0" if on else "1")
            self.assertEqual(page.controls["RS_AUDIO_BACKEND"].is_sensitive(), on)

    def test_the_guitars_delay_is_shortened_together(self):
        """The first turns the others on; each can be switched off; opening the page, or filling it, changes nothing."""
        for game, home in (("mac", self.home), ("learnplay", self.lp)):
            page = self.page(game)
            first = next(k for k in rs_settings.GUITAR_DELAY if k in page.controls)
            others = page.under[first]
            self.assertGreater(len(others), 3)
            self.assertNotIn("RS_WWISE_BLOCK", others)
            self.assertFalse(page.controls[others[-1]].is_visible())
            page.controls[others[-1]].set_active(True)  # (one the player had on before)
            page.controls[first].set_active(True)
            self.assertEqual(page.shown_values(), {k: "1" for k in (first,) + others})
            self.assertTrue(page.controls[others[-1]].is_visible())
            page.controls[others[1]].set_active(False)
            some = {k: "1" for k in (first,) + others if k != others[1]}
            self.assertEqual(page.shown_values(), some)
            rs_settings.save_options(home, some)
            self.assertEqual(self.page(game).shown_values(), some)
            page.controls[first].set_active(False)
            self.assertEqual(page.shown_values(), {others[-1]: "1"})
            rs_settings.save_options(home, {first: "1"})  # (from an earlier version: the others stay off)
            page = self.page(game)
            self.assertEqual(page.shown_values(), {first: "1"})
            page.show_values(set(), {first: "1", others[1]: "1"})
            self.assertEqual(page.shown_values(), {first: "1", others[1]: "1"})
            page.controls[first].set_active(False)
            self.assertEqual(page.shown_values(), {})

    def sized(self, game, screens=((1920, 1080),)):
        """GAME's page on made-up SCREENS, its Resolution, and what it lists."""
        p = mock.patch.object(rs_gui.SettingsPage, "screens", lambda _: list(screens))
        p.start()
        self.addCleanup(p.stop)
        page = self.page(game)
        size = page.controls["RS_RESOLUTION"]
        return page, size, [r[0] for r in size.get_model()]

    def test_the_mac_games_resolution(self):
        """A line of options.env, of the sizes a screen has room for; a render scale decides it in full screen."""
        self.ini("[Renderer.MacOS]\nFullscreen=1\n")
        page, size, listed = self.sized("mac")
        self.assertEqual(listed[0], "Default (the screen's, 1920x1080)")
        self.assertIn("1600x900", listed)
        self.assertNotIn("2560x1440", listed)
        self.assertTrue(self.save(self.win.settings_page(),
                                  lambda page: page.controls["RS_RESOLUTION"].set_active_id("1600x900")))
        self.assertEqual(rs_settings.read_options(self.home), {"RS_RESOLUTION": "1600x900"})
        page, size, _ = self.sized("mac")
        scale, hint = page.controls["RS_METAL_SCALE"], page.lines["RS_RESOLUTION"].hint
        scale.set_active_id("75")
        self.assertEqual((size.is_sensitive(), size.get_active_text()), (False, "1440x810"))
        self.assertEqual(hint.get_text(), "Render scale decides it.")
        self.assertEqual(page.shown_values(), {"RS_RESOLUTION": "1600x900", "RS_METAL_SCALE": "75"})
        page.controls["RS_FULLSCREEN"].set_active_id("0")  # a window has a size all the same
        self.assertEqual((size.is_sensitive(), size.get_active_id()), (True, "1600x900"))
        self.assertEqual(size.get_model()[0][0], "Default (1280x720)")
        page.reset()
        self.assertEqual((size.is_sensitive(), size.get_active_id()), (True, "default"))
        _, _, listed = self.sized("mac", ((1920, 1080), (2560, 1440)))  # which screen the game will be on isn't known
        self.assertEqual((listed[0], listed[-1]), ("Default (the screen's)", "2560x1440"))

    def test_learn_and_plays_resolution_is_the_games_own(self):
        """In its Rocksmith.ini, as its Visual Settings have it, and nowhere else."""
        page, size, _ = self.sized("learnplay")
        self.assertFalse(size.is_sensitive())  # nothing installed yet
        name = self.ini("[Audio]\r\nLatencyBuffer=3\r\n[Renderer.Win32]\r\nFullscreen=1\r\nScreenWidth=0\r\n"
                        "ScreenHeight=0\r\n", True)

        def pick(value):
            self.assertTrue(self.save(self.win.settings_page(),
                                      lambda page: page.controls["RS_RESOLUTION"].set_active_id(value)))
            self.assertNotIn("RS_RESOLUTION", rs_settings.read_options(self.lp))
            found = rs_gui.rs_in_effect.ini(self.lp, True)
            return [found[("[Renderer.Win32]", k)] for k in ("Fullscreen", "ScreenWidth", "ScreenHeight")]
        page, size, listed = self.sized("learnplay")
        self.assertEqual((size.get_active_text(), size.is_sensitive()), ("Default (the screen's, 1920x1080)", True))
        self.assertEqual(pick("default"), ["1", "0", "0"])
        self.assertEqual(pick("1280x720"), ["2", "1280", "720"])
        page, size, _ = self.sized("learnplay")
        self.assertEqual(size.get_active_id(), "1280x720")
        page.controls["RS_D3D9_DISPLAY"].set_text("1600x900")
        self.assertEqual((size.is_sensitive(), size.get_active_text()), (False, "1600x900"))
        page.controls["RS_D3D9_DISPLAY"].set_text("")
        self.assertEqual((size.is_sensitive(), size.get_active_id()), (True, "1280x720"))
        self.assertEqual(pick("default"), ["1", "0", "0"])
        self.ini("[Renderer.Win32]\r\nFullscreen=0\r\nScreenWidth=1024\r\nScreenHeight=768\r\n", True)
        self.assertEqual(self.sized("learnplay")[1].get_active_id(), "1024x768")
        self.assertEqual(pick("1600x900"), ["0", "1600", "900"])  # a window stays one
        # and from one game's page to the other's
        page = self.page("mac")
        page.import_other()
        self.assertEqual(page.shown_values(), {"RS_RESOLUTION": "1600x900"})

    def test_an_empty_field_shows_what_it_comes_to(self):
        def hint(key):
            return page.controls[key].get_placeholder_text()
        page = self.page()  # nothing installed: the game's own defaults
        self.assertEqual((hint("RS_LATENCY_BUFFER"), hint("RS_AUDIO_FRAMES")), ("4", "256"))
        self.assertEqual(page.controls["RS_FULLSCREEN"].get_active_text(), "Default (the game's setting)")
        self.ini("[Audio]\nLatencyBuffer=1\n[Renderer.MacOS]\nFullscreen=0\n")
        self.ini("[Audio]\r\nLatencyBuffer=3\r\n[Renderer.Win32]\r\nFullscreen=2\r\n", True)
        for game, buffers, frames, mode in (("mac", "1", "128", "window"),
                                            ("learnplay", "3", "256", "exclusive full screen")):
            page = self.page(game)
            self.assertEqual((hint("RS_LATENCY_BUFFER"), hint("RS_AUDIO_FRAMES")), (buffers, frames))
            self.assertEqual(page.controls["RS_FULLSCREEN"].get_active_text(), "Default (%s)" % mode)
            # (nothing is set by it: the exclusive full screen has a resolution of its own, which is the ini's)
            self.assertEqual(page.shown_values(), {} if game == "mac" else {"RS_RESOLUTION": "1280x720"})
            page.controls["RS_LATENCY_BUFFER"].set_text("1" if buffers == "3" else "2")  # the other field follows
            self.assertEqual(hint("RS_AUDIO_FRAMES"), "128" if buffers == "3" else "256")
            page.controls["RS_LATENCY_BUFFER"].set_text("99")
            self.assertEqual(page.read()[2].key, "RS_LATENCY_BUFFER")
            for key, control in page.controls.items():
                if isinstance(control, Gtk.Entry):
                    self.assertTrue(hint(key), key)
            self.assertEqual((hint("RS_MODS_BUDGET_MS"), hint("RS_NOTE_TIMING"), hint("RS_AUDIO_INPUT_CHANNEL"),
                              hint("RS_HDR_WHITE")), ("16", "0", "all", "auto"))
        steam = os.path.join(self.home, "steam-folder")
        os.makedirs(os.path.join(steam, "config"))
        with open(os.path.join(steam, "config", "loginusers.vdf"), "w", encoding="utf-8") as f:
            f.write('"users"\n{\n"76561197960265730"\n{\n"PersonaName" "One"\n"MostRecent" "0"\n}\n'
                    '"76561197960265731"\n{\n"PersonaName" "The \\"Two\\""\n"MostRecent" "1"\n}\n}\n')
        self.win.steam = steam
        page = self.page()
        self.assertEqual((hint("RS_STEAM_ID"), hint("RS_STEAM_PERSONA")), ("76561197960265731", 'The "Two"'))
        os.makedirs(os.path.join(self.home, "game", ".rearmed"))
        with open(os.path.join(self.home, "game", ".rearmed", "steam.env"), "w", encoding="utf-8") as f:
            f.write("RS_STEAM_LANGUAGE=german\nRS_STEAM_ID=76561197960265730\n")
        page = self.page()
        self.assertEqual((hint("RS_STEAM_ID"), hint("RS_STEAM_LANGUAGE")), ("76561197960265730", "german"))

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

    def offered(self, answer, do):
        """DO, with the offer it opens answered with ANSWER: (the offer's texts, the pages opened)."""
        seen = []

        def press():
            for w in Gtk.Window.list_toplevels():
                if isinstance(w, Gtk.MessageDialog) and w.get_visible():
                    words = [w.get_property("text"), w.get_property("secondary-text")]

                    def look(child):
                        if isinstance(child, Gtk.TextView):
                            b = child.get_buffer()
                            words.append(b.get_text(b.get_start_iter(), b.get_end_iter(), False))
                        elif isinstance(child, Gtk.Container):
                            child.forall(look)
                    look(w.get_content_area())
                    seen.append(words)
                    w.response(answer)
                    return False
            return True
        timer = GLib.timeout_add(50, press)
        with mock.patch.object(self.win, "open_uri") as opened:
            do()
        if not seen:
            GLib.source_remove(timer)
        return seen, [c[0][0] for c in opened.call_args_list]

    def test_a_newer_release_is_offered(self):
        page = "https://example.com/v99"
        notes = ("## What's new\r\n\r\n- **A thing**\r\n  with [more](https://a.b/c).\r\n  - And `this`\r\n\r\n"
                 "## Install\r\n\r\nAs always")
        seen, opened = self.offered(Gtk.ResponseType.CANCEL,
                                    lambda: self.win.show_release(Release("99.0.0", page, notes)))
        self.assertEqual(seen[0][0], "Version 99.0.0 is available")
        self.assertIn("You are running v", seen[0][1])
        self.assertEqual(seen[0][2], "What's new\n\n- A thing with more.\n  - And this")
        self.assertEqual(opened, [])  # (Later: it stays in the title row)
        self.assertTrue(self.win.newer.get_visible())
        seen, opened = self.offered(Gtk.ResponseType.OK, lambda: self.win.newer.emit("activate-link"))
        self.assertEqual((len(seen), opened), (1, [page]))
        seen, _ = self.offered(Gtk.ResponseType.CANCEL, lambda: self.win.show_release(Release("99.0.0", page)))
        self.assertEqual(len(seen[0]), 2)  # (a release that says nothing of itself: no empty box)

    def test_update_now_only_for_a_release_it_can_check(self):
        page, signed = "https://example.com/v99", ("https://a/app", "https://a/app.sig")
        for release, blocked, words in ((Release("99.0.0", page), "", "Download the new AppImage"),
                                        (Release("99.0.0", page, "", *signed), "a reason", "Download the new AppImage"),
                                        (Release("99.0.0", page, "", *signed), "", "Update Now replaces")):
            with mock.patch.object(rs_gui.rs_install, "update_blocked", return_value=blocked), \
                    mock.patch.object(self.win, "update_now") as now:
                seen, opened = self.offered(Gtk.ResponseType.ACCEPT, lambda: self.win.show_release(release))
            self.assertIn(words, seen[0][1])
            self.assertEqual((opened, now.call_count), ([], 1))  # (ACCEPT: the button's answer, there or not)

    def test_update_now(self):
        """What it does while the new one comes, when it is there, and when it is refused."""
        self.win.update = Release("99.0.0", "https://example.com/v99", "", "https://a/app", "https://a/app.sig")

        def run(result):
            left = []
            with mock.patch.object(rs_gui.rs_install, "install_update", side_effect=result), \
                    mock.patch.object(rs_gui.rs_install, "open_updated", return_value=True) as opened, \
                    mock.patch.object(rs_gui.Gtk, "main_quit", lambda: left.append(1)):
                self.win.update_now()
                self.assertTrue(self.win.updating)
                self.assertFalse(self.win.install.get_sensitive())
                self.assertIn("Getting version 99.0.0", self.win.newer.get_label())
                loop, end = GLib.MainContext.default(), GLib.get_monotonic_time() + 5000000
                while not left and self.win.updating and GLib.get_monotonic_time() < end:
                    loop.iteration(False)
            return left, opened.call_args
        left, opened = run(["/a/new.AppImage"])
        self.assertEqual((left, opened[0][:2]), ([1], ("/a/new.AppImage", self.home)))
        seen, pages = self.offered(Gtk.ResponseType.OK, lambda: run([Failure("Not signed.")]))
        self.assertEqual(seen[0][0], "RS Re-ARMed was not updated")
        self.assertIn("Not signed.", seen[0][1])
        self.assertEqual(pages, ["https://example.com/v99"])
        self.assertFalse(self.win.updating)
        self.assertTrue(self.win.install.get_sensitive())
        self.assertIn("is available", self.win.newer.get_label())

    def test_the_offer_waits_for_what_runs_or_is_open(self):
        waits = mock.Mock()
        with mock.patch.object(rs_gui.GLib, "timeout_add", waits), \
                mock.patch.object(self.win, "offer_release") as offer:
            self.win.child = object()
            self.win.show_release(Release("99.0.0", "https://example.com/v99"))
            self.win.child = None
            page = self.win.settings_page()
            page.show()
            self.win.offer_when_free()
            self.assertEqual(waits.call_count, 2)
            offer.assert_not_called()
            page.destroy()
            self.win.offer_when_free()
            offer.assert_called_once()

    def test_play_clicked_again_while_the_game_starts(self):
        for game, home in (("mac", self.home), ("learnplay", self.lp)):
            self.choose(game)
            with mock.patch.object(rs_gui.rs_install, "game_running", return_value=False), \
                    mock.patch.object(rs_gui.rs_install, "spawn") as spawn, mock.patch.object(rs_gui, "alert") as alert:
                with rs_gui.rs_install.one_game(home):  # (the start's)
                    self.win.start_game()
                self.assertIn("still starting", alert.call_args[0][1])
                spawn.assert_not_called()
                self.win.start_game()
                spawn.assert_called_once()

    def test_a_setup_elsewhere_keeps_its_log(self):
        """Install or Refresh in a second window, while another setup of that home goes on: a line, and nothing done."""
        for game, home in (("mac", self.home), ("learnplay", self.lp)):
            self.choose(game)
            rs_gui.rs_install.installer_log(home, "setup").close()
            was = read(self.win.log_path())
            with rs_gui.rs_install.one_setup(home), mock.patch.object(rs_gui, "alert") as alert, \
                    mock.patch.object(rs_gui.subprocess, "Popen") as popen:
                self.win.start("refresh")
            self.assertIn("Another setup or refresh is running", alert.call_args[0][1])
            popen.assert_not_called()
            self.assertIsNone(self.win.child)
            self.assertEqual(read(self.win.log_path()), was)
            self.assertEqual(os.listdir(os.path.dirname(self.win.log_path())).count("previous-installer.log"), 0)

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

    def test_the_menus_box_is_each_games(self):
        """The entry is written by the window alone, where the box is on: the setup it ran writes none."""
        for game, module in (("mac", rs_gui.rs_install), ("learnplay", rs_lp)):
            self.choose(game)
            self.assertIn("--progress-lines", self.win.command("install"))
            for on in (False, True):
                self.win.what, self.win.said = "install", []
                self.win.menu.set_active(on)
                with mock.patch.object(module, "menu_entry", return_value="It is in the menu.") as entry:
                    self.win.finished(0, "")
                self.assertEqual([c[0] for c in entry.call_args_list], [(self.home,)] if on else [], game)
                self.assertEqual("It is in the menu." in self.win.guide_text.get_text(), on, game)

    def test_another_game_is_not_shown_how_the_last_ones_run_ended(self):
        for end in (0, 1):
            self.win.what, self.win.said = "install", []
            self.win.menu.set_active(False)
            self.win.finished(end, "no room")
            self.assertTrue(self.win.guide.get_visible())
            self.choose("learnplay")
            self.assertFalse(self.win.guide.get_visible())
            self.assertIsNone(self.win.result_action)
            self.assertEqual((self.win.step.get_text(), self.win.bar.get_fraction()), ("Ready", 0.0))
            self.choose("mac")

    def copy_from(self, home, source):
        meta = os.path.join(home, "game", ".rearmed")
        os.makedirs(meta, exist_ok=True)
        with open(os.path.join(meta, "source.json"), "w", encoding="utf-8") as f:
            json.dump({"source": source}, f)

    def test_each_games_folder_is_its_own_and_the_one_used_before(self):
        mac, win = (os.path.join(self.home, d) for d in ("mac-game", "win-game"))
        os.makedirs(mac)
        os.makedirs(win)
        self.win.game_dir.set_text("/typed")
        self.choose("learnplay")
        self.assertEqual(self.win.game_dir.get_text(), "")
        self.choose("mac")
        self.assertEqual(self.win.game_dir.get_text(), "/typed")
        self.copy_from(self.home, mac)
        self.copy_from(self.lp, win)
        again = rs_gui.Installer(self.home)
        self.addCleanup(again.destroy)
        self.assertEqual(again.game_dir.get_text(), mac)
        again.game.set_active_id("learnplay")
        self.assertEqual(again.game_dir.get_text(), win)
        argv = again.command("install")
        self.assertEqual(argv[argv.index("--game") + 1], win)
        self.assertNotIn("--game", again.command("refresh"))

    def test_the_dlc_is_always_part_of_it(self):
        """As on the Mac: no choice in the window, and what is left of a long download can be skipped."""
        for what in ("install", "refresh"):
            self.assertNotIn("--no-dlc", self.win.command(what))
        self.win.child = mock.Mock()
        self.win.line("guide\tdownloading-dlc\tSteam is downloading your DLC\tNothing to do here")
        self.win.line("progress 0.1 Downloading your DLC… 20 of 187")
        self.assertEqual((self.win.step.get_text(), self.win.detail.get_text()), ("Downloading your DLC…", "20 of 187"))
        self.assertEqual(self.win.guide_action.get_label(), rs_gui.SKIP)
        self.win.guide_action.clicked()
        self.win.child.send_signal.assert_called_once_with(rs_gui.signal.SIGUSR1)
        self.assertFalse(self.win.guide_action.get_sensitive())
        self.assertIn("Skipping", self.win.guide_text.get_text())
        self.win.line("guide\tsteam-offline\tSteam is offline\tGo online")
        self.assertTrue(self.win.guide_action.get_sensitive())
        self.win.child = None

    def test_the_mac_games_build_is_a_step_too(self):
        # (rs_mac.py's section, on arm64: the step line as Learn & Play's build has it)
        self.assertEqual(rs_gui.section_step("== Building the Mac game for this PC (this can take hours on a small "
                                             "PC)"), "Building the game…")

    def phone(self, offered=True, there=True):
        for patch in (mock.patch.object(rs_android, "offered", return_value=offered),
                      mock.patch.object(rs_android, "installed", return_value=there)):
            patch.start()
            self.addCleanup(patch.stop)

    def test_the_phones_button(self):
        page = self.win.settings_page()  # (no parts of the app in this build)
        self.assertIsNone(page.phone)
        page.destroy()
        self.phone(there=False)
        page = self.win.settings_page()
        self.assertFalse(page.phone.is_sensitive())
        self.assertTrue(page.sections["On an Android phone (beta)"].get_expanded())
        self.assertLess(list(page.sections).index("On an Android phone (beta)"), list(page.sections).index("Advanced"))
        page.sections["On an Android phone (beta)"].set_expanded(False)  # (folds, and stays so, as any other)
        page.destroy()
        page = self.win.settings_page()
        self.assertFalse(page.sections["On an Android phone (beta)"].get_expanded())
        page.destroy()
        with mock.patch.object(rs_android, "installed", return_value=True):
            self.choose("learnplay")
            page = self.win.settings_page()
            page.mods[rs_settings.MODS[0].key].set_active(False)
            GLib.idle_add(lambda: page.phone.clicked() and False)
            self.assertEqual(page.run_page(), "phone")
            page.destroy()
        self.assertEqual(rs_settings.read_mods_off(self.lp), {rs_settings.MODS[0].key})  # (saved first)

    def test_googles_licence_is_asked_before_the_tools_are_fetched(self):
        self.phone()
        with mock.patch.object(rs_android, "download_size", return_value=748 * 10**6):
            page = rs_gui.PhonePage(self.win, self.home, "the game", licence=lambda: "THE TERMS")
            self.addCleanup(page.destroy)
            self.assertFalse(page.go.is_sensitive())  # (until the text is there)
            page.show_terms("THE TERMS")
            self.assertTrue(page.go.is_sensitive())
            self.assertIn("Accept", page.go.get_label())
            page.show_terms(None)
            b = page.terms.get_buffer()
            self.assertIn("could not be loaded", b.get_text(b.get_start_iter(), b.get_end_iter(), False))
        with mock.patch.object(rs_android, "download_size", return_value=0):  # (accepted before: the tools are here)
            page = rs_gui.PhonePage(self.win, self.home, "the game", ["one"])
            self.addCleanup(page.destroy)
            self.assertIsNone(page.terms)
            self.assertEqual(page.go.get_label(), "Continue")

    def test_cancel_there_starts_nothing(self):
        for answer, started in ((Gtk.ResponseType.CANCEL, 0), (Gtk.ResponseType.OK, 1)):
            with mock.patch.object(self.win, "phone_page", return_value=mock.Mock(run=lambda a=answer: a)), \
                    mock.patch.object(self.win, "start") as start:
                self.win.put_on_phone()
            self.assertEqual(start.call_count, started)

    def test_the_phones_run(self):
        self.choose("learnplay")
        argv = self.win.command("android")
        self.assertEqual(argv[-4:], ["android", "--accept-licence", "--progress-lines", "--learn-play"])
        self.win.what, self.win.stopped = "android", False
        self.win.finished(0, "")
        self.assertIn("RS Re-ARMed Learn & Play", self.win.guide_text.get_text())
        self.assertFalse(self.win.guide_action.get_visible())
        self.win.finished(1, "why")
        self.assertIn("phone", self.win.guide_title.get_text())
        self.assertEqual(self.win.guide_text.get_text(), "why")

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


@unittest.skipUnless(GTK, "no GTK 3 for Python, or no display")
class Threads(unittest.TestCase):
    """A widget freed on another thread than GTK's ends the program, at some later widget."""

    def test_a_widget_is_freed_on_the_windows_thread_alone(self):
        self.assertFalse(gc.isenabled())  # (the collector: on whichever thread it is due, else)
        freed, ran = [], threading.Event()

        class Page:
            def __del__(self):
                freed.append(threading.current_thread())

            def work(self, what):
                ran.what = what
        page = Page()

        def work(what):
            page.work(what)
        rs_gui.away(work, 5)
        del page, work
        end = GLib.get_monotonic_time() + 5 * 10**6
        while not freed and GLib.get_monotonic_time() < end:
            Gtk.main_iteration_do(False)
            GLib.usleep(1000)
        self.assertEqual((ran.what, freed), (5, [threading.main_thread()]))

    def test_the_collector_runs_in_the_main_loop(self):
        with mock.patch.object(rs_gui.gc, "get_count", return_value=(2001, 0, 0)), mock.patch.object(rs_gui.gc, "collect") as run:
            self.assertTrue(rs_gui.collect())
        run.assert_called_once_with()


@unittest.skipUnless(GTK, "no GTK 3 for Python, or no display")
class Lists(unittest.TestCase):
    """rs_dropdown.py: a list opens whole, under its button or above it, with no menu of GTK's (whose scroll arrows
    covered a list of two under KDE Plasma's theme), and the keys work in it."""

    def setUp(self):
        self.win = Gtk.Window()
        self.addCleanup(self.win.destroy)
        self.win.set_default_size(400, 420)
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.win.add(box)
        self.top, self.long, self.low = self.make(2), self.make(60, 30), self.make(5, 2)
        box.pack_start(self.top, False, False, 0)
        box.pack_start(self.long, False, False, 0)
        box.pack_end(self.low, False, False, 0)
        self.win.show_all()
        self.settle()

    def make(self, n, active=0):
        c = rs_dropdown.Dropdown()
        for i in range(n):
            c.append("id%d" % i, "%s (%d)" % ("Learn & Play" if i % 2 else "Rocksmith", i))
        c.set_active(active)
        c.set_tooltip_text("a tip")
        c.changes = []
        c.connect("changed", lambda w: w.changes.append(w.get_active_id()))
        return c

    def settle(self, seconds=0.4):
        end = GLib.get_monotonic_time() + int(seconds * 1e6)
        while GLib.get_monotonic_time() < end:
            while Gtk.events_pending():
                Gtk.main_iteration()
            GLib.usleep(5000)

    def click(self, c, where=0.5):
        """A press and a release on C's button, as GDK hands them to it."""
        for kind in (Gdk.EventType.BUTTON_PRESS, Gdk.EventType.BUTTON_RELEASE):
            e = Gdk.Event.new(kind)
            e.button.window, e.button.button = c.button.get_event_window(), 1
            e.button.x, e.button.y = c.button.get_allocated_width() * where, c.button.get_allocated_height() / 2
            pointer = Gdk.Display.get_default().get_default_seat().get_pointer()
            _, e.button.x_root, e.button.y_root = pointer.get_position()  # (the real one's, which may be over the list)
            e.set_device(pointer)
            c.button.event(e)
        self.settle()

    def key(self, c, *names):
        for name in names:
            e = Gdk.Event.new(Gdk.EventType.KEY_PRESS)
            e.key.window, e.key.keyval, e.key.send_event = self.win.get_window(), Gdk.keyval_from_name(name), True
            c.rows.event(e)

    def seen(self, c):
        """(the texts of the rows wholly in sight, the current one's)."""
        bar, out = c.scroll.get_vadjustment(), []
        for row in c.rows.get_children():
            a = row.get_allocation()
            if a.y >= bar.get_value() and a.y + a.height <= bar.get_value() + bar.get_page_size():
                out.append(row.get_child().get_children()[0].get_text())
        marked = [r.get_index() for r in c.rows.get_children() if r.get_child().get_children()[1].get_opacity() == 1]
        return out, marked

    def test_a_short_list_opens_whole_under_its_button(self):
        self.click(self.top)
        self.assertTrue(self.top.popover.get_mapped())
        self.assertEqual(self.seen(self.top), (["Rocksmith (0)", "Learn & Play (1)"], [0]))
        self.assertEqual(self.top.popover.get_position(), Gtk.PositionType.BOTTOM)
        self.assertFalse(self.top.scroll.get_vscrollbar().get_mapped())
        self.assertGreaterEqual(self.top.scroll.get_allocated_width(), self.top.get_allocated_width())
        self.assertTrue(self.top.button.get_active())
        self.assertFalse(self.top.get_has_tooltip())  # (it would cover the list)
        self.assertFalse(self.top.get_property("popup-shown"))  # GTK's own menu stayed shut

    def test_one_near_the_foot_opens_above(self):
        self.click(self.low)
        self.assertEqual(self.low.popover.get_position(), Gtk.PositionType.TOP)
        self.assertEqual(len(self.seen(self.low)[0]), 5)
        self.assertEqual(self.seen(self.low)[1], [2])

    def test_a_long_one_scrolls_and_opens_at_its_current_entry(self):
        self.click(self.long)
        texts, marked = self.seen(self.long)
        self.assertEqual(marked, [30])
        self.assertIn("Rocksmith (30)", texts)
        self.assertGreater(len(texts), 4)
        self.assertLess(len(texts), 60)
        self.assertTrue(self.long.scroll.get_vscrollbar().get_mapped())
        self.assertLess(self.long.popover.get_allocated_height(), self.win.get_allocated_height())

    def test_an_entry_chosen(self):
        self.click(self.top)
        self.top.rows.get_row_at_index(1).activate()
        self.settle()
        self.assertIsNone(self.top.popover)
        self.assertEqual((self.top.get_active_id(), self.top.changes), ("id1", ["id1"]))
        self.assertFalse(self.top.button.get_active())
        self.assertTrue(self.top.get_has_tooltip())
        self.click(self.top)
        self.top.rows.get_row_at_index(1).activate()  # the one it has: no change
        self.settle()
        self.assertEqual(self.top.changes, ["id1"])

    def test_the_keys(self):
        self.top.popup()  # (what Space, Return and Alt+Down on the button, and a screen reader's press, come to)
        self.settle()
        self.key(self.top, "l", "e", "a", "r", "n", "space")
        self.settle()
        self.assertIsNotNone(self.top.popover)  # a space the entry has, "learn "
        self.top.typed_at -= 10
        self.key(self.top, "l", "space")        # and one it hasn't: Space chooses
        self.settle()
        self.assertEqual((self.top.popover, self.top.changes), (None, ["id1"]))
        self.long.popup()
        self.settle()
        self.key(self.long, "r", "o", "c", "k")
        self.assertEqual(self.long.rows.get_selected_row().get_index(), 32)  # the next after the current one, 30
        self.long.typed_at -= 10
        self.key(self.long, "r", "r")
        self.assertEqual(self.long.rows.get_selected_row().get_index(), 36)  # a letter again: the next, and the next
        self.long.typed_at -= 10
        self.key(self.long, "5", "7")
        self.assertEqual(self.long.rows.get_selected_row().get_index(), 57)
        self.long.close()
        self.settle()
        self.assertEqual((self.long.popover, self.long.changes), (None, []))

    def current(self, c):
        """(the index of the row with the highlight, whether all of it is in sight)."""
        a, bar = c.rows.get_selected_row().get_allocation(), c.scroll.get_vadjustment()
        return (c.rows.get_selected_row().get_index(),
                a.y >= bar.get_value() and a.y + a.height <= bar.get_value() + bar.get_page_size())

    def test_the_keys_row_stays_in_sight(self):
        self.long.set_active(0)
        self.click(self.long)
        page = len(self.seen(self.long)[0])
        for keys, at in ((["Page_Down"], page), (["Page_Down"], 2 * page), (["Page_Up"], page), (["KP_Next"], 2 * page),
                         (["Up"] * page, page), (["End"], 59), (["Page_Down"], 59), (["Page_Up"], 59 - page),
                         (["Home"], 0), (["Up"], 0), (["Down"] * page, page)):
            self.key(self.long, *keys)
            self.settle(0.3)
            self.assertEqual(self.current(self.long), (at, True), keys)
        self.long.close()
        self.settle()

    def test_tab_closes_the_list_and_changes_nothing(self):
        for name in ("Tab", "ISO_Left_Tab"):
            self.click(self.top)
            self.key(self.top, "Down", name)
            self.settle()
            self.assertEqual((self.top.popover, self.top.changes), (None, []))

    def point(self, c, index, x=20, kind=Gdk.EventType.MOTION_NOTIFY if GTK else None):
        """The pointer on the entry at INDEX, as GDK tells the list."""
        a, e = c.rows.get_row_at_index(index).get_allocation(), Gdk.Event.new(kind)
        part = e.motion if kind == Gdk.EventType.MOTION_NOTIFY else e.crossing
        part.window, part.x, part.y, part.x_root, part.y_root = c.rows.get_window(), x, a.y + a.height / 2, x, a.y + 200
        e.set_device(Gdk.Display.get_default().get_default_seat().get_pointer())
        c.rows.event(e)

    def highlighted(self, c):
        """The rows a theme draws as current or as under the pointer."""
        flags = Gtk.StateFlags.SELECTED | Gtk.StateFlags.PRELIGHT
        return [r.get_index() for r in c.rows.get_children() if r.get_state_flags() & flags]

    def test_one_highlight_which_goes_with_the_pointer(self):
        """The entry under the pointer was marked beside the current one, both alike in KDE Plasma's theme."""
        self.click(self.top)
        self.assertEqual(self.highlighted(self.top), [0])
        self.point(self.top, 1)
        self.assertEqual((self.highlighted(self.top), self.seen(self.top)[1]), ([1], [0]))  # (the tick stays)
        self.key(self.top, "Up")
        self.assertEqual(self.highlighted(self.top), [0])
        self.point(self.top, 1, kind=Gdk.EventType.ENTER_NOTIFY)  # the pointer where it was: the list moved, by the key
        self.assertEqual(self.highlighted(self.top), [0])
        self.point(self.top, 1, x=21)
        self.assertEqual(self.highlighted(self.top), [1])
        self.assertEqual(self.top.changes, [])
        self.key(self.top, "Return")
        self.settle()
        self.assertEqual(self.top.changes, ["id1"])

    def test_the_window_made_smaller_closes_the_list(self):
        self.click(self.long)
        self.win.resize(300, 300)
        self.settle(0.8)
        self.assertIsNone(self.long.popover)
        self.click(self.long)
        self.assertTrue(self.long.popover.get_mapped())
        self.assertLess(self.long.popover.get_allocated_height(), self.win.get_allocated_height())

    def test_a_press_dragged_off_opens_nothing_and_the_wheel_changes_nothing(self):
        e = Gdk.Event.new(Gdk.EventType.BUTTON_PRESS)
        e.button.window, e.button.button = self.top.button.get_event_window(), 1
        self.top.button.event(e)
        e = Gdk.Event.new(Gdk.EventType.BUTTON_RELEASE)
        e.button.window, e.button.button, e.button.y = self.top.button.get_event_window(), 1, 500
        self.top.button.event(e)
        self.assertIsNone(self.top.popover)
        e = Gdk.Event.new(Gdk.EventType.SCROLL)
        e.scroll.window, e.scroll.direction = self.top.button.get_event_window(), Gdk.ScrollDirection.DOWN
        self.assertFalse(self.top.event(e))  # (left to the page under it)
        self.assertEqual(self.top.changes, [])

    def test_a_list_taken_away_while_it_is_open(self):
        """As a page made again by a change made elsewhere."""
        self.click(self.top)
        self.top.destroy()
        self.settle()
        self.click(self.low)
        self.assertTrue(self.low.popover.get_mapped())

    def test_the_windows_lists_are_all_of_this_kind(self):
        with mock.patch.object(rs_lp, "offered", return_value=True), \
                mock.patch.object(rs_settings, "usb_rule_suggested", return_value=[]):
            win = rs_gui.Installer(tempfile.gettempdir() + "/rs-gui-test-none")
            self.addCleanup(win.destroy)
            page = win.settings_page()
            self.addCleanup(page.destroy)
        lists = [win.game] + [c for c in page.controls.values() if isinstance(c, Gtk.ComboBox)]
        self.assertGreater(len(lists), 5)
        for c in lists:
            self.assertIsInstance(c, rs_dropdown.Dropdown)


@unittest.skipUnless(GTK, "no GTK 3 for Python, or no display")
class ThirdPartyMods(unittest.TestCase):
    """The page of the third-party mods and the box's offer, on made-up releases: rs_mods.py's own work is
    test_rs_mods.py's."""

    def setUp(self):
        self.home = tempfile.mkdtemp(prefix="rs-gui-test-")
        self.addCleanup(shutil.rmtree, self.home, True)
        self.newest, self.installs, self.opened = {}, [], []
        self.do = lambda placing, cancelled: placing()
        self.first, self.second = (m["id"] for m in rs_mods.mods())
        for patch in (mock.patch.object(rs_lp, "offered", return_value=True),
                      mock.patch.object(rs_settings, "usb_rule_suggested", return_value=[]),
                      mock.patch.object(rs_gui.rs_install, "MACHINE", "x86_64"),  # (which has both games to choose)
                      mock.patch.object(rs_gui.rs_install, "version", lambda build=True: "1.24.0"),
                      mock.patch.dict(os.environ, {"XDG_DATA_HOME": os.path.join(self.home, "data")}),
                      mock.patch.object(rs_mods, "latest", self.latest),
                      mock.patch.object(rs_mods, "install", self.install),
                      mock.patch.object(rs_mods, "refuse_running", lambda: None),  # (a game may run on this PC)
                      mock.patch.object(rs_mods, "open_app", lambda mod, home: self.opened.append((mod["id"], home)) or True)):
            patch.start()
            self.addCleanup(patch.stop)
        os.makedirs(os.path.join(self.home, "game"))
        self.win = rs_gui.Installer(self.home)
        self.addCleanup(self.win.destroy)

    def release(self, version):
        return {"version": version, "files": [{"system": "linux", "machine": rs_gui.rs_install.MACHINE, "name": "x.AppImage",
                                               "needs": {}, "size": 2000000, "sha256": ""}]}

    def latest(self, mod):
        if mod["id"] not in self.newest:
            raise rs_mods.Refused("Not looked up.")
        return self.release(self.newest[mod["id"]])

    def library(self, mod, version):
        os.makedirs(os.path.join(self.home, "mods"), exist_ok=True)
        with open(os.path.join(self.home, "mods", mod["library"] + ".so"), "w") as f:
            f.write("%s%s\0" % (mod["version_tag"], version))

    def install(self, mod, home, release, placing, cancelled):
        self.installs.append((mod["id"], release["version"]))
        self.do(placing, cancelled)
        self.library(mod, release["version"])
        os.makedirs(os.path.dirname(rs_mods.app(mod)), exist_ok=True)
        with open(rs_mods.app(mod), "w") as f:
            f.write("#!/bin/sh\nmkdir squashfs-root; echo X-AppImage-Version=%s > squashfs-root/a.desktop\n" % release["version"])
        os.chmod(rs_mods.app(mod), 0o755)

    def until(self, what, seconds=10):
        end = time.monotonic() + seconds
        while not what():
            self.assertLess(time.monotonic(), end, "waited too long")
            if not GLib.MainContext.default().iteration(False):
                time.sleep(0.005)

    def page(self, **kw):
        page = rs_gui.ModsPage(self.win, self.home, **kw)
        self.addCleanup(page.destroy)
        if kw.get("ask", True):
            self.until(lambda: all(r.release or r.problem for r in page.rows))
        return page

    def test_what_it_shows_and_an_install(self):
        self.newest = {self.first: "2.0.0"}
        page = self.page()
        one, two = page.rows
        self.assertEqual(one.status.get_text(), "Not installed, 2.0.0 available.")
        self.assertEqual((one.action.get_label(), one.action.get_visible(), one.open.get_visible()), ("Install", True, False))
        self.assertEqual(two.status.get_text(), "Not installed. Not looked up.")
        self.assertFalse(two.action.get_visible())
        with mock.patch.object(self.win, "open_uri") as opened:
            two.more.clicked()
        opened.assert_called_once_with("https://github.com/innuendo486/rearmed-songbridge")
        self.assertEqual(self.installs, [])  # (nothing without a click)
        one.action.clicked()
        self.until(lambda: page.busy is None)
        self.assertEqual(self.installs, [(self.first, "2.0.0")])
        self.assertEqual(one.status.get_text(), "2.0.0 installed, the latest version.\nDone. Click Open to set it up.")
        self.assertFalse(one.action.get_visible())
        one.open.clicked()
        self.assertEqual(self.opened, [(self.first, self.home)])
        with mock.patch.object(rs_mods, "open_app", return_value=False), mock.patch.object(rs_gui, "alert") as told:
            one.open.clicked()
        self.assertIn("could not be opened", told.call_args[0][1])

    def test_an_unexpected_error_ends_the_looking(self):
        with mock.patch.object(rs_mods, "latest", side_effect=OSError("no room")):
            page = self.page()
        self.assertEqual(page.rows[0].status.get_text(),
                         "Not installed. Its newest version could not be looked up: no room.")

    def test_cancel_and_what_waits_meanwhile(self):
        self.newest = {self.first: "2.0.0", self.second: "3.0.0"}
        page = self.page()
        one, two = page.rows

        def slow(placing, cancelled):
            while not cancelled():
                time.sleep(0.005)
            raise rs_mods.Cancelled()
        self.do = slow
        one.action.clicked()
        self.assertEqual(one.status.get_text(), "Downloading 2.0.0 (2.0\u00a0MB)…")
        self.assertEqual((one.cancel.get_visible(), one.cancel.get_sensitive()), (True, True))
        self.assertFalse(two.action.get_sensitive() or page.done.get_sensitive())
        one.cancel.clicked()
        self.until(lambda: page.busy is None)
        self.assertEqual(one.status.get_text(), "Not installed, 2.0.0 available.")
        self.assertTrue(two.action.get_sensitive() and page.done.get_sensitive() and one.action.get_sensitive())

    def test_it_stays_open_during_an_install_and_says_what_failed(self):
        self.newest = {self.first: "2.0.0"}
        page = self.page()
        go = threading.Event()

        def fails(placing, cancelled):
            placing()
            go.wait(10)
            raise rs_mods.Refused("The game is running.")
        self.do = fails
        page.rows[0].action.clicked()
        self.until(lambda: page.rows[0].status.get_text() == "Installing 2.0.0…")
        self.assertFalse(page.rows[0].cancel.get_sensitive())
        GLib.idle_add(lambda: page.response(Gtk.ResponseType.DELETE_EVENT) and False)

        def then():
            self.assertIsNotNone(page.busy)
            go.set()
            self.until(lambda: page.busy is None)
            page.response(Gtk.ResponseType.CLOSE)
            return False
        GLib.timeout_add(150, then)
        page.run_page()
        self.assertEqual(page.rows[0].status.get_text(), "Not installed, 2.0.0 available.\nThe game is running.")
        self.assertTrue(page.rows[0].status.get_style_context().has_class("rs-warning"))

    def test_the_offer_of_an_update(self):
        mod = rs_mods.mods()[0]
        self.library(mod, "1.0.0")
        self.newest = {self.first: "2.0.0", self.second: "3.0.0"}
        self.win.ask_mods()
        self.until(lambda: self.win.guide.get_visible())
        self.assertEqual(self.win.guide_title.get_text(), "Re-ARMed Mods 2.0.0 is available")
        self.assertIn("third-party mod", self.win.guide_text.get_text())
        self.assertEqual((self.win.guide_action.get_label(), self.win.guide_second.get_label()), ("Update", "Later"))

        def shut():
            page = next((w for w in Gtk.Window.list_toplevels() if isinstance(w, rs_gui.ModsPage) and w.get_visible()), None)
            if page is None or page.busy is not None:
                return True
            page.response(Gtk.ResponseType.CLOSE)
            return False
        GLib.timeout_add(20, shut)
        self.win.guide_action.clicked()  # (the page opens and updates; it returns when the page is closed)
        self.assertEqual(self.installs, [(self.first, "2.0.0")])
        self.assertFalse(self.win.guide.get_visible())

    def test_the_offer_waits_for_the_box_and_later_ends_it(self):
        mod = rs_mods.mods()[0]
        self.library(mod, "1.0.0")
        self.win.show_guide("Something else", "of the user's", "", "OK")
        self.win.mod_updates = [(mod, self.release("2.0.0"))]
        self.win.offer_mods()
        self.assertEqual(self.win.guide_title.get_text(), "Something else")
        self.win.game.set_active_id("learnplay")  # (which clears the box)
        self.assertEqual(self.win.guide_title.get_text(), "Re-ARMed Mods 2.0.0 is available")
        self.win.game.set_active_id("mac")  # (and it is still there with the other game)
        self.assertTrue(self.win.guide.get_visible())
        self.assertEqual(self.win.guide_title.get_text(), "Re-ARMed Mods 2.0.0 is available")
        self.win.guide_second.clicked()
        self.assertFalse(self.win.guide.get_visible())
        self.win.offer_mods()
        self.assertFalse(self.win.guide.get_visible())

    def test_the_offer_goes_when_the_page_has_updated_the_mod(self):
        mod = rs_mods.mods()[0]
        self.library(mod, "1.0.0")
        self.win.mod_updates = [(mod, self.release("2.0.0"))]
        self.win.offer_mods()
        self.assertTrue(self.win.guide.get_visible())
        with mock.patch.object(rs_gui.ModsPage, "run_page", lambda page: self.library(mod, "2.0.0")):
            self.win.show_mods()
        self.assertFalse(self.win.guide.get_visible())
        self.assertEqual(self.win.mod_updates, [])

    def test_the_button_rests_while_a_setup_runs(self):
        self.win.child = mock.Mock()
        self.win.update_buttons()
        self.assertFalse(self.win.mods.get_sensitive())

    def broken(self, installed="1.0.0"):
        """The first mod INSTALLED, where nothing before 2.0.0 works; the answers to the questions about it."""
        listed = [dict(m, oldest="2.0.0", since="1.24.0") if m["id"] == self.first else m for m in rs_mods.mods()]
        patch = mock.patch.object(rs_mods, "mods", lambda: listed)
        patch.start()
        self.addCleanup(patch.stop)
        self.library(listed[0], installed)
        return listed[0]

    def answered(self, *answers):
        asked = mock.patch.object(rs_gui, "question", side_effect=answers)
        self.addCleanup(asked.stop)
        return asked.start()

    def test_a_mod_the_game_starts_without_is_updated(self):
        self.broken()
        self.newest = {self.first: "2.0.0"}
        asked = self.answered("Update")
        with mock.patch.object(rs_gui.ModsPage, "run_page", lambda page: self.until(lambda: page.busy is None)):
            self.win.ask_broken()
            self.until(lambda: self.installs)
        self.assertEqual(self.installs, [(self.first, "2.0.0")])
        self.assertEqual(asked.call_args[0][3], ["Update", "Remove", "Later"])
        self.assertIn("Update it to 2.0.0, or remove it.", asked.call_args[0][2])
        self.assertEqual(rs_mods.broken(self.home), [])

    def test_or_removed_where_no_version_works(self):
        mod = self.broken()
        self.newest = {self.first: "1.5.0"}
        asked = self.answered("Open Its Page", "Remove", "Later")
        found = rs_mods.broken(self.home)
        with mock.patch.object(self.win, "open_uri") as opened, mock.patch.object(rs_mods, "trashed", os.unlink):
            self.win.offer_broken(found)
            opened.assert_called_once_with(mod["page"])
            self.win.offer_broken(found)
            self.win.offer_broken(found)  # (removed: nothing is asked)
        self.assertEqual(asked.call_args[0][3], ["Open Its Page", "Remove", "Later"])
        self.assertEqual((asked.call_count, rs_mods.any_installed(self.home), self.installs), (2, False, []))

    def test_the_pages_remove(self):
        self.broken()
        page = self.page()
        one, two = page.rows
        self.assertTrue(one.status.get_style_context().has_class("rs-warning"))
        self.assertEqual((one.remove.get_visible(), two.remove.get_visible()), (True, False))
        self.answered("Cancel", "Remove")
        with mock.patch.object(rs_mods, "trashed", os.unlink):
            one.remove.clicked()
            self.assertTrue(rs_mods.any_installed(self.home))
            one.remove.clicked()
        self.assertEqual(one.status.get_text(), "Not installed. Not looked up.\nRemoved.")
        self.assertFalse(one.remove.get_visible())

    def test_the_starts_question(self):
        def answer(response):
            def press():
                d = next((w for w in Gtk.Window.list_toplevels() if isinstance(w, Gtk.MessageDialog) and w.get_visible()), None)
                if d is None:
                    return True
                d.response(response)
                return False
            GLib.timeout_add(20, press)
            return rs_gui.ask("A mod", "doesn't work", "Update or Remove…", "Play Without", 30)
        self.assertTrue(answer(Gtk.ResponseType.OK))
        self.assertFalse(answer(Gtk.ResponseType.CANCEL))
        self.assertFalse(rs_gui.ask("A mod", "doesn't work", "Update or Remove…", "Play Without", 0.05))  # (no answer)
        self.win.child = None
        self.win.update_buttons()
        self.assertTrue(self.win.mods.get_sensitive())


if __name__ == "__main__":
    unittest.main()
