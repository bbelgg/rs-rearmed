"""The game on an Android phone (a beta), from the installer: the app built on this PC from the player's own installed game
(android/build_lp.py, build_mac.py) and put on their phone over USB (android/deploy.py). Either game, once it is set up:

    rs_install.py android [--learn-play] [--accept-licence] [--no-phone] [--jobs N] [--progress-lines]

    1. the tools, the first time: Google's NDK (its compiler) and platform-tools (adb), from Google, checked by their
       SHA-256. They come under Google's licence, which is the player's to accept: in the window, in the terminal, or with
       --accept-licence. The project may not pass them on, so no package of it has them
    2. the build: the game translated and compiled for the phone's processor, and the app packed and signed with a key of
       the player's own. The app's own parts, the same for everyone, are ready-made in the AppImage (build_lp.py --make-parts)
    3. the phone: connected, with USB debugging on and this PC allowed (the window says each step, and it goes on by itself);
       the app installed or updated, and the game's files copied, those that are new. The saves on the phone stay

--no-phone ends after the build. What it adds to the home:

    android/     tools/ (the NDK's files the build runs, adb), learn-play/ and mac/ (the builds; elsewhere where the game
                 itself is built elsewhere: build_folder), and android-signing-key.json, to be kept: Android takes an update from the same key alone

x86-64 PCs alone: Google has no NDK for Linux on arm64.
"""
import contextlib
import os
import re
import shutil
import socket
import stat
import subprocess
import sys
import time
import signal
import urllib.request
import zipfile

import rs_lp
import rs_places

FOLDER = "android"
KEY = "android-signing-key.json"  # (pack_apk.py's)
GOOGLE = "https://dl.google.com/android/repository/"
TERMS = "https://developer.android.com/studio/terms"
NDK_TOP = "android-ndk-r30/"
LLVM = "toolchains/llvm/prebuilt/linux-x86_64/"
# {the folder in tools/: (the file, its size, its SHA-256)}: the NDK that build_lp.py takes, and platform-tools 37.0.3
TOOLS = {"ndk": ("android-ndk-r30-linux.zip", 738633529, "753611f410d002cfcd3f3dc2ef49aad532089d3180b436c060a90bf0fcb64df2"),
         "platform-tools": ("platform-tools_r37.0.3-linux.zip", 9571024,
                            "214548146cadb2ca3508143d8a1d4be4c59de5bb837253e3ede89ed74cf450d1")}
TOOLS_ROOM = 1300 << 20  # the download, and what is kept of it beside it
# Of the NDK's 2.3 GB, what a build for this one processor runs and reads (NDK_TOP and LLVM off)
NDK_FILES = re.compile(r"(source\.properties|NOTICE|NOTICE\.toolchain)$")
LLVM_FILES = re.compile(
    r"bin/(clang|clang\+\+|clang-\d+|lld|ld|ld\.lld|llvm-ar|llvm-ranlib|llvm-strip|llvm-objcopy)$"
    r"|lib/(?!liblldb|libclang|LLVMPolly)[^/]+\.so[.\d]*$|lib/[^/]+-linux-[^/]+/|lib/clang/\d+/include/"
    r"|lib/clang/\d+/lib/linux/(aarch64/|[^/]*aarch64-android)"
    r"|sysroot/usr/include/(?!(arm|i686|x86_64|riscv64)-linux-android)"
    r"|sysroot/usr/lib/aarch64-linux-android/([^/]+|30/[^/]+)$")
SAMSUNG = "On a Samsung, turn Auto Blocker off first (Settings > Security and privacy), as it blocks USB debugging."
GUIDE = {
    "phone-connect": ("Connect your phone",
                      "Turn on USB debugging on the phone: Settings > About phone, tap the build number seven times, then "
                      "Developer options > USB debugging. " + SAMSUNG + " Then connect the phone to this computer with a USB "
                      "cable that carries data, and unlock it. The rest goes on by itself."),
    "phone-allow": ("Allow this computer on the phone",
                    "The phone asks whether to allow USB debugging from this computer. Unlock it and tap Allow. If nothing "
                    "is asked, unplug the cable and plug it in again. The rest goes on by itself."),
    "phone-locked": ("Unlock your phone",
                     "The phone is locked, and the game can't be copied to it like that. Unlock it. The rest goes on by itself."),
    "phone-offline": ("The phone isn't answering",
                      "Unlock the phone, and unplug the cable and plug it in again. The rest goes on by itself."),
    "phone-permission": ("This computer may not use the phone yet",
                         "Linux keeps the phone's USB connection from you. Install your distribution's Android udev rules "
                         "(Ubuntu and Debian: android-sdk-platform-tools-common; Arch: android-udev), then unplug the cable "
                         "and plug it in again. The rest goes on by itself."),
    "phone-several": ("More than one phone is connected",
                      "Leave only the phone that should get the game connected (%(names)s). The rest goes on by itself."),
    "phone-install": ("Look at the phone",
                      "The app is being installed. If the phone asks whether to install it or to send it for a check, "
                      "allow the install. Sending it is up to you: the app has nothing of the game in it. Keep the phone "
                      "unlocked and connected until this is done."),
}


def rsi():
    import rs_install
    return rs_install


def Failure(msg, code=1):
    return rsi().Failure(msg, code)


# --- what this build has, and where ------------------------------------------------------------------------------------

def scripts():
    """android/ with the builds and deploy.py: beside this file in the AppImage, or the repository's; or None."""
    here = os.path.dirname(os.path.abspath(__file__))
    for p in (os.path.join(here, "android"), os.path.join(here, "..", "..", "android")):
        if os.path.isfile(os.path.join(p, "deploy.py")):
            return os.path.normpath(p)
    return None


def parts():
    """The app's ready-made parts: $RS_ANDROID_PARTS, the AppImage's usr/lib/rs-rearmed/android, or the repository's
    build/android/parts; or None."""
    here = os.path.dirname(os.path.abspath(__file__))
    for p in (os.environ.get("RS_ANDROID_PARTS"), os.path.join(here, "..", "..", "lib", "rs-rearmed", FOLDER),
              os.path.join(here, "..", "..", "build", "android", "parts")):
        if p and os.path.isdir(p):
            return os.path.abspath(p)
    return None


def app_name(lp):
    """The app's name on the phone (build_lp.py, build_mac.py: label)."""
    return "RS Re-ARMed Learn & Play" if lp else "RS Re-ARMed Mac"


def edition(lp):
    return "learn-play" if lp else "mac"


def offered(lp):
    """This build can make the chosen game's app, on this PC."""
    p = parts()
    return bool(rsi().MACHINE == "x86_64" and scripts() and p and os.path.isfile(os.path.join(p, edition(lp), "parts.json")))


def folder(home):
    return os.path.join(home, FOLDER)


def key_folder(home, game_home):
    """Where the signing key is: the game's own android/ (android/build_lp.py's default) when it has one, else HOME's, which
    is both games'."""
    own = folder(game_home)
    return own if os.path.isfile(os.path.join(own, KEY)) else folder(home)


def mods(home, lp):
    """The names of the mods that go to the phone with the game: android/deploy.py's MODS."""
    there = os.path.join(folder(rs_lp.home_of(home) if lp else home), "mods")
    return sorted(n[:-3] for n in os.listdir(there) if n.endswith(".so") and n[0] != ".") if os.path.isdir(there) else []


def build_folder(home, lp):
    """$RS_BUILD_DIR/android/EDITION when that is set, else beside the game's own build where its setup was given another
    folder for it (the window's Build folder, rs_lp.kept_build_dir), else in HOME. One that is there already stays."""
    top, own = os.environ.get("RS_BUILD_DIR"), os.path.join(folder(home), edition(lp))
    if not top or top == rs_places.HOME:
        kept = None if top or os.path.isdir(own) else rs_lp.kept_build_dir(rs_lp.home_of(home) if lp else home)
        top = os.path.dirname(kept) if kept and os.path.isdir(os.path.dirname(kept)) else None
    return os.path.join(os.path.abspath(top), FOLDER, edition(lp)) if top else own


# --- Google's tools ----------------------------------------------------------------------------------------------------

def tool(home, name):
    return os.path.join(folder(home), "tools", name)


def tool_here(home, name):
    """NAME is unpacked whole, and is the one TOOLS has now."""
    try:
        with open(os.path.join(tool(home, name), ".complete"), encoding="utf-8") as f:
            return f.read().strip() == TOOLS[name][2]
    except OSError:
        return False


def tools_missing(home):
    return [n for n in TOOLS if not tool_here(home, n)]


def download_size(home):
    return sum(TOOLS[n][1] for n in tools_missing(home))


def licence(timeout=15, limit=4 << 20):
    """The text of the licence both come under, as Google's own list of packages has it now; None when it can't be had."""
    try:
        with urllib.request.urlopen(GOOGLE + "repository2-3.xml", timeout=timeout) as r:
            text = r.read(limit).decode("utf-8")
    except (OSError, ValueError):
        return None
    m = re.search(r'<license id="android-sdk-license"[^>]*>(.*?)</license>', text, re.S)
    import html
    return html.unescape(m.group(1)).strip() if m else None


def agreed(args, home):
    """The player has accepted Google's licence for what is to be downloaded; a Failure when not."""
    if getattr(args, "accept_licence", False):
        return
    if args.progress_lines or not sys.stdin.isatty():
        raise Failure("The Android tools come under Google's licence (%s), which is yours to accept: --accept-licence says that "
                      "you do." % TERMS, 2)
    print("%s\n\nTo build the app this PC needs Google's Android tools (%d MB, downloaded from Google once). They come under the "
          "licence above, also at %s" % (licence() or "(The licence's text couldn't be loaded.)", download_size(home) // 10**6, TERMS))
    if input("Do you accept it? Type yes or no: ").strip().lower() != "yes":
        raise Failure("Not accepted: nothing was downloaded.", 2)


def fetch(name, dest, told, urlopen=urllib.request.urlopen):
    """TOOLS' file NAME into DEST, from where a stopped download left off, checked. TOLD: how many bytes are here."""
    url, size, sha = GOOGLE + TOOLS[name][0], TOOLS[name][1], TOOLS[name][2]
    part = dest + ".part"
    for again in (False, True):
        at = os.path.getsize(part) if os.path.isfile(part) else 0
        if at > size:
            os.remove(part)
            at = 0
        if at < size:
            ask = urllib.request.Request(url, headers={"Range": "bytes=%d-" % at} if at else {})
            try:
                with urlopen(ask, timeout=60) as r:
                    if at and r.status != 206:  # (the whole of it, then)
                        at = 0
                    with open(part, "ab" if at else "wb") as f:
                        while True:
                            b = r.read(1 << 20)
                            if not b:
                                break
                            f.write(b)
                            at += len(b)
                            told(at)
            except OSError as e:
                raise Failure("The download of %s stopped (%s). Check the network and try again: it goes on from there."
                              % (TOOLS[name][0], getattr(e, "reason", None) or e))
        if os.path.getsize(part) < size:
            raise Failure("The download of %s ended early. Try again: it goes on from there." % TOOLS[name][0])
        if rs_lp.sha256(part) == sha:
            os.replace(part, dest)
            return
        os.remove(part)
    raise Failure("%s isn't the file expected (its SHA-256), twice. Try again later." % url)


def ndk_wants(name):
    """Where a file of the NDK's archive goes in tools/ndk, or None for one that no build here reads."""
    if not name.startswith(NDK_TOP) or name.endswith("/"):
        return None
    rel = name[len(NDK_TOP):]
    if NDK_FILES.match(rel) or (rel.startswith(LLVM) and LLVM_FILES.match(rel[len(LLVM):])):
        return rel
    return None


def platform_tools_wants(name):
    rel = name[len("platform-tools/"):] if name.startswith("platform-tools/") else ""
    return rel if rel in ("adb", "NOTICE.txt", "source.properties", "lib64/libc++.so") else None


WANTS = {"ndk": ndk_wants, "platform-tools": platform_tools_wants}


def unpack(name, archive, dest):
    """What a build needs of ARCHIVE into DEST, whole or not at all."""
    new = dest + ".new"
    shutil.rmtree(new, ignore_errors=True)
    top = os.path.realpath(new)
    with zipfile.ZipFile(archive) as z:
        for m in z.infolist():
            rel = WANTS[name](m.filename)
            if not rel:
                continue
            target = os.path.join(new, rel)
            if not os.path.realpath(target).startswith(top + os.sep):
                raise Failure("%s has a file outside its folder: %s" % (archive, m.filename))
            os.makedirs(os.path.dirname(target), exist_ok=True)
            mode = m.external_attr >> 16
            if stat.S_ISLNK(mode):
                to = z.read(m).decode()
                if not os.path.realpath(os.path.join(os.path.dirname(target), to)).startswith(top + os.sep):
                    raise Failure("%s has a link out of its folder: %s" % (archive, m.filename))
                os.symlink(to, target)
                continue
            with z.open(m) as f, open(target, "wb") as out:
                shutil.copyfileobj(f, out, 1 << 20)
            os.chmod(target, 0o755 if mode & 0o111 else 0o644)
    with open(os.path.join(new, ".complete"), "w", encoding="utf-8") as f:
        f.write(TOOLS[name][2] + "\n")
    shutil.rmtree(dest, ignore_errors=True)
    os.rename(new, dest)


def get_tools(args, home, progress):
    missing = tools_missing(home)
    if not missing:
        return
    agreed(args, home)
    progress.say("== Getting Google's Android tools (once)")
    top = os.path.join(folder(home), "tools")
    os.makedirs(top, exist_ok=True)
    room(top, TOOLS_ROOM, "Google's Android tools")
    total, before = download_size(home), 0
    for name in missing:
        archive = os.path.join(top, TOOLS[name][0])
        fetch(name, archive, lambda n: progress((before + n) / total * 0.9, "Downloading Google's Android tools… %d of %d MB"
                                                % ((before + n) // 10**6, total // 10**6)))
        before += TOOLS[name][1]
        progress(before / total * 0.9, "Unpacking Google's Android tools…")
        unpack(name, archive, tool(home, name))
        os.remove(archive)
        progress.say("%s: in %s" % (TOOLS[name][0], tool(home, name)))


def room(where, need, what):
    free = rs_lp.free_bytes(where)
    if free < need:
        raise Failure("There isn't enough free space for %s in %s: %.1f GB free, about %.1f GB needed."
                      % (what, where, free / 1e9, need / 1e9), 4)


# --- the phone ---------------------------------------------------------------------------------------------------------

def adb_program(home):
    """The adb deploy.py takes too: the PC's own, whose server may be running, else the one downloaded."""
    return shutil.which("adb") or os.path.join(tool(home, "platform-tools"), "adb")


class Adb:
    """adb, whose server is ended when this started it."""

    def __init__(self, program):
        self.program = program
        with socket.socket() as s:
            s.settimeout(1)
            self.ours = s.connect_ex(("127.0.0.1", int(os.environ.get("ANDROID_ADB_SERVER_PORT") or 5037))) != 0
        # (nothing of ours held open by it: it stays when this ends in the middle)
        subprocess.run([program, "start-server"], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, cwd="/")

    def run(self, *args):
        return subprocess.run([self.program, *args], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True, errors="replace").stdout

    def devices(self):
        """{serial: its state (device, unauthorized, offline, no permissions...)}"""
        return dict(line.split("\t", 1) for line in self.run("devices").splitlines() if "\t" in line)

    def prop(self, serial, name):
        return self.run("-s", serial, "shell", "getprop", name).strip()

    def locked(self, serial):
        """Its lock screen is up (an app started behind it doesn't run). A phone that doesn't say so isn't."""
        return bool(re.search(r"\bisKeyguardShowing=true|\bmKeyguardShowing=true", self.run("-s", serial, "shell", "dumpsys", "window")))

    def wake(self, serial):
        self.run("-s", serial, "shell", "input", "keyevent", "WAKEUP")

    def close(self):
        if self.ours:
            self.run("kill-server")


def what_now(there):
    """(the serial that is ready or None, the guide's code for what the player has to do, its words' values)"""
    if not there:
        return None, "phone-connect", {}
    if len(there) > 1:
        return None, "phone-several", {"names": ", ".join(sorted(there))}
    (serial, state), = there.items()
    if state == "device":
        return serial, None, {}
    code = "phone-allow" if state in ("unauthorized", "authorizing") else \
        "phone-permission" if state.startswith("no permissions") else "phone-offline"
    return None, code, {}


def wait_for_phone(adb, guide, clock=time.sleep):
    """The one phone that is connected, allowed and unlocked: the window says what is missing until there is one. A build is
    long enough for a phone to lock itself."""
    wanted = os.environ.get("RS_ANDROID_DEVICE")  # (a test's)
    woken = None
    while True:
        there = adb.devices()
        if wanted:
            there = {s: v for s, v in there.items() if s == wanted}
        serial, code, values = what_now(there)
        if serial and adb.locked(serial):
            if woken != serial:  # (once: its screen comes on, to be seen)
                adb.wake(serial)
                woken = serial
            serial, code = None, "phone-locked"
        if serial:
            guide.clear()
            return serial
        guide(code, **values)
        clock(1.5)


def phone_check(adb, serial):
    sdk, abis = adb.prop(serial, "ro.build.version.sdk"), adb.prop(serial, "ro.product.cpu.abilist")
    name = " ".join(x for x in (adb.prop(serial, "ro.product.manufacturer"), adb.prop(serial, "ro.product.model")) if x) or serial
    if sdk.isdigit() and int(sdk) < 30:
        raise Failure("%s has Android %s, and the game needs Android 11 or later." % (name, adb.prop(serial, "ro.build.version.release")))
    if abis and "arm64-v8a" not in abis.split(","):
        raise Failure("%s has no 64-bit ARM processor (%s), which the game is built for." % (name, abis))
    return name


# --- all of it ---------------------------------------------------------------------------------------------------------

class Part:
    """A stretch of the whole's progress, for a step that counts from 0 to 1."""

    def __init__(self, progress, start, end):
        self.progress, self.start, self.end = progress, start, end
        self.lines, self.stream, self.say = False, progress.stream, progress.say

    def __call__(self, fraction, label):
        self.progress(self.start + (self.end - self.start) * min(max(fraction, 0.0), 1.0), label)


def child(argv, progress, run_child):
    return (run_child or rs_lp.lines_through)([sys.executable, "-I"] + argv, progress)


def installed(home, lp):
    return rs_lp.installed(rs_lp.home_of(home)) if lp else rsi().set_up(home)


def can_build(home, lp):
    """A Failure where the build would only find out after the download that it can't be done."""
    game_home, where = rs_lp.home_of(home) if lp else home, folder(home)
    if any(ch.isspace() for ch in where):
        raise Failure("The app can't be made with RS Re-ARMed in a folder with a space in its path (%s): Google's build tools "
                      "can't be used there." % home, 2)
    out = build_folder(home, lp)
    if any(ch.isspace() for ch in out):
        raise Failure("The app can't be built in a folder with a space in its path (%s). Choose another build folder "
                      "(RS_BUILD_DIR in a terminal)." % out, 2)
    if not lp:
        return
    if rs_lp.build_away(game_home):
        raise Failure("The app is built from the files that Learn & Play was built with, and %s isn't there now. Connect its disk, "
                      "then try again. If you no longer have it, click Install Again first." % rs_lp.build_away(game_home), 3)
    made = rs_lp.build_dir(game_home)
    if rs_places.build_deleted(game_home) or not os.path.exists(os.path.join(made, "venv", "bin", "python")):
        raise Failure("The app is built from the files that Learn & Play was built with, and they aren't there any more. Choose Game: "
                      "Learn & Play in the installer, turn \"Delete build files after install\" off and click Install Again. Then "
                      "put the game on the phone.", 3)


def menus(home, lp, progress, run_child=None):
    """The copy's menus made by this version, as the game's next start here would make them (rs_lp.start_game,
    rs_install.prepare): they go to the phone, and the app has this version's program. Learn & Play's program here is linked
    again first, as the copy's menus are its own too."""
    r = rsi()
    import rs_settings
    game_home = rs_lp.home_of(home) if lp else home
    with r.one_game(game_home, edition(lp) if lp else None, by_name=True, setup=True):
        host = None
        if lp:
            with contextlib.suppress(r.Failure):  # (a build without Learn & Play's program: the one here stays, with its menus)
                host = rs_lp.host_dir()
            if host and (rs_lp.relink_needed(game_home, host) or rs_lp.linked(game_home).get("crt") != rs_lp.crt_wanted(game_home, host)):
                rs_lp.relink(game_home, host, progress, r.version(), run_child)
        players = os.environ.get("RS_MODS_PLAYERS") or rs_settings.read_options(game_home).get("RS_MODS_PLAYERS", "")
        said, r.starting.said = r.starting.said, True  # (no game starts, so no notification that one does)
        try:
            note = r.menu_overlay(game_home, edition=edition(lp), players=players in ("", "3", "4"), older=lp and not host)
        finally:
            r.starting.said = said
    if note:
        progress.say(note)


def build(home, lp, args, progress, run_child=None):
    game_home = rs_lp.home_of(home) if lp else home
    out = build_folder(home, lp)
    progress.say("== Building the Android app")
    gamefiles, _ = rsi().the_tools()
    cfg = gamefiles._flat_toml(os.path.join(rsi().TOOLS, "targets", "win-x86" if lp else "mac-x64", "target.toml"))
    os.makedirs(out, exist_ok=True)
    kept = sum(os.path.getsize(os.path.join(d, f)) for d, _, n in os.walk(out) for f in n if os.path.isfile(os.path.join(d, f)))
    room(out, cfg["build_disk_bytes"] - kept, "the build")
    argv = [os.path.join(scripts(), "build_lp.py" if lp else "build_mac.py"), "--progress-lines", "--parts", parts(),
            "--home", game_home, "--build", out, "--ndk", tool(home, "ndk"), "--key", key_folder(home, game_home)]
    code = child(argv + (["--jobs", str(args.jobs)] if args.jobs else []), progress, run_child)
    if code:
        raise Failure("The app was not built (see above). Try again to go on from where it stopped.", code)


def to_phone(home, lp, progress, guide, run_child=None):
    game_home = rs_lp.home_of(home) if lp else home
    progress.say("== Putting the game on the phone")
    os.environ["ANDROID_HOME"] = os.path.join(folder(home), "tools")  # (where deploy.py finds adb)
    adb = Adb(adb_program(home))
    try:
        progress(0.0, "Waiting for the phone…")
        serial = wait_for_phone(adb, guide)
        progress.say("the phone: %s" % phone_check(adb, serial))
        deploy = [os.path.join(scripts(), "deploy.py"), "--progress-lines", "--edition", "lp" if lp else "mac", "--home", game_home,
                  "--build", build_folder(home, lp), "-s", serial]
        progress(0.02, "Installing the app…")
        for step, start, end in (("install", 0.02, 0.05), ("files", 0.05, 1.0)):
            wait_for_phone(adb, guide)  # (it can lock itself while it checks the app)
            guide("phone-install")
            code = child(deploy + [step], Part(progress, start, end), run_child)
            if code:
                raise Failure("The game is not on the phone yet (see above). Try again to go on from where it stopped.", code)
        guide.clear()
    finally:
        adb.close()


def run(args, run_child=None):
    r = rsi()
    home = r.home_folder(args.home)
    lp = args.learn_play
    if not offered(lp):
        raise Failure("The Android app is made on x86-64 PCs alone, as Google has no build tools for others." if r.MACHINE != "x86_64" else
                      "This copy of RS Re-ARMed was made without the Android app's parts.", 2)
    if not installed(home, lp):
        raise Failure("Install %s on this computer first: the app is built from it." % r.game_name(edition(lp) if lp else None), 3)
    can_build(home, lp)
    gamefiles, _ = r.the_tools()
    gamefiles.GUIDE.update(GUIDE)
    progress, guide = gamefiles.Progress(args.progress_lines), gamefiles.Guide(args.progress_lines)

    def stop(*_):
        raise KeyboardInterrupt
    before = signal.signal(signal.SIGTERM, stop), signal.signal(signal.SIGHUP, stop)
    try:
        menus(home, lp, Part(progress, 0.0, 0.0), run_child)
        get_tools(args, home, Part(progress, 0.0, 0.1))
        build(home, lp, args, Part(progress, 0.1, 0.6), run_child)
        if args.no_phone:
            return 0
        to_phone(home, lp, Part(progress, 0.6, 1.0), guide, run_child)
    finally:
        signal.signal(signal.SIGTERM, before[0]), signal.signal(signal.SIGHUP, before[1])
    progress.say("The game is on the phone. Keep %s: without it Android takes no update of the app, and removing the app "
                 "removes the saves in it." % os.path.join(key_folder(home, rs_lp.home_of(home) if lp else home), KEY))
    return 0
