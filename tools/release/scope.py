#!/usr/bin/env python3
"""What a release has to check: the files changed since the last release, mapped to the editions they reach,
the builds they make stale, the test suites that cover them and the game runs they call for.

  tools/release/scope.py                 since the newest v* tag, to the working tree
  tools/release/scope.py --since v1.12.0
  tools/release/scope.py --all           everything, as for a change no rule knows
  tools/release/scope.py --json          for check.py and other tools

A release that changed docs and the installer needs no game build; one that changed win-x86/ needs no Mac run.
The rules below say so, one path prefix at a time; the longest prefix that matches a file decides for it. A file
no rule matches counts as everything, and is listed, so a new directory is never left unchecked by mistake:
give it a rule in the same change.

The suites are the ones of docs/mac/TESTING.md and docs/windows/TESTING.md ("Tests in the repository"). Keep
the three in step.
"""
import argparse
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

MAC, LP = "mac", "lp"
BOTH = (MAC, LP)

# Suite: (what it checks, kind, command or CTest pattern). Kinds:
#   cmd    a shell command run from the repository's root. {py} is the Python to use, {out} a scratch folder of
#          the suite's own, {cmake} the CMake build folder.
#   ctest  a CTest pattern (-R) of the root CMake build, which check.py brings up to date first.
SUITES = {
    "release":       ("the release tools", "cmd", "{py} tools/release/test_release.py"),
    "perf":          ("the measuring tools", "cmd", "{py} tools/perf/test_perf.py"),
    "gamefiles":     ("the game-file copy", "cmd", "{py} tools/play-native/test_gamefiles.py"),
    "cache_overlay": ("the menu overlay", "cmd", "{py} tools/play-native/test_cache_overlay.py"),
    "settings":      ("settings.env", "cmd", "{py} tools/play-native/test_settings.py"),
    "update":        ("the installer replacing itself with a newer release", "cmd", "tools/installer/test_update.sh"),
    "decrypt":       ("the Mac image's decryption", "cmd", "{py} tools/steamless/test_decrypt.py"),
    "targets":       ("the per-game tables", "cmd",
                      "{py} tools/targets/check.py && {py} tools/targets/test_targets.py"),
    "hooks":         ("hook points and mods, both runtimes", "cmd",
                      "make -C tools/ws7/recomp/test/hooks test OUT={out}"),
    "inner64":       ("edits and mid points, 64-bit", "cmd",
                      "cd tools/ws7/recomp && {py} -m test.x64.innercases --out {out}"),
    "inner32":       ("edits and mid points, 32-bit", "cmd",
                      "cd tools/ws7/recomp && UC_IGNORE_REG_BREAK=1 {py} -m test.x86.innercases --out {out}"),
    "hand32":        ("the 32-bit front end's hand cases", "cmd",
                      "cd tools/ws7/recomp && UC_IGNORE_REG_BREAK=1 {py} -m test.x86.handcases --out {out}"),
    "netguard":      ("the network guard", "cmd", "tools/ws8/netguard/build.sh --test"),
    "steam":         ("the Mac Steam layer", "cmd", "make -C shims/steam check && make -C shims/steam test"),
    "lp.install":    ("Learn & Play's installer", "cmd",
                      "{py} -m unittest discover -s win-x86/install -p 'test_*.py'"),
    "lp.unpack":     ("Learn & Play's offline unpack and seed capture", "cmd",
                      "{py} -m unittest discover -s win-x86/unpack -p 'test_*.py'"),
    "lp.shaders":    ("Learn & Play's shader corpus sources", "cmd",
                      "{py} -m unittest discover -s win-x86/shaders -p 'test_*.py'"),
    "lp.shims":      ("Learn & Play's kernel32 waits and input hooks", "cmd",
                      "make -C win-x86/shims/tests test OUT={out}"),
    "lp.audio":      ("Learn & Play's audio layer", "cmd", "make -C win-x86/shims/audio test OUT={out}"),
    "lp.steam":      ("Learn & Play's Steam face", "cmd", "make -C win-x86/shims/steam test OUT={out}"),
    "lp.online":     ("Learn & Play's online layer", "cmd", "make -C win-x86/online test OUT={out}"),
    "lp.screen":     ("Learn & Play's window rules", "cmd",
                      "cc -I win-x86/app win-x86/test/lp_screen_test.c win-x86/app/lp_screen.c"
                      " -o {out}/lp_screen_test && {out}/lp_screen_test"),
    "lp.d3d9":       ("Learn & Play's D3D9 layer on both backends", "cmd",
                      "cmake --build {cmake} --target opengl && win-x86/test/d3d9_test.sh {cmake} {out}"),
    "ct.audio":      ("guitar input", "ctest", r"^audio\."),
    "ct.platform":   ("the platform shell", "ctest", r"^platform\."),
    "ct.opengl":     ("the renderer", "ctest", r"^opengl\."),
    "ct.msl":        ("the shader translator", "ctest", r"^msl\."),
    "ct.cg":         ("Cg", "ctest", r"^cg\."),
    "ct.bink":       ("Bink", "ctest", r"^bink\."),
    "ct.game":       ("the game libraries", "ctest", r"^game\."),
    "ct.shims":      ("the shims' architectures and names", "ctest", r"^(shim|libstdcxx)\."),
    "ios.compile":   ("the iOS builds, without the game (needs Xcode's iOS SDKs)", "cmd", "ios/check.sh"),
}

RECOMP = ("hooks", "inner64", "inner32", "hand32")


def rule(editions=(), build=(), run=(), suites=(), installer=False):
    return {"editions": tuple(editions), "build": tuple(build), "run": tuple(run), "suites": tuple(suites),
            "installer": installer}


NOTHING = rule()

# Path prefix (a directory ends in "/") -> what a change under it reaches.
#   editions   whose players can see the change
#   build      whose game has to be built again before it is run
#   run        which game is run once to the note highway and out
#   suites     the tests that cover it
#   installer  the installer app is built and looked at (it is built for the package either way)
RULES = {
    # Words only.
    "docs/": NOTHING, "README.md": NOTHING, "AGENTS.md": NOTHING, "CLAUDE.md": NOTHING,
    "CONTRIBUTING.md": NOTHING, "LICENSE": NOTHING, "THIRD_PARTY_NOTICES.md": NOTHING, "VERSION": NOTHING,
    ".github/": NOTHING, ".claude/": NOTHING, ".gitignore": NOTHING, "requirements.txt": NOTHING,
    "tools/release/": rule(suites=["release"]),
    "tools/perf/": rule(suites=["perf"]),
    "tools/ws8/keyfifo/": NOTHING,
    "tools/loadscreen/": NOTHING,

    # The installer and the install scripts.
    # (its Settings and switches sheet has the launchers' keys: test_settings.py reads all three)
    "tools/installer/": rule(BOTH, suites=["settings", "update"], installer=True),
    # (what signs a release's installer, and what an installed one checks it with)
    "tools/release/sign.swift": rule(suites=["release", "update"]),
    "tools/play-native/": rule(BOTH, suites=["gamefiles", "cache_overlay", "settings"], installer=True),
    # (Learn & Play's installer gets its game from Steam with gamefiles.py's code)
    "tools/play-native/gamefiles.py": rule(BOTH, suites=["gamefiles", "lp.install"], installer=True),
    "tools/play-native/install.sh": rule([MAC], run=[MAC], installer=True),
    "tools/play-native/launch.sh": rule([MAC], run=[MAC], suites=["settings"]),
    "tools/play-native/launch-stub.c": rule([MAC], run=[MAC]),
    # (both installs run it on the app they made: install.sh, learn-play.sh and the installer app)
    "tools/play-native/warm-shaders.sh": rule(BOTH, run=BOTH, installer=True),
    "tools/play-native/learn-play.sh": rule([LP], run=[LP], installer=True),
    "tools/play-native/cache_overlay.py": rule(BOTH, run=BOTH, suites=["cache_overlay"]),
    "tools/psarc_extract.py": rule(BOTH, suites=["cache_overlay", "gamefiles"]),
    "tools/psarc_pack.py": rule(BOTH, suites=["cache_overlay", "gamefiles"]),
    "tools/steamless/": rule([MAC], suites=["decrypt"], installer=True),
    # (install.sh, learn-play.sh and the guard's build source it)
    "tools/rs-env.sh": rule(BOTH, suites=["netguard"], installer=True),
    "tools/check-shim.sh": rule([MAC], suites=["ct.shims"]),

    # Shared: the recompiler, the tables, the renderer, audio, the guard.
    "tools/ws7/": rule(BOTH, build=BOTH, run=BOTH, suites=RECOMP + ("targets",)),
    ".recomp.json": rule(BOTH, build=BOTH, run=BOTH, suites=RECOMP),
    "tools/ws7/recomp/app/": rule([MAC], build=[MAC], run=[MAC]),
    # tools/ws7/'s, and the iOS builds' (IOS_BUILT)
    "tools/ws7/recomp/runtime/": rule(BOTH, build=BOTH, run=BOTH, suites=RECOMP + ("targets",)),
    "tools/ws7/recomp/test/": rule(suites=RECOMP),
    "tools/ws7/recomp/overrides/": rule(BOTH, build=BOTH, run=BOTH, suites=RECOMP + ("targets",)),  # + IOS_BUILT
    # (ct.audio: audio.level runs its inputs' levels)
    "tools/ws7/recomp/overrides/src/audio_devs.c": rule(BOTH, build=BOTH, run=BOTH,
                                                        suites=RECOMP + ("targets", "ct.audio")),
    "tools/targets/": rule(BOTH, build=BOTH, run=BOTH, suites=["targets", "hooks"]),
    "tools/targets/mac-x64/": rule([MAC], build=[MAC], run=[MAC], suites=["targets", "hooks", "inner64"]),
    "tools/targets/win-x86/": rule([LP], build=[LP], run=[LP], suites=["targets", "hooks", "inner32"]),
    # (each game's figures are also its installer's: the depot Steam is asked for and the build that is accepted)
    "tools/targets/mac-x64/target.toml": rule([MAC], build=[MAC], run=[MAC],
                                              suites=["targets", "hooks", "inner64", "gamefiles"], installer=True),
    "tools/targets/win-x86/target.toml": rule([LP], build=[LP], run=[LP],
                                              suites=["targets", "hooks", "inner32", "lp.install"], installer=True),
    # (what Learn & Play's built-in fixes replace: its translation's skip file is made of it)
    "tools/targets/names/overrides/win32.list": rule([LP], build=[LP], run=[LP], suites=["targets", "lp.install"]),
    "tools/metal/": rule(BOTH, run=BOTH, suites=["ct.msl", "lp.shaders"]),
    "shims/opengl/": rule(BOTH, build=BOTH, run=BOTH, suites=["ct.opengl", "ct.msl", "lp.d3d9"]),
    "shims/coreaudio/": rule(BOTH, build=BOTH, run=BOTH, suites=["ct.audio", "lp.audio"]),
    # (Learn & Play's Present paces its frames on the shell's clock, include/rsp_fps.h, and its window takes the render
    # scale, include/rsp_scale.h)
    "shims/platform/": rule(BOTH, build=BOTH, run=BOTH, suites=["ct.platform", "lp.screen", "lp.d3d9"]),
    # (rs_overlay.h and rs_render.h are a mod's headers: the hooks tests compile with them)
    "shims/include/": rule(BOTH, build=BOTH, run=BOTH, suites=["ct.shims", "ct.opengl", "ct.platform", "hooks"]),
    # (the Mac game has it on every launch, Learn & Play whenever it loads a mod: win-x86/app/lp_main.c)
    "tools/ws8/netguard/": rule(BOTH, build=[LP], run=BOTH, suites=["netguard"]),
    # (Learn & Play's Steam face compiles the Mac layer's state and answers: win-x86/shims/steam/Makefile)
    "shims/steam/src/": rule(BOTH, build=BOTH, run=BOTH, suites=["steam", "lp.steam"]),

    # The Mac edition alone.
    "shims/": rule([MAC], build=[MAC], run=[MAC], suites=["ct.shims"]),
    "shims/steam/": rule([MAC], build=[MAC], run=[MAC], suites=["steam"]),
    "shims/cg/": rule([MAC], build=[MAC], run=[MAC], suites=["ct.cg"]),
    "shims/bink/": rule([MAC], build=[MAC], run=[MAC], suites=["ct.bink"]),
    "shims/game/": rule([MAC], build=[MAC], run=[MAC], suites=["ct.game"]),
    "shims/libstdcxx/": rule([MAC], build=[MAC], run=[MAC], suites=["ct.shims"]),
    # (the GNU runtime the game imports, natively: iOS's, and a Mac app's only when built with RC_GNU_STDCXX)
    "shims/libstdcxx/gnu/": rule(suites=["ct.shims", "ios.compile"]),
    "shims/libstdcxx/test/": rule(suites=["ct.shims", "ios.compile"]),
    "CMakeLists.txt": rule([MAC], build=[MAC], suites=["ct.shims"]),
    "cmake/": rule([MAC], build=[MAC], suites=["ct.shims"]),

    # Learn & Play alone.
    "win-x86/": rule([LP], build=[LP], run=[LP], suites=["lp.shims"]),
    "win-x86/install/": rule([LP], suites=["lp.install"], installer=True),
    "win-x86/unpack/": rule([LP], suites=["lp.install", "lp.unpack"], installer=True),
    "win-x86/harvest/": NOTHING,
    "win-x86/shaders/": rule([LP], run=[LP], suites=["lp.shaders"]),
    "win-x86/shims/": rule([LP], build=[LP], run=[LP], suites=["lp.shims"]),
    "win-x86/shims/audio/": rule([LP], build=[LP], run=[LP], suites=["lp.audio"]),
    "win-x86/shims/steam/": rule([LP], build=[LP], run=[LP], suites=["lp.steam"]),
    "win-x86/shims/d3d9/": rule([LP], build=[LP], run=[LP], suites=["lp.d3d9"]),
    "win-x86/shims/win32_d3d9.c": rule([LP], build=[LP], run=[LP], suites=["lp.d3d9"]),
    # (the built-in fixes name the game through the tables, and tools/targets/check.py reads them)
    "win-x86/shims/win32_overrides.c": rule([LP], build=[LP], run=[LP], suites=["targets", "lp.shims"]),
    "win-x86/shims/tests/": rule(suites=["lp.shims"]),
    # (the handle table, the guest objects and the frame: every shim suite of Learn & Play compiles them)
    **{"win-x86/shims/" + f: rule([LP], build=[LP], run=[LP],
                                  suites=["lp.shims", "lp.audio", "lp.steam", "lp.online", "lp.d3d9"])
       for f in ("win32_ksync.c", "win32_guestobj.c", "win32_guestobj.h", "win32_frame.c", "win32_handles.h",
                 "win32_shims.h")},
    "win-x86/online/": rule([LP], build=[LP], run=[LP], suites=["lp.online"]),
    # (settings: the test compiles lp_settings.c beside the Mac launcher's reader)
    "win-x86/app/": rule([LP], build=[LP], run=[LP], suites=["lp.screen", "settings"]),
    "win-x86/test/": rule(suites=["lp.screen", "lp.d3d9"]),
    "win-x86/README.md": NOTHING,

    # iPhone and iPad (experimental, not in a release's installer).
    "ios/": rule(suites=["ios.compile"]),
    # (netguard: its bind_test compiles the binding of the game's imports to the guard)
    "ios/mac/rc_ios_bind.c": rule(suites=["ios.compile", "netguard"]),
    # (ct.audio: audio.ios.pick runs its choice of a USB input)
    "ios/compat/rs_usb_pick.h": rule(suites=["ct.audio", "ios.compile"]),
    # (settings: test_settings.py runs its Rocksmith.ini forcing beside the Mac launcher's)
    "ios/mac/rsp_ios_launch.c": rule(suites=["ios.compile", "settings"]),
}

# The iOS builds (ios/build_lp.sh, ios/build_mac.sh) compile these too: what of them builds without the game is
# ios/check.sh's.
IOS_BUILT = ("shims/opengl/", "shims/coreaudio/", "shims/platform/", "win-x86/app/", "win-x86/shims/",
             "win-x86/online/", "tools/ws7/recomp/app/", "tools/ws7/recomp/runtime/", "tools/targets/",
             "shims/game/", "shims/steam/src/", "shims/cg/", "shims/bink/", "tools/ws7/recomp/overrides/",
             "tools/ws8/netguard/", "shims/include/", "shims/libstdcxx/test/")
for _prefix, _rule in RULES.items():
    if _prefix.startswith(IOS_BUILT) and _rule["build"]:
        _rule["suites"] += ("ios.compile",)

EVERYTHING = rule(BOTH, build=BOTH, run=BOTH, suites=tuple(SUITES), installer=True)


def rule_for(path):
    """The rule of the longest prefix matching PATH, or None."""
    if path.endswith(".md"):
        return NOTHING  # words, wherever they are: a README beside code too
    best = None
    for prefix in RULES:
        hit = path.startswith(prefix) if prefix.endswith("/") else path == prefix
        if hit and (best is None or len(prefix) > len(best)):
            best = prefix
    return RULES[best] if best is not None else None


def scope(paths):
    """The union of the rules of PATHS: {editions, build, run, suites, installer, unknown, files}."""
    got = {"editions": set(), "build": set(), "run": set(), "suites": set()}
    installer, unknown = False, []
    for p in paths:
        r = rule_for(p)
        if r is None:
            unknown.append(p)
            r = EVERYTHING
        for k in got:
            got[k].update(r[k])
        installer = installer or r["installer"]
    order = [MAC, LP]
    return {
        "editions": [e for e in order if e in got["editions"]],
        "build": [e for e in order if e in got["build"]],
        "run": [e for e in order if e in got["run"]],
        "suites": [s for s in SUITES if s in got["suites"]],
        "installer": installer,
        "unknown": unknown,
        "files": len(paths),
    }


def git(*args):
    return subprocess.run(("git", "-C", ROOT) + args, check=True, capture_output=True, text=True).stdout


def last_tag():
    tags = git("tag", "--list", "v*", "--sort=-v:refname").split()
    return tags[0] if tags else None


def changed(since):
    """Files that differ between SINCE and the working tree, with the untracked ones."""
    paths = set(git("diff", "--name-only", since).split("\n"))
    paths.update(git("ls-files", "--others", "--exclude-standard").split("\n"))
    return sorted(p for p in paths if p)


NAMES = {MAC: "Mac", LP: "Learn & Play"}


def words(editions, none="neither"):
    return " and ".join(NAMES[e] for e in editions) if editions else none


def report(s, since):
    out = ["Since %s: %d files changed." % (since, s["files"])]
    if s["unknown"]:
        out.append("No rule for (counted as everything; add one to tools/release/scope.py):")
        out += ["  " + p for p in s["unknown"]]
    out.append("Editions reached:  " + words(s["editions"]))
    out.append("Game builds:       " + words(s["build"], "none"))
    out.append("Game runs:         " + words(s["run"], "none"))
    out.append("Installer:         " + ("build it and look at it" if s["installer"] else "build for the package only"))
    if s["suites"]:
        out.append("Suites (tools/release/check.py runs them):")
        out += ["  %-14s %s" % (n, SUITES[n][0]) for n in s["suites"]]
    else:
        out.append("Suites:            none")
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--since", help="a tag or commit (default: the newest v* tag)")
    ap.add_argument("--all", action="store_true", help="everything, whatever changed")
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args()
    since = a.since or last_tag()
    if since is None:
        sys.exit("error: no v* tag here; say --since")
    paths = changed(since)
    s = scope(paths)
    if a.all:
        s = dict(EVERYTHING, editions=list(BOTH), build=list(BOTH), run=list(BOTH), suites=list(SUITES),
                 unknown=[], files=len(paths))
    s["since"] = since
    print(json.dumps(s, indent=2) if a.json else report(s, since))


if __name__ == "__main__":
    main()
