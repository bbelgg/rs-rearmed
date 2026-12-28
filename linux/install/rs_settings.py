#!/usr/bin/env python3
"""The settings and switches of RS Re-ARMed on Linux: what the installer's "Settings and switches" page offers, and
the two files it writes, which every start of the game reads (rs_install.py).

The lists are the Mac installer's (tools/installer/RSReARMedInstaller.swift: builtInMods and optionSpecs), with the
same keys, titles and order, so that a switch means one thing on every system; test_rs_settings.py holds them to
the Swift source. What Linux adds to each option is whether the Linux build has it:

    yes     it works here as on the Mac
    soon    the Linux build does not have it yet: the page shows it, greyed, so that what is still to come is in
            plain sight
    no      it is about something Linux has not got (Metal, Apple's OpenGL, Direct3D): the page leaves it out

The page's layout is Linux's own (LINUX_BRIEF, LINUX_NOT_ADVANCED, LINUX_ORDER): a short line under each option, its
whole words behind an information button, and the switches tried for less delay or a lighter picture in their groups
rather than under Advanced.

The files are the Mac's, line for line: settings.env holds the built-in mods switched off (KEY=0), options.env the
options set to something other than their default (KEY=value). No file is every default. The first line of a key
counts, a toggle is 0 or 1, and the environment wins over both.

Learn & Play's page (LP_OFFERED, below) writes the same two files in its own folder, learn-play/, which its program
reads itself: the same mods, and the options that program reads on Linux.
"""
import collections
import os
import platform
import re
import subprocess

import rs_cards

Mod = collections.namedtuple("Mod", "key title detail")
Option = collections.namedtuple("Option", "key title detail kind group advanced linux")

# The built-in mods a player can switch off, each on unless settings.env says KEY=0.
MODS = (
    Mod("RS_MODS_BYPASS", "Custom songs (CDLC)",
        "Songs without the game's signature load, as with RSBypass. Off: custom songs are not listed."),
    Mod("RS_MODS_FIXES", "Faster loading and other fixes (rs-mac-fixes)",
        "Large song libraries load faster; more keyboard keys, the End key in menus, more open files."),
    Mod("RS_MODS_INTRO", "Skip the intro screens", "The logos and the intro video at start-up."),
    Mod("RS_MODS_AUTOSAVE", "Skip the Auto Save warning", "The notice after choosing a profile."),
    Mod("RS_MODS_OVERLAY", "Menu additions",
        "DIRECT CONNECT for audio interfaces, ENUMERATE in place of SHOP, EXIT GAME in place of UPLAY."),
    Mod("RS_MODS_MULTIPLAYER", "Two players on any input",
        "Off: Player 2 needs a Real Tone cable, as in the original game."),
    Mod("RS_MODS_GUITARCADE_SKIP", "Skip Tuner in the Guitarcade",
        "Off: a Guitarcade game's tuner can't be skipped, as in the original game."),
    Mod("RS_MODS_MENU_RETRY", "Menus that don't stay white while loading",
        "Off: a menu can stay on the white loading screen for good, as in the original game."),
    Mod("RS_MODS_ARRANGEMENTS", "Songs with more than five arrangements in Learn a Song",
        "Off: the page crashes on such a song, as in the original game."),
    Mod("RS_MODS_SOUND_LOCK", "No crash as a menu opens or closes",
        "Off: the game can crash there now and then, as in the original game."),
    Mod("RS_MODS_TONE_BANKS", "No empty main menu after Multiplayer",
        "Off: the menu can wait for a guitar tone's sounds for good, as in the original game."),
    Mod("RS_MODS_LONG_PLAY", "No crash in a very long sitting",
        "Off: the original game's crash after some 110 songs or 35 sign-ins of a second player."),
    Mod("RS_MODS_FRAME_RATE", "Calibration and the tuner the same at any frame rate",
        "Off: they count in frames, as in the original game, which goes wrong above 60 Hz."),
    Mod("RS_REARMED", "RS Re-ARMed branding",
        "Off: the game's own title as the logo and app name, in the Dock, the menu, the window title and the launcher's icon. "),
)


# An option's kind: ("toggle", on by default), ("choice", ((title, value), ...)) with "" the default, ("outputs",)
# for the sound cards' outputs this computer has (alsa_outputs), ("cards",) for its graphics cards (rs_cards.py), or
# ("text", check, hint) where check(value) says
# whether a value is one the game takes and empty is the default.
def toggle(default_on):
    return ("toggle", default_on)


def choice(*pairs):
    return ("choice", pairs)


def text(check, hint):
    return ("text", check, hint)


def outputs():
    return ("outputs",)


def graphics_cards():
    return ("cards",)


def sizes():
    return ("sizes",)


def int_range(lo, hi):
    return lambda s: bool(re.fullmatch(r"[0-9]+", s)) and lo <= int(s) <= hi


def signed_range(lo, hi):
    return lambda s: bool(re.fullmatch(r"-?[0-9]+", s)) and lo <= int(s) <= hi


def num_range(lo, hi):
    def check(s):
        try:
            return bool(re.fullmatch(r"-?[0-9]+(\.[0-9]+)?", s)) and lo <= float(s) <= hi
        except ValueError:
            return False
    return check


def full_match(pattern):
    return lambda s: re.fullmatch(pattern, s) is not None


AUDIO, PICTURE, SONGS, STARTUP = "Audio and guitar input", "Picture", "Songs and Steam account", "Startup and logging"
MULTIPLAYER = "Multiplayer"

# In the Mac installer's order (its optionSpecs), every one of them: the Mac launcher takes them all from the file,
# and a file brought over from a Mac keeps its lines.
OPTIONS = (
    Option("RS_AUDIO_FRAMES", "Output device buffer",
           "Frames per callback, at least 32; 0 leaves the device's. Default 256, or a smaller sound engine "
           "block's number.",
           text(int_range(0, 8192), "256"), AUDIO, False, "yes"),
    Option("RS_LATENCY_BUFFER", "Latency buffer",
           "The game's output buffer in steps of 256 frames, 1-16. Empty: the game's saved choice.",
           text(int_range(1, 16), "1-16"), AUDIO, False, "yes"),
    Option("RS_AUDIO_RT", "Real-time audio thread", "The audio thread runs in the device's workgroup. Off: as the original.",
           toggle(True), AUDIO, True, "yes"),
    Option("RS_AUDIO_INPUT_TRIM", "Drop stale guitar input",
           "Up to 8 ms of old input never reaches the speakers. Off: as the original.", toggle(True), AUDIO, True, "yes"),
    Option("RS_WWISE_BLOCK", "Sound engine block (trial)",
           "Frames of sound the game's sound engine makes at a time. Smaller: less guitar delay, with Lower guitar "
           "latency on. Output device buffer follows it if left empty. 32 may drop out.",
           choice(("256, as the original", ""), ("128", "128"), ("64", "64"), ("32", "32")), AUDIO, False, "yes"),
    Option("RS_AUDIO_INPUT_LEAN", "Lower guitar latency",
           "No spare buffer of guitar input: 2.7 ms less delay, if the interface keeps up. Off: one spare.", toggle(False),
           AUDIO, False, "yes"),
    Option("RS_AUDIO_ONE_CALLBACK", "Render sound when it is needed (trial)",
           "Each block of sound is made when the output asks for it, with the latest guitar input. Automatic: on with a "
           "smaller sound engine block. Off if the guitar ticks or drops out.",
           choice(("Automatic", ""), ("On", "1"), ("Off", "0")), AUDIO, False, "yes"),
    Option("RS_AUDIO_GUITAR_START", "Guitar delay: start on a whole block (trial)",
           "2 ms less delay, and it sounds the same. Off: the game's own start, in the middle of one of the sound "
           "engine's blocks.", toggle(False), AUDIO, False, "yes"),
    Option("RS_AUDIO_GUITAR_LIMITERS", "Guitar delay: limiters without look-ahead (trial)",
           "2 ms less delay. A hard pick stroke can start a little louder. Off: the game's own.", toggle(False), AUDIO,
           False, "yes"),
    Option("RS_AUDIO_GUITAR_GATE", "Guitar delay: a quicker noise gate (trial)",
           "A note after a silence is heard about 2 ms sooner. A short click could come through. Off: the game's own.",
           toggle(False), AUDIO, False, "yes"),
    Option("RS_AUDIO_LAST_LIMITER", "Guitar delay: last limiter without look-ahead (trial)",
           "1 ms less delay, for the song's sound too. Its loudest moments can sound a little different. Off: the "
           "game's own.", toggle(False), AUDIO, False, "yes"),
    Option("RS_AUDIO_INPUT", "Guitar input fixes", "The channel, gain and list below. Off: the game's input as it is.",
           toggle(True), AUDIO, True, "yes"),
    Option("RS_AUDIO_INPUT_CHANNEL", "Input channel", "From 1, for every device. Empty: every channel is listed.",
           text(int_range(1, 256), "1-256"), AUDIO, False, "yes"),
    Option("RS_AUDIO_INPUT_GAIN_DB", "Input gain", "Fixed gain in dB, -24 to 36. Empty: none.",
           text(num_range(-24, 36), "dB"), AUDIO, False, "yes"),
    Option("RS_AUDIO_INPUT_FILE", "Guitar input file",
           "Another per-device Channel and GainDb file. Empty: guitar-input.ini.", text(None, "path"), AUDIO, True, "yes"),
    Option("RS_AUDIO_INPUT_LEVEL", "Calibration boost",
           "Calibration can boost a quiet interface by up to 24 dB. Off: the level stays the device's own volume.",
           toggle(True), AUDIO, True, "yes"),
    Option("RS_AUDIO_CHANNEL_ENTRIES", "Input list length",
           "How many inputs are listed; 0: one entry per device. Default 10.", text(int_range(0, 256), "10"), AUDIO, True,
           "yes"),
    Option("RS_AUDIO_SET_RATE", "Set devices to 48 kHz", "Off: devices keep their sample rate.", toggle(True), AUDIO, True,
           "no"),
    Option("RS_AUDIO_RS_NAMES", "Rocksmith device names", "Only the cable is called Rocksmith. Off: CoreAudio's names.",
           toggle(True), AUDIO, True, "no"),
    Option("RS_AUDIO_STABLE_UIDS", "Stable device identities",
           "An interface isn't lost when another device fails to open. Off: as the original.", toggle(True), AUDIO, True,
           "yes"),
    Option("RS_AUDIO_INPUTS_FIRST", "Inputs listed first",
           "An unreadable output-only device can't end the device scan. Off: as the original.", toggle(True), AUDIO, True,
           "no"),
    Option("RS_FPS", "Frame rate", "Frames per second; a fixed rate turns vsync off. Empty: follows the display.",
           text(int_range(1, 1000), "60"), PICTURE, False, "yes"),
    Option("RS_WINDOW_ANY_SHAPE", "Window takes any shape", "Off: 16:9 with bars, as on Windows.", toggle(True), PICTURE,
           False, "yes"),
    Option("RS_GL_MTENGINE", "Multithreaded GL engine", "OpenGL only, off by default. On: Apple's multithreaded engine.",
           toggle(False), PICTURE, True, "yes"),
    Option("RS_METAL_RETINA", "Full Retina resolution",
           "Renders every pixel, about 4x the GPU work. Off: scaled up with MetalFX.", toggle(False), PICTURE, False, "yes"),
    Option("RS_METAL_SCALE", "Render scale",
           "Below 100%: less GPU work for a softer picture, menus and text too. Above: more pixels for a cleaner "
           "picture and more GPU work, scaled down with Full Retina or on a non-Retina screen.",
           choice(("Default (100%)", ""), ("200%", "200"), ("150%", "150"), ("90%", "90"), ("75%", "75"), ("50%", "50")),
           PICTURE, True, "yes"),
    Option("RS_METAL_UPSCALE", "MetalFX upscaling",
           "Off: a softer picture on a Retina screen for clearly less GPU work (a plain bilinear scale).", toggle(True),
           PICTURE, False, "yes"),
    Option("RS_METAL_COLORS", "Colour", "Vivid leaves the picture untagged: more saturated on wide-colour screens.",
           choice(("Default (sRGB)", ""), ("Vivid", "vivid")), PICTURE, True, "no"),
    Option("RS_METAL_ANISO", "Texture filtering", "Least anisotropic filtering, 1-16; 1 keeps the game's.",
           choice(("Default (16x)", ""), ("1x (the game's)", "1"), ("2x", "2"), ("4x", "4"), ("8x", "8"), ("16x", "16")),
           PICTURE, True, "yes"),
    Option("RS_METAL_MSAA", "Anti-aliasing", "MSAA on the game's 3D picture.",
           choice(("Default (4x)", ""), ("Off", "1"), ("2x", "2"), ("4x", "4"), ("8x", "8")), PICTURE, False, "yes"),
    Option("RS_METAL_SHARPEN", "Sharpening", "Sharpens the picture on the screen, after any upscaling: 0-100%.",
           choice(("Off", ""), ("Low (30%)", "30"), ("Medium (60%)", "60"), ("High (100%)", "100")), PICTURE, False, "yes"),
    Option("RS_METAL_DRAWABLES", "Low-latency presentation",
           "2 frames queued instead of 3: each one shows a refresh sooner, a late one as a repeat.",
           choice(("Default (3 with vsync)", ""), ("On (2)", "2")), PICTURE, True, "yes"),
    Option("RS_METAL_HUD", "Performance overlay",
           "Apple's Metal HUD over the game (macOS 13 and later): frame rate, frame times, GPU memory.", toggle(False),
           PICTURE, False, "yes"),
    Option("RS_FULLSCREEN", "Window mode", "Whatever the game's setting, or forced.",
           choice(("Default (the game's setting)", ""), ("Window", "0"), ("Full screen", "1")), PICTURE, False, "yes"),
    Option("RS_D3D9_DISPLAY", "Desktop size", "As in 1920x1080. Empty: the screen's.",
           text(full_match(r"[0-9]+x[0-9]+"), "1920x1080"), PICTURE, True, "no"),
    Option("RS_STEAM_DLC", "The game's DLC list (for tests)",
           "AppIDs like 248750,258341 that count as the game's DLC, in place of the copy's list. Leave empty: the copy's "
           "list has your DLC and every song in the copy.", text(None, "AppIDs"), SONGS, True, "yes"),
    Option("RS_STEAM_OWNED", "First Rocksmith DLC list (for tests)",
           "AppIDs of first Rocksmith DLC that count as owned, added to the ones a copy or refresh found. Leave empty: "
           "the copy finds the DLC you own.", text(None, "AppIDs"), SONGS, True, "yes"),
    Option("RS_STEAM_LANGUAGE", "Language", "As in german. Empty: the copy's.", text(None, "english"), SONGS, True, "yes"),
    Option("RS_STEAM_ID", "Steam account", "The account whose saves and profiles play. Empty: the copy's.",
           text(full_match(r"[0-9]+"), "Folder number or SteamID64"), SONGS, True, "yes"),
    Option("RS_STEAM_PERSONA", "Player name", "Empty: the name of the account Steam last logged in, else Player.",
           text(None, "Player"), SONGS, True, "yes"),
    Option("RS_MODS_PLAYERS", "Players",
           "Beta: up to four players on one screen, each with an input and a saved profile of their own. Choose 2 to turn "
           "it off, for the game's own two-player menus. Needs Menu additions and Two players on any input. The first "
           "start after a change takes some seconds longer.",
           choice(("Up to 4 (default, beta)", ""), ("Up to 3 (beta)", "3"), ("2 (off)", "2")), MULTIPLAYER, False, "yes"),
    Option("RS_MODS_PLAYERS_VIEW", "Highways side by side",
           "With three or four players. Optimized shows the frets being played closer, fills each player's part of the "
           "screen and moves as little as it can. Normal is the game's own view, whole and smaller.",
           choice(("Optimized (default)", ""), ("Normal", "normal")), MULTIPLAYER, False, "yes"),
    Option("RS_MODS_BUDGET_MS", "DLC mounting budget",
           "Ms per frame for mounting archives; 0 mounts one a frame. Default 16.", text(int_range(0, 1000), "16"),
           STARTUP, False, "yes"),
    Option("RS_MODS_LOG", "Log the built-in fixes", "To last-run.log.", toggle(False), STARTUP, True, "yes"),
    Option("RS_LOAD_MODS", "Load mods at startup", "Off: starts without the mods in mods/.", toggle(True), STARTUP, False,
           "yes"),
    Option("RS_MODS_OFF", "Mods turned off", "Mods not to load: their file names, with commas between.", text(None, "name.so"),
           STARTUP, False, "yes"),
    Option("RS_FEED", "Companion feed", "Lets stream overlays and other programs on this computer follow your song and notes.",
           toggle(False), STARTUP, False, "yes"),
    Option("RS_AUDIO_LOG", "Log the audio setup", "To last-run.log.", toggle(False), STARTUP, True, "yes"),
    Option("RS_STEAM_LOG", "Log the Steam layer", "To last-run.log.", toggle(False), STARTUP, True, "yes"),
    Option("RS_FILE_LOG", "Log files mods serve", "To last-run.log.", toggle(False), STARTUP, True, "yes"),
    Option("RS_MODS_TIME", "Log mod speed", "How long each mod takes in a frame, to last-run.log.", toggle(False), STARTUP, True, "yes"),
)

# The Metal renderer's switches Linux has too, with the same meaning: done by the shell and libRSSystemGL on OpenGL
# (linux/src/upscale.c, linux/gl/picture_gl.c, install/rs_install.py's start).
LINUX_PICTURE = ("RS_METAL_RETINA", "RS_METAL_SCALE", "RS_METAL_UPSCALE", "RS_METAL_ANISO", "RS_METAL_MSAA",
                 "RS_METAL_SHARPEN", "RS_METAL_DRAWABLES", "RS_METAL_HUD")
# Where Linux's default is another than the Mac's: the choices as this page offers them (the values are the Mac's).
LINUX_CHOICES = {
    "RS_METAL_MSAA": (("Default (off)", ""), ("2x", "2"), ("4x", "4"), ("8x", "8")),
}
# On a Raspberry Pi's graphics the texture filtering's default is the game's own (linux/gl/picture_gl.c, aniso_default).
PI_CHOICES = {
    "RS_METAL_ANISO": (("Default (the game's)", ""), ("1x (the game's)", "1"), ("2x", "2"), ("4x", "4"), ("8x", "8"),
                       ("16x", "16")),
}
# Linux's own options, which the Mac has not got, shown with the Mac's in their groups (after them).
LINUX_ONLY = (
    Option("RS_AUDIO_BACKEND", "Sound system",
           "The sound system the game plays through. Automatic picks the first one running: PipeWire, then JACK, "
           "then PulseAudio, otherwise the sound cards directly (ALSA). PipeWire has the least delay and is "
           "recommended; PulseAudio adds delay. With ALSA, other programs can't play on the game's sound "
           "cards while it runs.",
           choice(("Automatic", ""), ("PipeWire", "pipewire"), ("JACK", "jack"), ("PulseAudio", "pulse"),
                  ("ALSA", "alsa")), AUDIO, False, "yes"),
    Option("RS_AUDIO_EXCLUSIVE", "Exclusive mode",
           "The game opens its sound cards directly through ALSA, bypassing the sound system, like the Windows "
           "game's exclusive mode. This can lower the delay. Other programs can't play on those cards while the game "
           "runs. Off: through the sound system.", toggle(False), AUDIO, False, "yes"),
    Option("RS_AUDIO_EXCLUSIVE_OUTPUT", "ALSA output",
           "Where the game's sound plays in exclusive mode or with ALSA, a monitor's HDMI or DisplayPort output "
           "included. Automatic: the guitar's audio interface, or the built-in sound card.",
           outputs(), AUDIO, True, "yes"),
    Option("RS_AUDIO_USB_STEADY", "Steady latency for USB audio",
           "Recommended with an audio interface or the Real Tone Cable. PipeWire drives USB audio devices from its "
           "own timer, without the headroom it otherwise keeps for USB, so the delay from guitar to sound is lower, "
           "often by several milliseconds, and the same at every start. This WirePlumber setting applies to every "
           "program using those devices; saving restarts WirePlumber, which briefly interrupts other sound. Needs "
           "WirePlumber 0.5 or later. Also turns on Render sound when it is needed, unless that is set to Off. If "
           "the sound crackles or drops out, switch it off. Off: PipeWire's own settings.",
           toggle(False), AUDIO, False, "yes"),
    Option("RS_AUDIO_MIN_QUANTUM", "Lower PipeWire's minimum buffer while playing",
           "Some systems keep PipeWire's buffers larger than the game's (Output device buffer), which adds delay. "
           "With this on, PipeWire's minimum buffer is lowered to the game's while it runs, and restored when it "
           "ends. Other programs playing at the same time may use the smaller buffers too, for a little more "
           "processor time. If the minimum is already no larger than the game's buffer, nothing changes. If the "
           "sound crackles or drops out, switch it off. On by default on a Steam Deck. Off: PipeWire's own minimum.",
           toggle(False), AUDIO, False, "yes"),
    Option("RS_WIFI_POWER_SAVE_OFF", "Wi-Fi power saving off while playing",
           "With power saving on, some Wi-Fi drivers hold a processor for milliseconds at a time while sending, and "
           "the game's sound drops out, more so while other programs use the network. With this on, Wi-Fi power "
           "saving is off while the game runs and back on when it ends; if a run ends without that (power lost, "
           "session killed), the next start turns it back on. Needs steamos-manager, as on SteamOS (Steam's "
           "developer setting Enable Wi-Fi Power Management). Without it, or with power saving already off, nothing "
           "changes. On by default on a Steam Deck. Off: as the system has it.",
           toggle(False), AUDIO, False, "yes"),
    Option("RS_NOTE_TIMING", "Note timing",
           "Moves the notes and the lyrics against the music, in milliseconds, from -300 to 300. Above 0 they come "
           "sooner: for a screen that shows the picture late, such as a TV without its game mode. Below 0 they come "
           "later: for speakers that play the sound a few milliseconds late. It adds to the game's own Display Lag "
           "Correction (Options, Visual Settings), which can only bring them sooner. When a note counts as hit "
           "doesn't move, so it can't make up for speakers that are far later, such as Bluetooth ones. Empty: 0.",
           text(signed_range(-300, 300), "ms"), PICTURE, False, "yes"),
    Option("RS_HDR", "HDR",
           "For an HDR screen or projector, with HDR turned on in the desktop's display settings. Vivid colours: the "
           "picture in the screen's own colours, more saturated and no brighter. Auto HDR: stage lamps and other lights "
           "are shown brighter than white, while text and menus keep their ordinary white. Real glow: as Auto HDR, and "
           "lights that shine over each other go on getting brighter where the original game cuts them off at white, "
           "for more graphics work. Needs a desktop on Wayland with colour management, such as KDE Plasma, GNOME, "
           "Hyprland or sway. Anywhere else the picture is the ordinary one, and the game's log says why.",
           choice(("Off", ""), ("Vivid colours", "vivid"), ("Auto HDR", "auto"), ("Real glow", "glow")), PICTURE, False,
           "yes"),
    Option("RS_HDR_WHITE", "HDR white brightness",
           "How bright white text and menus are with Auto HDR and Real glow, in nits, from 50 to 1000. Empty: as bright "
           "as the desktop shows white, usually about 200. For a projector in a dark room, try 120. If the desktop's white "
           "is as bright as the screen gets, HDR only shows with a lower one. To set it by eye, start RS Re-ARMed from a "
           "terminal with hdr-test after its name: a test picture, with this and the peak brightness on the arrow keys.",
           text(int_range(50, 1000), "nits"), PICTURE, False, "yes"),
    Option("RS_HDR_PEAK", "HDR peak brightness",
           "The most light any part of the picture gets with Auto HDR and Real glow, in nits, from 100 to 10000. Most "
           "stage lamps stay below it. Empty: as bright as the desktop says the screen can be, or 1000 where it doesn't "
           "say. If bright lights lose their colour or look flat, lower it. hdr-test (see HDR white brightness) sets it by "
           "eye.",
           text(int_range(100, 10000), "nits"), PICTURE, False, "yes"),
    Option("RS_GRAPHICS_CARD", "Graphics card",
           "For a PC with more than one graphics card: the one the game draws on, with OpenGL and with Vulkan. The "
           "window can be on any screen. Where the screen is connected to another card, each picture is handed over to that "
           "one, which can cost some speed, so the card your screen is connected to is usually the best choice. If the "
           "chosen card is taken out, the game takes one by itself until it is back. Automatic: with OpenGL the card "
           "the desktop draws with, with Vulkan the first one the system lists. The game's log names the card in use.",
           graphics_cards(), PICTURE, False, "yes"),
    Option("RS_BUILD_ONLINE", "Build the old online code too",
           "For developers. The game's program is built on this PC, without the code of its old online services: "
           "nothing in the game reaches it any more. With this on, that code is built in all the same. The game stays "
           "offline and plays no differently, and the build takes longer. Takes effect at the next Install Again, "
           "which then builds the game again.",
           toggle(False), STARTUP, True, "yes"),
)
# The renderer (being built, not released): the one choice with a file of its own, <home>/renderer, as on the Mac. Both programs
# read it there (linux/src/renderer.c), Learn & Play's in learn-play/, and set it back to OpenGL when two games in a row drawn
# with Vulkan ended in a crash. In the installer's window (MAIN_WINDOW), where this build has the renderer (has_vulkan).
RENDERER = Option(
    "renderer", "Renderer",
    "What the game draws with. Vulkan is new, and is meant to look the same as OpenGL. It needs a graphics driver with "
    "Vulkan: where it can't run, the game draws with OpenGL, and its log says why. The first start with it takes a few "
    "seconds longer, as it takes the shaders out of the game's files. HDR works with both. After two crashes in a row the "
    "game goes back to OpenGL by itself.",
    choice(("OpenGL (default)", ""), ("Vulkan", "vulkan")), PICTURE, False, "yes")
# The resolution. The Mac game has no such setting in its menus: its own is a line of options.env, which its shell reads
# (linux/src/shell.c). Learn & Play has it in its Visual Settings, in its Rocksmith.ini, and its page reads and writes it
# there (rs_in_effect.resolution, set_resolution): one setting, wherever it is changed.
RESOLUTION = Option(
    "RS_RESOLUTION", "Resolution",
    "How many pixels the game draws. In full screen the picture is scaled up to the screen, so a lower resolution is "
    "less graphics work and a softer picture. In a window it is the size the window starts with, and dragging its edges "
    "still changes it. A render scale other than 100% decides it instead. Default: the screen's own in full screen, "
    "1280x720 in a window.",
    sizes(), PICTURE, False, "yes")
ALL_OPTIONS = OPTIONS + LINUX_ONLY + (RENDERER, RESOLUTION)
# What the setup reads, not the game: a build made on this PC, Learn & Play's and on arm64 the Mac game's. The Mac game's
# page on x86-64 leaves them out, as nothing is built there (BUILDS_MAC_GAME).
BUILD_OPTIONS = ("RS_BUILD_ONLINE",)
BUILDS_MAC_GAME = platform.machine() not in ("x86_64", "AMD64")

# Where a title names a Mac thing: Linux's for the same switch.
LINUX_TITLE = {
    "RS_METAL_RETINA": "Full resolution",
    "RS_METAL_UPSCALE": "Sharper upscaling",
}
# Where a detail's words are the Mac's: the same switch in Linux's.
LINUX_DETAIL = {
    "RS_METAL_RETINA": "On a desktop scaled above 100% (for example a high-resolution screen at 150% or 200%), the "
                       "game draws every pixel of the screen, which can take up to four times the graphics work. Off: "
                       "the desktop enlarges the picture. At 100% this makes no difference.",
    "RS_METAL_SCALE": "Below 100%, the game draws fewer pixels and scales the picture up to the window: less graphics "
                      "work, and a softer picture, menus and text included. Above 100%, it draws more pixels and "
                      "scales them down: a cleaner picture for much more graphics work, about twice as much at 150% "
                      "and four times as much at 200%.",
    "RS_METAL_UPSCALE": "Used when the render scale is below 100%. On: a sharper (bicubic) scale. Off: a plain "
                        "bilinear scale, which is softer.",
    "RS_METAL_DRAWABLES": "On: each frame is finished before the next one starts, and none waits for the screen, so the "
                          "picture is up to one refresh newer (16 ms at 60 Hz). There is less room for a slow frame: "
                          "where frames come late, one waits again for a while. Works with vertical sync.",
    "RS_METAL_MSAA": "Smooths the edges of the game's 3D scene. Higher settings take more graphics work, which "
                     "matters most with graphics built into the processor: lower it if the frame rate drops.",
    "RS_METAL_ANISO": "The least anisotropic filtering of textures, from 1x to 16x. Higher keeps them sharp when seen "
                      "at an angle, as on the note highway; 1x keeps the game's own. The default is 16x, except on a "
                      "Raspberry Pi, where 16x lowers the frame rate: there it is the game's own.",
    "RS_METAL_HUD": "Shows MangoHud over the game, if it is installed: frame rate, frame times, and processor and "
                    "graphics load. With NVIDIA's driver the graphics load is left out, as reading it makes the "
                    "picture hitch once a second.",
    "RS_REARMED": "Off: the game's original title logo.",
    "RS_AUDIO_FRAMES": "The size of each block of sound the game sends to the sound system, in frames (48,000 per "
                       "second), from 32 to 4096. Smaller means less delay, with more risk of crackles. Default: 256, "
                       "or 128 when the game's LatencyBuffer is 1, its usual setting, and never more than the sound "
                       "engine block when that is a smaller one. The sound system may use larger "
                       "blocks than asked for.",
    "RS_FPS": "Empty: follows the display. A fixed rate turns vsync off.",
    "RS_WINDOW_ANY_SHAPE": "Off: the window keeps the original game's 16:9 shape.",
    "RS_AUDIO_RT": "The game's audio thread runs with real-time priority, as the sound system's own threads do, so "
                   "other programs are less likely to interrupt it. Off: normal priority, as in the original game.",
    "RS_AUDIO_INPUT_LEAN": "Keeps no spare buffer of guitar input, for less delay: one buffer, 2.7 ms at 128 frames. "
                           "For PipeWire and JACK. Works best when the guitar input and the sound output share a "
                           "clock, as with an audio interface on PipeWire's Pro Audio profile. With PulseAudio, "
                           "exclusive mode and ALSA the guitar input keeps no spare buffer anyway. Off: one spare "
                           "buffer. Turning it on also turns on the options under its arrow, which shorten the delay "
                           "together with it. Each of them can be switched off again.",
    "RS_WWISE_BLOCK": "How many frames of sound the game's sound engine makes at a time. The original game makes 256, "
                      "whatever the output device buffer is. With a smaller one the guitar comes out sooner: with an "
                      "audio interface at 64 frames, about 5 ms sooner with 64. Leave the output device buffer "
                      "empty, and it follows this number, and turn on Lower guitar latency. Render sound when it is "
                      "needed goes on with it, unless that is off. 32 is for an interface that runs at 32 frames, and may drop out.",
    "RS_AUDIO_ONE_CALLBACK": "The sound engine renders each block of sound when the sound system asks for it, with "
                             "the latest guitar input, instead of one block ahead on its own thread: 2.7 ms less "
                             "delay at 128 frames. Automatic: on with a sound engine block smaller than 256, with "
                             "PulseAudio, which can ask for several blocks at once, and with Steady latency for USB "
                             "audio; otherwise off, as the original game. With an audio interface on PipeWire's Pro "
                             "Audio profile it also needs Steady latency for USB audio. A trial: if the guitar ticks "
                             "or drops out, choose Off.",
    "RS_AUDIO_GUITAR_START": "The game starts the guitar's sound 480 samples after it asks for it, in the middle of "
                             "one of the sound engine's blocks, and the guitar then runs 2 ms behind for as long as "
                             "it plays. On: it starts after 512, at the beginning of a block. Nothing else about the "
                             "sound changes. Off: the game's own number.",
    "RS_AUDIO_GUITAR_LIMITERS": "Two limiters keep the guitar from getting too loud, one before its tone and one "
                                "after it. Each holds the guitar back by 1 ms, to see a peak before it comes. On: "
                                "they work without that, for 2 ms less delay. The very first moment of a hard pick "
                                "stroke can come through a little louder. Off: the game's own.",
    "RS_AUDIO_GUITAR_GATE": "The noise gate, which keeps the guitar silent between notes, takes 1 ms to open. On: 0.1 "
                            "ms, so that a note after a silence is heard about 2 ms sooner. It could let a short "
                            "click through that the slower gate swallows. Off: the game's own.",
    "RS_AUDIO_LAST_LIMITER": "The last limiter is for the whole sound, the song too, and holds all of it back by 1 "
                             "ms, to see a peak before it comes. On: it works without that, for 1 ms less delay. The "
                             "loudest moments of a song can sound a little different. Off: the game's own.",
    "RS_AUDIO_INPUT_FILE": "A different file of per-device Channel and GainDb settings. Empty: guitar-input.ini in "
                           "RS Re-ARMed's folder.",
    "RS_GL_MTENGINE": "On: Mesa's multithreaded OpenGL, which runs the game's drawing calls on a separate driver "
                      "thread. Off by default. No effect with NVIDIA's own driver, which isn't Mesa.",
    "RS_FULLSCREEN": "Follows the game's Windowed Mode setting, or forces a window or full screen at every start. "
                     "F11 or Alt+Enter switches while the game runs.",
}
# The page's own layout, which the Mac's lists leave as they are. Each option's line under it is a few words: whether to
# use it, or what its values are. All the rest is behind the row's information button. No line over BRIEF_MAX.
BRIEF_MAX = 60
LINUX_BRIEF = {
    "RS_AUDIO_BACKEND": "Automatic suits most systems.",
    "RS_AUDIO_EXCLUSIVE": "Less delay. Other programs can't use the game's sound cards.",
    "RS_AUDIO_EXCLUSIVE_OUTPUT": "For exclusive mode and ALSA.",
    "RS_AUDIO_FRAMES": "32 to 4096. Smaller: less delay. Larger: fewer crackles.",
    "RS_LATENCY_BUFFER": "1 to 16. Smaller: less delay. Empty: the game's setting.",
    "RS_AUDIO_INPUT": "Off: the channel and gain settings do nothing.",
    "RS_AUDIO_INPUT_CHANNEL": "Empty: every channel is listed.",
    "RS_AUDIO_INPUT_LEVEL": "Calibration can raise a quiet guitar. Leave it on.",
    "RS_AUDIO_INPUT_LEAN": "Turns on those under it too. Off if the guitar crackles.",
    "RS_AUDIO_INPUT_TRIM": "Keeps the guitar's delay from growing. Leave it on.",
    "RS_AUDIO_INPUT_FILE": "Empty: guitar-input.ini.",
    "RS_AUDIO_CHANNEL_ENTRIES": "0: one entry per device.",
    "RS_AUDIO_STABLE_UIDS": "Keeps an interface when another device fails to open.",
    "RS_WWISE_BLOCK": "Less delay with 64. Leave Output device buffer empty.",
    "RS_AUDIO_ONE_CALLBACK": "Less delay. Off if the guitar ticks or drops out.",
    "RS_AUDIO_GUITAR_START": "2 ms less delay. Sounds the same.",
    "RS_AUDIO_GUITAR_LIMITERS": "2 ms less delay. Hard picking can start a little louder.",
    "RS_AUDIO_GUITAR_GATE": "Notes after a silence are heard 2 ms sooner.",
    "RS_AUDIO_LAST_LIMITER": "1 ms less delay. Loud moments can sound different.",
    "RS_AUDIO_RT": "Fewer dropouts. Leave it on.",
    "RS_AUDIO_USB_STEADY": "Recommended for an audio interface or Real Tone Cable.",
    "RS_AUDIO_MIN_QUANTUM": "For the Steam Deck, or if the delay is high.",
    "RS_WIFI_POWER_SAVE_OFF": "For the Steam Deck in Game Mode, or dropouts on Wi-Fi.",
    "RS_FULLSCREEN": "F11 switches while the game runs.",
    "RS_RESOLUTION": "Lower: less graphics work, a softer picture.",
    "RS_NOTE_TIMING": "Above 0: the notes come sooner. Below 0: later.",
    "RS_METAL_RETINA": "For a scaled desktop: sharper, for up to 4x the work.",
    "RS_METAL_SCALE": "Lower for speed, higher for a cleaner picture.",
    "RS_METAL_UPSCALE": "Sharper with a render scale below 100%.",
    "RS_METAL_MSAA": "Smoother edges. Lower it if the frame rate drops.",
    "RS_METAL_ANISO": "Sharper textures at an angle. Lower it on slow graphics.",
    "RS_METAL_SHARPEN": "Sharpens the finished picture.",
    "RS_METAL_DRAWABLES": "A little less picture delay. Off if the picture stutters.",
    "RS_GL_MTENGINE": "Runs Mesa's OpenGL on its own thread. Not for NVIDIA.",
    "RS_METAL_HUD": "Frame rate and frame times, with MangoHud installed.",
    "RS_HDR": "For an HDR screen, with HDR on in a Wayland desktop.",
    "RS_HDR_WHITE": "Text and menus: 50 to 1000 nits. Empty: the desktop's.",
    "RS_HDR_PEAK": "Brightest lights: 100 to 10000 nits. Empty: the screen's.",
    "RS_GRAPHICS_CARD": "The card the game draws on, whichever screen it is on.",
    "renderer": "Where Vulkan can't run, the game uses OpenGL.",
    "RS_MODS_PLAYERS": "Up to four players on one screen. 2 turns it off.",
    "RS_MODS_PLAYERS_VIEW": "With three or four players. Normal: the game's own view.",
    "RS_MODS_BUDGET_MS": "Milliseconds a frame. 0: one archive a frame.",
    "RS_STEAM_DLC": "For tests only. Leave it empty.",
    "RS_STEAM_OWNED": "For tests only. Leave it empty.",
    "RS_STEAM_ID": "Whose saves and profiles play. Empty: the copy's.",
    "RS_STEAM_PERSONA": "Empty: the Steam account's name.",
    "RS_BUILD_ONLINE": "For developers. Takes effect at the next Install Again.",
    "RS_FEED": "Song and notes for stream overlays on this computer.",
}
# The built-in mods' lines, the same way
MOD_BRIEF = {
    "RS_MODS_BYPASS": "Off: custom songs are not listed.",
    "RS_MODS_FIXES": "Large song libraries load faster.",
    "RS_MODS_OVERLAY": "DIRECT CONNECT, ENUMERATE and EXIT GAME in the menus.",
    "RS_MODS_MULTIPLAYER": "Off: Player 2 needs a Real Tone cable.",
    "RS_MODS_GUITARCADE_SKIP": "Off: a Guitarcade game's tuner can't be skipped.",
    "RS_MODS_MENU_RETRY": "Off: a menu can stay white for good.",
    "RS_MODS_ARRANGEMENTS": "Off: the page crashes on such a song.",
    "RS_MODS_SOUND_LOCK": "Off: the game can crash there now and then.",
    "RS_MODS_TONE_BANKS": "Off: the main menu can stay an empty room.",
    "RS_MODS_LONG_PLAY": "Off: the game crashes after about 110 songs.",
    "RS_MODS_FRAME_RATE": "Off: they go wrong above 60 Hz.",
}
# What the Mac keeps under Advanced and this page shows in its group: the switches tried for less delay, steadier
# sound or a lighter picture, which with Linux's many sound systems and graphics drivers are more than a diagnosis's,
# and the logs, which are looked for under Startup and logging.
LINUX_NOT_ADVANCED = ("RS_AUDIO_RT", "RS_AUDIO_INPUT_TRIM", "RS_AUDIO_INPUT_LEVEL",
                      "RS_AUDIO_EXCLUSIVE_OUTPUT", "RS_METAL_SCALE", "RS_METAL_ANISO",
                      "RS_METAL_DRAWABLES", "RS_MODS_LOG", "RS_AUDIO_LOG", "RS_STEAM_LOG", "RS_FILE_LOG")
# A group's order on this page, where the list's is not it; the rest follow in the list's order.
LINUX_ORDER = (
    # the sound system and its buffers, the guitar's input, then what steadies the sound
    "RS_AUDIO_BACKEND", "RS_AUDIO_EXCLUSIVE", "RS_AUDIO_EXCLUSIVE_OUTPUT", "RS_AUDIO_FRAMES", "RS_LATENCY_BUFFER",
    "RS_AUDIO_INPUT_CHANNEL", "RS_AUDIO_INPUT_GAIN_DB", "RS_AUDIO_INPUT_LEVEL", "RS_AUDIO_INPUT_TRIM", "RS_WWISE_BLOCK",
    "RS_AUDIO_INPUT_LEAN", "RS_AUDIO_LAST_MOMENT", "RS_AUDIO_ONE_CALLBACK", "RS_AUDIO_GUITAR_START",
    "RS_AUDIO_GUITAR_LIMITERS", "RS_AUDIO_GUITAR_GATE", "RS_AUDIO_LAST_LIMITER", "RS_AUDIO_RT",
    "RS_AUDIO_USB_STEADY", "RS_AUDIO_MIN_QUANTUM", "RS_WIFI_POWER_SAVE_OFF",
    # what draws, the window, its frame rate and the notes in it, how much is drawn, how it is smoothed, then the rest
    "RS_GRAPHICS_CARD", "RS_FULLSCREEN", "RS_RESOLUTION", "RS_WINDOW_ANY_SHAPE", "RS_FPS", "RS_NOTE_TIMING",
    "RS_METAL_RETINA", "RS_METAL_SCALE", "RS_METAL_UPSCALE",
    "RS_METAL_MSAA", "RS_METAL_ANISO", "RS_METAL_SHARPEN", "RS_HDR", "RS_HDR_WHITE", "RS_HDR_PEAK",
    "RS_METAL_DRAWABLES", "RS_METAL_HUD",
    # the start's two, then the logs together
    "RS_LOAD_MODS", "RS_MODS_BUDGET_MS",
)
# Options that are for another one alone, and wait behind its arrow until it is on (rs_gui.SettingsPage.option_rows)
UNDER = {"RS_HDR": ("RS_HDR_WHITE", "RS_HDR_PEAK")}
# What shortens the guitar's delay together. The first of them a page has goes for the others too, which are behind its
# arrow: turning it on turns them on, and each can be switched off again (rs_gui.SettingsPage.turn_on_together). Not the
# sound engine's block, a size to choose, which goes with the output device buffer.
GUITAR_DELAY = ("RS_AUDIO_INPUT_LEAN", "RS_AUDIO_LAST_MOMENT", "RS_AUDIO_ONE_CALLBACK", "RS_AUDIO_GUITAR_START",
                "RS_AUDIO_GUITAR_LIMITERS", "RS_AUDIO_GUITAR_GATE", "RS_AUDIO_LAST_LIMITER")
# What the installer's window has itself, as the Mac's has its Renderer row, and so not the page (main_window)
MAIN_WINDOW = ("renderer", "RS_GL_MTENGINE")
GROUPS = (AUDIO, PICTURE, MULTIPLAYER, SONGS, STARTUP)
MOD_KEYS = tuple(m.key for m in MODS)
OPTION = {o.key: o for o in ALL_OPTIONS}
SOON = "Not in the Linux build yet."

# --- Learn & Play's page ------------------------------------------------------------------------------------------
# Learn & Play (the Windows game, rs_lp.py) has the same two files in its own folder,
# learn-play/, and its program reads them itself at every start (win-x86/app/lp_main.c, lp_settings.c), as the Mac's
# Learn & Play app does: the same built-in mods, and of the options those the Mac installer's Learn & Play sheet has
# that its program on Linux reads, with the Linux edition's own switches its reader takes there
# (lp_linux_options_keys). Each with the source that reads it (test_rs_settings.py looks for its name there), in the
# Mac list's order, then Linux's. Its start (rs_lp.run) does what the Mac game's does for its switches: MangoHud around
# the program for the performance overlay, the latency buffer in the game's Rocksmith.ini, and PipeWire's minimum buffer
# and Wi-Fi's power saving for the run. Not here: what is the Mac game's audio's, stable device identities (what they
# fix is the Mac game's, which keeps the string it was given, where Learn & Play copies a device's identity) and the
# rate set to 48 kHz (always so here: nothing to set). The switches for less guitar delay are the same on both pages.
# Steady latency for USB audio is a rule of WirePlumber's for every program, written from the Mac game's page: Learn &
# Play has it too where it is written, and its page leaves it to that one, so that one rule has one switch.
LP_OFFERED = {
    "RS_AUDIO_FRAMES": "linux/darwin/dw_audio.c",
    "RS_LATENCY_BUFFER": "linux/install/rs_lp.py",
    "RS_AUDIO_RT": "win-x86/shims/audio/wa_com.c",
    "RS_AUDIO_INPUT_TRIM": "win-x86/shims/audio/wa_com.c",
    "RS_WWISE_BLOCK": "shims/coreaudio/rs_audio_block.h",  # (for win-x86/shims/win32_block.c)
    "RS_AUDIO_INPUT_LEAN": "win-x86/shims/audio/wa_ask.c",  # (and in the game's sound engine: win32_lastmoment.c)
    "RS_AUDIO_ONE_CALLBACK": "win-x86/shims/audio/wa_ask.c",  # (the same)
    "RS_AUDIO_GUITAR_START": "tools/ws7/recomp/overrides/mods/guitar_delay.c",
    "RS_AUDIO_GUITAR_LIMITERS": "tools/ws7/recomp/overrides/mods/guitar_delay.c",
    "RS_AUDIO_GUITAR_GATE": "tools/ws7/recomp/overrides/mods/guitar_delay.c",
    "RS_AUDIO_LAST_LIMITER": "tools/ws7/recomp/overrides/mods/guitar_delay.c",
    "RS_AUDIO_INPUT": "shims/coreaudio/rs_audio_input.c",
    "RS_AUDIO_INPUT_CHANNEL": "shims/coreaudio/rs_audio_input.c",
    "RS_AUDIO_INPUT_GAIN_DB": "shims/coreaudio/rs_audio_input.c",
    "RS_AUDIO_INPUT_FILE": "shims/coreaudio/rs_audio_input.c",
    "RS_AUDIO_INPUT_LEVEL": "shims/coreaudio/rs_audio_input.c",
    "RS_AUDIO_CHANNEL_ENTRIES": "shims/coreaudio/rs_audio_input.c",
    "RS_AUDIO_RS_NAMES": "win-x86/shims/audio/wa_engine.c",
    "RS_FPS": "shims/platform/include/rsp_fps.h",
    "RS_WINDOW_ANY_SHAPE": "linux/lp/lp_window.c",
    "RS_GL_MTENGINE": "linux/lp/lp_window.c",
    "RS_METAL_RETINA": "linux/src/sdl_screen.c",
    "RS_METAL_SCALE": "shims/platform/include/rsp_scale.h",
    "RS_METAL_UPSCALE": "linux/src/upscale.c",
    "RS_METAL_ANISO": "linux/gl/picture_gl.c",
    "RS_METAL_MSAA": "linux/gl/picture_gl.c",
    "RS_METAL_SHARPEN": "linux/src/upscale.c",
    "RS_METAL_DRAWABLES": "linux/src/upscale.c",
    "RS_METAL_HUD": "linux/install/rs_lp.py",
    "RS_FULLSCREEN": "linux/lp/lp_window.c",
    "RS_D3D9_DISPLAY": "win-x86/shims/win32_user32.c",
    "RS_STEAM_DLC": "shims/steam/src/shim.cpp",
    "RS_STEAM_OWNED": "shims/steam/src/shim.cpp",
    "RS_STEAM_LANGUAGE": "shims/steam/src/shim.cpp",
    "RS_STEAM_ID": "shims/steam/src/shim.cpp",
    "RS_STEAM_PERSONA": "shims/steam/src/shim.cpp",
    "RS_MODS_PLAYERS": "tools/ws7/recomp/overrides/mods/mods_shared.c",  # (and the start's menu overlay: rs_lp.py)
    "RS_MODS_PLAYERS_VIEW": "tools/ws7/recomp/overrides/mods/players_camera.c",
    "RS_MODS_BUDGET_MS": "tools/ws7/recomp/overrides/mods/mods_shared.c",
    "RS_MODS_LOG": "tools/ws7/recomp/overrides/mods/mods_shared.c",
    "RS_LOAD_MODS": "tools/ws7/recomp/runtime/rc_mods.c",
    "RS_MODS_OFF": "tools/ws7/recomp/runtime/rc_mods.c",
    "RS_FEED": "tools/ws7/recomp/overrides/mods/feed.c",
    "RS_AUDIO_LOG": "linux/src/audio_common.c",
    "RS_STEAM_LOG": "shims/steam/src/shim.cpp",
    "RS_FILE_LOG": "tools/ws7/recomp/runtime/rc_file.c",
    "RS_MODS_TIME": "tools/ws7/recomp/runtime/rc_hook.c",
    # Linux's own (win-x86/app/lp_settings.c's lp_linux_options_keys; those of rs_lp.py are the start's, the last one the
    # setup's)
    "RS_AUDIO_BACKEND": "linux/src/audio_select.c",
    "RS_AUDIO_EXCLUSIVE": "linux/src/audio_exclusive.c",
    "RS_AUDIO_EXCLUSIVE_OUTPUT": "linux/src/audio_exclusive.c",
    "RS_AUDIO_MIN_QUANTUM": "linux/install/rs_lp.py",
    "RS_WIFI_POWER_SAVE_OFF": "linux/install/rs_lp.py",
    "RS_NOTE_TIMING": "tools/ws7/recomp/overrides/mods/note_timing.c",
    "RS_HDR": "linux/src/hdr_window.c",
    "RS_HDR_WHITE": "linux/src/hdr_window.c",
    "RS_HDR_PEAK": "linux/src/hdr_window.c",
    "RS_GRAPHICS_CARD": "shims/opengl/src/vk/vk_host.c",  # (and for OpenGL the start: rs_cards.py)
    "RS_BUILD_ONLINE": "win-x86/install/lp_build.py",
}
# The words where Learn & Play's are others than this page's: the Mac installer's for the mods (its lpDetail), and
# Linux's for what Learn & Play's program does otherwise here; a line under the option where its words are long.
LP_DETAIL = {
    "RS_RESOLUTION": "How many pixels the game draws: Resolutions in the game's own Visual Settings, and a change in "
                     "either place shows in the other. In full screen the picture is scaled up to the screen, so a lower "
                     "resolution is less graphics work and a softer picture. The game's Windowed Mode is then Exclusive "
                     "Fullscreen, as Non-Exclusive always has the screen's size. In a window it is the window's size. A "
                     "render scale other than 100%, or a Desktop size, decides it instead. Default: the screen's own in "
                     "full screen, 1280x720 in a window.",
    "RS_MODS_FIXES": "Large song libraries load faster; more open files.",
    "RS_REARMED": "Off: the game's original title logo and window title.",
    "RS_AUDIO_FRAMES": "The size of each block of sound the game sends to the sound system, in frames (48,000 per "
                       "second), from 32 to 4096. Smaller means less delay, with more risk of crackles. Default: 256, "
                       "or half the game's own buffer where that is less. The sound system may use larger blocks than "
                       "asked for.",
    "RS_AUDIO_RS_NAMES": "Only the cable is called Rocksmith. Off: the sound system's names.",
    "RS_AUDIO_EXCLUSIVE": "The game opens its sound cards directly through ALSA, bypassing the sound system, like "
                          "the Windows game's exclusive mode. This can lower the delay. Other programs can't play on "
                          "those cards while the game runs. Default: as ExclusiveMode in the game's Rocksmith.ini "
                          "says, which is on as the game comes. Off: through the sound system.",
    "RS_AUDIO_MIN_QUANTUM": "Only helps with Exclusive mode set to Off. Exclusive mode is on as the game comes, and does "
                            "not use PipeWire. "
                            + OPTION["RS_AUDIO_MIN_QUANTUM"].detail,
    "RS_AUDIO_INPUT_LEAN": "Keeps no more of the guitar's sound waiting in the game than the block it renders next "
                           "needs. Off: after a slow moment the guitar can stay up to 37 ms late, until the input "
                           "starts again. If the guitar crackles, switch it off.",
    "RS_WWISE_BLOCK": "How many frames of sound the game's sound engine makes at a time. This game makes 128, half of "
                      "what the Mac game does. With a smaller one the guitar comes out sooner. Leave the output device "
                      "buffer empty, and it follows this number, and turn on Lower guitar latency. Render sound when "
                      "it is needed goes on with it, unless that is off. 32 is for an interface that runs at 32 frames, and may "
                      "drop out.",
    "RS_AUDIO_ONE_CALLBACK": "The game keeps finished sound ready for the sound card, about 8 ms of it, and the guitar "
                             "in it is that old when it is heard. On: the sound engine renders each block of sound "
                             "when the sound system asks for it, with the latest guitar input, and nothing is kept "
                             "ready. Automatic: on with a sound engine block of 64 or 32, otherwise off, as the "
                             "original game; with PulseAudio and in exclusive mode, which can ask for several blocks "
                             "at once, the game is then waited for when its sound runs short, but in no other case. A "
                             "trial: if the guitar ticks or drops out, choose Off.",
}
LP_BRIEF = {
    "RS_RESOLUTION": LINUX_BRIEF["RS_RESOLUTION"],
    "RS_AUDIO_INPUT_LEAN": "Off if the guitar crackles.",
    "RS_WWISE_BLOCK": LINUX_BRIEF["RS_WWISE_BLOCK"],
    "RS_AUDIO_FRAMES": LINUX_BRIEF["RS_AUDIO_FRAMES"],
    "RS_AUDIO_RS_NAMES": "Only the cable is called Rocksmith.",
    "RS_AUDIO_ONE_CALLBACK": "A trial: much less delay. Off if the guitar ticks.",
    "RS_AUDIO_EXCLUSIVE": LINUX_BRIEF["RS_AUDIO_EXCLUSIVE"],
    "RS_AUDIO_MIN_QUANTUM": "For the Steam Deck, with Exclusive mode off.",
    "RS_MODS_FIXES": MOD_BRIEF["RS_MODS_FIXES"],
}
# Where Learn & Play's choices are others than this page's: exclusive mode, which without the switch follows
# ExclusiveMode in its own Rocksmith.ini (linux/lp/lp_audio.c, audio_exclusive.c), on as the Windows game comes, so
# that Off has to be written to be off; and the sound engine's block, which is 128 frames in the Windows game.
LP_CHOICES = {
    "RS_WWISE_BLOCK": (("128, as the original", ""), ("64", "64"), ("32", "32")),
    "RS_AUDIO_EXCLUSIVE": (("Default (the game's setting)", ""), ("On", "1"), ("Off", "0")),
}


def has_vulkan():
    """This build has the Vulkan renderer: libRSVulkan.so beside the program (rs_install.program's places)."""
    here = os.path.dirname(os.path.abspath(__file__))
    named = os.environ.get("RS_REARMED_BIN")
    places = [os.path.dirname(named)] if named else []
    places += [os.path.join(here, "..", "..", "lib", "rs-rearmed"), os.path.join(here, "..", "..", "build", "linux")]
    return any(os.path.isfile(os.path.join(p, "libRSVulkan.so")) for p in places)


def lp_options():
    """The options Learn & Play's page offers, in the list's order."""
    return [o for o in ALL_OPTIONS if o.key in LP_OFFERED or (o is RENDERER and has_vulkan()) or o is RESOLUTION]


def kind(option, lp=False):
    """An option's kind on this page (LP: on Learn & Play's, where a toggle can be a choice, LP_CHOICES)."""
    if lp and option.key in LP_CHOICES:
        return ("choice", LP_CHOICES[option.key])
    if option.key in DECK_ON and steam_deck():
        return toggle(True)
    return option.kind


def title(option):
    """An option's or a mod's name on this page, and on Learn & Play's."""
    return LINUX_TITLE.get(option.key, option.title)


def choices(option, value="", lp=False):
    """A choice option's (title, value) pairs on this page (LP: on Learn & Play's); for the outputs and the graphics
    cards, those this computer has, and VALUE, the one set, where it is none of them (a card that isn't connected
    now, or a value written by hand)."""
    if lp and option.key in LP_CHOICES:
        return LP_CHOICES[option.key]
    if option.kind[0] == "outputs":
        pairs = [("Automatic", "")] + alsa_outputs()
        if value and value not in [v for _, v in pairs]:
            pairs.append(("%s (not found)" % value, value))
        return pairs
    if option.kind[0] == "cards":
        return [("Automatic", "")] + rs_cards.choices(value)
    if option.key in PI_CHOICES and raspberry_pi_graphics():
        return PI_CHOICES[option.key]
    return LINUX_CHOICES.get(option.key, option.kind[1])


# On by default on a Steam Deck, in both games: SteamOS keeps PipeWire's buffers larger than the game's, and its Wi-Fi
# driver's power saving makes the sound drop out. Each start does nothing where there is nothing to change
# (rs_install.lower_quantum, wifi_awake).
DECK_ON = ("RS_AUDIO_MIN_QUANTUM", "RS_WIFI_POWER_SAVE_OFF")


def steam_deck(dmi="/sys/class/dmi/id"):
    """Whether this computer is a Steam Deck, by its firmware: Valve's Jupiter (LCD) or Galileo (OLED)."""
    vendor, product = ("".join(_lines(os.path.join(dmi, f))).strip() for f in ("sys_vendor", "product_name"))
    return vendor == "Valve" and product in ("Jupiter", "Galileo")


def machine_default(key):
    """What an option that is set nowhere is on this computer, where that is another value than everywhere else, or
    "": the starts' part of kind()."""
    return "1" if key in DECK_ON and steam_deck() else ""


def raspberry_pi_graphics(drm="/sys/class/drm"):
    """Whether this computer draws with a Raspberry Pi's graphics alone: every render node is of the kernel's v3d
    driver. The game goes by the name Mesa gives it, which only a running game has."""
    try:
        nodes = [n for n in os.listdir(drm) if n.startswith("renderD")]
    except OSError:
        return False
    drivers = {os.path.basename(os.path.realpath(os.path.join(drm, n, "device", "driver"))) for n in nodes}
    return drivers == {"v3d"}


# --- the sound cards' outputs, for the ALSA output's list ---
# What ALSA has, as the game's ALSA backend reads it (linux/src/audio_exclusive.c): /proc/asound/cards for the cards
# ("1 [NVidia ]: HDA-Intel - HDA NVidia"), /proc/asound/pcm for their outputs ("01-03: HDMI 0 : HDMI 0 : playback 1"),
# and for a monitor's output the card's controls, through alsa-lib: its jack ("HDMI/DP,pcm=3 Jack", whether a monitor
# is connected) and its ELD (what the monitor says of itself, its name among it).
_DISPLAY = re.compile(r"HDMI|DisplayPort|\bDP\b", re.I)
_CARD_LINE = re.compile(r"^\s*(\d+)\s+\[([^\]\s]+)\s*\]:\s*(\S+)\s+-\s+(.*?)\s*$")


def alsa_outputs(proc="/proc/asound", display=None):
    """The outputs of the sound cards: [(title, value)], value as RS_AUDIO_EXCLUSIVE_OUTPUT takes it (the card's id
    and the output's device: "NVidia,3"). The title is short: a monitor's name with its output ("DELL U2720Q
    (HDMI 0)"), a USB device's name ("Blender"), else the output's ("ALC1220 Analog"), with its card's where two cards
    have outputs of the same name; a monitor's output with nothing connected says so, and comes last. DISPLAY(card,
    device) is (connected: True, False or None where it can't be told, the monitor's name or ""); alsa_display by
    default. Not ALSA's loopback and dummy cards, which play nowhere."""
    display = display or alsa_display
    cards = {}
    for line in _lines(os.path.join(proc, "cards")):
        m = _CARD_LINE.match(line)
        if m:
            cards[int(m.group(1))] = (m.group(2), m.group(3), m.group(4))
    found = []  # (card, device, output's name, is a display's)
    for line in _lines(os.path.join(proc, "pcm")):
        m = re.match(r"^(\d+)-(\d+):\s*(.*)$", line)
        if not m or int(m.group(1)) not in cards:
            continue
        fields = [f.strip() for f in m.group(3).split(" : ")]
        if not any(f.startswith("playback") for f in fields[2:]) or fields[0] in ("Loopback PCM", "Dummy PCM"):
            continue
        name = fields[1] if len(fields) > 1 and fields[1] else fields[0]
        found.append((int(m.group(1)), int(m.group(2)), name, bool(_DISPLAY.search(m.group(3)))))
    shared = {n for n in {f[2] for f in found} if len({f[0] for f in found if f[2] == n}) > 1}
    playing, idle = [], []
    for card, device, name, is_display in found:
        card_id, driver, card_name = cards[card]
        value = "%s,%d" % (card_id, device)
        if name in shared:
            name = "%s %s" % (card_name, name)
        if driver == "USB-Audio" and len([f for f in found if f[0] == card]) == 1:
            name = card_name  # (a USB device's one output: "USB Audio" says nothing)
        if not is_display:
            playing.append((name, value))
            continue
        connected, monitor = display(card, device)
        if connected is False:
            idle.append(("%s (disconnected)" % name, value))
        else:
            playing.append(("%s (%s)" % (monitor, name) if monitor else name, value))
    return playing + idle


_asound = []  # alsa-lib, once loaded (or None where it isn't there)


def _alsa():
    if not _asound:
        try:
            import ctypes
            lib = ctypes.CDLL("libasound.so.2")
            p, c = ctypes.c_void_p, ctypes.c_char_p
            for name, args, res in (("snd_ctl_open", [ctypes.POINTER(p), c, ctypes.c_int], ctypes.c_int),
                                    ("snd_ctl_close", [p], ctypes.c_int),
                                    ("snd_ctl_elem_id_malloc", [ctypes.POINTER(p)], ctypes.c_int),
                                    ("snd_ctl_elem_id_free", [p], None),
                                    ("snd_ctl_elem_value_malloc", [ctypes.POINTER(p)], ctypes.c_int),
                                    ("snd_ctl_elem_value_free", [p], None),
                                    ("snd_ctl_elem_id_set_interface", [p, ctypes.c_int], None),
                                    ("snd_ctl_elem_id_set_name", [p, c], None),
                                    ("snd_ctl_elem_id_set_device", [p, ctypes.c_uint], None),
                                    ("snd_ctl_elem_value_set_id", [p, p], None),
                                    ("snd_ctl_elem_read", [p, p], ctypes.c_int),
                                    ("snd_ctl_elem_value_get_boolean", [p, ctypes.c_uint], ctypes.c_long),
                                    ("snd_ctl_elem_value_get_bytes", [p], p)):
                f = getattr(lib, name)
                f.argtypes, f.restype = args, res
            _asound.append((ctypes, lib))
        except (OSError, AttributeError):
            _asound.append(None)
    return _asound[0]


def alsa_display(card, device):
    """(whether a monitor is connected to CARD's output DEVICE: True, False, or None where the card can't tell, the
    monitor's name or ""), from the card's controls: its jack for that output, and its ELD, whose monitor name is
    the bytes from the 20th on, as many as the low five bits of its 4th byte say (the HDMI audio ELD's baseline)."""
    loaded = _alsa()
    if not loaded:
        return None, ""
    ctypes, lib = loaded
    ctl, elem, value = ctypes.c_void_p(), ctypes.c_void_p(), ctypes.c_void_p()
    if lib.snd_ctl_open(ctypes.byref(ctl), b"hw:%d" % card, 0) < 0:
        return None, ""
    connected, monitor = None, ""
    try:
        if lib.snd_ctl_elem_id_malloc(ctypes.byref(elem)) < 0 or lib.snd_ctl_elem_value_malloc(ctypes.byref(value)) < 0:
            return None, ""
        lib.snd_ctl_elem_id_set_interface(elem, 0)  # SND_CTL_ELEM_IFACE_CARD
        lib.snd_ctl_elem_id_set_name(elem, b"HDMI/DP,pcm=%d Jack" % device)
        lib.snd_ctl_elem_value_set_id(value, elem)
        if lib.snd_ctl_elem_read(ctl, value) >= 0:
            connected = bool(lib.snd_ctl_elem_value_get_boolean(value, 0))
        if connected:
            lib.snd_ctl_elem_id_set_interface(elem, 3)  # SND_CTL_ELEM_IFACE_PCM
            lib.snd_ctl_elem_id_set_name(elem, b"ELD")
            lib.snd_ctl_elem_id_set_device(elem, device)
            lib.snd_ctl_elem_value_set_id(value, elem)
            if lib.snd_ctl_elem_read(ctl, value) >= 0:
                at = lib.snd_ctl_elem_value_get_bytes(value)
                eld = ctypes.string_at(at, 64) if at else b""
                if len(eld) > 20:
                    monitor = eld[20:20 + (eld[4] & 0x1f)].split(b"\0")[0].decode("latin-1").strip()
    finally:
        if value:
            lib.snd_ctl_elem_value_free(value)
        if elem:
            lib.snd_ctl_elem_id_free(elem)
        lib.snd_ctl_close(ctl)
    return connected, monitor


def detail(option, lp=False):
    """An option's or a mod's words on this page (LP: on Learn & Play's)."""
    if lp and option.key in LP_DETAIL:
        return LP_DETAIL[option.key]
    return LINUX_DETAIL.get(option.key, option.detail)


def brief(option, lp=False):
    """An option's or a mod's line on this page (LP: on Learn & Play's). Its detail, where that is another, is behind
    the row's information button."""
    if lp and (option.key in LP_DETAIL or option.key in LP_BRIEF):
        return LP_BRIEF.get(option.key) or LP_DETAIL[option.key]
    return LINUX_BRIEF.get(option.key) or MOD_BRIEF.get(option.key) or detail(option)


def advanced(option):
    """Whether this page keeps an option under Advanced."""
    return option.advanced and option.key not in LINUX_NOT_ADVANCED


def shown(lp=False, builds=None):
    """The options the page shows: all but those about what Linux has not got (LP: Learn & Play's, lp_options) and those
    in the installer's window itself (MAIN_WINDOW), and the build's only where the Mac game is built (BUILDS: this
    PC)."""
    if lp:
        return [o for o in lp_options() if o.key not in MAIN_WINDOW]
    builds = BUILDS_MAC_GAME if builds is None else builds
    return [o for o in ALL_OPTIONS if o.linux != "no" and (builds or o.key not in BUILD_OPTIONS)
            and o.key not in MAIN_WINDOW]


def main_window():
    """The choices the installer's window has itself (MAIN_WINDOW), of the game it is on: the renderer where this
    build has one, and OpenGL's multithreaded engine."""
    return ([RENDERER] if has_vulkan() else []) + [OPTION["RS_GL_MTENGINE"]]


def offered(option, values):
    """The page has a row for OPTION: there is something to choose. For the graphics card that is a PC with more than
    one, or one chosen before (VALUES: the options as the files have them)."""
    if option.key != "RS_GRAPHICS_CARD":
        return True
    return bool(values.get(option.key)) or len(choices(option)) > 2  # (Automatic is one of them)


def under(keys):
    """{option: those behind its arrow}, of the options KEYS."""
    found = {first: others for first, others in UNDER.items() if first in keys}
    together = tuple(k for k in GUITAR_DELAY if k in keys)
    if len(together) > 1:
        found[together[0]] = together[1:]
    return found


def available(option, lp=False):
    """The option works in this build (not greyed: SOON)."""
    return lp or option.linux == "yes"


def in_group(group, under_advanced=False, lp=False):
    """The options the page shows in GROUP, or with UNDER_ADVANCED those of it under Advanced, in the page's order
    (LP: Learn & Play's page, in the same order)."""
    place = {k: i for i, k in enumerate(LINUX_ORDER)}
    rows = [o for o in shown(lp) if o.group == group and advanced(o) == under_advanced]
    return sorted(rows, key=lambda o: place.get(o.key, len(place)))  # (sorted keeps the rest in the list's order)


def valid(option, value, lp=False):
    """VALUE is one the option takes ("" is always: the default; LP: on Learn & Play's page)."""
    if value == "":
        return True
    k = kind(option, lp)
    if k[0] == "toggle":
        return value in ("0", "1")
    if k[0] == "choice":
        return value in [v for _, v in k[1]]
    if k[0] == "outputs":  # (any card's name or number, and an output's; the game says when there is none)
        return "\n" not in value and "=" not in value
    if k[0] == "cards":
        return rs_cards.valid(value)
    if k[0] == "sizes":
        return re.fullmatch(r"[1-9][0-9]{2,4}x[1-9][0-9]{2,4}", value) is not None
    return k[1] is None or bool(k[1](value))


def settings_file(home):
    return os.path.join(home, "settings.env")


def options_file(home):
    return os.path.join(home, "options.env")


def renderer_file(home):
    return os.path.join(home, RENDERER.key)


def where(option, home):
    """Where an option is kept, for the page: its switch and options.env, or the renderer's own file."""
    return renderer_file(home) if option is RENDERER else "%s in %s" % (option.key, options_file(home))


def _lines(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            return f.read().split("\n")
    except OSError:
        return []


def read_mods_off(home):
    """The built-in mods settings.env switches off, read as the launchers read it: whitespace ignored, # a comment,
    KEY=0 or KEY=1 of the mods' keys, the first of a key counts."""
    seen, off = set(), set()
    for raw in _lines(settings_file(home)):
        line = "".join(raw.split())
        if line.startswith("#") or "=" not in line:
            continue
        key, _, value = line.partition("=")
        if key not in MOD_KEYS or value not in ("0", "1") or key in seen:
            continue
        seen.add(key)
        if value == "0":
            off.add(key)
    return off


def save_mods_off(home, off):
    """The whole file: the mods switched off, or no file when none is."""
    path = settings_file(home)
    off = [k for k in MOD_KEYS if k in off]
    if not off:
        if os.path.exists(path):
            os.unlink(path)
        return
    os.makedirs(home, exist_ok=True)
    _write(path, "# The built-in mods switched off, written by the RS Re-ARMed Installer (Settings and switches…) and "
                 "read at every\n# start of the game. KEY=0 is off; the switches are in docs/linux/details/INSTALL.md, "
                 "\"Settings and switches\".\n" + "".join("%s=0\n" % k for k in off))


# One switch of the trial builds before the two games had the same ones, Learn & Play's: it was both of these
RENAMED = {"RS_AUDIO_LAST_MOMENT": ("RS_AUDIO_ONE_CALLBACK", "RS_AUDIO_INPUT_LEAN")}


def read_options(home):
    """options.env's values by key: ends trimmed, # a comment, the first of a key counts, a toggle 0 or 1 (any
    other value of one did nothing, and is not kept: saving it would turn it into "off"). A switch that has other names
    now is read as those (RENAMED), and so saved as them."""
    out, old = {}, []
    for raw in _lines(options_file(home)):
        line = raw.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, _, value = line.partition("=")
        key, value = key.strip(), value.strip()
        if value == "1":
            old += RENAMED.get(key, ())
        if key not in OPTION or not value or key in out:
            continue
        if OPTION[key].kind[0] == "toggle" and value not in ("0", "1"):
            continue
        if key != RENDERER.key:  # (it has a file of its own)
            out[key] = value
    if _lines(renderer_file(home))[:1] and _lines(renderer_file(home))[0].strip().lower() == "vulkan":
        out[RENDERER.key] = "vulkan"
    for key in old:
        out.setdefault(key, "1")
    return out


def save_options(home, values):
    """The whole file: the options set to something other than their default, or no file."""
    path = options_file(home)
    values = {k: v for k, v in values.items() if k in OPTION and v != ""}
    # (OpenGL, the default, is written where the file was there before: a start that went back to it wrote it too)
    vulkan = values.pop(RENDERER.key, "") == "vulkan"
    if vulkan or os.path.exists(renderer_file(home)):
        os.makedirs(home, exist_ok=True)
        _write(renderer_file(home), "vulkan\n" if vulkan else "opengl\n")
    if not values:
        if os.path.exists(path):
            os.unlink(path)
        return
    os.makedirs(home, exist_ok=True)
    _write(path, "# The options set in the RS Re-ARMed Installer (Settings and switches…) and read at every\n# start of "
                 "the game. Each line is KEY=value; the switches are in docs/linux/details/INSTALL.md, \"Settings and "
                 "switches\".\n"
           + "".join("%s=%s\n" % (o.key, values[o.key]) for o in ALL_OPTIONS if o.key in values))


def folds_file(home, lp=False):
    """Which headings of the page are open: one file for both games' pages, in the Mac game's home."""
    return os.path.join(os.path.dirname(home) if lp else home, "settings-page")


def read_folds(home, lp=False):
    """{heading: whether it is open}, of those the player has opened or folded."""
    pairs = [line.partition("=") for line in _lines(folds_file(home, lp))]
    return {name: state == "open" for name, _, state in pairs if state in ("open", "folded")}


def save_folds(home, folds, lp=False):
    """Never fails: a page that can't keep them opens as it comes."""
    path = folds_file(home, lp)
    try:
        os.makedirs(os.path.dirname(path), exist_ok=True)
        _write(path, "# The headings opened and folded in the RS Re-ARMed Installer's Settings and switches\n"
               + "".join("%s=%s\n" % (name, "open" if folds[name] else "folded") for name in sorted(folds)))
    except OSError:
        pass


def build_environment(home, env):
    """The options that are the build's (BUILD_OPTIONS) from HOME's options.env into ENV, which the build driver gets: a
    value ENV has already stays, as at a start."""
    options = read_options(home)
    for key in BUILD_OPTIONS:
        if not env.get(key) and options.get(key):
            env[key] = options[key]


def _write(path, content):
    with open(path + ".new", "w", encoding="utf-8") as f:
        f.write(content)
    os.replace(path + ".new", path)


def start_environment(home, env):
    """What a start adds to the environment ENV from the two files, as the Mac launcher does: (the new environment,
    a log line for each line used or not). A key the environment has with another value keeps that value; one it has
    empty counts as not set, as in the Mac launcher's settings_env and options_env (launch.sh)."""
    env, notes = dict(env), []
    from_settings = [(k, "0" if k in read_mods_off(home) else None) for k in MOD_KEYS]
    for name, pairs in (("settings", [(k, v) for k, v in from_settings if v is not None]),
                        ("options", [(o.key, read_options(home)[o.key]) for o in ALL_OPTIONS
                                     if o is not RENDERER and o.key in read_options(home)])):  # (the program reads that)
        for key, value in pairs:
            if env.get(key) and env[key] != value:
                notes.append("[%s] %s=%s not used: the environment has %s=%s" % (name, key, value, key, env[key]))
            else:
                env[key] = value
                notes.append("[%s] %s=%s" % (name, key, value))
    for key in DECK_ON:
        if not env.get(key) and machine_default(key):
            env[key] = machine_default(key)
            notes.append("[options] %s=%s, the default on a Steam Deck" % (key, env[key]))
    return env, notes

# --- Steady latency for USB audio: WirePlumber's rule -------------------------------------------------------------
# The WirePlumber rule behind "Steady latency for USB audio" (RS_AUDIO_USB_STEADY), which the installer's Settings and
# switches page writes when the switch is saved on and removes when it is saved off.
#
# On an audio interface in PipeWire's Pro Audio profile PipeWire drives the card by its interrupts, and how much sound
# it keeps queued for the card's output is set by where a start happens to fall: one period more in some starts than
# in others, for the whole of that start (2.7 ms at 128 frames). Driven by PipeWire's timer, without its handling of
# USB's batch transfers, every start has the lower of the two (docs/linux/details/PERFORMANCE.md, "Where the period
# is"). The rule says that for every USB audio device's nodes, the Real Tone Cable's included. It is WirePlumber's, so
# every program using those devices has it, and it takes effect when WirePlumber makes the devices' nodes again:
# apply_usb_rule() restarts it, which stops other sound for a moment.
#
# The rule is in WirePlumber 0.5's form (wireplumber.conf.d); an older WirePlumber (0.4, with its Lua files) is told
# apart, and nothing is written for it.

USB_RULE_KEY = "RS_AUDIO_USB_STEADY"
USB_RULE_NAME = "51-rs-rearmed-usb-audio.conf"
USB_RULE = """\
# Written by the RS Re-ARMed installer: "Steady latency for USB audio" in Settings and switches. PipeWire drives USB audio
# devices by its timer, without its handling of USB's batch transfers, so that an interface on the Pro Audio profile has
# the same, lower delay at every start. Switch it off there to remove this file (or delete it and restart WirePlumber).
monitor.alsa.rules = [
  {
    matches = [ { node.name = "~alsa_(input|output)[.]usb-.*" } ]
    actions = { update-props = { api.alsa.disable-tsched = false, api.alsa.disable-batch = true } }
  }
]
"""


def usb_rule_path(env=None):
    """Where the rule goes: WirePlumber's folder in the user's configuration."""
    env = os.environ if env is None else env
    base = env.get("XDG_CONFIG_HOME") or os.path.join(env.get("HOME") or os.path.expanduser("~"), ".config")
    return os.path.join(base, "wireplumber", "wireplumber.conf.d", USB_RULE_NAME)


def usb_rule_installed(env=None):
    """The rule is in place, as this installer writes it."""
    try:
        with open(usb_rule_path(env), encoding="utf-8", errors="replace") as f:
            return f.read() == USB_RULE
    except OSError:
        return False


def wireplumber_version(run=subprocess.run):
    """WirePlumber's version as a tuple of numbers, or None when it is not there or doesn't say."""
    try:
        r = run(["wireplumber", "--version"], capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.SubprocessError):
        return None
    m = re.search(r"libwireplumber\s+([0-9]+)\.([0-9]+)(?:\.([0-9]+))?", (r.stdout or "") + (r.stderr or ""))
    return tuple(int(x) for x in m.groups(default="0")) if m else None


def apply_usb_rule(on, env=None, run=subprocess.run):
    """Writes the rule (ON) or removes it, and restarts WirePlumber when that changed anything. (changed, what to tell the
    player or None). Nothing is written for a WirePlumber older than 0.5, or none."""
    path = usb_rule_path(env)
    if on:
        if usb_rule_installed(env):
            return False, None
        version = wireplumber_version(run)
        if version is None:
            return False, ("WirePlumber was not found, so the rule for USB audio was not written. It needs PipeWire with "
                           "WirePlumber 0.5 or later.")
        if version < (0, 5):
            return False, ("This system has WirePlumber %s, and the rule for USB audio needs 0.5 or later, so it was not "
                           "written." % ".".join(str(x) for x in version))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path + ".new", "w", encoding="utf-8") as f:
            f.write(USB_RULE)
        os.replace(path + ".new", path)
    else:
        if not os.path.exists(path):
            return False, None
        os.unlink(path)
    try:
        r = run(["systemctl", "--user", "try-restart", "wireplumber.service"], capture_output=True, text=True, timeout=30)
        restarted = r.returncode == 0
    except (OSError, subprocess.SubprocessError):
        restarted = False
    if restarted:
        return True, None
    return True, ("WirePlumber could not be restarted, so the change to USB audio takes effect when the devices are "
                  "plugged in again or after logging in again.")


def usb_audio_devices(cards="/proc/asound/cards"):
    """The names of the USB audio devices plugged in, as ALSA lists its cards."""
    try:
        with open(cards, encoding="utf-8", errors="replace") as f:
            text = f.read()
    except OSError:
        return []
    return re.findall(r"^\s*\d+\s+\[[^]]*\]:\s*USB-Audio\s+-\s+(.+?)\s*$", text, re.M)


def usb_rule_suggested(home, env=None, run=subprocess.run, cards="/proc/asound/cards"):
    """The USB audio devices to name in suggesting Steady latency for USB audio, or none: when the player has chosen
    either way (the key in the options file), the rule is in place, no USB audio device is plugged in, or there is no
    WirePlumber 0.5 to take the rule."""
    if USB_RULE_KEY in read_options(home) or usb_rule_installed(env):
        return []
    names = usb_audio_devices(cards)
    if not names:
        return []
    version = wireplumber_version(run)
    return names if version is not None and version >= (0, 5) else []

# --- PipeWire's minimum buffer while the game runs (RS_AUDIO_MIN_QUANTUM) -----------------------------------------
# PipeWire runs its devices at the smallest buffer (quantum) their streams ask for, but not below its minimum,
# clock.min-quantum: 32 frames as PipeWire ships it, and more on some systems (SteamOS: 256), where a game asking for
# 128 has buffers of 256 at every step from the guitar to the sound (docs/linux/details/PERFORMANCE.md). With the
# switch on, the launcher lowers the minimum to the game's buffer through PipeWire's settings metadata (as pw-metadata
# -n settings 0 clock.min-quantum N does), and a helper of its puts it back when the game ends (rs_install.py). The
# metadata lasts until PipeWire restarts: no file is written.

MIN_QUANTUM_KEY = "RS_AUDIO_MIN_QUANTUM"


def min_quantum(run=subprocess.run):
    """PipeWire's minimum buffer in frames (its settings' clock.min-quantum), or None without PipeWire's pw-metadata or
    an answer from it."""
    try:
        r = run(["pw-metadata", "-n", "settings"], capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.SubprocessError):
        return None
    m = re.search(r"key:'clock\.min-quantum' value:'([0-9]+)'", r.stdout or "")
    return int(m.group(1)) if m and r.returncode == 0 else None


def set_min_quantum(frames, run=subprocess.run):
    """PipeWire's minimum buffer set to FRAMES, until PipeWire restarts or it is set again; whether it took."""
    try:
        run(["pw-metadata", "-n", "settings", "0", "clock.min-quantum", str(frames)], capture_output=True, text=True,
            timeout=10)
    except (OSError, subprocess.SubprocessError):
        return False
    return min_quantum(run) == frames

# --- Wi-Fi power saving off while the game runs (RS_WIFI_POWER_SAVE_OFF) ------------------------------------------
# With power saving on, a Wi-Fi driver can keep a processor for milliseconds at a time as it sends, without
# preemption, and the game's real-time audio threads wait for it: the Realtek driver rtw88 held one for up to 4 ms, and
# the sound dropped out (docs/linux/LOG.md, 2026-12-08). With the switch on, the launcher turns power saving off through
# steamos-manager's service on the session's bus, as Steam's developer setting Enable Wi-Fi Power Management does (no
# root), and a helper of its turns it on again when the game ends (rs_install.py). steamos-manager keeps the state in
# NetworkManager's settings: a machine that stops while the game runs keeps it off, so the run leaves a mark in the
# home that the helper takes away, and the next start that finds it switches power saving on again.

WIFI_KEY = "RS_WIFI_POWER_SAVE_OFF"
WIFI_PROPERTY = ["com.steampowered.SteamOSManager1", "/com/steampowered/SteamOSManager1",
                 "com.steampowered.SteamOSManager1.WifiPowerManagement1", "WifiPowerManagementState"]


def wifi_power_save(run=subprocess.run):
    """Whether Wi-Fi power saving is on, as steamos-manager has it; None without steamos-manager or its answer."""
    try:
        r = run(["busctl", "--user", "get-property"] + WIFI_PROPERTY, capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.SubprocessError):
        return None
    m = re.fullmatch(r"u ([01])\s*", r.stdout or "")
    return m.group(1) == "1" if m and r.returncode == 0 else None


def set_wifi_power_save(on, run=subprocess.run):
    """Wi-Fi power saving switched on or off through steamos-manager; whether it took."""
    try:
        run(["busctl", "--user", "set-property"] + WIFI_PROPERTY + ["u", "1" if on else "0"], capture_output=True,
            text=True, timeout=10)
    except (OSError, subprocess.SubprocessError):
        return False
    return wifi_power_save(run) == on
