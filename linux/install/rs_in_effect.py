#!/usr/bin/env python3
"""What an option of the installer's "Settings and switches" that is set to nothing comes to at the next start: the
placeholder of an empty field, and the name in a list's first entry (rs_gui.SettingsPage).

What the game decides is read from its own Rocksmith.ini, the account from what the copy of the game recorded and from
Steam's folder, and the rest is this edition's default. Where a value is known only while the game runs, or not at all,
it is AUTO. Only read here, never written, but for Learn & Play's resolution, which is its own Rocksmith.ini's.
"""
import os
import re

import rs_install
import rs_lp
import rs_settings

AUTO = "auto"
LATENCY = "4"  # the game's own LatencyBuffer, in a Rocksmith.ini without one or none yet (rsp_config.c)
# This edition's, whatever the game's files say
DEFAULTS = {"RS_AUDIO_CHANNEL_ENTRIES": "10", "RS_NOTE_TIMING": "0", "RS_MODS_BUDGET_MS": "16",
            "RS_AUDIO_INPUT_FILE": "guitar-input.ini"}


def ini_path(home, lp):
    """The Rocksmith.ini the next start reads: the game's own writes, else the one its files came with; None before a
    setup."""
    if lp:
        places = rs_lp.inis(home)
    else:
        places = [os.path.join(home, "game", *d, "Rocksmith.ini") for d in ((), (".rearmed",))]
    return next((p for p in places if os.path.isfile(p)), None)


def ini(home, lp):
    """{(section, key): value} of that file: the first of a key, as the game reads it."""
    found, section, path = {}, "", ini_path(home, lp)
    for line in rs_settings._lines(path) if path else []:
        line = line.strip()
        if line.startswith("["):
            section = line
        elif "=" in line:
            key, _, value = line.partition("=")
            found.setdefault((section, key), value.strip())
    return found


def exclusive(home, lp, value):
    """Whether the game has its sound cards to itself with RS_AUDIO_EXCLUSIVE's VALUE: without one its ini says
    (audio_exclusive.c), and Learn & Play's says so as it comes."""
    if value:
        return value == "1"
    if lp and not ini_path(home, lp):
        return True
    return ini(home, lp).get(("[Audio]", "ExclusiveMode")) == "1"


def latency(home, lp):
    value = ini(home, lp).get(("[Audio]", "LatencyBuffer"), "")
    return value if rs_install.latency_buffer(value) else LATENCY


def frames(home, lp, buffers):
    """RS_AUDIO_FRAMES without a value, with BUFFERS as the latency buffer (rs_install.game_frames)."""
    buffers = rs_install.latency_buffer(buffers) or latency(home, lp)
    return str(min(256, 128 * int(buffers)))


def window_mode(home, lp):
    """0 a window, 1 full screen, 2 Learn & Play's Exclusive Fullscreen; None before a setup."""
    if not ini_path(home, lp):
        return None
    value = ini(home, lp).get(("[Renderer.Win32]" if lp else "[Renderer.MacOS]", "Fullscreen"), "")
    if lp:
        return int(value) if value in ("0", "1", "2") else 1
    return 0 if value == "0" else 1


# The sizes offered, where a screen has room for them: Learn & Play's own list (d3d9_main.c, std_modes), from the least
# size the Mac game takes
SIZES = ((800, 600), (1024, 768), (1152, 864), (1280, 720), (1280, 800), (1280, 1024), (1366, 768), (1440, 900),
         (1600, 900), (1680, 1050), (1920, 1080), (1920, 1200), (2560, 1440))
WIN32 = "[Renderer.Win32]"


def resolution(home):
    """Learn & Play's resolution, as WxH, or "" where it is its default: the screen's in the full screen that always has
    it (Non-Exclusive), or a window of no size of its own."""
    mode, found = window_mode(home, True), ini(home, True)
    size = [found.get((WIN32, k), "0") for k in ("ScreenWidth", "ScreenHeight")]
    size = [int(v) if v.isdigit() else 0 for v in size]
    if mode in (None, 1):
        return ""
    if not all(size):
        return "1280x720" if mode == 2 else ""  # (win-x86/app/lp_screen.c)
    return "%dx%d" % tuple(size)


def set_resolution(home, value):
    """VALUE as Learn & Play's, in its own Rocksmith.ini, as its Visual Settings would leave it. The full screen that
    always has the screen's size becomes the one that has a resolution, and back with none."""
    path, mode = ini_path(home, True), window_mode(home, True)
    if path is None:
        return
    width, height = value.split("x") if value else ("0", "0")
    lines = [("ScreenWidth", width), ("ScreenHeight", height)]
    if mode != 0:
        lines.append(("Fullscreen", "2" if value else "1"))
    own = rs_lp.inis(home)[0]
    for line in lines:
        rs_install.ini_with(path, own, {WIN32: line})
        path = own if os.path.isfile(own) else path


def sizes(screens, full):
    """The resolutions to choose from, [(title, value)], with SCREENS, the screens' sizes. FULL: in full screen."""
    default = "the screen's" if full else "1280x720"
    if full and len(set(screens)) == 1:
        default += ", %dx%d" % screens[0]
    return [("Default (%s)" % default, "")] + [
        ("%dx%d" % s, "%dx%d" % s) for s in SIZES if any(s[0] <= w and s[1] <= h for w, h in screens)]


def drawn(screens, full, scale):
    """What a render scale of SCALE percent makes the game draw, as WxH, or None where the screen isn't known."""
    if not full or len(set(screens)) != 1:
        return None
    return "%dx%d" % tuple(round(n * int(scale) / 100) for n in screens[0])


def _facts(home):
    return rs_install.read_env(os.path.join(home, "game", ".rearmed", "steam.env"), rs_install.STEAM_FACTS)


def _login(steam):
    """The account id and the name of the account Steam last logged in, as the game's Steam layer takes them
    (shim.cpp, load_login_user), or two empty ones."""
    text = "\n".join(rs_settings._lines(os.path.join(steam or "", "config", "loginusers.vdf")))
    users = re.findall(r'"(7656\d{13})"\s*\{([^{}]*)\}', text)
    recent = [u for u in users if re.search(r'"MostRecent"\s+"1"', u[1])] or users
    if not recent:
        return "", ""
    name = re.search(r'"PersonaName"\s+"((?:[^"\\]|\\.)*)"', recent[0][1])
    return recent[0][0], re.sub(r"\\(.)", r"\1", name.group(1)) if name else ""


def text(key, home, lp=False, values=None, steam=None, refresh=None):
    """What the field of KEY comes to while it is empty. VALUES: the page's other options, as they are shown; STEAM:
    Steam's folder; REFRESH: the screen's rate where it is one, a number."""
    values = values or {}
    if key in DEFAULTS:
        return DEFAULTS[key]
    if key == "RS_LATENCY_BUFFER":
        return latency(home, lp)
    if key == "RS_AUDIO_FRAMES":
        return frames(home, lp, values.get("RS_LATENCY_BUFFER"))
    if key in ("RS_AUDIO_INPUT_CHANNEL", "RS_AUDIO_INPUT_GAIN_DB"):
        # (guitar-input.ini may have one for each device; both editions read the Mac game's home's)
        folder = os.path.dirname(home) if lp else home
        name = values.get("RS_AUDIO_INPUT_FILE") or os.path.join(folder, "guitar-input.ini")
        if os.path.isfile(name):
            return os.path.basename(name)
        return "all" if key == "RS_AUDIO_INPUT_CHANNEL" else "0"
    if key == "RS_FPS":
        return str(refresh) if refresh else AUTO
    if key == "RS_STEAM_LANGUAGE":
        return _facts(home).get(key) or AUTO
    if key == "RS_STEAM_ID":
        return _facts(home).get(key) or _login(steam)[0] or AUTO
    if key == "RS_STEAM_PERSONA":
        return _login(steam)[1] or "Player"
    return AUTO


def entry(key, home, lp=False):
    """The name of KEY's first entry where that is the game's own setting, or None where the list's own says it."""
    if key == "RS_FULLSCREEN":
        mode = window_mode(home, lp)
        return None if mode is None else "Default (%s)" % ("window", "full screen", "exclusive full screen")[mode]
    if key == "RS_AUDIO_EXCLUSIVE" and lp:
        return "Default (%s)" % ("on" if exclusive(home, lp, "") else "off")
    return None
