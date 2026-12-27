#!/usr/bin/env python3
"""Tests of settings.env, the built-in mods switched off in the installer (Settings and switches…), and options.env,
every other switch the installer's sheet offers, in both editions: the Mac launcher's readers (settings_env
and options_env in tools/play-native/launch.sh, run with macOS's /bin/bash) and Learn & Play's
(win-x86/app/lp_settings.c, compiled here) read the same made-up files and must agree on what is set and
what is logged; and the keys in the two readers and the installer (tools/installer/RSReARMedInstaller.swift)
are the same lists. Also Rocksmith.ini's forced keys: the Mac launcher's awk and the iOS app's C
(ios/mac/rsp_ios_launch.c's rsp_ios_ini) write the same file from the same made-up ones.

    python3 tools/play-native/test_settings.py
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
LAUNCH = os.path.join(HERE, "launch.sh")
LP_DIR = os.path.join(ROOT, "win-x86", "app")
INSTALLER = os.path.join(ROOT, "tools", "installer", "RSReARMedInstaller.swift")

# What the C reader is run with: apply, then what each key is now, then the log (as the Bash one below).
HARNESS = r"""
#include <stdio.h>
#include <stdlib.h>
#include "lp_settings.h"
int main(int argc, char **argv) {
  lp_settings_apply(argv[1]);
  lp_options_apply(argv[2]);
  if (argc > 3) lp_steam_env_apply(argv[3]);
  for (int i = 0; lp_settings_keys[i]; i++) {
    const char *v = getenv(lp_settings_keys[i]);
    if (v && *v) printf("%s=%s\n", lp_settings_keys[i], v);
  }
  for (int i = 0; lp_options_keys[i]; i++) {
    const char *v = getenv(lp_options_keys[i]);
    if (v && *v) printf("%s=%s\n", lp_options_keys[i], v);
  }
  lp_settings_log(argv[1], stdout);
  lp_options_log(argv[2], stdout);
  if (argc > 3) lp_steam_env_log(stdout);
  const char *g = getenv("RS_NETGUARD");
  printf("RS_NETGUARD=%s\n", g ? g : "unset");
  return 0;
}
"""
BASH = r"""
set -u
eval "$SNIPPET"
settings_env "$1"
options_env "$2"
steam_log=()
[[ $# -lt 3 ]] || steam_facts "$3"
for k in "${settings_keys[@]}"; do [[ -n ${!k:-} ]] && echo "$k=${!k}"; done
for k in "${options_keys[@]}"; do [[ -n ${!k:-} ]] && echo "$k=${!k}"; done
[[ ${#settings_log[@]} == 0 ]] || printf '%s\n' "${settings_log[@]}"
[[ ${#options_log[@]} == 0 ]] || printf '%s\n' "${options_log[@]}"
[[ ${#steam_log[@]} == 0 ]] || printf '%s\n' "${steam_log[@]}"
echo "RS_NETGUARD=${RS_NETGUARD-unset}"
"""
# The Mac launcher's --env pairs: what open gives the game besides launchd's environment, one word a line.
MAC_ARGS = r"""
set -u
eval "$SNIPPET"
settings_env "$1"
options_env "$2"
steam_env=()
[[ $# -lt 3 ]] || steam_facts "$3"
[[ ${#steam_env[@]} == 0 ]] || printf '%s\n' "${steam_env[@]}"
[[ ${#settings_args[@]} == 0 ]] || printf '%s\n' "${settings_args[@]}"
[[ ${#options_args[@]} == 0 ]] || printf '%s\n' "${options_args[@]}"
"""


def read(path):
    with open(path) as f:
        return f.read()


def launch_snippet():
    """launch.sh's settings_keys, options_keys, options_toggles, settings_env and options_env, as written there."""
    src = read(LAUNCH)
    keys = re.search(r"^settings_keys=\(.*?\)$", src, re.M | re.S)
    okeys = re.search(r"^options_keys=\((.*?)\)$", src, re.M | re.S)
    toggles = re.search(r'^options_toggles=".*"$', src, re.M)
    fn = re.search(r"^settings_env\(\) \{.*?^\}$", src, re.M | re.S)
    ofn = re.search(r"^options_env\(\) \{.*?^\}$", src, re.M | re.S)
    sfn = re.search(r"^steam_facts\(\) \{.*?^\}$", src, re.M | re.S)
    assert keys and okeys and toggles and fn and ofn and sfn, "launch.sh has no settings/options readers"
    return "\n".join([keys.group(0), okeys.group(0), toggles.group(0), fn.group(0), ofn.group(0),
                      sfn.group(0)]) + "\n"


def launch_keys():
    return re.search(r"^settings_keys=\((.*?)\)$", read(LAUNCH), re.M | re.S).group(1).split()


def launch_options():
    return re.search(r"^options_keys=\((.*?)\)$", read(LAUNCH), re.M | re.S).group(1).split()


def lp_keys():
    src = read(os.path.join(LP_DIR, "lp_settings.c"))
    body = re.search(r"lp_settings_keys\[\] = \{(.*?)\};", src, re.S).group(1)
    return re.findall(r'"([A-Z0-9_]+)"', body)


def lp_options():
    src = read(os.path.join(LP_DIR, "lp_settings.c"))
    body = re.search(r"lp_options_keys\[\] = \{(.*?)\};", src, re.S).group(1)
    return re.findall(r'"([A-Z0-9_]+)"', body)


def installer_keys():
    return re.findall(r'BuiltInMod\(key: "([A-Z0-9_]+)"', read(INSTALLER))


def installer_options():
    return re.findall(r'OptionSpec\(key: "([A-Z0-9_]+)"', read(INSTALLER))


def launch_toggles():
    return re.search(r'^options_toggles="(.*)"$', read(LAUNCH), re.M).group(1).split()


def lp_toggles():
    src = read(os.path.join(LP_DIR, "lp_settings.c"))
    body = re.search(r'static const char \*const toggles\[\] = \{(.*?)\};', src, re.S).group(1)
    return re.findall(r'"([A-Z0-9_]+)"', body)


def installer_toggles():
    out = []
    for m in re.finditer(r'OptionSpec\(key: "([A-Z0-9_]+)"(.*?)advanced: (?:true|false)\)',
                         read(INSTALLER), re.S):
        if ".toggle(" in m.group(2):
            out.append(m.group(1))
    return out


class Keys(unittest.TestCase):
    def test_same_list_everywhere(self):
        self.assertTrue(launch_keys())
        self.assertEqual(launch_keys(), lp_keys())
        self.assertEqual(launch_keys(), installer_keys())

    def test_options_same_list_everywhere(self):
        self.assertTrue(launch_options())
        self.assertEqual(launch_options(), lp_options())
        self.assertEqual(launch_options(), installer_options())

    def test_options_toggles_same_set_everywhere(self):
        self.assertTrue(launch_toggles())
        self.assertEqual(set(launch_toggles()), set(lp_toggles()))
        self.assertEqual(set(launch_toggles()), set(installer_toggles()))

    def test_nothing_that_weakens_offline(self):
        # The network guard and the Steam layer's switches stay out of a file anyone can write.
        for k in launch_keys():
            self.assertTrue(k.startswith("RS_MODS_") or k == "RS_REARMED", k)
            self.assertNotIn(k, ("RS_MODS_PATH", "RS_MODS_LOG"))

    def test_options_nothing_that_weakens_offline(self):
        # options.env may name the Steam layer's song and account switches, but never the offline
        # layer itself, its folder or library, the kept credentials, or an arbitrary mods path.
        for k in launch_options():
            self.assertTrue(k.startswith("RS_"), k)
            self.assertNotIn(k, ("RS_NETGUARD", "RS_NETGUARD_LOG", "RS_NETGUARD_BT",
                                 "RS_STEAM_KEEP_CREDENTIALS", "RS_STEAM_MODE",
                                 "RS_STEAM_DATA_DIR", "RS_STEAM_REAL_LIB",
                                 "RS_MODS_PATH", "RS_MODS_NO_THREAD"))
        self.assertEqual(set(launch_keys()) & set(launch_options()), set())


class Used(unittest.TestCase):
    """The readers are called where the game starts: the tests below run the readers themselves."""

    def test_the_launcher_reads_and_passes_both_files(self):
        src = read(LAUNCH)
        self.assertRegex(src, r'(?m)^settings_env "\$HOME_DIR/settings\.env"$')
        self.assertRegex(src, r'(?m)^options_env "\$HOME_DIR/options\.env"$')
        # the game's start: one command, with both files' pairs before its log's name
        self.assertRegex(src, r'(?s)\$\{settings_args\[@\]\+"\$\{settings_args\[@\]\}"\}[^\n]*\\\n'
                              r'\s*\$\{options_args\[@\]\+"\$\{options_args\[@\]\}"\} \\\n\s*--stdout ')

    def test_both_read_the_copys_steam_facts_after_the_options_and_log_them(self):
        src = read(LAUNCH)
        at = [src.index(s) for s in ('\noptions_env "$HOME_DIR/options.env"', '\nsteam_facts "$stage/.rearmed/steam.env"',
                                     'printf \'%s\\n\' "${steam_log[@]}"', "exec /usr/bin/open")]
        self.assertEqual(at, sorted(at))
        src = read(os.path.join(LP_DIR, "lp_main.c"))
        at = [src.index(s) for s in ("lp_options_apply(options)", "installed_defaults()", "lp_steam_env_log(stderr)")]
        self.assertEqual(at, sorted(at))
        self.assertIn("lp_steam_env_apply(steam_env)", src)

    def test_learn_and_play_reads_both_files_before_the_mods_guard(self):
        src = read(os.path.join(LP_DIR, "lp_main.c"))
        at = [src.index(s) for s in ("lp_settings_apply(settings)", "lp_options_apply(options)", "mods_guard(argv)")]
        self.assertEqual(at, sorted(at))


    def test_the_launcher_has_the_menu_overlay_follow_the_players(self):
        """Made again (cache_overlay.py players, here a stand-in that says what it was run with) only when the copy's
        note of what it was made for and RS_MODS_PLAYERS (4 when not set) differ, and before the game's start; and
        without their files the game is started for two, whatever was asked."""
        src = read(LAUNCH)
        fn = re.search(r"^players_overlay\(\) \{.*?^\}$", src, re.M | re.S)
        at = [src.index(s) for s in ('\noptions_env "$HOME_DIR/options.env"', "\nplayers_overlay\n",
                                     'printf \'%s\\n\' "${players_log[@]}"', "exec /usr/bin/open")]
        self.assertEqual(at, sorted(at))
        home = tempfile.mkdtemp(prefix="rs-players-test-")
        self.addCleanup(shutil.rmtree, home, True)
        stage = os.path.join(home, "game")
        os.makedirs(os.path.join(stage, ".rearmed"))

        two = ["[menus] no files of players 3 and 4 in the copy: the game is for two players"]

        def start(players, args="", left=""):
            env = {"PATH": os.environ["PATH"], "HOME": home, "HOME_DIR": home, "stage": stage}
            if players is not None:
                env["RS_MODS_PLAYERS"] = players
            r = subprocess.run(["/bin/bash", "-c", "set -u\noptions_args=(" + args + ")\n" + fn.group(0)
                                + "\nplayers_overlay\n"
                                "[[ ${#players_log[@]} == 0 ]] || printf '%s\\n' \"${players_log[@]}\"\n"
                                "[[ \"${options_args[*]-}\" == \"" + left + "\" ]] || echo \"options: ${options_args[*]-}\""],
                               capture_output=True, text=True, env=env)
            self.assertEqual((r.returncode, r.stderr), (0, ""))
            return r.stdout.replace(stage, "GAME").splitlines()
        off = "--env RS_MODS_PLAYERS=2"
        self.assertEqual(start("4", left=off), two)  # no tool in the home (an install from before it)
        self.assertEqual(start("2"), [])
        with open(os.path.join(home, "cache_overlay.py"), "w") as f:
            f.write("import os, sys\nprint(os.environ['RS_MODS_PLAYERS'], *sys.argv[1:])\nsys.exit('a reason')\n")
        for players in ("2", "5", "33"):
            self.assertEqual(start(players), [], players)
        for players in (None, "", "3", "4"):
            self.assertEqual(start(players, left=off),
                             ["[menus] %s players GAME" % (players or "4"), "[menus] a reason"] + two)
        # the other options stay, and the one line for the players is the start's
        self.assertEqual(start("4", "--env RS_FPS=60 --env RS_MODS_PLAYERS=4 --env RS_MODS_LOG=1",
                               "--env RS_FPS=60 --env RS_MODS_LOG=1 " + off)[2:], two)
        os.makedirs(os.path.join(stage, "Update"))
        with open(os.path.join(stage, "Update", "game_split.psarc"), "w"):
            pass
        self.assertEqual(start("4", off, off), ["[menus] 4 players GAME", "[menus] a reason"])
        with open(os.path.join(stage, ".rearmed", "overlay-players"), "w"):
            pass
        self.assertEqual([start("3"), start("4"), start(None)], [[], [], []])
        self.assertEqual(start("2"), ["[menus] 2 players GAME", "[menus] a reason"])

    def test_learn_and_play_takes_the_players_as_the_launcher_does(self):
        src = read(os.path.join(LP_DIR, "lp_main.c"))
        shared = read(os.path.join(LP_DIR, "..", "..", "tools", "ws7", "recomp", "overrides", "mods", "mods_shared.h"))
        default = re.search(r"#define RS_MODS_PLAYERS_DEFAULT (\d)", shared).group(1)
        self.assertIn('setenv("RS_MODS_PLAYERS", p = "%s", 1)' % default, src)
        self.assertIn("${RS_MODS_PLAYERS:-%s}" % default, read(LAUNCH))
        said = "no files of players 3 and 4 in the copy: the game is for two players"
        self.assertTrue(said in src and said in read(LAUNCH))
        at = [src.index(s) for s in ('players_overlay(getenv("LP_GAME_DIR"))', "\n  lp_mods_init();")]
        self.assertEqual(at, sorted(at))

    def test_both_editions_are_offered_the_players(self):
        spec = re.search(r'OptionSpec\(key: "RS_MODS_PLAYERS".*?editions: "(\w+)"', read(INSTALLER), re.S)
        self.assertEqual(spec.group(1), "both")

    def test_both_editions_are_offered_less_guitar_delay(self):
        """The sound engine's block and what goes with it: on both pages of the Mac's installer, each off or the game's
        own until it is chosen, and not among what is for tracking down a problem."""
        src = read(INSTALLER)
        for key in ("RS_WWISE_BLOCK", "RS_AUDIO_ONE_CALLBACK", "RS_AUDIO_INPUT_LEAN", "RS_AUDIO_GUITAR_START",
                    "RS_AUDIO_GUITAR_LIMITERS", "RS_AUDIO_GUITAR_GATE", "RS_AUDIO_LAST_LIMITER"):
            spec = re.search(r'OptionSpec\(key: "%s".*?kind: (.*?), editions: "(\w+)", group: "Audio and guitar input", '
                             r'advanced: (\w+)\)' % key, src, re.S)
            self.assertEqual(spec.group(2, 3), ("both", "false"), key)
            self.assertRegex(spec.group(1), r'^\.toggle\(defaultOn: false\)|^\.choice\(\[\("[^"]*", ""\)', key)


class Readers(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix="rs-settings-test-")
        cls.lp = os.path.join(cls.tmp, "lp_settings_test")
        with open(os.path.join(cls.tmp, "harness.c"), "w") as f:
            f.write(HARNESS)
        cc = shutil.which("cc") or shutil.which("clang")
        cls.cc_error = None
        if not cc:
            cls.cc_error = "no C compiler"
            return
        r = subprocess.run([cc, "-Wall", "-Werror", "-I", LP_DIR, os.path.join(cls.tmp, "harness.c"),
                            os.path.join(LP_DIR, "lp_settings.c"), "-o", cls.lp], capture_output=True, text=True)
        if r.returncode:
            cls.cc_error = r.stderr

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def write(self, content):
        """A made-up settings.env or options.env with CONTENT (None: no file); its path."""
        fd, path = tempfile.mkstemp(prefix="rs-settings-", dir=self.tmp)
        os.close(fd)
        os.unlink(path)
        if content is not None:
            with open(path, "w", newline="") as f:
                f.write(content)
        return path

    def env(self, env=None):
        return dict({"PATH": "/usr/bin:/bin", "HOME": self.tmp}, **(env or {}))

    def run_both(self, settings_content, options_content=None, env=None, steam_content=None):
        """Both readers on files with the contents (None: no file), with ENV; their outputs, which must agree.
        With STEAM_CONTENT, also the copy's steam.env with it ("": no such file)."""
        spath = self.write(settings_content)
        opath = self.write(options_content)
        files = [spath, opath] + ([] if steam_content is None else [self.write(steam_content or None)])
        base = self.env(env)
        mac = subprocess.run(["/bin/bash", "-c", BASH, "test"] + files, capture_output=True, text=True,
                             env=dict(base, SNIPPET=launch_snippet()))
        self.assertEqual(mac.returncode, 0, mac.stderr)
        self.assertEqual(mac.stderr, "")
        if self.cc_error:
            self.fail("lp_settings.c did not compile: " + self.cc_error)
        lp = subprocess.run([self.lp] + files, capture_output=True, text=True, env=base)
        self.assertEqual(lp.returncode, 0, lp.stderr)
        self.assertEqual(mac.stdout, lp.stdout, "the Mac and Learn & Play readers disagree")
        return mac.stdout.splitlines()

    def test_no_file(self):
        self.assertEqual(self.run_both(None), ["RS_NETGUARD=unset"])

    def test_installer_file(self):
        out = self.run_both("# Written by the installer (Settings and switches…)\n# more words\n\nRS_MODS_INTRO=0\nRS_REARMED=0\n")
        self.assertEqual(out, ["RS_MODS_INTRO=0", "RS_REARMED=0",
                               "[settings] RS_MODS_INTRO=0", "[settings] RS_REARMED=0", "RS_NETGUARD=unset"])

    def test_spaces_crlf_and_no_last_newline(self):
        out = self.run_both("  RS_MODS_BYPASS = 0 \r\n\tRS_MODS_AUTOSAVE=0")
        self.assertEqual(out, ["RS_MODS_BYPASS=0", "RS_MODS_AUTOSAVE=0",
                               "[settings] RS_MODS_BYPASS=0", "[settings] RS_MODS_AUTOSAVE=0", "RS_NETGUARD=unset"])

    def test_other_lines_ignored(self):
        out = self.run_both("RS_NETGUARD=log\nRS_STEAM_KEEP_CREDENTIALS=1\nRS_MODS_PATH=/tmp\nRS_MODS_INTRO=2\n"
                            "RS_MODS_INTRO\nhello world\nRS_MODS_FIXES=0\n")
        self.assertEqual(out, ["RS_MODS_FIXES=0",
                               "[settings] ignored: RS_NETGUARD=log",
                               "[settings] ignored: RS_STEAM_KEEP_CREDENTIALS=1",
                               "[settings] ignored: RS_MODS_PATH=/tmp",
                               "[settings] ignored: RS_MODS_INTRO=2",
                               "[settings] ignored: RS_MODS_INTRO",
                               "[settings] ignored: helloworld",
                               "[settings] RS_MODS_FIXES=0",
                               "RS_NETGUARD=unset"])

    def test_environment_wins(self):
        out = self.run_both("RS_MODS_INTRO=0\nRS_MODS_OVERLAY=0\n", None,
                            {"RS_MODS_INTRO": "1", "RS_MODS_OVERLAY": "0"})
        self.assertEqual(out, ["RS_MODS_INTRO=1", "RS_MODS_OVERLAY=0",
                               "[settings] RS_MODS_INTRO=0 not used: the environment has RS_MODS_INTRO=1",
                               "[settings] RS_MODS_OVERLAY=0", "RS_NETGUARD=unset"])

    def test_empty_environment_value_is_unset(self):
        out = self.run_both("RS_MODS_MULTIPLAYER=0\n", None, {"RS_MODS_MULTIPLAYER": ""})
        self.assertEqual(out, ["RS_MODS_MULTIPLAYER=0", "[settings] RS_MODS_MULTIPLAYER=0", "RS_NETGUARD=unset"])

    def test_first_of_a_repeated_key_counts(self):
        out = self.run_both("RS_MODS_INTRO=0\nRS_MODS_INTRO=1\n")
        self.assertEqual(out, ["RS_MODS_INTRO=0", "[settings] RS_MODS_INTRO=0",
                               "[settings] ignored: RS_MODS_INTRO=1 (repeated)", "RS_NETGUARD=unset"])

    def test_on_is_allowed(self):
        self.assertEqual(self.run_both("RS_MODS_BYPASS=1\n"),
                         ["RS_MODS_BYPASS=1", "[settings] RS_MODS_BYPASS=1", "RS_NETGUARD=unset"])

    def test_options_values(self):
        out = self.run_both(None, "RS_METAL_MSAA=2\nRS_AUDIO_FRAMES=128\nRS_STEAM_DLC=all\n")
        self.assertEqual(out, ["RS_AUDIO_FRAMES=128", "RS_METAL_MSAA=2", "RS_STEAM_DLC=all",
                               "[options] RS_METAL_MSAA=2", "[options] RS_AUDIO_FRAMES=128",
                               "[options] RS_STEAM_DLC=all", "RS_NETGUARD=unset"])

    STEAM_ENV = ("# the game's Steam facts\n# RS_STEAM_ID: the license\nRS_STEAM_DLC=248750,258341\n"
                 "RS_STEAM_LANGUAGE=german\nRS_STEAM_OWNED=206166,222041\nRS_STEAM_ID=76561197960277777\n"
                 "RS_STEAM_MODE=real\nRS_NETGUARD=log\n")

    def test_the_copys_steam_facts(self):
        # the four the copy records, and nothing else a steam.env might say
        out = self.run_both(None, None, None, self.STEAM_ENV)
        self.assertEqual(out, ["RS_STEAM_DLC=248750,258341", "RS_STEAM_OWNED=206166,222041",
                               "RS_STEAM_LANGUAGE=german", "RS_STEAM_ID=76561197960277777",
                               "[steam] first Rocksmith DLC counted as owned: 2 (2 found by the copy, 0 more set by hand)",
                               "RS_NETGUARD=unset"])

    def test_first_rocksmith_dlc_set_by_hand_is_added_to_the_copys(self):
        # options.env, then the environment: beside the ones the copy found, not in their place
        want = ["RS_STEAM_DLC=248750,258341", "RS_STEAM_OWNED=206166,222041,206090,206091",
                "RS_STEAM_LANGUAGE=german", "RS_STEAM_ID=76561197960277777"]
        log = "[steam] first Rocksmith DLC counted as owned: 4 (2 found by the copy, 2 more set by hand)"
        out = self.run_both(None, "RS_STEAM_OWNED=206090, 222041,206091,\n", None, self.STEAM_ENV)
        self.assertEqual(out, want + ["[options] RS_STEAM_OWNED=206090, 222041,206091,", log, "RS_NETGUARD=unset"])
        out = self.run_both(None, None, {"RS_STEAM_OWNED": "206090 222041 206091 206090"}, self.STEAM_ENV)
        self.assertEqual(out, want + [log, "RS_NETGUARD=unset"])
        out = self.run_both(None, "RS_STEAM_OWNED=1\n", {"RS_STEAM_OWNED": "206090,206091"}, self.STEAM_ENV)
        self.assertEqual(out[4], "[options] RS_STEAM_OWNED=1 not used: the environment has RS_STEAM_OWNED=206090,206091")

    def test_mac_game_gets_the_steam_facts_once(self):
        # the pair with the copy's and the hand-set AppIDs, and no second pair from options.env beside it
        r = subprocess.run(["/bin/bash", "-c", MAC_ARGS, "test", self.write(None),
                            self.write("RS_AUDIO_FRAMES=128\nRS_STEAM_OWNED=206090\nRS_METAL_MSAA=2\n"),
                            self.write(self.STEAM_ENV)],
                           capture_output=True, text=True, env=dict(self.env(), SNIPPET=launch_snippet()))
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stderr, "")
        self.assertEqual(r.stdout.splitlines(), [
            "--env", "RS_STEAM_DLC=248750,258341", "--env", "RS_STEAM_LANGUAGE=german",
            "--env", "RS_STEAM_OWNED=206166,222041,206090", "--env", "RS_STEAM_ID=76561197960277777",
            "--env", "RS_AUDIO_FRAMES=128", "--env", "RS_METAL_MSAA=2"])

    def test_the_other_steam_facts_set_by_hand_replace_the_copys(self):
        out = self.run_both(None, "RS_STEAM_DLC=none\nRS_STEAM_LANGUAGE=french\n", {"RS_STEAM_ID": "5"}, self.STEAM_ENV)
        self.assertEqual(out[:4], ["RS_STEAM_DLC=none", "RS_STEAM_OWNED=206166,222041", "RS_STEAM_LANGUAGE=french",
                                   "RS_STEAM_ID=5"])

    def test_all_set_by_hand_stays_all(self):
        for options, env in (("RS_STEAM_OWNED=all\n", None), (None, {"RS_STEAM_OWNED": "all"})):
            out = self.run_both(None, options, env, self.STEAM_ENV)
            self.assertIn("RS_STEAM_OWNED=all", out)
            self.assertIn("[steam] first Rocksmith DLC counted as owned: all (set by hand)", out)
            self.assertFalse([line for line in out if "not used" in line], out)
        r = subprocess.run(["/bin/bash", "-c", MAC_ARGS, "test", self.write(None), self.write("RS_STEAM_OWNED=all\n"),
                            self.write(self.STEAM_ENV)],
                           capture_output=True, text=True, env=dict(self.env(), SNIPPET=launch_snippet()))
        self.assertEqual([a for a in r.stdout.splitlines() if "OWNED" in a], ["RS_STEAM_OWNED=all"])

    def test_first_rocksmith_dlc_by_hand_alone(self):
        # a copy that found none (no line, or no steam.env at all)
        for steam in ("RS_STEAM_DLC=248750\n", ""):
            out = self.run_both(None, "RS_STEAM_OWNED=206090,206091\n", None, steam)
            self.assertIn("RS_STEAM_OWNED=206090,206091", out)
            self.assertIn("[steam] first Rocksmith DLC counted as owned: 2 (0 found by the copy, 2 more set by hand)", out)
        out = self.run_both(None, None, None, "")
        self.assertEqual(out, ["[steam] first Rocksmith DLC counted as owned: 0 (0 found by the copy, 0 more set by hand)",
                               "RS_NETGUARD=unset"])

    def test_options_comments_and_blank_lines_silent(self):
        out = self.run_both(None, "# the sheet's file\n\nRS_AUDIO_FRAMES=128\n\n# another\nRS_METAL_MSAA=2\n\n")
        self.assertEqual(out, ["RS_AUDIO_FRAMES=128", "RS_METAL_MSAA=2",
                               "[options] RS_AUDIO_FRAMES=128", "[options] RS_METAL_MSAA=2",
                               "RS_NETGUARD=unset"])

    def test_options_ends_trimmed_values_keep_spaces(self):
        out = self.run_both(None, "  RS_STEAM_PERSONA = Player 1 \r\nRS_METAL_COLORS= vivid\n")
        self.assertEqual(out, ["RS_METAL_COLORS=vivid", "RS_STEAM_PERSONA=Player 1",
                               "[options] RS_STEAM_PERSONA=Player 1", "[options] RS_METAL_COLORS=vivid",
                               "RS_NETGUARD=unset"])

    def test_options_other_lines_ignored(self):
        out = self.run_both(None, "RS_NETGUARD=log\nRS_STEAM_MODE=stub\nRS_MODS_PATH=/tmp\n"
                                  "RS_AUDIO_RT=2\nRS_METAL_MSAA\nhello world\nRS_FPS RS_WINDOW_ANY_SHAPE=1\n"
                                  "RS_AUDIO_RT=0\n")
        self.assertEqual(out, ["RS_AUDIO_RT=0",
                               "[options] ignored: RS_NETGUARD=log",
                               "[options] ignored: RS_STEAM_MODE=stub",
                               "[options] ignored: RS_MODS_PATH=/tmp",
                               "[options] ignored: RS_AUDIO_RT=2",
                               "[options] ignored: RS_METAL_MSAA",
                               "[options] ignored: hello world",
                               "[options] ignored: RS_FPS RS_WINDOW_ANY_SHAPE=1",
                               "[options] RS_AUDIO_RT=0",
                               "RS_NETGUARD=unset"])

    def test_options_a_carriage_return_inside_a_line(self):
        # (only a line's end is one: run_both says the two readers take the same value)
        out = self.run_both(None, "RS_STEAM_PERSONA=ab\rcd\r\nRS_FPS=60\r\n")
        self.assertIn("RS_FPS=60", out)
        self.assertIn("[options] RS_FPS=60", out)

    def test_options_environment_wins(self):
        out = self.run_both(None, "RS_AUDIO_FRAMES=128\nRS_METAL_MSAA=2\n", {"RS_AUDIO_FRAMES": "512"})
        self.assertEqual(out, ["RS_AUDIO_FRAMES=512", "RS_METAL_MSAA=2",
                               "[options] RS_AUDIO_FRAMES=128 not used: the environment has RS_AUDIO_FRAMES=512",
                               "[options] RS_METAL_MSAA=2", "RS_NETGUARD=unset"])

    def test_options_first_of_a_repeated_key_counts(self):
        out = self.run_both(None, "RS_AUDIO_FRAMES=128\nRS_AUDIO_FRAMES=256\n")
        self.assertEqual(out, ["RS_AUDIO_FRAMES=128", "[options] RS_AUDIO_FRAMES=128",
                               "[options] ignored: RS_AUDIO_FRAMES=256 (repeated)", "RS_NETGUARD=unset"])

    def test_mac_game_gets_what_is_logged(self):
        # open starts the game with launchd's environment and the --env pairs, not the launcher's environment: a
        # value the launcher was given another way (open --env, a Terminal) reaches the game only as a pair, so
        # the value the log says is used, the file's or the environment's, is always one. Learn & Play's reader
        # sets its own process's environment, which the game is.
        r = subprocess.run(["/bin/bash", "-c", MAC_ARGS, "test",
                            self.write("RS_MODS_INTRO=0\nRS_MODS_OVERLAY=0\nRS_MODS_FIXES=0\nRS_NETGUARD=log\n"),
                            self.write("RS_AUDIO_FRAMES=128\nRS_METAL_MSAA=2\nRS_STEAM_MODE=stub\n")],
                           capture_output=True, text=True,
                           env=dict(self.env({"RS_MODS_INTRO": "1", "RS_MODS_OVERLAY": "0"}), SNIPPET=launch_snippet()))
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stdout.splitlines(), ["--env", "RS_MODS_INTRO=1", "--env", "RS_MODS_OVERLAY=0",
                                                 "--env", "RS_MODS_FIXES=0",
                                                 "--env", "RS_AUDIO_FRAMES=128", "--env", "RS_METAL_MSAA=2"])


LAUNCH_IOS = os.path.join(ROOT, "ios", "mac", "rsp_ios_launch.c")
INI_HARNESS = r"""
int rsp_ios_ini(const char *game);
void rs_ios_fail(const char *msg) { (void)msg; }
void rs_netguard_init(void) {}
int main(int argc, char **argv) { return argc == 2 && !rsp_ios_ini(argv[1]) ? 0 : 1; }
"""


def launch_ini_snippet():
    """launch.sh's LatencyBuffer choice and Rocksmith.ini forcing, as written there (it needs $stage)."""
    m = re.search(r'^lb=\$\{RS_LATENCY_BUFFER:-\}$.*?^    mv -f "\$stage/Rocksmith\.ini\.new" "\$stage/Rocksmith\.ini"$',
                  read(LAUNCH), re.M | re.S)
    assert m, "launch.sh has no Rocksmith.ini forcing"
    return m.group(0) + "\n"


class LinuxOwn(unittest.TestCase):
    """Learn & Play's program on Linux also takes the Linux edition's own switches, its sound's and HDR's, from options.env
    (lp_linux_options_keys; linux/install/rs_settings.py offers them on its Learn & Play page), as the shared ones;
    elsewhere they are lines it ignores. Compiled for each here (the file is plain C)."""
    HARNESS = r"""
#include <stdio.h>
#include <stdlib.h>
#include "lp_settings.h"
int main(int argc, char **argv) {
  lp_options_apply(argv[1]);
  for (int i = 0; lp_linux_options_keys[i]; i++) {
    const char *v = getenv(lp_linux_options_keys[i]);
    if (v && *v) printf("%s=%s\n", lp_linux_options_keys[i], v);
  }
  lp_options_log(argv[1], stdout);
  return 0;
}
"""
    OPTIONS = ("RS_AUDIO_BACKEND=pipewire\nRS_AUDIO_EXCLUSIVE=yes\nRS_AUDIO_EXCLUSIVE_OUTPUT=NVidia,3\n"
               "RS_AUDIO_LAST_MOMENT=0\nRS_AUDIO_FRAMES=128\nRS_AUDIO_USB_STEADY=1\nRS_NOTE_TIMING=-20\nRS_HDR=glow\nRS_HDR_WHITE=120\n")

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix="rs-settings-test-")
        cls.addClassCleanup(shutil.rmtree, cls.tmp, True)
        with open(os.path.join(cls.tmp, "harness.c"), "w") as f:
            f.write(cls.HARNESS)
        with open(os.path.join(cls.tmp, "options.env"), "w") as f:
            f.write(cls.OPTIONS)

    def run_built(self, *flags):
        cc = shutil.which("cc") or shutil.which("clang")
        if not cc:
            self.skipTest("no C compiler")
        exe = os.path.join(self.tmp, "lp_linux_test" + "".join(flags).replace("-", "_"))
        r = subprocess.run([cc, "-Wall", "-Werror"] + list(flags) + ["-I", LP_DIR, os.path.join(self.tmp, "harness.c"),
                            os.path.join(LP_DIR, "lp_settings.c"), "-o", exe], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        env = {"PATH": "/usr/bin:/bin", "HOME": self.tmp, "RS_AUDIO_LAST_MOMENT": "1"}
        r = subprocess.run([exe, os.path.join(self.tmp, "options.env")], capture_output=True, text=True, env=env)
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout.splitlines()

    def test_on_linux_its_own_switches_are_taken(self):
        self.assertEqual(self.run_built("-D__linux__"), [
            "RS_AUDIO_BACKEND=pipewire", "RS_AUDIO_EXCLUSIVE_OUTPUT=NVidia,3", "RS_AUDIO_LAST_MOMENT=1",
            "RS_NOTE_TIMING=-20", "RS_HDR=glow", "RS_HDR_WHITE=120", "[options] RS_AUDIO_BACKEND=pipewire",
            "[options] ignored: RS_AUDIO_EXCLUSIVE=yes",  # (a toggle: 0 or 1)
            "[options] RS_AUDIO_EXCLUSIVE_OUTPUT=NVidia,3",
            "[options] RS_AUDIO_LAST_MOMENT=0 not used: the environment has RS_AUDIO_LAST_MOMENT=1",
            "[options] RS_AUDIO_FRAMES=128",
            "[options] ignored: RS_AUDIO_USB_STEADY=1",  # (the installer's and the Mac game's start's, not the program's)
            "[options] RS_NOTE_TIMING=-20", "[options] RS_HDR=glow", "[options] RS_HDR_WHITE=120"])

    def test_elsewhere_they_are_ignored(self):
        if sys.platform.startswith("linux"):
            self.skipTest("built on Linux, the program is Linux's")
        self.assertEqual(self.run_built(), [
            "[options] ignored: RS_AUDIO_BACKEND=pipewire", "[options] ignored: RS_AUDIO_EXCLUSIVE=yes",
            "[options] ignored: RS_AUDIO_EXCLUSIVE_OUTPUT=NVidia,3", "[options] ignored: RS_AUDIO_LAST_MOMENT=0",
            "[options] RS_AUDIO_FRAMES=128", "[options] ignored: RS_AUDIO_USB_STEADY=1",
            "[options] ignored: RS_NOTE_TIMING=-20", "[options] ignored: RS_HDR=glow",
            "[options] ignored: RS_HDR_WHITE=120"])

    def test_not_in_the_shared_list(self):
        src = read(os.path.join(LP_DIR, "lp_settings.c"))
        body = re.search(r"#ifdef __linux__\n.*?lp_linux_options_keys\[\] = \{(.*?)\};", src, re.S).group(1)
        own = re.findall(r'"([A-Z0-9_]+)"', body)
        self.assertEqual(own, ["RS_AUDIO_BACKEND", "RS_AUDIO_EXCLUSIVE", "RS_AUDIO_EXCLUSIVE_OUTPUT",
                               "RS_AUDIO_LAST_MOMENT", "RS_AUDIO_MIN_QUANTUM", "RS_WIFI_POWER_SAVE_OFF",
                               "RS_HDR", "RS_HDR_WHITE", "RS_HDR_PEAK", "RS_GRAPHICS_CARD", "RS_NOTE_TIMING",
                               "RS_BUILD_ONLINE"])
        self.assertEqual(set(own) & set(lp_options()), set())


class IniForcing(unittest.TestCase):
    """The Mac launcher and the iOS app force the same keys of Rocksmith.ini, in the same way."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix="rs-ini-test-")
        cls.ios = os.path.join(cls.tmp, "ini_test")
        with open(os.path.join(cls.tmp, "harness.c"), "w") as f:
            f.write(INI_HARNESS)
        cc = shutil.which("cc") or shutil.which("clang")
        cls.cc_error = "no C compiler" if not cc else None
        if cc:
            r = subprocess.run([cc, "-Wall", "-Werror", "-I", LP_DIR, os.path.join(cls.tmp, "harness.c"), LAUNCH_IOS,
                                os.path.join(LP_DIR, "lp_settings.c"), "-o", cls.ios], capture_output=True, text=True)
            cls.cc_error = r.stderr if r.returncode else None

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def game(self, name, ini=None, copys=None):
        """A made-up game folder: the game's own Rocksmith.ini and the copy's (.rearmed/), None: no such file."""
        g = os.path.join(self.tmp, name)
        os.makedirs(os.path.join(g, ".rearmed"))
        for path, content in (("Rocksmith.ini", ini), (".rearmed/Rocksmith.ini", copys)):
            if content is not None:
                with open(os.path.join(g, path), "w", newline="") as f:
                    f.write(content)
        return g

    def run_both(self, ini=None, copys=None, lb=None):
        """Both writers on the same made-up files, with RS_LATENCY_BUFFER=LB; the file they wrote, which must agree."""
        if self.cc_error:
            self.fail("rsp_ios_launch.c did not compile: " + self.cc_error)
        env = {"PATH": "/usr/bin:/bin", "HOME": self.tmp}
        if lb is not None:
            env["RS_LATENCY_BUFFER"] = lb
        out = []
        for who in ("mac", "ios"):
            g = self.game("%s-%d" % (who, len(os.listdir(self.tmp))), ini, copys)
            if who == "mac":
                r = subprocess.run(["/bin/bash", "-c", 'stage=$1; eval "$SNIPPET"', "test", g], capture_output=True,
                                   text=True, env=dict(env, SNIPPET=launch_ini_snippet()))
            else:
                r = subprocess.run([self.ios, g], capture_output=True, text=True, env=env)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertEqual(r.stderr, "")
            out.append(read(os.path.join(g, "Rocksmith.ini")))
            self.assertFalse(os.path.exists(os.path.join(g, "Rocksmith.ini.new")))
        self.assertEqual(out[0], out[1], "the Mac launcher and the iOS app write different files")
        return out[0]

    def test_no_file(self):
        self.assertEqual(self.run_both(), "[Net]\nAutoLogin=0\n[Renderer.MacOS]\nDisableBrowser=1\n")

    def test_no_file_with_a_latency_buffer(self):
        self.assertTrue(self.run_both(lb="3").endswith("[Audio]\nLatencyBuffer=3\n"))

    def test_the_games_own_file_wins_over_the_copys(self):
        out = self.run_both("[Audio]\nLatencyBuffer=4\n[Net]\nAutoLogin=1\nUseProxy=0\n", "[Global]\nVersion=9\n")
        self.assertEqual(out, "[Audio]\nLatencyBuffer=4\n[Net]\nAutoLogin=0\nUseProxy=0\n[Renderer.MacOS]\n"
                              "DisableBrowser=1\n")

    def test_the_copys_file(self):
        out = self.run_both(None, "[Renderer.MacOS]\r\nDisableBrowser=0\r\nMsaaSamples=4\r\n[Audio]\r\nLatencyBuffer=2")
        self.assertEqual(out, "[Renderer.MacOS]\nDisableBrowser=1\nMsaaSamples=4\n[Audio]\nLatencyBuffer=2\n"
                              "[Net]\nAutoLogin=0\n")

    def test_the_environment_sets_the_latency_buffer(self):
        out = self.run_both("[Audio]\nLatencyBuffer=3\nExclusiveMode=1\n[Net]\nAutoLogin=0\n", lb="16")
        self.assertIn("[Audio]\nLatencyBuffer=16\nExclusiveMode=1\n", out)

    def test_a_value_out_of_range_is_left(self):
        for lb in ("0", "17", "x", ""):
            self.run_both("[Audio]\nLatencyBuffer=3\n", lb=lb)
        out = self.run_both("[Audio]\nLatencyBuffer=0x10\n[Net]\n")
        self.assertEqual(out, "[Audio]\nLatencyBuffer=0x10\n[Net]\nAutoLogin=0\n[Renderer.MacOS]\nDisableBrowser=1\n")

    def test_keys_of_other_sections_and_repeated_sections(self):
        out = self.run_both("AutoLogin=1\n[Net]\nAutoLogin=1\n[Global]\nAutoLogin=1\nDisableBrowser=0\n[Net]\n"
                            "AutoLogin=1\n\n[Renderer.MacOS]\n", lb="5")
        self.assertEqual(out.count("AutoLogin=0"), 2)
        self.assertIn("[Global]\nAutoLogin=1\nDisableBrowser=0\n", out)

    def test_the_ios_app_forces_them_before_the_game_starts(self):
        src = read(os.path.join(ROOT, "ios", "mac", "rsp_ios.m"))
        self.assertIn("rsp_ios_launch(g_home", src)
        self.assertLess(src.index("rsp_ios_launch(g_home"), src.index("pthread_create(&t, &at, boot"))


if __name__ == "__main__":
    unittest.main()
