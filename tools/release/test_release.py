#!/usr/bin/env python3
"""Tests of the release tools: scope.py's rules and bump.py's edits, on made-up trees. No game, no network, no git
remote."""
import json
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bump   # noqa: E402
import scope  # noqa: E402


class Scope(unittest.TestCase):
    def test_words_need_nothing(self):
        s = scope.scope(["README.md", "docs/mac/PLAN.md", "docs/release/next.md", "win-x86/README.md", "VERSION"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"], s["unknown"]), ([], [], [], [], []))
        self.assertFalse(s["installer"])

    def test_a_readme_beside_code_needs_nothing(self):
        self.assertIs(scope.rule_for("tools/targets/README.md"), scope.NOTHING)
        self.assertIs(scope.rule_for("shims/steam/README.md"), scope.NOTHING)

    def test_learn_and_play_alone(self):
        s = scope.scope(["win-x86/shims/win32_net.c"])
        self.assertEqual((s["editions"], s["build"], s["run"]), (["lp"], ["lp"], ["lp"]))
        self.assertEqual(s["suites"], ["lp.shims", "ios.compile"])
        # the built-in fixes name the game through the tables
        s = scope.scope(["win-x86/shims/win32_overrides.c"])
        self.assertEqual((s["build"], s["run"], s["suites"]), (["lp"], ["lp"], ["targets", "lp.shims", "ios.compile"]))
        s = scope.scope(["tools/targets/names/overrides/win32.list"])
        self.assertEqual((s["build"], s["run"], s["suites"]),
                         (["lp"], ["lp"], ["targets", "lp.install", "ios.compile"]))

    def test_the_mac_alone(self):
        s = scope.scope(["shims/steam/steam_api.c"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]), (["mac"], ["mac"], ["mac"], ["steam"]))

    def test_shared_code_reaches_both(self):
        for path in ("shims/opengl/metal/mtl_draw.m", "tools/ws7/recomp/runtime/rc_mods.c",
                     "tools/targets/names/hooks.map", "shims/coreaudio/audio_devs.c"):
            s = scope.scope([path])
            self.assertEqual((s["build"], s["run"]), (["mac", "lp"], ["mac", "lp"]), path)

    def test_what_one_edition_borrows_from_the_other_reaches_both(self):
        s = scope.scope(["shims/steam/src/interfaces.cpp"])
        self.assertEqual((s["editions"], s["build"], s["run"]), (["mac", "lp"], ["mac", "lp"], ["mac", "lp"]))
        self.assertEqual(s["suites"], ["steam", "lp.steam", "ios.compile"])  # and the Mac edition's iOS build
        for path in ("tools/play-native/warm-shaders.sh", "tools/rs-env.sh"):
            s = scope.scope([path])
            self.assertEqual(s["editions"], ["mac", "lp"], path)
            self.assertTrue(s["installer"], path)
        self.assertEqual(scope.scope(["tools/play-native/warm-shaders.sh"])["run"], ["mac", "lp"])
        self.assertEqual(scope.scope(["win-x86/app/lp_settings.c"])["suites"], ["settings", "lp.screen", "ios.compile"])

    def test_what_the_ios_build_compiles_calls_for_its_check(self):
        s = scope.scope(["ios/compat/rs_hal_ios.m"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]), ([], [], [], ["ios.compile"]))
        for path in ("shims/opengl/src/metal/mtl_context.m", "shims/coreaudio/rs_audio_fake.c",
                     "shims/platform/src/rsp_overlay.c", "win-x86/app/lp_main.c", "win-x86/shims/audio/wa_engine.c",
                     "win-x86/online/online32.c"):
            self.assertIn("ios.compile", scope.scope([path])["suites"], path)
        # the tests beside the shims build nothing for iOS
        self.assertNotIn("ios.compile", scope.scope(["win-x86/shims/tests/test_ksync.c"])["suites"])
        # the GNU C++ runtime is iOS's; the released Mac app doesn't link it
        s = scope.scope(["shims/libstdcxx/gnu/gnu_stdcxx.cpp"])
        self.assertEqual((s["editions"], s["build"], s["run"], s["suites"]), ([], [], [], ["ct.shims", "ios.compile"]))

    def test_the_longest_prefix_decides(self):
        self.assertEqual(scope.scope(["tools/targets/win-x86/edits.map"])["run"], ["lp"])
        self.assertEqual(scope.scope(["tools/ws7/recomp/app/build.sh"])["build"], ["mac"])
        self.assertEqual(scope.scope(["win-x86/install/lp_install.py"])["build"], [])

    def test_the_installer_needs_no_game(self):
        s = scope.scope(["tools/installer/RSReARMedInstaller.swift"])
        # (the sheet's keys, and the installer replacing itself)
        self.assertEqual((s["build"], s["run"], s["suites"]), ([], [], ["settings", "update"]))
        self.assertTrue(s["installer"])
        self.assertEqual(scope.scope(["tools/release/sign.swift"])["suites"], ["release", "update"])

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
        self.assertEqual(s["run"], ["mac", "lp"])

    def test_every_rule_names_real_suites(self):
        for prefix, r in scope.RULES.items():
            for s in r["suites"]:
                self.assertIn(s, scope.SUITES, prefix)
            self.assertLessEqual(set(r["build"]) | set(r["run"]), set(r["editions"]) | {"mac", "lp"}, prefix)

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
                {"suite": "ct.cg", "what": "Cg", "status": "skip", "note": "no CMake build"}]}, f)
        bump.bump(root, "1.13.0", out)
        msg = " ".join(self.read(out, "commit-1.13.0.txt").split())
        self.assertTrue(msg.startswith("Release 1.13.0: "))
        self.assertIn("Since 1.12.0:", msg)
        self.assertIn("by what changed since v1.12.0: hook points, decryption (1 skipped inside).", msg)
        self.assertIn("Skipped: Cg (no CMake build).", msg)


if __name__ == "__main__":
    unittest.main()
