"""A drop-down list that opens whole, under its button: Gtk.ComboBoxText with a list of its own in place of GTK's.

GTK 3 lays a combo box's menu over the button, the current entry on the pointer. With KDE Plasma's theme (Breeze) on
Wayland that menu gets scroll arrows for any number of entries, over the first and the last of them: a list of two was
two halves of a line. GTK's other way (-GtkComboBox-appears-as-list) goes off the screen's edge on Wayland, where a
program isn't told where its window is. This one is a popover: in the window, so on Wayland and X11 alike; under the
button, or above it when there is more room there; with a scrollbar when there is no room for all of it.

Everything else is the combo box's (append, get_active_id, set_active_id, "changed", its look, what a screen reader
hears), but for the wheel, which scrolls the page under the pointer and never changes the value.

rs-rearmed has it as linux/install/rs_dropdown.py, and rearmed-mods as linux/gui/dropdown.py: the same file.
"""
import time

import gi

gi.require_version("Gtk", "3.0")
gi.require_version("Gdk", "3.0")
from gi.repository import Gdk, GLib, Gtk  # noqa: E402

TYPING = 1.0  # seconds after which a letter begins a new word
# What a key does in the list: (entries, pages) to go, or where to
MOVES = {"Up": (-1, 0), "Down": (1, 0), "Page_Up": (0, -1), "Page_Down": (0, 1), "Home": "first", "End": "last"}


class Dropdown(Gtk.ComboBoxText):
    def __init__(self):
        super().__init__()
        self.popover = None      # the open list's
        self.pressed = False
        self.pointer = None      # where it last was on the screen, once it is known
        self.wheeled = False     # the wheel moved the list last, not a key
        self.typed, self.typed_at = "", 0.0
        self.button = None
        self.forall(lambda w: self.find_button(w))
        # "event" comes before GTK's own handler of a press, which opens its menu there and then
        self.button.connect("event", self.on_button)
        # Every other way to open it is this signal: Space and Return on the button, Alt+Down, a touch, a screen reader
        self.connect("popup", self.on_popup)
        # The wheel is the page's: not GTK's change of value; a touchpad's too, which GTK's button hasn't asked for
        self.button.add_events(Gdk.EventMask.SMOOTH_SCROLL_MASK)
        self.connect("scroll-event", lambda *_: self.stop_emission_by_name("scroll-event") or False)
        self.connect("unmap", lambda *_: self.close())

    def find_button(self, widget):
        if isinstance(widget, Gtk.ToggleButton):
            self.button = widget
        elif isinstance(widget, Gtk.Container):
            widget.forall(self.find_button)

    def on_button(self, button, event):
        kind = event.type
        if kind not in (Gdk.EventType.BUTTON_PRESS, Gdk.EventType.BUTTON_RELEASE) or event.button.button != 1:
            # (a double click's own events too, which are after its presses)
            return kind in (Gdk.EventType._2BUTTON_PRESS, Gdk.EventType._3BUTTON_PRESS)
        if kind == Gdk.EventType.BUTTON_PRESS:
            self.pressed = True
            button.grab_focus()
            return True
        pressed, self.pressed = self.pressed, False
        x, y = event.button.x, event.button.y
        self.pointer = event.button.x_root, event.button.y_root
        if pressed and 0 <= x < button.get_allocated_width() and 0 <= y < button.get_allocated_height():
            self.popup()
        return True

    def on_popup(self, _):
        self.stop_emission_by_name("popup")
        if self.popover is None and len(self.get_model()):
            self.open()

    def room(self):
        """The height the list can have (above the button, under it), in the window."""
        window = self.get_toplevel()
        inside = window.get_child() if isinstance(window, Gtk.Window) and window.get_child() else window
        _, top = self.translate_coordinates(inside, 0, 0)
        return top, inside.get_allocated_height() - top - self.get_allocated_height()

    def open(self):
        rows = Gtk.ListBox()
        rows.set_selection_mode(Gtk.SelectionMode.BROWSE)
        rows.set_activate_on_single_click(True)
        active = self.get_active()
        for i, entry in enumerate(self.get_model()):
            line = Gtk.Box(spacing=2)  # (margins that make the list about as wide as the button, under its text)
            for side, margin in (("start", 6), ("end", 3), ("top", 4), ("bottom", 4)):
                getattr(line, "set_margin_" + side)(margin)
            line.pack_start(Gtk.Label(label=entry[0] or "", xalign=0), True, True, 0)
            mark = Gtk.Image.new_from_icon_name("object-select-symbolic", Gtk.IconSize.MENU)
            mark.set_opacity(1 if i == active else 0)  # (its room kept in every row)
            line.pack_start(mark, False, False, 0)
            row = Gtk.ListBoxRow()
            row.add(line)
            row.get_accessible().set_name(entry[0] or "")
            rows.add(row)
        rows.connect("row-activated", lambda _, row: self.choose(row.get_index()))
        rows.connect("key-press-event", self.on_key)  # (before GTK's own keys for a list)
        for name in ("enter-notify-event", "motion-notify-event"):
            rows.connect_after(name, self.on_pointer)
        scroll = Gtk.ScrolledWindow()
        scroll.set_overlay_scrolling(False)
        scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.NEVER)
        scroll.set_propagate_natural_height(True)
        scroll.set_propagate_natural_width(True)
        scroll.add(rows)
        scroll.connect("scroll-event", self.on_wheel)
        scroll.get_vadjustment().connect("value-changed", self.on_scrolled)
        scroll.show_all()

        self.popover = popover = Gtk.Popover(relative_to=self)
        self.rows, self.scroll, self.typed, self.wheeled = rows, scroll, "", False
        popover.add(scroll)
        popover.connect("closed", lambda _: self.closed(popover))
        self.button.set_active(True)  # (drawn pressed while its list is open)
        self.tip = self.get_has_tooltip()
        self.set_has_tooltip(False)  # (it would come up over the list)
        popover.popup()
        # Now that it is shown (and nothing of it drawn yet) it has its sizes, and what GTK and the theme put around the
        # list: the pointer, the shadow, the border
        width, height = scroll.get_preferred_width()[1], scroll.get_preferred_height()[1]
        around = popover.get_preferred_height()[1] - height
        whole = rows.get_preferred_height()[1] + around
        above, under = self.room()
        below = whole <= under or under >= above
        popover.set_position(Gtk.PositionType.BOTTOM if below else Gtk.PositionType.TOP)
        room = int(under if below else above)
        if whole > room:
            scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
            line = rows.get_row_at_index(0).get_preferred_height()[1]
            scroll.set_max_content_height(max(2, (room - around) // line) * line)  # (whole entries)
        scroll.set_size_request(max(width, self.get_allocated_width()), -1)
        self.go(max(0, active))
        self.placed = rows.connect_after("size-allocate", self.on_placed)
        # Its size is from the window's: one made larger or smaller closes it
        self.window = self.get_toplevel()
        size = self.window.get_allocated_width(), self.window.get_allocated_height()
        self.resized = self.window.connect("size-allocate", lambda _, a: (a.width, a.height) != size and self.close())

    def go(self, index):
        """The list's one highlight, which the keys and the pointer both move, to the entry at INDEX, in sight."""
        row = self.rows.get_row_at_index(index)
        if row:
            self.rows.select_row(row)
            row.grab_focus()
            self.show_row()

    def on_pointer(self, rows, event):
        """The highlight goes with the pointer, as in a menu; not when it is the list that moved under it, by a key."""
        for row in rows.get_children():  # GTK's own mark of the row under it, a second highlight in some themes
            row.unset_state_flags(Gtk.StateFlags.PRELIGHT)
        if self.popover is None:  # (it is fading away)
            return False
        before, self.pointer = self.pointer, (event.x_root, event.y_root)
        if before not in (None, self.pointer):
            self.go_to_pointer(event.y)
        return False

    def go_to_pointer(self, y):
        row, bar = self.rows.get_row_at_y(int(y)), self.scroll.get_vadjustment()
        if row and row is not self.rows.get_selected_row():
            at, wheeled, self.wheeled = bar.get_value(), self.wheeled, False
            self.rows.select_row(row)
            row.grab_focus()
            bar.set_value(at)  # (an entry half in sight stays so: the list doesn't move under the pointer)
            self.wheeled = wheeled

    def on_wheel(self, *_):
        self.wheeled = True
        return False

    def on_scrolled(self, _):
        """The wheel brought another entry under the pointer."""
        window = self.rows.get_window()
        if self.popover is not None and self.wheeled and window:
            _, x, y, _ = window.get_device_position(self.get_display().get_default_seat().get_pointer())
            if 0 <= x < window.get_width():
                self.go_to_pointer(y)

    def show_row(self, middle=False):
        """The highlight scrolled into sight, or to the MIDDLE of the list."""
        row = self.rows.get_selected_row()
        if self.popover is not None and row:
            place, bar = row.get_allocation(), self.scroll.get_vadjustment()
            if middle:
                before = bar.get_page_size() // place.height // 2  # (entries over it)
                bar.set_value(place.y - before * place.height)
            else:
                bar.clamp_page(place.y, place.y + place.height)
        return False

    def on_placed(self, rows, _):
        """The rows have their places for the first time: the current one goes to the middle of a list that scrolls."""
        rows.disconnect(self.placed)
        GLib.idle_add(self.show_row, True)

    def on_key(self, _, event):
        """Every key but Escape, which is the popover's. GTK's own Page Up and Page Down for a list left the row out of
        sight, and its Tab went on to the button, whose keys then changed the value behind the list."""
        if self.popover is None:
            return True
        self.wheeled = False
        name = (Gdk.keyval_name(event.keyval) or "").replace("KP_", "").replace("Prior", "Page_Up").replace(
            "Next", "Page_Down")
        if name == "Escape":
            return False
        if name in ("Tab", "ISO_Left_Tab"):
            self.close()
            return True
        if event.state & (Gdk.ModifierType.CONTROL_MASK | Gdk.ModifierType.MOD1_MASK | Gdk.ModifierType.SUPER_MASK):
            return True
        row, last = self.rows.get_selected_row(), len(self.get_model()) - 1
        at = row.get_index() if row else 0
        if name in MOVES:
            if MOVES[name] in ("first", "last"):
                at = 0 if MOVES[name] == "first" else last
            else:
                entries, pages = MOVES[name]
                if pages and row:
                    page = self.scroll.get_vadjustment().get_page_size() // row.get_allocated_height()
                    entries = pages * max(1, int(page))
                at = max(0, min(last, at + entries))
            self.typed = ""
            self.go(at)
            return True
        now = time.monotonic()
        if now - self.typed_at > TYPING:
            self.typed = ""
        letter = chr(Gdk.keyval_to_unicode(event.keyval))
        # (a space is a word's when an entry goes on with it: "hdmi 3")
        if name in ("Return", "Enter", "ISO_Enter") or letter == " " and (
                not self.typed or self.find(self.typed + letter, at) is None):
            self.choose(at)
            return True
        if letter.isprintable():
            self.typed, self.typed_at = self.typed + letter, now
            found = self.find(self.typed, at)
            if found is not None:
                self.go(found)
        return True

    def find(self, word, at):
        """The next entry from AT that begins with WORD, else that has a word which does; one letter again and again
        goes from one to the next."""
        word = word.casefold()
        texts = [(entry[0] or "").casefold() for entry in self.get_model()]
        same = len(set(word)) == 1
        for word, first in [(word, at)] * (len(word) > 1) + [(word[0], at + 1)] * same:
            order = [(first + i) % len(texts) for i in range(len(texts))]
            for test in (lambda t: t.startswith(word), lambda t: (" " + word) in t.replace("(", " ")):
                found = next((i for i in order if test(texts[i])), None)
                if found is not None:
                    return found
        return None

    def choose(self, index):
        self.close()
        self.set_active(index)  # ("changed", if it is another)

    def close(self):
        if self.popover is not None:
            self.popover.popdown()

    def closed(self, popover):
        if self.popover is popover:
            self.popover = self.pointer = None
            self.window.disconnect(self.resized)
            self.button.set_active(False)
            self.set_has_tooltip(self.tip)
            GLib.idle_add(lambda: popover.destroy() and False)
