#!/usr/bin/env python3
"""Tests of cache_overlay.py (the menu overlay) with small made-up archives: the menu and notice edits, the
7z reader and rewriter, the psarc reader and writer, the overlay made from a cache and left out for a cache
that has the entries already, and gamefiles.py making it after a copy. With the game's own cache.psarc
(RS_TEST_CACHE, or the copies in the usual places) also the real files; those tests skip without it.

    python3 tools/play-native/test_cache_overlay.py
"""
import io
import json
import lzma
import os
import re
import shutil
import struct
import sys
import tempfile
import unittest
from xml.etree import ElementTree
from unittest import mock
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import cache_overlay as co  # noqa: E402

co.HOST = "mac"  # the Mac's lists, on whatever machine this runs; the Linux list has its own test
import gamefiles  # noqa: E402

# The archives here are made up, and so are their key and IV: the game's own are read from a game (psarc_key.py).
TEST_KEY = ("00112233445566778899AABBCCDDEEFF" * 2, "0F1E2D3C4B5A69788796A5B4C3D2E1F0")
co.psarc_key.use(*TEST_KEY)

# Made-up menu files with the shape of the game's (tabs, CRLF, the game's loose JSON).
STARTUP = """{ "Static" : { "UI" : { "Menus" : { "Entries" :
{
\t"TitleScreen" :
\t{
\t\t"View" : { "Definition" : { "Buttons" : { "pressstart": { "ID" : "pressstart", "SortOrder" : 0 }, } } }
\t},
\t"InputSelect" :
\t{
\t\t"View" :
\t\t{
\t\t\t"Definition" :
\t\t\t{
\t\t\t\t"Images":
\t\t\t\t{
\t\t\t\t\t"realtone":
\t\t\t\t\t{
\t\t\t\t\t\t"ID": "realtone",
\t\t\t\t\t\t"File": "InputMode_RealToneCable.png"
\t\t\t\t\t},
\t\t\t\t\t"microphone":
\t\t\t\t\t{
\t\t\t\t\t\t"ID": "microphone",
\t\t\t\t\t\t"File": "InputMode_Microphone.png"
\t\t\t\t\t}
\t\t\t\t},
\t\t\t\t"Buttons" :
\t\t\t\t{
\t\t\t\t\t"realtone":
\t\t\t\t\t{
\t\t\t\t\t\t"ID" : "realtone",
\t\t\t\t\t\t"Label" : "$[37286]REAL TONE CABLE",
\t\t\t\t\t\t"States" : { "Default" : true },
\t\t\t\t\t\t"SortOrder" : 0
\t\t\t\t\t},

\t\t\t\t\t"microphone":
\t\t\t\t\t{
\t\t\t\t\t\t"ID" : "microphone",
\t\t\t\t\t\t"SortOrder" : 1
\t\t\t\t\t},
\t\t\t\t\t"disconnected":
\t\t\t\t\t{
\t\t\t\t\t\t"ID" : "disconnected",
\t\t\t\t\t\t"SortOrder" : 2
\t\t\t\t\t}
\t\t\t\t}
\t\t\t}
\t\t}
\t}
}
}}}}
""".replace("\n", "\r\n")

MISSION = """{
\t"inputMode":
\t{
\t\t"ID": "inputMode",
\t\t"AcceptedValues":
\t\t{
\t\t\t"0": "$[1]NORMAL",
\t\t\t"1": "$[2]MICROPHONE",
\t\t\t"2": "$[3]DISCONNECTED"
\t\t}
\t},
\t"other": { "AcceptedValues": { "0": "x" } }
}
""".replace("\n", "\r\n")


MAIN = """{ "Static" : { "UI" : { "Menus" : { "Entries" :
{
\t"MainMenu" :
\t{
\t\t"View" : { "ItemTemplate": { "SortOrder" : 1, "Label" : "#" }, "Definition" :
\t\t{
\t\t\t"Buttons" :
\t\t\t{
\t\t\t\t"learnasong":
\t\t\t\t{
\t\t\t\t\t"ID" : "learnasong",
\t\t\t\t\t"Label" : "$[22956]LEARN A SONG",
\t\t\t\t\t"SortOrder" : 0,
\t\t\t\t\t"OnSelect" : { "id" : "ChangeMenu", "StageId" :"LearnASong_Songs" }
\t\t\t\t},
\t\t\t\t"sessionmode":
\t\t\t\t{
\t\t\t\t\t"ID": "sessionmode",
\t\t\t\t\t"SortOrder" : 1,
\t\t\t\t\t"Label" : "$[22957]SESSION MODE \xe9"
\t\t\t\t},
\t\t\t\t"tonedesigner":
\t\t\t\t{
\t\t\t\t\t"ID": "tonedesigner",
\t\t\t\t\t"SortOrder" : 2,
\t\t\t\t\t"Label" : "$[22949]TONE DESIGNER"
\t\t\t\t},
\t\t\t\t"shop":
\t\t\t\t{
\t\t\t\t\t"ID": "shop",
\t\t\t\t\t"Component" : "RSButton",
\t\t\t\t\t"SortOrder" : 3,
\t\t\t\t\t"Label" : "$[22952]SHOP",
\t\t\t\t\t"OnSelect" :
\t\t\t\t\t{
\t\t\t\t\t\t"id" : "ChangeMenu",
\t\t\t\t\t\t"StageId" :"Shop"
\t\t\t\t\t}
\t\t\t\t},
\t\t\t\t"uplay":
\t\t\t\t{
\t\t\t\t\t"ID": "uplay",
\t\t\t\t\t"SortOrder" : 4,
\t\t\t\t\t"Label" : "$[22953]UPLAY",
\t\t\t\t\t"OnSelect" : { "id" : "Uplay" }
\t\t\t\t}
\t\t\t},
\t\t\t"Help" : { "helpshop": { "ID": "helpshop", "SortOrder" : 2, "Label" : "$[-1]helpSHOP" } }
\t\t} }
\t}
}
""".replace("\n", "\r\n")

# The shape of the game's table: id, then the languages; a comma in a text is {C}.
NOTICES = ("5857,Invite a Friend,,,,,\u30d5,,\r\n"
           "36675,You must enable Steam Community In-Game to access the Shop.,Pour acc\u00e9der{C} oui,Debes,Devi,Du,"
           "\u30b7,You must enable Steam Community In-Game to access the Shop.,\r\n"
           "36676,Your audio input device is not properly configured.,Ton,Tu,La,Dein,\u30aa,,\r\n")


# The shape of the options menu's definition: Adv Display Settings' buttons among the other menus'.
OPTIONS = """{
	"DisplaySettings" :
	{
		"View" : { "Definition" : { "Buttons": { "subtitles": { "ID": "subtitles" } } } }
	},
	"AdvancedDisplaySettings" :
	{
		"View" :
		{
			"Definition" :
			{
				"Title": "$[36632]VISUAL QUALITY SETTINGS",
				"Buttons":
				{
					"visualQuality":
					{
						"ID": "visualQuality",
						"SortOrder" : 0,
						"Component": "RSButton"
					}
				}
			}
		}
	}
}
""".replace("\n", "\r\n")


def _num(v):
    return co._wnum(v)


def make_7z(files, coder="lzma1"):
    """A 7z archive like the game's own (one file per folder, plain header) of FILES [(name, bytes)]. coder:
    lzma1, lzma2, or deflate (stored as it is: a coder cache_overlay doesn't read)."""
    packs, folders = [], []
    for _, data in files:
        if coder == "lzma1":
            p, props = co._lzma1(data)
            folders.append((b"\x03\x01\x01", props, len(data)))
        elif coder == "deflate":
            p = data
            folders.append((b"\x04\x01\x08", b"", len(data)))
        else:
            p = lzma.compress(data, lzma.FORMAT_RAW, filters=[{"id": lzma.FILTER_LZMA2, "dict_size": 1 << 20}])
            folders.append((b"\x21", b"\x10", len(data)))
        packs.append(p)
    h = bytearray(b"\x01\x04\x06" + _num(0) + _num(len(packs)) + b"\x09")
    for p in packs:
        h += _num(len(p))
    h += b"\x00\x07\x0b" + _num(len(folders)) + b"\x00"
    for cid, props, _ in folders:
        h += b"\x01" + bytes([len(cid) | 0x20]) + cid + _num(len(props)) + props
    h += b"\x0c" + b"".join(_num(n) for _, _, n in folders) + b"\x00\x00"
    names = b"\x00" + b"".join(n.encode("utf-16-le") + b"\x00\x00" for n, _ in files)
    h += b"\x05" + _num(len(files)) + b"\x11" + _num(len(names)) + names
    attrs = b"\x01\x00" + b"\x20\x00\x00\x00" * len(files)
    h += b"\x15" + _num(len(attrs)) + attrs + b"\x00\x00"
    body = b"".join(packs)
    start = struct.pack("<QQI", len(body), len(h), zlib.crc32(bytes(h)))
    return co.SIG + b"\x00\x04" + struct.pack("<I", zlib.crc32(start)) + start + body + bytes(h)


# A made-up song list movie with the shape of the game's: the list's script gives the scroll bar's thumb a clickable
# area, its bounds read from the thumb and its depth the thumb's own, and has an UpdateScrollBar that draws the bar
# (here: sets drawn) for a list that asks for it.
SONGS_POOL = ["ListScene", "ListSceneThumb", "xMin", "yMin", "xMax", "yMax", "mScrollBarThumb", "mScrollBarTrack",
              "depth", "getDepth", "_x", "_y", "_width", "_height", "id", "UpdateScrollBar"] + list(co.BAR_NAMES)
GET, SET, ADD = bytes([co.A_GET_MEMBER]), bytes([co.A_SET_MEMBER]), b"\x47"
# What the interpreter below runs and the overlay's own actions don't have
A_GET_VARIABLE, A_SUBTRACT, A_MULTIPLY, A_DIVIDE, A_OR, A_INIT_OBJECT = 0x1C, 0x0B, 0x0C, 0x0D, 0x11, 0x43
METHOD_FLAGS = 0x29  # preload this, suppress arguments and super: as the game's methods


def push(*values):
    """A push of registers (ints), pool strings (str) and strings (bytes)."""
    body = b""
    for v in values:
        if isinstance(v, int):
            body += bytes([co.P_REGISTER, v])
        elif isinstance(v, str):
            body += bytes([co.P_POOL, SONGS_POOL.index(v)])
        else:
            body += b"\x00" + v + b"\x00"
    return bytes([co.A_PUSH]) + struct.pack("<H", len(body)) + body


# A made-up Adv Display Settings movie with the shape of the game's: a row's label colored white, or blue with the
# focus, in a function with branches around it, after a branch over the function.
DS_POOL = ["Draw", "fontColor", "States", "Focus", "rs", "common", "Prefs", "WHITE_CLR", "BLUE_CLR_HILITE", "fontSize"]


def ds_push(*values):
    """A push of registers (ints), pool strings (str) and booleans."""
    body = b""
    for v in values:
        if isinstance(v, bool):
            body += bytes([co.P_BOOL, int(v)])
        elif isinstance(v, int):
            body += bytes([co.P_REGISTER, v])
        else:
            body += bytes([co.P_POOL, DS_POOL.index(v)])
    return bytes([co.A_PUSH]) + struct.pack("<H", len(body)) + body


def ds_color(name):
    prefs = ds_push("rs") + bytes([co.A_GET_VARIABLE]) + ds_push("common") + GET + ds_push("Prefs") + GET
    return prefs + ds_push(name) + GET


def make_display_settings(into=False):
    """The movie (into: a branch into the color's choice), and where the function's body starts in its script."""
    white, blue = ds_color("WHITE_CLR"), ds_color("BLUE_CLR_HILITE")
    choice = co._as_branch(co.A_IF, len(white) + 5) + white + co._as_branch(co.A_JUMP, len(blue)) + blue
    focus = ds_push("Focus") + GET + ds_push(True) + bytes([co.A_EQUALS2])
    row = ds_push("fontColor", 6, "States") + GET + focus + choice
    row += ds_push("fontSize", 1) + bytes([co.A_POP, co.A_POP, co.A_POP])
    after = len(row) + 5  # the forward branch's offset: past the row and the backward branch, to the body's end
    top = ds_push(1) + co._as_branch(co.A_IF, after - (len(blue) + 5 + len(ds_push("fontSize", 1)) + 3 if into else 0))
    body = top + row
    body += co._as_branch(co.A_JUMP, -(len(body) + 5))  # back to the body's start
    func = (bytes([co.A_DEFINE_FUNCTION2]) + struct.pack("<H", 12) + b"Draw\x00"
            + struct.pack("<HBHH", 0, 8, 0, len(body)))  # (no parameters, 8 registers)
    names = b"".join(n.encode() + b"\x00" for n in DS_POOL)
    head = bytes([co.A_CONSTANT_POOL]) + struct.pack("<HH", len(names) + 2, len(DS_POOL)) + names
    script = head + ds_push(1) + co._as_branch(co.A_IF, len(func) + len(body)) + func + body + b"\x00"
    tags = b""
    for code, data in ((co.DO_INIT_ACTION, b"\x01\x00\x00"), (co.DO_INIT_ACTION, b"\x02\x00" + script), (0, b"")):
        tags += struct.pack("<HI", (code << 6) | 0x3F, len(data)) + data if len(data) >= 0x3F else \
            struct.pack("<H", (code << 6) | len(data)) + data
    frame = b"\x00" + struct.pack("<HH", 24 << 8, 1)
    return b"GFX\x08" + struct.pack("<I", 8 + len(frame) + len(tags)) + frame + tags


# A made-up mixer movie: what its list does for a row's y (row r5, as the game's), in a class's script
MX_POOL = ["MixerScene", "yPos", "MIXER_ENTRY_STARTPOS_Y", "mEntryHeight", "mSortedData", "length"]


def make_mixer(pool=MX_POOL):
    row = co._as_asm(pool, [("push", "yPos", ("r", 1), "MIXER_ENTRY_STARTPOS_Y"), co.A_GET_MEMBER,
                            ("push", ("r", 5), ("r", 1), "mEntryHeight"), co.A_GET_MEMBER, A_MULTIPLY, co.A_ADD2])
    names = b"".join(n.encode() + b"\x00" for n in pool)
    script = (bytes([co.A_CONSTANT_POOL]) + struct.pack("<HH", len(names) + 2, len(pool)) + names
              + co._as_asm(pool, [("push", True), ("if", "row"), ("push", "length"), co.A_POP, ("label", "row")])
              + row + b"\x00")
    return one_script(script)


def one_script(script):
    """A movie of one class's script."""
    data = b"\x02\x00" + script
    frame = b"\x00" + struct.pack("<HH", 24 << 8, 1)
    tags = struct.pack("<HI", (co.DO_INIT_ACTION << 6) | 0x3F, len(data)) + data + b"\x00\x00"
    return b"GFX\x08" + struct.pack("<I", 8 + len(frame) + len(tags)) + frame + tags


# A made-up Multiplayer menu's movie: a button (r4) becomes an entry (r3) with its label, and the demo's colour
MM_POOL = ["MPMainScene", "mDataObj", "IsE3MainMenu", "label", "Label", "fontColor", "rs", "common", "Prefs",
           "GREY_CLR", "sessionmode"]


def make_multiplayer(pool=MM_POOL):
    get = co.A_GET_MEMBER
    body = co._as_asm(pool, [
        ("push", "label", ("r", 4), "Label"), get, ("push", 1), A_INIT_OBJECT, ("store", 3), co.A_POP,
        ("push", ("r", 1), "mDataObj"), get, ("push", "IsE3MainMenu"), get, co.A_NOT, ("if", "drawn"),
        ("push", ("r", 2), "sessionmode"), co.A_EQUALS2, co.A_NOT, co.A_NOT, ("if", "drawn"),
        ("push", ("r", 3), "fontColor", "rs"), co.A_GET_VARIABLE, ("push", "common"), get, ("push", "Prefs"), get,
        ("push", "GREY_CLR"), get, co.A_SET_MEMBER, ("label", "drawn")])
    names = b"".join(n.encode() + b"\x00" for n in pool)
    return one_script(bytes([co.A_CONSTANT_POOL]) + struct.pack("<HH", len(names) + 2, len(pool)) + names + body
                      + b"\x00")


# A made-up notices' movie: a clip for the data in r2, which then gets it, in a frame's script
NT_POOL = ["attachMovie", "mNotifications", "ID", "Style", "Init"]


def make_notifications(pool=NT_POOL):
    get = co.A_GET_MEMBER
    body = co._as_asm(pool, [
        ("push", None), ("if", "made"), ("push", "mNotifications"), co.A_GET_VARIABLE, ("push", ("r", 2), "ID"), get,
        ("push", 0, "depth", "clip", ("r", 2), "Style"), get, ("push", 4, ("r", 1), "attachMovie"), co.A_CALL_METHOD,
        co.A_SET_MEMBER, ("push", ("r", 2), 1, "mNotifications"), co.A_GET_VARIABLE, ("push", ("r", 2), "ID"), get, get,
        ("push", "Init"), co.A_CALL_METHOD, co.A_POP, ("label", "made")])
    names = b"".join(n.encode() + b"\x00" for n in pool)
    script = bytes([co.A_CONSTANT_POOL]) + struct.pack("<HH", len(names) + 2, len(pool)) + names + body + b"\x00"
    frame = b"\x00" + struct.pack("<HH", 24 << 8, 1)
    tags = struct.pack("<HI", (co.DO_ACTION << 6) | 0x3F, len(script)) + script + b"\x00\x00"
    return b"GFX\x08" + struct.pack("<I", 8 + len(frame) + len(tags)) + frame + tags


# A made-up pause menu's movie: InitOthers, with a small tuner for the data it has, the first above a second
PM_POOL = ["PauseMenu", "InitOthers", "mDataObj", "AttachMovie", "getNextHighestDepth", "Init", "ID", "_x", "_y",
           "_xscale", "_yscale", "ChromaticTuner", "ChromaticTunerP2", "mChromaticTuner", "mChromaticTunerP2",
           "chromaticTunerMC", "chromaticTunerP2MC"]


def make_pause(pool=PM_POOL):
    this, get, put = ("r", 1), co.A_GET_MEMBER, co.A_SET_MEMBER

    def tuner(data, clip, name):
        return [("push", this, clip, "_x", 72, "_y", 665, 2), A_INIT_OBJECT, ("push", 0, this, "getNextHighestDepth"),
                co.A_CALL_METHOD, ("push", name, "ChromaticTuner", 4, this, "AttachMovie"), co.A_CALL_METHOD, put,
                ("push", this, clip), get, ("push", "_xscale", 22), put,
                ("push", this, clip), get, ("push", "_yscale", 22), put,
                ("push", this, "mDataObj"), get, ("push", data), get, ("push", "ID", data), put,
                ("push", this, "mDataObj"), get, ("push", data), get, ("push", 1, this, clip), get, ("push", "Init"),
                co.A_CALL_METHOD, co.A_POP]
    body = co._as_asm(pool, [("push", ("r", 2), "InitOthers"), ("function", 4, (
        tuner("ChromaticTuner", "mChromaticTuner", "chromaticTunerMC")
        + [("push", this, "mDataObj"), get, ("push", "ChromaticTunerP2"), get, ("push", None), co.A_EQUALS2,
           ("if", "one")]
        + tuner("ChromaticTunerP2", "mChromaticTunerP2", "chromaticTunerP2MC")
        + [("push", this, "mChromaticTuner"), get, ("push", "_y", this, "mChromaticTuner"), get, ("push", "_y"), get,
           ("push", 60), A_SUBTRACT, put, ("label", "one")])), put])
    names = b"".join(n.encode() + b"\x00" for n in pool)
    return one_script(bytes([co.A_CONSTANT_POOL]) + struct.pack("<HH", len(names) + 2, len(pool)) + names + body
                      + b"\x00")


# A made-up tuner's movie: TunerScene's script, with the names it has and its lines' IDs, and no UpdateTextFields
TS_POOL = ["TunerScene", "InitTextFields", "CreateText", "mTextFields", "mDataObj", "TextFields", "CLASS_NAME", "rs",
           "views", "tuner", "prototype"]


def make_tuner(pool=TS_POOL):
    body = co._as_asm(pool, [("push", "P1Tuning", "P2Tuning"), co.A_POP, co.A_POP])
    names = b"".join(n.encode() + b"\x00" for n in pool)
    return one_script(bytes([co.A_CONSTANT_POOL]) + struct.pack("<HH", len(names) + 2, len(pool)) + names + body
                      + b"\x00")


# A made-up panel of names' movie: BibDialog's script, with the names it has; its methods are the test's
BD_POOL = ["BibDialog", "UpdatePathIndicators", "AdjustPathIndicatorLayouts", "OnUpdate_TransitionOut", "mImages",
           "mTextFields", "_x", "_y", "PLAYER_1_PATH_ID", "PLAYER_2_PATH_ID", "PLAYER_1_NAME_ID", "PLAYER_2_NAME_ID",
           "mPlayer1Path", "mPlayer2Path", "mPlayer1InputMode", "mPlayer2InputMode", "Player1Name", "Player1Path",
           "Player1InputMode", "Player2Name", "Player2Path", "Player2InputMode", "rs", "controls", "prototype"]


def make_names(pool=BD_POOL):
    body = co._as_asm(pool, [("push", "PATH_INDICATORS_X"), co.A_POP])
    names = b"".join(n.encode() + b"\x00" for n in pool)
    return one_script(bytes([co.A_CONSTANT_POOL]) + struct.pack("<HH", len(names) + 2, len(pool)) + names + body
                      + b"\x00")


class AS2:
    """Enough of ActionScript 2 to run the overlay's own actions: objects are dicts (a missing member undefined, None),
    a native method a Python function of (this, *args), a script's method its body run with this in r1."""

    def __init__(self, pool, variables):
        self.pool, self.variables = pool, variables

    def call(self, fn, this, args):
        if fn is None:  # (a method of nothing: undefined)
            return None
        if callable(fn):
            return fn(this, *args)
        code, start, end, registers, *params = fn
        regs = [None, this] + [None] * (registers - 2)
        for reg, value in zip(params[0] if params else (), args):
            regs[reg] = value
        return self.run(code, start, regs, end)

    def member(self, obj, name):
        if isinstance(obj, list):
            return len(obj) if name == "length" else obj[int(name)]
        while obj is not None:
            if name in obj:
                return obj[name]
            obj = obj.get("__proto__")
        return None

    def run(self, code, start=0, regs=None, end=None):
        stack, regs, at, end = [], regs or [None] * 4, start, len(code) if end is None else end
        while at < end:
            op = code[at]
            size = struct.unpack_from("<H", code, at + 1)[0] if op >= 0x80 else 0
            body = at + (3 if op >= 0x80 else 1)
            at = body + size
            if op == co.A_PUSH:
                i = body
                while i < body + size:
                    kind = code[i]
                    if kind == co.P_STRING:
                        j = code.index(b"\x00", i + 1)
                        stack.append(code[i + 1:j].decode())
                        i = j + 1
                        continue
                    value = {co.P_POOL: lambda: self.pool[code[i + 1]], co.P_REGISTER: lambda: regs[code[i + 1]],
                             co.P_BOOL: lambda: bool(code[i + 1]), co.P_UNDEFINED: lambda: None,
                             co.P_INT: lambda: struct.unpack_from("<i", code, i + 1)[0]}[kind]()
                    stack.append(value)
                    i += 1 + co.P_SIZES[kind]
            elif op == co.A_DEFINE_FUNCTION2:
                i = code.index(b"\x00", body) + 1  # (after the name: the parameters' count, the registers, flags)
                count, registers = struct.unpack_from("<HB", code, i)
                params, i = [], i + 5
                for _ in range(count):
                    params.append(code[i])
                    i = code.index(b"\x00", i + 1) + 1
                length = struct.unpack_from("<H", code, at - 2)[0]
                stack.append((code, at, at + length, registers, params))
                at += length
            elif op in (co.A_IF, co.A_JUMP):
                if op == co.A_JUMP or stack.pop():
                    at += struct.unpack_from("<h", code, body)[0]
            elif op == co.A_STORE_REGISTER:
                regs[code[body]] = stack[-1]
            elif op == 0:
                break
            elif op == A_GET_VARIABLE:
                stack.append(self.variables[stack.pop()])
            elif op == co.A_GET_MEMBER:
                name = stack.pop()
                stack.append(self.member(stack.pop(), name))
            elif op == co.A_SET_MEMBER:
                value, name, obj = stack.pop(), stack.pop(), stack.pop()
                if obj is not None:  # (a member of nothing is set nowhere)
                    obj[name] = value
            elif op == co.A_CALL_METHOD:
                name, obj, n = stack.pop(), stack.pop(), stack.pop()
                args = [stack.pop() for _ in range(n)]
                stack.append(self.call(self.member(obj, name), obj, args))
            elif op == co.A_POP:
                stack.pop()
            elif op == co.A_NOT:
                stack.append(not stack.pop())
            elif op == A_INIT_OBJECT:
                pairs = [(stack.pop(), stack.pop()) for _ in range(stack.pop())]
                stack.append({name: value for value, name in pairs})
            else:
                b, a = stack.pop(), stack.pop()
                stack.append({co.A_ADD2: lambda: a + b, A_SUBTRACT: lambda: a - b, A_MULTIPLY: lambda: a * b,
                              A_DIVIDE: lambda: a / b, co.A_LESS2: lambda: a < b, co.A_EQUALS2: lambda: a == b,
                              A_OR: lambda: bool(a or b)}[op]())
        return stack[-1] if stack else None


def native(name):
    """A whole number menu_options.h names (an enum's NAME = N), which drags the bar beside SettingsScene's panel."""
    with open(os.path.join(os.path.dirname(os.path.abspath(co.__file__)), "..", "ws7", "recomp", "overrides", "mods",
                           "menu_options.h")) as f:
        return int(re.search(r"\b%s = (\d+)" % name, f.read()).group(1))


def as_constants(script):
    """{NAME: n} of a script's pushes of a register, a pool name and a whole number, as a class sets its constants
    (r.NAME = n), the first push of each NAME."""
    pool, out = co._as_pool(script) or [], {}
    for _, op, body, stop in co._as_actions(script):
        if op != co.A_PUSH or script[body] != co.P_REGISTER or script[body + 2] != co.P_POOL:
            continue
        name, kind = pool[script[body + 3]], script[body + 4] if body + 4 < stop else None
        if kind == co.P_INT:
            out.setdefault(name, struct.unpack_from("<i", script, body + 5)[0])
        elif kind == co.P_DOUBLE:  # (the high half first)
            out.setdefault(name, struct.unpack("<d", script[body + 9:body + 13] + script[body + 5:body + 9])[0])
    return out


def settings_scene(rows, focus, entry_y=100, height=50, description=150):
    """A SettingsScene as the game's lays out ROWS (the one at FOCUS with its description), and what it was asked."""
    calls, drawn = [], []

    def populate(this):  # the game's PopulateButtons: rows from mEntryInitialPosY, the description's height after one
        calls.append(this["mEntryInitialPosY"])
        this["mEntryHeight"] = height
        this["mEntryCurrentPosY"] = this["mEntryInitialPosY"] + (description if focus is not None else 0)
    proto = {"PopulateButtons": populate}
    cls = {"prototype": proto, "BACKGROUND_X": 70, "BACKGROUND_Y": 40, "BACKGROUND_WIDTH": 600,
           "BACKGROUND_HEIGHT": 640}
    buttons = {"b%d" % i: {"States": {"Focus": i == focus}} for i in range(rows)}
    clips = {k: {} for k in buttons}

    def attach(this, linkage, name, depth):  # (what was attached, in DRAWN)
        drawn.append((linkage, name, depth))
        return {"linkage": linkage}
    scene = {"__proto__": proto, "mEntryInitialPosY": entry_y, "mSortedData": [{"objId": k} for k in buttons],
             "mDataObj": {"Buttons": buttons}, "mButtons": clips, "getNextHighestDepth": lambda this: 7 + len(drawn),
             "attachMovie": attach}
    variables = {"rs": {"views": {"optionsmenu": {"controls": {"SettingsScene": cls}}}}}
    return scene, proto, variables, calls, drawn


def method(body, registers, params=()):
    """A method of a class's script with BODY, and PARAMS: (its register, its name) each."""
    head = (b"\x00" + struct.pack("<HBH", len(params), registers, METHOD_FLAGS)
            + b"".join(bytes([r]) + n + b"\x00" for r, n in params) + struct.pack("<H", len(body)))
    return bytes([co.A_DEFINE_FUNCTION2]) + struct.pack("<H", len(head)) + head + body


def make_songs_list(edited=False, pool=SONGS_POOL, bar=True, registers=10, more=b"", params=(), barred=None):
    """The movie (edited: as the overlay has it), with the script of a sprite before the list's; bar: the list's script
    has UpdateScrollBar, with REGISTERS and PARAMS, and MORE actions after it draws the bar. barred: whether the edited
    one has the bar's actions too (None: when nothing takes r9 from them)."""
    names = b"".join(n.encode() + b"\x00" for n in pool)
    part = "mScrollBarTrack" if edited else "mScrollBarThumb"
    thumb = push(1, part) + GET
    script = (bytes([co.A_CONSTANT_POOL]) + struct.pack("<HH", len(names) + 2, len(pool)) + names
              + push(b"a string", 4, "xMin", 1, part) + GET + push("_x") + GET + SET
              + push(4, "yMin") + thumb + push("_y") + GET + SET
              + push(4, "xMax") + thumb + push("_x") + GET + thumb + push("_width") + GET + ADD + SET
              + push(4, "yMax") + thumb + push("_y") + GET + thumb + push("_height") + GET + ADD + SET
              + push(4, "id", "ListSceneThumb") + SET
              + co._thumb_depth(SONGS_POOL, edited))
    if bar:
        draw = co._as_asm(pool, [("push", ("r", 1), "mShowScrollBar"), co.A_GET_MEMBER, co.A_NOT, ("if", "end"),
                                 ("push", ("r", 1), "drawn", True), co.A_SET_MEMBER, ("label", "end")])
        if barred is None:
            barred = registers > co.BAR_REGISTER and not more and not params
        shown = co._bar_shown(pool) if edited and barred else b""
        script += push(2, "UpdateScrollBar") + method(shown + draw + more, registers, params) + SET
    tags = b""
    for code, body in ((co.DO_INIT_ACTION, b"\x01\x00\x00"), (co.DO_INIT_ACTION, b"\x02\x00" + script), (1, b""),
                       (0, b"")):
        tags += struct.pack("<HI", (code << 6) | 0x3F, len(body)) + body if len(body) >= 0x3F else \
            struct.pack("<H", (code << 6) | len(body)) + body
    head = b"\x00" + struct.pack("<HH", 24 << 8, 1)  # an empty frame size, the rate and the frame count
    return b"GFX\x08" + struct.pack("<I", 8 + len(head) + len(tags)) + head + tags


def make_cache(path, startup=STARTUP, mission=MISSION, coder="lzma1", main=MAIN, notices=NOTICES, songs_list=None,
               songs_7z=None, options=OPTIONS, more=()):
    a = make_7z([("jsonloadlist.txt", b"list"), ("manifests/other.json", b"{}")], coder)
    n = make_7z([("localization/maingame.csv", notices.encode()), ("sparkactionmap.actionmap", b"m")], coder)
    b = make_7z([("manifests/ui_menu_pillar_main.database.json", main.encode("latin-1")),  # not UTF-8, as the game's
                 ("manifests/ui_menu_pillar_mission.database.json", mission.encode()),
                 ("manifests/ui_menu_pillar_startup.database.json", startup.encode()),
                 ("manifests/ui_menu_pillar_options.database.json", options.encode()),
                 ("manifests/zz.json", b"z" * 70000)] + list(more), coder)
    archives = [("cache0.7z", a), ("cache4.7z", n), ("cache7.7z", b)]
    if songs_list is not None:
        songs_7z = make_7z([("gfxassets/views/las_songslist.gfx", songs_list), ("gfxassets/views/other.gfx", b"GFX")],
                           coder)
    if songs_7z is not None:  # (the song list's archive as it is)
        archives.append(("cache8.7z", songs_7z))
    with open(path, "wb") as f:
        f.write(co.write_psarc(archives))


class Edits(unittest.TestCase):
    def test_startup(self):
        out = co.edit_startup(STARTUP)
        self.assertIn('"othercable"', out)
        self.assertIn('"Label": "DIRECT CONNECT"', out)
        self.assertIn('"File": "InputMode_DirectConnect.png"', out)
        # the new button sorts right after the real tone cable, the others move down one
        orders = {k: int(v) for k, v in __import__("re").findall(
            r'"ID" : "(\w+)",[^{}]*?"SortOrder" : (\d+)', out)}
        self.assertEqual(orders, {"pressstart": 0, "microphone": 2, "disconnected": 3})
        self.assertIn('"ID": "othercable"', out)
        self.assertRegex(out, r'"ID": "othercable",\r\n[^}]*"SortOrder": 1')
        self.assertNotIn("\n\t", out.replace("\r\n", ""))  # CRLF kept
        self.assertIsNone(co.edit_startup(out))  # already there: unchanged

    def test_mission(self):
        out = co.edit_mission(MISSION)
        self.assertIn('"2": "$[3]DISCONNECTED",\r\n\t\t\t"3": "DIRECT CONNECT"\r\n', out)
        self.assertEqual(out.count('"3"'), 1)
        self.assertIsNone(co.edit_mission(out))

    def test_mission_trailing_comma_and_modded(self):
        t = MISSION.replace('"$[3]DISCONNECTED"', '"$[3]DISCONNECTED",')
        self.assertNotIn(",,", co.edit_mission(t))
        modded = MISSION.replace('"$[3]DISCONNECTED"', '"$[3]DISCONNECTED"\r\n\t\t\t"3": "DIRECT CONNECT"')
        self.assertIsNone(co.edit_mission(modded))  # the RSMods edit (no comma) counts as there

    def test_main(self):
        out = co.edit_main(MAIN)
        orders = {k: int(v) for k, v in __import__("re").findall(
            r'"ID"\s*: "(\w+)",(?:[^{}]*?)"SortOrder" : (\d+)', out)}
        self.assertEqual(orders, {"learnasong": 0, "shop": 1, "sessionmode": 2, "tonedesigner": 3, "uplay": 4,
                                  "helpshop": 2})  # the help list is left alone
        self.assertIn('"Label" : "ENUMERATE"', out)
        self.assertNotIn('SHOP"', out.replace('helpSHOP"', ""))
        self.assertRegex(out, r'"ID": "shop",[^}]*"id" : "ChangeMenu",\r\n\t+"StageId" :"Shop"')  # OnSelect kept
        self.assertIn('"ItemTemplate": { "SortOrder" : 1,', out)  # outside the Buttons
        self.assertEqual(len(co.edit_enumerate(MAIN)), len(MAIN) + len("ENUMERATE") - len("$[22952]SHOP"))  # the label and orders only
        self.assertIsNone(co.edit_main(out))

    def test_exit_game(self):
        out = co.edit_main(MAIN)
        self.assertRegex(out, r'"ID": "uplay",[^}]*"Label" : "\$\[19651\]EXIT GAME",[^}]*"id" : "ExitGame"')
        self.assertNotIn("UPLAY", out)
        self.assertNotIn('"Uplay"', out)
        self.assertEqual(len(co.edit_exit(MAIN)),
                         len(MAIN) + len(co.EXIT_LABEL) - len("$[22953]UPLAY") + len("ExitGame") - len("Uplay"))

    def test_exit_game_modded(self):
        modded = MAIN.replace('"$[22953]UPLAY"', '"$[19651]EXIT GAME"').replace('"id" : "Uplay"', '"id" : "ExitGame"')
        self.assertIsNone(co.edit_exit(modded))  # the RSMods edit counts as there
        self.assertIsNotNone(co.edit_enumerate(modded))  # and the rest of the file is still done
        self.assertIsNotNone(co.edit_main(modded))

    def test_main_modded(self):
        modded = MAIN.replace('"$[22952]SHOP"', '"ENUMERATE"')
        self.assertIsNone(co.edit_enumerate(modded))  # the RSMods edit counts as there

    def test_multiplayer_notice(self):
        table = NOTICES + "37359,Player 2 must use the cable.,Le joueur 2,,Der Spieler,,,,\r\n"
        rows = co.edit_notice(table).split("\r\n")
        self.assertEqual(rows[-2].split(","), ["37359", co.MULTIPLAYER, co.MULTIPLAYER, "", co.MULTIPLAYER, "", "", "", ""])
        self.assertNotIn(",", co.MULTIPLAYER)
        self.assertIsNone(co.edit_notice(co.edit_notice(table)))
        co._notice_more = True  # an overlay for players 3 and 4: Player 1 may be Disconnected, and INPUT is on the options
        try:
            rows = co.edit_notice(table).split("\r\n")
        finally:
            co._notice_more = False
        self.assertEqual(rows[-2].split(",")[1], co.MULTIPLAYER_MORE)
        self.assertNotIn(",", co.MULTIPLAYER_MORE)
        self.assertNotIn("Disconnected", co.MULTIPLAYER_MORE)

    def test_options(self):
        out = co.edit_options(OPTIONS)
        i = out.index('"AdvancedDisplaySettings"')
        for bid, lrow, label, drow, desc, order in co.MENU_OPTIONS:  # in its Buttons, before the game's own, its fields
            j = out.index('"%s":' % bid)
            self.assertTrue(i < j < out.index('"visualQuality":', i))
            self.assertIn('"ID": "%s"' % bid, out)
            self.assertIn('"Label": "$[%s]%s"' % (lrow, label), out)
            self.assertIn('"Description" : "$[%s]%s"' % (drow, desc.replace("{C}", ",")), out)
            self.assertIn('"SortOrder" : %d' % order, out)
        self.assertNotIn("\r\r", out)
        self.assertEqual(out.count("\n"), out.count("\r\n"))  # the file's own line ends
        self.assertEqual(out.index('"subtitles"'), OPTIONS.index('"subtitles"'))  # another menu's left as it is
        self.assertIsNone(co.edit_options(out))
        self.assertIsNone(co.edit_options('{ "PlaySettings" : {} }'))

    def test_bar_matches_the_native_drag(self):
        """menu_options.h drags the bar the overlay puts beside SettingsScene's panel: the same numbers."""
        self.assertEqual((native("BAR_GAP"), native("THUMB_LEAST")), (co.SETTINGS_BAR_GAP, co.THUMB_LEAST))
        # SettingsScene's own BACKGROUND_X, _Y, _WIDTH and 720 less twice _Y, as the test's scene has them
        scene, proto, variables, _, _ = settings_scene(1, 0)
        cls = variables["rs"]["views"]["optionsmenu"]["controls"]["SettingsScene"]
        self.assertEqual((native("PANEL_X"), native("PANEL_Y"), native("PANEL_W"), native("PANEL_H")),
                         (cls["BACKGROUND_X"], cls["BACKGROUND_Y"], cls["BACKGROUND_WIDTH"], cls["BACKGROUND_HEIGHT"]))

    def test_options_match_the_native_table(self):
        """The buttons are the ones menu_options_common.c gives a control to, in its order."""
        with open(os.path.join(os.path.dirname(os.path.abspath(co.__file__)), "..", "ws7", "recomp", "overrides",
                               "mods", "menu_options_common.c")) as f:
            src = f.read()
        table = src[src.index("rs_menu_option rs_menu_opts[] = {"):]
        ids = re.findall(r'^\s*\{"(rs\w+)",', table[:table.index("};")], re.M)
        linux = re.findall(r'^#ifdef __linux__.*?^\s*\{"(rs\w+)",.*?^#endif', table[:table.index("};")], re.M | re.S)
        self.assertEqual(linux, [co.LINUX_HDR[0]])  # Linux's own row, in COLOR's place there
        self.assertEqual([i for i in ids if i not in linux], [o[0] for o in co.MENU_OPTIONS])
        mac_only = re.findall(r'^\s*\{"(rs\w+)",.*, 1\},$', table[:table.index("};")], re.M)
        self.assertEqual(tuple(mac_only), co.MAC_ONLY_OPTIONS)  # Learn & Play's list leaves the same out
        self.assertEqual(len({o[1] for o in co.MENU_OPTIONS} | {o[3] for o in co.MENU_OPTIONS}),
                         2 * len(co.MENU_OPTIONS))  # every row its own

    def test_text_rows(self):
        out = co.edit_maingame(NOTICES)
        rows = out.split("\r\n")
        for _, lrow, label, drow, desc, _ in co.MENU_OPTIONS:
            for row, text in ((lrow, label), (drow, desc)):
                r = [x for x in rows if x.startswith(row + ",")]
                self.assertEqual(len(r), 1)
                self.assertEqual(r[0].split(","), [row] + [text] * 7 + [""])
            self.assertGreater(int(lrow), 37382)  # after the game's own rows
        self.assertTrue(out.endswith("\r\n"))
        self.assertIsNone(co.edit_maingame(out))
        self.assertEqual(co.edit_text_rows(co.edit_text_rows(NOTICES)), None)

    def test_notice(self):
        out = co.edit_notice(NOTICES)
        rows = out.split("\r\n")
        self.assertEqual(rows[1].split(","), ["36675"] + [co.NOTICE] * 7 + [""])
        self.assertEqual([rows[0], rows[2]], [NOTICES.split("\r\n")[0], NOTICES.split("\r\n")[2]])
        self.assertNotIn(",", co.NOTICE)
        self.assertIsNone(co.edit_notice(out))

    def test_not_the_expected_files(self):
        self.assertIsNone(co.edit_startup('{"x": 1}'))
        self.assertIsNone(co.edit_mission('{"x": 1}'))
        self.assertIsNone(co.edit_main('{"x": 1}'))
        self.assertIsNone(co.edit_exit('{"x": 1}'))
        self.assertIsNone(co.edit_notice('1,x,y\r\n'))


class SongsList(unittest.TestCase):
    def test_edit(self):
        out = co.edit_songs_list(make_songs_list())
        self.assertEqual(out, make_songs_list(edited=True))  # the thumb's area the track's, on top; a bar for each list
        self.assertIsNone(co.edit_songs_list(out))
        self.assertIsNone(co.edit_file(co.SONGS_LIST, out))

    def test_edit_without_the_bar(self):  # no UpdateScrollBar, or no register it may take: the thumb's edit alone
        r9 = co.BAR_REGISTER
        store = bytes([co.A_STORE_REGISTER]) + struct.pack("<HB", 1, r9) + bytes([co.A_POP])
        for kw in ({"bar": False}, {"registers": r9}, {"more": push(r9) + bytes([co.A_POP])},
                   {"more": push(b"x") + store}, {"params": [(r9, b"a")]}):
            self.assertEqual(co.edit_songs_list(make_songs_list(**kw)), make_songs_list(edited=True, **kw), kw)
        # registers other than r9 used: the bar too
        kw = {"more": push(3, 8) + bytes([co.A_POP, co.A_POP]), "params": [(2, b"a")]}
        self.assertEqual(co.edit_songs_list(make_songs_list(**kw)), make_songs_list(edited=True, barred=True, **kw))

    def test_bar_edit_failing(self):  # however the bar's edit fails, the thumb's stays
        for error in (co.Unsupported, struct.error, ValueError, IndexError):
            with mock.patch.object(co, "_edit_bar_shown", side_effect=error("x")):
                self.assertEqual(co.edit_songs_list(make_songs_list()), make_songs_list(edited=True, barred=False))

    def bar(self, **this):
        """THIS (a list's own members) after the edited UpdateScrollBar ran on it."""
        movie = co.edit_songs_list(make_songs_list())
        script = [movie[body + 2:end] for code, body, end in co._swf_tags(movie) if code == co.DO_INIT_ACTION][1]
        stop = [stop for _, op, _, stop in co._as_actions(script) if op == co.A_DEFINE_FUNCTION2][0]
        fn = (script, stop, stop + struct.unpack_from("<H", script, stop - 2)[0], 10)
        list_ = dict({"mShowScrollBar": False, "mScrollBarXPos": co.BAR_RIGHTMOST, "mDataObj": {"ListEntriesCount": 9},
                      "mSortedData": [{}] * 9}, **this)
        AS2(SONGS_POOL, {}).call(fn, list_, [])
        return list_

    def test_bar_for_each_list(self):
        # one that doesn't ask: its bar right of its panel, as the game's lists have theirs (a Tone Designer list)
        tone = self.bar(mTopListPanelXPos=400, mTopListPanelWidth=770)
        self.assertEqual((tone["mShowScrollBar"], tone["mScrollBarXPos"], tone["drawn"]), (True, 1172, True))
        edge = self.bar(mTopListPanelXPos=498, mTopListPanelWidth=770)  # right at the screen's edge: still one
        self.assertEqual((edge["mShowScrollBar"], edge["mScrollBarXPos"]), (True, co.BAR_RIGHTMOST))
        # past it (Load Tone's list, which keeps the class's width): none, as before
        load = self.bar(mTopListPanelXPos=381, mTopListPanelWidth=1075)
        self.assertEqual((load["mShowScrollBar"], load["mScrollBarXPos"], load.get("drawn")),
                         (False, co.BAR_RIGHTMOST, None))
        # one that asks: as it put it
        asked = self.bar(mShowScrollBar=True, mScrollBarXPos=980, mTopListPanelXPos=400, mTopListPanelWidth=770)
        self.assertEqual((asked["mScrollBarXPos"], asked["drawn"]), (980, True))

    def test_bar_counts_the_entries(self):
        self.assertEqual(self.bar(mTopListPanelXPos=208, mTopListPanelWidth=770)["mDataObj"]["ListEntriesCount"], 9)
        none = self.bar(mTopListPanelXPos=208, mTopListPanelWidth=770, mDataObj={}, mSortedData=[{}] * 3)
        self.assertEqual(none["mDataObj"]["ListEntriesCount"], 3)  # the game gave no count: the list's own

    def test_not_the_expected_file(self):
        movie = make_songs_list()
        self.assertIsNone(co.edit_songs_list(b"CFX" + movie[3:]))  # a compressed movie
        self.assertIsNone(co.edit_songs_list(movie[:40]))
        self.assertIsNone(co.edit_songs_list(b""))
        other = [n.replace("depth", "deep") for n in SONGS_POOL]  # a script with no depth for the thumb
        self.assertIsNone(co.edit_songs_list(make_songs_list(pool=other)))


class TmpDir(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="overlay-test-")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        two = mock.patch.dict(os.environ, {co.PLAYERS_ENV: "2"})  # (on by default: Players asks for them itself)
        two.start()
        self.addCleanup(two.stop)


def read(path):
    with open(path, "rb") as f:
        return f.read()


class Archives(TmpDir):

    def test_psarc_round_trip(self):
        files = [("a/b.txt", b"hello"), ("big.bin", os.urandom(200000)), ("empty", b"")]
        p = os.path.join(self.tmp, "x.psarc")
        with open(p, "wb") as f:
            f.write(co.write_psarc(files))
        ps = co.Psarc(p)
        self.assertEqual(ps.names, [n for n, _ in files])
        for n, d in files:
            self.assertEqual(ps.read(n), d)
        ps.close()

    def test_7z_read_and_rewrite(self):
        for coder in ("lzma1", "lzma2"):
            files = [("m/a.json", b"a" * 1000), ("m/b.json", b"bb"), ("m/c.json", b"c" * 100000)]
            z = co.SevenZip(make_7z(files, coder))
            self.assertEqual(z.names(), [n for n, _ in files])
            for n, d in files:
                self.assertEqual(z.read(n), d)
            out = co.rewrite_7z(make_7z(files, coder), {"m/b.json": b"new"})
            self.assertEqual(out[32 + struct.unpack("<Q", out[12:20])[0]], 0x17)  # packed header
            z2 = co.SevenZip(out)
            self.assertEqual(z2.order, z.order)
            self.assertEqual(z2.props[0x15], z.props[0x15])
            self.assertEqual([z2.read(n) for n, _ in files], [b"a" * 1000, b"new", b"c" * 100000])
            # the files not replaced keep their stored bytes
            self.assertEqual(z2.packed(0), z.packed(0))

    def test_not_a_7z(self):
        with self.assertRaises(co.Unsupported):
            co.SevenZip(b"PK\x03\x04")


class Overlay(TmpDir):
    def test_make_and_remove(self):
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        make_cache(os.path.join(game, "cache.psarc"))
        before = read(os.path.join(game, "cache.psarc"))
        names = co.make(game)
        self.assertEqual(names, ["localization/maingame.csv", "manifests/ui_menu_pillar_main.database.json",
                                 "manifests/ui_menu_pillar_mission.database.json",
                                 "manifests/ui_menu_pillar_options.database.json",
                                 "manifests/ui_menu_pillar_startup.database.json"])
        self.assertEqual(read(os.path.join(game, "cache.psarc")), before)  # never written
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        self.assertEqual(ps.names, ["cache4.7z", "cache7.7z"])  # only the archives with the changed files
        z = co.SevenZip(ps.read("cache7.7z"))
        self.assertIn("othercable", z.read("manifests/ui_menu_pillar_startup.database.json").decode())
        self.assertIn('"3": "DIRECT CONNECT"', z.read("manifests/ui_menu_pillar_mission.database.json").decode())
        main = z.read("manifests/ui_menu_pillar_main.database.json")
        self.assertIn(b'"Label" : "ENUMERATE"', main)
        self.assertIn(b"SESSION MODE \xe9", main)  # a byte that is not UTF-8 stays as it is
        self.assertEqual(z.read("manifests/zz.json"), b"z" * 70000)
        self.assertIn(co.NOTICE, co.SevenZip(ps.read("cache4.7z")).read("localization/maingame.csv").decode())
        ps.close()

        # a cache that has the entries already (a modded one): no overlay, an earlier one removed
        make_cache(os.path.join(game, "cache.psarc"), co.edit_startup(STARTUP), co.edit_mission(MISSION), "lzma2",
                   co.edit_main(MAIN), co.edit_maingame(NOTICES), options=co.edit_options(OPTIONS))
        self.assertEqual(co.make(game), [])
        self.assertFalse(os.path.exists(os.path.join(game, "Update")))

    def test_partly_modded_cache(self):
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        make_cache(os.path.join(game, "cache.psarc"), mission=co.edit_mission(MISSION), main=co.edit_main(MAIN),
                   notices=co.edit_maingame(NOTICES), options=co.edit_options(OPTIONS))
        self.assertEqual(co.make(game), ["manifests/ui_menu_pillar_startup.database.json"])

    def test_songs_list(self):
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        make_cache(os.path.join(game, "cache.psarc"), songs_list=make_songs_list())
        self.assertIn(co.SONGS_LIST, co.make(game))
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        self.assertEqual(ps.names, ["cache4.7z", "cache7.7z", "cache8.7z"])
        z = co.SevenZip(ps.read("cache8.7z"))
        self.assertEqual(z.read(co.SONGS_LIST), make_songs_list(edited=True))
        self.assertEqual(z.read("gfxassets/views/other.gfx"), b"GFX")
        ps.close()

    def test_songs_list_left_out(self):
        """An archive with the song list that can't be read or rewritten costs the scroll bar's edit alone."""
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        cache = os.path.join(game, "cache.psarc")
        menus = sorted(co.EDITS)

        def overlay():
            ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
            names = ps.names
            ps.close()
            return names

        make_cache(cache, songs_7z=b"not a 7z")  # an archive that can't be read, after the menu's
        self.assertEqual(co.make(game), menus)
        self.assertEqual(overlay(), ["cache4.7z", "cache7.7z"])
        make_cache(cache, songs_7z=make_7z([(co.SONGS_LIST, make_songs_list())], "deflate"))  # a coder it can't read
        self.assertEqual(co.make(game), menus)
        self.assertEqual(overlay(), ["cache4.7z", "cache7.7z"])

        make_cache(cache, songs_list=make_songs_list())  # one that can't be rewritten (a solid one)
        rewrite = co.rewrite_7z

        def no_songs_list(data, files):
            if co.SONGS_LIST in files:
                raise co.Unsupported("solid 7z archive")
            return rewrite(data, files)

        with mock.patch.object(co, "rewrite_7z", no_songs_list):
            self.assertEqual(co.make(game), menus)
        self.assertEqual(overlay(), ["cache4.7z", "cache7.7z"])

        def none(data, files):
            raise co.Unsupported("solid 7z archive")

        with mock.patch.object(co, "rewrite_7z", none):  # a menu archive: no overlay, as before
            with self.assertRaises(co.Unsupported):
                co.make(game)
        self.assertFalse(os.path.exists(os.path.join(game, "Update")))

    def test_display_settings(self):
        """A locked row's color: the choice made one of four, and the branches, the function and the lengths around it
        kept right; once only."""
        movie = make_display_settings()
        out = co.edit_display_settings(movie)
        self.assertIsNotNone(out)
        self.assertIsNone(co.edit_display_settings(out))
        self.assertEqual(struct.unpack_from("<I", out, 4)[0], len(out))
        (_, _, old_end), (_, body, end) = [t for t in co._swf_tags(out) if t[0] == co.DO_INIT_ACTION]
        script = out[body + 2:end]
        for text in ("Locked", "GREY_CLR", "GREY_CLR_HILITE"):
            self.assertIn(co._as_text(text), script)
        acts = co._as_actions(script)
        starts = {a for a, _, _, _ in acts} | {len(script)}
        func = [(stop, struct.unpack_from("<H", script, stop - 2)[0]) for _, op, _, stop in acts
                if op == co.A_DEFINE_FUNCTION2]
        self.assertEqual(len(func), 1)
        body_start, size = func[0]
        branches = [(stop + struct.unpack_from("<h", script, b)[0], a) for a, op, b, stop in acts
                    if op in (co.A_IF, co.A_JUMP)]
        for target, _ in branches:
            self.assertIn(target, starts)
        ends = [t for t, a in branches if t == body_start + size]
        self.assertEqual(len(ends), 2)  # the one over the function, and the body's own forward one
        self.assertIn((body_start, max(a for _, a in branches)), branches)  # the backward one, to the body's start
        self.assertEqual(script[body_start + size], 0)  # (the script's end follows the body)
        self.assertIsNone(co.edit_display_settings(make_display_settings(into=True)))  # a branch into the choice
        self.assertIsNone(co.edit_display_settings(make_songs_list()))  # not the menu's movie

    def test_list_scroll(self):
        """SettingsScene's PopulateButtons wrapped: the focused row and its description inside the panel, the rows
        outside hidden, a bar for a list longer than the panel; a list that fits as it was."""
        pool = ["rs"]

        def run(rows, focus):
            scene, proto, variables, calls, drawn = settings_scene(rows, focus)
            vm = AS2(pool, variables)
            vm.run(co._scroll_install(pool))
            vm.run(co._scroll_install(pool))  # (once: a second run leaves it)
            vm.call(vm.member(proto, "PopulateButtons"), scene, [])
            visible = [scene["mButtons"]["b%d" % i].get("_visible") for i in range(rows)]
            return scene, calls, drawn, visible

        scene, calls, drawn, visible = run(4, 1)  # 4 rows and a description fit the panel: 40 + 640 - 24 - 100 = 556
        self.assertEqual((scene["rsScroll"], calls, scene["mEntryInitialPosY"]), (0, [100], 100))
        self.assertEqual(visible, [True] * 4)
        self.assertEqual(drawn, [])  # no bar

        scene, calls, drawn, visible = run(14, 0)  # 14 rows: 850 high, at most 294 scrolled
        self.assertEqual((scene["rsScroll"], calls), (0, [100]))
        self.assertEqual(visible, [True] * 8 + [False] * 6)  # row 7 at 150 + 350, its bottom 550
        self.assertEqual(drawn, [("scrollBar_trackUp", "rsTrack", 7), ("scrollBar_thumbDown", "rsThumb", 8)])
        track, thumb = scene["rsTrack"], scene["rsThumb"]
        self.assertEqual((track["_x"], track["_y"], track["_height"], track["_visible"]), (678, 40, 640, True))
        self.assertEqual((thumb["_x"], thumb["_y"], thumb["_height"], thumb["_visible"]), (678, 40, 100, True))

        scene, calls, drawn, visible = run(14, 13)  # the last row: its description's bottom at the panel's
        self.assertEqual((scene["rsScroll"], calls, scene["mEntryInitialPosY"]), (294, [100, 100 - 294], 100))
        self.assertEqual(visible, [False] * 6 + [True] * 8)  # row 6 at 300 - 294
        self.assertEqual(scene["rsThumb"]["_y"], 40 + 640 - 100)  # the thumb at the bottom

        scene, proto, variables, calls, drawn = settings_scene(14, 9)  # the focus down, then up: the least scroll
        vm = AS2(pool, variables)
        vm.run(co._scroll_install(pool))
        vm.call(vm.member(proto, "PopulateButtons"), scene, [])
        self.assertEqual(scene["rsScroll"], 9 * 50 + 50 + 150 - 556)  # its description's bottom at the panel's: 94
        for i, button in enumerate(scene["mDataObj"]["Buttons"].values()):
            button["States"]["Focus"] = i == 1
        vm.call(vm.member(proto, "PopulateButtons"), scene, [])
        self.assertEqual(scene["rsScroll"], 50)  # its top at the list's
        self.assertAlmostEqual(scene["rsThumb"]["_y"], 40 + 540 / 13)  # at row 1 of 0-13
        scene["mSortedData"][4:] = []  # a list that fits again: the bar hidden
        vm.call(vm.member(proto, "PopulateButtons"), scene, [])
        self.assertEqual((scene["rsScroll"], scene["rsTrack"]["_visible"], scene["rsThumb"]["_visible"]),
                         (0, False, False))

    def test_display_settings_overlay(self):
        """The menu's movie of static.psarc, edited, in the overlay as it is."""
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        make_cache(os.path.join(game, "cache.psarc"))
        with open(os.path.join(game, "static.psarc"), "wb") as f:
            f.write(co.write_psarc([(co.DISPLAY_SETTINGS, make_display_settings())]))
        self.assertIn(co.DISPLAY_SETTINGS, co.make(game))
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        self.assertEqual(ps.read(co.DISPLAY_SETTINGS), co.edit_display_settings(make_display_settings()))
        ps.close()

    def test_linux_options(self):
        """The Mac game on Linux: OpenGL alone, so its list has no renderer's choice and none of Metal's options,
        and the OpenGL engine's row is Mesa's."""
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        make_cache(os.path.join(game, "cache.psarc"))
        with open(os.path.join(game, "static.psarc"), "wb") as f:
            f.write(co.write_psarc([(co.DISPLAY_SETTINGS, make_display_settings())]))
        with mock.patch.object(co, "HOST", "linux"):
            names = co.make(game)
            self.assertRaises(ValueError, co.make, game, "linux")  # (no edition of its own: the Mac game's, here)
        self.assertIn(co.OPTIONS, names)
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        inner = {x.lower(): co.SevenZip(ps.read(n)).read(x) for n in ps.names if n.endswith(".7z")
                 for x in co.SevenZip(ps.read(n)).names()}
        ps.close()
        options = inner[co.OPTIONS].decode()
        self.assertEqual([o[0] for o in co.LINUX_MENU_OPTIONS],
                         ["rsFrameRate", "rsAnyWindowShape", "rsMultithreadedGL", "rsLowLatency", "rsMetalFXUpscaling",
                          "rsFullRetina", "rsRenderScale", "rsSharpening", "rsAntiAliasing", "rsTextureFiltering",
                          "rsHdr", "rsPerformanceOverlay", "rsModSettings"])
        for o in co.MENU_OPTIONS:
            self.assertEqual('"%s":' % o[0] in options, o[0] in co.LINUX_OPTIONS, o[0])
        text = inner[co.NOTICES].decode()
        self.assertEqual(inner[co.NOTICES], co.edit_maingame(NOTICES, co.LINUX_MENU_OPTIONS).encode())
        self.assertIn("38918,Mesa's multithreaded OpenGL", text)
        self.assertIn("38901,SHARPER UPSCALING", text)
        self.assertIn('"rsHdr":', options)
        self.assertIn("38929,HDR,", text)
        for word in ("Metal", "METAL", "MetalFX", "Apple", "Retina"):
            self.assertNotIn(word, text[text.index("38911,"):], word)  # in the rows it adds

    def test_the_linux_list_is_the_native_tables_without_metal(self):
        with open(os.path.join(os.path.dirname(os.path.abspath(co.__file__)), "..", "ws7", "recomp", "overrides",
                               "mods", "menu_options_common.c")) as f:
            src = f.read()
        table = src[src.index("rs_menu_option rs_menu_opts[] = {"):]
        rows = re.findall(r'^\s*\{"(rs\w+)", (NULL|"\w*"), \d, (\w+),', table[:table.index("};")], re.M)
        self.assertEqual(len(rows), len(co.MENU_OPTIONS) + 1)  # (and HDR, Linux's own)
        # (rs_menu_opt_here: on Linux, not Metal's but for what Linux has of it, and not the renderer's choice, which
        # has no switch)
        self.assertEqual(tuple(i for i, env, only in rows if (only != "METAL" or i in co.LINUX_PICTURE) and env != "NULL"),
                         tuple(o[0] for o in co.LINUX_MENU_OPTIONS))
        self.assertIn("if (LINUX_LIST && ((o->only == METAL && !linux_has(o)) || !o->env)) return 0;", src)
        has = re.search(r"static int linux_has\(.*?\{(.*?)\};", src, re.S).group(1)
        self.assertEqual(tuple(re.findall(r'"(rs\w+)"', has)), co.LINUX_PICTURE)

    def test_learn_play_linux_options(self):
        """Learn & Play on Linux: the Mac game's Linux list, in its words; on the Mac its own."""
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        make_cache(os.path.join(game, "cache.psarc"))
        with open(os.path.join(game, "static.psarc"), "wb") as f:
            f.write(co.write_psarc([(co.DISPLAY_SETTINGS, make_display_settings())]))
        with mock.patch.object(co, "HOST", "linux"):
            self.assertIn(co.OPTIONS, co.make(game, "learn-play"))
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        inner = {x.lower(): co.SevenZip(ps.read(n)).read(x) for n in ps.names if n.endswith(".7z")
                 for x in co.SevenZip(ps.read(n)).names()}
        ps.close()
        self.assertEqual([o[0] for o in co.LP_LINUX_MENU_OPTIONS],
                         ["rsFrameRate", "rsAnyWindowShape", "rsMultithreadedGL", "rsLowLatency", "rsMetalFXUpscaling",
                          "rsFullRetina", "rsRenderScale", "rsSharpening", "rsAntiAliasing", "rsTextureFiltering",
                          "rsHdr", "rsPerformanceOverlay", "rsModSettings"])
        self.assertEqual(co.LINUX_MENU_OPTIONS, co.LP_LINUX_MENU_OPTIONS)
        options = inner[co.OPTIONS].decode()
        for o in co.MENU_OPTIONS:
            self.assertEqual('"%s":' % o[0] in options, o[0] in [x[0] for x in co.LP_LINUX_MENU_OPTIONS], o[0])
        text = inner[co.NOTICES].decode()
        self.assertEqual(inner[co.NOTICES], co.edit_maingame(NOTICES, co.LP_LINUX_MENU_OPTIONS).encode())
        self.assertIn("38924,Shows MangoHud", text)
        self.assertIn('"rsHdr":', options)
        self.assertIn("38929,HDR,", text)
        self.assertIn("38918,Mesa's multithreaded OpenGL", text)
        for word in ("Metal", "METAL", "MetalFX", "Apple", "Retina"):
            self.assertNotIn(word, text[text.index("38911,"):], word)  # in the rows it adds
        # (the Mac's Learn & Play keeps its own list, and the Mac game on Linux its own)
        self.assertIs(co.edits_of("learn-play")[0], co.LP_EDITS)
        with mock.patch.object(co, "HOST", "linux"):
            self.assertIs(co.edits_of("learn-play")[0], co.LP_LINUX_EDITS)
            self.assertIs(co.edits_of("mac")[0], co.LINUX_EDITS)

    def test_the_learn_play_linux_list_is_the_native_tables(self):
        """menu_options_common.c's rs_menu_opt_here on Linux with Learn & Play's list: the overlay's rows."""
        with open(os.path.join(os.path.dirname(os.path.abspath(co.__file__)), "..", "ws7", "recomp", "overrides",
                               "mods", "menu_options_common.c")) as f:
            src = f.read()
        self.assertIn("  if (LINUX_LIST) return 1;", src)

    def test_learn_play_options(self):
        """Learn & Play's overlay: the same edits, with its own list of RS Re-ARMed's options in Adv Display Settings
        (no renderer or OpenGL engine: it has Metal only)."""
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        make_cache(os.path.join(game, "cache.psarc"))
        with open(os.path.join(game, "static.psarc"), "wb") as f:
            f.write(co.write_psarc([(co.DISPLAY_SETTINGS, make_display_settings())]))
        mac = co.make(game)
        self.assertTrue({co.OPTIONS, co.DISPLAY_SETTINGS} <= set(mac))
        names = co.make(game, "learn-play")
        self.assertEqual(names, mac)
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        self.assertEqual(ps.read(co.DISPLAY_SETTINGS), co.edit_display_settings(make_display_settings()))
        inner = {x.lower(): co.SevenZip(ps.read(n)).read(x) for n in ps.names if n.endswith(".7z")
                 for x in co.SevenZip(ps.read(n)).names()}
        ps.close()
        self.assertEqual(inner[co.NOTICES], co.edit_maingame(NOTICES, co.LP_MENU_OPTIONS).encode())
        options = inner[co.OPTIONS].decode()
        for bid in co.MAC_ONLY_OPTIONS:
            self.assertNotIn('"%s":' % bid, options)
        for o in co.LP_MENU_OPTIONS:
            self.assertIn('"%s":' % o[0], options)
        self.assertEqual(len(co.LP_MENU_OPTIONS), len(co.MENU_OPTIONS) - 2)
        # (the renderer's four take effect at once, as on the Mac; its window's two at the next start)
        self.assertEqual([o[0] for o in co.LP_MENU_OPTIONS if "at once" in o[4]],
                         ["rsSharpening", "rsAntiAliasing", "rsTextureFiltering", "rsColor"])
        self.assertEqual([o[0] for o in co.LP_MENU_OPTIONS if o[0] in co.LP_AT_START and o[4].endswith(co.AT_START)],
                         list(co.LP_AT_START))
        self.assertTrue(any(co.AT_ONCE in o[4] for o in co.MENU_OPTIONS))
        hud = next(o[4] for o in co.MENU_OPTIONS if o[0] == "rsPerformanceOverlay")  # (at once only if it started on)
        self.assertTrue(hud.endswith(co.HUD_AT_ONCE))
        self.assertRaises(ValueError, co.make, game, "windows")

    def test_static_movies(self):
        """The lists of static.psarc: each menu movie with the list's script, edited, in the overlay as it is."""
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        make_cache(os.path.join(game, "cache.psarc"), songs_list=make_songs_list())
        movie, edited = make_songs_list(), make_songs_list(edited=True)
        original, static = os.path.join(game, "static.psarc.original"), os.path.join(game, "static.psarc")
        with open(original, "wb") as f:
            f.write(co.write_psarc([("gfxassets/views/td_songlist.gfx", movie), ("gfxassets/views/other.gfx", b"GFX"),
                                    ("gfxassets/views/las_songslist.gfx", movie),  # cache.psarc's: not twice
                                    ("gfxassets/libs/commonlib.gfx", movie), ("gfxassets/views/sub/x.gfx", movie),
                                    ("gfxassets/views/td_amplist.gfx", edited)]))  # (edited already)
        with open(static, "wb") as f:  # the title logo's copy: the original is read
            f.write(co.write_psarc([("gfxassets/views/td_racklist.gfx", movie)]))
        menus = sorted(co.EDITS)
        self.assertEqual(co.make(game), sorted(menus + [co.SONGS_LIST, "gfxassets/views/td_songlist.gfx"]))
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        self.assertEqual(ps.names, ["cache4.7z", "cache7.7z", "cache8.7z", "gfxassets/views/td_songlist.gfx"])
        self.assertEqual(ps.read("gfxassets/views/td_songlist.gfx"), edited)
        ps.close()

        os.unlink(original)  # static.psarc alone
        self.assertIn("gfxassets/views/td_racklist.gfx", co.make(game))
        with open(static, "wb") as f:  # one that can't be read: the rest as before
            f.write(b"not a psarc")
        self.assertEqual(co.make(game), sorted(menus + [co.SONGS_LIST]))

        # a cache with every edit made already: the movies alone
        make_cache(os.path.join(game, "cache.psarc"), co.edit_startup(STARTUP), co.edit_mission(MISSION), "lzma2",
                   co.edit_main(MAIN), co.edit_maingame(NOTICES), options=co.edit_options(OPTIONS))
        with open(static, "wb") as f:
            f.write(co.write_psarc([("gfxassets/views/td_songlist.gfx", movie)]))
        self.assertEqual(co.make(game), ["gfxassets/views/td_songlist.gfx"])
        os.unlink(static)
        self.assertEqual(co.make(game), [])
        self.assertFalse(os.path.exists(os.path.join(game, "Update")))

    def test_unreadable_cache(self):
        game = os.path.join(self.tmp, "game")
        os.makedirs(os.path.join(game, "Update"))
        with open(os.path.join(game, "Update", "patcharchives.psarc"), "wb") as f:
            f.write(b"old")
        with open(os.path.join(game, "cache.psarc"), "wb") as f:
            f.write(b"not a psarc")
        with self.assertRaises(co.Unsupported):
            co.make(game)
        self.assertFalse(os.path.exists(os.path.join(game, "Update")))

    def test_no_cache(self):
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        self.assertEqual(co.make(game), [])

    def test_cli(self):
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        make_cache(os.path.join(game, "cache.psarc"))
        out = io.StringIO()
        sys.stdout, sys.stderr, old = out, io.StringIO(), (sys.stdout, sys.stderr)
        try:
            self.assertEqual(co.main(["show", os.path.join(game, "cache.psarc")]), 0)
            self.assertEqual(co.main(["make", game]), 0)
            self.assertEqual(co.main(["bogus"]), 64)
        finally:
            sys.stdout, sys.stderr = old
        self.assertIn("cache7.7z: manifests/ui_menu_pillar_startup.database.json", out.getvalue())
        self.assertTrue(os.path.isfile(os.path.join(game, "Update", "patcharchives.psarc")))


def _mp_row(name, order):
    more = ('"OnSelect" : { "id" : "X" }' if name.startswith("Name") else
            '"AcceptedRange" : [0, 1], "ValueText" : ["$[2]NO", "$[3]YES"]')
    return '\t\t\t\t"%s": { "ID" : "%s", "Label" : "$[1]%s", "SortOrder" : %d, %s }' % (
        name, name, name.upper(), order, more)


# The Multiplayer menus as the game's manifest has them, cut down: the options' stage, with five rows a player and
# two buttons, and the stage after it
MP_MENUS = ('{\n\t"Static" : {\n\t\t"MP_Options" : {\n\t\t\t"Controller" : { "ClassName" : "MP_Options", '
            '"Id" : "MP_Options", "Alias" : "mp_options", "BackStage" : "MainMenu" },\n'
            '\t\t\t"View" : { "Definition" : { "Buttons" : {\n'
            + ",\n".join(_mp_row("%sP%d" % (r, p), 5 * (p - 1) + i)
                         for p in (1, 2) for i, r in enumerate(co.PLAYERS_ROWS))
            + ',\n\t\t\t\t"ready": { "ID" : "ready", "SortOrder" : 11, "OnSelect" : { "id" : "ChangeMenu", '
            '"StageId" : "MP_Main" } }\n\t\t\t} } }\n\t\t},\n'
            '\t\t"MP_Main" : { "Controller" : { "Id" : "MP_Main", "BackStage" : "MP_Options" } }\n\t}\n}\n')


def _mixer_row(name, label, order):
    return ('\t\t\t\t"%s": { "ID": "%s", "Label": "$[1]%s", "State": "up", "SortOrder" : %d, "Component": "RSSlider", '
            '"AcceptedRange" : [0, 100] }' % (name, name, label, order))


MIXER_MENUS = (OPTIONS.replace("\r\n", "\n").rstrip()[:-1].rstrip() + ',\n\t"MixerMenu" :\n\t{\n\t\t"View" : { "Definition" : '
               '{ "Buttons": {\n' + ",\n".join(_mixer_row(n, n.upper(), i) for i, n in enumerate((
                   "musicVolume", "guitarVolume", "bassVolume", "guitarVolumePlayer2", "bassVolumePlayer2",
                   "microphoneVolume", "voiceoverVolume", "soundEffectsVolume"))) + '\n\t\t\t} } }\n\t}\n}\n').replace("\n", "\r\n")


# Learn a Song's menus: a stage that goes to the song's page, the results page after a song, and the song's page, as
# the game writes them
LAS_MENUS = """{
\t"Static" :
\t{
\t\t"LearnASong_Songs" :
\t\t{
\t\t\t"Transitions" : { "To" : { "LearnASong_SongOptions" : { "Type" : "Open" } } }
\t\t},
\t\t"LearnASong_Pause" : { "Transitions" : { "To" : { "LearnASong_SongReview" : { "Type" : "FadeOut" } } } },
\t\t"LearnASong_SongReview" :
\t\t{
\t\t\t"Controller" : { "ClassName" : "LAS_SongReview", "Id" : "LearnASong_SongReview", "Alias" : "las_songreview" },
\t\t\t"View" : { "MovieName" : "LAS_SongReview" }
\t\t},
\t\t"LearnASong_SongOptions" :
\t\t{
\t\t\t"View" :
\t\t\t{
\t\t\t\t"Definition" :
\t\t\t\t{
\t\t\t\t\t"Buttons" :
\t\t\t\t\t{
\t\t\t\t\t\t"songOptions1P" :
\t\t\t\t\t\t{
\t\t\t\t\t\t\t"ID" : "songOptions1P", "Label" : "$[1]ONE", "SortOrder" : 1, "NotInSP" : true, "Set2P" : false
\t\t\t\t\t\t},
\t\t\t\t\t\t"songOptions2P" :
\t\t\t\t\t\t{
\t\t\t\t\t\t\t"ID" : "songOptions2P", "Label" : "$[1]ONE", "SortOrder" : 2, "NotInSP" : true, "Set2P" : true,
\t\t\t\t\t\t\t"ChangeMenu" : { "id" : "ChangeMenu", "StageId" : "Arrangements" }
\t\t\t\t\t\t}
\t\t\t\t\t}
\t\t\t\t}
\t\t\t}
\t\t}
\t}
}
""".replace("\n", "\r\n")


class Players(TmpDir):
    """Players 3 and 4 (RS_MODS_PLAYERS when the overlay is made): the banks of a made-up audio.psarc and the tone
    manager's settings, under players/."""

    ID = "%08x0011223344556677889900aa"

    @classmethod
    def scene(cls):
        """A split game's scene: the second player's three things among others, one of them without properties."""
        def thing(n, name, **props):
            return '    <entity\n      id="%s"\n      name="%s">\n%s    </entity>\n' % (cls.ID % n, name, "".join(
                '      <property\n        name="%s">\n        <set\n          value="%s" />\n      </property>\n' % p
                for p in props.items()))
        return ('<game>\n  <entitySet>\n' + thing(1, "GuitarReferencePositionA", Position="0, 0, 0")
                + '    <entity\n      id="%s"\n      name="Light" />\n' % (cls.ID % 2)
                + thing(3, "GuitarReferencePositionB", Position="0, 1000, 0")
                + thing(4, "GRCameraBotB", Position="307.5, 270.25, 118")
                + thing(5, "GRGame_PlaySong_FlowB", GameId="2", mRenderingViewOverwrite="11",
                        GuitarRefPoint="00000003-0011-2233-4455-6677889900aa") + '  </entitySet>\n</game>\n')

    def game(self, tone=True, audio=True, modded=False, session=None, scene=True, mixer=False,
             banks="audio/mac", notices=NOTICES):
        import test_bank_players as tb
        game = os.path.join(self.tmp, "game")
        os.makedirs(game)
        more = [(co.TONE_MANAGER, json.dumps(tb.SETTINGS).encode())] if tone else []
        main = self.MAIN_MP % self.ASKS
        more += [(co.PLAYERS_MENU, MP_MENUS.encode()), (co.LAS_MENU, LAS_MENUS.encode())]
        more += [(n, json.dumps(v).encode()) for n, v in (session or {}).items()]
        if modded:
            make_cache(os.path.join(game, "cache.psarc"), co.edit_startup(STARTUP), co.edit_mission(MISSION), "lzma2",
                       main, co.edit_maingame(notices), options=co.edit_options(OPTIONS), more=more)
        else:
            make_cache(os.path.join(game, "cache.psarc"), main=main, notices=notices,
                       options=MIXER_MENUS if mixer else OPTIONS, more=more)
        if audio:
            with open(os.path.join(game, "audio.psarc"), "wb") as f:
                f.write(co.write_psarc([(banks + "/core.bnk", tb.core_bank()), (banks + "/init.bnk", tb.init_bank()),
                                        (banks + "/other.bnk", b"BKHD")]))
        if scene:
            os.makedirs(os.path.join(game, "base"))
            with open(os.path.join(game, *co.SPLIT_ARCHIVE.split("/")), "wb") as f:
                f.write(co.write_psarc([(co.SPLIT_SCENE + ".7z", make_7z([("behaviors/a.lua", b"a"),
                                                                          (co.SPLIT_SCENE, self.scene().encode())]))]))
        return game, tb

    def make(self, game, edition="mac", switch="4"):
        err = io.StringIO()
        sys.stderr, old = err, sys.stderr
        try:
            with mock.patch.dict(os.environ, {co.PLAYERS_ENV: switch}):
                names = co.make(game, edition)
        finally:
            sys.stderr = old
        return names, err.getvalue()

    def test_wanted(self):
        for v, want in (("3", True), ("4", True), (" 4 ", True), ("", True), ("0", False), ("2", False),
                        ("5", False), ("on", False)):
            self.assertEqual(co.players_wanted({co.PLAYERS_ENV: v}), want, v)
        self.assertTrue(co.players_wanted({}))  # on by default, as in the game (RS_MODS_PLAYERS_DEFAULT)

    def test_wanted_by_the_settings_file(self):
        """options.env as the launchers read it: the ends trimmed, # a comment, the first of a key; the environment wins."""
        path = os.path.join(self.tmp, "options.env")
        self.assertTrue(co.players_wanted({}, path))  # no file
        for text, want in (("RS_MODS_PLAYERS=4\n", True), ("# a note\n RS_MODS_PLAYERS = 3 \r\n", True),
                           ("#RS_MODS_PLAYERS=2\n", True), ("RS_MODS_PLAYERS=2\nRS_MODS_PLAYERS=4\n", False),
                           ("RS_MODS_PLAYERS=\nRS_MODS_PLAYERS=2\n", False), ("RS_MODS_PLAYERS\n", True)):
            with open(path, "w", newline="") as f:
                f.write(text)
            self.assertEqual(co.players_wanted({}, path), want, text)
            self.assertFalse(co.players_wanted({co.PLAYERS_ENV: "2"}, path), text)
            self.assertTrue(co.players_wanted({co.PLAYERS_ENV: "3"}, path), text)

    def test_the_overlay_follows_the_setting(self):
        """Made again when the setting changes and not otherwise, and without it the game's two players' overlay."""
        game, _ = self.game()
        os.makedirs(os.path.join(game, ".rearmed"))
        patch, split = (os.path.join(game, "Update", n) for n in (co.PATCH_NAME, co.SPLIT_NAME))

        def setting(text):
            with open(os.path.join(self.tmp, "options.env"), "w") as f:
                f.write(text)

        def read():
            with open(patch, "rb") as f:
                return f.read()
        with mock.patch.dict(os.environ, {co.PLAYERS_ENV: ""}):
            setting("RS_MODS_PLAYERS=2\n")
            co.make(game)
            two = read()
            self.assertIsNone(co.follow_players(game))
            setting("")  # on by default
            self.assertIn("players/cache7.7z", co.follow_players(game))
            four = read()
            self.assertTrue(os.path.isfile(split) and co.players_marked(game))
            setting("RS_MODS_PLAYERS=3\n")  # the same files
            self.assertIsNone(co.follow_players(game))
            co.make(game)  # a refresh of the game files keeps them
            self.assertEqual(read(), four)
            setting("RS_MODS_PLAYERS=2\n")
            self.assertNotIn("players/cache7.7z", co.follow_players(game))
            self.assertEqual(read(), two)
            self.assertFalse(os.path.exists(split) or co.players_marked(game))
            self.assertIsNone(co.follow_players(game))

    def test_the_setting_is_tried_once_where_it_cannot_be_made(self):
        game, _ = self.game(audio=False)
        os.makedirs(os.path.join(game, ".rearmed"))
        with mock.patch.dict(os.environ, {co.PLAYERS_ENV: "4"}), mock.patch.object(sys, "stderr", io.StringIO()) as err:
            co.follow_players(game)
            self.assertIn("no audio.psarc", err.getvalue())
            self.assertIsNone(co.follow_players(game))

    def test_learn_and_play_follows_the_setting_too(self):
        """Learn & Play's overlay has its banks from audio/windows, and a start makes it again (lp_main.c) as the
        Mac's does."""
        game, _ = self.game(banks="audio/windows")
        os.makedirs(os.path.join(game, ".rearmed"))
        with open(os.path.join(self.tmp, "options.env"), "w") as f:
            f.write("RS_MODS_PLAYERS=4\n")
        names, err = self.make(game, "learn-play", switch="")
        self.assertEqual(err, "")
        self.assertIn("players/audio/windows/init.bnk", names)
        self.assertIn("players/audio/windows/core.bnk", names)
        self.assertTrue(co.players_marked(game))
        with open(os.path.join(self.tmp, "options.env"), "w") as f:
            f.write("RS_MODS_PLAYERS=2\n")
        with mock.patch.dict(os.environ, {co.PLAYERS_ENV: ""}):
            names = co.follow_players(game, "learn-play")
        self.assertFalse([n for n in names if n.startswith("players/")])
        self.assertFalse(co.players_marked(game))

    def test_a_game_without_its_editions_banks(self):
        # the Mac's banks in a Learn & Play copy: not the game's, so not in its overlay
        game, _ = self.game()
        names, err = self.make(game, "learn-play")
        self.assertIn("players 3 and 4: not in the overlay (", err)
        self.assertFalse([n for n in names if n.startswith("players/")])

    def test_options_pages(self):
        """The Multiplayer options get a page for Player 3 and one for players 3 and 4, CONTINUE its mark, every
        player the row OVERRIDE TO MAX, and a player of the next pages the row PROFILE."""
        out = json.loads(co.edit_players_options(MP_MENUS))["Static"]
        self.assertEqual(list(out), ["MP_Options", "MP_Options3", "MP_Options34", "MP_Main"])
        game = json.loads(MP_MENUS)["Static"]
        ours = co.PLAYERS_ROWS + co.PLAYERS_MAX[:1]
        self.assertEqual(ours[-2:], ("Strings", "Max"))
        first = out["MP_Options"]
        ready = dict(first["View"]["Definition"]["Buttons"]["ready"])
        self.assertEqual(ready["OnSelect"], {"Players": {}, "id": "ChangeMenu", "StageId": "MP_Main"})
        self.assertEqual(out["MP_Main"], game["MP_Main"])
        for name, players, back in (("MP_Options", (1, 2), "MainMenu"), ("MP_Options3", (3,), "MP_Options"),
                                    ("MP_Options34", (3, 4), "MP_Options")):
            page = out[name]
            self.assertEqual(page["Controller"], {"ClassName": "MP_Options", "Id": name, "Alias": name.lower(),
                                                  "BackStage": back})
            rows = page["View"]["Definition"]["Buttons"]
            mine = ours[:1] + co.PLAYERS_PROFILE[:1] + co.PLAYERS_INPUT[:1] + ours[1:]
            want = ["%sP%d" % (r, p) for p in players for r in mine if (r, p) != (co.PLAYERS_PROFILE[0], 1)]
            self.assertEqual(sorted(rows), sorted(want + ["ready"]))
            self.assertEqual([rows[r]["ID"] for r in want], want)
            # a player's rows share the five places the game's had, in their order; the name row keeps its own
            for n, p in enumerate(players):
                theirs = [rows[r]["SortOrder"] for r in want if r.endswith(str(p))]
                self.assertEqual(theirs[0], 5 * n)
                self.assertLess(theirs[-1], 5 * n + 4.4)
                for a, b in zip(theirs, theirs[1:]):
                    self.assertAlmostEqual(b - a, 5 / len(theirs), places=2)
            first_player = players[0]
            self.assertEqual(rows["NameP%d" % first_player]["Label"],
                             "$[1]NAMEP1" if name == "MP_Options" else "PLAYER 3")
            self.assertEqual(rows["HandP%d" % first_player]["Label"], "$[1]HANDP1")
            # our row is the strings' but for its name, its label and its place
            for p in players:
                row, strings = dict(rows["MaxP%d" % p]), dict(rows["StringsP%d" % p])
                self.assertEqual(row["Label"], "OVERRIDE TO MAX")
                for r in (row, strings):
                    del r["ID"], r["SortOrder"], r["Label"]
                self.assertEqual(row, strings)
                # and a player of ours has the profile's: a slider with no words of its own, a place a profile
                # (Player 1 has the input's alone; with the modes' places before the inputs for the game's two)
                for (made, label), places in ((co.PLAYERS_PROFILE, co.PLAYERS_PROFILES),
                                              (co.PLAYERS_INPUT, co.PLAYERS_INPUTS)):
                    if p == 1 and made == co.PLAYERS_PROFILE[0]:
                        continue
                    if made == co.PLAYERS_INPUT[0]:
                        places *= 2  # each input again, as a microphone
                        if p <= 2:
                            places += co.PLAYERS_MODES - 1
                    row = dict(rows["%sP%d" % (made, p)])
                    self.assertEqual((row["Label"], row["ValueText"], row["AcceptedRange"]), (label, [], [0, places]))
                    for key in ("ID", "SortOrder", "Label", "ValueText", "AcceptedRange"):
                        del row[key]
                        strings.pop(key, None)
                    self.assertEqual(row, strings)
            self.assertEqual(rows["ready"], ready)
        # once: a file with the pages is left as it is; and so is one without the stage, or without a row of it
        self.assertIsNone(co.edit_players_options(co.edit_players_options(MP_MENUS)))
        self.assertIsNone(co.edit_players_options(MP_MENUS.replace('"MP_Options" :', '"MP_Other" :')))
        self.assertIsNone(co.edit_players_options(MP_MENUS.replace('"HandP2":', '"HandQ2":')))
        self.assertIsNone(co.edit_players_options(MP_MENUS.replace('"ready":', '"go":')))

    def test_review_page(self):
        """The results after a song have a second stage, the game's but for its name; the rest of the file stays."""
        out = json.loads(co.edit_players_review(LAS_MENUS))["Static"]
        game = json.loads(LAS_MENUS)["Static"]
        page = out.pop("LearnASong_SongReview34")
        self.assertEqual(out, game)
        self.assertEqual(page["Controller"], {"ClassName": "LAS_SongReview", "Id": "LearnASong_SongReview34",
                                              "Alias": "las_songreview34"})
        self.assertEqual(page["View"], game["LearnASong_SongReview"]["View"])
        # once, and only with the stage itself there
        self.assertIsNone(co.edit_players_review(co.edit_players_review(LAS_MENUS)))
        self.assertIsNone(co.edit_players_review(LAS_MENUS.replace('"LearnASong_SongReview" :\r\n', '"Other" :\r\n')))
        self.assertIsNone(co.edit_players_review(LAS_MENUS.replace('"las_songreview"', '"other"')))

    MAIN_MP = ('{ "Buttons" : {\r\n\t"ge": { "OnSelect" : { "StageId" : "GE" } },\r\n\t"multiplayer":\r\n\t{\r\n'
               '\t\t"ID": "multiplayer",%s\r\n\t\t"OnSelect" :\r\n\t\t{\r\n\t\t\t"id" : "ChangeMenu",\r\n'
               '\t\t\t"StageId" :"MP_Options"\r\n\t\t}\r\n\t}\r\n} }\r\n')
    ASKS = ('\r\n\t\t"OnSelectMP" :\r\n\t\t{\r\n\t\t\t"id" : "ChangeMenu",\r\n\t\t\t"StageId" :"ProfileSelect"\r\n'
            '\t\t},')

    def test_straight_to_the_options(self):
        """MULTIPLAYER goes to the options without the screen that asks for Player 2's profile, whose way stays
        under the name players_menu.c looks for, and nothing else of the main menu changes; a file that isn't the
        expected one is left."""
        text = self.MAIN_MP % self.ASKS
        out = co.edit_players_main(text)
        self.assertEqual(out, self.MAIN_MP % self.ASKS.replace("OnSelectMP", "OnSelectMPKept"))
        self.assertNotIn('"OnSelectMP"', out)
        self.assertIsNone(co.edit_players_main(out))  # once
        with open(os.path.join(os.path.dirname(os.path.abspath(co.__file__)), "..", "ws7", "recomp", "overrides",
                               "mods", "players_menu.c")) as f:
            self.assertIn('#define ASKS_KEPT "%s"\n' % co.PLAYERS_ASKS_KEPT, f.read())
        for other in (self.MAIN_MP % "", text.replace("multiplayer", "other"), text.replace("ProfileSelect", "Else"),
                      text.replace("MP_Options", "Else")):
            self.assertIsNone(co.edit_players_main(other))

    def test_profile_places_match_the_native_count(self):
        """The rows PROFILE and INPUT have a place for each profile and input players_menu.c offers."""
        with open(os.path.join(os.path.dirname(os.path.abspath(co.__file__)), "..", "ws7", "recomp", "overrides",
                               "mods", "players_menu.c")) as f:
            text = f.read()
        self.assertEqual(int(re.search(r"^#define PROFILES (\d+)\b", text, re.M).group(1)), co.PLAYERS_PROFILES)
        self.assertEqual(int(re.search(r"^#define INPUTS (\d+)\b", text, re.M).group(1)), co.PLAYERS_INPUTS)
        self.assertEqual(int(re.search(r"^#define GAME_MODES (\d+)\b", text, re.M).group(1)), co.PLAYERS_MODES)

    def test_mixer_rows(self):
        """The mixer gets two volumes for each of players 3 and 4 after Player 2's, in multiplayer alone."""
        out = co.edit_players_mixer(MIXER_MENUS)
        menus, game = json.loads(out), json.loads(MIXER_MENUS)
        self.assertEqual(menus["AdvancedDisplaySettings"], game["AdvancedDisplaySettings"])
        rows = menus["MixerMenu"]["View"]["Definition"]["Buttons"]
        theirs = game["MixerMenu"]["View"]["Definition"]["Buttons"]
        self.assertEqual(sorted(rows, key=lambda r: rows[r]["SortOrder"]), [
            "musicVolume", "guitarVolume", "bassVolume", "guitarVolumePlayer2", "bassVolumePlayer2",
            "guitarVolumePlayer3", "bassVolumePlayer3", "guitarVolumePlayer4", "bassVolumePlayer4",
            "microphoneVolume", "voiceoverVolume", "soundEffectsVolume"])
        self.assertEqual(sorted(r["SortOrder"] for r in rows.values()), list(range(12)))
        for name, row in rows.items():
            if name in theirs:
                self.assertEqual(dict(row, SortOrder=0), dict(theirs[name], SortOrder=0))
                continue
            self.assertEqual((row["ID"], row["NotInSP"]), (name, True))
            self.assertEqual(row["Label"], "PLAYER %s %s VOLUME" % (name[-1], "BASS" if "bass" in name else "GUITAR"))
            self.assertEqual((row["Component"], row["AcceptedRange"]), ("RSSlider", [0, 100]))
        self.assertNotIn("\n", out.replace("\r\n", ""))
        self.assertIsNone(co.edit_players_mixer(out))  # once
        self.assertIsNone(co.edit_players_mixer(OPTIONS))  # no mixer
        self.assertIsNone(co.edit_players_mixer(MIXER_MENUS.replace("bassVolumePlayer2", "bassVolumeP2")))
        with open(os.path.join(os.path.dirname(os.path.abspath(co.__file__)), "..", "ws7", "recomp", "overrides",
                               "mods", "players_mixer.c")) as f:  # the native half knows the rows by these names
            self.assertEqual(re.findall(r'\] = "(\w+)Player"', f.read()), [r for r, _ in co.PLAYERS_MIXER])

    def test_arrangements(self):
        """A song's page gets a button for each of players 3 and 4, Player 2's but for its name and place."""
        out = co.edit_players_arrangements(LAS_MENUS)
        stages, game = json.loads(out)["Static"], json.loads(LAS_MENUS)["Static"]
        self.assertEqual(stages["LearnASong_Songs"], game["LearnASong_Songs"])
        rows = stages["LearnASong_SongOptions"]["View"]["Definition"]["Buttons"]
        theirs = game["LearnASong_SongOptions"]["View"]["Definition"]["Buttons"]
        self.assertEqual(list(rows), ["songOptions1P", "songOptions2P"] + list(co.PLAYERS_CHOICES))
        for i, name in enumerate(rows):
            want = theirs[name] if name in theirs else dict(theirs["songOptions2P"], ID=name, SortOrder=i + 1)
            self.assertEqual(rows[name], want)
        self.assertNotIn("\n", out.replace("\r\n", ""))
        self.assertIsNone(co.edit_players_arrangements(out))  # once
        self.assertIsNone(co.edit_players_arrangements(MIXER_MENUS))  # no such page
        self.assertIsNone(co.edit_players_arrangements(LAS_MENUS.replace("songOptions2P", "songOptionsP2")))
        with open(os.path.join(os.path.dirname(os.path.abspath(co.__file__)), "..", "ws7", "recomp", "overrides",
                               "mods", "players_arrangement.c")) as f:  # the native half knows them by these names
            found = re.search(r'BUTTON\[RS_PLAYERS_MORE\] = \{\s*"(\w+)",\s*"(\w+)",?\s*\}', f.read())
        self.assertEqual(found.groups(), co.PLAYERS_CHOICES)

    def test_mixer_places(self):
        """The mixer's eight rows are where the game has them; ten and twelve share a place from higher up."""
        movie = make_mixer()
        out = co.edit_mixer(movie)
        self.assertEqual(struct.unpack_from("<I", out, 4)[0], len(out))
        self.assertIsNone(co.edit_mixer(out))
        self.assertIsNone(co.edit_mixer(make_display_settings()))
        self.assertIsNone(co.edit_mixer(movie[:-9]))
        (_, _, body, end), = [t for t in co._swf_tag_list(out) if t[0] == co.DO_INIT_ACTION]
        script = out[body + 2:end]
        row = co._as_asm(MX_POOL, [("push", "yPos")])
        tail = co._as_asm(MX_POOL, [  # out.put(name, y), of the two the actions leave
            ("store", 7), co.A_POP, ("store", 6), co.A_POP, ("push", ("r", 7), ("r", 6), 2, "out"), A_GET_VARIABLE,
            ("push", "put"), co.A_CALL_METHOD, co.A_POP])

        def places(rows):
            got, scene = [], {"mSortedData": [None] * rows, "MIXER_ENTRY_STARTPOS_Y": 157, "mEntryHeight": 59}
            for i in range(rows):
                kept = []
                vm = AS2(MX_POOL, {"out": {"put": lambda this, name, y: kept.append((name, y))}})
                vm.run(script[script.index(row):-1] + tail, 0, [None, scene, None, None, None, i, None, None])
                self.assertEqual(kept[0][0], "yPos")
                got.append(kept[0][1])
            return got
        self.assertEqual(places(8), [157 + 59 * i for i in range(8)])
        for rows in (10, 12):
            got = places(rows)
            self.assertEqual((got[0], got[-1]), (co.MIXER_TOP, co.MIXER_LAST))
            for a, b in zip(got, got[1:]):
                self.assertAlmostEqual(b - a, 516 / (rows - 1))

    def test_locked_entries(self):
        """An entry of the Multiplayer menu the game marks "Disabled" is grey, the others as they were."""
        movie = make_multiplayer()
        out = co.edit_multiplayer(movie)
        self.assertEqual(struct.unpack_from("<I", out, 4)[0], len(out))
        self.assertIsNone(co.edit_multiplayer(out))  # once
        self.assertIsNone(co.edit_multiplayer(make_mixer()))
        self.assertIsNone(co.edit_multiplayer(movie[:-9]))
        (_, _, body, end), = [t for t in co._swf_tag_list(out) if t[0] == co.DO_INIT_ACTION]
        script = out[body + 2:end]
        start = co._as_actions(script)[1][0]  # (past the pool)
        prefs = {"common": {"Prefs": {"GREY_CLR": 7}}}
        for button, colour in (({"Label": "a"}, None), ({"Label": "a", "Disabled": False}, None),
                               ({"Label": "a", "Disabled": True}, 7)):
            regs = [None, {"mDataObj": {}}, "playDuet", None, button]
            AS2(MM_POOL, {"rs": prefs}).run(script, start, regs, len(script) - 1)
            self.assertEqual(regs[3], {"label": "a"} if colour is None else {"label": "a", "fontColor": colour})

    def test_notice_place(self):
        """A notice goes where its data says before it gets that data; one without a place stays the movie's."""
        movie = make_notifications()
        out = co.edit_notifications(movie)
        self.assertEqual(struct.unpack_from("<I", out, 4)[0], len(out))
        self.assertIsNone(co.edit_notifications(out))  # once
        self.assertIsNone(co.edit_notifications(make_mixer()))
        self.assertIsNone(co.edit_notifications(movie[:-9]))
        (_, _, start, end), = [t for t in co._swf_tag_list(out) if t[0] == co.DO_ACTION]
        place = {"PlaceX": 640, "PlaceY": 360, "PlaceScale": 60}
        for given, want in (({}, {}), (place, {"_x": 640, "_y": 360, "_xscale": 60, "_yscale": 60})):
            seen, shown = [], {}
            clip = {"Init": lambda this, data: seen.append({k: v for k, v in this.items() if k != "Init"})}
            root = {"attachMovie": lambda this, style, *_: clip if style == "Tone" else None}
            AS2(NT_POOL, {"mNotifications": shown}).run(
                out[start:end], co._as_actions(out[start:end])[1][0], [None, root, dict(given, ID="a", Style="Tone")])
            self.assertEqual((list(shown), seen), (["a"], [want]))
        with open(os.path.join(os.path.dirname(os.path.abspath(co.__file__)), "..", "ws7", "recomp", "overrides",
                               "mods", "players_text.c")) as f:  # the native half gives them by these names
            self.assertEqual(re.findall(r'set_number\(\*?data, "(\w+)"', f.read()), list(place))

    def test_pause_tuners(self):
        """A song's pause menu has a small tuner for each player the game gives data for: the game's two where they
        were, and with a third and a fourth each a step above the next, the last where the second was."""
        movie = make_pause()
        out = co.edit_pause(movie)
        self.assertEqual(struct.unpack_from("<I", out, 4)[0], len(out))
        self.assertIsNone(co.edit_pause(out))  # once
        self.assertIsNone(co.edit_pause(make_mixer()))
        self.assertIsNone(co.edit_pause(movie[:-9]))
        self.assertIsNone(co.edit_pause(make_pause([n for n in PM_POOL if n != "mChromaticTunerP2"] + ["m"])))
        game = ["ChromaticTuner", "ChromaticTunerP2"]

        def menu(of, players):
            (_, _, body, end), = [t for t in co._swf_tag_list(of) if t[0] == co.DO_INIT_ACTION]
            script, made, seen = of[body + 2:end], {}, []

            def attach(this, style, name, depth, at):
                clip = dict(at, style=style, Init=lambda clip, data: seen.append((name, data["ID"])))
                made[name] = clip
                return clip
            names = (game + list(co.PAUSE_TUNERS))[:players]
            scene = {"mDataObj": {n: {} for n in names}, "AttachMovie": attach, "getNextHighestDepth": lambda this: 1}
            proto = {}
            vm = AS2(PM_POOL, {})
            vm.run(script, co._as_actions(script)[1][0], [None, None, proto])
            vm.call(proto["InitOthers"], scene, [])
            self.assertEqual(seen, [(n[0].lower() + n[1:] + "MC", n) for n in names])
            self.assertEqual([scene["m" + n] for n in names], list(made.values()))
            self.assertTrue(all(c["style"] == "ChromaticTuner" and c["_x"] == 72 and c["_xscale"] == c["_yscale"] == 22
                                for c in made.values()))
            return [c["_y"] for c in made.values()]
        for players in (1, 2):
            self.assertEqual(menu(out, players), menu(movie, players))
        self.assertEqual(menu(out, 2), [605, 665])
        self.assertEqual(menu(out, 3), [545, 605, 665])
        self.assertEqual(menu(out, 4), [485, 545, 605, 665])
        with open(os.path.join(os.path.dirname(os.path.abspath(co.__file__)), "..", "ws7", "recomp", "overrides",
                               "mods", "players_pause.c")) as f:  # the native half gives the data by these names
            found = re.search(r'NAME\[RS_PLAYERS_MORE\] = \{COMPONENT "(\w+)", COMPONENT "(\w+)"\}', f.read())
        self.assertEqual(tuple("ChromaticTuner" + n for n in found.groups()), co.PAUSE_TUNERS)

    def test_tuner_lines(self):
        """The tuner's lines of a tuning get the data's texts each time it is given, each ending where CreateText
        ends it; a line that the data or the scene hasn't is left; the class's own UpdateTextFields is kept."""
        movie = make_tuner()
        out = co.edit_tuner(movie)
        self.assertEqual(struct.unpack_from("<I", out, 4)[0], len(out))
        self.assertIsNone(co.edit_tuner(out))  # once
        self.assertIsNone(co.edit_tuner(make_pause()))
        self.assertIsNone(co.edit_tuner(movie[:-9]))
        self.assertIsNone(co.edit_tuner(make_tuner([n for n in TS_POOL if n != "mTextFields"] + ["m"])))
        (_, _, body, end), = [t for t in co._swf_tag_list(out) if t[0] == co.DO_INIT_ACTION]
        script = out[body + 2:end]

        def shown(data, fields, own=None):
            proto = {} if own is None else {"UpdateTextFields": own}
            vm = AS2(TS_POOL, {"rs": {"views": {"tuner": {"TunerScene": {"prototype": proto}}}}})
            vm.run(script, co._as_actions(script)[1][0])
            scene = {"__proto__": proto, "mDataObj": {"TextFields": data}, "mTextFields": fields}
            vm.call(proto["UpdateTextFields"], scene, [])
            return proto
        p1, p2 = {"text": "E STANDARD", "textWidth": 200}, {"text": "E STANDARD", "textWidth": 0}  # (as after the text)
        shown({"P1Tuning": {"ID": "P1Tuning", "Text": "DROP D"}, "P2Tuning": {"ID": "P2Tuning", "Text": ""}},
              {"P1Tuning": p1, "P2Tuning": p2})
        self.assertEqual((p1["text"], p1["_x"], p2["text"], p2["_x"]), ("DROP D", 1010, "", 1210))
        p1 = {"text": "E STANDARD", "textWidth": 100}
        shown({"P2Tuning": {"Text": "x"}}, {"P1Tuning": p1})
        self.assertEqual(p1, {"text": "E STANDARD", "textWidth": 100})
        own = lambda this: None  # noqa: E731
        self.assertIs(shown({}, {}, own)["UpdateTextFields"], own)

    def test_names(self):
        """The panel of names draws the game's two as the game does, and with Player3... in the data a third and
        a fourth as the game would its own two, kept apart from the game's, each player then moved as far as the data
        says, and hidden as the game hides its own; data without them takes theirs away; the class's own methods are
        kept and called."""
        movie = make_names()
        out = co.edit_names(movie)
        self.assertEqual(struct.unpack_from("<I", out, 4)[0], len(out))
        self.assertIsNone(co.edit_names(out))  # once
        self.assertIsNone(co.edit_names(make_tuner()))
        self.assertIsNone(co.edit_names(movie[:-9]))
        self.assertIsNone(co.edit_names(make_names([n for n in BD_POOL if n != "mPlayer2Path"] + ["m"])))
        (_, _, body, end), = [t for t in co._swf_tag_list(out) if t[0] == co.DO_INIT_ACTION]
        script = out[body + 2:end]
        removed = []

        def clip(kind, n):
            return {"kind": kind, "n": n, "remove" + ("MovieClip" if kind == "icon" else "TextField"):
                    lambda this: removed.append((this["kind"], this["n"]))}

        def update(this, data):  # the game's: what it makes of its two
            for k in (1, 2):
                path = data.get("Player%dPath" % k)
                if path is not None and path != this.get("mPlayer%dPath" % k):
                    this["mImages"][cls["PLAYER_%d_PATH_ID" % k]] = clip("icon", path)
                this["mPlayer%dPath" % k] = path
                if data.get("Player%dName" % k) is not None:
                    this["mTextFields"][cls["PLAYER_%d_NAME_ID" % k]] = clip("name", data["Player%dName" % k])

        def layout(this):  # and where it puts them, the second in the lower half
            for k in (1, 2):
                for kind, at in (("mImages", 1184), ("mTextFields", 1000)):
                    it = this[kind].get(cls["PLAYER_%d_%s_ID" % (k, "PATH" if kind == "mImages" else "NAME")])
                    if it is not None:
                        it.update(_x=at, _y=109 + 360 * (k - 1))

        def out(this):  # and how it hides its texts
            for it in this["mTextFields"].values():
                it["_alpha"] = 0
        proto = {"UpdatePathIndicators": update, "AdjustPathIndicatorLayouts": layout, "OnUpdate_TransitionOut": out}
        cls = {"prototype": proto, "PLAYER_1_PATH_ID": "player1Path", "PLAYER_2_PATH_ID": "player2Path",
               "PLAYER_1_NAME_ID": "player1Name", "PLAYER_2_NAME_ID": "player2Name"}
        vm = AS2(BD_POOL, {"rs": {"controls": {"BibDialog": cls}}})
        vm.run(script, co._as_actions(script)[1][0])
        self.assertIs(proto["UpdatePathIndicatorsGame"], update)
        title = clip("name", "title")
        panel = {"__proto__": proto, "mImages": {}, "mTextFields": {"title": title}}
        game = (panel["mImages"], panel["mTextFields"])

        def kinds(*maps):
            return {(it["kind"], it["n"]) for m in maps for it in m.values()} - set(removed)

        def shown(data):
            vm.call(proto["UpdatePathIndicators"], panel, [data])
            vm.call(proto["AdjustPathIndicatorLayouts"], panel, [])
            self.assertEqual((panel["mImages"], panel["mTextFields"]), game)  # (the game's own, as they were)
            self.assertTrue(game[0] is panel["mImages"] and game[1] is panel["mTextFields"])
            self.assertEqual(kinds(*game), {("icon", 1), ("icon", 2), ("name", "a"), ("name", "b"), ("name", "title")})
            maps = [panel[k] for k in ("mImages", "mTextFields", "mMoreImages", "mMoreTextFields") if panel.get(k)]
            return {(it["kind"], it["n"]): (it["_x"], it["_y"]) for m in maps for it in m.values()
                    if (it["kind"], it["n"]) not in removed and "_x" in it}
        two = {"Player1Name": "a", "Player1Path": 1, "Player1InputMode": 0, "Player2Name": "b", "Player2Path": 2,
               "Player2InputMode": 0}
        self.assertEqual(shown(two), {("icon", 1): (1184, 109), ("name", "a"): (1000, 109), ("icon", 2): (1184, 469),
                                      ("name", "b"): (1000, 469)})
        four = dict(two, Player3Name="c", Player3Path=3, Player3InputMode=1, Player4Name="d", Player4Path=4,
                    Player4InputMode=2)
        for n, (x, y) in enumerate(((-640, 0), (0, -360), (-640, 360), (0, 0))):
            four.update({"Player%dMoveX" % (n + 1): x, "Player%dMoveY" % (n + 1): y})
        self.assertEqual(shown(four), {
            ("icon", 1): (544, 109), ("name", "a"): (360, 109), ("icon", 2): (1184, 109), ("name", "b"): (1000, 109),
            ("icon", 3): (544, 469), ("name", "c"): (360, 469), ("icon", 4): (1184, 469), ("name", "d"): (1000, 469)})
        self.assertEqual(kinds(panel["mMoreImages"], panel["mMoreTextFields"]),
                         {("icon", 3), ("icon", 4), ("name", "c"), ("name", "d")})
        self.assertEqual((panel["mPlayer3Path"], panel["mPlayer4Path"]), (3, 4))
        vm.call(proto["OnUpdate_TransitionOut"], panel, [])
        self.assertEqual([it.get("_alpha") for m in (game[1], panel["mMoreTextFields"]) for it in m.values()], [0] * 5)
        self.assertEqual(removed, [])
        self.assertEqual(shown(two), {("icon", 1): (1184, 109), ("name", "a"): (1000, 109), ("icon", 2): (1184, 469),
                                      ("name", "b"): (1000, 469)})
        self.assertEqual(removed, [("icon", 3), ("icon", 4), ("name", "c"), ("name", "d")])
        self.assertIsNone(panel["mPlayer3Path"])
        with open(os.path.join(os.path.dirname(os.path.abspath(co.__file__)), "..", "ws7", "recomp", "overrides",
                               "mods", "players_names.c")) as f:  # the native half gives the data by these names
            native = f.read()
        self.assertEqual(re.search(r'FIELD\[\] = \{"(\w+)", "(\w+)", "(\w+)"\}', native).groups(),
                         ("Name", "Path", "InputMode"))
        self.assertEqual(re.search(r'MOVE\[\] = \{"(\w+)", "(\w+)"\}', native).groups(), co.NAMES_MOVE)
        self.assertIn('"Player%d%s"', native)

    def test_made_with_multiplayer(self):
        """The Multiplayer menu's movie, the notices' and the pause menu's are in the overlay with the switch alone,
        whatever the mixer's does."""
        game, _ = self.game(mixer=True)
        with open(os.path.join(game, "static.psarc"), "wb") as f:
            f.write(co.write_psarc([(co.MP_MAIN, make_multiplayer()), (co.NOTIFICATIONS, make_notifications()),
                                    (co.PAUSE, make_pause())]))
        names, err = self.make(game)
        self.assertEqual(err, "")
        self.assertIn(co.MP_MAIN, names)
        self.assertIn(co.NOTIFICATIONS, names)
        self.assertIn(co.PAUSE, names)
        self.assertNotIn(co.MIXER, names)
        names = self.make(game, switch="2")[0]
        self.assertFalse({co.MP_MAIN, co.NOTIFICATIONS, co.PAUSE} & set(names))

    def test_made_with_mixer(self):
        """The rows are in the players' archive and the movie beside it; neither without the other."""
        game, _ = self.game(mixer=True)
        own = os.path.join(game, "static.psarc")
        for static, there in ((None, False), (co.write_psarc([(co.DISPLAY_SETTINGS, b"GFX")]), False),
                              (co.write_psarc([(co.MIXER, make_display_settings())]), False),
                              (co.write_psarc([(co.MIXER, make_mixer())]), True)):
            if static is not None:
                with open(own, "wb") as f:
                    f.write(static)
            names, err = self.make(game)
            self.assertEqual(err, "")
            self.assertEqual(co.MIXER in names, there)
            ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
            theirs = co.SevenZip(ps.read("players/cache7.7z")).read(co.OPTIONS).decode()
            self.assertEqual('"guitarVolumePlayer3"' in theirs, there)
            self.assertIn('"rsFrameRate"', theirs)  # (with the overlay's own rows)
            if there:
                self.assertEqual(ps.read(co.MIXER), co.edit_mixer(make_mixer()))
            self.assertNotIn('"guitarVolumePlayer3"', co.SevenZip(ps.read("cache7.7z")).read(co.OPTIONS).decode())
            ps.close()
        self.assertNotIn(co.MIXER, self.make(game, switch="2")[0])  # without the switch

    def test_made_with_menus(self):
        """The players' archive has the Multiplayer menus with the pages, and the main menu's way straight to them;
        the overlay's own archive not."""
        game, _ = self.game()
        names, err = self.make(game)
        self.assertEqual(err, "")
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        theirs = co.SevenZip(ps.read("players/cache7.7z")).read(co.PLAYERS_MENU).decode()
        self.assertEqual(theirs, co.edit_players_options(MP_MENUS))
        self.assertEqual(co.SevenZip(ps.read("cache7.7z")).read(co.PLAYERS_MENU).decode(), MP_MENUS)
        theirs = co.SevenZip(ps.read("players/cache7.7z")).read(co.LAS_MENU).decode()
        self.assertEqual(theirs, co.edit_players_arrangements(co.edit_players_review(LAS_MENUS)))
        self.assertEqual(co.SevenZip(ps.read("cache7.7z")).read(co.LAS_MENU).decode(), LAS_MENUS)
        self.assertEqual(co.SevenZip(ps.read("players/cache7.7z")).read(co.MAIN).decode("latin-1"),
                         co.edit_players_main(self.MAIN_MP % self.ASKS))
        self.assertEqual(co.SevenZip(ps.read("cache7.7z")).read(co.MAIN).decode("latin-1"), self.MAIN_MP % self.ASKS)
        ps.close()

    def test_incomplete_multiplayer_menus_leave_two_players(self):
        """A rebuild without the input rows or the way to them must retire even a previous start's scene."""
        for edition, banks in co.PLAYERS_AUDIO.items():
            for menu, main, failed in ((None, self.MAIN_MP % self.ASKS, co.PLAYERS_MENU),
                                       (MP_MENUS.replace("NameP2", "OtherP2"), self.MAIN_MP % self.ASKS, co.PLAYERS_MENU),
                                       (MP_MENUS, MAIN, co.MAIN)):
                with self.subTest(edition=edition, failed=failed, missing=menu is None):
                    game, tb = self.game(banks=banks)
                    split = os.path.join(game, "Update", co.SPLIT_NAME)
                    self.make(game, edition, switch="")
                    self.assertTrue(os.path.isfile(split))
                    more = [(co.TONE_MANAGER, json.dumps(tb.SETTINGS).encode())]
                    if menu is not None:
                        more.append((co.PLAYERS_MENU, menu.encode()))
                    make_cache(os.path.join(game, "cache.psarc"), main=main, more=more)
                    names, err = self.make(game, edition, switch="")
                    self.assertIn(failed, err)
                    self.assertFalse(os.path.exists(split))
                    self.assertFalse(any(n.startswith(co.PLAYERS_DIR) for n in names))
                    ps = co.Psarc(os.path.join(game, "Update", co.PATCH_NAME))
                    self.assertEqual(ps.names, ["cache4.7z", "cache7.7z"])
                    ps.close()
                shutil.rmtree(game)

    def test_made(self):
        game, tb = self.game()
        import bank_players as bp
        names, err = self.make(game)
        self.assertEqual(err, "")
        self.assertEqual(names[-4:], ["players/audio/mac/core.bnk", "players/audio/mac/init.bnk",
                                      "players/cache7.7z", "Update/game_split.psarc"])
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        self.assertEqual(sorted(ps.names), ["cache4.7z", "cache7.7z", "players/audio/mac/core.bnk",
                                            "players/audio/mac/init.bnk", "players/cache7.7z"])
        init, core, _ = bp.make(tb.init_bank(), tb.core_bank())
        self.assertEqual(ps.read("players/audio/mac/init.bnk"), init)
        self.assertEqual(ps.read("players/audio/mac/core.bnk"), core)
        z = co.SevenZip(ps.read("players/cache7.7z"))
        nodes = json.loads(z.read(co.TONE_MANAGER))["Static"]["ToneManager"]["audio_nodes"]
        self.assertEqual([n["name"] for n in nodes], ["Player_1", "Player_2", "Player_3", "Player_4"])
        # the players' archive is the overlay's: the menu's edits are in it too, and the rest as it was
        self.assertIn("othercable", z.read("manifests/ui_menu_pillar_startup.database.json").decode())
        self.assertEqual(z.read("manifests/zz.json"), b"z" * 70000)
        # and the overlay's own archive has the settings as the game's
        own = co.SevenZip(ps.read("cache7.7z"))
        self.assertEqual(json.loads(own.read(co.TONE_MANAGER)), tb.SETTINGS)
        ps.close()

    def test_session(self):
        """What a song keeps for each player has four entries, the last two as the second; the rest stays."""
        games = {"Song": [{"SongId": "a"}, {"SongId": "b"}], "GamePlayers": [{}, {"X": 1}], "Replay": [{}, {}],
                 "Beats": {"Current": 1, "VisualDensities": [{}, {"Y": 2}]}, "Playnexts": {"Workspaces": [{}, {}]}}
        game, _ = self.game(session={"manifests/games.transient.json": games,
                                     "manifests/tuning.transient.json": {"Tuning": [{"n": 1}, {"n": 2}]}})
        _, err = self.make(game)
        self.assertEqual(err, "")
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        z = co.SevenZip(ps.read("players/cache7.7z"))
        got = json.loads(z.read("manifests/games.transient.json"))
        self.assertEqual([e["SongId"] for e in got["Song"]], ["a", "b", "b", "b"])
        self.assertEqual(got["GamePlayers"], [{}, {"X": 1}, {"X": 1}, {"X": 1}])
        self.assertEqual(got["Beats"], {"Current": 1, "VisualDensities": [{}, {"Y": 2}, {"Y": 2}, {"Y": 2}]})
        self.assertEqual((len(got["Replay"]), got["Playnexts"]), (4, games["Playnexts"]))
        tuning = json.loads(z.read("manifests/tuning.transient.json"))["Tuning"]
        self.assertEqual([e["n"] for e in tuning], [1, 2, 2, 2])
        ps.close()
        with self.assertRaises(ValueError):
            co.edit_players_session('{"Song": [{}]}', ("Song",))

    def test_scene(self):
        """Players 3 and 4 have a place, a camera and a part of the song each, which name each other."""
        game, _ = self.game()
        names, err = self.make(game)
        self.assertEqual(err, "")
        ps = co.Psarc(os.path.join(game, "Update", "game_split.psarc"))
        self.assertEqual(ps.names, [co.SPLIT_SCENE + ".7z"])
        z = co.SevenZip(ps.read(co.SPLIT_SCENE + ".7z"))
        ps.close()
        self.assertEqual(z.read("behaviors/a.lua"), b"a")
        text = z.read(co.SPLIT_SCENE).decode()
        self.assertTrue(text.startswith(self.scene()[:-len("  </entitySet>\n</game>\n")]))
        root = ElementTree.fromstring(text)
        things = {e.get("name"): (e.get("id"), {p.get("name"): p.find("set").get("value") for p in e}) for e in root[0]}
        self.assertEqual(len({i for i, _ in things.values()}), 11)
        for end, player, y in (("C", 3, 2000), ("D", 4, 3000)):
            place, at = things["GuitarReferencePosition" + end]
            self.assertEqual([float(v) for v in at["Position"].split(",")], [0, y, 0])
            camera = things["GRCameraBot" + end][1]["Position"]
            self.assertEqual([float(v) for v in camera.split(",")], [307.5, y - 729.75, 118])
            part = things["GRGame_PlaySong_Flow" + end][1]
            self.assertEqual((part["GameId"], part["mRenderingViewOverwrite"]), (str(player), str(player + 9)))
            self.assertEqual(part["GuitarRefPoint"].replace("-", ""), place)
        with self.assertRaises(ValueError):
            co.edit_players_scene(self.scene().replace("GRCameraBotB", "GRCameraBotX"))

    def test_no_scene(self):
        game, _ = self.game(scene=False)
        names, err = self.make(game)
        self.assertIn("no " + co.SPLIT_ARCHIVE, err)
        self.assertEqual(names[-1], "players/cache7.7z")
        self.assertEqual(os.listdir(os.path.join(game, "Update")), ["patcharchives.psarc"])

    def test_scene_goes(self):
        """Without the switch, and without the overlay, the scene's archive is gone."""
        game, _ = self.game()
        for away in (lambda: self.make(game, switch="2"), lambda: co.remove(game)):
            self.make(game)
            self.assertTrue(os.path.isfile(os.path.join(game, "Update", co.SPLIT_NAME)))
            away()
            self.assertFalse(os.path.exists(os.path.join(game, "Update", co.SPLIT_NAME)))

    def test_not_asked(self):
        game, _ = self.game()
        for switch in ("0", "2"):
            names, err = self.make(game, switch=switch)
            self.assertEqual((err, [n for n in names if n.startswith("players/")]), ("", []))
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        self.assertEqual(ps.names, ["cache4.7z", "cache7.7z"])  # an overlay made again without the switch has none
        ps.close()

    def test_on_by_default(self):
        game, _ = self.game()
        self.assertIn("players/cache7.7z", self.make(game, switch="")[0])

    def test_the_notices_archive_is_not_among_the_players(self):
        """rearmed-mods' Custom Tunings answers for cache4.7z by that name: a players/cache4.7z would pass it by. So the
        one notice has words that hold without an INPUT row too."""
        game, _ = self.game(notices=NOTICES + "37359,Player 2 must use the cable.,,,,,,,\r\n")
        names, err = self.make(game)
        self.assertEqual((err, [n for n in names if n.endswith(".7z")]), ("", ["players/cache7.7z"]))
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        text = co.SevenZip(ps.read("cache4.7z")).read("localization/maingame.csv").decode()
        self.assertIn("37359," + co.MULTIPLAYER_MORE, text)
        self.assertIn("If there is no INPUT row", co.MULTIPLAYER_MORE)
        ps.close()

    def test_a_cache_with_nothing_else_to_change(self):
        game, _ = self.game(modded=True)
        names, err = self.make(game, switch="3")
        self.assertEqual((names, err), (["players/audio/mac/core.bnk", "players/audio/mac/init.bnk",
                                         "players/cache7.7z", "Update/game_split.psarc"], ""))
        ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
        z = co.SevenZip(ps.read("players/cache7.7z"))
        self.assertEqual(len(json.loads(z.read(co.TONE_MANAGER))["Static"]["ToneManager"]["audio_nodes"]), 4)
        ps.close()

    def test_left_out(self):
        # what can't be made costs the players' files alone, with a line saying why
        for kwargs, edition, why in (({"audio": False}, "mac", "no audio.psarc"),
                                     ({"tone": False}, "mac", "no manifests/tonemanager.database.json")):
            game, _ = self.game(**kwargs)
            names, err = self.make(game, edition)
            self.assertIn("players 3 and 4: not in the overlay (%s" % why, err)
            self.assertTrue(names and not [n for n in names if n.startswith("players/")])
            ps = co.Psarc(os.path.join(game, "Update", "patcharchives.psarc"))
            self.assertEqual(ps.names, ["cache4.7z", "cache7.7z"])
            ps.close()
            shutil.rmtree(game)

    def test_banks_that_are_not_the_games(self):
        game, _ = self.game()
        with open(os.path.join(game, "audio.psarc"), "wb") as f:
            f.write(co.write_psarc([("audio/mac/core.bnk", b"BKHD"), ("audio/mac/init.bnk", b"nothing")]))
        names, err = self.make(game)
        self.assertIn("players 3 and 4: not in the overlay (", err)
        self.assertFalse([n for n in names if n.startswith("players/")])


class GameFiles(TmpDir):
    def test_copy_makes_the_overlay(self):
        src = os.path.join(self.tmp, "Rocksmith2014")
        os.makedirs(src)
        for n in ("static.psarc", "songs.psarc"):
            with open(os.path.join(src, n), "wb") as f:
                f.write(b"x")
        make_cache(os.path.join(src, "cache.psarc"))
        dest = os.path.join(self.tmp, "copy")
        progress = gamefiles.Progress(stream=io.StringIO())
        gamefiles.Copier("mac", src, dest, steam=os.path.join(self.tmp, "steam"), progress=progress,
                         is_running=lambda e: False, clone=lambda s, d: False, placement=None).run()
        self.assertTrue(os.path.isfile(os.path.join(dest, "Update", "patcharchives.psarc")))
        self.assertIn("Direct Connect", progress.stream.getvalue())
        self.assertTrue(gamefiles.check(dest)[0])
        # a refresh keeps it (it is not one of the copied files, so never removed as one)
        gamefiles.refresh(dest, progress, is_running=lambda e: False, clone=lambda s, d: False, placement=None)
        self.assertTrue(os.path.isfile(os.path.join(dest, "Update", "patcharchives.psarc")))


def real_caches():
    cands = [os.environ.get("RS_TEST_CACHE", ""),
             os.path.expanduser("~/Library/Application Support/RS Re-ARMed/game/cache.psarc"),
             os.path.expanduser("~/Library/Application Support/RS Re-ARMed/learn-play/game/cache.psarc")]
    return [c for c in cands if c and os.path.isfile(c)]


class RealCache(unittest.TestCase):
    """With the game's own cache.psarc: the overlay is made and reads back."""

    def test_real(self):
        caches = real_caches()
        if not caches:
            self.skipTest("no cache.psarc (set RS_TEST_CACHE)")
        co.psarc_key.use(None, None)  # the game's own archive: its key, from the game next to it
        self.addCleanup(co.psarc_key.use, *TEST_KEY)
        if not co.psarc_key.have_key(*caches):
            self.skipTest("no game next to cache.psarc to read it with (set RS_PSARC_KEY_IMAGE)")
        for cache in caches:
            data, names = co.build(cache)
            if data is None:
                continue  # a cache with the entries already
            self.assertIn(co.OPTIONS, [x.lower() for x in names])  # Adv Display Settings' buttons, and their texts
            tmp = tempfile.mkdtemp(prefix="overlay-real-")
            self.addCleanup(shutil.rmtree, tmp, True)
            p = os.path.join(tmp, "o.psarc")
            with open(p, "wb") as f:
                f.write(data)
            ov, orig = co.Psarc(p), co.Psarc(cache)
            for n in ov.names:
                z, z0 = co.SevenZip(ov.read(n)), co.SevenZip(orig.read(n))
                self.assertEqual(z.order, z0.order)
                changed = sorted(x for x in z0.names() if z.read(x) != z0.read(x))
                self.assertEqual(changed, sorted(x for x in names if x in z0.files))
                for x in changed:
                    self.assertIsNone(co.edit_file(x.lower(), z.read(x)))
            ov.close()
            orig.close()
            static = co.static_of(os.path.dirname(cache))
            if static:  # its lists: Tone Designer's among them, each edited once
                movies = co.plan_movies(static)
                self.assertIn("gfxassets/views/td_songlist.gfx", movies)
                for d in movies.values():
                    self.assertIsNone(co.edit_songs_list(d))
                shown = movies[co.DISPLAY_SETTINGS]  # Adv Display Settings: a locked row greyed, the list scrolled
                self.assertIsNone(co.edit_display_settings(shown))
                for text in ("GREY_CLR_HILITE", "rsPopulateButtons"):
                    self.assertIn(co._as_text(text), shown)
                # SettingsScene's panel, where menu_options.c drags its bar: its height 720 less twice its top
                panel = [k for c, b, e in co._swf_tags(shown) if c == co.DO_INIT_ACTION
                         for k in [as_constants(shown[b + 2:e])] if "BACKGROUND_X" in k]
                self.assertEqual(len(panel), 1)
                k = panel[0]
                self.assertEqual((k["BACKGROUND_X"], k["BACKGROUND_Y"], k["BACKGROUND_WIDTH"],
                                  k["BACKGROUND_HEIGHT"] - 2 * k["BACKGROUND_Y"]),
                                 tuple(native(n) for n in ("PANEL_X", "PANEL_Y", "PANEL_W", "PANEL_H")))
                nsp = movies["gfxassets/views/nsp_songlist.gfx"]  # Nonstop Play's songs, which had no bar
                pools = [(co._as_pool(nsp[b + 2:e]) or [], nsp[b + 2:e]) for c, b, e in co._swf_tags(nsp)
                         if c == co.DO_INIT_ACTION]
                self.assertTrue(any("mShowScrollBar" in p and co._bar_shown(p) in s for p, s in pools))


if __name__ == "__main__":
    unittest.main()
