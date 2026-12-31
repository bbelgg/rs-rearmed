#!/usr/bin/env python3
"""Learn & Play's Android app, from the owner's installed Learn & Play to an APK and the files that go with it, in one
command, on x86-64 Linux:

    build_lp.py [--home DIR] [--build DIR] [--ndk DIR] [--sdk DIR] [--jdk DIR] [--sdl DIR] [--key DIR] [--jobs N] [--test]
    build_lp.py --parts DIR --ndk DIR [--home DIR] [--build DIR] [--key DIR] [--jobs N] [--progress-lines]
    build_lp.py --make-parts DIR [--build DIR] [--ndk DIR] [--sdk DIR] [--jdk DIR] [--sdl DIR] [--jobs N]

  1. the tools, found and checked: the NDK, r30; the Android SDK's build-tools and a platform; a JDK; SDL 3's Android
     package, which is downloaded once and checked by its SHA-256
  2. the C (make -C linux android-lp): Learn & Play's program without the game, the renderer, the app's own library
  3. the game: its code image and DLLs translated, compiled for arm64 and linked (linux/install/lp_build_linux.py, the
     Linux edition's build with the NDK as its compiler): the long part, about 10 minutes the first time, and resumable
  4. the APK, packed and signed with a key of the owner's own (pack_apk.py)

What is made already and still fits is not made again: a second run with nothing changed does nothing.

--home   the installed Learn & Play (default ~/.local/share/rs-rearmed/learn-play): it is only read, except that the
         signing key is made in its android/ the first time (--key: another folder). Keep that key: Android takes an
         update of the app from the same key alone, and removing the app removes the saves in it
--build  the build folder (default $RS_BUILD_DIR/android/learn-play, else build/android/learn-play), about 2 GB while it
         builds and 0.6 GB after. In its out/: learn-play.apk, which has nothing of the game in it, and files/, which
         has: the game's library and its image, for the owner's own device alone (deploy.py files)
--test   an app that reads switches from <home>/debug.env (deploy.py, RS_ANDROID_DEBUG_ENV)

--make-parts   steps 1 and 2 and the app's Java alone, into DIR/learn-play (the Mac game's: DIR/mac): the parts of the app that
         are the same for every owner, with nothing of a game in them. The Linux AppImage carries them (linux/Makefile, ANDROID_PARTS)
--parts  the folder of such parts, taken in the place of steps 1 and 2: then the NDK is all the PC needs, with no SDK, JDK, make or
         OpenGL headers. The installer's Android button builds with it (linux/install/rs_android.py)
--progress-lines   "progress F LABEL" lines, for the installer's window

The NDK and SDK are Google's, under a licence that is the owner's to accept: this script downloads neither. The Mac game's
app is build_mac.py's, which has what is that game's own and runs this for the rest (Edition, below).
Exit status: 0 done, 1 failed, 130 stopped (the next run goes on from there).
"""
import argparse
import glob
import hashlib
import json
import os
import shlex
import shutil
import signal
import subprocess
import sys
import time
import urllib.request
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, ROOT)  # (in the AppImage, linux/install's files are in the folder over this one)
sys.path.insert(0, os.path.join(ROOT, "linux", "install"))
sys.path.insert(0, HERE)
import android_settings  # noqa: E402
import deploy  # noqa: E402
import lp_build_linux as lbl  # noqa: E402
import pack_apk  # noqa: E402
import rs_lp  # noqa: E402

NDK = "30.0.16248370"  # r30
NDK_CLANG = "ad535f0b6fc303edba958b51636169ff0291c6e36463236c99ff8abcaa34247c"  # its clang's SHA-256, x86-64 Linux's
SDL = ("https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-devel-3.4.22-android.zip",
       "803fe14168ce74c638b16a1188d845e893cc52f934795af4cd934861907c3907", "SDL3-3.4.22.aar")
API = 30
ABI = "arm64-v8a"


PROGRESS = None  # (gamefiles.Progress: main's)


def say(msg):
    PROGRESS.say(msg) if PROGRESS else print(msg, flush=True)


def fail(msg):
    sys.exit("%s: %s" % (os.path.basename(sys.argv[0]) or "build_lp.py", msg))


def run(cmd, log, what, **kw):
    os.makedirs(os.path.dirname(log), exist_ok=True)
    with open(log, "w") as f:
        r = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, **kw)
    if r.returncode:
        with open(log, errors="replace") as f:
            tail = f.read().splitlines()
        bad = [x for x in tail if "error" in x.lower() or "***" in x][:12] or tail[-20:]
        fail("%s failed; the log is %s:\n%s" % (what, log, "\n".join(bad)))


# --- the tools -------------------------------------------------------------------------------------------------------

def ask(what, found, wrong):
    """The first folder of FOUND with nothing WRONG; else, at a terminal, the one its owner names."""
    why = []
    for d in found:
        if d and os.path.isdir(d):
            w = wrong(d)
            if not w:
                return os.path.abspath(d)
            why.append("%s: %s" % (d, w))
    for w in why:
        say(w)
    while sys.stdin.isatty():
        d = os.path.expanduser(input("%s: its folder (empty: stop): " % what).strip())
        if not d:
            break
        w = wrong(d)
        if not w:
            return os.path.abspath(d)
        say("%s: %s" % (d, w))
    fail("no %s (android/README.md says what to install)" % what)


def ndk_wrong(d):
    try:
        with open(os.path.join(d, "source.properties")) as f:
            rev = [x.split("=")[1].strip() for x in f if x.startswith("Pkg.Revision")][0]
    except (OSError, IndexError):
        return "no NDK there"
    if rev != NDK:
        return "NDK %s, and the build is made for r30 (%s)" % (rev, NDK)
    clang = os.path.join(ndk_bin(d), "clang")
    if not os.path.isfile(clang):
        return "not the NDK for x86-64 Linux"
    if lbl.sha256_file(os.path.realpath(clang)) != NDK_CLANG:
        return "its clang isn't r30's: a damaged download"
    return " ".join(["its path has a space"] if " " in os.path.abspath(d) else [])


def ndk_bin(d):
    return os.path.join(os.path.abspath(d), "toolchains", "llvm", "prebuilt", "linux-x86_64", "bin")


def sdk_wrong(d):
    for f in ("build-tools/*/aapt2", "build-tools/*/d8", "platforms/android-*/android.jar"):
        if not glob.glob(os.path.join(d, f)):
            return "no %s in it (the SDK's build-tools and a platform, 36 or later)" % f
    return ""


def jdk_wrong(d):
    return "" if os.path.isfile(os.path.join(d, "bin", "javac")) else "no bin/javac in it: a JDK, 11 or later"


def sdl_package(given, build):
    """SDL 3's AAR, unpacked: GIVEN, or its release downloaded once."""
    if given:
        if not os.path.isfile(os.path.join(given, "classes.jar")):
            fail("--sdl: no classes.jar in %s: SDL3-<version>.aar, unpacked" % given)
        return os.path.abspath(given)
    url, sha, aar = SDL
    d = os.path.join(build, "sdl", aar[:-4])
    if os.path.isfile(os.path.join(d, ".complete")):
        return d
    z = os.path.join(build, "sdl", os.path.basename(url))
    os.makedirs(os.path.dirname(z), exist_ok=True)
    if not (os.path.isfile(z) and lbl.sha256_file(z) == sha):
        say("SDL 3's Android package, once: " + url)
        with urllib.request.urlopen(url, timeout=60) as r, open(z, "wb") as f:
            shutil.copyfileobj(r, f)
        if lbl.sha256_file(z) != sha:
            os.remove(z)
            fail("SDL's package isn't the one expected (its SHA-256): deleted")
    shutil.rmtree(d, ignore_errors=True)
    with zipfile.ZipFile(z) as outer, outer.open(aar) as f, zipfile.ZipFile(f) as inner:
        inner.extractall(d)
    open(os.path.join(d, ".complete"), "w").close()
    return d


def tools(a):
    env = os.environ.get
    if a.parts:
        a.ndk = ask("Android NDK r30 (%s)" % NDK, [a.ndk or env("ANDROID_NDK_HOME")], ndk_wrong)
        return
    guess = [env("ANDROID_HOME"), env("ANDROID_SDK_ROOT"), os.path.expanduser("~/Android/Sdk")]
    a.sdk = ask("Android SDK", [a.sdk] if a.sdk else guess, sdk_wrong)
    a.ndk = ask("Android NDK r30 (%s)" % NDK, [a.ndk] if a.ndk else
                [env("ANDROID_NDK_HOME"), env("ANDROID_NDK_ROOT"), os.path.join(a.sdk, "ndk", NDK)], ndk_wrong)
    javac = shutil.which("javac")
    a.jdk = ask("JDK", [a.jdk] if a.jdk else
                [env("JAVA_HOME"), javac and os.path.dirname(os.path.dirname(os.path.realpath(javac)))], jdk_wrong)
    for t in ("make", "pkg-config", "curl", "tar", "nm"):
        if not shutil.which(t):
            fail("%s is needed: install it with your distribution's package manager" % t)
    if not os.path.isfile("/usr/include/GL/glext.h"):
        fail("OpenGL's headers are needed (Fedora: mesa-libGL-devel; Ubuntu: libgl-dev)")
    a.sdl = sdl_package(a.sdl or env("RS_SDL_AAR"), a.build)


# --- the steps -------------------------------------------------------------------------------------------------------

def digest(files, *more):
    """A hash of FILES' contents and of what else decides a step's result."""
    h = hashlib.sha256(json.dumps(more, sort_keys=True).encode())
    for f in files:
        h.update(("%s\0%s\n" % (os.path.basename(f), lbl.sha256_file(f) if os.path.isfile(f) else "-")).encode())
    return h.hexdigest()


class Step:
    """What a step was made from, kept beside the build: as long as that and its results stand, it isn't run again."""

    def __init__(self, build, name, key, results):
        self.path, self.key, self.results = os.path.join(build, "." + name), key, results

    def done(self):
        return lbl.read_json(self.path) == self.key and all(os.path.exists(r) for r in self.results)

    def start(self):
        if os.path.exists(self.path):
            os.remove(self.path)

    def end(self):
        lbl.write_json(self.path, self.key)


def copy_changed(src, dst):
    if not (os.path.isfile(dst) and lbl.sha256_file(src) == lbl.sha256_file(dst)):
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(src, dst + ".tmp")
        os.replace(dst + ".tmp", dst)


def step_host(a, ed):
    """The game's host object with its link script, the renderer's libraries and the APK's own library, by the Linux edition's
    Makefile (android.mk)."""
    out = os.path.join(a.build, "host-test" if a.test else "host")  # (make doesn't see the switch change)
    sys_ = os.path.join(out, "sys")
    sdl = os.path.join(a.sdl, "prefab", "modules")
    sdl_so = os.path.join(sdl, "SDL3-shared", "libs", "android." + ABI, "libSDL3.so")
    for d in ("GL", "KHR"):  # the system's OpenGL headers, without the rest of its /usr/include
        for f in glob.glob(os.path.join("/usr/include", d, "*.h")):
            copy_changed(f, os.path.join(sys_, "include", d, os.path.basename(f)))
    pc = "Name: sdl3\nDescription: SDL 3's Android package\nVersion: 3\nCflags: -I%s\nLibs: -L%s -lSDL3\n" % (
        os.path.join(sdl, "SDL3-Headers", "include"), os.path.dirname(sdl_so))
    os.makedirs(os.path.join(sys_, "pkgconfig"), exist_ok=True)
    with open(os.path.join(sys_, "pkgconfig", "sdl3.pc"), "w") as f:
        f.write(pc)
    b = ndk_bin(a.ndk)
    flags = " --target=aarch64-linux-android%d -isystem %s%s" % (
        API, os.path.join(sys_, "include"), " -DRS_ANDROID_TEST" if a.test else "")
    env = dict(os.environ, PKG_CONFIG_LIBDIR=os.path.join(sys_, "pkgconfig"), CC=b + "/clang" + flags,
               CXX=b + "/clang++" + flags, LD=b + "/ld.lld", AR=b + "/llvm-ar", RANLIB=b + "/llvm-ranlib")
    env.pop("PKG_CONFIG_PATH", None)
    say("The app's C and the renderer (make)")
    run(["make", "-j%d" % (a.jobs or os.cpu_count() or 4), "-C", os.path.join(ROOT, "linux"), "OUT=" + out, "PYTHON=" + sys.executable,
         ed.target], os.path.join(a.build, "logs", "host.log"), "the app's C", env=env)
    copy_changed(sdl_so, os.path.join(out, "libSDL3.so"))
    if "libc++_shared.so" in ed.libs:
        copy_changed(os.path.join(b, "..", "sysroot", "usr", "lib", "aarch64-linux-android", "libc++_shared.so"),
                     os.path.join(out, "libc++_shared.so"))
    return out


APP_LIBS = ("android/libmain.so", "libRSOpenGL.so", "libRSSystemGL.so", "libSDL3.so")  # the APK's, of step_host's (and Edition.libs)
APP_PARTS = ("base.apk", "classes.dex")


def version():
    with open(os.path.join(ROOT, "VERSION")) as f:
        return f.read().strip()


def step_app(a, ed, host):
    """app/: the APK's parts that are the same for every owner: its manifest and resources (base.apk), its Java (classes.dex)
    and lib/, its native libraries, stripped."""
    app = os.path.join(a.build, "app")
    libs = [os.path.join(host, f) for f in APP_LIBS + ed.libs]
    src = [os.path.join(HERE, f) for f in ("build_common.sh", "app/AndroidManifest.xml")] + \
        sorted(glob.glob(os.path.join(HERE, "app", "java", "**", "*.java"), recursive=True)) + \
        sorted(glob.glob(os.path.join(HERE, "app", "res", "*", "*")))
    accent = android_settings.EDITIONS[ed.id]["accent"]
    s = Step(a.build, "app-parts", digest(libs + src, version(), accent, ed.label, ed.manifest, a.sdk, a.jdk,
                                          lbl.sha256_file(os.path.join(a.sdl, "classes.jar"))),
             [os.path.join(app, f) for f in APP_PARTS])
    if s.done():
        return app
    s.start()
    say("The app's Java, manifest and libraries")
    lib = os.path.join(app, "lib", ABI)
    shutil.rmtree(app, ignore_errors=True)
    os.makedirs(lib)
    for f in libs:
        strip(a, f, os.path.join(lib, os.path.basename(f)))
    env = dict(os.environ, ANDROID_HOME=a.sdk, ANDROID_NDK_HOME=a.ndk, JAVA_HOME=a.jdk, RS_SDL_AAR=a.sdl,
               RS_ANDROID_ABI=ABI, RS_ANDROID_MIN=str(API), RS_ANDROID_ACCENT=accent, manifest_edit=ed.manifest)
    run(["/bin/sh", "-euc", 'here=$1 root=$2 b=$3; . "$here/build_common.sh"; step_dex; step_base "$4" "$5" "$6"', "sh",
         HERE, ROOT, app, deploy.IDS[ed.id], ed.label, version()], os.path.join(a.build, "logs", "app.log"), "the app's Java", env=env)
    s.end()
    return app


def strip(a, src, dest, how="--strip-unneeded"):
    run([ndk_bin(a.ndk) + "/llvm-strip", how, "-o", dest, src], os.path.join(a.build, "logs", "strip.log"), "llvm-strip")


def make_parts(a, ed, host, app):
    """--make-parts: what a build with --parts takes, in its folder laid out as step_host's (the game's host object with its link
    script in a folder of their own, the libraries it is linked with over it), with step_app's beside it. The stamp last."""
    dest = os.path.join(a.make_parts, deploy.BUILDS[ed.id][1])
    shutil.rmtree(dest, ignore_errors=True)
    os.makedirs(os.path.join(dest, ed.host))
    for f in APP_PARTS:
        shutil.copy2(os.path.join(app, f), dest)
    shutil.copytree(os.path.join(app, "lib"), os.path.join(dest, "lib"))
    for f in ed.host_files:
        src, to = os.path.join(host, ed.host, f), os.path.join(dest, ed.host, f)
        strip(a, src, to, "--strip-debug") if f.endswith(".o") else shutil.copy2(src, to)
    for f in ed.link_with:
        os.symlink(os.path.join("lib", ABI, f), os.path.join(dest, f))
    lbl.write_json(os.path.join(dest, PARTS), {"version": version(), "ndk": NDK})
    size = sum(os.path.getsize(os.path.join(d, f)) for d, _, n in os.walk(dest) for f in n if not os.path.islink(os.path.join(d, f)))
    say("%s  %.1f MB, nothing of a game in it" % (dest, size / 1e6))


PARTS = "parts.json"


def parts_of(a, ed):
    """--parts' folder for this game, if it is one this build can take."""
    d = os.path.join(a.parts, deploy.BUILDS[ed.id][1])
    made = lbl.read_json(os.path.join(d, PARTS))
    if not made:
        fail("--parts: %s has no parts of the app (build_%s.py --make-parts)" % (d, "lp" if ed.id == "lp" else ed.id))
    if made != {"version": version(), "ndk": NDK}:
        fail("--parts: %s is of another version (%s) than this build" % (d, made.get("version")))
    return d


def step_out(a, ed, app, program, image):
    """out/: the APK, of APP's parts, and files/ with the game's library beside what it needs (IMAGE: {its place in files/: the
    file})."""
    out = os.path.join(a.build, "out")
    apk = os.path.join(out, deploy.BUILDS[ed.id][2])
    game = os.path.join(out, "files", "lib", "libgame.so")
    lib = os.path.join(app, "lib", ABI)
    parts = [os.path.join(app, f) for f in APP_PARTS]
    held = parts + sorted(glob.glob(os.path.join(lib, "*.so"))) + [program]
    launcher = android_settings.text(ed.id)  # (not in the app-id below: the game's library doesn't depend on it)
    key = os.path.join(a.key, "android-signing-key.json")
    s = Step(a.build, "apk", digest(held + [pack_apk.__file__, key], launcher, a.key), [apk])
    pack = os.path.join(a.build, "pack")
    ident = os.path.join(pack, "app-id")
    if not (s.done() and os.path.isfile(ident)):
        s.start()
        say("The APK")
        os.makedirs(pack, exist_ok=True)
        # What the game's library is held to (RsGame.java), and the version on the screen (RsHud.java): this APK's own
        # contents and the library's. So the app says when it finds an earlier build's library, and each has a version
        with open(ident, "w") as f:
            f.write(digest(held) + "\n")
        with open(os.path.join(pack, "launcher.json"), "w", encoding="utf-8") as f:
            f.write(launcher)
        os.makedirs(out, exist_ok=True)
        pack_apk.main([parts[0], apk, "--dex", parts[1], "--lib", "%s=%s" % (ABI, lib),
                       "--asset", "app-id=" + ident, "--asset", "launcher.json=" + os.path.join(pack, "launcher.json"), "--key", a.key])
        s.end()
    else:
        say("The APK: up to date")
    with open(ident) as f:
        app_id = f.read().strip()
    s = Step(a.build, "files", digest([program], app_id), [game, game + ".id"] + [os.path.join(out, "files", f) for f in image])
    if s.done():
        say("The game's library: up to date")
    else:
        s.start()
        os.makedirs(os.path.dirname(game), exist_ok=True)
        strip(a, program, game)
        with open(game + ".id", "w") as f:
            f.write("%s\n%s\n" % (lbl.sha256_file(game), app_id))
        for name, f in image.items():
            copy_changed(f, os.path.join(out, "files", name))
        s.end()
    return apk, game


# --- an edition's own -------------------------------------------------------------------------------------------------

class Edition:
    """Learn & Play's; build_mac.py's Mac is made of it."""
    id, name = "lp", "Learn & Play"
    label = r"RS Re-ARMed Learn \&amp; Play"  # (sed's and XML's, for build_common.sh)
    target = "android-lp"  # (android.mk's)
    libs = ("libRSBink.so",)  # the APK's libraries beside the shared app's
    manifest = ""          # what sed changes in the manifest
    host = "learn-play"    # the folder of step_host's the game is linked from, its files, and the libraries beside it
    host_files = ("lp-host.o", "lp-link.sh")
    link_with = ("libRSOpenGL.so", "libSDL3.so")

    def check(self, a):
        a.made = rs_lp.build_dir(a.home)  # (where its setup built: the image, the DLLs, the Python)
        a.py = a.py or os.path.join(a.made, "venv", "bin", "python")
        if subprocess.run([a.py, "-Ic", "import capstone"], capture_output=True).returncode if os.path.exists(a.py) else 1:
            fail("%s has no capstone package, which the setup of Learn & Play puts there; --py: another Python that has "
                 "win-x86/install/requirements.txt's" % a.py)

    def game(self, a, host):
        """(The game's library with its symbols, {the place in files/: the file} of what it reads its data from)."""
        work = self.build(a, host)
        dlls = glob.glob(os.path.join(work, "out", "dlls", "*.dll"))
        return os.path.join(work, "out", lbl.EXE), {
            "image/lp_game.exe": os.path.join(work, "out", "lp_game.exe"), **{"image/dlls/" + os.path.basename(f): f for f in dlls}}

    @staticmethod
    def build(a, host):
        work = os.path.join(a.build, "game")
        lp_host = os.path.join(host, "learn-play")
        cc = "%s/clang --target=aarch64-linux-android%d -fsigned-char" % (ndk_bin(a.ndk), API)
        image = os.path.join(a.made, "image", "Rocksmith2014.exe")
        dlls = os.path.join(a.made, "dlls")
        wrappers = image[:-4] + ".wrappers.tsv"
        program = os.path.join(work, "out", lbl.EXE)
        given = [image, wrappers, os.path.join(a.home, "game", "bink2w32.dll")] + sorted(glob.glob(os.path.join(dlls, "*.dll")))
        for f in given[:2] + ([dlls] if len(given) < 7 else []):
            if not os.path.exists(f) or f == dlls:
                fail("%s: not there, or not all of it. The build takes the game's image and DLLs from an installed Learn & "
                     "Play: the Linux edition's setup makes them (docs/linux/INSTALL.md); --home names its folder" % f)
        step = Step(a.build, "game", digest(given + [os.path.join(lp_host, "lp-host.o"), os.path.join(lp_host, "lp-link.sh"),
                                                     os.path.join(host, "libRSOpenGL.so")], lbl.kit_hash(), cc), [program])
        if step.done():
            say("The game: up to date")
            return work
        step.start()
        os.environ["LP_CC"], os.environ["LP_AR"] = cc, os.path.join(ndk_bin(a.ndk), "llvm-ar")
        say("The game, translated for arm64")
        lbl.build(work, image, dlls, os.path.join(a.home, "game"), a.py, lp_host, os.path.join(a.build, "tools"),
                  jobs=a.jobs, progress=PROGRESS, say=say, cross=True)
        step.end()
        return work


def main(argv=None, ed=None, doc=__doc__):
    ed = ed or Edition()
    ap = argparse.ArgumentParser(description=doc, formatter_class=argparse.RawDescriptionHelpFormatter)
    data = os.environ.get("RS_NATIVE_HOME") or \
        os.path.join(os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share"), "rs-rearmed")
    ap.add_argument("--home", default=data if ed.id == "mac" else os.path.join(data, "learn-play"))
    ap.add_argument("--build", default=os.path.join(os.environ.get("RS_BUILD_DIR") or os.path.join(ROOT, "build"),
                                                    "android", deploy.BUILDS[ed.id][1]))
    for t in ("--ndk", "--sdk", "--jdk", "--sdl", "--key", "--py"):
        ap.add_argument(t)
    ap.add_argument("--jobs", type=int, default=0)
    ap.add_argument("--test", action="store_true")
    ap.add_argument("--progress-lines", action="store_true")
    for t in ("--parts", "--make-parts"):
        ap.add_argument(t)
    ap.add_argument("--no-game", action="store_true", help=argparse.SUPPRESS)  # (check.sh: the C alone, which needs no game)
    a = ap.parse_args(argv)
    if (a.parts or a.make_parts) and a.test or a.parts and a.make_parts:
        fail("--parts and --make-parts: one of them, and not with --test")
    global PROGRESS
    import gamefiles
    PROGRESS = gamefiles.Progress(a.progress_lines)
    a.parts, a.make_parts = a.parts and os.path.abspath(a.parts), a.make_parts and os.path.abspath(a.make_parts)
    a.no_game = a.no_game or bool(a.make_parts)
    if sys.platform != "linux" or lbl.MACHINE != "x86_64":
        fail("it runs on x86-64 Linux, where Google has an NDK for it")
    a.home, a.build = os.path.abspath(a.home), os.path.abspath(a.build)
    if any(c.isspace() for c in a.build + ("" if a.parts else ROOT)):
        fail("a space in the path of the build folder (%s) or the sources (%s), which make can't have" % (a.build, ROOT))
    if not a.no_game and not os.path.isdir(a.home):
        fail("no %s in %s: install it with the Linux edition's setup first, or name its folder with --home" % (ed.name, a.home))
    a.key = os.path.abspath(a.key or os.path.join(a.home, "android"))
    if not a.no_game:
        ed.check(a)
    os.makedirs(a.build, exist_ok=True)
    t0 = time.time()
    signal.signal(signal.SIGTERM, lbl.on_stop), signal.signal(signal.SIGHUP, lbl.on_stop)
    try:
        tools(a)
        host = app = parts_of(a, ed) if a.parts else None
        if not a.parts:
            host = step_host(a, ed)
            if a.no_game and not a.make_parts:
                return 0
            app = step_app(a, ed, host)
        if a.make_parts:
            make_parts(a, ed, host, app)
            return 0
        apk, game = step_out(a, ed, app, *ed.game(a, host))
    except lbl.BuildError as e:
        fail(str(e))
    except KeyboardInterrupt:
        lbl.stop_children()
        say("\nstopped: the next run goes on from here")
        return 130
    took = time.time() - t0
    say("\n%s  %.1f MB, nothing of the game in it\n%s  %.1f MB, the game's: for your own device alone\n%s" % (
        apk, os.path.getsize(apk) / 1e6, os.path.dirname(os.path.dirname(game)),
        sum(os.path.getsize(os.path.join(d, f)) for d, _, n in os.walk(os.path.join(a.build, "out", "files")) for f in n) / 1e6,
        "%d min %d s." % (took // 60, took % 60)))
    if not a.progress_lines:  # (the installer puts it on the phone itself)
        say("Next: android/deploy.py%s --home %s --build %s install files launch" % (
            "" if ed.id == "lp" else " --edition " + ed.id, shlex.quote(a.home), shlex.quote(a.build)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
