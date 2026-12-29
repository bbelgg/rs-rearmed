#!/usr/bin/env python3
"""Tests of the release tools: scope.py's rules, bump.py's edits and lib.sh's Linux files, on made-up trees. No game,
no network, no git remote."""
import base64
import fnmatch
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bump   # noqa: E402
import scope  # noqa: E402


class Scope(unittest.TestCase):
    # Whose builds and runs a change to every edition's code calls for, and to one game's
    EVERY = ["mac", "lp", "linux", "linux-arm64"]
    MAC_GAME = ["mac", "linux", "linux-arm64"]
    LP_GAME = ["lp", "linux", "linux-arm64"]

    def test_words_need_nothing(self):
        s = scope.scope(["README.md", "docs/mac/PLAN.md", "docs/release/next.md", "win-x86/README.md", "VERSION",
                         ".recomp.json"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"], s["unknown"]), ([], [], [], [], []))
        self.assertFalse(s["installer"])

    def test_a_readme_beside_code_needs_nothing(self):
        self.assertIs(scope.rule_for("tools/targets/README.md"), scope.NOTHING)
        self.assertIs(scope.rule_for("shims/steam/README.md"), scope.NOTHING)

    def test_learn_and_play_and_no_mac_game(self):
        s = scope.scope(["win-x86/shims/win32_net.c"])
        self.assertEqual((s["editions"], s["build"], s["run"]), (["lp", "linux"], self.LP_GAME, self.LP_GAME))
        self.assertEqual(s["suites"], ["lp.shims", "ios.compile"])
        # the built-in fixes name the game through the tables
        s = scope.scope(["win-x86/shims/win32_overrides.c"])
        self.assertEqual((s["build"], s["run"], s["suites"]), (self.LP_GAME, self.LP_GAME, ["targets", "lp.shims", "ios.compile"]))
        s = scope.scope(["tools/targets/names/overrides/win32.list"])
        self.assertEqual((s["build"], s["run"], s["suites"]),
                         (self.LP_GAME, self.LP_GAME, ["targets", "lp.install", "ios.compile"]))
        # the Mac app of it alone
        s = scope.scope(["win-x86/app/lp_window.m"])
        self.assertEqual((s["editions"], s["build"], s["run"]), (["lp"], ["lp"], ["lp"]))

    def test_the_mac_alone(self):
        s = scope.scope(["shims/steam/steam_api.c"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]), (["mac"], ["mac"], ["mac"], ["steam"]))

    def test_shared_code_reaches_both(self):
        for path in ("shims/opengl/src/metal/mtl_draw.m", "tools/ws7/recomp/runtime/rc32_imports.c",
                     "shims/coreaudio/rs_audio_host.c", "shims/platform/src/rsp_shell.m"):
            s = scope.scope([path])
            self.assertEqual((s["build"], s["run"]), (["mac", "lp"], ["mac", "lp"]), path)

    def test_linux_alone(self):
        s = scope.scope(["linux/darwin/dw_file.c"])
        # (the arm64 AppImage's programs compile the Darwin layer too, and the arm64 thunks read it; so does Android's app)
        self.assertEqual((s["editions"], s["build"], s["run"], sorted(s["suites"])),
                         (["linux"], ["linux", "linux-arm64"], ["linux", "linux-arm64"], ["android.compile", "linux", "thunks"]))
        # (the x86-64 program's own: the Mac game's code run as it is)
        for path in ("linux/src/loader.c", "linux/patch-sites.tsv"):
            s = scope.scope([path])
            self.assertEqual((s["editions"], s["build"], s["run"]), (["linux"],) * 3, path)
        self.assertEqual(scope.scope(["linux/test/patch_test.c"])["build"], ["linux"])
        s = scope.scope(["linux/first_run.py"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]), (["linux"], [], ["linux"], ["linux"]))
        # (the setup is Python the AppImage carries: a run, no build; the tests are make check's: a build, no run)
        s = scope.scope(["linux/install/rs_install.py"])
        self.assertEqual((s["editions"], s["build"], s["run"]), (["linux"], [], ["linux"]))
        for path in ("linux/install/container-build.sh", "linux/Makefile", "linux/lp/lp_audio.c", "linux/lp/lp.mk",
                     "tools/ws7/recomp/runtime/rc_folder.c"):
            s = scope.scope([path])
            self.assertEqual((s["editions"], s["build"], s["run"]),
                             (["linux"], ["linux", "linux-arm64"], ["linux", "linux-arm64"]), path)
        for path in ("linux/test/layer_test.c", "linux/lp/test/made_up_backend.c"):
            s = scope.scope([path])
            self.assertEqual((s["editions"], s["build"], s["run"]), ([], ["linux", "linux-arm64"], []), path)
        # (Learn & Play's setup and its build on the player's PC)
        for path in ("linux/install/rs_lp.py", "linux/install/lp_build_linux.py"):
            s = scope.scope([path])
            self.assertEqual((s["editions"], s["build"], s["run"]), (["linux"], [], ["linux", "linux-arm64"]), path)
        # (the 64-bit runtime's test: arm64's make check alone builds it)
        s = scope.scope(["linux/test/rt64_test.c"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]), ([], ["linux-arm64"], [], []))
        # (the Mac game's program on arm64: arm64's build and run; mac.mk, which x86-64's Makefile reads, both builds)
        s = scope.scope(["linux/src/translated.c"])
        self.assertEqual((s["editions"], s["build"], s["run"]), (["linux"], ["linux-arm64"], ["linux-arm64"]))
        s = scope.scope(["linux/mac/test/nogame.py"])
        self.assertEqual((s["editions"], s["build"], s["run"]), ([], ["linux-arm64"], []))
        self.assertEqual(scope.scope(["linux/mac/mac.mk"])["build"], ["linux", "linux-arm64"])
        # (and its build on the player's PC)
        s = scope.scope(["linux/install/mac_build_linux.py"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]),
                         (["linux"], ["linux-arm64"], ["linux-arm64"], ["linux"]))
        s = scope.scope(["linux/install/test_mac_build_linux.py"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]), ([], [], [], ["linux"]))
        # (and its setup, which the arm64 AppImage carries)
        for path in ("linux/install/rs_mac.py", "linux/install/mac_driver.py"):
            s = scope.scope([path])
            self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]),
                             (["linux"], ["linux-arm64"], ["linux-arm64"], ["linux"]), path)
        for name in ("test_rs_mac.py", "test_lp_build_linux.py"):
            s = scope.scope(["linux/install/" + name])
            self.assertEqual((s["editions"], s["run"], s["suites"]), ([], [], ["linux"]), name)
        self.assertEqual(scope.scope(["linux/test_loader.py"])["build"], [])
        s = scope.scope(["linux/first_run.py"])
        self.assertEqual((s["editions"], s["build"], s["run"]), (["linux"], [], ["linux"]))
        self.assertEqual(scope.scope(["tools/release/linux.sh"])["build"], ["linux", "linux-arm64"])
        self.assertEqual(scope.scope(["tools/ws8/netguard/netguard_linux.c"])["run"], ["linux", "linux-arm64"])
        # (words whose figures the import table's test reads: that test, and no build or run)
        for path in ("docs/linux/DESIGN.md", "linux/README.md"):
            s = scope.scope([path])
            self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]), ([], [], [], ["linux"]), path)
        for path in ("tools/targets/names/mids.list", "tools/targets/mac-x64/mids.map",
                     "tools/ws7/recomp/overrides/mods/framerate.c"):
            self.assertIn("linux", scope.scope([path])["suites"], path)

    def test_what_the_linux_program_compiles_of_the_others_reaches_linux(self):
        for path in ("tools/ws7/recomp/overrides/src/audio_in.c", "tools/ws7/recomp/runtime/rc_file.c",
                     "tools/ws7/recomp/runtime/rc_asset.c", "tools/ws7/recomp/runtime/rc_mods.c",
                     "tools/ws7/recomp/runtime/rc_mid.h",
                     "tools/ws7/recomp/overrides/mods/mods_shared.c", "tools/ws7/recomp/overrides/mods/game_state.c",
                     "tools/ws7/recomp/runtime/rc_game.h", "tools/targets/names/hooks.list",
                     "shims/opengl/src/rs_gfx.c", "shims/platform/src/rsp_engine.c", "shims/coreaudio/rs_audio_input.c",
                     "shims/include/rs_render.h", "tools/ws7/recomp/xlat/core.py",
                     "tools/ws7/recomp/build/gen_image.py", "tools/ws7/vtables/macho.py",
                     "tools/ws7/recomp/runtime/rc32_hook.c", "tools/ws7/recomp/runtime/rc32_mem.c",
                     "tools/ws7/recomp/runtime/rc.h", "tools/ws7/recomp/runtime/rc_hook.c",
                     "shims/game/src/crypto_aes.c"):
            s = scope.scope([path])
            self.assertEqual((s["editions"], s["build"], s["run"]), (["mac", "lp", "linux"], self.EVERY, self.EVERY),
                             path)
        # (the guard's rules: the Mac's guard is built by the install, Learn & Play's and Linux's with the game)
        s = scope.scope(["tools/ws8/netguard/netguard_rules.h"])
        self.assertEqual((s["editions"], s["build"], s["run"]), (["mac", "lp", "linux"], self.LP_GAME, self.EVERY))
        # (the mods it leaves out: every program has the list, and the mods suite holds it to mods.json)
        s = scope.scope(["tools/ws7/recomp/runtime/rc_mods_known.inc"])
        self.assertEqual((s["build"], s["run"]), (self.EVERY, self.EVERY))
        self.assertIn("mods", s["suites"])
        # (the Mac game's own: the Mac app and Linux, not Learn & Play)
        for path in ("shims/game/src/crypto_game.c", "shims/cg/src/cg_shim.cpp",
                     "tools/ws7/recomp/app/seam_platform.c", "tools/targets/mac-x64/mids.map"):
            s = scope.scope([path])
            self.assertEqual((s["editions"], s["build"], s["run"]), (["mac", "linux"], self.MAC_GAME, self.MAC_GAME),
                             path)
        # (Learn & Play's: its app on the Mac, and its program on Linux)
        for path in ("win-x86/shims/win32_kernel32.c", "win-x86/shims/audio/wa_engine.c",
                     "win-x86/shims/d3d9/d3d9_device.c", "win-x86/shims/steam/steam32.c", "win-x86/online/online32.c",
                     "win-x86/app/lp_main.c", "win-x86/imports/lp_harvest.py", "tools/targets/win-x86/edits.map"):
            s = scope.scope([path])
            self.assertEqual((s["editions"], s["build"], s["run"]), (["lp", "linux"], self.LP_GAME, self.LP_GAME), path)
        s = scope.scope(["win-x86/install/lp_build.py"])
        self.assertEqual((s["editions"], s["build"], s["run"]), (["lp", "linux"], [], []))
        # (the 64-bit runtime the Mac game's arm64 build links: built by Linux's Makefile there, on arm64 alone, so
        # arm64's build and run, not x86-64's; and the Mac app's)
        for path in ("tools/ws7/recomp/runtime/rc_tramp.c", "tools/ws7/recomp/runtime/rc_image.c",
                     "tools/ws7/recomp/runtime/rc_native_arm64.S",
                     "tools/ws7/recomp/overrides/src/rc_ov.c"):
            s = scope.scope([path])
            self.assertEqual((s["editions"], s["build"], s["run"]), (["mac", "lp", "linux"],
                                                                     ["mac", "lp", "linux-arm64"],
                                                                     ["mac", "lp", "linux-arm64"]), path)
        # (and what it doesn't: Metal, the recompiler, the Mac app's own)
        for path in ("shims/opengl/src/metal/mtl_draw.m", "tools/ws7/recomp/runtime/rc_objc.c",
                     "tools/ws7/recomp/app/rc_main.c", "shims/game/src/efd_util.c", "tools/ws8/netguard/netguard.c",
                     "shims/bink/CMakeLists.txt", "win-x86/app/lp_window.m",
                     "win-x86/shims/audio/wa_coreaudio.c", "win-x86/build/build.sh", "win-x86/shaders/corpus.py"):
            self.assertNotIn("linux", scope.scope([path])["build"], path)
        self.assertEqual(scope.scope(["tools/play-native/gamefiles.py"])["editions"], ["mac", "lp", "linux"])
        self.assertEqual(scope.scope(["tools/steamless/decrypt.py"])["editions"], ["mac", "linux"])

    def test_what_linux_makefile_takes_from_the_others_calls_for_a_linux_build(self):
        """Every file of the other editions that linux/Makefile names (a source, a header, a list or a generator it
        reads, a wildcard's files) calls for Linux's build; named only where the Makefile builds for arm64
        (`ifeq ($(ARCH),aarch64)`, and mac/mac.mk), for arm64's, or Linux's where the AppImage's build compiles it all
        the same (a header another of its sources includes); what its AppImage carries (appdir) reaches Linux. So a
        file the Makefile takes on gets a rule here in the same change."""
        try:
            files = set(p for p in scope.git("ls-files").split("\n") if p)
        except Exception:
            self.skipTest("not a git checkout")
        with open(os.path.join(scope.ROOT, "linux", "Makefile")) as f:
            text = f.read()
        var = dict(re.findall(r"^([A-Z_]+) *[:?]?= *(\.\./\S+)$", text, re.M))
        build, packed = text.split("\nappdir:", 1)

        def named(part):
            out = set()
            for word in re.findall(r"(?:\$\([A-Z_]+\)|\.\.)/[\w./*+-]+", part):
                word = re.sub(r"\$\(([A-Z_]+)\)", lambda m: var.get(m.group(1), m.group(0)), word)
                if not word.startswith("../") or "$" in word:
                    continue  # the build's own output, or a variable of no folder
                path = os.path.relpath(os.path.normpath(os.path.join(scope.ROOT, "linux", word)), scope.ROOT)
                out.update(p for p in files if p.count("/") == path.count("/") and fnmatch.fnmatchcase(p, path))
            return out

        def by_arch(part):
            """PART's lines in two: those of every architecture, and those inside an arm64 conditional (not its else)"""
            common, arm64, open_ = [], [], []
            for line in part.split("\n"):
                if line.startswith(("ifeq", "ifneq", "ifdef", "ifndef")):
                    open_.append(line.split() == ["ifeq", "($(ARCH),aarch64)"])
                elif line.startswith("else") and open_:
                    open_[-1] = False
                elif line.startswith("endif") and open_:
                    open_.pop()
                (arm64 if any(open_) else common).append(line)
            return "\n".join(common), "\n".join(arm64)
        common, arm64 = by_arch(build)
        # (and Learn & Play's program, lp.mk, its runtime by name)
        with open(os.path.join(scope.ROOT, "linux", "lp", "lp.mk")) as f:
            lp_mk = f.read()
        runtime = re.search(r"^LP_RT = (.*)$", lp_mk, re.M).group(1).split()
        common += "\n" + lp_mk + "\n" + " ".join("$(RUNTIME)/%s.c" % n for n in runtime)
        # (and what the Makefile includes for arm64 alone: the Mac game's program, mac.mk)
        with open(os.path.join(scope.ROOT, "linux", "mac", "mac.mk")) as f:
            mac_common, mac_arm64 = by_arch(f.read())
        self.assertEqual(named(mac_common), set())
        arm64 += "\n" + mac_arm64
        took = named(common)
        self.assertGreater(len(took), 40)
        for p in sorted(took):
            r = scope.rule_for(p)
            if r is not scope.NOTHING:
                self.assertIn("linux", r["build"], p)
        for p in sorted(named(arm64) - took):
            r = scope.rule_for(p)
            if r is not scope.NOTHING:
                self.assertTrue(set(r["build"]) & {"linux", scope.LINUX_ARM64}, p)
        for p in sorted(named(packed)):
            r = scope.rule_for(p)
            if r is not scope.NOTHING:
                self.assertTrue("linux" in r["editions"] or "linux" in r["suites"], p)

    def test_the_vulkan_renderer_calls_for_a_linux_build(self):
        """The renderer is in the Linux AppImage; its tests are built by hand alone, and nothing else would show that they
        stopped compiling."""
        for path, editions in (("shims/opengl/src/vk/vk_host.c", ["linux"]), ("shims/opengl/src/vk/vk_host.h", ["linux"]),
                               ("shims/opengl/test/vk_poor.c", [])):
            s = scope.scope([path])
            self.assertEqual((s["editions"], s["build"]), (editions, ["linux", "linux-arm64"]), path)
            self.assertEqual(bool(s["run"]), bool(editions), path)
            self.assertIn("check-vulkan", scope.owed(s)[0]["how"])
        # (what of the Metal core it compiles, by linux/Makefile's list)
        with open(os.path.join(scope.ROOT, "linux", "Makefile")) as f:
            metal = re.search(r"^VK_MTL = (.*)$", f.read(), re.M).group(1).split()
        self.assertIn("mtl_state", metal)
        for name in metal:
            s = scope.scope(["shims/opengl/src/metal/%s.m" % name])
            self.assertEqual((s["editions"], s["build"], s["run"]), (["mac", "lp"], self.EVERY, ["mac", "lp"]), name)

    def test_what_the_appimage_carries_for_the_games_builds_calls_for_linux(self):
        """The files each game's build on the player's PC reads, which the AppImage carries (the KIT lists of
        linux/install), reach Linux; and but for the version and Learn & Play's install steps, its builds and runs."""
        sys.path.insert(0, os.path.join(scope.ROOT, "linux", "install"))
        import lp_build_linux
        import mac_build_linux
        for kit, arches in ((lp_build_linux.KIT, {"linux", scope.LINUX_ARM64}),
                            (mac_build_linux.KIT, {scope.LINUX_ARM64})):
            for p in lp_build_linux.kit_files(scope.ROOT, kit):
                r = scope.rule_for(p)
                if r is scope.NOTHING:
                    continue
                self.assertIn("linux", r["editions"], p)
                if not p.startswith("win-x86/install/"):
                    self.assertLessEqual(arches, set(r["build"]), p)
                    self.assertLessEqual(arches, set(r["run"]), p)

    def test_linux_builds_and_runs_are_owed_by_name(self):
        self.assertEqual([o["what"] for o in scope.owed(scope.scope(["linux/darwin/dw_file.c"]))],
                         ["the Linux build", "a Linux game run", "the arm64 Linux build", "an arm64 Linux game run"])
        self.assertEqual([o["what"] for o in scope.owed(scope.scope(["linux/first_run.py"]))], ["a Linux game run"])
        self.assertEqual(scope.owed(scope.scope(["win-x86/app/lp_window.m"])), [])
        # (arm64's alone, for what the x86-64 AppImage's build doesn't compile)
        self.assertEqual([o["what"] for o in scope.owed(scope.scope(["tools/ws7/recomp/runtime/rc_tramp.c"]))],
                         ["the arm64 Linux build", "an arm64 Linux game run"])
        self.assertEqual(len(scope.owed(scope.EVERYTHING)), 4)

    def test_what_one_edition_borrows_from_the_other_reaches_both(self):
        s = scope.scope(["shims/steam/src/interfaces.cpp"])
        # (and Linux's libsteam_api.so is built from it too)
        self.assertEqual((s["editions"], s["build"], s["run"]), (["mac", "lp", "linux"], self.EVERY, self.EVERY))
        self.assertEqual(s["suites"], ["steam", "lp.steam", "ios.compile"])  # and the Mac edition's iOS build
        for path in ("tools/play-native/warm-shaders.sh", "tools/rs-env.sh"):
            s = scope.scope([path])
            self.assertEqual(s["editions"], ["mac", "lp"], path)
            self.assertTrue(s["installer"], path)
        self.assertEqual(scope.scope(["tools/play-native/warm-shaders.sh"])["run"], ["mac", "lp"])
        # (and the Linux installer's Learn & Play page, held to its keys, which Linux's build of it takes more of)
        self.assertEqual(scope.scope(["win-x86/app/lp_settings.c"])["suites"],
                         ["settings", "lp.screen", "linux", "ios.compile", "android.compile"])

    def test_what_the_ios_build_compiles_calls_for_its_check(self):
        s = scope.scope(["ios/compat/rs_hal_ios.m"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]), ([], [], [], ["ios.compile"]))
        for path in ("shims/opengl/src/metal/mtl_context.m", "shims/coreaudio/rs_audio_fake.c",
                     "shims/platform/src/rsp_overlay.c", "shims/platform/src/rsp_overlay_text.c", "win-x86/app/lp_main.c", "win-x86/shims/audio/wa_engine.c",
                     "win-x86/online/online32.c"):
            self.assertIn("ios.compile", scope.scope([path])["suites"], path)
        # the tests beside the shims build nothing for iOS
        self.assertNotIn("ios.compile", scope.scope(["win-x86/shims/tests/test_ksync.c"])["suites"])
        # the GNU C++ runtime is iOS's; the released Mac app doesn't link it
        s = scope.scope(["shims/libstdcxx/gnu/gnu_stdcxx.cpp"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]), ([], [], [], ["ct.shims", "ios.compile"]))
        # what Linux's program compiles of the Mac's apps is the iOS builds' too; what only Linux's build takes isn't
        s = scope.scope(["tools/ws7/recomp/runtime/rc_file.c"])
        self.assertEqual(s["build"], self.EVERY)
        self.assertIn("ios.compile", s["suites"])
        for path in ("tools/ws8/netguard/netguard_linux.c", "tools/ws8/netguard/netguard_test.c",
                     "linux/darwin/dw_file.c", "linux/test/layer_test.c"):
            self.assertNotIn("ios.compile", scope.scope([path])["suites"], path)

    def test_the_android_app_is_checked_without_a_game_and_reaches_no_edition(self):
        for path in ("android/app/rs_android_app.c", "linux/gl/gles.c", "linux/gl/gen_glrec.py"):
            s = scope.scope([path])
            self.assertEqual((s["build"], s["run"], s["suites"]), ([], [], ["android.compile"]), path)
        self.assertEqual(scope.scope(["android/README.md"])["suites"], [])
        # (what the x86-64 AppImage carries for its installer's button)
        s = scope.scope(["android/deploy.py"])
        self.assertEqual((s["build"], s["run"], s["suites"]), (["linux"], [], ["linux", "android.compile"]))
        # (its part of linux/Makefile, for the NDK's compiler alone)
        self.assertEqual(scope.scope(["android/android.mk"])["run"], [])
        # what it compiles of the others' is theirs as before, and its own check's
        for path, build in (("linux/darwin/dw_file.c", self.MAC_GAME[1:]), ("win-x86/shims/d3d9/d3d9_device.c", self.LP_GAME),
                            ("tools/ws8/netguard/netguard_linux.c", self.MAC_GAME[1:])):
            s = scope.scope([path])
            self.assertEqual(s["build"], build, path)
            self.assertIn("android.compile", s["suites"], path)
        out = subprocess.run(["git", "-C", scope.ROOT, "grep", "-l", "__ANDROID__", "--", "*.c", "*.cpp", "*.h", "*.S"], capture_output=True, text=True)
        if out.returncode in (0, 1):  # (not in a copy without git)
            for path in out.stdout.split():
                self.assertIn("android.compile", scope.scope([path])["suites"], path)

    def test_the_longest_prefix_decides(self):
        self.assertEqual(scope.scope(["tools/targets/win-x86/edits.map"])["run"], self.LP_GAME)
        self.assertEqual(scope.scope(["tools/ws7/recomp/app/build.sh"])["build"], ["mac"])
        self.assertEqual(scope.scope(["win-x86/install/lp_install.py"])["build"], [])

    def test_the_installer_needs_no_game(self):
        s = scope.scope(["tools/installer/RSReARMedInstaller.swift"])
        # (the sheet's keys, the installer replacing itself, and the third-party mods it installs)
        # (and the Linux installer's page is held to this one's lists: the Linux suite, which needs no game either)
        self.assertEqual((s["build"], s["run"], s["suites"]), ([], [], ["settings", "update", "mods", "linux"]))
        self.assertTrue(s["installer"])
        self.assertEqual(scope.scope(["tools/release/sign.swift"])["suites"], ["release", "update", "mods"])

    def test_a_games_figures_are_its_installers_too(self):
        s = scope.scope(["tools/targets/mac-x64/target.toml"])
        self.assertIn("gamefiles", s["suites"])
        self.assertTrue(s["installer"])
        s = scope.scope(["tools/targets/win-x86/target.toml"])
        self.assertIn("lp.install", s["suites"])
        self.assertTrue(s["installer"])

    def test_what_every_shim_suite_compiles_selects_them_all(self):
        s = scope.scope(["win-x86/shims/win32_ksync.c"])["suites"]
        for suite in ("lp.shims", "lp.audio", "lp.steam", "lp.online", "lp.d3d9"):
            self.assertIn(suite, s)
        self.assertEqual(scope.scope(["tools/ws8/netguard/netguard.c"])["run"], ["mac", "lp"])

    def test_a_file_no_rule_knows_is_everything(self):
        s = scope.scope(["somewhere/new.c"])
        self.assertEqual(s["unknown"], ["somewhere/new.c"])
        self.assertEqual(s["suites"], list(scope.SUITES))
        self.assertEqual(s["run"], ["mac", "lp", "linux", "linux-arm64"])

    def test_every_rule_names_real_suites(self):
        for prefix, r in scope.RULES.items():
            for s in r["suites"]:
                self.assertIn(s, scope.SUITES, prefix)
            self.assertLessEqual(set(r["build"]), set(r["editions"]) | set(scope.BUILDS), prefix)
            self.assertLessEqual(set(r["run"]), set(r["editions"]) | set(scope.RUNS), prefix)

    def test_every_file_of_the_repository_has_a_rule(self):
        try:
            files = [p for p in scope.git("ls-files").split("\n") if p]
        except Exception:
            self.skipTest("not a git checkout")
        self.assertEqual([p for p in files if scope.rule_for(p) is None], [])


NEXT = """# The next release: what's new

<!-- how to
write these -->

- **A thing.** It is new.
- Another.
"""
INSTALL = """# Install

<!-- note -->

It downloads the v{version} source. Works once installed by 1.11.0 or later.
"""
TEMPLATE = "**RS Re-ARMed version**\n<!-- e.g. 1.12.0. Finder's Get Info on the app shows it. -->\n"


class Bump(unittest.TestCase):
    def tree(self, **over):
        root = tempfile.mkdtemp()
        files = {
            "VERSION": "1.12.0\n",
            bump.TEMPLATE: TEMPLATE,
            "docs/mac/PLAN.md": "- **A** (new in 1.12.0): x\n- **B** (after 1.12.0, not released): y\n- **C** (not released)\n",
            "docs/windows/PLAN.md": "- **A** (new in 1.12.0): x\n",
            "docs/linux/PLAN.md": "- **L** (not released): z\n- **M** (rearmed-mods' fork; not released): w\n",
            "docs/mac/details/PLAN.md": "- **D** (after 1.12.0, not released): u\n",
            "docs/windows/details/PLAN.md": "- **E** (not released): t\n",
            "docs/linux/details/PLAN.md": "- **P** (not released): v\n",
            "docs/linux/LOG.md": "- **2026-12-10, a thing** (not released). x\n",
            bump.NEXT: NEXT, bump.INSTALL: INSTALL,
        }
        files.update(over)
        for rel, text in files.items():
            os.makedirs(os.path.dirname(os.path.join(root, rel)), exist_ok=True)
            with open(os.path.join(root, rel), "w") as f:
                f.write(text)
        return root

    def read(self, root, rel):
        return bump.read(root, rel)

    def test_the_edits(self):
        root = self.tree()
        out = os.path.join(root, "out")
        bump.bump(root, "1.13.0", out)
        self.assertEqual(self.read(root, "VERSION"), "1.13.0\n")
        self.assertIn("<!-- e.g. 1.13.0. Finder's", self.read(root, bump.TEMPLATE))
        self.assertEqual(self.read(root, "docs/mac/PLAN.md"),
                         "- **A** (new in 1.12.0): x\n- **B** (new in 1.13.0): y\n- **C** (new in 1.13.0)\n")
        self.assertEqual(self.read(root, "docs/windows/PLAN.md"), "- **A** (new in 1.12.0): x\n")
        # (another project's release is not this one's)
        self.assertEqual(self.read(root, "docs/linux/PLAN.md"),
                         "- **L** (new in 1.13.0): z\n- **M** (rearmed-mods' fork; not released): w\n")
        self.assertEqual(self.read(root, "docs/mac/details/PLAN.md"), "- **D** (new in 1.13.0): u\n")
        self.assertEqual(self.read(root, "docs/windows/details/PLAN.md"), "- **E** (new in 1.13.0): t\n")
        self.assertEqual(self.read(root, "docs/linux/details/PLAN.md"), "- **P** (new in 1.13.0): v\n")
        self.assertEqual(self.read(root, "docs/linux/LOG.md"), "- **2026-12-10, a thing** (new in 1.13.0). x\n")

    def test_a_players_pages_lose_their_marks(self):
        page = """# Installing

It has a thing (not released: [how](#a)), another (after 1.12.0, not released)
(not released) and one more (with this, `that` too, not released).

| A row (not released) | not applicable |

## The thing

*Not released yet.*

Not released. With **Game** chosen it does. Not released yet: the
list is shorter. On the thing (not released,
[there](Y.md)).

Experimental, not released, built from a clone. The app (experimental, not released) and so on.
"""
        want = """# Installing

It has a thing ([how](#a)), another
and one more (with this, `that` too).

| A row | not applicable |

## The thing

With **Game** chosen it does. The
list is shorter. On the thing ([there](Y.md)).

Experimental, not released, built from a clone. The app (experimental, not released) and so on.
"""
        design = "It is new (not released).\n\n- **iPhone** (experimental, not released): x\n"
        root = self.tree(**{"README.md": page, "docs/linux/details/INSTALL.md": page, "docs/linux/DESIGN.md": design,
                            "docs/mac/INSTALL.md": "Nothing.\n", "docs/mac/details/INSTALL.md": page,
                            "docs/windows/details/PERFORMANCE.md": page})
        said = bump.bump(root, "1.13.0", os.path.join(root, "out"))
        self.assertEqual(self.read(root, "README.md"), want)
        for full in ("docs/linux/details/INSTALL.md", "docs/mac/details/INSTALL.md",
                     "docs/windows/details/PERFORMANCE.md"):
            self.assertEqual(self.read(root, full), want)
        self.assertEqual(self.read(root, "docs/linux/DESIGN.md"), design)  # (a developer's page: said, not edited)
        self.assertEqual([s for s in said if s.startswith("by hand")],
                         ["by hand, what is in this release: docs/linux/DESIGN.md says \"not released\" on line 1",
                          "by hand, what is in this release: docs/linux/PLAN.md says \"not released\" on line 2"])

    def test_the_notes(self):
        root = self.tree()
        out = os.path.join(root, "out")
        bump.bump(root, "1.13.0", out)
        notes = self.read(out, "notes-1.13.0.md")
        self.assertEqual(notes, "## What's new\n\n- **A thing.** It is new.\n- Another.\n\n## Install\n\n"
                                "It downloads the v1.13.0 source. Works once installed by 1.11.0 or later.\n")
        self.assertNotIn("<!--", notes)

    def test_the_notes_at_the_release_commit(self):
        # What the release workflow asks for: next.md is empty by then, so What's new comes from the commit before.
        root = self.tree()
        out = os.path.join(root, "out")
        bump.bump(root, "1.13.0", out)
        with self.assertRaises(SystemExit):
            bump.notes(root, "1.13.0")
        self.assertEqual(bump.notes(root, "1.13.0", NEXT), self.read(out, "notes-1.13.0.md"))

    def test_next_is_emptied_and_keeps_its_instructions(self):
        root = self.tree()
        bump.bump(root, "1.13.0", os.path.join(root, "out"))
        self.assertEqual(self.read(root, bump.NEXT), "# The next release: what's new\n\n<!-- how to\nwrite these -->\n")
        with self.assertRaises(SystemExit):  # and so a second release has nothing to say yet
            bump.bump(root, "1.14.0", os.path.join(root, "out"))

    def test_a_dry_run_writes_nothing(self):
        root = self.tree()
        out = os.path.join(root, "out")
        said = bump.bump(root, "1.13.0", out, dry=True)
        self.assertEqual(self.read(root, "VERSION"), "1.12.0\n")
        self.assertFalse(os.path.exists(out))
        self.assertIn("VERSION: 1.12.0 -> 1.13.0", said)

    def test_what_is_refused(self):
        root = self.tree()
        for v in ("1.12.0", "1.11.9", "1.13", "v1.13.0"):
            with self.assertRaises(SystemExit):
                bump.bump(root, v, os.path.join(root, "out"))
        with self.assertRaises(SystemExit):
            bump.bump(self.tree(**{bump.TEMPLATE: "no version line\n"}), "1.13.0", os.path.join(root, "out"))
        self.assertEqual(self.read(root, "VERSION"), "1.12.0\n")

    def test_the_commit_message_says_what_was_checked(self):
        root = self.tree()
        out = os.path.join(root, "out")
        os.makedirs(out)
        with open(os.path.join(out, "checks.json"), "w") as f:
            json.dump({"since": "v1.12.0", "results": [
                {"suite": "hooks", "what": "hook points", "status": "pass"},
                {"suite": "decrypt", "what": "decryption", "status": "pass", "note": "1 skipped inside"},
                {"suite": "ct.cg", "what": "Cg", "status": "skip", "note": "no CMake build"}],
                "owed": ["the Linux build", "a Linux game run"]}, f)
        bump.bump(root, "1.13.0", out)
        msg = " ".join(self.read(out, "commit-1.13.0.txt").split())
        self.assertTrue(msg.startswith("Release 1.13.0: "))
        self.assertIn("Since 1.12.0:", msg)
        self.assertIn("by what changed since v1.12.0: hook points, decryption (1 skipped inside).", msg)
        self.assertIn("Skipped: Cg (no CMake build).", msg)
        # (what check.py can't make on a Mac is said to be owed, not passed)
        self.assertIn("Owed on Linux: the Linux build, a Linux game run (say whether each was made, and where).", msg)


class LinuxFiles(unittest.TestCase):
    """lib.sh's lists of the Linux AppImages, one for each architecture, as linux.sh writes them and publish.sh checks
    and uploads them."""
    COMMIT = "c0ffee"

    def setUp(self):
        self.out = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.out)

    def sh(self, script, *args, fails=False):
        env = dict(os.environ, RS_RELEASE_OUT=self.out)
        r = subprocess.run(["bash", "-c", 'source "$0/lib.sh"; ' + script, HERE] + list(args), env=env,
                           capture_output=True, text=True)
        if fails:
            self.assertNotEqual(r.returncode, 0, r.stdout)
            return r.stderr
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout

    def appimage(self, arch, version="1.24.0", text="an AppImage"):
        path = os.path.join(self.out, "RS_Re-ARMed-%s-%s.AppImage" % (version, arch))
        with open(path, "w") as f:
            f.write(text + arch)
        return path

    def built(self, *arches):
        for arch in arches:
            self.sh('rel_linux_list_write 1.24.0 %s "$1" "$2"' % self.COMMIT, arch, self.appimage(arch))

    def check(self, version="1.24.0", commit=COMMIT):
        said = self.sh('rel_linux_files "$1" "$2"; printf "%s\n" "${rel_linux[@]}"; echo ---; '
                       'printf "%s\n" "$rel_linux_wrong"', version, commit)
        files, wrong = said.split("---\n")
        return [os.path.basename(f) for f in files.split()], [w for w in wrong.split("\n") if w]

    def test_a_list_for_each_architecture(self):
        self.built("x86_64", "aarch64")
        with open(os.path.join(self.out, "linux.txt")) as f:
            x86 = f.read().split("\n")
        self.assertEqual(x86[:2], ["version 1.24.0", "commit " + self.COMMIT])
        name, size, sha = x86[2].split()[1:]
        self.assertEqual((name, size, len(sha)), ("RS_Re-ARMed-1.24.0-x86_64.AppImage", "17", 64))
        self.assertTrue(os.path.isfile(os.path.join(self.out, "linux-aarch64.txt")))
        self.assertEqual(self.check(), (["RS_Re-ARMed-1.24.0-x86_64.AppImage", "RS_Re-ARMed-1.24.0-aarch64.AppImage"],
                                        []))

    def test_a_release_needs_both(self):
        self.built("x86_64")
        files, wrong = self.check()
        self.assertEqual(files, ["RS_Re-ARMed-1.24.0-x86_64.AppImage"])
        self.assertEqual(len(wrong), 1)
        self.assertIn("linux-aarch64.txt (tools/release/linux.sh aarch64", wrong[0])
        os.remove(os.path.join(self.out, "linux.txt"))
        self.built("aarch64")
        self.assertIn("linux.txt (tools/release/linux.sh on x86-64 Linux", self.check()[1][0])

    def test_each_list_names_its_own_architecture(self):
        # (an x86-64 AppImage listed as arm64's is not arm64's, and the other way round)
        self.built("x86_64")
        self.sh('rel_linux_list_write 1.24.0 %s aarch64 "$1"' % self.COMMIT, self.appimage("x86_64"))
        self.assertEqual(self.check()[1], ["linux-aarch64.txt lists no aarch64 AppImage"])

    def test_a_changed_file_or_another_commit(self):
        self.built("x86_64", "aarch64")
        self.appimage("aarch64", text="another")
        files, wrong = self.check(commit="beef")
        self.assertEqual(files, ["RS_Re-ARMed-1.24.0-x86_64.AppImage"])
        self.assertIn("RS_Re-ARMed-1.24.0-aarch64.AppImage is not the file linux-aarch64.txt describes", wrong)
        self.assertEqual(len([w for w in wrong if "not made at HEAD" in w]), 2)
        self.assertEqual(len([w for w in self.check(version="1.25.0")[1] if "another version" in w]), 2)

    def test_no_list_without_its_sums(self):
        # (sha256sum on Linux, shasum on a Mac: with neither, linux.sh writes no list, and a list with a file but no
        # sum is no list of that file)
        path = self.appimage("x86_64")
        with open(path, "rb") as f:
            self.assertEqual(self.sh('rel_sha256 "$1"', path).strip(), hashlib.sha256(f.read()).hexdigest())
        self.assertIn("no SHA-256", self.sh('rel_sha256() { :; }; rel_linux_list_write 1.24.0 c0ffee x86_64 "$1"',
                                            path, fails=True))
        self.assertFalse(os.path.exists(os.path.join(self.out, "linux.txt")))
        self.built("x86_64", "aarch64")
        with open(os.path.join(self.out, "linux.txt"), "w") as f:
            f.write("version 1.24.0\ncommit %s\nfile %s 17 \n" % (self.COMMIT, os.path.basename(path)))
        files, wrong = self.check()
        self.assertEqual(files, ["RS_Re-ARMed-1.24.0-aarch64.AppImage"])
        self.assertIn("RS_Re-ARMed-1.24.0-x86_64.AppImage is not the file linux.txt describes", wrong)

    def test_arm64_is_labelled_a_beta(self):
        said = self.sh('rel_linux_upload /o/RS_Re-ARMed-1.24.0-x86_64.AppImage; '
                       'rel_linux_upload /o/RS_Re-ARMed-1.24.0-aarch64.AppImage').split("\n")
        self.assertEqual(said[:2], ["/o/RS_Re-ARMed-1.24.0-x86_64.AppImage",
                                    "/o/RS_Re-ARMed-1.24.0-aarch64.AppImage#RS_Re-ARMed-1.24.0-aarch64.AppImage"
                                    " (arm64, beta)"])

    def test_linux_sh_takes_the_two_architectures_alone(self):
        r = subprocess.run([os.path.join(HERE, "linux.sh"), "riscv64"], capture_output=True, text=True,
                           env=dict(os.environ, RS_RELEASE_OUT=self.out))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("usage: linux.sh [x86_64|aarch64]", r.stderr)



@unittest.skipUnless(sys.platform == "darwin" or shutil.which("openssl"), "no openssl program")
class LinuxSignatures(unittest.TestCase):
    """The AppImages signed (sign-linux.sh) and checked by publish.sh's rule, with a key made here, in a small
    repository of the release scripts whose installer trusts that key."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.tmp)
        self.root, self.out = os.path.join(self.tmp, "repo"), os.path.join(self.tmp, "out")
        os.makedirs(self.out)
        shutil.copytree(HERE, os.path.join(self.root, "tools", "release"),
                        ignore=shutil.ignore_patterns("__pycache__"))
        self.key, self.other = self.make_key("key"), self.make_key("other")
        self.write("VERSION", "1.24.0\n")
        self.write("tools/installer/RSReARMedInstaller.swift",
                   'let updatePublicKey = "%s"\n' % self.sh('rel_key_public "$1"', self.key).strip())
        git = ["git", "-C", self.root, "-c", "user.name=test", "-c", "user.email=test@example.com"]
        for args in (["init", "-q"], ["add", "-A"], ["commit", "-qm", "test"]):
            subprocess.run(git + args, check=True, capture_output=True)
        self.app = os.path.join(self.out, "RS_Re-ARMed-1.24.0-%s.AppImage")
        for arch in ("x86_64", "aarch64"):
            with open(self.app % arch, "w") as f:
                f.write("an AppImage " + arch)
            self.sh('rel_linux_list_write 1.24.0 "$(git -C "$rel_root" rev-parse HEAD)" "$1" "$2"', arch,
                    self.app % arch)

    def make_key(self, name):
        path = os.path.join(self.tmp, name)
        with open(path, "wb") as f:
            f.write(base64.b64encode(os.urandom(32)) + b"\n")
        return path

    def write(self, name, text):
        path = os.path.join(self.root, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(text)

    def run_in(self, argv, key=None):
        env = {k: v for k, v in os.environ.items() if k != "RS_UPDATE_KEY"}
        env.update({"RS_RELEASE_OUT": self.out}, **({"RS_UPDATE_KEY": key} if key else {}))
        return subprocess.run(argv, env=env, capture_output=True, text=True, stdin=subprocess.DEVNULL)

    def sh(self, script, *args):
        r = self.run_in(["bash", "-c", 'set -euo pipefail; source "$0/tools/release/lib.sh"; ' + script, self.root,
                         *args])
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout

    def sign(self, key):
        return self.run_in([os.path.join(self.root, "tools", "release", "sign-linux.sh")], key)

    def sigs(self):
        return sorted(n for n in os.listdir(self.out) if n.endswith(".sig"))

    def test_both_are_signed(self):
        r = self.sign(self.key)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(self.sigs(), [os.path.basename(self.app % a) + ".sig" for a in ("aarch64", "x86_64")])
        good = 'rel_signed "$1" "$2" && echo yes || echo no'
        x86, arm = self.app % "x86_64", self.app % "aarch64"
        self.assertEqual(self.sh(good, x86, x86 + ".sig"), "yes\n")
        self.assertEqual(self.sh(good, x86, arm + ".sig"), "no\n")
        with open(self.key) as f:  # (no output has the key)
            self.assertNotIn(f.read().strip(), r.stdout + r.stderr)

    def test_no_key_or_another_signs_nothing(self):
        for key, words in ((None, "RS_UPDATE_KEY is not set"), (self.other, "not the key the installers trust"),
                           (os.path.join(self.tmp, "none"), "no key at")):
            r = self.sign(key)
            self.assertNotEqual(r.returncode, 0)
            self.assertIn(words, r.stderr)
            self.assertEqual(self.sigs(), [])

    def test_a_file_the_lists_do_not_describe_is_not_signed(self):
        with open(self.app % "x86_64", "a") as f:
            f.write("changed")
        r = self.sign(self.key)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("is not the file linux.txt describes", r.stderr)
        self.assertEqual(self.sigs(), [])

    def test_publish_says_what_is_signed(self):
        """Without --yes it sends nothing: a missing signature is a note, a good one ok, a wrong one a NO."""
        publish = [os.path.join(self.root, "tools", "release", "publish.sh"), "1.24.0"]
        x86, arm = (os.path.basename(self.app % a) for a in ("x86_64", "aarch64"))
        said = self.run_in(publish).stdout
        self.assertIn("note %s has no signature" % x86, said)
        self.assertIn("note %s has no signature" % arm, said)
        self.sign(self.key)
        shutil.copy(self.app % "x86_64" + ".sig", self.app % "aarch64" + ".sig")
        said = self.run_in(publish).stdout
        self.assertRegex(said, r"(?m)^ok +%s is signed with the key the installers trust" % re.escape(x86))
        self.assertRegex(said, r"(?m)^NO +%s\.sig is not that file's signature" % re.escape(arm))


if __name__ == "__main__":
    unittest.main()
