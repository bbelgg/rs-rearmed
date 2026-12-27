#!/usr/bin/env python3
"""The graphics cards of this PC, and a start on the one the player chose (RS_GRAPHICS_CARD, "Graphics card" in Settings
and switches), for both games and both renderers.

A card is named by its PCI numbers, "10de:1e07", which it keeps in another slot and under another driver; one of two
alike by its place too, "10de:1e07@0000:65:00.0". Without a choice nothing is set, and each renderer takes the card it
always took: Vulkan the first one its loader lists, OpenGL the one the desktop draws with.

    Vulkan      the renderer finds the card by those numbers itself (shims/opengl/src/vk/vk_host.c)
    OpenGL      EGL has no such choice for a window, but each driver takes one from the environment as it is loaded:
                NVIDIA's own __NV_PRIME_RENDER_OFFLOAD (and _PROVIDER, the card's node), Mesa DRI_PRIME. Where both
                drivers are installed the first that takes the desktop has it, NVIDIA's being asked first, so for a card
                of Mesa's EGL is given Mesa's alone (__EGL_VENDOR_LIBRARY_FILENAMES)

before_start sets that up for a run. A card that isn't in the PC any more is as no choice. And as an OpenGL that can't
start would leave the game without a window, it is tried first, in a process of its own (rs_cards.py --try-opengl, the
session's display and a context like the game's): where that fails, OpenGL is left to choose for itself. The game's
log says which it was.

The window can be on a screen of another card: the driver then hands each picture over to it.
"""
import glob
import os
import re
import subprocess
import sys

KEY = "RS_GRAPHICS_CARD"
AUTOMATIC = "auto"  # (the environment's word for no choice: over the one in Settings and switches)
CARD = re.compile(r"([0-9a-f]{4}):([0-9a-f]{4})(?:@([0-9a-f]{4,8}:[0-9a-f]{2}:[0-9a-f]{2}\.[0-7]))?")
MAKERS = {"10de": "NVIDIA", "1002": "AMD", "8086": "Intel"}
IDS = ("/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids")
MESA_EGL = ("/etc/glvnd/egl_vendor.d", "/usr/share/glvnd/egl_vendor.d")
# What says which card draws, a desktop's own hint for a laptop's menu entry too (PrefersNonDefaultGPU): the player's
# choice goes before them. __VK_LAYER_NV_optimus hides the other cards from Vulkan
OTHERS = ("DRI_PRIME", "__NV_PRIME_RENDER_OFFLOAD", "__NV_PRIME_RENDER_OFFLOAD_PROVIDER", "__VK_LAYER_NV_optimus",
          "__GLX_VENDOR_LIBRARY_NAME")


def _word(path):
    try:
        with open(path, encoding="ascii", errors="replace") as f:
            return f.read().strip().lower()
    except OSError:
        return ""


def cards(sysfs="/sys"):
    """The graphics cards a game can draw on: [{"id": "10de:1e07", "at": "0000:65:00.0", "driver": "nvidia", "node":
    "/dev/dri/renderD129" or ""}], by their place. Those on PCI with a driver that draws: not a server's display chip,
    nor a card handed to a virtual machine."""
    found = {}
    for node in glob.glob(os.path.join(sysfs, "class", "drm", "renderD*")):
        device = os.path.realpath(os.path.join(node, "device"))
        at = os.path.basename(device)
        vendor, number = _word(os.path.join(device, "vendor")), _word(os.path.join(device, "device"))
        card = "%s:%s" % (vendor[2:], number[2:])
        if _word(os.path.join(device, "class")).startswith("0x03") and CARD.fullmatch("%s@%s" % (card, at)):
            found[at] = {"id": card, "at": at, "node": "/dev/dri/" + os.path.basename(node),
                         "driver": os.path.basename(os.path.realpath(os.path.join(device, "driver")))}
    return [found[at] for at in sorted(found)]


def name(card, ids=IDS):
    """A card's name by its numbers ("10de:1e07"): "NVIDIA GeForce RTX 2080 Ti", from the system's list of PCI
    devices, for a card that isn't in the PC too; the numbers where the list isn't there or doesn't have it."""
    vendor, _, number = card[:9].partition(":")
    maker, model, mine = MAKERS.get(vendor, ""), "", False
    for path in ids:
        try:
            with open(path, encoding="utf-8", errors="replace") as f:
                for line in f:
                    if line.startswith(vendor + "  "):
                        mine, maker = True, maker or line[6:].strip()
                    elif mine and line.startswith("\t" + number + "  "):
                        model = line[7:].strip()
                        break
                    elif mine and line[:1] not in ("\t", "#", "\n"):
                        break
        except OSError:
            continue
        if model:
            break
    if not model:
        return "%s graphics (%s)" % (maker, card[:9]) if maker else card[:9]
    inner = re.search(r"\[(.+)\]", model)  # ("TU102 [GeForce RTX 2080 Ti Rev. A]": the chip, and what it is sold as)
    return "%s %s" % (maker, re.sub(r" Rev\. \w+$", "", inner.group(1) if inner else model))


def choices(value="", found=None, named=name):
    """[(title, value)] for the page: each card of this PC, two alike with their places; and VALUE, the one set, where
    it isn't here now. A choice that says a place a card like it no longer has is that card (find): so VALUE stands for
    it."""
    found = cards() if found is None else found
    ids = [c["id"] for c in found]
    here, pairs = find(value, found), []
    for c in found:
        alike = ids.count(c["id"]) > 1
        v = "%s@%s" % (c["id"], c["at"]) if alike else c["id"]
        pairs.append(("%s (%s)" % (named(c["id"]), c["at"]) if alike else named(c["id"]), value if c is here else v))
    if value and not here:
        pairs.append(("%s (not found)" % (named(value) if valid(value) else value), value))
    return pairs


def valid(value):
    return bool(CARD.fullmatch(value))


def find(value, found):
    """The card of FOUND that VALUE names: the one at its place, else the first like it. None: not here."""
    m = CARD.fullmatch(value or "")
    alike = [c for c in found if m and c["id"] == "%s:%s" % m.group(1, 2)]
    return next((c for c in alike if c["at"] == m.group(3)), alike[0] if alike else None)


def opengl_environment(card, folders=MESA_EGL):
    """What has the system's OpenGL draw on CARD: the variables for its driver."""
    if card["driver"] == "nvidia":
        env = {"__NV_PRIME_RENDER_OFFLOAD": "1"}
        if card["node"]:
            env["__NV_PRIME_RENDER_OFFLOAD_PROVIDER"] = card["node"]
        return env
    env = {"DRI_PRIME": "pci-" + re.sub(r"[:.]", "_", card["at"])}
    files = [f for d in folders for f in sorted(glob.glob(os.path.join(d, "*.json")))]
    mesa = [f for f in files if "mesa" in os.path.basename(f)]
    if mesa and len(files) > len(mesa):  # (another maker's driver is there too)
        env["__EGL_VENDOR_LIBRARY_FILENAMES"] = mesa[0]
    return env


def opengl_starts(env, run=subprocess.run):
    """Whether OpenGL starts with ENV on this session's display."""
    try:
        return run([sys.executable, "-I", os.path.abspath(__file__), "--try-opengl"], env=env, timeout=15,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
    except (OSError, subprocess.SubprocessError):
        return False


def before_start(env, notes, value=None, found=None, starts=None, named=name):
    """ENV set up for a game's start on the card VALUE names (ENV's own RS_GRAPHICS_CARD before it), and NOTES told."""
    value = env.get(KEY) or value or ""
    if not value or value == AUTOMATIC:
        return
    found = cards() if found is None else found
    card = find(value, found)
    if not card:
        # (said in the environment: Learn & Play's program reads options.env itself, and what is set there goes first)
        env[KEY] = AUTOMATIC
        notes.append("[graphics] the graphics card chosen, %s, isn't in this PC now: the game takes one by itself "
                     "(%s=%s)" % (named(value) if valid(value) else "which is none", KEY, value))
        return
    alike = [c for c in found if c["id"] == card["id"]]
    env[KEY] = value if len(alike) == 1 else "%s@%s" % (card["id"], card["at"])  # (Vulkan's the same of two alike)
    notes.append("[graphics] the graphics card chosen: %s, at %s (%s=%s)" % (named(card["id"]), card["at"], KEY, value))
    trial = {k: v for k, v in env.items() if k not in OTHERS}
    for k, v in opengl_environment(card).items():
        if k != "__EGL_VENDOR_LIBRARY_FILENAMES" or not trial.get(k):  # (a system's own list of drivers stays)
            trial[k] = v
    if (starts or opengl_starts)(trial):
        for k in OTHERS:
            env.pop(k, None)
        env.update(trial)
    else:
        env.pop("__VK_LAYER_NV_optimus", None)
        notes.append("[graphics] OpenGL doesn't start on it with this desktop: where OpenGL draws, it takes a card by "
                     "itself")


def try_opengl():
    """0 when a compatibility context can be had on the session's display, through EGL as the game's: Wayland's, else
    X11's. (A process of its own: a driver reads its variables once, and one that crashes does it here.)"""
    import ctypes
    p, i = ctypes.c_void_p, ctypes.c_int
    egl = ctypes.CDLL("libEGL.so.1")
    for fn, res, args in (("eglGetPlatformDisplay", p, [ctypes.c_uint, p, p]), ("eglInitialize", i, [p, p, p]),
                          ("eglBindAPI", i, [ctypes.c_uint]), ("eglChooseConfig", i, [p, p, p, i, p]),
                          ("eglCreateContext", p, [p, p, p, p])):
        getattr(egl, fn).restype, getattr(egl, fn).argtypes = res, args

    def ints(*v):
        return (i * len(v))(*v)
    for variable, library, connect, platform in (
            ("WAYLAND_DISPLAY", "libwayland-client.so.0", "wl_display_connect", 0x31D8),
            ("DISPLAY", "libX11.so.6", "XOpenDisplay", 0x31D5)):
        if not os.environ.get(variable):
            continue
        try:
            opened = getattr(ctypes.CDLL(library), connect)
        except (OSError, AttributeError):
            continue
        opened.restype, opened.argtypes = p, [ctypes.c_char_p]
        native = opened(None)
        display = egl.eglGetPlatformDisplay(platform, native, None) if native else None
        if not display or not egl.eglInitialize(display, None, None) or not egl.eglBindAPI(0x30A2):  # EGL_OPENGL_API
            return 1
        config, n = p(), i()
        # a window's (EGL_SURFACE_TYPE, EGL_WINDOW_BIT), for desktop OpenGL (EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT)
        want = ints(0x3033, 0x0004, 0x3040, 0x0008, 0x3038)
        if not egl.eglChooseConfig(display, want, ctypes.byref(config), 1, ctypes.byref(n)) or not n.value:
            return 1
        # EGL_CONTEXT_OPENGL_PROFILE_MASK: a compatibility context
        return 0 if egl.eglCreateContext(display, config, None, ints(0x30FD, 0x0002, 0x3038)) else 1
    return 1


if __name__ == "__main__":
    if sys.argv[1:] == ["--try-opengl"]:
        code = try_opengl()
        sys.stdout.flush()
        os._exit(code)  # (no driver's own end: the answer is known)
    for c in cards():
        print("%s@%s  %s, by %s" % (c["id"], c["at"], name(c["id"]), c["driver"]))
