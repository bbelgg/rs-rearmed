#!/usr/bin/env python3
"""The RS Re-ARMed Installer's window on Linux, after the Mac installer's (tools/installer/RSReARMedInstaller.swift):
the game folder, the renderer, Settings and switches, Install with its progress, what the
user has to do in Steam in a box of its own, the log, and Refresh Game Files; the settings page with the built-in
mods and the options in their groups, the rest under Advanced, each with a short line under it and its whole
description behind an information button: the chosen game's, the Mac game's or Learn & Play's (in its own folder,
with what its program reads).

    rs_install.py installer        opens it (and a start with no setup yet, from the desktop)

GTK 3 through PyGObject, which the desktops' own tools are written with and so is there on most of them; where it
is not, rs_install.py keeps to the terminal, or to zenity's progress window. The work is rs_install.py's own
commands, run as a child that writes progress lines (--progress-lines), as the Mac installer runs its scripts.

For a test with no person at hand: --screenshot FILE draws the window, saves a picture of it and ends; with
--page settings it is the settings page's (advanced: with Advanced open; info: with the first option's information),
with --page mods the third-party mods' (with nothing asked of the network).
"""
import gc
import os
import re
import signal
import subprocess
import sys
import threading

import gi

gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")  # (asked for itself: a newer PyGObject loads Gdk 4 when it is imported first)
from gi.repository import Gdk, GLib, Gtk, Pango  # noqa: E402

import rs_android  # noqa: E402
import rs_dropdown  # noqa: E402
import rs_in_effect  # noqa: E402
import rs_install  # noqa: E402
import rs_lp  # noqa: E402
import rs_mods  # noqa: E402
import rs_places  # noqa: E402
import rs_settings  # noqa: E402

TITLE = "RS Re-ARMed Installer"
PICK = "pick"  # the Game files list's entry that asks for a folder
LISTS = ("choice", "outputs", "cards", "sizes")  # an option's kinds that are a list to choose from (rs_settings.py)
# The game to set up, as the Mac installer's Game choice: the Mac game, or the Windows game, Learn & Play (rs_lp.py),
# each in its own folder of the home and with its own entry in the applications menu.
EDITIONS = ("Rocksmith 2014 for Mac", "Rocksmith 2014 Learn & Play")  # the settings pages', by lp
PHONE = 1  # (the settings page's answer when its phone button was pressed)
GAMES = [("mac", "Rocksmith 2014 for Mac"), ("learnplay", "Learn & Play (the Windows game)")]
STEAM_PAGE = "https://store.steampowered.com/about/"
# (where Steam's own page has nothing for the PC: rs_install.GUIDE_ARM64)
STEAM_PAGE_ARM64 = rs_install.PROJECT_URL + "/blob/main/docs/linux/INSTALL.md#arm64-beta"


# GTK's widgets are the window's thread's, to free as well: freed on another, where Python's collector may run, a widget
# leaves GTK broken, and the program ends at some later one (seen in the tests on GitHub). So the collector runs on this
# thread alone, by the main loop, and a thread's work (away) is let go of here.
def collect():
    if gc.get_count()[0] > 2000:
        gc.collect()
    return True


gc.disable()
GLib.timeout_add_seconds(5, collect)


def away(work, *args):
    """WORK, on a thread of its own."""
    held = [work, args]

    def run():
        try:
            held[0](*held[1])
        finally:
            GLib.idle_add(lambda: held.clear())  # (None: once)
    threading.Thread(target=run, daemon=True).start()


def version(build=False):
    return rs_install.version(build)


# The look, after the Mac installer's (AppKit's proportions in GTK, with the desktop's own theme and colours): labels
# of a row at a medium weight, hints small and dim, the log a darker inset box of small monospace text with rounded
# corners, and room between groups. The log's colour is worked out from the theme's, light or dark.
CSS = """
.rs-row-label { font-weight: 500; }
.rs-hint { font-size: 0.88em; }
.rs-step { font-weight: 500; }
.rs-log-box { border-radius: 6px; border: 1px solid alpha(@theme_fg_color, 0.12); }
.rs-log-box, .rs-log-box textview, .rs-log-box textview text { background-color: %(log_bg)s; }
.rs-log-box textview text { color: alpha(@theme_fg_color, 0.85); }
.rs-log-box textview { font-family: monospace; font-size: 0.82em; }
.rs-guide { border-radius: 6px; border: 1px solid alpha(@theme_selected_bg_color, 0.55);
            background-color: alpha(@theme_selected_bg_color, 0.10); }
.rs-sheet-title { font-weight: bold; font-size: 1.1em; }
.rs-section { font-weight: bold; }
.rs-buttons { border-top: 1px solid alpha(@theme_fg_color, 0.10); }
.rs-bar trough, .rs-bar progress { min-height: 4px; border-radius: 2px; }
.rs-bar trough { border: none; background-color: alpha(@theme_fg_color, 0.12); }
.rs-info { padding: 2px 4px; min-height: 0; min-width: 0; color: alpha(@theme_fg_color, 0.55); }
.rs-info:hover, .rs-info:checked { color: @theme_fg_color; }
.rs-warning { color: @warning_color; }
.rs-newer { padding: 0 2px; min-height: 0; }
.rs-info label { font-family: serif; font-weight: bold; font-size: 0.75em; border: 1.5px solid currentColor;
                 border-radius: 9999px; min-width: 13px; min-height: 13px; padding: 0; }
"""


def apply_style(widget):
    """The style sheet, once, for the screen WIDGET is on."""
    if getattr(apply_style, "done", False):
        return
    apply_style.done = True
    found, bg = widget.get_style_context().lookup_color("theme_bg_color")
    dark = found and (0.2126 * bg.red + 0.7152 * bg.green + 0.0722 * bg.blue) < 0.5
    css = CSS % {"log_bg": "shade(@theme_bg_color, 0.62)" if dark else "@theme_base_color"}
    provider = Gtk.CssProvider()
    provider.load_from_data(css.encode())
    Gtk.StyleContext.add_provider_for_screen(widget.get_screen(), provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)


def styled(widget, *classes):
    for c in classes:
        widget.get_style_context().add_class(c)
    return widget


def label(text, dim=False, small=False, bold=False, wrap=False, big=False):
    w = Gtk.Label(label=text, xalign=0)
    attrs = Pango.AttrList()
    if bold:
        attrs.insert(Pango.attr_weight_new(Pango.Weight.BOLD))
    if small:
        attrs.insert(Pango.attr_scale_new(0.88))
    if big:
        attrs.insert(Pango.attr_scale_new(1.6))
    w.set_attributes(attrs)
    if dim:
        w.get_style_context().add_class("dim-label")
    if wrap:
        w.set_line_wrap(True)
        w.set_max_width_chars(70)
    return w


def alert(parent, title, text, kind=Gtk.MessageType.ERROR):
    d = Gtk.MessageDialog(transient_for=parent, modal=True, message_type=kind, buttons=Gtk.ButtonsType.OK, text=title)
    d.format_secondary_text(text)
    d.run()
    d.destroy()


def question(parent, title, text, buttons):
    """The button of BUTTONS the player chose, the last when the window was closed."""
    d = Gtk.MessageDialog(transient_for=parent, modal=True, message_type=Gtk.MessageType.WARNING, text=title)
    d.format_secondary_text(text)
    for i, b in reversed(list(enumerate(buttons))):  # (the first is the rightmost, where the desktop has its own)
        d.add_button(b, i)
    d.set_default_response(0)
    answer = d.run()
    d.destroy()
    return buttons[answer] if 0 <= answer < len(buttons) else buttons[-1]


def ask(title, text, first, second, seconds):
    """A question at the game's start, in a window of its own: whether the player chose FIRST. With no answer in SECONDS
    it is SECOND's: a player at a controller, or a run with nobody there."""
    if not Gtk.init_check(sys.argv[:1])[0]:
        return False
    d = Gtk.MessageDialog(message_type=Gtk.MessageType.WARNING, text=title, title="RS Re-ARMed")
    d.format_secondary_text(text)
    d.add_button(second, Gtk.ResponseType.CANCEL)
    d.add_button(first, Gtk.ResponseType.OK)
    d.set_default_response(Gtk.ResponseType.OK)
    timer = GLib.timeout_add(int(seconds * 1000), lambda: d.response(Gtk.ResponseType.NONE) or True)
    answer = d.run()
    GLib.source_remove(timer)
    d.destroy()
    while Gtk.events_pending():  # (the window goes before the game's comes)
        Gtk.main_iteration()
    return answer == Gtk.ResponseType.OK


# --- Settings and switches ------------------------------------------------------------------------------------

class SettingsPage(Gtk.Dialog):
    """Every control starts at what the installed game has (settings.env and options.env, or the defaults when
    there is neither); Save writes both files whole. HOME is the game's folder: with LP, Learn & Play's (learn-play/),
    whose program reads the two files there itself, and the page has what that program reads (rs_settings.lp_options),
    as the Mac installer's sheet has for Learn & Play."""

    def __init__(self, parent, home, lp=False):
        super().__init__(title="Settings and switches", transient_for=parent, modal=True)
        apply_style(self)
        self.home, self.lp = home, lp
        self.steam, _ = rs_install.steam_choice(getattr(parent, "steam", None))
        self.refresh = self.screens_rate()
        self.set_default_size(640, 620)
        self.mods, self.controls = {}, {}
        self.unders, self.under = {}, {}  # the arrows of the options that have others under them, and those others
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        for side in ("start", "end", "top", "bottom"):
            getattr(box, "set_margin_" + side)(20)
        box.pack_start(styled(label("Settings and switches: %s" % EDITIONS[lp]), "rs-sheet-title"),
                       False, False, 0)
        box.pack_start(label("Changes take effect the next time the game starts. If something goes wrong, try Reset to "
                             "Defaults before you report it.", wrap=True), False, False, 0)

        self.sections, self.folds, self.unfolding = {}, [], False  # (the headings by name; every arrow, with what it folds)
        self.folded = rs_settings.read_folds(home, lp)
        self.infos = []
        self.lines = {}  # an option's row, by its key
        self.held = {}  # what the options greyed by another one are set to (hold)
        self.earlier = None  # the options behind the guitar delay's first one, before it turned them on
        self.filling = True  # (what changes now is no choice of the player's)
        self.section_of = {}  # an option's heading, by its key
        mods = self.section(box, "Built-in mods")
        off = rs_settings.read_mods_off(home)
        for mod in rs_settings.MODS:
            check = Gtk.Switch(active=mod.key not in off)
            where = "%s in %s" % (mod.key, rs_settings.settings_file(home))
            check.set_tooltip_text(where)
            self.mods[mod.key] = check
            text, more = rs_settings.brief(mod, lp), rs_settings.detail(mod, lp)
            info = self.info(more, where) if more != text else None
            mods.pack_start(self.row(mod.title, check, text, info), False, False, 0)

        values = self.saved()
        for group in rs_settings.GROUPS:
            rows = [o for o in rs_settings.in_group(group, lp=lp) if rs_settings.offered(o, values)]
            if rows:
                self.option_rows(self.section(box, group), group, rows, values)

        self.phone = None
        if rs_android.offered(lp):
            there = rs_android.installed(os.path.dirname(home) if lp else home, lp)
            self.phone = Gtk.Button(label="Put on a Phone…")
            self.phone.connect("clicked", lambda _: self.response(PHONE))
            where = "It saves this page first."
            info = self.info("Builds an app from your installed game and copies both to your own phone over USB. After an "
                             "update of RS Re-ARMed, it updates the app and keeps the saves in it.", where)
            self.section(box, "On an Android phone (beta)").pack_start(
                self.row("The game on your phone", self.phone, "Builds an app from your game and copies it over USB." if there
                         else "Install the game on this computer first.", info, there), False, False, 0)

        # Advanced: folded by default, as the Mac sheet has it, unless an option in it is set
        under = [o for group in rs_settings.GROUPS for o in rs_settings.in_group(group, True, lp)]
        self.advanced = self.section(box, "Advanced", any(o.key in values for o in under))
        self.advanced_check = self.sections["Advanced"]
        self.advanced.pack_start(label(
            "Leave these alone unless you are tracking down a problem.", dim=True, small=True, wrap=True),
            False, False, 0)
        self.option_rows(self.advanced, "Advanced", under, values)

        scroll = Gtk.ScrolledWindow()
        scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scroll.add(box)
        self.get_content_area().pack_start(scroll, True, True, 0)
        # The buttons in a strip of their own under the list: Import and Reset to Defaults left, Cancel and Save right
        area = styled(self.get_action_area(), "rs-buttons")
        area.set_property("margin", 0)
        for side in ("start", "end"):
            getattr(area, "set_margin_" + side)(20)
        area.set_margin_top(0)
        area.set_margin_bottom(14)
        area.set_border_width(0)
        bring = self.add_button("Import from Mac" if lp else "Import from Learn & Play", Gtk.ResponseType.APPLY)
        bring.set_tooltip_text("Copy the other edition's settings and switches into this page (Save keeps them).")
        reset = self.add_button("Reset to Defaults", Gtk.ResponseType.REJECT)
        reset.set_tooltip_text("Every mod on and every other switch the game's own setting (Save keeps it).")
        if isinstance(area, Gtk.ButtonBox):
            area.set_child_secondary(bring, True)
            area.set_child_secondary(reset, True)
            area.set_layout(Gtk.ButtonBoxStyle.END)
        self.add_button("Cancel", Gtk.ResponseType.CANCEL)
        save = self.add_button("Save", Gtk.ResponseType.OK)
        save.get_style_context().add_class("suggested-action")
        for b in area.get_children():
            b.set_margin_top(12)
            if isinstance(area, Gtk.ButtonBox):
                area.set_child_non_homogeneous(b, True)  # each its own width, as the Mac's
        self.set_default_response(Gtk.ResponseType.OK)
        self.show_all()
        for head, body in self.folds:
            for child in body.get_children():
                child.show_all()
            body.set_visible(head.get_expanded())
        self.filling = False
        self.follow()
        save.grab_focus()

    def section(self, box, name, opened=True):
        """A heading in BOX whose arrow folds what is under it, the box returned. Open or folded as the player left it
        the last time, on either game's page, else as OPENED says."""
        head = Gtk.Expander()
        head.set_label_widget(styled(label(name), "rs-section"))
        head.set_margin_top(12)
        head.set_expanded(self.folded.get(name, opened))
        box.pack_start(head, False, False, 0)
        body = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        box.pack_start(body, False, False, 0)
        self.sections[name] = head
        self.fold(head, body)
        head.connect("notify::expanded", lambda *_: self.keep_fold(name))
        return body

    def fold(self, head, body):
        """BODY is shown while HEAD's arrow is open."""
        body.set_no_show_all(True)
        self.folds.append((head, body))
        head.connect("notify::expanded", lambda *_: body.set_visible(head.get_expanded()))

    def keep_fold(self, name):
        if not self.unfolding:
            self.folded[name] = self.sections[name].get_expanded()
            rs_settings.save_folds(self.home, self.folded, self.lp)

    def unfold(self, key):
        """The option KEY in sight, for this time: how the player left its heading is kept."""
        self.unfolding = True
        self.section_of[key].set_expanded(True)
        self.unfolding = False
        for first, under in self.unders.items():
            if key in self.under[first]:
                under.set_expanded(True)

    def option_rows(self, box, name, rows, values):
        """ROWS under the heading NAME. An option that others belong to (rs_settings.under) has an arrow of its own,
        open while it or one of them is on, or by hand, with those behind it."""
        under = rs_settings.under([o.key for o in rows])
        self.under.update(under)
        behind = {k: first for first, others in under.items() for k in others}
        bodies = {}
        for o in rows:
            self.section_of[o.key] = self.sections[name]
            row = self.lines[o.key] = self.option_row(o, values)
            bodies.get(behind.get(o.key), box).pack_start(row, False, False, 0)
            if o.key in behind.values():
                bodies[o.key] = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
                bodies[o.key].set_margin_start(20)
                box.pack_start(bodies[o.key], False, False, 0)
                self.fold(self.unders[o.key], bodies[o.key])

    @staticmethod
    def row(name, control, detail, info=None, sensitive=True, arrow=None):
        """An option as rearmed-mods' settings app has one: its NAME, with INFO after it if there is one, over what it
        does, in smaller, dimmer letters; and at the right end CONTROL, every row's in line. ARROW, if there is one, is
        left of the name, in the margin. A click on the words turns a switch, as on a checkbox's."""
        words = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=1)
        words.set_margin_start(26)
        words.set_valign(Gtk.Align.CENTER)
        line = Gtk.Box(spacing=2)
        title = label(name)
        title.set_mnemonic_widget(control)  # (what a screen reader calls it)
        line.pack_start(title, False, False, 0)
        if info:
            line.pack_start(info, False, False, 0)
        words.pack_start(line, False, False, 0)
        hint = styled(label(detail, dim=True, wrap=True), "rs-hint")
        words.pack_start(hint, False, False, 0)
        left = Gtk.EventBox()
        left.add(words)
        if isinstance(control, Gtk.Switch):
            left.click = Gtk.GestureMultiPress(widget=left)  # (kept with the box: nothing else holds it)
            left.click.connect("released", lambda *_: control.set_active(not control.get_active()))
        if arrow:
            over = Gtk.Overlay()
            over.add(left)
            over.add_overlay(arrow)
            left = over
        control.set_valign(Gtk.Align.CENTER)
        b = Gtk.Box(spacing=12)
        b.title, b.hint = title, hint
        b.pack_start(left, True, True, 0)
        b.pack_end(control, False, False, 0)
        b.set_sensitive(sensitive)
        return b

    def info(self, text, where):
        """The information button after an option: its whole description, on hover and, at a click or a touch, in a
        bubble that stays open until the next click."""
        button = styled(Gtk.MenuButton(), "rs-info")
        button.set_relief(Gtk.ReliefStyle.NONE)
        button.set_valign(Gtk.Align.CENTER)
        button.set_focus_on_click(False)
        button.add(Gtk.Label(label="i"))  # (in a ring, drawn by the style sheet: the themes' icons for it differ)
        button.set_tooltip_text(text)
        bubble = Gtk.Popover()
        words = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8)
        for side in ("start", "end", "top", "bottom"):
            getattr(words, "set_margin_" + side)(12)
        about = label(text, wrap=True)
        about.set_max_width_chars(56)
        words.pack_start(about, False, False, 0)
        words.pack_start(styled(label(where, dim=True, wrap=True), "rs-hint"), False, False, 0)
        words.show_all()
        bubble.add(words)
        button.set_popover(bubble)
        # (no tooltip over the bubble while it is open)
        bubble.connect("show", lambda _: button.set_has_tooltip(False))
        bubble.connect("closed", lambda _: button.set_has_tooltip(True))
        self.infos.append(button)
        return button

    def option_row(self, o, values):
        value = values.get(o.key, "")
        there = rs_settings.available(o, self.lp)
        text = rs_settings.brief(o, self.lp) + ("" if there else " " + rs_settings.SOON)
        tip = rs_settings.where(o, self.home)
        more = rs_settings.detail(o, self.lp)
        info = self.info(more, tip) if more != rs_settings.brief(o, self.lp) else None
        kind = rs_settings.kind(o, self.lp)
        if kind[0] == "toggle":
            control = Gtk.Switch(active=value == "1" if value else kind[1])
        elif kind[0] in LISTS:  # (the outputs, the graphics cards: what this computer has, and the one set)
            control = rs_dropdown.Dropdown()
            self.fill(o, control, value)
        else:
            control = Gtk.Entry()
            control.set_text(value)
            control.set_width_chars(16)
        control.set_tooltip_text(tip)
        self.controls[o.key] = control
        arrow = None
        if o.key in self.under:
            arrow = self.unders[o.key] = Gtk.Expander()
            arrow.set_tooltip_text("More about %s" % rs_settings.title(o))
            arrow.set_halign(Gtk.Align.START)
            arrow.set_valign(Gtk.Align.CENTER)
            arrow.set_expanded(any(values.get(k) for k in (o.key,) + self.under[o.key]))
        control.connect("notify::active" if isinstance(control, Gtk.Switch) else "changed", self.changed, o.key)
        return self.row(rs_settings.title(o), control, text, info, there, arrow)

    def fill(self, o, control, value):
        """CONTROL shows VALUE, or the default where it is empty; a list, a value it hasn't too, as it is."""
        kind = rs_settings.kind(o, self.lp)
        if kind[0] == "toggle":
            control.set_active(value == "1" if value else kind[1])
        elif kind[0] in LISTS:
            if kind[0] == "sizes":
                pairs = rs_in_effect.sizes(self.screens(), self.full_screen())
            else:
                pairs = list(rs_settings.choices(o, value, self.lp))
            if value and value not in [v for _, v in pairs]:
                pairs.append((value, value))
            control.remove_all()
            for title, v in pairs:
                if not v:
                    title = rs_in_effect.entry(o.key, self.home, self.lp) or title
                control.append(v or "default", title)
            control.set_active_id(value or "default")
        else:
            control.set_text(value)

    def value(self, key):
        """What KEY's control shows, "" for the default."""
        control, kind = self.controls[key], rs_settings.kind(rs_settings.OPTION[key], self.lp)
        if kind[0] == "toggle":
            return "" if control.get_active() == kind[1] else "1" if control.get_active() else "0"
        if kind[0] in LISTS:
            v = control.get_active_id()
            return "" if v in (None, "default") else v
        return control.get_text().strip()

    def changed(self, control, _, key=None):
        """An option changed, by the player or as the page is filled. (A switch's signal has one argument more.)"""
        key = key or _
        if self.filling:
            return
        self.filling = True  # (what follows from it is not the player's)
        try:
            on = bool(self.value(key))
            if key in self.under:
                if key in rs_settings.GUITAR_DELAY:
                    self.turn_on_together(key, on)
                self.unders[key].set_expanded(any(self.value(k) for k in (key,) + self.under[key]))
        finally:
            self.filling = False
        self.follow()

    def turn_on_together(self, first, on):
        """The options that shorten the guitar's delay together: with the FIRST one ON the others are too, until the
        player switches one off again; without it they are as they were before."""
        others = self.under[first]
        if on:
            self.earlier = {k: self.value(k) for k in others}
        before = self.earlier or {}
        for k in others:
            self.fill(rs_settings.OPTION[k], self.controls[k], "1" if on else before.get(k, ""))
        if not on:
            self.earlier = None

    def hold(self, key, value, why=""):
        """KEY greyed and showing VALUE while another option decides it, with WHY under its name; with None the
        player's again, and as it was. What it is set to is kept either way, and saved (shown_values)."""
        if key not in self.controls or (value is None and key not in self.held):
            return
        o, control, line = rs_settings.OPTION[key], self.controls[key], self.lines[key]
        if value is None:
            self.fill(o, control, self.held.pop(key))
        else:
            self.held.setdefault(key, self.value(key))
            self.fill(o, control, value)
        line.hint.set_text(why if value is not None else rs_settings.brief(o, self.lp))
        for w in (control, line.title):
            w.set_sensitive(value is None)

    def follow(self):
        """What follows from the options as they are now: those another one decides, the empty fields' placeholders."""
        filling, self.filling = self.filling, True
        on = rs_in_effect.exclusive(self.home, self.lp, self.value("RS_AUDIO_EXCLUSIVE"))
        self.hold("RS_AUDIO_BACKEND", "alsa" if on else None, "Exclusive mode always uses ALSA.")
        self.hold("RS_RESOLUTION", *self.resolution_held())
        # OpenGL's multithreaded engine, as it was once OpenGL is chosen again
        threads, vulkan = "RS_GL_MTENGINE", "renderer" in self.controls and self.value("renderer") == "vulkan"
        kept = self.held[threads] if threads in self.held else self.value(threads)
        self.hold(threads, kept if vulkan else None, "For OpenGL only.")
        size = self.controls.get("RS_RESOLUTION")
        if size and "RS_RESOLUTION" not in self.held:
            offered = rs_in_effect.sizes(self.screens(), self.full_screen())
            if [r[0] for r in size.get_model()][:1] != [offered[0][0]]:  # (a window or full screen now, or the scale)
                self.fill(rs_settings.OPTION["RS_RESOLUTION"], size, self.value("RS_RESOLUTION"))
        shown = self.shown_values()
        for key, control in self.controls.items():
            if isinstance(control, Gtk.Entry):
                control.set_placeholder_text(rs_in_effect.text(key, self.home, self.lp, shown, self.steam,
                                                               self.refresh))
        self.filling = filling

    def resolution_held(self):
        """(what the resolution comes to where another option decides it, that one), or (None, "")."""
        full, scale = self.full_screen(), self.value("RS_METAL_SCALE")
        if scale not in ("", "100") and (full or self.lp):
            return rs_in_effect.drawn(self.screens(), full, scale) or "", "Render scale decides it."
        if self.lp and self.value("RS_D3D9_DISPLAY"):
            return self.value("RS_D3D9_DISPLAY"), "Desktop size decides it."
        if self.lp and rs_in_effect.ini_path(self.home, True) is None:
            return "", "Once the game is installed."
        return None, ""

    def full_screen(self):
        """Whether the game starts in full screen, as the page has it."""
        chosen = self.controls.get("RS_FULLSCREEN") and self.value("RS_FULLSCREEN")
        return chosen == "1" if chosen else rs_in_effect.window_mode(self.home, self.lp) != 0

    def screens(self):
        """The screens' sizes as the game has them: the desktop's own units, or every pixel with Full resolution."""
        display = Gdk.Display.get_default()
        every = "RS_METAL_RETINA" in self.controls and self.controls["RS_METAL_RETINA"].get_active()
        found = []
        for m in (display.get_monitor(i) for i in range(display.get_n_monitors())):
            g, s = m.get_geometry(), m.get_scale_factor() if every else 1
            found.append((g.width * s, g.height * s))
        return found

    def saved(self):
        """The options as the files have them; Learn & Play's resolution is the game's own."""
        values = rs_settings.read_options(self.home)
        if self.lp:
            values["RS_RESOLUTION"] = rs_in_effect.resolution(self.home)
        return {k: v for k, v in values.items() if v}

    @staticmethod
    def screens_rate():
        """The screens' refresh rate in Hz where they all have the same, else None: which one the game will be on isn't
        known here."""
        display = Gdk.Display.get_default()
        rates = {round(display.get_monitor(i).get_refresh_rate() / 1000) for i in range(display.get_n_monitors())}
        return rates.pop() if len(rates) == 1 and 0 not in rates else None

    def show_values(self, off, values):
        """The page at OFF, the mods switched off, and VALUES, as the files would have them; nothing is written."""
        for key, check in self.mods.items():
            check.set_active(key not in off)
        self.filling = True
        self.earlier = None
        for key in list(self.held):
            self.hold(key, None)
        for key, control in self.controls.items():
            self.fill(rs_settings.OPTION[key], control, values.get(key, ""))
        for first, others in self.under.items():
            self.unders[first].set_expanded(any(self.value(k) for k in (first,) + others))
        self.filling = False
        self.follow()
        # An advanced option that is set is in effect: it is not left out of sight
        for key in self.controls:
            if key in values and rs_settings.advanced(rs_settings.OPTION[key]):
                self.unfold(key)

    def reset(self):
        self.show_values(set(), {})

    def import_other(self):
        """The other game's settings and switches in this page, as the Mac sheet's button does (imported): Save keeps
        them. What only this page has stays as the page has it: the other game's files never hold those."""
        other = os.path.dirname(self.home) if self.lp else rs_lp.home_of(self.home)
        size = "" if self.lp else rs_in_effect.resolution(other)  # (Learn & Play's is in the game's own file)
        if not size and not any(os.path.exists(f(other)) for f in (rs_settings.settings_file, rs_settings.options_file)):
            alert(self, "Nothing to import", "%s has no settings of its own: everything there is at its default. This "
                  "page is left as it is." % EDITIONS[not self.lp], Gtk.MessageType.INFO)
            return
        both = {o.key for o in rs_settings.shown(not self.lp) if rs_settings.available(o, not self.lp)}
        values = {k: v for k, v in self.shown_values().items() if k not in both}
        there = rs_settings.read_options(other)
        if not self.lp:
            there["RS_RESOLUTION"] = size
        values.update((k, v) for k, v in there.items() if v and k in both and k in self.controls)
        self.show_values(rs_settings.read_mods_off(other), values)

    def shown_values(self):
        """The options' values the page shows that are not the default, whether they are ones it takes or not."""
        values = {key: self.held[key] if key in self.held else self.value(key) for key in self.controls}
        return {key: value for key, value in values.items() if value}

    def read(self):
        """(mods switched off, the options' values that are not the default, the first option whose value is not
        one it takes or None). An option the page does not show keeps the line it had."""
        off = {k for k, check in self.mods.items() if not check.get_active()}
        before = self.saved()
        values = {k: v for k, v in before.items() if k not in self.controls}
        values.update(self.shown_values())
        usb = rs_settings.USB_RULE_KEY
        if usb in self.controls and usb in before and usb not in values:
            values[usb] = "0"  # an answer to the window's suggestion, which it then makes no more
        for key in self.controls:
            o = rs_settings.OPTION[key]
            if key in values and rs_settings.kind(o, self.lp)[0] not in ("toggle",) + LISTS \
                    and not rs_settings.valid(o, values[key], self.lp):
                return off, values, o
        return off, values, None

    def run_page(self):
        """True when saved; "phone" when the phone's button was, which saves too."""
        while True:
            answer = self.run()
            if answer == Gtk.ResponseType.REJECT:
                self.reset()
                continue
            if answer == Gtk.ResponseType.APPLY:
                self.import_other()
                continue
            if answer not in (Gtk.ResponseType.OK, PHONE):
                return False
            done = True if answer == Gtk.ResponseType.OK else "phone"
            off, values, bad = self.read()
            if bad:
                self.unfold(bad.key)
                alert(self, "%s isn't valid" % rs_settings.title(bad), rs_settings.detail(bad, self.lp))
                continue
            try:
                rs_settings.save_mods_off(self.home, off)
                if self.lp:
                    size = values.pop("RS_RESOLUTION", "")
                    if size != rs_in_effect.resolution(self.home):
                        rs_in_effect.set_resolution(self.home, size)
                rs_settings.save_options(self.home, values)
            except OSError as e:
                alert(self, "The settings could not be saved", str(e))
                continue
            # Steady latency for USB audio: WirePlumber's rule written or removed as the switch is saved (nothing
            # when it is already so). The Mac game's page alone: Learn & Play's has not the switch, and leaves the rule
            # as it is.
            if self.lp:
                return done
            on = values.get(rs_settings.USB_RULE_KEY) == "1"
            try:
                _, note = rs_settings.apply_usb_rule(on)
            except OSError as e:
                note = "The rule for USB audio could not be %s: %s" % ("written" if on else "removed", e)
            if note:
                alert(self, rs_settings.title(rs_settings.OPTION[rs_settings.USB_RULE_KEY]), note, Gtk.MessageType.WARNING)
            return done


# --- on an Android phone --------------------------------------------------------------------------------------

class PhonePage(Gtk.Dialog):
    """Before the app is built and put on a phone (rs_android.py): what happens, what it takes, and, the first time, Google's
    licence for its tools, whose text is Google's own as it is now. It is the player's to accept, by the button."""

    def __init__(self, parent, home, name, mods=(), licence=rs_android.licence):
        super().__init__(title="Put the game on an Android phone", transient_for=parent, modal=True)
        apply_style(self)
        self.set_default_size(620, 0)
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=10)
        for side in ("start", "end", "top", "bottom"):
            getattr(box, "set_margin_" + side)(20)
        box.pack_start(styled(label("%s on an Android phone (beta)" % name), "rs-sheet-title"), False, False, 0)
        size = rs_android.download_size(home)
        box.pack_start(label("The installer builds an app from your installed game, which can take 10 to 30 minutes, then copies "
                             "it and the game to your phone over USB. You need a phone with Android 11 or later and 8 GB free, "
                             "and its cable. The installer says when to connect it and what to do on it.", wrap=True), False, False, 0)
        box.pack_start(label("The game on the phone is yours: don't share it. The songs in the game's dlc folder stay behind, "
                             "the ones you bought too. The app can take songs in later. " + ("These mods go along: %s." % ", ".join(mods) if mods else
                                                 "Mods need an Android version of their own, and you have none installed."), wrap=True), False, False, 0)
        self.terms = None
        if size:
            box.pack_start(label("It needs Google's Android tools: %d MB, downloaded from Google once. They come under this licence, "
                                 "between you and Google:" % (size // 10**6), wrap=True), False, False, 0)
            self.terms = Gtk.TextView()
            self.terms.set_editable(False)
            self.terms.set_cursor_visible(False)
            self.terms.set_wrap_mode(Gtk.WrapMode.WORD)
            for side in ("left", "right", "top", "bottom"):
                getattr(self.terms, "set_%s_margin" % side)(10)
            scroll = styled(Gtk.ScrolledWindow(), "rs-log-box")
            scroll.set_min_content_height(220)
            scroll.add(self.terms)
            box.pack_start(scroll, True, True, 0)
            link = Gtk.LinkButton(uri=rs_android.TERMS, label="The licence on Google's page")
            link.set_halign(Gtk.Align.START)
            link.connect("activate-link", lambda w: parent.open_uri(w.get_uri()) or True)
            box.pack_start(link, False, False, 0)
        self.get_content_area().pack_start(box, True, True, 0)
        self.add_button("Cancel", Gtk.ResponseType.CANCEL)
        self.go = self.add_button("I Accept, Continue" if size else "Continue", Gtk.ResponseType.OK)
        self.go.get_style_context().add_class("suggested-action")
        self.get_action_area().set_margin_bottom(14)
        self.get_action_area().set_margin_end(20)
        self.show_all()
        if size:
            self.go.set_sensitive(False)  # (until there is something to accept)
            self.terms.get_buffer().set_text("Loading the licence…")

            def load():
                text = licence()
                GLib.idle_add(lambda: self.show_terms(text) and False)
            away(load)

    def show_terms(self, text):
        self.terms.get_buffer().set_text(text or "The licence's text could not be loaded. Read it on Google's page (below) before "
                                         "you accept it.")
        self.go.set_sensitive(True)


# --- Third-party mods -----------------------------------------------------------------------------------------

class ModRow:
    def __init__(self, mod):
        self.mod = mod
        self.release = self.problem = None
        self.said, self.failed = "", False  # how the last install ended


class ModsPage(Gtk.Dialog):
    """The optional mods from other projects (rs_mods.py): what each does, what is installed, and its buttons. After the
    Mac installer's page (ThirdPartyModsSheet). UPDATE: [(mod, release)] to update at once (the window's offer was
    taken); with ASK off nothing is asked of the network (a test's picture)."""

    def __init__(self, parent, home, update=(), ask=True):
        super().__init__(title="Third-party mods", transient_for=parent, modal=True)
        apply_style(self)
        self.home, self.closed = home, False
        self.queue, self.busy = [], None   # one install at a time
        self.placing = self.stopping = False
        self.set_default_size(600, -1)
        self.set_resizable(False)
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        for side in ("start", "end", "top", "bottom"):
            getattr(box, "set_margin_" + side)(20)
        box.pack_start(styled(label("Third-party mods"), "rs-sheet-title"), False, False, 0)
        box.pack_start(label("These are third-party mods, not part of RS Re-ARMed. The game works without them. Each has "
                             "its own releases and support.", dim=True, wrap=True), False, False, 0)
        self.rows = [ModRow(m) for m in rs_mods.shown(home)]
        for row in self.rows:
            line = Gtk.Separator()
            line.set_margin_top(10)
            line.set_margin_bottom(6)
            box.pack_start(line, False, False, 0)
            box.pack_start(label(row.mod["name"], bold=True), False, False, 0)
            box.pack_start(label(rs_mods.text(row.mod), dim=True, wrap=True), False, False, 0)
            row.status = styled(label("", wrap=True), "rs-step")
            box.pack_start(row.status, False, False, 0)
            buttons = Gtk.Box(spacing=8)
            row.action, row.open, row.remove, row.more, row.cancel = (
                Gtk.Button(label=t) for t in ("Install", "Open", "Remove", "Read more on GitHub", "Cancel"))
            row.spinner = Gtk.Spinner()
            for b, clicked in ((row.action, self.act), (row.open, self.open_app), (row.remove, self.remove),
                               (row.more, self.read_more), (row.cancel, self.cancel)):
                b.connect("clicked", lambda _, clicked=clicked, row=row: clicked(row))
                b.get_accessible().set_description(row.mod["name"])
            row.more.set_tooltip_text(row.mod["page"])
            for w in (row.action, row.open, row.remove, row.more, row.cancel, row.spinner):
                w.set_no_show_all(w is not row.more)
                buttons.pack_start(w, False, False, 0)
            box.pack_start(buttons, False, False, 0)
        if not self.rows:
            box.pack_start(label("The list of mods is missing from this copy of RS Re-ARMed."), False, False, 0)
        self.get_content_area().pack_start(box, True, True, 0)
        self.done = self.add_button("Done", Gtk.ResponseType.CLOSE)
        self.done.get_parent().set_margin_end(20)
        self.done.get_parent().set_margin_bottom(14)
        self.connect("destroy", self.gone)
        # (a mod's own app may have installed or removed something meanwhile)
        self.connect("notify::is-active", lambda *_: self.is_active() and self.show_rows())
        for row in self.rows:
            row.release = next((r for m, r in update if m["id"] == row.mod["id"] and rs_mods.update_fits(m, home, r)), None)
            if row.release:
                self.queue.append(row)
            elif ask and rs_mods.installable(row.mod):
                away(self.look_up, row)
        self.show_all()
        self.show_rows()
        self.next()

    def gone(self, _):
        self.closed = True

    def later(self, what, *args):
        """WHAT done on the window's thread, unless the page has closed."""
        GLib.idle_add(lambda: (None if self.closed else what(*args)) and False)

    def look_up(self, row):
        try:
            found, problem = rs_mods.latest(row.mod), None
        except rs_mods.Refused as e:
            found, problem = None, str(e)
        except Exception as e:  # noqa: BLE001  (whatever it is, the page must not go on looking)
            found, problem = None, "Its newest version could not be looked up: %s." % e

        def got():
            row.release, row.problem = found, problem
            self.show_row(row)
        self.later(got)

    def show_rows(self):
        for row in self.rows:
            self.show_row(row)

    def show_row(self, row):
        s = rs_mods.status(row.mod, self.home, row.release, row.problem)
        busy = self.busy is row
        if busy:
            size = rs_mods.the_file(row.release)["size"]
            row.status.set_text("Installing %s…" % row.release["version"] if self.placing else
                                "Downloading %s (%s)…" % (row.release["version"], GLib.format_size(size)))
        else:
            row.status.set_text("\n".join(t for t in (s.text, row.said) if t))
        style = row.status.get_style_context()
        (style.add_class if not busy and (s.blocked or s.broken or row.failed) else style.remove_class)("rs-warning")
        row.action.set_label(s.action or "Install")
        row.action.set_visible(bool(s.action))
        row.action.set_sensitive(self.busy is None and not s.blocked)
        row.open.set_visible(os.path.isfile(rs_mods.app(row.mod)))
        row.open.set_sensitive(not busy)
        row.remove.set_visible(any(v is not None for _, v in rs_mods.games(row.mod, self.home)))
        row.remove.set_sensitive(self.busy is None)
        row.cancel.set_visible(busy)
        row.cancel.set_sensitive(not self.placing and not self.stopping)
        row.spinner.set_visible(busy)
        (row.spinner.start if busy else row.spinner.stop)()
        self.done.set_sensitive(self.busy is None)

    def next(self):
        if self.busy is not None or not self.queue:
            return
        row = self.busy = self.queue.pop(0)
        self.placing = self.stopping = False
        row.said, row.failed = "", False
        self.show_rows()
        away(self.install, row)

    def install(self, row):
        """(On a thread of its own.)"""
        def placing():
            self.placing = True
            self.later(self.show_rows)
        try:
            rs_mods.install(row.mod, self.home, row.release, placing, lambda: self.stopping)
            said, failed = "Done. Click Open to set it up.", False
        except rs_mods.Cancelled:
            said, failed = "", False
        except rs_mods.Refused as e:
            said, failed = str(e), True
        except Exception as e:  # noqa: BLE001  (whatever it is, the page must not stay busy)
            said, failed = "The mod could not be installed: %s" % e, True

        def ended():
            self.busy, self.placing = None, False
            row.said, row.failed = said, failed
            self.show_rows()
            self.next()
        self.later(ended)

    def act(self, row):
        self.queue.append(row)
        self.next()

    def cancel(self, _):
        if self.placing:
            return
        self.queue, self.stopping = [], True
        self.show_rows()

    def open_app(self, row):
        if not rs_mods.open_app(row.mod, self.home):
            alert(self, "%s could not be opened" % row.mod["name"], "Get it again from its page on GitHub.")

    def remove(self, row):
        if question(self, "Remove %s?" % row.mod["name"], "The game starts without it. Its settings are kept.",
                    ["Remove", "Cancel"]) != "Remove":
            return
        try:
            rs_mods.remove(row.mod, self.home)
            row.said, row.failed = "Removed.", False
        except rs_mods.Refused as e:
            row.said, row.failed = str(e), True
        self.show_row(row)

    def read_more(self, row):
        self.get_transient_for().open_uri(row.mod["page"])

    def run_page(self):
        while True:
            self.run()
            if self.busy is None:  # (Escape or the title bar's close during an install: Cancel is there for it)
                return


# --- the window -----------------------------------------------------------------------------------------------

SKIP = "Skip the Rest"
GUIDE_BUTTON = {"steam-missing": "Get Steam", "steam-starting": "Open Steam", "sign-in": "Open Steam",
                "wrong-account": "Open Steam", "wrong-account-mac": "Open Steam", "steam-offline": "Open Steam",
                "installing-game": "Open Steam", "download-stalled": "Try Again", "download-failed": "Try Again",
                "paste": "Try Again", "downloading-dlc": SKIP}


# Learn & Play's setup's sections (rs_lp.py, as learn-play.sh's) by the Mac installer's titles of the same steps
SECTION_STEPS = {"The Windows game": "Downloading the Windows game", "Your DLC": "Downloading your DLC",
                 "The app's own copy of the game files": "Copying the game files",
                 "Microsoft libraries": "Getting Microsoft libraries",
                 # (the Mac game's on arm64, rs_mac.py: its build, as Learn & Play's step is called)
                 "Building the Mac game for this PC": "Building the game"}


def section_step(line):
    """The step a setup's section header names ("== Building the game (translating it…)": "Building the game…"),
    for the window's step line, under the Mac installer's title for it (SECTION_STEPS); None for any other line.
    Learn & Play's setup (rs_lp.py) starts each of its sections with one, and the first progress line of some comes
    much later (the build's, after its first library)."""
    if not line.startswith("== "):
        return None
    name = line[3:].split(" (", 1)[0].strip()
    return SECTION_STEPS.get(name, name) + "…" if name else None


def plain_notes(notes):
    """A release's notes for a window: without the part every release has, a paragraph on one line, which the window
    wraps, and none of Markdown's marks for bold, links and headings."""
    notes = notes.replace("\r\n", "\n").split("\n## Install")[0]
    notes = re.sub(r"(?<=\S)\n[ ]*(?![ ]*(?:[-*#>|]|\d+\.) )(?=\S)", " ", notes)
    notes = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", notes)
    return re.sub(r"(?m)^#+ +|\*\*|`", "", notes).strip()


def no_title_bars(env=os.environ):
    """gamescope shows this window, as a Steam Deck's Game Mode does: with no title bar, and so no X to close it."""
    return bool(env.get("GAMESCOPE_WAYLAND_DISPLAY")) or "gamescope" in env.get("XDG_CURRENT_DESKTOP", "").lower()


class Installer(Gtk.Window):
    def __init__(self, home=None, steam=None):
        super().__init__(title="%s v%s" % (TITLE, version()))
        self.home = rs_install.home_folder(home)
        self.steam = steam
        self.child = None        # the setup or refresh that runs
        self.watch = None
        self.what = ""           # "install" or "refresh"
        self.stopped = False
        self.guide_code = ""
        self.mod_updates = []    # newer releases of the mods that are installed, until the player has answered
        self.offering = False    # the box offers them
        self.result_action = None
        self.result_second = None  # the box's second button when nothing runs, if not Show Log File
        self.log_file = None
        self.set_default_size(720, 640)
        self.set_icon_name("rs-rearmed")
        self.connect("delete-event", self.closing)
        apply_style(self)

        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        for side in ("start", "end", "top", "bottom"):
            getattr(box, "set_margin_" + side)(20)
        self.add(box)

        head = Gtk.Box(spacing=10)
        head.pack_start(label(TITLE, bold=True, big=True), False, False, 0)
        v = label("v%s" % version(build=True), dim=True)
        v.set_valign(Gtk.Align.END)
        v.set_margin_bottom(4)
        head.pack_start(v, False, False, 0)
        # A newer release, when there is one (ask_release): it opens the offer, as in the Mac installer's title row
        self.newer = styled(Gtk.LinkButton(uri=rs_install.PROJECT_URL + "/releases", label=""), "rs-newer")
        self.update = None       # what it is (rs_install.Release)
        self.updating = False    # it is being fetched and put in this one's place
        self.newer.set_valign(Gtk.Align.END)
        self.newer.set_margin_bottom(4)  # (on the version's line, and no taller than the title, so nothing moves)
        self.newer.connect("activate-link", lambda w: self.offer_release() or True)
        self.newer.set_no_show_all(True)
        head.pack_end(self.newer, False, False, 0)
        box.pack_start(head, False, False, 0)
        box.pack_start(styled(label("Sets up Rocksmith 2014 on Linux from your Steam copy of the game.", dim=True), "rs-hint"),
                       False, False, 0)

        line = Gtk.Box(spacing=10)
        line.set_margin_top(12)
        line.pack_start(styled(label("Game:"), "rs-row-label"), False, False, 0)
        self.game = rs_dropdown.Dropdown()
        games = GAMES if rs_lp.offered(self.home) else GAMES[:1]  # (Learn & Play where this build can set it up)
        if not rs_install.mac_game_here(self.home):
            games = GAMES[1:]  # (arm64 Linux without the Mac game's part: Learn & Play alone, whose setup says what
            # this build lacks for it)
        for value, title in games:
            self.game.append(value, title)
        lp_home = rs_lp.home_of(self.home)
        lp_there = rs_lp.installed(lp_home) or self.copy_missing(lp_home)
        lp_only = (lp_there and not rs_install.files_set_up(self.home)) or \
            not rs_install.mac_game_here(self.home)  # (files_set_up: on arm64, a Mac game setup begun is chosen)
        self.game.set_active_id("learnplay" if lp_only else "mac")
        self.game.connect("changed", lambda w: self.game_changed())
        line.pack_start(self.game, False, False, 0)
        box.pack_start(line, False, False, 0)
        line.set_no_show_all(len(games) == 1)  # (the Mac game alone: no choice to show)
        self.folder = folder = styled(label(self.folder_text()), "rs-row-label")
        folder.set_margin_top(8)
        box.pack_start(folder, False, False, 0)
        line = Gtk.Box(spacing=8)
        self.game_dir = Gtk.Entry()
        # Each game's own folder, the one its copy was made from to start with
        self.folders = {"mac": rs_install.chosen_folder(self.home) or "",
                        "learnplay": rs_install.chosen_folder(rs_lp.home_of(self.home)) or ""}
        self.shown_game = self.game.get_active_id()
        self.game_dir.set_text(self.folders[self.shown_game])
        self.game_dir.set_placeholder_text("Steam's download folder")
        line.pack_start(self.game_dir, True, True, 0)
        self.browse = Gtk.Button(label="Browse…")
        self.browse.connect("clicked", self.browse_game)
        line.pack_start(self.browse, False, False, 0)
        box.pack_start(line, False, False, 0)

        # The Mac's Build folder: for a game that is built on this PC
        self.build_label = styled(label("Build folder:"), "rs-row-label")
        self.build_label.set_margin_top(4)
        box.pack_start(self.build_label, False, False, 0)
        self.build_row = Gtk.Box(spacing=8)
        self.build_dir = Gtk.Entry()
        self.build_dir.set_tooltip_text("Where the installer builds the game. Another folder, on any drive, gets "
                                        "the build at the next Install, and the build files in the one before are "
                                        "deleted. It can't have a space in its path.")
        self.build_row.pack_start(self.build_dir, True, True, 0)
        self.build_browse = Gtk.Button(label="Browse…")
        self.build_browse.connect("clicked", self.browse_build)
        self.build_row.pack_start(self.build_browse, False, False, 0)
        box.pack_start(self.build_row, False, False, 0)

        # The Mac's Renderer row: its label, the choice, a short hint, and the settings' button at the right. Without
        # a renderer to choose it is not shown (load_choices), and the button is in one that says what is behind it.
        self.choices, self.choice_rows = {}, {}
        self.loading = False     # the lists are being filled: no choice of the user's
        names = Gtk.SizeGroup(mode=Gtk.SizeGroupMode.HORIZONTAL)
        self.settings = Gtk.Button(label="Settings and switches…")
        self.settings.connect("clicked", self.show_settings)
        line = Gtk.Box(spacing=10)
        line.set_margin_top(8)
        self.options_row = self.option_line("Game options:", None, "Custom songs, the mods, the sound; no reinstall")
        line.pack_start(self.options_row, True, True, 0)
        line.pack_end(self.settings, False, False, 0)
        box.pack_start(line, False, False, 0)
        control = self.choices["renderer"] = rs_dropdown.Dropdown()
        control.connect("changed", self.choice_changed, "renderer")
        row = self.choice_rows["renderer"] = self.option_line(
            "Renderer:", control, "Takes effect at the next start of the game", names)
        line.pack_start(row, True, True, 0)
        # The Mac's Game files: where RS Re-ARMed's own copy is
        self.place = rs_dropdown.Dropdown()
        self.place.connect("changed", self.place_changed)
        self.place.set_tooltip_text("RS Re-ARMed plays from its own copy of the game. On another drive it needs that "
                                    "drive connected. Install or Refresh Game Files moves a copy that is in the other place.")
        self.place_row = self.option_line("Game files:", self.place, "Where RS Re-ARMed's copy of the game goes", names)
        box.pack_start(self.place_row, False, False, 0)
        self.place_row.show()
        self.load_choices()
        # (a game that went back to OpenGL by itself wrote that while the window was open)
        self.connect("focus-in-event", lambda *_: self.load_choices(changed_only=True) or False)

        line = Gtk.Box(spacing=10)
        line.set_margin_top(4)
        line.pack_start(styled(label("Extras:"), "rs-row-label"), False, False, 0)
        hint = styled(label("Optional mods from other projects", dim=True), "rs-hint")
        hint.set_ellipsize(Pango.EllipsizeMode.END)
        line.pack_start(hint, True, True, 0)
        self.mods = Gtk.Button(label="Third-party mods…")
        self.mods.connect("clicked", lambda w: self.show_mods())
        line.pack_end(self.mods, False, False, 0)
        box.pack_start(line, False, False, 0)

        self.menu = Gtk.CheckButton(label="Add the game to the applications menu")
        self.menu.set_margin_top(6)
        self.menu.set_active(True)
        box.pack_start(self.menu, False, False, 0)
        self.cleanup = Gtk.CheckButton()
        self.cleanup.set_tooltip_text("Deletes only what the installer made in the build folder. A new version of RS "
                                      "Re-ARMed then has to build the game again, which takes as long as the first "
                                      "time. With the files kept that is mostly a matter of seconds.")
        box.pack_start(self.cleanup, False, False, 0)
        for w in (self.build_label, self.build_row, self.cleanup):
            w.show_all()
            w.set_no_show_all(True)
        self.load_places()

        self.bar = styled(Gtk.ProgressBar(), "rs-bar")
        self.bar.set_margin_top(14)
        box.pack_start(self.bar, False, False, 0)
        line = Gtk.Box(spacing=12)
        line.set_margin_top(4)
        self.step = styled(label("Ready"), "rs-step")
        self.step.set_ellipsize(Pango.EllipsizeMode.END)
        line.pack_start(self.step, True, True, 0)
        self.detail = styled(label("", dim=True), "rs-hint")
        line.pack_end(self.detail, False, False, 0)
        box.pack_start(line, False, False, 0)

        # What the user has to do now, or how the last run ended: between the progress and the log.
        self.guide = styled(Gtk.Frame(), "rs-guide")
        self.guide.set_shadow_type(Gtk.ShadowType.NONE)
        inner = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        for side in ("start", "end", "top", "bottom"):
            getattr(inner, "set_margin_" + side)(10)
        self.guide_title = label("", bold=True)
        self.guide_text = label("", wrap=True)
        self.guide_text.set_selectable(True)
        inner.pack_start(self.guide_title, False, False, 0)
        inner.pack_start(self.guide_text, False, False, 0)
        buttons = Gtk.Box(spacing=8)
        self.guide_action = Gtk.Button(label="")
        self.guide_action.connect("clicked", self.guide_clicked)
        self.guide_second = Gtk.Button(label="Stop")
        self.guide_second.connect("clicked", self.second_clicked)
        buttons.pack_start(self.guide_action, False, False, 0)
        buttons.pack_start(self.guide_second, False, False, 0)
        inner.pack_start(buttons, False, False, 0)
        self.guide.add(inner)
        self.guide.set_no_show_all(True)
        box.pack_start(self.guide, False, False, 4)

        self.log = Gtk.TextView()
        self.log.set_editable(False)
        self.log.set_cursor_visible(False)
        self.log.set_monospace(True)
        self.log.set_wrap_mode(Gtk.WrapMode.WORD_CHAR)
        self.log.set_left_margin(10)
        self.log.set_right_margin(10)
        self.log.set_top_margin(8)
        self.log.set_bottom_margin(8)
        scroll = styled(Gtk.ScrolledWindow(), "rs-log-box")
        scroll.set_shadow_type(Gtk.ShadowType.NONE)
        scroll.set_min_content_height(80)
        scroll.add(self.log)
        self.scroll = scroll
        box.pack_start(scroll, True, True, 4)

        line = Gtk.Box(spacing=8)
        line.set_margin_top(6)
        self.show_log = Gtk.Button(label="Show Log File")
        self.show_log.connect("clicked", lambda w: self.reveal(self.log_path()))
        self.refresh = Gtk.Button(label="Refresh Game Files")
        self.refresh.set_tooltip_text("Copy new DLC, custom songs and game updates from Steam into RS Re-ARMed's own "
                                      "copy of the game files")
        self.refresh.connect("clicked", lambda w: self.start("refresh"))
        self.play = Gtk.Button(label="Play")
        self.play.connect("clicked", lambda w: self.start_game())
        # The window's own X ends the installer, as on the Mac. A Close button only where windows have none.
        self.close_button = Gtk.Button(label="Close")
        self.close_button.connect("clicked", lambda w: self.close())
        self.install = Gtk.Button(label="Install")
        self.install.get_style_context().add_class("suggested-action")
        self.install.connect("clicked", lambda w: self.start("install"))
        line.pack_start(self.show_log, False, False, 0)
        line.pack_start(self.refresh, False, False, 0)
        line.pack_end(self.install, False, False, 0)
        line.pack_end(self.close_button, False, False, 0)
        line.pack_end(self.play, False, False, 0)
        box.pack_start(line, False, False, 0)

        for w in (self.show_log, self.refresh, self.play):
            w.set_no_show_all(True)  # there when there is something for them (update_buttons)
        self.close_button.set_no_show_all(True)
        self.close_button.set_visible(no_title_bars())
        self.set_log(self.what_happens())
        self.show_all()
        self.update_buttons()
        # the first button with something to do has the focus, not the folder field (whose hint then shows)
        (self.play if self.play.get_visible() else self.install).grab_focus()
        self.suggest_usb_steady()

    @staticmethod
    def option_line(title, control, hint, names=None):
        """A row's label, its CONTROL if it has one, and a short hint; in no show_all of the window's, as it is shown
        by what there is to choose (load_choices)."""
        line = Gtk.Box(spacing=10)
        name = styled(label(title), "rs-row-label")
        if names:
            names.add_widget(name)
        line.pack_start(name, False, False, 0)
        if control:
            line.pack_start(control, False, False, 0)
        words = styled(label(hint, dim=True), "rs-hint")
        words.set_ellipsize(Pango.EllipsizeMode.END)
        line.pack_start(words, True, True, 0)
        line.show_all()
        line.set_no_show_all(True)
        return line

    def load_choices(self, changed_only=False):
        """The renderer as the chosen game has it, its row there where there is a choice. CHANGED_ONLY: only when the
        game's files say something else than the list, as after Settings and switches, which has it too."""
        home, lp = self.edition_home(), self.learn_play()
        values = rs_settings.read_options(home)
        if changed_only and all((control.get_active_id() or "default") == (values.get(key) or "default")
                                for key, control in self.choices.items()):
            return
        there = rs_settings.has_vulkan()
        self.loading = True
        for key, control in self.choices.items():
            o, value = rs_settings.OPTION[key], values.get(key, "")
            control.remove_all()
            for title, v in rs_settings.choices(o, value, lp):
                control.append(v or "default", title)
            control.set_active_id(value or "default")
            if control.get_active() < 0:
                control.set_active(0)
            control.set_tooltip_text("%s\n\n%s" % (rs_settings.detail(o, lp), rs_settings.where(o, home)))
            self.choice_rows[key].set_visible(there)
        self.options_row.set_visible(not there)
        self.loading = False

    def choice_changed(self, control, key):
        """A choice is the chosen game's at once, as Play needs no Install before it: its file has it, and the rest of
        the game's options stay as they are."""
        chosen = control.get_active_id()
        if chosen is not None:
            self.save_choice(key, "" if chosen == "default" else chosen)

    def save_choice(self, key, value):
        if self.loading:
            return
        home = self.edition_home()
        values = rs_settings.read_options(home)
        values[key] = value
        try:
            rs_settings.save_options(home, values)
        except OSError as e:
            alert(self, "The choice could not be saved", str(e))
            self.load_choices()

    def ask_release(self):
        """The newest release, asked of GitHub away from the window's thread: when it is newer than this build, it
        is offered, as the Mac installer does at its start."""
        def ask():
            found = rs_install.latest_release()
            if found:
                GLib.idle_add(lambda: self.show_release(found) and False)
        away(ask)

    def show_release(self, release):
        """Offered once, and in the title row from then on for whoever chose Later."""
        self.update = release
        self.name_release()
        self.newer.set_uri(release.page)
        self.newer.set_tooltip_text("You are running v%s." % version())
        self.newer.show()
        self.offer_when_free()

    def name_release(self):
        self.newer.set_label(("Getting version %s…" if self.updating else "Version %s is available: get it")
                             % self.update.version)
        self.newer.set_sensitive(not self.updating)

    def offer_when_free(self):
        """The offer, once no setup runs and no page or question is open over the window."""
        if self.updating:
            return
        if self.child is not None or any(w.get_modal() and w.get_visible() for w in Gtk.Window.list_toplevels()):
            GLib.timeout_add(500, lambda: self.offer_when_free() and False)
        else:
            self.offer_release()

    def offer_release(self):
        """What is new in the release, after the Mac installer's offer: this AppImage replaced by the new one, when the
        release has a signature to check it by and this one can be replaced; else the release's page."""
        newest, page, notes = self.update[:3]
        blocked = rs_install.update_blocked() if self.update.signature else "It has no signature to check it by."
        d = Gtk.MessageDialog(transient_for=self, modal=True, message_type=Gtk.MessageType.INFO,
                              text="Version %s is available" % newest)
        have = "You are running v%s. " % version() + (blocked + " " if blocked and self.update.signature else "")
        d.format_secondary_text(have + (
            "Download the new AppImage from its page, make it executable and open it once: it takes this one's place "
            "in the applications menu. Your saves, settings and game files are kept." if blocked else
            "Update Now replaces this AppImage with v%s and opens it. Your saves, settings and game files are kept."
            % newest))
        notes = plain_notes(notes)
        if notes:
            text = Gtk.TextView(editable=False, cursor_visible=False, wrap_mode=Gtk.WrapMode.WORD_CHAR)
            text.get_buffer().set_text(notes)
            for side in ("left", "right", "top", "bottom"):
                getattr(text, "set_%s_margin" % side)(8)
            scroll = styled(Gtk.ScrolledWindow(), "rs-hint")
            scroll.set_shadow_type(Gtk.ShadowType.IN)
            scroll.set_size_request(460, 200)
            scroll.add(text)
            scroll.show_all()
            for side in ("start", "end"):
                getattr(scroll, "set_margin_" + side)(20)
            d.get_content_area().pack_start(scroll, True, True, 0)
        d.add_button("Later", Gtk.ResponseType.CANCEL)
        d.add_button("Open Download Page", Gtk.ResponseType.OK)
        if not blocked:
            d.add_button("Update Now", Gtk.ResponseType.ACCEPT)
        default = Gtk.ResponseType.OK if blocked else Gtk.ResponseType.ACCEPT
        d.set_default_response(default)
        d.get_widget_for_response(default).grab_focus()  # (else the notes have it, and Enter does nothing)
        answer = d.run()
        d.destroy()
        if answer == Gtk.ResponseType.OK:
            self.open_uri(page)
        elif answer == Gtk.ResponseType.ACCEPT:
            self.update_now()

    def update_now(self):
        """The new AppImage fetched, checked and put in this one's place, away from the window's thread, with nothing
        else started meanwhile; then it is opened, and this window goes."""
        if self.child is not None:
            alert(self, "A setup is running", "RS Re-ARMed can replace itself once it has ended or been stopped.",
                  Gtk.MessageType.INFO)
            return
        self.updating = True
        self.name_release()
        self.update_buttons()
        release = self.update

        def work():
            try:
                path, why = rs_install.install_update(release), ""
            except Exception as e:  # noqa: BLE001  (whatever it is, the window goes on and says it)
                path, why = None, str(e)
            GLib.idle_add(lambda: self.updated(path, why) and False)
        away(work)

    def updated(self, path, why):
        if path and rs_install.open_updated(path, self.home, self.steam):
            Gtk.main_quit()
            return
        self.updating = False
        self.name_release()
        self.update_buttons()
        if path:
            alert(self, "Version %s is in place" % self.update.version,
                  "It could not be opened from here: close this window and open RS Re-ARMed again.",
                  Gtk.MessageType.INFO)
            return
        d = Gtk.MessageDialog(transient_for=self, modal=True, message_type=Gtk.MessageType.ERROR,
                              text="RS Re-ARMed was not updated")
        d.format_secondary_text("%s\n\nThis version is as it was. Version %s is also on the download page."
                                % (why, self.update.version))
        d.add_buttons("Close", Gtk.ResponseType.CANCEL, "Open Download Page", Gtk.ResponseType.OK)
        answer = d.run()
        d.destroy()
        if answer == Gtk.ResponseType.OK:
            self.open_uri(self.update.page)

    def show_updated(self, before):
        """Opened by the version that replaced itself with this one (rs_install.open_updated)."""
        self.show_guide("RS Re-ARMed is now v%s" % version(build=True), "It replaced v%s. Your saves, settings and "
                        "game files are as they were." % before, second="")

    # --- the third-party mods

    def ask_mods(self):
        """The newest releases of the mods that are installed, asked away from the window's thread; offered in the box."""
        def ask():
            found = rs_mods.updates(self.home)

            def got():
                self.mod_updates = found
                self.offer_mods()
            if found:
                GLib.idle_add(lambda: got() and False)
        away(ask)

    def ask_broken(self):
        """The installed mods the game starts without: asked at the window's start and after an install, one question for
        each. What is to be updated is then updated on the page."""
        def look():
            found = rs_mods.broken(self.home)
            if found:
                GLib.idle_add(lambda: self.offer_broken(found) and False)
        away(look)

    def offer_broken(self, found):
        if self.child is not None:  # (a setup runs: its end asks again)
            return
        if any(isinstance(w, Gtk.Dialog) and w.get_visible() for w in Gtk.Window.list_toplevels()):
            GLib.timeout_add(500, lambda: self.offer_broken(found) and False)  # (a page is open: after it)
            return
        updates = []
        for mod, release in found:
            if not rs_mods.is_broken(mod, self.home):
                continue
            act = "Update" if release else "Open Its Page"
            said = question(self, "%s needs an update" % mod["name"],
                            "The installed version doesn't work with this version of RS Re-ARMed, so the game starts "
                            "without it. " + ("Update it to %s, or remove it." % release["version"] if release else
                                              "Look for a newer version on its page, or remove it."),
                            [act, "Remove", "Later"])
            if said == "Update":
                updates.append((mod, release))
            elif said == "Open Its Page":
                self.open_uri(mod["page"])
            elif said == "Remove":
                try:
                    rs_mods.remove(mod, self.home)
                except rs_mods.Refused as e:
                    alert(self, "%s was not removed" % mod["name"], str(e))
        if updates:
            self.show_mods(updates)

    def offer_mods(self):
        """The box offers them until the player answers, when nothing runs and it isn't saying something else."""
        if not self.mod_updates or self.child is not None or (self.guide.get_visible() and not self.offering):
            return
        # (the page may have updated one meanwhile)
        self.mod_updates = updates = [(m, r) for m, r in self.mod_updates if rs_mods.update_fits(m, self.home, r)]
        if self.offering:
            self.hide_guide()
        if not updates:
            return
        one = len(updates) == 1
        self.show_guide("%s %s available" % (" and ".join("%s %s" % (m["name"], r["version"]) for m, r in updates),
                                             "is" if one else "are"),
                        "%s you have installed. Quit the game before you update."
                        % ("This is a third-party mod" if one else "These are third-party mods"), "Update", "Later")

        def answered(update):
            self.mod_updates = []
            self.hide_guide()
            if update:
                self.show_mods(updates)
        self.offering = True
        self.result_action, self.result_second = lambda: answered(True), lambda: answered(False)

    def show_mods(self, update=()):
        page = ModsPage(self, self.home, update)
        page.run_page()
        page.destroy()
        self.offer_mods()  # (what is offered may be installed now)

    # --- what is there, and the buttons that follow from it

    def learn_play(self):
        return self.game.get_active_id() == "learnplay"

    def edition_home(self):
        """The chosen game's folder: the home, or its learn-play/."""
        return rs_lp.home_of(self.home) if self.learn_play() else self.home

    def folder_text(self):
        return "%s game folder (leave empty to download it with Steam):" % ("Windows" if self.learn_play() else "Mac")

    # --- the build's folder and the game files' place, the chosen game's

    @staticmethod
    def copy_missing(home):
        return rs_places.missing_copy(os.path.join(home, "game"))

    def built_here(self):
        return self.learn_play() or not rs_install.runs_as_is()

    def build_now(self):
        """The build's folder as the last setup had it: HOME/build, or the folder that was chosen."""
        home = self.edition_home()
        if os.environ.get("RS_BUILD_DIR") not in (None, "", rs_places.HOME):
            return rs_places.full(os.environ["RS_BUILD_DIR"])
        kept = rs_lp.kept_build_dir(home)
        return os.path.dirname(kept) if kept else os.path.join(home, "build")

    def build_choice(self):
        """The folder in the field, as --build-dir has it: another one than the last setup's gets a folder of the
        installer's own in it, as on the Mac, so that the build never lands among other files."""
        text = self.build_dir.get_text().strip()
        default = os.path.join(self.edition_home(), "build")
        if not text or rs_places.full(text) == default:
            return rs_places.HOME
        folder = rs_places.full(text)
        return folder if folder == self.build_now() else rs_places.own_folder(folder, rs_places.BUILD_FOLDER)

    def load_places(self):
        """What the chosen game's folder says of both, and whether its last setup deleted the build's files."""
        home, there = self.edition_home(), self.built_here()
        for w in (self.build_label, self.build_row, self.cleanup):
            w.set_visible(there)
        self.build_dir.set_text(rs_install.tilde(self.build_now()))
        self.cleanup.set_active(rs_places.build_deleted(home))
        self.cleanup.set_label("Delete build files after install (saves about %s)" %
                               ("0.5 GB" if self.learn_play() else "0.3 GB"))
        self.fill_places(rs_places.place_now(home))

    def fill_places(self, chosen):
        self.loading = True
        self.place.remove_all()
        self.place.append(rs_places.HOME, "In your home folder")
        for folder in dict.fromkeys((rs_places.place_now(self.edition_home()), chosen)):
            if folder != rs_places.HOME:
                self.place.append(folder, rs_install.tilde(folder))
        self.place.append(PICK, "On another drive…")
        self.place.set_active_id(chosen)
        self.place_chosen = chosen
        self.loading = False

    def place_changed(self, _):
        chosen = self.place.get_active_id()
        if self.loading or chosen is None:
            return
        if chosen == PICK:
            GLib.idle_add(lambda: self.pick_place() and False)  # (once the list has closed)
            return
        self.place_chosen = chosen

    def pick_place(self):
        folder = self.choose_folder("The folder for RS Re-ARMed's copy of the game")
        if folder:
            folder = rs_places.own_folder(folder, "RS Re-ARMed")
            if self.learn_play():
                folder = os.path.join(folder, rs_lp.FOLDER)
        self.fill_places(folder or self.place_chosen)

    def browse_build(self, _):
        folder = self.choose_folder("The folder to build the game in")
        if folder:
            self.build_dir.set_text(rs_install.tilde(rs_places.own_folder(folder, rs_places.BUILD_FOLDER)))

    def choose_folder(self, title):
        d = Gtk.FileChooserDialog(title=title, transient_for=self, action=Gtk.FileChooserAction.SELECT_FOLDER)
        d.add_buttons("Cancel", Gtk.ResponseType.CANCEL, "Choose", Gtk.ResponseType.OK)
        folder = d.get_filename() if d.run() == Gtk.ResponseType.OK else None
        d.destroy()
        return folder

    def game_changed(self):
        self.folder.set_text(self.folder_text())
        self.folders[self.shown_game] = self.game_dir.get_text()
        self.shown_game = self.game.get_active_id()
        self.game_dir.set_text(self.folders[self.shown_game])
        self.load_choices()
        self.load_places()
        if self.child is None:  # (how the other game's run ended is not this one's)
            self.hide_guide()
            self.bar.set_fraction(0.0)
            self.step.set_text("Ready")
            self.detail.set_text("")
            self.set_log(self.what_happens())
            self.suggest_usb_steady()
            self.offer_mods()
        self.update_buttons()

    def is_set_up(self):
        return rs_lp.installed(self.edition_home()) if self.learn_play() else rs_install.set_up(self.home)

    def what_happens(self):
        missing = self.copy_missing(self.edition_home())
        if missing:
            return missing[1] + "\n"
        if self.learn_play():
            if self.is_set_up():
                return ("Learn & Play is set up in %s.\n\nPlay starts the game. Refresh Game Files brings DLC bought "
                        "since, and checks the copy of the game's files. Custom songs go in %s, as PC archives "
                        "(*_p.psarc).\n" % (self.edition_home(), os.path.join(self.edition_home(), "game", "dlc")))
            return ("Click Build & Install. Steam downloads the Windows game (5.5 GB), then the installer builds it for this "
                    "PC. %s The build needs about 2 GB free. The installer tells you, in a box above this "
                    "text, whenever it needs you.\n\nWhat you need: Steam on this computer, signed in with the account "
                    "that owns Rocksmith 2014 Learn & Play, an internet connection, and clang or gcc from your "
                    "distribution's packages.\n%s"
                    % (rs_lp.build_time(), "" if rs_install.runs_as_is() else "\nLearn & Play on arm64 is a beta.\n"))
        if self.is_set_up():
            return ("RS Re-ARMed is set up in %s.\n\nPlay starts the game. Refresh Game Files brings DLC bought since, "
                    "and checks the copy of the game's files. Settings and switches change at the next start of the "
                    "game, with nothing to reinstall. Custom songs go in %s.\n"
                    % (self.home, os.path.join(self.home, "game", "dlc")))
        if not rs_install.runs_as_is():
            return self.mac_build_text()
        return ("Click Install. The installer does the rest and tells you, in a box above this text, whenever it needs "
                "you: a few minutes with the game already downloaded, and as long as the 6.4 GB download takes "
                "otherwise. You can use the computer meanwhile.\n\nWhat you need: Steam on this computer, signed in "
                "with the account that owns Rocksmith 2014 Edition - Remastered (the game doesn't have to be installed "
                "in Steam), and an internet connection. If anything is missing, the installer says what to do when it "
                "gets there.\n")

    def mac_build_text(self):
        """What Install does for the Mac game on arm64, where the game is built on the PC (rs_mac.py)."""
        import rs_mac  # (arm64's alone: the x86-64 AppImage has no rs_mac.py)
        try:
            cfg = rs_mac.config()
            took = " %s It needs about %s free." % (rs_mac.build_time(cfg), rs_mac.human(cfg["build_disk_bytes"]))
        except Exception:  # noqa: BLE001  (the figures not at hand: the text without them)
            took = ""
        return ("Click Build & Install. Steam downloads the Mac game if needed (6.4 GB), then the installer copies its "
                "files and builds the game for this PC.%s It tells you, in a box above this text, whenever it needs "
                "you.\n\n"
                "What you need: Steam on this computer, signed in with the account that owns Rocksmith 2014 Edition - "
                "Remastered, an internet connection, and clang or gcc from your distribution's packages.\n\nThe Mac "
                "game on arm64 is a beta.\n" % took)

    def update_buttons(self):
        running = self.child is not None or self.updating
        there = self.is_set_up()
        for w in (self.game, self.game_dir, self.browse, self.menu, self.build_dir, self.build_browse,
                  self.place, self.cleanup, *self.choices.values()):
            w.set_sensitive(not running)
        self.settings.set_sensitive(not running)
        self.mods.set_sensitive(not running)
        self.install.set_sensitive(not running)
        self.install.set_label("Install Again" if there else "Build & Install" if self.built_here() else "Install")
        self.refresh.set_visible(there)
        self.refresh.set_sensitive(there and not running)
        self.play.set_visible(there)
        self.play.set_sensitive(there and not running)
        self.show_log.set_visible(os.path.exists(self.log_path()))

    # --- the log

    def log_path(self):
        return os.path.join(self.edition_home(), "logs", "installer.log")

    def set_log(self, text):
        self.log.get_buffer().set_text(text)

    def add_log(self, text):
        buf = self.log.get_buffer()
        buf.insert(buf.get_end_iter(), text)
        adj = self.scroll.get_vadjustment()
        GLib.idle_add(lambda: adj.set_value(adj.get_upper()) and False)
        if self.log_file:
            self.log_file.write(text)
            self.log_file.flush()

    # --- the box: a step of the user's, or how a run ended

    def show_guide(self, title, text, action="", second="Stop"):
        self.guide_title.set_text(title)
        self.guide_text.set_text(text)
        self.guide_action.set_label(action)
        self.guide_action.set_visible(bool(action))
        self.guide_action.set_sensitive(True)
        self.guide_second.set_label(second)
        self.guide_second.set_visible(bool(second))
        self.guide.show()
        for w in (self.guide.get_child(), self.guide_title, self.guide_text):
            w.show()
        self.guide_action.get_parent().show()

    def hide_guide(self):
        self.guide_code, self.result_action, self.result_second = "", None, None
        self.offering = False
        self.guide.hide()

    def guide_clicked(self, _):
        if self.child is None:
            if self.result_action:
                self.result_action()
            return
        if self.guide_code == "steam-missing":
            self.open_uri(STEAM_PAGE if rs_install.runs_as_is() else STEAM_PAGE_ARM64)
        elif self.guide_code == "downloading-dlc":
            self.child.send_signal(signal.SIGUSR1)  # (rs_install.fetch_dlc)
            self.guide_action.set_sensitive(False)
            self.guide_text.set_text("Skipping: the DLC Steam is downloading now are finished first. Refresh Game "
                                     "Files gets the others later.")
        elif self.guide_code in ("download-stalled", "download-failed", "paste"):
            try:
                self.child.send_signal(signal.SIGUSR1)  # (gamefiles.mac_game: the download's Try Again)
            except OSError:
                pass
        else:  # (the Steam the setup or refresh waits on: its choice, by the copy's Steam too)
            rs_install.steam_open(None, rs_install.steam_folder(self.steam, rs_install.recorded_steam(self.home)))

    def second_clicked(self, _):
        if self.child is None:
            if self.result_second:
                self.result_second()
            else:
                self.reveal(self.log_path())
        else:
            self.stop()

    # --- Steady latency for USB audio, suggested while a USB audio device is plugged in and the player hasn't chosen

    def suggest_usb_steady(self, then=None):
        """True when the box suggests it; THEN, after the player's answer."""
        if self.child is not None or not self.is_set_up():
            return False
        try:
            names = rs_settings.usb_rule_suggested(self.home)
        except OSError:
            return False
        if not names:
            return False
        title = rs_settings.title(rs_settings.OPTION[rs_settings.USB_RULE_KEY])
        self.show_guide(
            "%s is recommended" % title,
            "%s %s plugged in. With %s, PipeWire gives USB audio devices a lower delay from the guitar to the sound, "
            "often by several milliseconds, and the same at every start. It is a WirePlumber setting, so it applies to "
            "every program using USB audio, and turning it on restarts WirePlumber, which stops other sound for a "
            "moment. %s can change it later." % (" and ".join(names), "is" if len(names) == 1 else "are", title,
                                                 "The Mac game's Settings and switches" if self.learn_play() else
                                                 "Settings and switches"),
            "Turn On", "No Thanks")
        self.result_action = lambda: self.choose_usb_steady(True, then)
        self.result_second = lambda: self.choose_usb_steady(False, then)
        return True

    def choose_usb_steady(self, on, then=None):
        self.hide_guide()
        values = rs_settings.read_options(self.home)
        values[rs_settings.USB_RULE_KEY] = "1" if on else "0"
        try:
            rs_settings.save_options(self.home, values)
            note = rs_settings.apply_usb_rule(True)[1] if on else None
        except OSError as e:
            note = "The setting could not be saved: %s" % e
        if note:
            alert(self, rs_settings.title(rs_settings.OPTION[rs_settings.USB_RULE_KEY]), note, Gtk.MessageType.WARNING)
        if then:
            then()
        self.offer_mods()

    # --- a run

    def command(self, what):
        argv = [sys.executable, "-I", os.path.join(rs_install.HERE, "rs_install.py"), "--home", self.home]
        if self.steam:
            argv += ["--steam", self.steam]
        if what == "android":  # (started from PhonePage alone, whose button accepts Google's licence)
            return argv + ["android", "--accept-licence", "--progress-lines"] + (["--learn-play"] if self.learn_play() else [])
        argv += ["setup" if what == "install" else "refresh", "--progress-lines"]
        if self.learn_play():
            argv += ["--learn-play"]
        if what == "install" and self.game_dir.get_text().strip():
            argv += ["--game", os.path.expanduser(self.game_dir.get_text().strip())]
        if self.place_chosen != rs_places.place_now(self.edition_home()):
            argv += ["--game-files", self.place_chosen if self.place_chosen == rs_places.HOME or not self.learn_play()
                     else os.path.dirname(self.place_chosen)]
        if what == "install" and self.built_here():
            argv += ["--build-dir", self.build_choice()]
            if self.cleanup.get_active():
                argv += ["--delete-build"]
        return argv

    def start(self, what):
        if self.child is not None:
            return
        try:  # (before installer.log is started anew: the one there is the running setup's)
            rs_install.no_setup(self.edition_home())
        except rs_install.Failure as e:
            alert(self, str(e), "", Gtk.MessageType.INFO)
            return
        if what == "install" and self.built_here():
            build = self.build_choice()
            if build != rs_places.HOME and any(c.isspace() for c in build):
                alert(self, "Choose a folder without spaces", "The build doesn't work in a folder with a space in its "
                      "path: %s" % build)
                return
        self.what, self.stopped = what, False
        self.hide_guide()
        self.log_file = rs_install.installer_log(self.edition_home(), what)  # (the one before: previous-installer.log)
        self.set_log("")
        self.bar.set_fraction(0.0)
        self.step.set_text("Starting…")
        self.detail.set_text("")
        try:
            self.child = subprocess.Popen(self.command(what), stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                          stdin=subprocess.DEVNULL)
        except OSError as e:
            self.child = None
            self.finished(1, str(e))
            return
        self.pending = b""
        self.said = []
        self.watch = GLib.io_add_watch(self.child.stdout, GLib.PRIORITY_DEFAULT, GLib.IO_IN | GLib.IO_HUP, self.output)
        self.update_buttons()

    def output(self, source, condition):
        data = os.read(source.fileno(), 65536) if condition & GLib.IO_IN else b""
        if data:
            self.pending += data
            *lines, self.pending = self.pending.split(b"\n")
            for raw in lines:
                self.line(raw.decode("utf-8", "replace"))
            return True
        if self.pending:
            self.line(self.pending.decode("utf-8", "replace"))
        code = self.child.wait()
        self.child, self.watch = None, None
        self.finished(code, rs_install.last_words(self.said))
        return False

    def line(self, line):
        if line.startswith("progress "):
            _, fraction, text = (line.split(" ", 2) + [""])[:3]
            try:
                self.bar.set_fraction(min(max(float(fraction), 0.0), 1.0))
            except ValueError:
                pass
            # "Downloading the Mac game… 1.2 GB of 6.4 GB": the step, and how far it is
            step, sep, far = text.partition("… ")
            self.step.set_text(step + ("…" if sep else ""))
            self.detail.set_text(far)
        elif line.startswith("guide\t"):
            parts = line.split("\t")
            if len(parts) >= 4:
                self.guide_code = parts[1]
                button = GUIDE_BUTTON.get(parts[1], "")
                if parts[1] == "steam-missing" and not rs_install.runs_as_is():
                    button = "Open the Guide"
                self.show_guide(parts[2], parts[3], button)
                self.add_log("== %s\n%s\n" % (parts[2], parts[3]))
            else:
                self.hide_guide()
        elif line.strip():
            step = section_step(line)
            if step:  # a new section of the setup: the step line says it at once, not at its first progress
                self.step.set_text(step)
                self.detail.set_text("")
            self.said.append(line)
            self.add_log(line + "\n")

    def stop(self):
        if self.child is not None:
            self.stopped = True
            try:
                self.child.terminate()
            except OSError:
                pass

    def finished(self, code, said):
        if self.log_file:
            if self.stopped:
                self.log_file.write("Stopped: what is done is kept, and the next run goes on from there.\n")
            self.log_file.close()
            self.log_file = None
        self.hide_guide()
        self.detail.set_text("")
        again = lambda: self.start(self.what)  # noqa: E731
        if self.stopped:
            self.step.set_text("Stopped")
            self.show_guide("Stopped", "What is done is kept: the next run goes on from there.", "Try Again", "Show Log File")
            self.result_action = again
        elif code:
            self.step.set_text("Failed")
            self.show_guide({"refresh": "The refresh did not finish", "android": "The game is not on the phone yet"}.get(
                self.what, "The install did not finish"),
                            said or "See the log.", "Try Again", "Show Log File")
            self.result_action = again
        else:
            self.load_places()
            self.bar.set_fraction(1.0)
            note = ""
            if self.what == "install" and self.menu.get_active():
                try:
                    note = "\n" + (rs_lp.menu_entry if self.learn_play() else rs_install.menu_entry)(self.home)
                    self.add_log(note.strip() + "\n")
                except OSError as e:
                    note = "\nThe applications menu entry could not be written: %s" % e
            self.step.set_text("Done")

            def done():
                if self.what == "android":
                    self.show_guide("The game is on your phone",
                                    "You can unplug it. Open %s on the phone to play. To update the app after an update of "
                                    "RS Re-ARMed, put the game on the phone again: only what changed is copied, and the saves "
                                    "on the phone stay." % rs_android.app_name(self.learn_play()), "", "Show Log File")
                    return
                self.show_guide("The game files are up to date" if self.what == "refresh" else
                                "%s is installed" % (rs_lp.NAME if self.learn_play() else "RS Re-ARMed"),
                                ("Custom songs go in %s." % os.path.join(self.edition_home(), "game", "dlc")) + note
                                + ("" if self.what == "refresh" or rs_mods.any_installed(self.home) else
                                   "\nOptional extras from other projects are under Third-party mods…, above."),
                                "Play",
                                "Show Log File")
                self.result_action = self.start_game
            if self.what != "install" or not self.suggest_usb_steady(then=done):
                done()
            self.ask_broken()
        self.update_buttons()

    # --- the rest

    def start_game(self):
        lp = self.learn_play()
        if rs_install.game_running("learn-play" if lp else None):
            alert(self, "%s is already running" % (rs_lp.NAME if lp else "RS Re-ARMed"), "Quit the game first.",
                  Gtk.MessageType.INFO)
            return
        try:  # (a start under way, which has no process of the game's name yet)
            with rs_install.one_game(self.edition_home(), "learn-play" if lp else None):
                pass
        except rs_install.Failure as e:
            alert(self, str(e), "", Gtk.MessageType.INFO)
            return
        rs_install.spawn(rs_install.play_argv(self.home, self.steam) + (["--learn-play"] if lp else []))

    def settings_page(self):
        """The chosen game's Settings and switches: the Mac game's, or Learn & Play's, in its own folder."""
        return SettingsPage(self, self.edition_home(), self.learn_play())

    def show_settings(self, _):
        page = self.settings_page()
        answer = page.run_page()
        page.destroy()
        self.load_choices(changed_only=True)
        if answer == "phone":
            self.put_on_phone()

    def phone_page(self):
        lp = self.learn_play()
        return PhonePage(self, self.home, rs_install.game_name("learn-play" if lp else None), rs_android.mods(self.home, lp))

    def put_on_phone(self):
        page = self.phone_page()
        answer = page.run()
        page.destroy()
        if answer == Gtk.ResponseType.OK:
            self.start("android")

    def browse_game(self, _):
        folder = self.choose_folder("The %s game's folder" % ("Windows" if self.learn_play() else "Mac"))
        if folder:
            self.game_dir.set_text(folder)

    def open_uri(self, uri):
        try:
            Gtk.show_uri_on_window(self, uri, Gdk.CURRENT_TIME)
        except GLib.Error:
            rs_install.spawn(["xdg-open", uri])

    def reveal(self, path):
        self.open_uri(GLib.filename_to_uri(os.path.dirname(path) if os.path.isfile(path) else path, None))

    def closing(self, *_):
        if self.child is None:
            Gtk.main_quit()
            return False
        d = Gtk.MessageDialog(transient_for=self, modal=True, message_type=Gtk.MessageType.QUESTION,
                              text="Stop the install?")
        d.format_secondary_text("What is done is kept: the next run goes on from there.")
        d.add_buttons("Keep Going", Gtk.ResponseType.CANCEL, "Stop and Close", Gtk.ResponseType.OK)
        answer = d.run()
        d.destroy()
        if answer != Gtk.ResponseType.OK:
            return True
        self.stop()
        Gtk.main_quit()
        return False


def screenshot(window, path):
    """A picture of WINDOW as it is drawn, then the end (a test's eyes)."""
    def take():
        w = window.get_window()
        pixbuf = Gdk.pixbuf_get_from_window(w, 0, 0, w.get_width(), w.get_height())
        pixbuf.savev(path, "png", [], [])
        os._exit(0)  # (a page's own loop may be the one that runs: the picture is all this start was for)
    GLib.timeout_add(700, take)


def main(argv=None):
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("--home")
    ap.add_argument("--steam")
    ap.add_argument("--screenshot")
    ap.add_argument("--page", default="")
    ap.add_argument("--run", default="", help=argparse.SUPPRESS)  # install or refresh, started at once (a test)
    a = ap.parse_args(argv)
    # The window's app id on Wayland and its class on X11, as the game's (shell.c: SDL_HINT_APP_ID) and the menu
    # entry's StartupWMClass: the desktop shows the entry's name and icon for it, not Python's
    GLib.set_prgname("rs-rearmed")
    Gdk.set_program_class("rs-rearmed")
    if not a.screenshot:  # (KDE Plasma's title-bar icon comes from that entry alone; a test's picture writes nothing)
        rs_install.window_entry(rs_install.home_folder(a.home))
    ok, _ = Gtk.init_check(sys.argv[:1])
    if not ok:
        sys.stderr.write("rs-rearmed: no display to open the installer's window on\n")
        return 1
    win = Installer(a.home, a.steam)
    before = os.environ.pop("RS_UPDATED_FROM", "")  # (the window's alone: no game or setup it starts has it)
    if before:
        win.show_updated(before)
    if not a.screenshot or os.environ.get("RS_UPDATE_URL"):  # (a test's picture: only a test's answer)
        win.ask_release()
    if not a.screenshot:
        win.ask_broken()
        win.ask_mods()
    if a.page in ("settings", "advanced", "info"):
        page = win.settings_page()
        if a.page in ("advanced", "info"):
            page.advanced_check.set_expanded(a.page == "advanced")
            page.set_default_size(680, 1500)
            page.resize(680, 1500)
        if a.page == "info":  # (the first option's bubble, open)
            GLib.timeout_add(300, lambda: page.infos[0].set_active(True) and False)
        if a.screenshot:
            screenshot(page, a.screenshot)
        GLib.idle_add(lambda: page.run_page() and False)
    elif a.page == "mods":
        page = ModsPage(win, win.home, ask=not a.screenshot)
        if a.screenshot:
            screenshot(page, a.screenshot)
        GLib.idle_add(lambda: page.run_page() and False)
    elif a.page == "phone":
        page = win.phone_page()
        if a.screenshot:
            GLib.timeout_add(3000, lambda: screenshot(page, a.screenshot) and False)  # (the licence's text loaded)
        GLib.idle_add(lambda: page.run() and False)
    elif a.screenshot and not a.run:
        screenshot(win, a.screenshot)
    if a.run in ("install", "refresh"):
        GLib.idle_add(lambda: win.start(a.run) and False)
        if a.screenshot:  # when the run has ended
            def done():
                if win.child is None and win.what:
                    screenshot(win, a.screenshot)
                    return False
                return True
            GLib.timeout_add(300, done)
    Gtk.main()
    return 0


if __name__ == "__main__":
    sys.exit(main())
