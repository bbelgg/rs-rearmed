#!/usr/bin/env python3
"""android/android_settings.py, the launcher's settings, held to the project's own lists (linux/install/rs_settings.py) and
to the sources that read them. check.sh runs it."""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.dirname(HERE))
import android_settings as a  # noqa: E402
import rs_settings as rs  # noqa: E402

JAVAC = os.path.join(os.environ.get("JAVA_HOME", ""), "bin", "javac")
JAVAC = JAVAC if os.path.isfile(JAVAC) else os.path.realpath(shutil.which("javac") or "")
JAVAC = JAVAC if os.path.isfile(JAVAC) else None


def read(path):
    with open(os.path.join(ROOT, path), encoding="utf-8") as f:
        return f.read()


class Settings(unittest.TestCase):
    edition, left_out, lp = "lp", a.LEFT_OUT, True

    def read_by(self, key):
        return a.READ_BY.get(key) or rs.LP_OFFERED[key]

    def setUp(self):
        self.groups = json.loads(a.text(self.edition))["groups"]
        self.rows = [r for g in self.groups if g["file"] == "options.env" for r in g["rows"] + g["advanced"]]
        self.mods = [r for g in self.groups if g["file"] == "settings.env" for r in g["rows"] + g["advanced"]]

    def test_every_option_is_offered_once_or_left_out(self):
        keys, own = [r["key"] for r in self.rows], [o.key for o in a.ANDROID_ONLY]
        self.assertEqual(len(keys), len(set(keys)))
        self.assertEqual(set(keys) & set(self.left_out), set())
        self.assertEqual(set(keys) | set(self.left_out), a.of_linux(self.edition) | set(own))
        self.assertEqual(set(own) & set(rs.OPTION), set())
        self.assertEqual([m["key"] for m in self.mods], list(rs.MOD_KEYS))

    def test_the_app_reads_what_is_offered(self):
        taken = re.findall(r'"(RS_[A-Z0-9_]+)"', read("win-x86/app/lp_settings.c"))
        for r in self.rows:
            self.assertIn(r["key"], taken)
            source = self.read_by(r["key"])
            self.assertIn('"%s"' % r["key"], read(source), source)
        own = re.search(r"android_keys\[\] = \{(.*?)\};", read("win-x86/app/lp_settings.c")).group(1)
        self.assertEqual(re.findall(r'"([A-Z0-9_]+)"', own), [o.key for o in a.ANDROID_ONLY])

    def test_every_value_is_one_the_option_takes(self):
        for r in self.rows:
            o, k = a.OPTION[r["key"]], r["kind"]
            takes = lambda v: rs.valid(o, v, self.lp)  # noqa: E731
            if k == "choice":
                values = [v for _, v in r["choices"]]
                self.assertEqual(values.count(""), 1, r["key"])  # (the default)
                self.assertEqual(len(values), len(set(values)), r["key"])
                for v in values:
                    self.assertTrue(takes(v), "%s=%s" % (r["key"], v))
            elif k == "number":
                lo, hi = r["least"], r["most"]
                self.assertTrue(takes(str(lo)) and takes(str(hi)), r["key"])
                self.assertFalse(takes(str(lo - 1)) or takes(str(hi + 1)), r["key"])
                self.assertEqual(takes("1.5"), r["decimals"], r["key"])
            elif k == "toggle":
                self.assertTrue(takes("0") and takes("1"), r["key"])
                if r["key"] not in (a.TOGGLES if self.lp else a.MAC_TOGGLES):
                    self.assertEqual(r["on"], rs.kind(o, self.lp)[1], r["key"])
            else:
                self.assertIn(k, ("text", "accounts"))
                self.assertTrue(takes("76561197960265729") or k == "text")

    @unittest.skipUnless(JAVAC, "no JDK")
    def test_the_app_takes_what_the_option_takes(self):
        """The launcher's own rule for a number (RsRules.java), on every row's values."""
        lines = []
        for r in self.rows:
            if r["kind"] != "number":
                continue
            lo, hi = r["least"], r["most"]
            values = {str(x) for x in (lo, hi, lo - 1, hi + 1, (lo + hi) // 2, 0, 1, -1)}
            for v in values | {"1.5", "-1.5", "-", "+1", "1e2", "x", " 1", "1234567"}:
                lines.append("%s %s %d %d %s" % (lo, hi, r["decimals"], rs.valid(a.OPTION[r["key"]], v, self.lp), v))
        self.assertIn("-300 300 0 1 -1", lines)  # (the note timing)
        with tempfile.TemporaryDirectory() as t:
            rules = os.path.join(ROOT, "android/app/java/io/github/bbelgg/rsrearmed/RsRules.java")
            subprocess.run([JAVAC, "-d", t, rules, os.path.join(HERE, "RulesTest.java")], check=True)
            java = os.path.join(os.path.dirname(JAVAC), "java")
            r = subprocess.run([java, "-cp", t, "io.github.bbelgg.rsrearmed.RulesTest"], input="\n".join(lines) + "\n",
                               stdout=subprocess.PIPE, encoding="utf-8")
        self.assertEqual(r.returncode, 0, r.stdout)

    def test_the_tables_have_no_more_than_the_page(self):
        keys = {r["key"] for r in self.rows + self.mods}
        for t in (a.TITLE, a.WORDS, a.MORE, a.NUMBERS, a.CHOICES, a.TOGGLES, a.NEEDS, a.READ_BY) + (
                () if self.lp else (a.MAC_TITLE, a.MAC_WORDS, a.MAC_MORE, a.MAC_NUMBERS, a.MAC_TOGGLES, a.MAC_READ_BY)):
            self.assertEqual(set(t) - keys, set())

    def test_the_words(self):
        for r in self.rows + self.mods:
            self.assertLessEqual(len(r["words"]), a.WORDS_MAX, r["key"])
            for word in ("PipeWire", "PulseAudio", "ALSA", "Mesa", "MangoHud", "Metal", "Retina", "Linux", "window", "desktop", "sound system"):
                self.assertNotIn(word, r["title"] + r["words"] + r.get("more", ""), r["key"])

    def test_the_defaults_the_sound_has(self):
        """The waits for the game's sound are on where AAudio's backend has them so."""
        on = re.search(r"\n *([01]),  // render when asked", read("android/compat/rs_audio_aaudio.c")).group(1)
        self.assertEqual(a.MAC_TOGGLES["RS_AUDIO_ONE_CALLBACK"], on == "1")
        # (Learn & Play has a third way, so there it is Linux's choice of three)
        self.assertNotIn("RS_AUDIO_ONE_CALLBACK", a.TOGGLES)

    def test_the_key_bars_menu_writes_the_launchers_values(self):
        more = read("android/app/java/io/github/bbelgg/rsrearmed/RsMore.java")
        for table, key in (("HUD", "RS_HUD"), ("RATE", "RS_FPS"), ("SIZE", "RS_METAL_SCALE")):
            values = re.findall(r'"(.*?)"', re.search(table + r"_VALUES = \{(.*?)\}", more).group(1))
            self.assertIn("", values)
            self.assertLessEqual(set(values), {v for _, v in next(r for r in self.rows if r["key"] == key)["choices"]}, key)

    def test_the_defaults_of_the_picture(self):
        """720 lines and 60 frames a second, as the app's C has them."""
        self.assertRegex(read("android/app/rs_android_app.c"), r"sh <= 720 \? 1\.0 : 720\.0 / sh")
        for name, v in a.CHOICES["RS_METAL_SCALE"]:
            self.assertTrue(name.startswith("%s%%: %d lines" % (v or 100, 720 * int(v or 100) / 100)), name)


class Mac(Settings):
    """The Mac game's, held to the Linux edition's page for it."""
    edition, left_out, lp = "mac", a.MAC_LEFT_OUT, False

    def read_by(self, key):
        return a.MAC_READ_BY.get(key) or a.READ_BY.get(key) or rs.LP_OFFERED[key]

    def test_the_built_in_mods_start_after_the_settings_are_read(self):
        """They read their switches and players.txt then: not as the library is loaded, before the app knows its folder."""
        start = re.search(r"\nvoid rs_mac_start\(.*?\n}\n", read("android/mac/mac_android.c"), re.S).group()
        steps = [start.index(s) for s in ("lp_options_apply(", "rsp_ios_launch(home", 'setenv("RS_MODS_PLAYERS"', "\n  rs_audio_ring_init();", "\n  rs_mods_init();")]
        self.assertEqual(steps, sorted(steps))
        self.assertRegex(read("tools/ws7/recomp/overrides/mods/mods.c"),
                         r"#ifdef __ANDROID__\nvoid rs_mods_init\(void\) \{\n#else\n__attribute__\(\(constructor\)\) static void mods_init")


if __name__ == "__main__":
    unittest.main()
