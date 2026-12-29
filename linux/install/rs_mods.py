"""The installer's third-party mods: optional mods from other projects, installed and updated from their own releases.
The Mac installer's rules (tools/installer/ThirdPartyMods.swift) and its list (tools/installer/mods.json). Nothing here
runs unless the player asks for it, but for one question at the window's start: whether a mod that is installed has a
newer release.

A mod's release has mod.json (its version, and each download's name, size and SHA-256) and mod.json.sig, the mod's
signature of it. The download is the mod's own app, an AppImage, which puts its library into the games' mods folders
itself (APP --install --home DIR), and keeps a copy of itself for the applications menu (APP --menu). AGENTS.md ("What
the installer takes of a mod's release") has what the mods hold to.

    rs_install.py mods                 what the page says of each mod
    rs_install.py mods --install ID    what its button does

The page itself is rs_gui.py's (ModsPage).
"""
import base64
import functools
import glob
import hashlib
import http.client
import json
import os
import re
import shutil
import subprocess
import tempfile
import threading
import time
import urllib.request

import rs_install
import rs_settings

FORMAT = 1  # of mod.json: a release in another is for a later installer
PUBLIC_DER = bytes.fromhex("302a300506032b6570032100")  # (what comes before an Ed25519 public key's 32 bytes in its DER)
VERSION = re.compile(r"[0-9]+(\.[0-9]+){1,3}")
GAME_NAMES = {"mac": "Rocksmith 2014 for Mac", "learn-play": "Rocksmith 2014 Learn & Play"}


class Refused(Exception):
    """Why a mod can't be looked up or installed, in the player's words."""


class Cancelled(Exception):
    pass


# --- the list, and a mod's release ---------------------------------------------------------------------------

def list_file():
    return os.path.join(rs_install.TOOLS or "", "installer", "mods.json")


def mods():
    """The mods of the list that have an app for Linux; none when the list isn't there."""
    try:
        with open(list_file(), encoding="utf-8") as f:
            return [m for m in json.load(f)["mods"] if m.get("app_linux")]
    except (OSError, ValueError, KeyError):
        return []


def others():
    """The mods the list only knows, which nothing here installs: for the ones that no longer work."""
    try:
        with open(list_file(), encoding="utf-8") as f:
            return json.load(f).get("others", [])
    except (OSError, ValueError):
        return []


def installable(mod):
    return "public_key" in mod


def text(mod):
    return mod.get("text_linux") or mod["text"]


def is_version(v):
    return isinstance(v, str) and bool(VERSION.fullmatch(v))


def parts_of(url, limit, timeout):
    """URL's bytes in parts, LIMIT at most; ends with a None when they can't be had."""
    try:
        got = 0
        with urllib.request.urlopen(url, timeout=timeout) as answer:
            good = getattr(answer, "status", None) in (None, 200)  # (a file's has none)
            while good:
                part = answer.read(1 << 16)
                if not part:
                    return
                got += len(part)
                good = got <= limit
                if good:
                    yield part
    except (OSError, ValueError, http.client.HTTPException):
        pass
    yield None


def fetch(url, limit, timeout=15):
    """URL's bytes, LIMIT at most, or None when they can't be had."""
    parts = list(parts_of(url, limit, timeout))
    return None if None in parts else b"".join(parts)


def download(url, limit, path, cancelled):
    """URL written to PATH; whether it could be had. Cancelled at once, a stalled one too: the thread that waits for the
    network is left to its timeout. An OSError is the disk's."""
    ended = []

    def work():
        try:
            with open(path, "wb") as f:
                for part in parts_of(url, limit, 20):
                    if part is None or cancelled():
                        ended.append(False)
                        return
                    f.write(part)
            ended.append(True)
        except OSError as e:
            ended.append(e)
    thread = threading.Thread(target=work, daemon=True)
    thread.start()
    while thread.is_alive() and not cancelled():
        thread.join(0.05)
    if cancelled():
        raise Cancelled()
    if isinstance(ended[0], OSError):
        raise ended[0]
    return ended[0]


def openssl_too_old():
    """What to tell a player whose openssl can't check a signature (Ed25519 of a file is from OpenSSL 3), else None."""
    try:
        said = subprocess.run(["openssl", "version"], capture_output=True, text=True, timeout=20).stdout.strip()
    except (OSError, subprocess.SubprocessError):
        return "Mods can't be checked without the openssl program. Install the openssl package, then try again."
    m = re.match(r"OpenSSL (\d+)\.", said)
    if m and int(m.group(1)) >= 3:
        return None
    return "Mods can't be checked here: that needs OpenSSL 3, and this system has %s. Get the mod from its page." % (
        said or "another openssl")


def signature_is_good(data, sig, key):
    """SIG (base64) is the signature of DATA by KEY's owner (base64, an Ed25519 public key)."""
    try:
        raw_sig, raw_key = (base64.b64decode(x.strip(), validate=True) for x in (sig, key))
    except ValueError:
        return False
    if len(raw_sig) != 64 or len(raw_key) != 32:
        return False
    with tempfile.TemporaryDirectory(prefix="rs-mods-") as d:
        paths = [os.path.join(d, n) for n in ("key", "data", "sig")]
        for path, what in zip(paths, (PUBLIC_DER + raw_key, data, raw_sig)):
            with open(path, "wb") as f:
                f.write(what)
        try:
            return subprocess.run(["openssl", "pkeyutl", "-verify", "-pubin", "-keyform", "DER", "-inkey", paths[0],
                                   "-rawin", "-in", paths[1], "-sigfile", paths[2]], capture_output=True,
                                  timeout=20).returncode == 0
        except (OSError, subprocess.SubprocessError):
            return False


def the_file(release):
    """The release's download for this PC, or None."""
    return next((f for f in release["files"] if f.get("system") == "linux" and f.get("machine") == rs_install.MACHINE),
                None)


def is_release(release, mod):
    """RELEASE has the shape this installer reads, and is MOD's."""
    if not (isinstance(release, dict) and release.get("format") == FORMAT and release.get("mod") == mod["id"]
            and is_version(release.get("version")) and isinstance(release.get("files"), list)
            and all(isinstance(f, dict) for f in release["files"])):
        return False
    f = the_file(release)
    return f is None or (
        isinstance(f.get("name"), str) and re.fullmatch(r"[A-Za-z0-9_][A-Za-z0-9._-]*\.AppImage", f["name"]) is not None
        and type(f.get("size")) is int and 0 < f["size"] < 1 << 30
        and isinstance(f.get("sha256"), str) and re.fullmatch(r"[0-9a-fA-F]{64}", f["sha256"]) is not None
        and isinstance(f.get("needs"), dict) and all(is_version(v) for v in f["needs"].values()))


def latest(mod):
    """The mod's newest release (its mod.json), or Refused. The version is the one the mod's signature covers, not what
    the page says: an old release put in a new one's place is an old version here, and no update."""
    old = openssl_too_old()
    if old:
        raise Refused(old)
    at = mod["page"] + "/releases/latest/download/mod.json"
    data = fetch(at, 1 << 20)
    sig = fetch(at + ".sig", 4096) if data is not None else None
    if data is None or sig is None:
        raise Refused("Its newest version could not be looked up. Check the internet connection, or try again later.")
    try:
        good = signature_is_good(data, sig, mod["public_key"])
    except OSError as e:  # (no room for the files openssl reads)
        raise Refused("Its newest version could not be checked: %s." % (e.strerror or e))
    if not good:
        raise Refused("Its newest version could not be verified, so it can't be installed from here.")
    try:
        release = json.loads(data)
    except ValueError:
        release = None
    if not is_release(release, mod):
        raise Refused("This installer can't install its newest version. Update the installer, or get the mod from its "
                      "page.")
    if the_file(release) is None:
        raise Refused("Its newest version has nothing for this PC (%s)." % rs_install.MACHINE)
    return release


# --- what is installed ---------------------------------------------------------------------------------------

def library_version(path, tag):
    """The version in the library at PATH: "" for one that doesn't say, None when there is no library."""
    try:
        with open(path, "rb") as f:
            data = f.read()
    except FileNotFoundError:
        return None
    except OSError:
        return ""
    at = data.find(tag.encode())
    if at < 0:
        return ""
    at += len(tag)
    v = data[at:at + 32].split(b"\0", 1)[0].decode("utf-8", "replace")
    return v if is_version(v) else ""


def games(mod, home):
    """[(game, the mod's version in it as library_version gives it)] of the games in HOME."""
    return [(game, library_version(os.path.join(folder, "mods", mod["library"] + ".so"), mod["version_tag"]))
            for game, folder in (("mac", home), ("learn-play", os.path.join(home, "learn-play")))
            if os.path.isdir(os.path.join(folder, "game"))]


def app(mod):
    """Where the mod's app keeps itself for the applications menu (its --menu); a mod the list only knows has none."""
    return os.path.join(rs_install.data_folder(), mod["app_linux"]) if mod.get("app_linux") else ""


# --- a mod that this RS Re-ARMed breaks ----------------------------------------------------------------------
#
# A mod's "oldest" in mods.json is the oldest version that works from RS Re-ARMed "since" on (tools/installer/
# mods_known.py). The game starts without an older one (rc_mods.c); its start (told_too_old) and the installer's window
# ask the player to update or remove it.

def is_too_old(mod, version):
    """"": the library doesn't say its version, so it is an old one."""
    return bool(mod.get("oldest")) and (not version or rs_install.version_is_newer(mod["oldest"], version))


def is_broken(mod, home):
    return any(v is not None and is_too_old(mod, v) for _, v in games(mod, home))


def shown(home):
    """The page's mods: the ones it installs, and another one only when the game starts without it."""
    return mods() + [m for m in others() if is_broken(m, home)]


def broken(home):
    """[(mod, the release that mends it, or None)] of the installed mods the game starts without. With none, nothing is
    asked of the network."""
    out = []
    for mod in shown(home):
        if is_broken(mod, home):
            release = None
            if installable(mod):
                try:
                    release = latest(mod)
                except Exception:  # noqa: BLE001  (whatever it is: the page says why, and the mod can be removed)
                    pass
            out.append((mod, release if release and update_fits(mod, home, release) else None))
    return out


def too_old_in(folder, env=None):
    """The names of the mods in the edition's FOLDER that its game starts without. ENV: what the game starts with; by
    itself the environment and the FOLDER's saved settings, where Load mods at startup may be off or the mod be one of
    Mods turned off (RS_MODS_OFF, read as rc_mods.c does: with the suffix or without, in any case)."""
    env = rs_settings.start_environment(folder, os.environ)[0] if env is None else env
    if env.get("RS_LOAD_MODS") == "0" or env.get("RS_MODS_PATH"):
        return []
    off = {name.strip().lower() for name in env.get("RS_MODS_OFF", "").split(",")}
    out = []
    for mod in mods() + others():
        if off & {mod["library"].lower(), mod["library"].lower() + ".so"}:
            continue
        v = library_version(os.path.join(folder, "mods", mod["library"] + ".so"), mod["version_tag"])
        if v is not None and is_too_old(mod, v):
            out.append(" ".join(t for t in (mod["name"], v) if t))
    return out


def told_too_old(folder, ask=None):
    """The start's word to the player before a game that leaves a mod out. True: the player goes to the installer's window
    instead. From a terminal the word is in it, and the game starts. Nothing waits longer than a minute for an answer.
    (The Mac's: rc_mods_tell.h.)"""
    names = too_old_in(folder)
    if not names:
        return False
    one = len(names) == 1
    title = "%s %s with this version of RS Re-ARMed" % (", ".join(names), "doesn't work" if one else "don't work")
    said = "The game starts without %s. Update or remove %s in the RS Re-ARMed installer." % (("it",) * 2 if one else
                                                                                             ("them",) * 2)
    if rs_install.on_terminal() or not rs_install.have_window():
        rs_install.tell("%s. %s" % (title, said), error=False, seconds=60)
        return False
    if ask is None:
        import rs_gui
        ask = rs_gui.ask
    return ask(title, said, "Update or Remove…", "Play Without It" if one else "Play Without Them", 60)


def trashed(path):
    """PATH in the desktop's trash; where there is none for it, beside itself under a name no game loads."""
    try:
        if subprocess.run(["gio", "trash", path], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL, timeout=20).returncode == 0 and not os.path.lexists(path):
            return
    except (OSError, subprocess.SubprocessError):
        pass
    os.replace(path, path + ".removed")


def remove(mod, home):
    """The mod's library out of every game that has it, the one for an Android phone too (rs_android.py: the next copy to
    the phone takes it from there). Its settings and its own app stay."""
    refuse_running()
    for folder in [os.path.join(h, m) for h in (home, os.path.join(home, "learn-play")) for m in ("mods", "android/mods")]:
        path = os.path.join(folder, mod["library"] + ".so")
        if os.path.lexists(path):
            try:
                trashed(path)
            except OSError as e:
                raise Refused("%s could not be removed: %s." % (path, e.strerror or e))


def app_env(unpack_in, **more):
    """What a mod's AppImage is started with. UNPACK_IN: a folder of this user's alone, where it unpacks itself instead of
    being mounted, which needs FUSE. Never in /tmp, as it would by itself: the folder's name there can be foretold, and it
    runs files it finds in it, so another user of the PC could put theirs there first (and a /tmp may not allow
    programs)."""
    env = {k: v for k, v in os.environ.items()
           if k not in ("APPIMAGE", "APPDIR", "ARGV0", "OWD", "APPIMAGE_EXTRACT_AND_RUN")}  # (this AppImage's)
    if unpack_in:
        env.update(APPIMAGE_EXTRACT_AND_RUN="1", TMPDIR=unpack_in)
    env.update(APPIMAGELAUNCHER_DISABLE="1", **more)  # (AppImageLauncher asks nothing of an app already in its place)
    return env


def has_fuse():
    return os.access("/dev/fuse", os.R_OK | os.W_OK) and bool(shutil.which("fusermount3") or shutil.which("fusermount"))


def app_version(path):
    """The version an AppImage says it is, in its desktop entry; None when there is no file there, "" when it doesn't
    say (it is damaged), "unknown" when that couldn't be looked at."""
    try:
        st = os.stat(path)
    except OSError:
        return None
    try:
        return _app_version(path, st.st_mtime_ns, st.st_size)
    except (OSError, subprocess.TimeoutExpired):
        return "unknown"


@functools.lru_cache(maxsize=16)
def _app_version(path, _mtime, _size):
    with tempfile.TemporaryDirectory(prefix="rs-mods-") as d:
        try:
            # (the AppImage's own runtime does this, without FUSE, and starts nothing of the app)
            subprocess.run([path, "--appimage-extract", "*.desktop"], cwd=d, env=app_env(None), stdin=subprocess.DEVNULL,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=20)
            root = os.path.join(d, "squashfs-root")
            for name in sorted(os.listdir(root)):
                if name.endswith(".desktop"):
                    with open(os.path.join(root, name), encoding="utf-8", errors="replace") as f:
                        m = re.search(r"^X-AppImage-Version=(.*)$", f.read(), re.M)
                    if m and is_version(m.group(1).strip()):
                        return m.group(1).strip()
        except OSError:  # (no program, or it took nothing out)
            pass
    return ""


# --- what the page says of a mod -----------------------------------------------------------------------------

class Status:
    """TEXT; ACTION, the button: "", "Install", "Update" or "Get the App"; BLOCKED: the text says what comes first;
    BROKEN: the game starts without the version that is installed."""

    def __init__(self, text, action="", blocked=False, broken=False):
        self.text, self.action, self.blocked, self.broken = text, action, blocked, broken


def status(mod, home, release=None, problem=None):
    """RELEASE: the mod's newest (None: not known, for the reason PROBLEM, or not asked yet)."""
    newer_than = rs_install.version_is_newer
    there = games(mod, home)
    if not there:
        return Status("Install the game first.")
    have = [(g, v) for g, v in there if v is not None]
    lack = [g for g, v in there if v is None]

    def known(v):
        return v or "An unknown version"
    if not have:
        said = "Not installed"
    elif not lack and len({v for _, v in have}) == 1:
        said = "%s installed" % known(have[0][1])
    else:
        said = ", ".join(["%s installed in %s" % (known(v), GAME_NAMES[g]) for g, v in have]
                         + ["not in %s" % GAME_NAMES[g] for g in lack])
    # (said of the installed version, before what there is to do about it)
    fails = ""
    if any(is_too_old(mod, v) for _, v in have):
        fails = " The installed version doesn't work with RS Re-ARMed %s or later, so the game starts without it." % mod["since"]
    if not installable(mod):
        return Status(said + "." + fails, broken=bool(fails))
    if release is None:
        return Status("%s.%s %s" % (said, fails, problem or "Looking for its newest version…"), broken=bool(fails))
    new = release["version"]
    # The mod's project has yet to release a version that works. (A newer one someone has got elsewhere is as below.)
    if is_too_old(mod, new) and not any(newer_than(v, new) for _, v in have):
        return Status(said + "." + (fails + " No version that works is out yet." if fails else
                                    " Its newest version (%s) doesn't work with RS Re-ARMed %s or later."
                                    % (new, mod["since"])), broken=bool(fails))
    # (a library newer than the release, which someone built or got elsewhere, stays: the mod's app leaves it too)
    old = [g for g, v in have if not v or newer_than(new, v)]
    newer = any(v and newer_than(v, new) for _, v in have)
    kept = app_version(app(mod))
    old_app = kept if is_version(kept) and not newer and newer_than(new, kept) else None
    action = "Update" if old else "Install" if lack else "Get the App" if not kept else "Update" if old_app else ""
    if old or lack:
        said += ", %s available" % new
    elif not kept:
        said += ", but its app is %s" % ("missing" if kept is None else "damaged")
    elif newer:
        said += ", newer than the latest release (%s)" % new
    elif old_app:
        said += ", but its app is version %s" % old_app
    else:
        said += ", the latest version"
    said += "." + fails
    ours, needs = rs_install.version(build=False), the_file(release)["needs"]
    for g in old + lack if action else ():
        # (this installer's version, which is what both games start with: the menu's copy is made this one)
        if g in needs and is_version(ours) and newer_than(needs[g], ours):
            return Status("%s It needs RS Re-ARMed %s or later, and this is %s. Get the new version first." % (
                said, needs[g], ours), action, True, bool(fails))
    return Status(said, action, broken=bool(fails))


def updates(home):
    """[(mod, release)] of the mods that are installed and have a newer release this PC can take: what the window offers
    at its start. Without a mod installed nothing is asked of the network. Those the game starts without are asked about
    on their own (broken)."""
    found = []
    for mod in mods():
        if any(v is not None for _, v in games(mod, home)) and not is_broken(mod, home):
            try:
                release = latest(mod)
            except Exception:  # noqa: BLE001  (whatever it is: nothing to offer, and the page says why)
                continue
            if update_fits(mod, home, release):
                found.append((mod, release))
    return found


def update_fits(mod, home, release):
    s = status(mod, home, release)
    return s.action == "Update" and not s.blocked


def any_installed(home):
    return any(v is not None for mod in mods() for _, v in games(mod, home))


# --- installing ----------------------------------------------------------------------------------------------

def refuse_running():
    if rs_install.game_running() or rs_install.game_running("learn-play"):
        raise Refused("The game is running. Quit it and try again.")


def run_app(path, *args):
    """(whether it went well, what it said). PATH is in a folder of this user's alone, where it unpacks itself."""
    try:
        done = subprocess.run([path, *args], env=app_env(os.path.dirname(path)), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, timeout=180, cwd=os.path.dirname(path))
    except subprocess.TimeoutExpired:
        return False, "it did not finish."
    except OSError as e:
        return False, "%s." % (e.strerror or e)
    return done.returncode == 0, done.stdout.decode("utf-8", "replace").strip() or "it gave no reason."


def install(mod, home, release, placing=lambda: None, cancelled=lambda: False):
    """The mod's app downloaded and checked, told to install its library, then kept in the applications menu. PLACING is
    called when files start to move, after which it can't be cancelled. The library is a file the app renames into
    place, so a failure before the menu leaves what was there."""
    f = the_file(release)
    refuse_running()
    kept = app(mod)
    try:
        # (beside the kept copy: a /tmp may not allow programs)
        os.makedirs(os.path.dirname(kept), exist_ok=True)
        for left in glob.glob(os.path.join(glob.escape(os.path.dirname(kept)), ".download-*")):
            if time.time() - os.path.getmtime(left) > 86400:  # (an installer ended in the middle of one)
                shutil.rmtree(left, ignore_errors=True)
        with tempfile.TemporaryDirectory(prefix=".download-", dir=os.path.dirname(kept)) as d:
            path = os.path.join(d, f["name"])
            if not download("%s/releases/download/v%s/%s" % (mod["page"], release["version"], f["name"]), f["size"], path,
                            cancelled):
                raise Refused("The download failed. Check the internet connection, or try again later.")
            # Before anything of it is run
            digest = hashlib.sha256()
            with open(path, "rb") as whole:
                for block in iter(lambda: whole.read(1 << 20), b""):
                    digest.update(block)
            if os.path.getsize(path) != f["size"] or digest.hexdigest() != f["sha256"].lower():
                raise Refused("The download is damaged or was changed, so it was not opened. Try again.")
            os.chmod(path, 0o755)
            if app_version(path) not in (release["version"], "", "unknown"):  # (one that can't start says so below)
                raise Refused("What was downloaded is not %s %s." % (mod["name"], release["version"]))
            placing()
            if cancelled():
                raise Cancelled()
            refuse_running()
            good, said = run_app(path, "--install", "--home", home)
            if not good:
                raise Refused("%s could not install itself: %s" % (mod["name"], said))
            # (a newer app than the release's stays)
            if not rs_install.version_is_newer(app_version(kept) or "0", release["version"]):
                run_app(path, "--menu")
                if app_version(kept) != release["version"]:  # (what it exits with doesn't tell)
                    if os.path.exists(kept + ".new"):
                        os.remove(kept + ".new")  # (its copy, cut short)
                    raise Refused("The mod is installed, but its app could not be added to the applications menu. Check "
                                  "that the disk has free space, then try again.")
    except OSError as e:
        raise Refused("The mod could not be installed: %s." % (e.strerror or e))
    finally:
        try:
            os.rmdir(os.path.dirname(kept))  # (only when it is empty: nothing was installed)
        except OSError:
            pass


def open_app(mod, home):
    """The mod's app, on this HOME (both apps read RS_NATIVE_HOME); whether it started."""
    unpack_in = None
    if not has_fuse():
        unpack_in = os.path.join(os.path.dirname(app(mod)), "unpacked")
        try:
            os.makedirs(unpack_in, mode=0o700, exist_ok=True)
            os.chmod(unpack_in, 0o700)
        except OSError:
            return False
    return rs_install.spawn([app(mod)], env=app_env(unpack_in, RS_NATIVE_HOME=home))


# --- without the window --------------------------------------------------------------------------------------

def command(args, out):
    """`mods`, `mods --install ID` and `mods --remove ID`. 0: done, or nothing to do; 1: refused, with the reason."""
    home = rs_install.home_folder(args.home)
    if args.remove is not None:
        known = [m for m in mods() + others() if any(v is not None for _, v in games(m, home))]
        mod = next((m for m in known if m["id"] == args.remove), None)
        if mod is None:
            raise rs_install.Failure("There is no mod %s installed. There is: %s"
                                     % (args.remove, ", ".join(m["id"] for m in known) or "none"))
        try:
            remove(mod, home)
        except Refused as e:
            raise rs_install.Failure("%s: %s" % (mod["name"], e))
        out.write("%s: removed. The game starts without it.\n" % mod["name"])
        return 0
    listed = shown(home) if args.install is None else mods()
    if args.install is None:
        out.write("Third-party mods, not part of RS Re-ARMed. Install one: mods --install NAME. Remove one: "
                  "mods --remove NAME\n")
    elif args.install not in [m["id"] for m in listed]:
        raise rs_install.Failure("There is no mod %s here. There is: %s" % (args.install,
                                                                         ", ".join(m["id"] for m in listed)))
    for mod in listed:
        if args.install not in (None, mod["id"]):
            continue
        release = problem = None
        try:
            release = latest(mod) if installable(mod) else None
        except Refused as e:
            problem = str(e)
        s = status(mod, home, release, problem)
        if args.install is None:
            out.write("%s: %s\n  %s\n  %s\n" % (mod["id"], s.text, text(mod), mod["page"]))
            continue
        if problem or s.blocked or not games(mod, home):
            raise rs_install.Failure("%s: %s" % (mod["name"], s.text))
        if s.action:
            try:
                install(mod, home, release)
            except Refused as e:
                raise rs_install.Failure(str(e))
            except KeyboardInterrupt:  # (main's words for it are a setup's)
                raise rs_install.Failure("Stopped.", 130)
        out.write("%s: %s\n" % (mod["name"], status(mod, home, release).text))
    return 0
