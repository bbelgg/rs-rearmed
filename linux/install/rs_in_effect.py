#!/usr/bin/env python3
"""What an option of the installer's "Settings and switches" that is set to nothing comes to at the next start: the
placeholder of an empty field, and the name in a list's first entry (rs_gui.SettingsPage).

What the game decides is read from its own Rocksmith.ini, the account from what the copy of the game recorded and from
Steam's folder, and the rest is this edition's default. Where a value is known only while the game runs, or not at all,
it is AUTO. Only read here, never written.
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
