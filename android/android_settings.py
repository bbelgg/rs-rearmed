#!/usr/bin/env python3
"""What the Android app's launcher offers (app/java/.../RsLauncher.java), as the JSON build_lp.py puts into the APK
(assets/launcher.json). The options and mods are the project's own, from linux/install/rs_settings.py's lists: their
keys, titles, words, defaults and what they take. Here is only what Android has otherwise, as LP_OFFERED there is for
Learn & Play on Linux: which of them the app reads and what they do there, the page's order, and the words and choices
that are a phone's. test/test_settings.py holds this to those lists and to the sources.

What is one edition's own is in EDITIONS, and in the MAC_ tables beside the shared ones: the launcher has nothing of it in
its code.

    android_settings.py [EDITION]     prints the JSON (lp, mac)
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(os.path.dirname(HERE), "linux", "install")]
import deploy  # noqa: E402
import rs_settings as rs  # noqa: E402

# --- what Android alone has --------------------------------------------------------------------------------------------
ANDROID_ONLY = (
    rs.Option("RS_HUD", "Stats on screen", "The frame rate, the load, the heat and gaps in the sound, beside the game or over it.",
              rs.choice(("Everything (default)", ""), ("Frame rate", "1"), ("Off", "0")), rs.PICTURE, False, "no"),
    rs.Option("RS_AUDIO_OUTPUT_NODE", "Sound output", "Where the game is heard while a USB audio interface is plugged in.",
              rs.choice(("Automatic (default)", ""), ("Android's choice", "phone"), ("The phone's speaker", "speaker")), rs.AUDIO, False, "no"),
)
OPTION = {**rs.OPTION, **{o.key: o for o in ANDROID_ONLY}}

# --- the page: its groups, the options of each in order, and those of it under Advanced ---------------------------------
PAGE = (
    (rs.PICTURE, ("RS_HUD", "RS_FPS", "RS_METAL_SCALE", "RS_METAL_RETINA", "RS_WINDOW_ANY_SHAPE", "RS_NOTE_TIMING", "RS_METAL_MSAA",
                  "RS_METAL_ANISO", "RS_METAL_SHARPEN", "RS_METAL_UPSCALE", "RS_METAL_DRAWABLES"), ()),
    (rs.AUDIO, ("RS_AUDIO_OUTPUT_NODE", "RS_AUDIO_FRAMES", "RS_AUDIO_INPUT_CHANNEL", "RS_AUDIO_INPUT_GAIN_DB", "RS_AUDIO_INPUT_LEVEL"),
     ("RS_AUDIO_INPUT_TRIM", "RS_AUDIO_RT", "RS_WWISE_BLOCK", "RS_AUDIO_INPUT_LEAN", "RS_AUDIO_ONE_CALLBACK",
      "RS_AUDIO_GUITAR_START", "RS_AUDIO_GUITAR_LIMITERS", "RS_AUDIO_GUITAR_GATE", "RS_AUDIO_LAST_LIMITER", "RS_AUDIO_INPUT",
      "RS_AUDIO_CHANNEL_ENTRIES")),
    (rs.MULTIPLAYER, ("RS_MODS_PLAYERS", "RS_MODS_PLAYERS_VIEW"), ()),
    (rs.SONGS, ("RS_STEAM_LANGUAGE", "RS_STEAM_ID", "RS_STEAM_PERSONA"), ("RS_STEAM_DLC", "RS_STEAM_OWNED")),
    (rs.STARTUP, ("RS_LOAD_MODS",), ("RS_MODS_OFF", "RS_MODS_BUDGET_MS", "RS_MODS_TIME", "RS_MODS_LOG", "RS_AUDIO_LOG", "RS_STEAM_LOG")),
)
MODS_GROUP = "Built-in mods"
# The Mac game's: the options the Linux edition's page has for it, which is the game that has these two here
MAC_MORE_OF = {rs.AUDIO: (("RS_LATENCY_BUFFER",), ("RS_AUDIO_STABLE_UIDS",))}


def page(edition):
    """((group, its options, those under Advanced)...)."""
    if edition != "mac":
        return PAGE
    more = lambda g, n: MAC_MORE_OF.get(g, ((), ()))[n]  # noqa: E731
    return tuple((g, keys + more(g, 0), under + more(g, 1)) for g, keys, under in PAGE)


def of_linux(edition):
    """The options of the edition's page on Linux."""
    return set(rs.LP_OFFERED) if edition == "lp" else {o.key for o in rs.ALL_OPTIONS if o.linux == "yes"}


# Where the Android build reads each: a source it is made of. (The others of the page: where Learn & Play on Linux does.)
READ_BY = {
    "RS_HUD": "win-x86/app/lp_settings.c",  # (taken there; the activity's stats read the file)
    "RS_AUDIO_OUTPUT_NODE": "android/compat/rs_audio_aaudio.c",
    "RS_WINDOW_ANY_SHAPE": "android/app/rs_android_app.c",
}
# (the Mac game's, where another source reads it: test_settings.py)
MAC_READ_BY = {
    "RS_LATENCY_BUFFER": "ios/mac/rsp_ios_launch.c",  # (the app's start is the iPhone app's: android.mk)
    "RS_AUDIO_RT": "linux/src/audio_glue.c",
    "RS_AUDIO_ONE_CALLBACK": "tools/ws7/recomp/overrides/src/audio_ask.c",
    "RS_AUDIO_INPUT_TRIM": "tools/ws7/recomp/overrides/src/audio_in.c",
    "RS_AUDIO_INPUT_LEAN": "tools/ws7/recomp/overrides/src/audio_in.c",
    "RS_AUDIO_STABLE_UIDS": "linux/darwin/dw_audio.c",
}
# Linux's that are left out here, and why. (The first is Learn & Play's alone)
LEFT_OUT = {
    "RS_LATENCY_BUFFER": "the Linux start writes it into the game's Rocksmith.ini, and nothing does here",
    "RS_AUDIO_INPUT_FILE": "a path; guitar-input.ini itself is in the Files app",
    "RS_GL_MTENGINE": "Mesa's",
    "RS_METAL_HUD": "MangoHud: RS_HUD here",
    "RS_FULLSCREEN": "the app has no window",
    "RS_D3D9_DISPLAY": "a desktop's size: the picture's is the render scale's here",
    "RS_FILE_LOG": "of the files mods serve",
    "RS_FEED": "for programs on the same computer",
    "RS_GRAPHICS_CARD": "a phone has one",
    "RS_AUDIO_BACKEND": "AAudio is the only one",
    "RS_AUDIO_EXCLUSIVE": "ALSA's; AAudio's own is asked for always",
    "RS_AUDIO_EXCLUSIVE_OUTPUT": "ALSA's",
    "RS_AUDIO_MIN_QUANTUM": "PipeWire's",
    "RS_AUDIO_RS_NAMES": "the names of the cable, the microphone and a headset are the app's own here, whatever it says",
    "RS_WIFI_POWER_SAVE_OFF": "a PC's; the app has no network",
    "RS_HDR": "a Wayland desktop's",
    "RS_HDR_WHITE": "a Wayland desktop's",
    "RS_HDR_PEAK": "a Wayland desktop's",
    "RS_BUILD_ONLINE": "how the PC builds the game",
}
MAC_LEFT_OUT = {k: v for k, v in LEFT_OUT.items() if k not in ("RS_LATENCY_BUFFER", "RS_D3D9_DISPLAY", "RS_AUDIO_RS_NAMES")}
MAC_LEFT_OUT["RS_AUDIO_USB_STEADY"] = "WirePlumber's"
MAC_LEFT_OUT["RS_RESOLUTION"] = "a screen's modes: the picture's size is the render scale's here"
MAC_LEFT_OUT["renderer"] = "the app has the OpenGL ES renderer alone"

# --- Android's words and choices, where they differ ---------------------------------------------------------------------
TITLE = {
    "RS_WINDOW_ANY_SHAPE": "Fill the screen",
    "RS_AUDIO_GUITAR_START": "Guitar 2 ms sooner: whole blocks",
    "RS_AUDIO_GUITAR_LIMITERS": "Guitar 2 ms sooner: limiters",
    "RS_AUDIO_GUITAR_GATE": "Guitar 2 ms sooner: noise gate",
    "RS_AUDIO_LAST_LIMITER": "Guitar 1 ms sooner: last limiter",
}
WORDS_MAX = 100  # (of an option's words: more than the PC's page has, whose rest is behind a button)
WORDS = {
    "RS_FPS": "Frames a second. Above 60 it is smoother, on a screen that offers it, and takes more power.",
    "RS_METAL_SCALE": "How many lines the game draws. Fewer: faster and softer. More: sharper, and more work.",
    "RS_METAL_RETINA": "Draws every pixel of the screen, for up to 4x the work. Off: 720 lines, scaled up.",
    "RS_METAL_UPSCALE": "The picture is scaled up to the screen sharply. Off: softer, for a little less work.",
    "RS_WINDOW_ANY_SHAPE": "A screen longer than 16:9 is filled, with the menus stretched. Off: 16:9.",
    "RS_AUDIO_GUITAR_START": "A trial. The guitar's sound starts with one of the sound engine's blocks.",
    "RS_AUDIO_GUITAR_LIMITERS": "A trial. The guitar's limiters don't look ahead. A hard stroke may start a little louder.",
    "RS_AUDIO_GUITAR_GATE": "A trial. A note after a silence is heard sooner. A click may come through.",
    "RS_AUDIO_LAST_LIMITER": "A trial. The last limiter doesn't look ahead. The loudest moments may sound different.",
    "RS_AUDIO_FRAMES": "The sound made at a time, in frames. Smaller means less delay, but may crackle.",
    "RS_AUDIO_INPUT_CHANNEL": "The interface's channel the guitar is on. Empty: channels 1 and 2 are listed in the game.",
    "RS_AUDIO_INPUT_GAIN_DB": "Makes the guitar louder or quieter, from -24 to 36 dB. Empty: as it comes.",
    "RS_AUDIO_INPUT_LEAN": "Less delay of the guitar. Off if it crackles.",
    "RS_AUDIO_RT": "Gives the game's sound priority over the phone's other work. Leave it on.",
    "RS_AUDIO_INPUT": "The input's channel, gain and list. Off: the game's input as it is.",
    "RS_STEAM_LANGUAGE": "The language of the game. Default: the one the copy of the game was made with.",
    "RS_STEAM_ID": "Whose saves and profiles play, by the number of their folder.",
    "RS_STEAM_PERSONA": "The name the game has for the player. Empty: Player.",
    "RS_MODS_PLAYERS": "Beta: up to four players on one screen, each with their own input and profile.",
    "RS_REARMED": "Off: the game's original title logo.",
    "RS_LOAD_MODS": "Off: the mods the PC copied here don't load. For when the game doesn't start with one.",
}
# (words that are more than a line, for the box the choices come in)
MORE = {
    "RS_AUDIO_OUTPUT_NODE": "Automatic: the phone's headphones or speaker, as some phones can't record from an interface they play "
                            "through. Android's choice: the interface. The phone's speaker: always, even with headphones on.",
    "RS_METAL_SCALE": "With Full resolution on, the percentage is of the screen's own lines instead.",
    "RS_AUDIO_FRAMES": "The default is the most the game takes: 128 or 256 frames, 3 or 5 ms. If that crackles, raise the audio engine "
                       "setting in the game's own Audio settings to 2.",
    "RS_AUDIO_INPUT_CHANNEL": "A channel above 2 has to be set here, and has more delay.",
    "RS_MODS_PLAYERS": "For the game's own two-player menus, choose 2 on the PC, start the game there once and copy its files again.",
    "RS_METAL_MSAA": "Higher settings take more graphics work, and warm the phone.",
    "RS_WWISE_BLOCK": "A trial. How many frames of sound the game makes at a time. A smaller block takes the processor more work, and "
                      "helps most with an output device buffer as small.",
    "RS_AUDIO_ONE_CALLBACK": "Automatic: the game keeps finished sound ready, and the phone waits a moment for it when it is late. On: each "
                             "piece is made as the phone asks for it. Off: nothing waits.",
}
# How a phone asks for a value: a choice, a number within bounds, or a text; the other options as they are in the list.
NUMBERS = {  # (least, most, decimals)
    "RS_AUDIO_INPUT_CHANNEL": (1, 256, False),
    "RS_AUDIO_INPUT_GAIN_DB": (-24, 36, True),
    "RS_NOTE_TIMING": (-300, 300, False),
    "RS_AUDIO_CHANNEL_ENTRIES": (0, 256, False),
    "RS_MODS_BUDGET_MS": (0, 1000, False),
}
CHOICES = {
    "RS_FPS": (("60 (default)", ""), ("90", "90"), ("120", "120")),
    "RS_METAL_SCALE": (("200%: 1440 lines", "200"), ("150%: 1080 lines", "150"), ("100%: 720 lines (default)", ""), ("90%: 648 lines", "90"),
                       ("75%: 540 lines", "75"), ("50%: 360 lines", "50")),
    "RS_METAL_DRAWABLES": (("Off (default)", ""), ("On", "2")),
    # (none larger: half the game's own buffer is the most, 128 in its low-latency mode and 256 without, and the default is as much)
    "RS_AUDIO_FRAMES": (("Default", ""),) + tuple((str(n), str(n)) for n in (64, 96, 128)),
    # (not 2, which takes the menus of three and four out at a start on a PC, and can't here)
    "RS_MODS_PLAYERS": (("Up to 4 (default, beta)", ""), ("Up to 3 (beta)", "3")),
    # (Steam's names for them, of the languages the game has)
    "RS_STEAM_LANGUAGE": (("Default", ""), ("English", "english"), ("French", "french"), ("German", "german"), ("Italian", "italian"),
                          ("Japanese", "japanese"), ("Spanish", "spanish")),
}
# The Mac game's own
MAC_TITLE = {"RS_AUDIO_ONE_CALLBACK": "Wait for the game's sound"}
MAC_WORDS = {
    "RS_AUDIO_ONE_CALLBACK": "Waits a moment for late sound instead of leaving a gap. Off if the guitar ticks.",
    "RS_LATENCY_BUFFER": "The game's sound buffer, 1 to 16. Higher if the sound crackles. Empty: the game's saved choice.",
}
MAC_MORE = {
    "RS_AUDIO_ONE_CALLBACK": "",
    "RS_AUDIO_FRAMES": "The default is 256 frames, 5 ms, or half the latency buffer where that is less. If that crackles, raise the "
                       "latency buffer.",
}
MAC_NUMBERS = {"RS_LATENCY_BUFFER": (1, 16, False)}
TOGGLES = {"RS_WINDOW_ANY_SHAPE": False}  # (whose default or kind is another here)
MAC_TOGGLES = {**TOGGLES, "RS_AUDIO_ONE_CALLBACK": True}
ACCOUNTS = "RS_STEAM_ID"  # (a choice of the accounts whose saves are there)
# What an option needs of the game's files, and what to say without it ("": it isn't shown)
SPLIT = "game/Update/game_split.psarc"
NEEDS = {"RS_MODS_PLAYERS": (SPLIT, "The copy on this phone is for two players. Start the game on the PC once, then copy its files again."),
         "RS_MODS_PLAYERS_VIEW": (SPLIT, "")}

EDITIONS = {
    "lp": {"name": "RS Re-ARMed", "edition": "Learn & Play", "accent": "#FFE8781E"},  # (accent: the icon's)
    "mac": {"name": "RS Re-ARMed", "edition": "Mac", "accent": "#FF4FA3F0"},
}


def title(o, mac=False):
    return mac and MAC_TITLE.get(o.key) or TITLE.get(o.key) or rs.title(o)


def words(o, mac=False):
    return mac and MAC_WORDS.get(o.key) or WORDS.get(o.key) or (o.detail if o in ANDROID_ONLY else rs.brief(o, not mac))


def kind(o, mac=False):
    """How the launcher asks for O's value: {"kind": toggle, choice, number, text or accounts, ...}."""
    toggles = MAC_TOGGLES if mac else TOGGLES
    if o.key in toggles or rs.kind(o, not mac)[0] == "toggle":
        return {"kind": "toggle", "on": toggles[o.key] if o.key in toggles else rs.kind(o, not mac)[1]}
    if o.key in CHOICES:
        return {"kind": "choice", "choices": [list(c) for c in CHOICES[o.key]]}
    numbers = {**NUMBERS, **MAC_NUMBERS} if mac else NUMBERS
    if o.key in numbers:
        lo, hi, decimals = numbers[o.key]
        return {"kind": "number", "least": lo, "most": hi, "decimals": decimals}
    if o.key == ACCOUNTS:
        return {"kind": "accounts"}
    if rs.kind(o, not mac)[0] == "choice":
        return {"kind": "choice", "choices": [list(c) for c in (o.kind[1] if o in ANDROID_ONLY else rs.choices(o, "", not mac))]}
    return {"kind": "text", "hint": o.kind[2]}


def row(o, mac=False):
    r = {"key": o.key, "title": title(o, mac), "words": words(o, mac), **kind(o, mac)}
    more = {**MORE, **MAC_MORE} if mac else MORE
    if more.get(o.key):
        r["more"] = more[o.key]
    if o.key in NEEDS:
        r["needs"], r["without"] = NEEDS[o.key]
    return r


def launcher(edition="lp"):
    mac = edition == "mac"
    groups = [{"title": g, "file": "options.env", "rows": [row(OPTION[k], mac) for k in keys], "advanced": [row(OPTION[k], mac) for k in more]}
              for g, keys, more in page(edition)]
    groups.append({"title": MODS_GROUP, "file": "settings.env", "advanced": [], "rows": [
        {"key": m.key, "title": rs.title(m), "words": WORDS.get(m.key) or rs.brief(m, not mac), "kind": "toggle", "on": True} for m in rs.MODS]})
    return {**EDITIONS[edition], "saves": deploy.SAVES[edition], "id": edition, "groups": groups}


def text(edition="lp"):
    return json.dumps(launcher(edition), indent=1, ensure_ascii=False) + "\n"


if __name__ == "__main__":
    sys.stdout.write(text(*sys.argv[1:]))
