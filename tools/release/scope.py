#!/usr/bin/env python3
"""What a release has to check: the files changed since the last release, mapped to the editions they reach,
the builds they make stale, the test suites that cover them and the game runs they call for.

  tools/release/scope.py                 since the newest v* tag, to the working tree
  tools/release/scope.py --since v1.12.0
  tools/release/scope.py --all           everything, as for a change no rule knows
  tools/release/scope.py --json          for check.py and other tools

A release that changed docs and the installer needs no game build; one that changed win-x86/ needs no Mac run, and
one that changed linux/ needs a Linux build and run alone.
The rules below say so, one path prefix at a time; the longest prefix that matches a file decides for it. A file
no rule matches counts as everything, and is listed, so a new directory is never left unchecked by mistake:
give it a rule in the same change.

The suites are the ones of docs/mac/TESTING.md, docs/windows/TESTING.md and docs/linux/TESTING.md ("Tests in the
repository"). Keep the four in step. The Linux edition's builds and runs are made on x86-64 Linux and on arm64 Linux:
no suite here is them, and check.py says they are owed.
"""
import argparse
import json
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

MAC, LP, LINUX = "mac", "lp", "linux"
BOTH = (MAC, LP)          # the two apps a Mac runs
MAC_GAME = (MAC, LINUX)   # the Mac game's code: in the Mac app, and on Linux, run as it is on x86-64
LP_GAME = (LP, LINUX)     # Learn & Play's: in the Mac's app of it, and in the Linux edition's
ALL = (MAC, LP, LINUX)
# A build and a game run beside the editions': arm64 Linux's (docs/linux/ARM64.md), whose AppImage sets up the same two
# games. Its editions are Linux's, and it is asked for wherever Linux's build is (X86_64_ALONE, below), and
# alone for what the x86-64 AppImage's build doesn't compile.
LINUX_ARM64 = "linux-arm64"
BUILDS = RUNS = ALL + (LINUX_ARM64,)

# Suite: (what it checks, kind, command or CTest pattern). Kinds:
#   cmd    a shell command run from the repository's root. {py} is the Python to use, {out} a scratch folder of
#          the suite's own, {cmake} the CMake build folder.
#   ctest  a CTest pattern (-R) of the root CMake build, which check.py brings up to date first.
SUITES = {
    "release":       ("the release tools", "cmd", "{py} tools/release/test_release.py"),
    "perf":          ("the measuring tools", "cmd", "{py} tools/perf/test_perf.py"),
    "gamefiles":     ("the game-file copy", "cmd", "{py} tools/play-native/test_gamefiles.py"),
    "cache_overlay": ("the menu overlay", "cmd", "{py} tools/play-native/test_cache_overlay.py"),
    "bank_players":  ("players 3 and 4 in the sound banks", "cmd", "{py} tools/play-native/test_bank_players.py"),
    "settings":      ("settings.env", "cmd", "{py} tools/play-native/test_settings.py"),
    "update":        ("the installer replacing itself with a newer release", "cmd", "tools/installer/test_update.sh"),
    "mods":          ("the installer's third-party mods page", "cmd",
                      "{py} tools/installer/test_mods_known.py && tools/installer/test_mods.sh"),
    "logo":          ("the title logo without Pillow", "cmd", "{py} tools/loadscreen/test_logo.py"),
    "latency":       ("the cable's delay measure", "cmd", "{py} tools/latency/test_loop_test.py"),
    "decrypt":       ("the Mac image's decryption", "cmd", "{py} tools/steamless/test_decrypt.py"),
    "thunks":        ("the import thunks: their prototypes from clang's AST, and the Mac's and arm64 Linux's", "cmd",
                      "{py} -I tools/ws7/recomp/thunks/test_sigs.py"
                      " && {py} -I tools/ws7/recomp/thunks/test_gen_thunks.py"),
    "library":       ("a library translated beside the Mac game's image: the generator, and on Linux the runtime's "
                      "loading of it", "cmd", "{py} tools/ws7/recomp/library/test_library.py"),
    "targets":       ("the per-game tables", "cmd",
                      "{py} tools/targets/check.py && {py} tools/targets/mod_use.py && {py} tools/targets/test_targets.py"),
    "hooks":         ("hook points and mods, both runtimes", "cmd",
                      "make -C tools/ws7/recomp/test/hooks test OUT={out}"),
    "inner64":       ("edits and mid points, 64-bit", "cmd",
                      "cd tools/ws7/recomp && {py} -m test.x64.innercases --out {out}"),
    "inner32":       ("edits and mid points, 32-bit", "cmd",
                      "cd tools/ws7/recomp && UC_IGNORE_REG_BREAK=1 {py} -m test.x86.innercases --out {out}"),
    "hand32":        ("the 32-bit front end's hand cases", "cmd",
                      "cd tools/ws7/recomp && UC_IGNORE_REG_BREAK=1 {py} -m test.x86.handcases --out {out}"),
    "spill32":       ("what rc_ctx holds at the 32-bit front end's calls", "cmd",
                      "cd tools/ws7/recomp && UC_IGNORE_REG_BREAK=1 {py} -m test.x86.spillcases --out {out}"),
    "x87":           ("the 32-bit front end's x87 code in locals", "cmd",
                      "cd tools/ws7/recomp && UC_IGNORE_REG_BREAK=1 {py} -m test.x86.x87cases --out {out}"),
    "sse":           ("the recompiler's SSE helpers against the per-lane ones, and on x86-64 the processor", "cmd",
                      "cd tools/ws7/recomp && {py} -m test.x86.ssecases --out {out}"),
    "drop64":        ("what the 64-bit generator leaves out", "cmd",
                      "cd tools/ws7/recomp && {py} -m test.x64.dropcases --out {out}"),
    "drop32":        ("what the 32-bit generator leaves out", "cmd",
                      "cd tools/ws7/recomp && {py} -m test.x86.dropcases --out {out}"),
    "decode":        ("the translator's decoder against Capstone's own instructions", "cmd",
                      "cd tools/ws7/recomp && {py} -m test.decodecases"),
    "macho":         ("the Mach-O reader, with no objdump or nm", "cmd", "{py} tools/ws7/vtables/test_macho.py"),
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
    "lp.crt":        ("the maker of Wine's C runtime for Learn & Play", "cmd",
                      "{py} -m unittest discover -s win-x86/crt/wine -p 'test_*.py'"),
    "lp.audio":      ("Learn & Play's audio layer", "cmd", "make -C win-x86/shims/audio test OUT={out}"),
    "lp.steam":      ("Learn & Play's Steam face", "cmd", "make -C win-x86/shims/steam test OUT={out}"),
    "lp.online":     ("Learn & Play's online layer", "cmd", "make -C win-x86/online test OUT={out}"),
    "lp.screen":     ("Learn & Play's window rules", "cmd",
                      "cc -I win-x86/app win-x86/test/lp_screen_test.c win-x86/app/lp_screen.c"
                      " -o {out}/lp_screen_test -lm && {out}/lp_screen_test"),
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
    "linux":         ("the Linux edition's Python tests: the import table, the first run, the loader, the builds' "
                      "downloads, the setup, Learn & Play's setup and build driver, the Mac game's arm64 setup and "
                      "build driver", "cmd",
                      "{py} linux/test_import_census.py && {py} linux/test_first_run.py && {py} linux/test_loader.py"
                      " && {py} linux/test_downloads.py"
                      " && {py} linux/install/test_rs_install.py && {py} linux/install/test_rs_settings.py"
                      " && {py} linux/install/test_rs_mods.py"
                      " && {py} linux/install/test_lp_build_linux.py && {py} linux/install/test_rs_lp.py"
                      " && {py} linux/install/test_rs_gui.py && {py} linux/install/test_mac_build_linux.py"
                      " && {py} linux/install/test_rs_mac.py && {py} linux/install/test_rs_shaders.py"
                      " && {py} linux/install/test_rs_cards.py && {py} linux/install/test_rs_android.py"),
    "ios.compile":   ("the iOS builds, without the game (needs Xcode's iOS SDKs)", "cmd", "ios/check.sh"),
    "android.compile": ("the Android app without the game (needs Android's SDK and NDK)", "cmd", "android/check.sh"),
}

RECOMP = ("hooks", "inner64", "inner32", "hand32", "spill32", "x87", "sse", "drop64", "drop32", "decode")

# How the Linux edition's build and game run are made: on x86-64 Linux, where neither scope.py nor check.py goes.
LINUX_BUILD = ("the AppImage's make check, which links both games' programs, on x86-64 Linux (tools/release/linux.sh, "
               "the Release workflow's Linux job, or the Tests workflow's for a push's last commit); by hand, with a "
               "graphics driver, make -C linux check-gl, check-d3d9 and lp-check, and check-vulkan for the Vulkan "
               "renderer")
LINUX_RUN = ("an unattended run on x86-64 Linux of each game the change reaches, Learn & Play for win-x86/ and "
             "linux/lp/ (docs/linux/TESTING.md, Unattended runs)")
# And the arm64 build's and its run's: the arm64 AppImage's make check has no game, so the checks that need one are by
# hand
LINUX_ARM64_BUILD = ("the arm64 AppImage's make check, mac-check and rt64_test in it (tools/release/linux.sh aarch64, "
                     "the Release workflow's arm64 job, or the Tests workflow's for a push's last commit); by hand, "
                     "mac-init-check, mac-libraries-check and mac-video-check on a build of the game "
                     "(linux/install/mac_build_linux.py), on arm64 Linux or with a cross compiler and qemu-user "
                     "(docs/linux/TESTING.md, The recompiler)")
LINUX_ARM64_RUN = ("an unattended run on arm64 Linux of each game the change reaches, from a home its setup made "
                   "(docs/linux/TESTING.md, Unattended runs)")


def rule(editions=(), build=(), run=(), suites=(), installer=False):
    return {"editions": tuple(editions), "build": tuple(build), "run": tuple(run), "suites": tuple(suites),
            "installer": installer}


NOTHING = rule()

# Path prefix (a directory ends in "/") -> what a change under it reaches.
#   editions   whose players can see the change
#   build      whose game has to be built again before it is run (Linux's: its make check, with its tests)
#   run        which game is run once to the note highway and out
#   suites     the tests that cover it
#   installer  the installer app is built and looked at (it is built for the package either way)
RULES = {
    # Words only.
    "docs/": NOTHING, "README.md": NOTHING, "AGENTS.md": NOTHING, "CLAUDE.md": NOTHING,
    "CONTRIBUTING.md": NOTHING, "LICENSE": NOTHING, "THIRD_PARTY_NOTICES.md": NOTHING, "VERSION": NOTHING,
    ".github/": NOTHING, ".claude/": NOTHING, ".gitignore": NOTHING, "requirements.txt": NOTHING,
    ".recomp.json": NOTHING,  # what the recomp.fyi board shows of the project: no build reads it
    "tools/release/": rule(suites=["release"]),
    "tools/perf/": rule(suites=["perf"]),
    # (the delay from a string to the game's sound, measured with a cable on either system: in neither app)
    "tools/latency/": rule(suites=["latency"]),
    # (what an author of a mod starts from: in no app)
    "tools/mod-template/": rule(suites=["hooks"]),
    "tools/mods/": rule(suites=["hooks"]),
    "tools/ws8/keyfifo/": NOTHING,
    # The title logo: the Mac's and Learn & Play's build.sh is run by their installs; logo.py, the same with the
    # standard library alone, is the Linux setup's (linux/install/rs_install.py).
    "tools/loadscreen/": rule(suites=["logo", "linux"]),
    # The Linux edition (linux/): the table of what the Mac game imports from macOS, the loader, the Darwin layer and
    # the shell of its programs, and what packs them as an AppImage. None of it reaches the other two. (Where Linux's
    # build is named here, arm64's is added below, but for X86_64_ALONE)
    "linux/": rule([LINUX], build=[LINUX], run=[LINUX], suites=["linux"]),
    # (the Darwin layer, the import table and the program's shell, whose functions the arm64 thunks take their
    # prototypes from (gen_thunks.py --host linux))
    **{"linux/" + f: rule([LINUX], build=[LINUX], run=[LINUX], suites=["linux", "thunks"])
       for f in ("darwin/", "src/", "darwin-imports.tsv")},
    # (words, but with figures test_import_census.py holds to the tables: the import table's, the patch sites', the
    # overrides')
    "linux/README.md": rule(suites=["linux"]),
    "docs/linux/DESIGN.md": rule(suites=["linux"]),
    # (the setup and its window, Python the AppImage carries as it is: a run, no build)
    "linux/install/": rule([LINUX], run=[LINUX], suites=["linux"]),
    # (Learn & Play's setup and its build on the player's PC, each CPU's with its own compiler and packages)
    **{"linux/install/" + f: rule([LINUX], run=[LINUX, LINUX_ARM64], suites=["linux"])
       for f in ("rs_lp.py", "lp_build_linux.py", "lp_driver.py")},
    # (what builds and packs the AppImage, and its command)
    **{"linux/install/" + f: rule([LINUX], build=[LINUX], run=[LINUX], suites=["linux"])
       for f in ("Containerfile", "container-build.sh", "appimage.sh", "launch.sh")},
    # (the x86-64 program's loader and patches, which run the Mac game's code as it is, with their tests and tables:
    # arm64's program has translated.c in their place)
    **{"linux/" + f: rule([LINUX], build=[LINUX], run=[LINUX], suites=["linux", "thunks"])
       for f in ("src/loader.c", "src/patch.c", "src/direct.c")},
    **{"linux/" + f: rule([LINUX], build=[LINUX], run=[LINUX], suites=["linux"])
       for f in ("gen_mids.py", "gen_edits.py", "patch-sites.tsv", "patch-edits.tsv")},
    **{"linux/test/" + f: rule(build=[LINUX], suites=["linux"])
       for f in ("call_test.c", "patch_test.c", "crypto_test.c")},
    # (Learn & Play's program: its window, its start, the D3D9 context's hand-over between threads, its sound's host on
    # this edition's sound with its made-up backend, and lp.mk, which builds its host part without the game and checks
    # it: make check links the program and runs check-lp-program, check-lp-menu and check-lp-audio; the window's test,
    # make -C linux lp-check, needs a graphics driver and is by hand)
    "linux/lp/": rule([LINUX], build=[LINUX], run=[LINUX], suites=["linux"]),
    "linux/lp/test/": rule(build=[LINUX], suites=["linux"]),
    # (the Mac game's program on arm64 Linux, a beta (docs/linux/ARM64.md): mac.mk, which builds its host part without
    # the game, and its checks, make -C linux mac-check with no game and mac-init-check on a build of the game, which
    # arm64's make check runs: arm64's build and run. The x86-64 Makefile includes mac.mk, and builds none of it; and
    # its loader, src/translated.c, the program's on arm64 alone)
    "linux/mac/": rule([LINUX], build=[LINUX_ARM64], run=[LINUX_ARM64], suites=["linux"]),
    "linux/mac/test/": rule(build=[LINUX_ARM64], suites=["linux"]),
    "linux/mac/mac.mk": rule([LINUX], build=[LINUX, LINUX_ARM64], run=[LINUX_ARM64], suites=["linux"]),
    "linux/src/translated.c": rule([LINUX], build=[LINUX_ARM64], run=[LINUX_ARM64]),
    # (and the build that translates the game and links it with that host part, and the setup that runs it, which the
    # arm64 AppImage carries)
    **{"linux/install/" + f: rule([LINUX], build=[LINUX_ARM64], run=[LINUX_ARM64], suites=["linux"])
       for f in ("mac_build_linux.py", "rs_mac.py", "mac_driver.py")},
    "linux/install/test_mac_build_linux.py": rule(suites=["linux"]),
    "linux/install/test_rs_mac.py": rule(suites=["linux"]),
    # (the tests make check builds and runs; the tools beside the build: the latency measure, and the tests)
    "linux/test/": rule(build=[LINUX], suites=["linux"]),
    # (a recording of a game's OpenGL calls drawn again, a developer's tool: make -C linux glreplay)
    "linux/gl/test/": rule(build=[LINUX], suites=["linux"]),
    "linux/gl/gen_glrec.py": rule(build=[LINUX], suites=["linux"]),
    # (and the 64-bit runtime's, which arm64's make check alone builds)
    "linux/test/rt64_test.c": rule(build=[LINUX_ARM64]),
    **{"linux/" + f: rule(suites=["linux"])
       for f in ("latency_test.py", "lp_audio_test.py", "video_test.py", "test_first_run.py", "test_import_census.py", "test_loader.py",
                 "test_downloads.py",
                 "install/test_rs_install.py", "install/test_rs_settings.py", "install/test_rs_lp.py",
                 "install/test_lp_build_linux.py", "install/test_rs_gui.py", "install/test_rs_mods.py",
                 "install/test_rs_shaders.py", "install/test_rs_cards.py", "install/test_rs_android.py",
                 "record_pipelines.py")},
    # (the machine report, Python the AppImage carries as it is, which the setup's machine command runs: a run, no
    # build)
    "linux/first_run.py": rule([LINUX], run=[LINUX], suites=["linux"]),
    # (the release's step that builds the AppImage)
    "tools/release/linux.sh": rule(build=[LINUX], suites=["release"]),

    # The installer and the install scripts.
    # (its Settings and switches sheet has the launchers' keys: test_settings.py reads all three)
    # (the Linux installer's Settings and switches page is held to this one's lists: linux/install/rs_settings.py)
    "tools/installer/": rule(BOTH, suites=["settings", "update", "mods", "linux"], installer=True),
    # (the mods both installers offer: the AppImage carries it too, for linux/install/rs_mods.py)
    "tools/installer/mods.json": rule(ALL, suites=["mods", "linux"], installer=True),
    # (what signs a release's installer, and what an installed one checks it with)
    "tools/release/sign.swift": rule(suites=["release", "update", "mods"]),
    "tools/play-native/": rule(BOTH, suites=["gamefiles", "cache_overlay", "settings"], installer=True),
    # (Learn & Play's installer gets its game from Steam with gamefiles.py's code)
    # (the Linux setup runs it as it is, with Linux's answers set from outside: linux/install/rs_install.py; the
    # AppImage carries it, with psarc_key.py, cache_overlay.py, decrypt.py and the psarc tools)
    "tools/play-native/gamefiles.py": rule(ALL, suites=["gamefiles", "lp.install", "linux"], installer=True),
    "tools/play-native/psarc_key.py": rule(ALL, suites=["gamefiles", "cache_overlay", "settings"], installer=True),
    "tools/play-native/install.sh": rule([MAC], run=[MAC], installer=True),
    "tools/play-native/launch.sh": rule([MAC], run=[MAC], suites=["settings"]),
    "tools/play-native/launch-stub.c": rule([MAC], run=[MAC]),
    # (both installs run it on the app they made: install.sh, learn-play.sh and the installer app)
    "tools/play-native/warm-shaders.sh": rule(BOTH, run=BOTH, installer=True),
    "tools/play-native/learn-play.sh": rule([LP], run=[LP], installer=True),
    # (launch.sh runs it too, and the Linux setup's tests hold its start to it; its Linux lists of Adv Display Settings'
    # rows are held to the built-in fix's by Linux's make check, check-lp-menu)
    "tools/play-native/cache_overlay.py": rule(ALL, build=[LINUX], run=ALL,
                                               suites=["cache_overlay", "settings", "linux"]),
    # (the overlay runs it when asked, the setting Players; the AppImage and Learn & Play's install carry it)
    "tools/play-native/bank_players.py": rule(ALL, run=ALL,
                                              suites=["bank_players", "cache_overlay", "linux", "lp.install"]),
    "tools/play-native/test_bank_players.py": rule(suites=["bank_players"]),
    "tools/psarc_extract.py": rule(ALL, suites=["cache_overlay", "gamefiles"]),
    "tools/psarc_pack.py": rule(ALL, suites=["cache_overlay", "gamefiles"]),
    "tools/steamless/": rule(MAC_GAME, suites=["decrypt"], installer=True),
    # (install.sh, learn-play.sh and the guard's build source it)
    "tools/rs-env.sh": rule(BOTH, suites=["netguard"], installer=True),
    "tools/check-shim.sh": rule([MAC], suites=["ct.shims"]),

    # Shared: the recompiler, the tables, the renderer, audio, the guard.
    # (Linux's program compiles some of the Mac's sources as they are, and the headers they include: linux/Makefile.
    # Those reach all three editions, or the Mac game's two; the rest of their folders reaches the Mac's apps alone.)
    "tools/ws7/": rule(BOTH, build=BOTH, run=BOTH, suites=RECOMP + ("targets",)),
    # (the translator and the runtime's headers, with which the player's PC translates on Linux, from the AppImage
    # (lp_build_linux.py's and mac_build_linux.py's KIT, in linux/install): a header changed is a game built again; and
    # what of the 32-bit runtime Learn & Play's program compiles)
    **{"tools/ws7/recomp/" + f: rule(ALL, build=ALL, run=ALL, suites=RECOMP + ("targets",))
       for f in ("xlat/", "build/gen_image.py", "build/gen_image_pe.py", "runtime/rc_gen.h", "runtime/rc_int.h",
                 "runtime/rc_sse.h", "runtime/rc32.h", "runtime/rc32_gen.h", "runtime/rc32_hook.h",
                 "runtime/rc32_sse.h", "runtime/rc32_x87.h", "runtime/rc32_hook.c", "runtime/rc32_image.c",
                 "runtime/rc32_main.c", "runtime/rc32_seh.c", "runtime/rc32_teb.c", "runtime/rc32_wrappers.c")},
    # (the Mac game's Mach-O read for the translator and the thunks: Xcode's objdump and nm on the Mac, macho.py's own
    # reader elsewhere, which its test holds to LLVM's; on Linux both games' builds carry the first, and the Mac game's,
    # arm64's, the second)
    "tools/ws7/vtables/macho.py": rule(ALL, build=ALL, run=ALL, suites=RECOMP + ("targets", "macho")),
    "tools/ws7/recomp/thunks/imports.py": rule(ALL, build=BOTH + (LINUX_ARM64,), run=BOTH + (LINUX_ARM64,),
                                               suites=RECOMP + ("targets", "macho", "thunks")),
    "tools/ws7/vtables/test_macho.py": rule(suites=["macho"]),
    **{"tools/ws7/recomp/" + f: rule(ALL, build=ALL, run=ALL, suites=RECOMP + ("targets",))
       for f in ("runtime/rc.h", "runtime/rc_7z.c", "runtime/rc_7z.h", "runtime/rc_abi.h", "runtime/rc_asset.c",
                 "runtime/rc_asset.h", "runtime/rc_asset_help.h", "runtime/rc_asset_int.h", "runtime/rc_call.h",
                 "runtime/rc_cc.h",
                 "runtime/rc_arrangement.h", "runtime/rc_button.h", "runtime/rc_chart.h", "runtime/rc_feature.h", "runtime/rc_file.c",
                 "runtime/rc_file.h", "runtime/rc_game.h", "runtime/rc_highway.h", "runtime/rc_hook.c",
                 "runtime/rc_hook.h", "runtime/rc_input.h", "runtime/rc_keys.h", "runtime/rc_profile.h",
                 "runtime/rc_mid.c", "runtime/rc_mid.h", "runtime/rc_mod.h", "runtime/rc_mods.c", "runtime/rc_nofile.h",
                 "runtime/rc_notes.h", "runtime/rc_play.h", "runtime/rc_player.h", "runtime/rc_psarc.c",
                 "runtime/rc_psarc.h", "runtime/rc_rt.h", "runtime/rc_settings.h", "runtime/rc_who.h",
                 "overrides/rc_ov.h", "overrides/gen/crypto.c", "overrides/gen/online.c",
                 "overrides/gen/zlib.c", "overrides/src/audio.h", "overrides/src/audio_in.c",
                 "overrides/src/audio_ring.c", "overrides/src/audio_conv.c",
                 "overrides/src/crypto_glue.c", "overrides/src/lua_glue.c", "overrides/src/lua_glue.h",
                 "overrides/src/online_glue.c", "overrides/src/zlib_glue.h")},
    # (the mods the loader leaves out, made of tools/installer/mods.json by mods_known.py)
    "tools/ws7/recomp/runtime/rc_mods_known.inc": rule(ALL, build=ALL, run=ALL, suites=("mods", "hooks")),
    # (the Mac apps' word to the player about one of those; Linux's is linux/install/rs_mods.py's)
    "tools/ws7/recomp/app/rc_mods_tell.h": rule(BOTH, build=BOTH, run=BOTH),
    # (the Mac app's override modules that its arm64 Linux build has too, and the x86-64 one another way:
    # linux/src/libraries.c; linux/mac/mac.mk)
    **{"tools/ws7/recomp/overrides/" + f: rule(ALL, build=BOTH + (LINUX_ARM64,), run=BOTH + (LINUX_ARM64,),
                                               suites=RECOMP + ("targets",))
       for f in ("gen/lua.c", "gen/lua_adapters.h", "gen/png.c", "gen/png_adapters.h", "gen/jpeg.c", "gen/jpeg_adapters.h",
                 "gen/efd.c", "gen/efd_adapters.h", "gen/efd_qi.c", "gen/efd_qi_adapters.h", "src/png_glue.c",
                 "src/png_glue.h", "src/jpeg_glue.h", "src/efd_glue.c", "src/dsp_glue.c")},
    # (the built-in fixes: their sources also name the mid points the Linux design counts as theirs,
    # linux/test_import_census.py)
    "tools/ws7/recomp/overrides/mods/": rule(ALL, build=ALL, run=ALL, suites=RECOMP + ("targets", "linux")),
    "tools/ws7/recomp/overrides/mods/build.sh": rule(BOTH, build=BOTH, run=BOTH, suites=RECOMP + ("targets",)),
    # (the 7-Zip archives of a start, over the LZMA SDK's decoder: Linux's alone for now, for either game)
    "tools/ws7/recomp/overrides/mods/sevenzip.c": rule([LINUX], build=[LINUX], run=[LINUX], suites=["targets", "linux"]),
    "tools/ws7/recomp/app/": rule([MAC], build=[MAC], run=[MAC]),
    # (the Mac app's seam to the shell, which Linux's shell takes too)
    **{"tools/ws7/recomp/app/" + f: rule(MAC_GAME, build=MAC_GAME, run=MAC_GAME) for f in ("seam.h", "seam_platform.c")},
    # tools/ws7/'s, and the iOS builds' (IOS_BUILT)
    "tools/ws7/recomp/runtime/": rule(BOTH, build=BOTH, run=BOTH, suites=RECOMP + ("targets",)),
    # (the 32-bit guest window, which Learn & Play's D3D9 test links too: lp.d3d9 on the Mac, and make -C linux
    # check-d3d9 on x86-64 Linux, below)
    "tools/ws7/recomp/runtime/rc32_mem.c": rule(ALL, build=ALL, run=ALL, suites=RECOMP + ("targets", "lp.d3d9")),
    # (the 64-bit runtime that the Mac game's arm64 Linux build links, make -C linux rt64; arm64's make check runs it
    # with no game, linux/test/rt64_test.c: arm64's build and run, not x86-64's, which compiles none of it)
    "tools/ws7/recomp/runtime/rc_image.c": rule(ALL, build=BOTH + (LINUX_ARM64,), run=BOTH + (LINUX_ARM64,),
                                                suites=RECOMP + ("targets", "library")),
    **{"tools/ws7/recomp/runtime/" + f: rule(ALL, build=BOTH + (LINUX_ARM64,), run=BOTH + (LINUX_ARM64,),
                                             suites=RECOMP + ("targets",))
       for f in ("rc_thread.c", "rc_tramp.c", "rc_native.c", "rc_setjmp.c", "rc_va.c",
                 "rc_tramp_arm64.S", "rc_native_arm64.S")},
    # (the games' strings counted, and a file looked up in an archive: the Mac game's modules, Linux's alone. Learn &
    # Play's seam compiles the header everywhere and calls it on Linux alone)
    **{"tools/ws7/recomp/overrides/src/" + f: rule([LINUX], build=[LINUX, LINUX_ARM64], run=[LINUX, LINUX_ARM64])
       for f in ("text_glue.c", "archive_glue.c")},
    "tools/ws7/recomp/overrides/src/utf8_text.h": rule([LP, LINUX], build=LP_GAME, run=[LINUX, LINUX_ARM64]),
    # (names in any letter case, on Linux alone: the Mac game's Darwin layer and Learn & Play's Win32 seam there)
    **{"tools/ws7/recomp/runtime/" + f: rule([LINUX], build=[LINUX, LINUX_ARM64], run=[LINUX, LINUX_ARM64])
       for f in ("rc_folder.c", "rc_folder.h")},
    # (the game's Bink library translated beside the image, on arm64 Linux alone: its generator and header are in the
    # game's build there, and in no other edition's)
    "tools/ws7/recomp/library/": rule([LINUX], build=[LINUX_ARM64], run=[LINUX_ARM64],
                                      suites=["library", "thunks", "linux"]),
    # (its test: arm64's make check runs it too, mac-library-check, where it runs what it translated)
    **{"tools/ws7/recomp/library/" + f: rule(build=[LINUX_ARM64], suites=["library"])
       for f in ("test_library.py", "library_run.c")},
    # (and the override modules' own runtime, the Mac's `rt` module, which it links too: linux/mac/mac.mk)
    "tools/ws7/recomp/overrides/src/rc_ov.c": rule(ALL, build=BOTH + (LINUX_ARM64,), run=BOTH + (LINUX_ARM64,),
                                                  suites=RECOMP + ("targets",)),
    # (the Mac game's JSON read natively: Linux's so far, on x86-64 and arm64)
    "tools/ws7/recomp/overrides/src/json_glue.c": rule([LINUX], build=[LINUX, LINUX_ARM64], run=[LINUX, LINUX_ARM64],
                                                       suites=["targets", "linux"]),
    "tools/targets/names/overrides/json.list": rule([LINUX], build=[LINUX, LINUX_ARM64], run=[LINUX, LINUX_ARM64],
                                                    suites=["targets", "linux"]),
    # (the Mac game's busiest functions: Linux's program on arm64 and x86-64, and the tests against the game's own code)
    **{"tools/" + f: rule([LINUX], build=[LINUX, LINUX_ARM64], run=[LINUX, LINUX_ARM64], suites=["targets", "linux"])
       for m in ("scene", "drawing", "effects", "loops", "alloc", "highway", "particles", "things", "detect", "nodes",
                 "passes")
       for f in ("ws7/recomp/overrides/src/%s_glue.c" % m, "targets/names/overrides/%s.list" % m)},
    **{"tools/ws7/recomp/overrides/src/" + f: rule([LINUX], build=[LINUX, LINUX_ARM64], run=[LINUX, LINUX_ARM64],
                                                   suites=["targets", "linux"])
       for f in ("busy.h", "busy_at.h", "busy_scene.h")},
    "tools/ws7/recomp/test/": rule(suites=RECOMP),
    # (the Mac game's import thunks: the Mac's build and iOS's, ios/build_mac.sh; their prototypes from clang's AST)
    # (and arm64 Linux's, gen_thunks.py --host linux)
    "tools/ws7/recomp/thunks/": rule(ALL, build=BOTH + (LINUX_ARM64,), run=BOTH + (LINUX_ARM64,),
                                     suites=RECOMP + ("targets", "thunks")),
    "tools/ws7/recomp/thunks/test_sigs.py": rule(suites=["thunks"]),
    "tools/ws7/recomp/thunks/test_gen_thunks.py": rule(suites=["thunks"]),
    "tools/ws7/recomp/overrides/": rule(BOTH, build=BOTH, run=BOTH, suites=RECOMP + ("targets",)),  # + IOS_BUILT
    # (the modules `vorbis` and `kissfft`, Linux's alone so far)
    **{"tools/ws7/recomp/overrides/src/" + f: rule([LINUX], build=[LINUX], run=[LINUX], suites=["targets", "linux"])
       for f in ("vorbis_glue.c", "kissfft_glue.c")},
    # (ct.audio: audio.level runs its inputs' levels)
    # (audio.slot audio_chan.c's queue, audio.ask the asked render, which Linux compiles too)
    **{"tools/ws7/recomp/overrides/src/" + f: rule(BOTH, build=BOTH, run=BOTH, suites=RECOMP + ("targets", "ct.audio"))
       for f in ("audio_devs.c", "audio_chan.c", "audio_out.c")},
    "tools/ws7/recomp/overrides/src/audio_ask.c": rule(ALL, build=ALL, run=ALL, suites=RECOMP + ("targets", "ct.audio")),
    # (the names are also what linux/test_import_census.py holds the Linux design's figures to, and the Mac game's
    # mid points and edits what linux/test_loader.py holds the Linux tables to)
    "tools/targets/": rule(ALL, build=ALL, run=ALL, suites=["targets", "hooks", "linux"]),
    "tools/targets/mac-x64/": rule(MAC_GAME, build=MAC_GAME, run=MAC_GAME,
                                   suites=["targets", "hooks", "inner64", "linux"]),
    # (Learn & Play's tables and figures, which the AppImage carries for its Linux setup, whose build reads them)
    "tools/targets/win-x86/": rule(LP_GAME, build=LP_GAME, run=LP_GAME,
                                   suites=["targets", "hooks", "inner32", "linux"]),
    # (each game's figures are also its installer's: the depot Steam is asked for and the build that is accepted;
    # another build of the Mac game has other imports: linux/darwin-imports.tsv)
    "tools/targets/mac-x64/target.toml": rule(MAC_GAME, build=MAC_GAME, run=MAC_GAME,
                                              suites=["targets", "hooks", "inner64", "gamefiles", "linux"],
                                              installer=True),
    "tools/targets/win-x86/target.toml": rule(LP_GAME, build=LP_GAME, run=LP_GAME,
                                              suites=["targets", "hooks", "inner32", "lp.install", "linux"],
                                              installer=True),
    # (what Learn & Play's built-in fixes replace: its translation's skip file is made of it)
    "tools/targets/names/overrides/win32.list": rule(LP_GAME, build=LP_GAME, run=LP_GAME,
                                                     suites=["targets", "lp.install"]),
    "tools/metal/": rule(BOTH, run=BOTH, suites=["ct.msl", "lp.shaders"]),
    "tools/metal/extract_scaleform.py": rule(BOTH, build=[LINUX], run=BOTH, suites=["ct.msl", "lp.shaders", "linux"]),
    "shims/opengl/": rule(BOTH, build=BOTH, run=BOTH, suites=["ct.opengl", "ct.msl", "lp.d3d9"]),
    # (Linux's libRSOpenGL: the OpenGL backend and its generated tables, without Metal; its offscreen test)
    **{"shims/opengl/" + f: rule(ALL, build=ALL, run=ALL, suites=["ct.opengl", "ct.msl", "lp.d3d9"])
       for f in ("src/rsgl.c", "src/gltrace.c", "src/rs_gfx.c", "src/gl_api.h", "src/gltrace.h", "src/rs_gfx.h", "src/rs_scene.c", "src/rs_scene.h", "src/rs_tex_who.h",
                 "src/rs_hash.h", "src/rsmtl_gfx.h", "tools/gen-gl-api.py", "tools/gen-gl-enums.py",
                 "game-gl-imports.txt", "extra-gl-imports.txt", "test/gfx_offscreen_test.c")},
    # (the Vulkan renderer: make -C linux check-vulkan, by hand, which no other build
    # stands in for; the header libRSOpenGL includes on Linux; what of the Metal core the renderer compiles too, as C)
    "shims/opengl/src/vk/": rule([LINUX], build=[LINUX], run=[LINUX], suites=["linux"]),
    "shims/opengl/src/vk/rsvk.h": rule([LINUX], build=[LINUX], run=[LINUX], suites=["linux"]),
    **{"shims/opengl/src/metal/" + f: rule(BOTH, build=ALL, run=BOTH, suites=["ct.opengl", "ct.msl", "lp.d3d9"])
       for f in ("mtl_state.m", "mtl_extras.m", "mtl_texlog.m")},
    **{"shims/opengl/test/" + f: rule(build=[LINUX], suites=["linux"])
       for f in ("vk_poor.c", "vk_poor_card.c", "vk_select_test.c", "vk_trouble_test.c", "vk_window_test.c")},
    "shims/opengl/test/metal_core_test.c": rule(BOTH, build=ALL, run=BOTH,
                                                suites=["ct.opengl", "ct.msl", "lp.d3d9", "linux"]),
    # (the context over a window's own, which Learn & Play's window on Linux makes: make -C linux check-gl's alone)
    "shims/opengl/test/gfx_current_test.c": rule(build=[LINUX], suites=["linux"]),
    "shims/coreaudio/": rule(BOTH, build=BOTH, run=BOTH, suites=["ct.audio", "lp.audio"]),
    # (the guitar input's policy, which Linux's audio layer compiles)
    **{"shims/coreaudio/" + f: rule(ALL, build=ALL, run=ALL, suites=["ct.audio", "lp.audio"])
       for f in ("rs_audio_input.c", "rs_audio_input.h", "rs_audio_host.h", "rs_audio_fake.h")},
    # (the sound engine's smaller blocks: the Mac game's, overrides/src/audio_conv.c, and Learn & Play's,
    # win-x86/shims/win32_block.c)
    "shims/coreaudio/rs_audio_block.h": rule(ALL, build=ALL, run=ALL, suites=["lp.shims", "linux"]),
    # (how the output asks the sound engine for the next piece: overrides/src/audio_ask.c, win-x86/shims/audio/wa_ask.c,
    # win32_lastmoment.c)
    "shims/coreaudio/rs_audio_bell.h": rule(ALL, build=ALL, run=ALL, suites=["ct.audio", "lp.shims", "lp.audio", "linux"]),
    # (Learn & Play's Present paces its frames on the shell's clock, include/rsp_fps.h, and its window takes the render
    # scale, include/rsp_scale.h; Linux's shell compiles the shell's C half)
    "shims/platform/": rule(BOTH, build=BOTH, run=BOTH, suites=["ct.platform", "lp.screen", "lp.d3d9"]),
    **{"shims/platform/" + f: rule(ALL, build=ALL, run=ALL, suites=["ct.platform", "lp.screen", "lp.d3d9"])
       for f in ("include/", "src/rsp_config.c", "src/rsp_engine.c", "src/rsp_logic.c", "src/rsp_overlay.c",
                 "src/rsp_overlay_text.c", "src/rsp_paths.c")},
    # (the mathematics of an HDR picture: Linux's so far, whose make check-hdr runs its test too)
    "shims/platform/include/rsp_hdr.h": rule([LINUX], build=[LINUX], run=[LINUX], suites=["ct.platform", "linux"]),
    "shims/platform/test/rsp_hdr_test.c": rule(build=[LINUX], suites=["ct.platform", "linux"]),
    # (the overlay's test, which the Vulkan renderer's checks run too)
    "shims/platform/test/rsp_overlay_test.c": rule(BOTH, build=ALL, run=BOTH, suites=["ct.platform", "linux"]),
    # (rs_overlay.h and rs_render.h are a mod's headers: the hooks tests compile with them)
    "shims/include/": rule(ALL, build=ALL, run=ALL, suites=["ct.shims", "ct.opengl", "ct.platform", "hooks"]),
    "shims/include/interpose.h": rule(BOTH, build=BOTH, run=BOTH,
                                      suites=["ct.shims", "ct.opengl", "ct.platform", "hooks"]),
    # (the Mac game has it on every launch, Learn & Play whenever it loads a mod: win-x86/app/lp_main.c; Linux's
    # program has the rules linked in, netguard_linux.c, and its make check loads the self-test as a mod)
    "tools/ws8/netguard/": rule(BOTH, build=[LP], run=BOTH, suites=["netguard", "linux"]),
    "tools/ws8/netguard/netguard_rules.h": rule(ALL, build=[LP, LINUX], run=ALL, suites=["netguard", "linux"]),
    "tools/ws8/netguard/netguard_linux.c": rule([LINUX], build=[LINUX], run=[LINUX], suites=["linux"]),
    "tools/ws8/netguard/netguard_test.c": rule(build=[LINUX], suites=["netguard"]),
    # (Learn & Play's Steam face compiles the Mac layer's state and answers: win-x86/shims/steam/Makefile; Linux's
    # libsteam_api.so is built from them, and its make check runs the Mac's tests)
    "shims/steam/src/": rule(ALL, build=ALL, run=ALL, suites=["steam", "lp.steam"]),
    **{"shims/steam/tests/" + f: rule([MAC], build=MAC_GAME, run=[MAC], suites=["steam"])
       for f in ("test_enumerate.cpp", "test_shim.cpp", "test_vtables.cpp")},

    # The Mac edition alone.
    "shims/": rule([MAC], build=[MAC], run=[MAC], suites=["ct.shims"]),
    "shims/steam/": rule([MAC], build=[MAC], run=[MAC], suites=["steam"]),
    "shims/cg/": rule([MAC], build=[MAC], run=[MAC], suites=["ct.cg"]),
    # (both games' videos on Linux are this library's too, libRSBink.so: linux/Makefile, whose make check decodes the
    # made-up videos with it)
    "shims/bink/": rule(MAC_GAME, build=MAC_GAME, run=MAC_GAME, suites=["ct.bink"]),
    "shims/bink/CMakeLists.txt": rule([MAC], build=[MAC], run=[MAC], suites=["ct.bink"]),
    # (its download of FFmpeg's source: linux/test_downloads.py)
    "shims/bink/build-ffmpeg.sh": rule(MAC_GAME, build=MAC_GAME, run=MAC_GAME, suites=["ct.bink", "linux"]),
    "shims/bink/test/": rule([MAC], build=MAC_GAME, suites=["ct.bink"]),
    "shims/game/": rule([MAC], build=[MAC], run=[MAC], suites=["ct.game"]),
    # (and the Mac game's two: what Linux's program builds of them, linux/Makefile: Cg whole, the AES and the online
    # stub of the game libraries, and the tests its make check runs)
    "shims/cg/src/": rule(MAC_GAME, build=MAC_GAME, run=MAC_GAME, suites=["ct.cg"]),
    **{"shims/cg/" + f: rule([MAC], build=MAC_GAME, run=[MAC], suites=["ct.cg", "linux"])
       # (the last two: what takes the games' shaders out of their files for Linux's Vulkan renderer, and Metal's corpus)
       for f in ("tests/render_test.c", "tests/corpus_load.c", "tools/extract_corpus.py")},
    **{"shims/game/" + f: rule(MAC_GAME, build=MAC_GAME, run=MAC_GAME, suites=["ct.game"])
       for f in ("include/rs_names.h", "include/rs_online.h", "src/crypto_game.c", "src/online_stub.cpp")},
    # (and Learn & Play's encryption is the Mac app's source too: win-x86/shims/win32_crypto.c)
    **{"shims/game/" + f: rule(ALL, build=ALL, run=ALL, suites=["ct.game"])
       for f in ("src/crypto_bn.c", "src/crypto_dsa.c")},
    # (the AES reads the game's archives for the mods' edits of its files too, runtime/rc_psarc.c: in the hook
    # points' tests)
    **{"shims/game/" + f: rule(ALL, build=ALL, run=ALL, suites=["ct.game", "hooks"])
       for f in ("include/rs_crypto.h", "src/crypto_aes.c", "src/crypto_internal.h")},
    # (the engine's foundation, which arm64's has too: linux/mac/mac.mk's efd and efd_qi)
    **{"shims/game/" + f: rule(MAC_GAME, build=(MAC, LINUX_ARM64), run=(MAC, LINUX_ARM64), suites=["ct.game"])
       for f in ("include/rs_efd.h", "include/rs_game.h", "src/efd_internal.h", "src/ak_hash.c", "src/efd_log.c",
                 "src/efd_id.c", "src/efd_util.c", "src/efd_fixedstring.cpp", "src/efd_msghelper.cpp")},
    # (the Vorbis decoder and the Kiss FFT both games have on Linux: linux/Makefile, whose make check runs their tests)
    **{"shims/game/" + f: rule(build=[LINUX], run=[LINUX], suites=["linux"])
       for f in ("include/rs_vorbis.h", "include/rs_vorbis_game.h", "src/ak_vorbis.c", "third_party/kissfft-131.2.0/")},
    **{"shims/game/test/" + f: rule([MAC], build=MAC_GAME, run=[MAC], suites=["ct.game"])
       for f in ("crypto_cases.h", "efd_fakes.h", "jpeg_cases.h", "lua_api_cases.h", "lua_cases.h", "lua_drive.h",
                 "picture_loaders.h", "png_cases.h", "vectors.h")},
    "shims/game/test/aes_test.c": rule(build=[LINUX], suites=["ct.game"]),
    # (the LZMA SDK's decoder, which Linux alone builds: overrides/mods/sevenzip.c; its make check runs the test)
    "shims/game/third_party/lzma-26.06/": rule([LINUX], build=[LINUX], run=[LINUX]),
    "shims/game/third_party/lzma-26.06/x86_64.py": NOTHING,
    "shims/game/third_party/lzma-26.06/Asm/x86/": NOTHING,  # (what x86_64.py makes LzmaDecOpt-x86_64.S from, by hand)
    "shims/game/test/lzma_test.c": rule(build=[LINUX]), "shims/game/test/lzma_test.py": rule(build=[LINUX]),
    # (Lua, which Linux's program has too; the Mac app's libpng and libjpeg are its own: linux/pictures has Linux's)
    "shims/game/third_party/lua-5.1.4-lnum/": rule(MAC_GAME, build=MAC_GAME, run=MAC_GAME, suites=["ct.game"]),
    "shims/libstdcxx/": rule([MAC], build=[MAC], run=[MAC], suites=["ct.shims"]),
    # (the GNU runtime the game imports, natively: iOS's, and a Mac app's only when built with RC_GNU_STDCXX)
    "shims/libstdcxx/gnu/": rule(suites=["ct.shims", "ios.compile"]),
    "shims/libstdcxx/test/": rule(suites=["ct.shims", "ios.compile"]),
    "CMakeLists.txt": rule([MAC], build=[MAC], suites=["ct.shims"]),
    "cmake/": rule([MAC], build=[MAC], suites=["ct.shims"]),

    # Learn & Play's: its app on the Mac, and what the Linux edition takes of it. There its setup runs the installer's
    # steps and tools from the AppImage (linux/install/rs_lp.py), and its program is compiled from the Win32 layer, the
    # D3D9 and audio layers, the Steam face, the online layer and the app (linux/lp/lp.mk).
    "win-x86/": rule([LP], build=[LP], run=[LP], suites=["lp.shims"]),
    "win-x86/install/": rule(LP_GAME, suites=["lp.install", "linux"], installer=True),
    "win-x86/unpack/": rule(LP_GAME, suites=["lp.install", "lp.unpack", "linux"], installer=True),
    # (the code image's tools and the DLL rebaser)
    **{"win-x86/" + d: rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["lp.shims", "lp.install", "linux"],
                            installer=True)
       for d in ("image/", "imports/", "d3dx/")},
    "win-x86/harvest/": NOTHING,
    # (Wine's C runtime, win-x86/crt/wine/make.sh, is in no release: a build has it when asked, LP_CRT, to compare ours
    # with; and the probes: Linux's make check runs the pair's, check-lp-crt)
    "win-x86/crt/wine/": rule(suites=["lp.crt"]),
    "win-x86/crt/wine/build.sh": rule(suites=["lp.crt", "linux"]),
    "win-x86/crt/wine/lp_crt.c": rule(build=[LINUX], suites=["lp.crt"]),
    "win-x86/crt/tests/": rule(build=[LINUX], suites=["lp.crt"]),
    "win-x86/shaders/": rule([LP], run=[LP], suites=["lp.shaders"]),
    **{"win-x86/shaders/" + f: rule([LP], build=[LINUX], run=[LP], suites=["lp.shaders", "linux"])
       for f in ("lp_shaders.c", "programs.tsv")},
    "win-x86/shims/": rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["lp.shims"]),
    # (the audio layer: make -C linux check-lp-audio builds it, on the Linux edition's sound (linux/lp/lp_audio.c), and
    # runs its test, win-x86/shims/audio/tests/test_audio.c, with no sound system and on a made-up one. Its host on
    # Core Audio is the Mac's alone)
    "win-x86/shims/audio/": rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["lp.audio", "linux"]),
    "win-x86/shims/audio/wa_coreaudio.c": rule([LP], build=[LP], run=[LP], suites=["lp.audio"]),
    "win-x86/shims/steam/": rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["lp.steam"]),
    # (the D3D9 layer: on Linux make -C linux check-d3d9 builds it and its host test, win-x86/test/d3d9_test.c, with
    # the pieces of the Win32 layer and the runtime it links, on the renderer's OpenGL backend)
    "win-x86/shims/d3d9/": rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["lp.d3d9"]),
    "win-x86/shims/win32_d3d9.c": rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["lp.d3d9"]),
    # (its COM objects are the native D3DX's too: win32_d3dx.c, tested by lp.shims and, on Linux, make -C linux check)
    **{"win-x86/shims/d3d9/d3d9_thunk" + e: rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["lp.d3d9", "lp.shims", "linux"])
       for e in (".c", ".h")},
    **{"win-x86/shims/win32_d3dx" + e: rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["lp.shims", "linux"])
       for e in (".c", ".h", "_effect.c")},
    # (the built-in fixes name the game through the tables, and tools/targets/check.py reads them)
    "win-x86/shims/win32_overrides.c": rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["targets", "lp.shims"]),
    **{"win-x86/shims/" + f: rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["targets", "lp.shims", "linux"])
       for f in ("win32_json.c", "win32_efd.c", "win32_efd.h", "win32_kissfft.c", "win32_vorbis.c", "win32_zlib.c",
                 "win32_crypto.c", "win32_png.c", "win32_jpeg.c", "win32_native.h", "win32_scene.c", "win32_scene.h",
                 "win32_trail.h", "win32_loops.c", "win32_spectrum.c", "win32_archive.c", "win32_effects.c",
                 "win32_detect.c", "win32_glue.c", "win32_highway.c", "win32_reverb.c",
                 "win32_scene2.c", "win32_scene_walk.h", "win32_things.c",
                 "win32_sound.c", "win32_sound.h", "win32_block.c", "win32_lastmoment.c")},
    # (the native drawing, on the D3D9 layer's own functions; win-x86/test/draw_compare.sh holds it to the game's own,
    # by hand, as it takes an install's build of the game)
    **{"win-x86/shims/" + f: rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["targets", "lp.shims", "lp.d3d9", "linux"])
       for f in ("win32_draw.c", "win32_draw.h", "win32_render.c", "win32_render.h")},
    "win-x86/shims/tests/": rule(suites=["lp.shims"]),
    # (the handle table, the guest objects and the frame: every shim suite of Learn & Play compiles them; all but
    # win32_ksync.c go into the D3D9 layer's test on Linux too, make -C linux check-d3d9, and the guest objects and
    # win32_ksync.c into the audio layer's, make -C linux check-lp-audio)
    **{"win-x86/shims/" + f: rule(LP_GAME, build=LP_GAME, run=LP_GAME,
                                  suites=["lp.shims", "lp.audio", "lp.steam", "lp.online", "lp.d3d9", "linux"])
       for f in ("win32_ksync.c", "win32_guestobj.c", "win32_guestobj.h", "win32_frame.c", "win32_handles.h",
                 "win32_shims.h")},
    "win-x86/online/": rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["lp.online"]),
    # (settings: the test compiles lp_settings.c beside the Mac launcher's reader; the window is the Mac's alone,
    # linux/lp/lp_window.c being Linux's)
    "win-x86/app/": rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["lp.screen", "settings"]),
    "win-x86/app/lp_window.m": rule([LP], build=[LP], run=[LP], suites=["lp.screen"]),
    # (its options reader, which on Linux takes the Linux edition's own sound switches too, and which the Linux
    # installer's Learn & Play page is held to: linux/install/rs_settings.py)
    "win-x86/app/lp_settings.c": rule(LP_GAME, build=LP_GAME, run=LP_GAME, suites=["lp.screen", "settings", "linux"]),
    "win-x86/test/": rule(suites=["lp.screen", "lp.d3d9"]),
    # (make -C linux check-lp-bink plays the made-up videos with it)
    "win-x86/bink/tests/bink_probe.c": rule(build=[LINUX], suites=["lp.shims"]),
    # (by hand, with a player's translated game: docs/windows/TESTING.md)
    **{"win-x86/test/" + f: NOTHING
       for f in ("natives_compare.c", "natives_compare.sh", "library_compare.sh", "lp_game_code.h", "lp_dlls.h",
                 "pictures_compare.c", "engine_compare.h", "engine_compare.sh", "scene_compare.c", "loops_compare.c",
                 "spectra_compare.c", "json_compare.c", "archive_compare.c", "effects_compare.c",
                 "detect_compare.c", "glue_compare.c", "highway_compare.c", "detection_compare.c",
                 "reverb_compare.c", "things_compare.c", "sound_compare.c",
                 "string_compare.c")},
    # (make -C linux check-d3d9 and lp-check)
    "win-x86/test/d3d9_test.c": rule(build=[LINUX], suites=["lp.d3d9"]),
    "win-x86/test/lp_screen_test.c": rule(build=[LINUX], suites=["lp.screen"]),
    # (by hand, with an install's build of the game)
    "win-x86/test/draw_compare.": rule(run=[LINUX]),
    "win-x86/README.md": NOTHING,

    # iPhone and iPad (experimental, not in a release's installer).
    "ios/": rule(suites=["ios.compile"]),
    # (netguard: its bind_test compiles the binding of the game's imports to the guard)
    "ios/mac/rc_ios_bind.c": rule(suites=["ios.compile", "netguard"]),
    # (ct.audio: audio.ios.pick runs its choice of a USB input)
    "ios/compat/rs_usb_pick.h": rule(suites=["ct.audio", "ios.compile"]),
    # (settings: test_settings.py runs its Rocksmith.ini forcing beside the Mac launcher's)
    "ios/mac/rsp_ios_launch.c": rule(suites=["ios.compile", "settings"]),

    # Android (a beta: its apps are built on the owner's PC, android/build_lp.py, build_mac.py).
    "android/": rule(suites=["android.compile"]),
    # (the x86-64 AppImage carries them for its installer's button, linux/install/rs_android.py: linux/Makefile's ANDROID_PARTS)
    **{"android/" + f: rule(build=[LINUX], suites=["android.compile", "linux"])
       for f in ("build_lp.py", "build_mac.py", "android_settings.py", "deploy.py", "pack_apk.py")},
    # (linux/Makefile includes it, where the compiler is the NDK's)
    "android/android.mk": rule(build=[LINUX], suites=["android.compile"]),
    # (the renderer's OpenGL ES 3 layer and its recorder, which no Linux build has but make -C linux check-gles')
    **{"linux/gl/" + f: rule(suites=["android.compile"])
       for f in ("gles.c", "gles_etc.h", "gles_shader.c", "gles_tex.c", "glrec.c", "gen_glrec.py")},
}

# The iOS builds (ios/build_lp.sh, ios/build_mac.sh) compile these too: what of them builds without the game is
# ios/check.sh's. (They build the Mac and Learn & Play editions' apps: netguard_linux.c is Linux's alone, and the
# guard's self-test is built by the netguard suite and Linux's make check, neither of them an iOS build.)
IOS_BUILT = ("shims/opengl/", "shims/coreaudio/", "shims/platform/", "win-x86/app/", "win-x86/shims/",
             "win-x86/online/", "tools/ws7/recomp/app/", "tools/ws7/recomp/runtime/", "tools/targets/",
             "shims/game/", "shims/steam/src/", "shims/cg/", "shims/bink/", "tools/ws7/recomp/overrides/",
             "tools/ws8/netguard/", "shims/include/", "shims/libstdcxx/test/")
for _prefix, _rule in RULES.items():
    if _prefix.startswith(IOS_BUILT) and set(_rule["build"]) & set(BOTH):
        _rule["suites"] += ("ios.compile",)

# What the x86-64 AppImage's build compiles or carries, the arm64 one's does too, and a run there shows it on a CPU and
# a page size of its own. So wherever a rule names Linux's build, arm64's is asked for with it, and with Linux's run
# arm64's; but for what only the x86-64 program has: the Mac game's code run as it is.
X86_64_ALONE = ("linux/src/loader.c", "linux/src/patch.c", "linux/src/direct.c", "linux/src/libraries.c",
                "linux/gen_mids.py", "linux/gen_edits.py", "linux/patch-sites.tsv", "linux/patch-edits.tsv", "linux/test/call_test.c",
                "linux/test/patch_test.c", "linux/test/crypto_test.c",
                "android/build_lp.py", "android/build_mac.py", "android/android_settings.py", "android/deploy.py",
                "android/pack_apk.py")
for _prefix, _rule in RULES.items():
    if LINUX in _rule["build"] and _prefix not in X86_64_ALONE:
        for _k in ("build", "run"):
            if LINUX in _rule[_k] and LINUX_ARM64 not in _rule[_k]:
                _rule[_k] += (LINUX_ARM64,)

EVERYTHING = rule(ALL, build=BUILDS, run=RUNS, suites=tuple(SUITES), installer=True)


def rule_for(path):
    """The rule of the longest prefix matching PATH, or None."""
    if path.endswith(".md") and path not in RULES:
        return NOTHING  # words, wherever they are: a README beside code too, unless a test reads its figures
    best = None
    for prefix in RULES:
        hit = path.startswith(prefix) if prefix.endswith("/") else path == prefix
        if hit and (best is None or len(prefix) > len(best)):
            best = prefix
    return RULES[best] if best is not None else None


# What android/check.sh compiles of the others', with Android's C library: in the app without a game (android/build_stub.sh),
# and in both games' libraries, of which here is what has an #ifdef of Android's (test_release.py looks for one that is
# missing) and the makefiles. Each keeps its own rule, or its folder's.
ANDROID_BUILT = ("linux/Makefile", "linux/lp/lp.mk", "linux/mac/mac.mk", "linux/compat/", "linux/darwin/", "linux/gl/gles.h",
                 "linux/gl/glrec.h", "linux/gl/picture_gl.c", "linux/src/hdr_window.c", "linux/lp/lp_host.c", "linux/lp/lp_window.c", "linux/src/imports.c",
                 "linux/src/main.c", "linux/src/sdl_screen.c", "linux/src/shell.c", "linux/src/translated.c", "linux/src/upscale.c",
                 "ios/mac/rsp_ios_launch.c", "tools/ws7/recomp/overrides/mods/menu_options_common.c",
                 "tools/ws7/recomp/overrides/mods/mods.c", "tools/ws7/recomp/overrides/src/audio_ring.c",
                 "tools/ws7/recomp/runtime/rc_file.c",
                 "tools/ws8/netguard/netguard_linux.c", "tools/ws8/netguard/netguard_rules.h", "win-x86/app/lp_main.c",
                 "win-x86/app/lp_screen.c", "win-x86/app/lp_settings.c", "win-x86/shims/d3d9/", "win-x86/shims/win32_d3d9.c",
                 "win-x86/shims/win32_kernel32.c", "win-x86/shims/win32_menu_options.c", "win-x86/test/d3d9_test.c")
for _path in ANDROID_BUILT:
    RULES[_path] = dict(rule_for(_path))
    RULES[_path]["suites"] += ("android.compile",)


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
    order = list(ALL)
    return {
        "editions": [e for e in order if e in got["editions"]],
        "build": [e for e in BUILDS if e in got["build"]],
        "run": [e for e in RUNS if e in got["run"]],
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


NAMES = {MAC: "Mac", LP: "Learn & Play", LINUX: "Linux", LINUX_ARM64: "Linux (arm64)"}


def words(editions, none="none"):
    names = [NAMES[e] for e in editions]
    return ", ".join(names[:-1]) + " and " + names[-1] if len(names) > 1 else names[0] if names else none


def owed(s):
    """What scope S calls for that is made on Linux, and so by neither scope.py nor check.py: Linux's build and its
    game run, and those of the Mac game's program on arm64, each {"what", "how"}."""
    out = []
    if LINUX in s["build"]:
        out.append({"what": "the Linux build", "how": LINUX_BUILD})
    if LINUX in s["run"]:
        out.append({"what": "a Linux game run", "how": LINUX_RUN})
    if LINUX_ARM64 in s["build"]:
        out.append({"what": "the arm64 Linux build", "how": LINUX_ARM64_BUILD})
    if LINUX_ARM64 in s["run"]:
        out.append({"what": "an arm64 Linux game run", "how": LINUX_ARM64_RUN})
    return out


def report(s, since):
    out = ["Since %s: %d files changed." % (since, s["files"])]
    if s["unknown"]:
        out.append("No rule for (counted as everything; add one to tools/release/scope.py):")
        out += ["  " + p for p in s["unknown"]]
    out.append("Editions reached:  " + words(s["editions"]))
    out.append("Game builds:       " + words(s["build"]))
    out.append("Game runs:         " + words(s["run"]))
    if LINUX in s["build"]:
        out.append("Linux's build:     " + LINUX_BUILD)
    if LINUX in s["run"]:
        out.append("Linux's run:       " + LINUX_RUN)
    if LINUX_ARM64 in s["build"]:
        out.append("arm64 Linux build: " + LINUX_ARM64_BUILD)
    if LINUX_ARM64 in s["run"]:
        out.append("arm64 Linux run:   " + LINUX_ARM64_RUN)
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
        s = dict(EVERYTHING, editions=list(ALL), build=list(BUILDS), run=list(RUNS), suites=list(SUITES),
                 unknown=[], files=len(paths))
    s["since"] = since
    print(json.dumps(s, indent=2) if a.json else report(s, since))


if __name__ == "__main__":
    main()
