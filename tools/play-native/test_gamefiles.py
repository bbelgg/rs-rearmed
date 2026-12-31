#!/usr/bin/env python3
"""Tests of gamefiles.py (the install's own copy of the game files) with small made-up game folders: what each
edition copies, clones and real copies, resuming, refreshing, removals only within the copied set, links in
the copy, the space check and the completeness check; a game on another drive (made-up volumes, and real
APFS and HFS+ disk images where hdiutil works): where the copy goes, the link to it, a drive not connected.

    python3 tools/play-native/test_gamefiles.py
"""
import hashlib
import io
import json
import os
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gamefiles  # noqa: E402

# The archives here are made up, and so are their key and IV: the game's own are read from a game (psarc_key.py).
TEST_KEY = ("00112233445566778899AABBCCDDEEFF" * 2, "0F1E2D3C4B5A69788796A5B4C3D2E1F0")
gamefiles.cache_overlay.psarc_key.use(*TEST_KEY)
from gamefiles import Copier, Failure  # noqa: E402

MANIFEST = """"AppState"
{
	"appid"		"221680"
	"installdir"		"Rocksmith2014"
	"InstalledDepots"
	{
		"221682" { "manifest" "1" "size" "2" }
		"258341" { "manifest" "3" "size" "4" "dlcappid" "258341" }
		"248750" { "manifest" "5" "size" "6" "dlcappid" "248750" }
	}
	"UserConfig" { "language" "german" }
}
"""


def write(path, data=b"x", mtime=None):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    if mtime is not None:
        os.utime(path, (mtime, mtime))
    return path


def quiet():
    return gamefiles.Progress(stream=io.StringIO())


def no_clone(src, dst):
    return False


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="gamefiles-test-")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.steam = os.path.join(self.tmp, "Steam")
        self.lib = os.path.join(self.steam, "steamapps")
        self.src = os.path.join(self.lib, "common", "Rocksmith2014")
        self.dest = os.path.join(self.tmp, "home", "game")
        env = mock.patch.dict(os.environ)
        env.start()
        self.addCleanup(env.stop)
        os.environ.pop("RS_STEAM_ID", None)
        os.environ.pop("RS_GAME_COPY_DIR", None)

    def mac_game(self):
        s = self.src
        for n in ("static.psarc", "songs.psarc", "audio.psarc", "session.psarc", "metadata",
                  "Rocksmith.ini", "cache.psarc.backup", "D396655.txt", ".DS_Store"):
            write(os.path.join(s, n), n.encode())
        write(os.path.join(s, "Rocksmith2014.app", "Contents", "MacOS", "Rocksmith2014"), b"steam app")
        write(os.path.join(s, "base", "game_flow.psarc"), b"flow")
        write(os.path.join(s, "Tmp", "previews", "steam1_m.psarc"), b"preview")
        write(os.path.join(s, "dlc", "song_m.psarc"), b"mac song")
        write(os.path.join(s, "dlc", "song_p.psarc"), b"pc song")
        write(os.path.join(s, "dlc", "cdlc", "Custom_m.psarc"), b"custom mac")
        write(os.path.join(s, "dlc", "cdlc", "readme.txt"), b"readme")
        write(os.path.join(s, "dlc", ".DS_Store"), b"finder")
        write(os.path.join(self.lib, "appmanifest_221680.acf"), MANIFEST.encode())

    def lp_game(self, top=None):
        top = top or os.path.join(self.tmp, "depot")
        for n in ("Rocksmith2014.exe", "static.psarc", "songs.psarc", "bink2w32.dll", "steam_appid.txt"):
            write(os.path.join(top, n), n.encode())
        write(os.path.join(top, "UPlay", "x.dll"), b"uplay")
        write(os.path.join(top, "dlc", "own_p.psarc"), b"own pc")
        write(os.path.join(top, "dlc", "own_m.psarc"), b"own mac")
        return top

    def copier(self, edition="mac", source=None, **kw):
        kw.setdefault("progress", quiet())
        kw.setdefault("is_running", lambda e: False)
        kw.setdefault("steam", self.steam)
        return Copier(edition, source or self.src, self.dest, **kw)

    def _clones_here(self):
        a = write(os.path.join(self.tmp, "probe-a"), b"a")
        b = os.path.join(self.tmp, "probe-b")
        try:
            return gamefiles.clonefile(a, b)
        finally:
            for p in (a, b):
                if os.path.lexists(p):
                    os.unlink(p)

    def manifest(self):
        with open(os.path.join(self.dest, ".rearmed", "manifest.json")) as f:
            return json.load(f)

    def read(self, rel):
        with open(os.path.join(self.dest, rel), "rb") as f:
            return f.read()


class Plan(Base):
    def test_mac(self):
        self.mac_game()
        got = sorted(gamefiles.plan("mac", self.src))
        self.assertEqual(got, sorted([
            "static.psarc.original", "songs.psarc", "audio.psarc", "session.psarc", "metadata",
            ".rearmed/Rocksmith.ini", "base/game_flow.psarc", "Tmp/previews/steam1_m.psarc",
            "dlc/song_m.psarc", "dlc/cdlc/Custom_m.psarc"]))

    def test_learn_play(self):
        depot = self.lp_game()
        self.mac_game()
        got = sorted(gamefiles.plan("learn-play", depot, [os.path.join(self.src, "dlc")]))
        self.assertEqual(got, sorted([
            "Rocksmith2014.exe", "static.psarc.original", "songs.psarc", "bink2w32.dll", "steam_appid.txt",
            "UPlay/x.dll", "dlc/own_p.psarc", "dlc/song_p.psarc"]))

    def test_first_source_wins_case_insensitive(self):
        depot = self.lp_game()
        write(os.path.join(self.tmp, "macdlc", "OWN_P.psarc"), b"other")
        files = gamefiles.plan("learn-play", depot, [os.path.join(self.tmp, "macdlc")])
        self.assertEqual(files["dlc/own_p.psarc"], os.path.join(depot, "dlc", "own_p.psarc"))
        self.assertNotIn("dlc/OWN_P.psarc", files)

    def test_linked_dlc_folder_is_followed(self):
        self.mac_game()
        other = os.path.join(self.tmp, "external", "dlc")
        write(os.path.join(other, "far_m.psarc"), b"far")
        os.symlink(other, os.path.join(self.src, "dlc", "external"))
        self.assertIn("dlc/external/far_m.psarc", gamefiles.plan("mac", self.src))

    def test_steam_env(self):
        self.mac_game()
        env = gamefiles.steam_env(gamefiles.find_appmanifest(self.src, self.steam))
        self.assertEqual(env, ["RS_STEAM_DLC=248750,258341", "RS_STEAM_LANGUAGE=german"])
        self.assertEqual(gamefiles.steam_env(None), [])
        # the AppIDs of the copy's archives are added; the base game's is not a DLC
        env = gamefiles.steam_env(gamefiles.find_appmanifest(self.src, self.steam), archive_apps={999999, 221680})
        self.assertEqual(env, ["RS_STEAM_DLC=248750,258341,999999", "RS_STEAM_LANGUAGE=german"])
        self.assertEqual(gamefiles.steam_env(None, archive_apps={999999}), ["RS_STEAM_DLC=248750,999999"])


class Rs1Owned(Base):
    """The songs of the RS1 compatibility pack need the first Rocksmith's DLC. A DLC counts as owned when any
    source says so: the Steam client, asked when the edition's account is logged in (the answer is kept for a
    refresh without it), the account's ownership tickets, Steam's package cache, or the first Rocksmith installed
    with it. What each found is said."""

    ACCOUNT = 12345

    def setUp(self):
        super().setUp()
        self.dest = os.path.join(self.tmp, "copy")
        os.makedirs(os.path.join(self.dest, gamefiles.META))
        final = {"ArtistName": "Europe", "SongName": "The Final Countdown", "DLCRS1Key": [{"360": "x", "WIN32": 206166}]}
        index = {"Entries": {"a": {"Attributes": final}, "a2": {"Attributes": final},  # two arrangements, one song
                             "b": {"Attributes": {"ArtistName": "B", "SongName": "Two",
                                                  "DLCRS1Key": [{"WIN32": "222041"}]}},
                             "c": {"Attributes": {"DLCRS1Key": None}}, "d": {"Attributes": {}}}}
        self.pack = os.path.join(self.dest, "dlc", "rs1compatibilitydlc_m.psarc")
        write(self.pack, gamefiles.cache_overlay.write_psarc(
            [("appid.appid", b"221680"), ("manifests/songs_rs1dlc/songs_rs1dlc.hsan", json.dumps(index).encode())]))
        self.asked = []
        self.answer = {"account": self.ACCOUNT, "apps": [206166]}
        self.state = gamefiles.SteamState(True, True, True, self.ACCOUNT, "player")
        patches = [mock.patch.object(gamefiles, "steam_state", lambda steam: self.state),
                   mock.patch.object(gamefiles, "ask_steam", lambda steam, apps: self.asked.append(apps) or self.answer)]
        for p in patches:
            p.start()
            self.addCleanup(p.stop)
        self.said = []

    def owned(self, account=ACCOUNT):
        del self.said[:]
        return gamefiles.rs1_owned(self.steam, self.dest, account, self.said.append)

    def says(self, text):
        self.assertTrue(any(text in line for line in self.said), "%r not in %r" % (text, self.said))

    def closed(self):
        self.state = gamefiles.SteamState(True, False, False)

    def tickets(self, text, account=ACCOUNT):
        write(os.path.join(self.steam, "userdata", str(account), "config", "localconfig.vdf"),
              ('"UserLocalConfigStore" { "apptickets" { %s } }' % text).encode())

    def listing(self):
        with open(os.path.join(self.dest, gamefiles.META, gamefiles.RS1_LIST)) as f:
            return [line.split(None, 2) for line in f.read().splitlines() if not line.startswith("#")]

    def test_the_pack_names_the_dlc_and_their_songs(self):
        self.assertEqual(gamefiles.rs1_dlc_apps(self.dest), {206166, 222041})
        self.assertEqual(gamefiles.rs1_dlc_songs(self.dest), {206166: ["Europe - The Final Countdown"], 222041: ["B - Two"]})

    def test_steam_says_what_the_account_owns(self):
        self.assertEqual(self.owned(), [206166])
        self.assertEqual(self.asked, [{206166, 222041}])
        self.says("rs1compatibilitydlc_m.psarc has 2 songs from 2 DLC")
        self.says("says this account owns 1 of the 2")
        self.says("1 of the 2 count as owned")
        self.says("  206166  Europe - The Final Countdown  (Steam)")
        self.assertEqual(self.listing(), [["206166", "yes", "Europe - The Final Countdown"], ["222041", "-", "B - Two"]])
        self.says(os.path.join(self.dest, gamefiles.META, gamefiles.RS1_LIST))

    def test_steam_env_keeps_them_apart_from_the_dlc(self):
        env = gamefiles.steam_env(None, archive_apps={999999}, owned=[222041, 206166])
        self.assertEqual(env, ["RS_STEAM_DLC=248750,999999", "RS_STEAM_OWNED=206166,222041"])

    def test_another_account_is_not_asked_and_the_answer_is_kept(self):
        self.owned()
        self.state = gamefiles.SteamState(True, True, True, 777, "other")
        self.assertEqual(self.owned(), [206166])
        self.assertEqual(len(self.asked), 1)
        self.says("Steam was not asked: it is signed in as other")
        self.says("an earlier refresh asked Steam")
        self.says("(Steam, at an earlier refresh)")

    def test_steam_closed_keeps_the_answer(self):
        self.owned()
        self.closed()
        self.assertEqual(self.owned(), [206166])
        self.says("Steam was not asked: it is not open")

    def test_steam_not_signed_in_is_not_asked(self):
        self.state = gamefiles.SteamState(True, True, False)
        self.assertEqual(self.owned(), [])
        self.assertEqual(self.asked, [])
        self.says("not signed in")

    def test_an_answer_for_another_account_is_not_used(self):
        self.answer = {"account": 777, "apps": [206166, 222041]}
        self.assertEqual(self.owned(), [])
        self.says("answered for another account")
        self.says("none counts as owned")
        self.assertEqual([row[1] for row in self.listing()], ["-", "-"])

    def test_an_answer_without_the_account_goes_by_steams_own_log(self):
        # Valve's library with no accessor for the user: the state above already says who is signed in
        self.answer = {"account": None, "apps": [222041]}
        self.assertEqual(self.owned(), [222041])

    def test_steam_with_no_answer_says_why_and_keeps_what_was_known(self):
        self.owned()
        for answer, why in (({"error": "no SteamAPI_SteamApps"}, "(no SteamAPI_SteamApps)"), (None, "(no answer)")):
            self.answer = answer
            self.assertEqual(self.owned(), [206166])
            self.says("Steam was asked and gave no answer " + why)

    def test_what_one_account_owns_is_not_the_others(self):
        self.owned()
        self.closed()
        self.assertEqual(self.owned(account=777), [])

    def test_nothing_is_asked_without_the_pack(self):
        os.unlink(self.pack)
        self.assertEqual(self.owned(), [])
        self.assertEqual(self.asked, [])
        self.says("no rs1compatibilitydlc_* archive")

    def test_a_pack_that_cannot_be_read_says_so(self):
        write(self.pack, b"not an archive")
        self.assertEqual(self.owned(), [])
        self.assertEqual(self.asked, [])
        self.says("rs1compatibilitydlc_m.psarc could not be read")

    def test_a_ticket_for_the_dlc_itself(self):
        self.closed()
        self.tickets('"222041" "%s" "5" "%s"' % (ticket(self.ACCOUNT, [9], app=222041), ticket(self.ACCOUNT, [9], app=5)))
        self.assertEqual(self.owned(), [222041])
        self.says("1 by the ownership tickets")
        self.says("  222041  B - Two  (ownership ticket)")

    def test_the_dlc_list_of_the_first_rocksmiths_ticket_and_of_the_games(self):
        self.closed()
        self.tickets('"205190" "%s" "221680" "%s"' % (lp_ticket([206166, 7], app=205190), lp_ticket([222041, 8])))
        self.assertEqual(self.owned(), [206166, 222041])

    def test_another_accounts_tickets_are_not_this_ones(self):
        self.closed()
        self.tickets('"222041" "%s"' % ticket(777, [9], app=222041), account=777)
        self.assertEqual(self.owned(), [])

    def test_a_package_of_steams_cache_with_the_dlc(self):
        self.closed()
        write(os.path.join(self.steam, "appcache", "packageinfo.vdf"),
              packageinfo({555: [1], 556: [2]}, apps={555: [222041, 4], 556: [5]}))
        self.assertEqual(self.owned(), [222041])
        self.says("1 in the package cache")
        self.says("  222041  B - Two  (package cache)")
        self.assertEqual(gamefiles.package_apps(os.path.join(self.steam, "appcache", "packageinfo.vdf")),
                         {555: {222041, 4}, 556: {5}})

    def test_the_first_rocksmith_installed_with_the_dlc(self):
        self.closed()
        lib = os.path.join(self.tmp, "library")
        write(os.path.join(self.steam, "steamapps", "libraryfolders.vdf"), b'"path" "%s"' % lib.encode())
        write(os.path.join(lib, "steamapps", "appmanifest_205190.acf"),
              b'"InstalledDepots" { "206167" { "manifest" "1" "dlcappid" "206166" } "9" { "dlcappid" "9" } }')
        self.assertEqual(self.owned(), [206166])
        self.says("1 installed with the first Rocksmith")

    def test_every_source_adds_to_the_others(self):
        write(os.path.join(self.steam, "appcache", "packageinfo.vdf"), packageinfo({555: [1]}, apps={555: [222041, 206166]}))
        self.assertEqual(self.owned(), [206166, 222041])
        self.says("  206166  Europe - The Final Countdown  (Steam, package cache)")
        self.assertEqual([row[1] for row in self.listing()], ["yes", "yes"])

    def test_steams_files_count_without_an_account(self):
        write(os.path.join(self.steam, "appcache", "packageinfo.vdf"), packageinfo({555: [1]}, apps={555: [222041]}))
        self.assertEqual(self.owned(account=None), [222041])
        self.assertEqual(self.asked, [])
        self.says("no Steam account was found")

    def test_the_owned_apps_reach_steam_env(self):
        self.mac_game()
        with mock.patch.object(gamefiles, "steam_account", lambda *a: (self.ACCOUNT, gamefiles.HOW_LICENSE)):
            with open(self.pack, "rb") as f:
                write(os.path.join(self.src, "dlc", "rs1compatibilitydlc_m.psarc"), f.read())
            copy = os.path.join(self.tmp, "fresh")
            out = io.StringIO()
            Copier("mac", self.src, copy, (), self.steam, gamefiles.Progress(lines=True, stream=out),
                   is_running=lambda e: False).run()
        with open(os.path.join(copy, ".rearmed", "steam.env"), "rb") as f:
            self.assertIn(b"RS_STEAM_OWNED=206166\n", f.read())
        # what the installer app shows and keeps: every line of it
        self.assertIn("Rocksmith 1 DLC: 1 of the 2 count as owned", out.getvalue())
        self.assertIn("  206166  Europe - The Final Countdown  (Steam)\n", out.getvalue())
        self.assertTrue(os.path.isfile(os.path.join(copy, ".rearmed", gamefiles.RS1_LIST)))


FAKE_STEAM_API = r"""
#include <stdint.h>
int SteamAPI_InitSafe(void) { return INIT; }
void SteamAPI_Shutdown(void) {}
static int apps, user;
void *APPS(void) { return &apps; }
#ifdef USER
void *USER(void) { return &user; }
#endif
uint64_t SteamAPI_ISteamUser_GetSteamID(void *self) { return self == &user ? 76561197960265728ULL + 4242 : 1; }
int SteamAPI_ISteamApps_BIsSubscribedApp(void *self, uint32_t app) { return self == &apps && app % 2 == 0; }
"""


@unittest.skipUnless(shutil.which("cc"), "no C compiler")
class AskSteam(Base):
    """The asking itself, against a stand-in for Valve's library: it finds the accessors whatever version the
    Steam client's library names them by (a Steam update moved SteamUser to v024, and the asking, which knew
    v023, got no answer)."""

    def library(self, apps="SteamAPI_SteamApps_v009", user="SteamAPI_SteamUser_v024", init=1):
        src, lib = os.path.join(self.tmp, "fake.c"), os.path.join(self.tmp, "libsteam_api.dylib")
        write(src, FAKE_STEAM_API.encode())
        subprocess.run(["cc", "-dynamiclib", "-o", lib, src, "-DINIT=%d" % init, "-DAPPS=" + apps] +
                       (["-DUSER=" + user] if user else []), check=True)
        os.environ["RS_STEAM_REAL_LIB"] = lib
        os.makedirs(self.steam, exist_ok=True)
        return gamefiles.ask_steam(self.steam, {206166, 206167, 222041})

    def test_the_answer(self):
        self.assertEqual(self.library(), {"account": 4242, "apps": [206166]})

    def test_versions_to_come_and_the_games_own(self):
        self.assertEqual(self.library("SteamAPI_SteamApps_v031", "SteamAPI_SteamUser_v057"),
                         {"account": 4242, "apps": [206166]})
        self.assertEqual(self.library("SteamAPI_SteamApps_v008", "SteamAPI_SteamUser_v017"),
                         {"account": 4242, "apps": [206166]})

    def test_no_way_to_the_account_still_answers(self):
        self.assertEqual(self.library(user=None), {"account": None, "apps": [206166]})

    def test_why_there_is_no_answer(self):
        self.assertEqual(self.library(init=0), {"error": "SteamAPI_InitSafe failed"})
        self.assertIn("SteamAPI_SteamApps_v008", self.library(apps="SteamAPI_SteamApps")["error"])
        os.environ["RS_STEAM_REAL_LIB"] = os.path.join(self.tmp, "none.dylib")
        answer = gamefiles.ask_steam(self.steam, {1})
        self.assertIn("Valve's library", answer["error"])
        self.assertTrue(answer["unasked"])  # (said as "Steam was not asked", not as an answer that failed)


class ArchiveKey(Base):
    """The archives' key is read from the game (psarc_key.py), never from RS Re-ARMed: a game image shows it, a
    copy keeps it, and a copy made before the image is there waits for it. A made-up key stands in for the
    game's, known by its hash as the game's is."""

    KEY = b"89ABCDEF0123456776543210FEDCBA98" * 2

    def setUp(self):
        super().setUp()
        self.pk = pk = gamefiles.cache_overlay.psarc_key
        pk.use(None, None)
        self.addCleanup(pk.use, *TEST_KEY)
        p = mock.patch.multiple(pk, KEY_SHA256=__import__("hashlib").sha256(self.KEY).hexdigest(), _checked=False)
        p.start()
        self.addCleanup(p.stop)
        os.environ.pop(pk.IMAGE_ENV, None)
        self.image = write(os.path.join(self.tmp, "image.bin"), b"\x90" * 99 + b"0123456789ABCDEF" * 4 + b"\0"
                           + b"G" + self.KEY + b"\0code" + b"A" * 70)

    def archive(self, path, appid):
        """A song archive made as the game's are, wherever the key comes from afterwards."""
        self.pk.use(self.KEY.decode(), TEST_KEY[1])
        data = song(appid)
        self.pk.use(None, None)
        self.pk._checked = False
        return write(path, data)

    def test_image(self):
        self.assertEqual(self.pk.key_in_image(self.image), self.KEY.decode())
        self.assertIsNone(self.pk.key_in_image(write(os.path.join(self.tmp, "packed.exe"), b"MZ" + b"\x11" * 500)))
        self.assertIsNone(self.pk.key_in_image(os.path.join(self.tmp, "missing")))

    def test_found_near_the_archive(self):
        far = self.archive(os.path.join(self.tmp, "alone", "a_p.psarc"), 5)
        self.assertIsNone(self.pk.find_key(far))
        self.assertIsNone(gamefiles.archive_appid(far))
        game = os.path.join(self.tmp, "game")
        deep = self.archive(os.path.join(game, "dlc", "cdlc", "pack", "b_m.psarc"), 7)
        shutil.copy(self.image, write(os.path.join(game, "Rocksmith2014.app", "Contents", "MacOS", "Rocksmith2014"), b""))
        self.assertEqual(gamefiles.archive_appid(deep), 7)
        self.pk.use(None, None)
        self.pk._checked = False
        copy = os.path.join(self.tmp, "copy")
        self.assertTrue(self.pk.note(copy, image=self.image))
        self.assertEqual(self.pk.find_key(os.path.join(copy, "dlc", "x_p.psarc")), self.KEY.decode())
        write(os.path.join(copy, ".rearmed", "toc-key"), b"F" * 64)  # not the key: not believed
        self.assertIsNone(self.pk.find_key(os.path.join(copy, "dlc", "x_p.psarc")))
        with mock.patch.dict(os.environ, {self.pk.IMAGE_ENV: self.image}):
            self.assertEqual(gamefiles.archive_appid(far), 5)

    def test_a_copy_waits_for_the_image(self):
        self.mac_game()
        lp = self.lp_game()
        self.archive(os.path.join(self.src, "dlc", "cdlc", "Custom_p.psarc"), 999999)
        said = []
        progress = quiet()
        progress.say = said.append
        self.copier("learn-play", lp, dlc_from=[os.path.join(self.src, "dlc")], progress=progress).run()
        meta = os.path.join(self.dest, ".rearmed")
        self.assertTrue(os.path.exists(os.path.join(meta, "key-pending")))
        self.assertTrue(any("code image" in line for line in said))
        self.assertNotIn("dlc/cdlc/Custom_p.psarc", gamefiles.read_json(os.path.join(meta, "dlc-appids.json"))["files"])
        self.assertTrue(os.path.isfile(os.path.join(self.dest, "dlc", "cdlc", "Custom_p.psarc")))  # copied all the same
        self.assertFalse(gamefiles.key_from_image(self.dest, os.path.join(self.tmp, "missing")))
        self.assertTrue(gamefiles.key_from_image(self.dest, self.image, quiet(), is_running=lambda e: False))
        self.assertFalse(os.path.exists(os.path.join(meta, "key-pending")))
        self.assertEqual(gamefiles.read_json(os.path.join(meta, "dlc-appids.json"))["files"]["dlc/cdlc/Custom_p.psarc"][2],
                         999999)
        with open(os.path.join(meta, "steam.env")) as f:
            self.assertIn("999999", f.read())
        # and a later refresh needs neither the image nor the game
        self.pk.use(None, None)
        self.pk._checked = False
        self.archive(os.path.join(self.src, "dlc", "cdlc", "Later_p.psarc"), 123456)
        gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        with open(os.path.join(meta, "steam.env")) as f:
            self.assertIn("123456", f.read())


def song(appid=None, name="songs/bin/generic/x_lead.sng"):
    """A small song archive (a real psarc) carrying APPID in appid.appid (none: no such entry)."""
    files = [(name, b"song data")]
    if appid is not None:
        files.insert(0, ("appid.appid", str(appid).encode()))
    return gamefiles.cache_overlay.write_psarc(files)


class AppIds(Base):
    """Custom songs are listed whatever AppID they carry: the AppIDs of the copy's dlc/ archives are in
    steam.env's RS_STEAM_DLC, so the offline Steam layer reports them owned and installed."""

    def test_archive_appid(self):
        self.assertEqual(gamefiles.archive_appid(write(os.path.join(self.tmp, "a_p.psarc"), song(999999))), 999999)
        self.assertEqual(gamefiles.archive_appid(write(os.path.join(self.tmp, "b_p.psarc"), song(" 248750\n"))),
                         248750)
        self.assertIsNone(gamefiles.archive_appid(write(os.path.join(self.tmp, "c_p.psarc"), song())))
        self.assertIsNone(gamefiles.archive_appid(write(os.path.join(self.tmp, "d_p.psarc"), b"not a psarc")))
        self.assertIsNone(gamefiles.archive_appid(write(os.path.join(self.tmp, "e_p.psarc"), song(0))))
        self.assertIsNone(gamefiles.archive_appid(os.path.join(self.tmp, "missing_p.psarc")))

    def env(self):
        with open(os.path.join(self.dest, ".rearmed", "steam.env")) as f:
            return [line for line in f.read().splitlines() if line.startswith("RS_STEAM_DLC=")]

    def test_both_editions(self):
        for edition in ("mac", "learn-play"):
            with self.subTest(edition=edition):
                shutil.rmtree(self.tmp)
                os.makedirs(self.tmp)
                self.mac_game()
                k = "m" if edition == "mac" else "p"
                write(os.path.join(self.src, "dlc", "official_%s.psarc" % k), song(258341))
                write(os.path.join(self.src, "dlc", "cdlc", "Custom_%s.psarc" % k), song(999999))
                write(os.path.join(self.src, "dlc", "cdlc", "Free_%s.psarc" % k), song(248750))
                write(os.path.join(self.src, "dlc", "rs1compatibilitydlc_%s.psarc" % k), song(221680))
                write(os.path.join(self.src, "dlc", "other_%s.psarc" % ("p" if k == "m" else "m")), song(777777))
                if edition == "mac":
                    self.copier("mac").run()
                else:
                    self.copier("learn-play", self.lp_game(), dlc_from=[os.path.join(self.src, "dlc")]).run()
                # the other platform's archive is not in the copy, so its AppID is not added
                self.assertEqual(self.env(), ["RS_STEAM_DLC=248750,258341,999999"])

    def test_refresh_reads_only_new_and_changed_archives(self):
        self.mac_game()
        write(os.path.join(self.src, "dlc", "cdlc", "Custom_m.psarc"), song(999999), mtime=1000)
        self.copier().run()
        self.assertEqual(self.env(), ["RS_STEAM_DLC=248750,258341,999999"])
        write(os.path.join(self.src, "dlc", "cdlc", "New_m.psarc"), song(123456))
        write(os.path.join(self.src, "dlc", "cdlc", "Custom_m.psarc"), song(654321), mtime=2000)
        real = gamefiles.archive_appid
        read = []
        with mock.patch.object(gamefiles, "archive_appid", lambda p: read.append(os.path.basename(p)) or real(p)):
            gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertEqual(sorted(read), ["Custom_m.psarc", "New_m.psarc"])
        self.assertEqual(self.env(), ["RS_STEAM_DLC=123456,248750,258341,654321"])
        # a removed archive's AppID goes with it
        os.remove(os.path.join(self.src, "dlc", "cdlc", "New_m.psarc"))
        gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertEqual(self.env(), ["RS_STEAM_DLC=248750,258341,654321"])


class Sync(Base):
    def test_first_copy_clones_and_is_complete(self):
        self.mac_game()
        self.assertFalse(gamefiles.check(self.dest)[0])
        c = self.copier()
        c.run()
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertEqual(self.read("static.psarc.original"), b"static.psarc")
        self.assertEqual(self.read("dlc/cdlc/Custom_m.psarc"), b"custom mac")
        self.assertFalse(os.path.exists(os.path.join(self.dest, "dlc", "song_p.psarc")))
        self.assertFalse(os.path.exists(os.path.join(self.dest, "Rocksmith2014.app")))
        m = self.manifest()
        self.assertEqual(m["edition"], "mac")
        self.assertEqual(len(m["files"]), 10)
        st = os.stat(os.path.join(self.src, "songs.psarc"))
        self.assertEqual(m["files"]["songs.psarc"]["mtime_ns"], st.st_mtime_ns)
        self.assertEqual(os.stat(os.path.join(self.dest, "songs.psarc")).st_mtime_ns, st.st_mtime_ns)
        with open(os.path.join(self.dest, ".rearmed", "steam.env")) as f:
            self.assertIn("RS_STEAM_DLC=248750,258341\n", f.read())
        # the scratch folder is on APFS: clones (and nothing copied)
        if self._clones_here():
            self.assertEqual((c.stats["cloned"], c.stats["copied"]), (10, 0))
        self.assertFalse(os.path.exists(os.path.join(self.dest, ".rearmed", "manifest.previous.json")))

    def test_real_copy_when_clones_do_not_work(self):
        self.mac_game()
        c = self.copier(clone=no_clone)
        c.run()
        self.assertEqual(c.stats["cloned"], 0)
        self.assertEqual(c.stats["copied"], 10)
        self.assertEqual(self.read("dlc/song_m.psarc"), b"mac song")

    def locked(self, path):
        os.chflags(path, stat.UF_IMMUTABLE)  # the Finder's Locked
        self.addCleanup(lambda: os.path.lexists(path) and os.chflags(path, 0))  # (before the folder goes)

    def test_a_locked_game_file_is_copied_unlocked(self):
        # A clone keeps its source's flags: the copy stopped at a file locked in Steam's folder ("Operation not
        # permitted" at its part file), and so did every run after it.
        self.mac_game()
        song = os.path.join(self.src, "dlc", "song_m.psarc")
        self.locked(song)
        c = self.copier()
        c.run()
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertEqual(self.read("dlc/song_m.psarc"), b"mac song")
        self.assertEqual(os.lstat(os.path.join(self.dest, "dlc", "song_m.psarc")).st_flags & gamefiles.LOCKS, 0)
        self.assertTrue(os.lstat(song).st_flags & stat.UF_IMMUTABLE)  # Steam's file is left as it is
        if self._clones_here():
            self.assertEqual(c.stats["cloned"], 10)

    def test_a_locked_part_file_of_an_earlier_run_goes(self):
        self.mac_game()
        self.copier().run()
        write(os.path.join(self.src, "dlc", "song_m.psarc"), b"mac song 2")
        part = write(os.path.join(self.dest, "dlc", "song_m.psarc" + gamefiles.TMP_SUFFIX), b"half")
        self.locked(part)
        self.copier().run()
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertEqual(self.read("dlc/song_m.psarc"), b"mac song 2")
        self.assertFalse(os.path.lexists(part))

    def test_progress_lines(self):
        self.mac_game()
        out = io.StringIO()
        self.copier(clone=no_clone, progress=gamefiles.Progress(lines=True, stream=out)).run()
        lines = [l for l in out.getvalue().splitlines() if l.startswith("progress ")]
        self.assertTrue(lines)
        self.assertTrue(lines[-1].startswith("progress 1.0000 Copying the game files"))
        fractions = [float(l.split()[1]) for l in lines]
        self.assertEqual(fractions, sorted(fractions))

    def test_second_run_copies_nothing(self):
        self.mac_game()
        self.copier().run()
        c = self.copier(clone=no_clone)
        c.run()
        self.assertEqual(c.stats["copied"] + c.stats["cloned"], 0)
        self.assertEqual(c.stats["same"], 10)

    def test_space_check(self):
        self.mac_game()
        c = self.copier(clone=no_clone, free=lambda p: 1000)
        with self.assertRaises(Failure) as e:
            c.run()
        self.assertIn("not enough free space", str(e.exception))
        self.assertIn("needed", str(e.exception))
        self.assertFalse(gamefiles.check(self.dest)[0])
        # with clones nothing but the margin is needed
        if self._clones_here():
            self.copier(free=lambda p: gamefiles.MARGIN + 1).run()
            self.assertTrue(gamefiles.check(self.dest)[0])

    def test_refuses_overlap_and_non_game(self):
        self.mac_game()
        with self.assertRaises(Failure):
            Copier("mac", self.src, os.path.join(self.src, "copy"), progress=quiet(), is_running=lambda e: False).run()
        with self.assertRaises(Failure):
            Copier("mac", self.src, self.src, progress=quiet(), is_running=lambda e: False).run()
        empty = os.path.join(self.tmp, "empty")
        os.makedirs(empty)
        with self.assertRaises(Failure) as e:
            Copier("mac", empty, self.dest, progress=quiet(), is_running=lambda e: False).run()
        self.assertIn("not the game's folder", str(e.exception))

    def test_refuses_while_running(self):
        self.mac_game()
        with self.assertRaises(Failure) as e:
            self.copier(is_running=lambda ed: ed == "mac").run()
        self.assertIn("quit the game", str(e.exception))


class Resume(Base):
    def test_interrupted_copy_continues(self):
        self.mac_game()
        real_copy = gamefiles.copy_data
        calls = []

        def flaky(src, dst, on_bytes):
            calls.append(src)
            if len(calls) == 5:
                raise KeyboardInterrupt  # stopped half way
            real_copy(src, dst, on_bytes)
        with mock.patch.object(gamefiles, "copy_data", flaky), self.assertRaises(KeyboardInterrupt):
            self.copier(clone=no_clone).run()
        self.assertFalse(gamefiles.check(self.dest)[0])
        self.assertIn("incomplete", gamefiles.check(self.dest)[1])
        # a leftover part file from the stopped run
        write(os.path.join(self.dest, "songs.psarc" + gamefiles.TMP_SUFFIX), b"half")
        c = gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False, clone=no_clone)
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertEqual(len(c), 10)
        self.assertFalse(os.path.exists(os.path.join(self.dest, "songs.psarc" + gamefiles.TMP_SUFFIX)))

    def test_stopped_refresh_still_removes(self):
        self.mac_game()
        self.copier().run()
        os.unlink(os.path.join(self.src, "dlc", "song_m.psarc"))

        calls = []

        def stop(src, dst):  # the first call is the check that clones work; the second is the copy
            calls.append(src)
            if len(calls) > 1:
                raise KeyboardInterrupt
            return gamefiles.clonefile(src, dst)
        write(os.path.join(self.src, "new.psarc"), b"new")  # something to copy, so the copy loop runs
        with self.assertRaises(KeyboardInterrupt):
            self.copier(clone=stop).run()
        self.assertFalse(gamefiles.check(self.dest)[0])
        self.assertTrue(os.path.exists(os.path.join(self.dest, "dlc", "song_m.psarc")))
        gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertFalse(os.path.exists(os.path.join(self.dest, "dlc", "song_m.psarc")))


class Refresh(Base):
    def test_songs_the_enumerate_entry_copied(self):
        self.mac_game()
        self.copier().run()
        # what shims/steam/src/enumerate.h leaves: the archive with its size and time, and its name in the list
        for name in ("kept_m.psarc", "gone_m.psarc"):
            src = write(os.path.join(self.src, "dlc", name), name.encode())
            shutil.copy2(src, os.path.join(self.dest, "dlc", name))
        listed = os.path.join(self.dest, ".rearmed", gamefiles.ENUMERATED)
        write(listed, b"dlc/kept_m.psarc\ndlc/gone_m.psarc\n")
        write(os.path.join(self.dest, "dlc", "mine_m.psarc"), b"put in the copy by hand")
        os.unlink(os.path.join(self.src, "dlc", "gone_m.psarc"))
        self.assertTrue(gamefiles.check(self.dest)[0])  # complete before a refresh too
        c = gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertIn("dlc/kept_m.psarc", c)  # now in the manifest, as any other file
        self.assertEqual(self.read("dlc/kept_m.psarc"), b"kept_m.psarc")
        self.assertFalse(os.path.exists(os.path.join(self.dest, "dlc", "gone_m.psarc")))
        self.assertEqual(self.read("dlc/mine_m.psarc"), b"put in the copy by hand")  # never one of the copy's
        self.assertFalse(os.path.exists(listed))

    def test_names_and_notes_that_are_no_utf8(self):
        """The ENUMERATE entry writes a song's name as the folder has it, and an old archive's can be Latin-1. A
        refresh takes it, and a steam.env with damaged bytes in it, as they are."""
        self.mac_game()
        self.copier().run()
        name = b"dlc/Mot\xf6r_m.psarc"
        try:
            write(os.path.join(self.dest, os.fsdecode(name)), b"gone from Steam since")
        except OSError:
            self.skipTest("this disk takes no such name")  # (a Mac's)
        write(os.path.join(self.dest, ".rearmed", gamefiles.ENUMERATED), name + b"\n")
        env = os.path.join(self.dest, ".rearmed", gamefiles.STEAM_ENV)
        with open(env, "ab") as f:
            f.write(b"\xff\xfe\n")
        gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertFalse(os.path.exists(os.path.join(self.dest, os.fsdecode(name))))
        self.assertTrue(gamefiles.check(self.dest)[0])

    def test_adds_changes_removes_within_the_set_only(self):
        self.mac_game()
        self.copier().run()
        # the game's own writes in the copy, and the install's own files: never touched
        write(os.path.join(self.dest, "Rocksmith.ini"), b"game's settings")
        write(os.path.join(self.dest, "Rocksmith2014.app", "Contents", "MacOS", "Rocksmith2014"), b"our build")
        write(os.path.join(self.dest, "Tmp", "previews", "steam9_m.psarc"), b"game download")
        # Steam: a new DLC, a changed archive, a DLC gone, a whole folder gone
        write(os.path.join(self.src, "dlc", "new_m.psarc"), b"new song")
        write(os.path.join(self.src, "songs.psarc"), b"songs v2", mtime=2000000000)
        os.unlink(os.path.join(self.src, "dlc", "cdlc", "Custom_m.psarc"))
        shutil.rmtree(os.path.join(self.src, "base"))
        c = gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertIn("dlc/new_m.psarc", c)
        self.assertEqual(self.read("songs.psarc"), b"songs v2")
        self.assertEqual(self.read("dlc/new_m.psarc"), b"new song")
        self.assertFalse(os.path.exists(os.path.join(self.dest, "dlc", "cdlc")))  # emptied folder pruned
        self.assertFalse(os.path.exists(os.path.join(self.dest, "base")))
        self.assertEqual(self.read("Rocksmith.ini"), b"game's settings")
        self.assertEqual(self.read("Rocksmith2014.app/Contents/MacOS/Rocksmith2014"), b"our build")
        self.assertEqual(self.read("Tmp/previews/steam9_m.psarc"), b"game download")
        self.assertTrue(gamefiles.check(self.dest)[0])

    def test_same_size_other_time_is_hashed(self):
        self.mac_game()
        self.copier().run()
        p = os.path.join(self.src, "audio.psarc")
        os.utime(p, (1900000000, 1900000000))  # touched, same contents
        c = self.copier(clone=no_clone)
        c.run()
        self.assertEqual(c.stats["touched"], 1)
        self.assertEqual(c.stats["copied"], 0)
        self.assertEqual(os.stat(os.path.join(self.dest, "audio.psarc")).st_mtime_ns, os.stat(p).st_mtime_ns)
        write(p, b"AUDIO.PSARC"[:len(b"audio.psarc")], mtime=1950000000)  # same size, other contents
        c = self.copier(clone=no_clone)
        c.run()
        self.assertEqual(c.stats["copied"], 1)
        self.assertEqual(self.read("audio.psarc"), b"AUDIO.PSARC")

    def test_coarse_file_times_are_hashed_once(self):
        """A volume that keeps whole seconds: the copy's time is never its source's, and the files are read
        once more, not on every refresh."""
        self.mac_game()
        real_utime = os.utime

        def coarse(path, times=None, *, ns=None, **kw):
            if ns is not None and os.path.abspath(path).startswith(os.path.abspath(self.dest) + os.sep):
                ns = tuple(t - t % 10 ** 9 for t in ns)
            return real_utime(path, times, ns=ns, **kw) if ns is not None else real_utime(path, times, **kw)

        p = os.path.join(self.src, "audio.psarc")
        real_utime(p, ns=(1900000000123456789, 1900000000123456789))
        with mock.patch.object(gamefiles.os, "utime", coarse):
            self.copier(clone=no_clone).run()
            self.assertNotEqual(os.stat(os.path.join(self.dest, "audio.psarc")).st_mtime_ns, os.stat(p).st_mtime_ns)
            with mock.patch.object(gamefiles, "sha256", side_effect=AssertionError("read again")):
                c = self.copier(clone=no_clone)
                c.run()
            self.assertEqual(c.stats["copied"], 0)
            self.assertEqual(c.stats["touched"], 0)
            write(p, b"AUDIO.PSARC"[:len(b"audio.psarc")], mtime=1950000000)  # a changed source is still seen
            c = self.copier(clone=no_clone)
            c.run()
            self.assertEqual(c.stats["copied"], 1)

    def test_source_gone_keeps_the_copy(self):
        self.mac_game()
        self.copier().run()
        shutil.rmtree(self.src)
        with self.assertRaises(Failure) as e:
            gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertIn("not there", str(e.exception))
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertEqual(self.read("songs.psarc"), b"songs.psarc")

    def test_refresh_without_a_copy(self):
        os.makedirs(self.dest)
        with self.assertRaises(Failure):
            gamefiles.refresh(self.dest, progress=quiet())

    def test_clone_is_not_written_through(self):
        """A replaced file is a new file renamed over the old one: the source of a clone never changes."""
        self.mac_game()
        self.copier().run()
        write(os.path.join(self.src, "songs.psarc"), b"songs v2!", mtime=2000000000)
        self.copier().run()
        with open(os.path.join(self.src, "songs.psarc"), "rb") as f:
            self.assertEqual(f.read(), b"songs v2!")


class Links(Base):
    def test_old_mirror_links_are_removed_not_followed(self):
        self.mac_game()
        os.makedirs(self.dest)
        # the launcher's mirror before: links to the Steam folder's entries, dlc among them
        for n in ("dlc", "base", "songs.psarc", "Rocksmith2014.app"):
            os.symlink(os.path.join(self.src, n), os.path.join(self.dest, n))
        os.symlink("static.psarc.original", os.path.join(self.dest, "static.psarc"))  # a link inside: kept
        before = {d: sorted(os.listdir(os.path.join(self.src, d))) for d in ("dlc", "base")}
        self.copier().run()
        for d in ("dlc", "base"):
            self.assertFalse(os.path.islink(os.path.join(self.dest, d)))
            self.assertEqual(sorted(os.listdir(os.path.join(self.src, d))), before[d])
        self.assertTrue(os.path.islink(os.path.join(self.dest, "static.psarc")))
        self.assertFalse(os.path.lexists(os.path.join(self.dest, "Rocksmith2014.app")))
        self.assertTrue(os.path.isfile(os.path.join(self.src, "songs.psarc")))
        self.assertEqual(self.read("dlc/song_m.psarc"), b"mac song")
        self.assertFalse(os.path.exists(os.path.join(self.src, "dlc", "song_m.psarc" + gamefiles.TMP_SUFFIX)))

    def test_nested_link_in_the_copy_is_replaced(self):
        self.mac_game()
        self.copier().run()
        outside = os.path.join(self.tmp, "outside")
        os.makedirs(outside)
        shutil.rmtree(os.path.join(self.dest, "dlc", "cdlc"))
        os.symlink(outside, os.path.join(self.dest, "dlc", "cdlc"))
        os.unlink(os.path.join(self.dest, ".rearmed", "manifest.json"))
        os.utime(os.path.join(self.src, "dlc", "cdlc", "Custom_m.psarc"), (1800000000, 1800000000))
        self.copier().run()
        self.assertEqual(os.listdir(outside), [])
        self.assertFalse(os.path.islink(os.path.join(self.dest, "dlc", "cdlc")))
        self.assertEqual(self.read("dlc/cdlc/Custom_m.psarc"), b"custom mac")


class LearnPlay(Base):
    def test_learn_play_copy(self):
        depot = self.lp_game()
        self.mac_game()
        self.copier("learn-play", depot, dlc_from=[os.path.join(self.src, "dlc")]).run()
        m = self.manifest()
        self.assertEqual(m["edition"], "learn-play")
        self.assertEqual(self.read("dlc/song_p.psarc"), b"pc song")
        self.assertEqual(self.read("Rocksmith2014.exe"), b"Rocksmith2014.exe")
        with open(os.path.join(self.dest, ".rearmed", "steam.env")) as f:
            self.assertIn("RS_STEAM_LANGUAGE=german", f.read())  # Steam's own library's appmanifest
        # refresh: the Mac game's DLC folder gains a PC archive
        write(os.path.join(self.src, "dlc", "more_p.psarc"), b"more")
        gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertEqual(self.read("dlc/more_p.psarc"), b"more")

    def test_the_song_folder_is_there_without_dlc(self):
        # the Windows game's folder has no dlc, and this account no DLC: the folder the installers name is made
        depot = self.lp_game()
        shutil.rmtree(os.path.join(depot, "dlc"))
        self.copier("learn-play", depot).run()
        self.assertEqual(os.listdir(os.path.join(self.dest, "dlc")), [])
        self.assertNotIn("dlc", " ".join(self.manifest()["files"]))
        # a song put in it by hand stays, and the folder with it, whatever a refresh removes
        write(os.path.join(self.dest, "dlc", "mine_p.psarc"), b"put in the copy by hand")
        gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertEqual(self.read("dlc/mine_p.psarc"), b"put in the copy by hand")

    def test_the_song_folder_stays_when_the_last_dlc_goes(self):
        depot = self.lp_game()
        self.copier("learn-play", depot).run()
        self.assertEqual(self.read("dlc/own_p.psarc"), b"own pc")
        for n in os.listdir(os.path.join(depot, "dlc")):  # (the folder stays: one that is away removes nothing)
            os.unlink(os.path.join(depot, "dlc", n))
        gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertEqual(os.listdir(os.path.join(self.dest, "dlc")), [])


def ticket(account, licenses, app=221680):
    """An app ownership ticket as localconfig.vdf keeps it (hex)."""
    body = struct.pack("<IQIIIIII", 4, 76561197960265728 + account, app, 0, 0, 0, 0, 0)
    body += struct.pack("<H", len(licenses)) + b"".join(struct.pack("<I", p) for p in licenses) + b"\0\0"
    return (struct.pack("<I", len(body) + 4) + body).hex()


def packageinfo(packages, apps=None):
    """A binary appcache/packageinfo.vdf (v40) with {package id: [depot ids]} and, in APPS, {package id: [AppIDs]}
    (else the game's)."""
    out = struct.pack("<II", 0x06565528, 1)
    for pid, depots in packages.items():
        kv = b"\0" + str(pid).encode() + b"\0" + b"\2packageid\0" + struct.pack("<i", pid)
        kv += b"\0appids\0" + b"".join(b"\2%d\0" % i + struct.pack("<i", a)
                                       for i, a in enumerate((apps or {}).get(pid, [221680]))) + b"\x08"
        kv += b"\0depotids\0" + b"".join(b"\2%d\0" % i + struct.pack("<i", d) for i, d in enumerate(depots))
        kv += b"\x08\x08\x08"
        out += struct.pack("<I", pid) + b"\0" * 20 + struct.pack("<I", 1) + b"\0" * 8 + kv
    return out + struct.pack("<I", 0xFFFFFFFF)


class TitleLogo(Base):
    """static.psarc in the copy: a link to the original, or to the title logo (the launcher, the Learn & Play app)."""

    def link(self):
        return os.readlink(os.path.join(self.dest, "static.psarc"))

    def logo(self):
        """A title logo made in the copy, in use, as a Learn & Play build and start leave it."""
        write(os.path.join(self.dest, "static.psarc.rearmed"), b"tagged")
        os.unlink(os.path.join(self.dest, "static.psarc"))
        os.symlink("static.psarc.rearmed", os.path.join(self.dest, "static.psarc"))

    def test_both_editions_link_the_original(self):
        self.mac_game()
        self.copier().run()
        self.assertEqual(self.link(), "static.psarc.original")
        self.assertEqual(self.read("static.psarc"), b"static.psarc")
        shutil.rmtree(self.dest)
        self.copier("learn-play", self.lp_game()).run()
        self.assertEqual(self.link(), "static.psarc.original")
        self.assertEqual(self.read("static.psarc"), b"static.psarc")
        self.assertEqual(gamefiles.check(self.dest)[0], True)

    def test_copy_from_before_the_link(self):
        depot = self.lp_game()
        self.copier("learn-play", depot).run()
        m = self.manifest()  # as an earlier version left it: the file itself, under its own name
        m["files"]["static.psarc"] = m["files"].pop("static.psarc.original")
        with open(os.path.join(self.dest, ".rearmed", "manifest.json"), "w") as f:
            json.dump(m, f)
        os.unlink(os.path.join(self.dest, "static.psarc"))
        os.rename(os.path.join(self.dest, "static.psarc.original"), os.path.join(self.dest, "static.psarc"))
        self.copier("learn-play", depot).run()
        self.assertEqual(self.link(), "static.psarc.original")
        self.assertEqual(self.read("static.psarc.original"), b"static.psarc")
        self.assertNotIn("static.psarc", self.manifest()["files"])

    def test_refresh_keeps_the_logo_and_the_choice(self):
        depot = self.lp_game()
        self.copier("learn-play", depot).run()
        self.logo()
        self.copier("learn-play", depot).run()
        self.assertEqual(self.link(), "static.psarc.rearmed")
        self.assertEqual(self.read("static.psarc"), b"tagged")

    def test_new_static_psarc_drops_the_logo_made_from_the_old_one(self):
        depot = self.lp_game()
        self.copier("learn-play", depot).run()
        self.logo()
        write(os.path.join(depot, "static.psarc"), b"updated")
        self.copier("learn-play", depot).run()
        self.assertFalse(os.path.lexists(os.path.join(self.dest, "static.psarc.rearmed")))
        self.assertEqual(self.link(), "static.psarc.original")
        self.assertEqual(self.read("static.psarc"), b"updated")

    def test_a_logo_in_the_game_folder_is_left_there(self):
        # Earlier Mac builds wrote one to Steam's folder: it is not the copy's business now.
        self.mac_game()
        write(os.path.join(self.src, "static.psarc.rearmed"), b"old logo")
        self.copier().run()
        self.assertFalse(os.path.exists(os.path.join(self.dest, "static.psarc.rearmed")))
        self.assertEqual(self.link(), "static.psarc.original")

    def test_a_logo_an_earlier_version_copied_stays_until_the_game_changes(self):
        self.mac_game()
        self.copier().run()
        write(os.path.join(self.dest, "static.psarc.rearmed"), b"tagged")
        path = os.path.join(self.dest, ".rearmed", "manifest.json")
        m = gamefiles.read_json(path)
        m["files"]["static.psarc.rearmed"] = {"size": 6, "mtime_ns": 1, "src": "x"}
        gamefiles.write_json(path, m)
        self.copier().run()
        self.assertEqual(self.read("static.psarc.rearmed"), b"tagged")
        write(os.path.join(self.src, "static.psarc"), b"updated")
        self.copier().run()
        self.assertFalse(os.path.exists(os.path.join(self.dest, "static.psarc.rearmed")))


class Account(Base):
    MAC, LP = 11111111, 22222222

    def steam_setup(self, last_owner=None, lp_owner=True):
        self.mac_game()
        text = MANIFEST if not last_owner else MANIFEST.replace(
            '"installdir"', '"LastOwner"\t\t"%d"\n\t"installdir"' % (76561197960265728 + last_owner))
        write(os.path.join(self.lib, "appmanifest_221680.acf"), text.encode())
        write(os.path.join(self.steam, "appcache", "packageinfo.vdf"),
              packageinfo({29700: [221681, 221682], 1182935: [221683], 555: [1]}))
        for acct, lic, play in ((self.MAC, [29700], 106524), (self.LP, [1182935] if lp_owner else [555], 29)):
            write(os.path.join(self.steam, "userdata", str(acct), "config", "localconfig.vdf"), (
                '"UserLocalConfigStore"\n{\n\t"apptickets"\n\t{\n\t\t"221680"\t\t"%s"\n\t}\n'
                '\t"Software" { "Valve" { "Steam" { "apps" { "221680" {\n\t\t"cloud" { "x" "1" }\n'
                '\t\t"Playtime"\t\t"%d"\n\t} } } } }\n}\n' % (ticket(acct, lic), play)).encode())

    def env_id(self):
        with open(os.path.join(self.dest, ".rearmed", "steam.env")) as f:
            m = [l for l in f.read().splitlines() if l.startswith("RS_STEAM_ID=")]
        return int(m[0].split("=")[1]) - 76561197960265728 if m else None

    def test_parsers(self):
        self.steam_setup()
        self.assertEqual(gamefiles.ticket_licenses(ticket(self.MAC, [29700, 7])), {29700, 7})
        self.assertEqual(gamefiles.ticket_licenses(ticket(self.MAC, [1], app=1)), set())
        self.assertEqual(gamefiles.ticket_licenses("zz"), set())
        pk = gamefiles.package_depots(os.path.join(self.steam, "appcache", "packageinfo.vdf"))
        self.assertEqual(pk[29700], {221681, 221682})
        self.assertEqual(pk[1182935], {221683})
        self.assertEqual(gamefiles.steam_accounts(self.steam),
                         {self.MAC: ({29700}, 106524), self.LP: ({1182935}, 29)})
        self.assertEqual(gamefiles.edition_depots("mac", gamefiles.find_appmanifest(self.src, self.steam)),
                         {221682})
        self.assertEqual(gamefiles.account_of("76561198000000000"), 39734272)
        self.assertEqual(gamefiles.account_of(42), 42)
        self.assertIsNone(gamefiles.account_of("x"))

    def test_each_edition_its_license_owner(self):
        # Steam last updated the game while the Learn & Play account was logged in: LastOwner is that one
        self.steam_setup(last_owner=self.LP)
        am = gamefiles.find_appmanifest(self.src, self.steam)
        self.assertEqual(gamefiles.steam_account("mac", self.steam, am)[0], self.MAC)
        self.assertEqual(gamefiles.steam_account("learn-play", self.steam, am)[0], self.LP)
        self.copier().run()
        self.assertEqual(self.env_id(), self.MAC)
        self.dest = os.path.join(self.tmp, "lp", "game")
        self.copier("learn-play", self.lp_game(), dlc_from=[os.path.join(self.src, "dlc")]).run()
        self.assertEqual(self.env_id(), self.LP)

    def test_override_and_refresh(self):
        self.steam_setup()
        os.environ["RS_STEAM_ID"] = str(76561197960265728 + self.LP)
        self.copier().run()
        self.assertEqual(self.env_id(), self.LP)
        del os.environ["RS_STEAM_ID"]
        gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertEqual(self.env_id(), self.MAC)  # the license decides again

    def test_no_clear_owner(self):
        # no account has the Learn & Play license: LastOwner, else the longest player; an earlier choice stays
        self.steam_setup(last_owner=self.LP, lp_owner=False)
        am = gamefiles.find_appmanifest(self.src, self.steam)
        self.assertEqual(gamefiles.steam_account("learn-play", self.steam, am),
                         (self.LP, "the appmanifest's LastOwner"))
        self.steam_setup(lp_owner=False)
        self.assertEqual(gamefiles.steam_account("learn-play", self.steam, am)[0], self.MAC)
        os.environ["RS_STEAM_ID"] = str(self.LP)
        self.copier().run()
        del os.environ["RS_STEAM_ID"]
        # without Steam's package list no license decides: the guess (the longest player) keeps the earlier choice
        os.unlink(os.path.join(self.steam, "appcache", "packageinfo.vdf"))
        self.assertEqual(gamefiles.steam_account("mac", self.steam, am)[0], self.MAC)
        gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertEqual(self.env_id(), self.LP)

    def test_no_steam_accounts(self):
        self.mac_game()
        self.copier().run()
        self.assertIsNone(self.env_id())

    def test_login_user_when_nothing_else_says(self):
        # Steam on Linux: no ticket, no appmanifest; the account Steam last signed in, as the Steam layer plays as
        self.mac_game()
        config = os.path.join(self.steam, "config")
        os.makedirs(config, exist_ok=True)
        with open(os.path.join(config, "loginusers.vdf"), "w") as f:
            f.write('"users"\n{\n\t"76561197960265738"\n\t{\n\t\t"AccountName"\t\t"a"\n\t\t"MostRecent"\t\t"0"\n\t}\n'
                    '\t"76561197960265748"\n\t{\n\t\t"AccountName"\t\t"b"\n\t\t"MostRecent"\t\t"1"\n\t}\n}\n')
        self.assertEqual(gamefiles.login_user(self.steam), 20)
        self.assertEqual(gamefiles.steam_account("mac", self.steam, None), (20, gamefiles.HOW_LOGIN))
        self.copier().run()
        self.assertEqual(self.env_id(), 20)


FRENCH = MANIFEST.replace('"german"', '"french"').replace('"258341" {', '"999999" { "dlcappid" "999999" } "258341" {')


class ExternalDrive(Base):
    """A Steam library on another drive: the copy goes onto that drive (clones), the edition's path is a link to
    it. The volumes are made up: <tmp>/Volumes/Ext counts as a volume of its own (an injected device id), so
    gamefiles takes it for an external drive; the files are still on the scratch folder's APFS volume, so the
    clones are real."""

    def setUp(self):
        super().setUp()
        self.volumes = os.path.join(os.path.realpath(self.tmp), "Volumes")
        self.ext = os.path.join(self.volumes, "Ext")
        self.ext_lib = os.path.join(self.ext, "SteamLibrary")
        self.src = os.path.join(self.ext_lib, "steamapps", "common", "Rocksmith2014")
        self.mac_game()  # the game, its dlc/ and an appmanifest next to it (german)
        # Steam's own library (on the startup disk) has another appmanifest: the library's must win
        write(os.path.join(self.lib, "appmanifest_221680.acf"), MANIFEST.encode())
        write(os.path.join(self.ext_lib, "steamapps", "appmanifest_221680.acf"), FRENCH.encode())
        p = mock.patch.object(gamefiles, "VOLUMES", self.volumes)
        p.start()
        self.addCleanup(p.stop)

    def device(self, path):
        rp = os.path.realpath(path)
        if rp == self.ext or rp.startswith(self.ext + os.sep):
            return -1  # "another volume"
        return os.stat(path).st_dev

    def placement(self, *a, **kw):
        return gamefiles.place(*a, device=self.device, **kw)

    def copier(self, edition="mac", source=None, **kw):
        kw.setdefault("placement", self.placement)
        return super().copier(edition, source, **kw)

    def mounted(self, connected):
        p = mock.patch.object(gamefiles, "mounted", lambda name: connected)
        p.start()
        self.addCleanup(p.stop)

    def test_external_library_end_to_end(self):
        os.makedirs(self.dest)  # install.sh made the empty folder before: still a new copy
        self.copier().run()
        target = os.path.join(self.ext, "RS Re-ARMed", "game")
        self.assertTrue(os.path.islink(self.dest))
        self.assertEqual(os.readlink(self.dest), target)
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertEqual(self.read("dlc/cdlc/Custom_m.psarc"), b"custom mac")
        self.assertTrue(os.path.isfile(os.path.join(target, ".rearmed", "manifest.json")))
        self.assertEqual(gamefiles.read_json(os.path.join(target, ".rearmed", "link.json"))["link"], self.dest)
        # PR #2: the appmanifest next to the source library, not Steam's own
        with open(os.path.join(self.dest, ".rearmed", "steam.env")) as f:
            env = f.read()
        self.assertIn("RS_STEAM_DLC=248750,258341,999999\n", env)
        self.assertIn("RS_STEAM_LANGUAGE=french\n", env)
        self.assertEqual(gamefiles.find_appmanifest(self.src, self.steam),
                         os.path.join(self.ext_lib, "steamapps", "appmanifest_221680.acf"))
        # a refresh keeps the place
        write(os.path.join(self.src, "dlc", "new_m.psarc"), b"new")
        gamefiles.refresh(self.dest, progress=quiet(), is_running=lambda e: False)
        self.assertEqual(os.readlink(self.dest), target)
        self.assertEqual(self.read("dlc/new_m.psarc"), b"new")
        # the Learn & Play copy: next to it, with the PC DLC from the external library's dlc folder
        depot = self.lp_game(os.path.join(self.ext, "depot"))
        lp_dest = os.path.join(self.tmp, "home", "learn-play", "game")
        Copier("learn-play", depot, lp_dest, [os.path.join(self.src, "dlc")], self.steam, quiet(),
               is_running=lambda e: False, placement=self.placement).run()
        self.assertEqual(os.readlink(lp_dest), os.path.join(self.ext, "RS Re-ARMed", "learn-play", "game"))
        self.assertTrue(gamefiles.check(lp_dest)[0])
        with open(os.path.join(lp_dest, "dlc", "song_p.psarc"), "rb") as f:
            self.assertEqual(f.read(), b"pc song")

    def test_no_clones_there_real_copy_at_home(self):
        self.copier(clone=no_clone).run()
        self.assertFalse(os.path.islink(self.dest))
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertFalse(os.path.exists(os.path.join(self.ext, "RS Re-ARMed")))

    def test_top_of_the_volume_not_writable(self):
        os.chmod(self.ext, 0o555)
        self.addCleanup(os.chmod, self.ext, 0o755)
        self.copier().run()
        self.assertEqual(os.readlink(self.dest), os.path.join(self.ext_lib, "RS Re-ARMed", "game"))

    def test_existing_copy_at_home_stays(self):
        self.copier(placement=None).run()  # an install from before
        self.copier().run()
        self.assertFalse(os.path.islink(self.dest))
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertFalse(os.path.exists(os.path.join(self.ext, "RS Re-ARMed")))

    def test_drive_not_connected(self):
        self.copier().run()
        away = self.ext + "-unmounted"
        os.rename(self.ext, away)
        self.mounted(False)
        ok, msg = gamefiles.check(self.dest)
        self.assertFalse(ok)
        self.assertIn("The drive with the game files (Ext) isn't connected", msg)
        for run in (lambda: gamefiles.refresh(self.dest, quiet(), is_running=lambda e: False),
                    lambda: self.copier().run(), lambda: self.copier(placement=None).run()):
            with self.assertRaises(Failure) as e:
                run()
            self.assertIn("isn't connected", str(e.exception))
        self.assertTrue(os.path.islink(self.dest))  # left as it is
        os.rename(away, self.ext)
        self.assertTrue(gamefiles.check(self.dest)[0])

    def test_copy_on_the_drive_gone(self):
        self.copier().run()
        shutil.rmtree(os.path.join(self.ext, "RS Re-ARMed"))
        self.mounted(True)
        ok, msg = gamefiles.check(self.dest)
        self.assertFalse(ok)
        self.assertIn("are gone", msg)
        self.copier().run()  # an install again: a new copy there
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertEqual(os.readlink(self.dest), os.path.join(self.ext, "RS Re-ARMed", "game"))

    def test_second_install_gets_its_own(self):
        self.copier().run()
        other = os.path.join(self.tmp, "home2", "game")
        Copier("mac", self.src, other, steam=self.steam, progress=quiet(), is_running=lambda e: False,
               placement=self.placement).run()
        self.assertEqual(os.readlink(other), os.path.join(self.ext, "RS Re-ARMed", "game 2"))
        self.assertEqual(os.readlink(self.dest), os.path.join(self.ext, "RS Re-ARMed", "game"))
        # the first install's folder deleted, the copy left: a new install takes it over
        os.unlink(self.dest)
        third = os.path.join(self.tmp, "home3", "game")
        Copier("mac", self.src, third, steam=self.steam, progress=quiet(), is_running=lambda e: False,
               placement=self.placement).run()
        self.assertEqual(os.readlink(third), os.path.join(self.ext, "RS Re-ARMed", "game"))

    def test_override(self):
        os.environ["RS_GAME_COPY_DIR"] = os.path.join(self.tmp, "chosen")
        self.copier().run()
        self.assertEqual(os.readlink(self.dest), os.path.join(self.tmp, "chosen", "game"))
        self.assertTrue(gamefiles.check(self.dest)[0])

    def test_override_home(self):
        os.environ["RS_GAME_COPY_DIR"] = "home"
        self.copier().run()
        self.assertFalse(os.path.islink(self.dest))

    def extras(self, top):
        """What a copy has that the game folder doesn't: a note of its own, the title logo, the built program."""
        write(os.path.join(top, ".rearmed", "toc-key"), b"a note the copy keeps")
        write(os.path.join(top, "static.psarc.rearmed"), b"logo")
        exe = write(os.path.join(top, "Rocksmith2014.app", "Contents", "MacOS", "Rocksmith2014"), b"native")
        os.chmod(exe, 0o755)
        os.symlink("MacOS", os.path.join(top, "Rocksmith2014.app", "Contents", "Current"))
        os.makedirs(os.path.join(top, "Tmp", "empty"))

    def assert_extras(self):
        self.assertEqual(self.read(".rearmed/toc-key"), b"a note the copy keeps")
        self.assertEqual(self.read("static.psarc.rearmed"), b"logo")
        exe = os.path.join(self.dest, "Rocksmith2014.app", "Contents", "MacOS", "Rocksmith2014")
        self.assertEqual(self.read("Rocksmith2014.app/Contents/MacOS/Rocksmith2014"), b"native")
        self.assertTrue(os.access(exe, os.X_OK))
        self.assertEqual(os.readlink(os.path.join(self.dest, "Rocksmith2014.app", "Contents", "Current")), "MacOS")
        self.assertTrue(os.path.isdir(os.path.join(self.dest, "Tmp", "empty")))
        self.assertEqual(self.read("dlc/cdlc/Custom_m.psarc"), b"custom mac")
        self.assertTrue(gamefiles.check(self.dest)[0])

    def test_move_home(self):
        self.copier().run()
        target = os.path.join(self.ext, "RS Re-ARMed", "game")
        self.extras(target)
        os.environ["RS_GAME_COPY_DIR"] = "home"
        out = io.StringIO()
        self.copier(clone=no_clone, progress=gamefiles.Progress(lines=True, stream=out)).run()
        self.assertFalse(os.path.islink(self.dest))
        self.assert_extras()
        self.assertFalse(os.path.exists(os.path.join(self.dest, ".rearmed", "link.json")))
        self.assertFalse(os.path.exists(os.path.join(self.ext, "RS Re-ARMed")))  # the old copy and its folder
        self.assertFalse(os.path.lexists(self.dest + ".moving"))
        self.assertIn("the game starts without that drive", out.getvalue())
        self.assertIn("unchanged", out.getvalue())  # the sync after it finds every file in place
        self.assertNotIn(" copied (", out.getvalue())
        self.copier().run()  # and again: nothing to move
        self.assertFalse(os.path.islink(self.dest))

    def test_move_home_no_room(self):
        self.copier().run()
        os.environ["RS_GAME_COPY_DIR"] = "home"
        with self.assertRaises(Failure) as e:
            self.copier(clone=no_clone, free=lambda p: 0).run()
        self.assertIn("not enough free space to move", str(e.exception))
        self.assertTrue(os.path.islink(self.dest))  # as it was, and it still works
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertFalse(os.path.lexists(self.dest + ".moving"))

    def test_move_home_stopped_then_again(self):
        self.copier().run()
        write(os.path.join(self.dest + ".moving", "half"), b"x")  # a stopped move's
        os.environ["RS_GAME_COPY_DIR"] = "home"
        self.copier().run()
        self.assertFalse(os.path.islink(self.dest))
        self.assertFalse(os.path.exists(os.path.join(self.dest, "half")))
        self.assertTrue(gamefiles.check(self.dest)[0])

    def test_move_home_drive_not_connected(self):
        self.copier().run()
        away = self.ext + "-unmounted"
        os.rename(self.ext, away)
        self.mounted(False)
        os.environ["RS_GAME_COPY_DIR"] = "home"
        with self.assertRaises(Failure) as e:
            gamefiles.refresh(self.dest, quiet(), is_running=lambda e: False)
        self.assertIn("isn't connected", str(e.exception))
        self.assertTrue(os.path.islink(self.dest))

    def test_move_home_other_installs_copy_is_left(self):
        self.copier().run()
        target = os.path.join(self.ext, "RS Re-ARMed", "game")
        gamefiles.write_json(os.path.join(target, ".rearmed", "link.json"), {"format": 1, "link": "/elsewhere/game"})
        os.environ["RS_GAME_COPY_DIR"] = "home"
        self.copier().run()
        self.assertFalse(os.path.islink(self.dest))
        self.assertTrue(os.path.isdir(target))

    def test_move_home_leaves_a_copy_that_does_not_record_this_install(self):
        self.copier().run()
        target = os.path.join(self.ext, "RS Re-ARMed", "game")
        os.unlink(os.path.join(target, ".rearmed", "link.json"))  # as another install's own copy, linked to
        os.environ["RS_GAME_COPY_DIR"] = "home"
        out = io.StringIO()
        self.copier(progress=gamefiles.Progress(lines=True, stream=out)).run()
        self.assertFalse(os.path.islink(self.dest))
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertTrue(gamefiles.check(target)[0])  # not this install's to remove
        self.assertIn("is left there (it is not recorded as this install's)", out.getvalue())

    def test_move_home_of_a_folder_that_is_no_copy(self):
        other = os.path.join(self.ext, "mine")
        write(os.path.join(other, "notes.txt"), b"mine")
        os.makedirs(os.path.dirname(self.dest), exist_ok=True)
        os.symlink(other, self.dest)
        said = []
        self.assertIsNone(self.placement("mac", self.src, self.dest, env={"RS_GAME_COPY_DIR": "home"},
                                         say=said.append))
        self.assertEqual(os.readlink(self.dest), other)
        self.assertEqual(os.listdir(other), ["notes.txt"])
        self.assertIn("not a finished copy", said[0])

    def test_move_home_stopped_between_its_last_steps(self):
        self.copier().run()
        target = os.path.join(self.ext, "RS Re-ARMed", "game")
        shutil.copytree(target, self.dest + ".moving", symlinks=True)  # whole, and then the link went
        os.unlink(self.dest)
        os.environ["RS_GAME_COPY_DIR"] = "home"
        self.copier().run()
        self.assertFalse(os.path.islink(self.dest))
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertFalse(os.path.exists(os.path.join(self.dest, ".rearmed", "link.json")))
        self.assertFalse(os.path.lexists(self.dest + ".moving"))

    def test_a_stopped_moves_part_goes_when_the_other_place_is_chosen(self):
        self.copier().run()
        write(os.path.join(self.dest + ".moving", "half"), b"x")
        os.environ["RS_GAME_COPY_DIR"] = "drive"
        self.copier().run()
        self.assertTrue(os.path.islink(self.dest))
        self.assertFalse(os.path.lexists(self.dest + ".moving"))

    def test_move_home_with_steams_download_gone(self):
        depot = self.lp_game(os.path.join(self.ext, "depot"))
        lp_dest = os.path.join(self.tmp, "home", "learn-play", "game")
        Copier("learn-play", depot, lp_dest, [], self.steam, quiet(), is_running=lambda e: False,
               placement=self.placement).run()
        target = os.path.join(self.ext, "RS Re-ARMed", "learn-play", "game")
        self.assertEqual(os.readlink(lp_dest), target)
        shutil.rmtree(depot)  # Steam cleared its download
        os.environ["RS_GAME_COPY_DIR"] = "home"
        gamefiles.refresh(lp_dest, quiet(), is_running=lambda e: False, placement=self.placement, clone=no_clone)
        self.assertFalse(os.path.islink(lp_dest))
        self.assertTrue(gamefiles.check(lp_dest)[0])
        self.assertFalse(os.path.exists(target))
        # and the other way needs the game folder: said, and the copy stays
        os.environ["RS_GAME_COPY_DIR"] = "drive"
        out = io.StringIO()
        gamefiles.refresh(lp_dest, gamefiles.Progress(lines=True, stream=out), is_running=lambda e: False,
                          placement=self.placement)
        self.assertFalse(os.path.islink(lp_dest))
        self.assertIn("needs the game folder", out.getvalue())

    def test_move_to_drive_leaves_an_earlier_copy(self):
        self.copier(placement=None).run()
        if not self._clones_here():
            self.skipTest("no clones on this volume")
        earlier = os.path.join(self.ext, "RS Re-ARMed", "game")  # this install's, from before: nothing leads to it
        os.makedirs(os.path.join(earlier, ".rearmed"))
        gamefiles.write_json(os.path.join(earlier, ".rearmed", "link.json"), {"format": 1, "link": self.dest})
        write(os.path.join(earlier, "dlc", "mine_m.psarc"), b"put there by hand")
        os.environ["RS_GAME_COPY_DIR"] = "drive"
        out = io.StringIO()
        self.copier(progress=gamefiles.Progress(lines=True, stream=out)).run()
        self.assertEqual(os.readlink(self.dest), earlier + " 2")
        self.assertTrue(gamefiles.check(self.dest)[0])
        with open(os.path.join(earlier, "dlc", "mine_m.psarc"), "rb") as f:
            self.assertEqual(f.read(), b"put there by hand")
        self.assertIn("An earlier copy of the game files in %s is left as it is" % earlier, out.getvalue())

    def test_a_copy_whose_link_cannot_be_looked_at_is_anothers(self):
        t = os.path.join(self.ext, "RS Re-ARMed", "game")
        os.makedirs(os.path.join(t, ".rearmed"))
        gamefiles.write_json(os.path.join(t, ".rearmed", "link.json"), {"format": 1, "link": "/Users/other/game"})
        write(os.path.join(t, "songs.psarc"), b"theirs")
        real = os.lstat

        def lstat(path, *a, **kw):
            if path == "/Users/other/game":
                raise PermissionError(13, "Permission denied", path)
            return real(path, *a, **kw)
        with mock.patch.object(gamefiles.os, "lstat", lstat):
            self.assertEqual(gamefiles._free_name(t, self.dest), t + " 2")
        self.assertEqual(gamefiles._free_name(t, self.dest), t)  # not there at all: its install is gone

    def test_move_to_drive(self):
        self.copier(placement=None).run()  # a real copy at home
        self.extras(self.dest)
        if not self._clones_here():
            self.skipTest("no clones on this volume")
        os.environ["RS_GAME_COPY_DIR"] = "drive"
        out = io.StringIO()
        self.copier(progress=gamefiles.Progress(lines=True, stream=out)).run()
        target = os.path.join(self.ext, "RS Re-ARMed", "game")
        self.assertEqual(os.readlink(self.dest), target)
        self.assert_extras()
        self.assertEqual(gamefiles.read_json(os.path.join(target, ".rearmed", "link.json"))["link"], self.dest)
        self.assertFalse(os.path.lexists(self.dest + ".moved"))
        self.assertFalse(os.path.lexists(target + ".moving"))
        self.assertIn("the game needs that drive connected", out.getvalue())
        self.copier().run()  # and again: it stays
        self.assertEqual(os.readlink(self.dest), target)
        os.environ["RS_GAME_COPY_DIR"] = "home"  # and back
        self.copier().run()
        self.assertFalse(os.path.islink(self.dest))
        self.assert_extras()

    def test_move_to_drive_that_cannot_clone(self):
        self.copier(placement=None).run()
        os.environ["RS_GAME_COPY_DIR"] = "drive"
        self.copier(clone=no_clone).run()
        self.assertFalse(os.path.islink(self.dest))
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertFalse(os.path.exists(os.path.join(self.ext, "RS Re-ARMed")))

    def test_move_to_drive_stopped_at_the_swap(self):
        self.copier(placement=None).run()
        os.rename(self.dest, self.dest + ".moved")  # stopped before the link was made
        os.environ["RS_GAME_COPY_DIR"] = "drive"
        self.copier().run()
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertFalse(os.path.lexists(self.dest + ".moved"))

    def test_drive_is_the_default_for_a_new_copy(self):
        os.environ["RS_GAME_COPY_DIR"] = "drive"
        self.copier().run()
        self.assertEqual(os.readlink(self.dest), os.path.join(self.ext, "RS Re-ARMed", "game"))

    def test_same_volume_no_link(self):
        src = os.path.join(self.tmp, "Steam", "steamapps", "common", "Rocksmith2014")
        shutil.copytree(self.src, src)
        self.copier(source=src).run()
        self.assertFalse(os.path.islink(self.dest))


HDIUTIL = "/usr/bin/hdiutil"
# What hdiutil says when the disk system is busy for a moment (another image coming or going, a scan of a new
# image): worth another try, where any other failure is not.
HDIUTIL_BUSY = ("resource busy", "resource temporarily unavailable")


def hdiutil(*args, deadline=60):
    """Runs hdiutil ARGS, again while it fails as busy, for up to DEADLINE seconds: (exit status, its stderr)."""
    end = time.monotonic() + deadline
    while True:
        r = subprocess.run((HDIUTIL,) + args, capture_output=True)
        err = r.stderr.decode(errors="replace").strip()
        if not r.returncode or time.monotonic() >= end or not any(b in err.lower() for b in HDIUTIL_BUSY):
            return r.returncode, err
        time.sleep(1)


def mounted(path, deadline=60):
    """Whether PATH is a mount point within DEADLINE seconds."""
    end = time.monotonic() + deadline
    while not os.path.ismount(path):
        if time.monotonic() >= end:
            return False
        time.sleep(0.1)
    return True


class DiskImage(Base):
    """The same with a real APFS volume: a small sparse disk image attached under the scratch folder (no
    privileges needed; skipped where hdiutil cannot). HFS+ (no clones): a real copy at home."""
    FS = "APFS"

    def setUp(self):
        super().setUp()
        if sys.platform != "darwin" or not os.path.exists(HDIUTIL):
            self.skipTest("no hdiutil")
        img = os.path.join(self.tmp, "ext.sparseimage")
        self.mnt = os.path.join(self.tmp, "mnt")
        os.makedirs(self.mnt)
        code, err = hdiutil("create", "-quiet", "-ov", "-size", "64m", "-fs", self.FS, "-type", "SPARSE",
                            "-volname", "RSReARMedTest", img)
        if code:
            self.skipTest("hdiutil create: %s" % err)
        code, err = hdiutil("attach", "-quiet", "-nobrowse", "-noautoopen", "-owners", "on", "-mountpoint",
                            self.mnt, img)
        if code:
            self.skipTest("hdiutil attach: %s" % err)
        self.addCleanup(hdiutil, "detach", "-quiet", "-force", self.mnt)
        # hdiutil can be done before the volume is on the mount point: a file written meanwhile goes into the
        # folder under it, and is hidden once the volume is there.
        if not mounted(self.mnt):
            self.fail("hdiutil attach: the volume did not arrive at %s" % self.mnt)
        self.dev = os.stat(self.mnt).st_dev
        self.lib = os.path.join(self.mnt, "SteamLibrary", "steamapps")
        self.src = os.path.join(self.lib, "common", "Rocksmith2014")

    def mac_game(self):
        super().mac_game()
        for m in gamefiles.MARKERS["mac"]:  # on the image, under a mount that stayed
            self.assertEqual(os.stat(os.path.join(self.src, m)).st_dev, self.dev, m)
        self.assertEqual(os.stat(self.mnt).st_dev, self.dev)

    def test_copy_on_the_image(self):
        self.mac_game()
        before = gamefiles.free_bytes(self.mnt)
        write(os.path.join(self.src, "big.psarc"), b"\0" * (8 << 20))
        self.copier().run()  # the real place(): real devices and clonefile
        target = os.path.join(os.path.realpath(self.mnt), "RS Re-ARMed", "game")
        self.assertEqual(os.readlink(self.dest), target)
        self.assertTrue(gamefiles.check(self.dest)[0])
        # clones: the 8 MB file takes no second 8 MB
        self.assertGreater(gamefiles.free_bytes(self.mnt), before - (12 << 20))
        self.assertEqual(os.path.getsize(os.path.join(self.dest, "big.psarc")), 8 << 20)

    def test_move_home_and_back(self):
        """Real volumes: home is a real copy read from the image, and back on the image it is clones again."""
        self.mac_game()
        write(os.path.join(self.src, "big.psarc"), b"\1" * (8 << 20))
        self.copier().run()
        target = os.path.join(os.path.realpath(self.mnt), "RS Re-ARMed", "game")
        write(os.path.join(target, "static.psarc.rearmed"), b"logo")
        os.environ["RS_GAME_COPY_DIR"] = "home"
        self.copier().run()
        self.assertFalse(os.path.islink(self.dest))
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertEqual(self.read("big.psarc"), b"\1" * (8 << 20))
        self.assertEqual(self.read("static.psarc.rearmed"), b"logo")
        self.assertFalse(os.path.exists(os.path.join(self.mnt, "RS Re-ARMed")))
        before = gamefiles.free_bytes(self.mnt)
        os.environ["RS_GAME_COPY_DIR"] = "drive"
        self.copier(free=lambda p: 1 << 40).run()  # the image is smaller than the margin kept free
        self.assertEqual(os.readlink(self.dest), target)
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertEqual(self.read("static.psarc.rearmed"), b"logo")
        self.assertGreater(gamefiles.free_bytes(self.mnt), before - (4 << 20))  # clones of the game folder's files
        self.assertFalse(os.path.lexists(self.dest + ".moved"))


class DiskImageHFS(DiskImage):
    FS = "HFS+"

    def test_copy_on_the_image(self):
        self.mac_game()
        self.copier().run()
        self.assertFalse(os.path.islink(self.dest))
        self.assertTrue(gamefiles.check(self.dest)[0])
        self.assertFalse(os.path.exists(os.path.join(self.mnt, "RS Re-ARMed")))
        self.assertEqual(self.read("dlc/cdlc/Custom_m.psarc"), b"custom mac")

    def test_move_home_and_back(self):
        self.mac_game()
        self.copier().run()
        os.environ["RS_GAME_COPY_DIR"] = "drive"  # no clones there: the copy stays at home
        self.copier().run()
        self.assertFalse(os.path.islink(self.dest))
        self.assertTrue(gamefiles.check(self.dest)[0])


class DiskImageSetUp(unittest.TestCase):
    """The disk image tests' hdiutil and mount wait, with neither run (anywhere)."""

    def run_hdiutil(self, results, clock=None):
        runs = [subprocess.CompletedProcess([], code, b"", err.encode()) for code, err in results]
        with mock.patch.object(subprocess, "run", side_effect=runs) as run, \
                mock.patch.object(time, "sleep"), \
                mock.patch.object(time, "monotonic", side_effect=clock or (lambda: 0)):
            got = hdiutil("detach", "x")
        return got, run.call_count

    def test_busy_is_tried_again(self):
        got = self.run_hdiutil([(16, "hdiutil: detach failed - Resource busy"),
                                (1, "hdiutil: attach failed - Resource temporarily unavailable"), (0, "")])
        self.assertEqual(got, ((0, ""), 3))

    def test_another_failure_is_not(self):
        got = self.run_hdiutil([(1, "hdiutil: attach failed - no mountable file systems"), (0, "")])
        self.assertEqual(got, ((1, "hdiutil: attach failed - no mountable file systems"), 1))

    def test_busy_until_the_deadline(self):
        t = iter([0, 30, 61])
        got = self.run_hdiutil([(16, "Resource busy")] * 3, clock=lambda: next(t))
        self.assertEqual(got, ((16, "Resource busy"), 2))

    def test_the_mount_is_waited_for(self):
        with mock.patch.object(os.path, "ismount", side_effect=[False, False, True]) as m, \
                mock.patch.object(time, "sleep"):
            self.assertTrue(mounted("/x"))
        self.assertEqual(m.call_count, 3)

    def test_a_mount_that_never_comes(self):
        t = iter([0, 1, 59, 61])
        with mock.patch.object(os.path, "ismount", return_value=False), mock.patch.object(time, "sleep"), \
                mock.patch.object(time, "monotonic", side_effect=lambda: next(t)):
            self.assertFalse(mounted("/x"))


class Review(Base):
    """Things a copy must survive."""

    def source(self):
        src = os.path.join(self.tmp, "Rocksmith2014")
        for n in ("static.psarc", "songs.psarc", "metadata"):
            write(os.path.join(src, n), n.encode())
        write(os.path.join(src, "dlc", "song_m.psarc"), b"song")
        return src

    def test_a_cache_the_overlay_cannot_read_does_not_stop_the_copy(self):
        src = self.source()
        write(os.path.join(src, "cache.psarc"), b"PSAR" + b"\xff" * 40)
        dest = os.path.join(self.tmp, "copy")
        with mock.patch.object(gamefiles.cache_overlay, "make", side_effect=IndexError("bad table")):
            Copier("mac", src, dest, progress=quiet(), is_running=lambda e: False).run()
        self.assertEqual(gamefiles.check(dest)[0], True)

    def test_no_room_leaves_the_copy_working(self):
        src = self.source()
        dest = os.path.join(self.tmp, "copy")
        Copier("mac", src, dest, progress=quiet(), is_running=lambda e: False).run()
        write(os.path.join(src, "dlc", "new_m.psarc"), b"x" * 100)
        c = Copier("mac", src, dest, progress=quiet(), is_running=lambda e: False, free=lambda p: 0, clone=no_clone)
        with self.assertRaises(Failure):
            c.run()
        self.assertEqual(gamefiles.check(dest)[0], True)

    def test_songs_of_a_folder_that_is_away_stay(self):
        src = self.source()
        extra = os.path.join(self.tmp, "Mac game dlc")
        write(os.path.join(extra, "other_p.psarc"), b"other")
        write(os.path.join(src, "Rocksmith2014.exe"), b"exe")
        dest = os.path.join(self.tmp, "copy")
        Copier("learn-play", src, dest, [extra], progress=quiet(), is_running=lambda e: False).run()
        kept = os.path.join(dest, "dlc", "other_p.psarc")
        self.assertTrue(os.path.isfile(kept))
        shutil.rmtree(extra)  # a drive taken away, the Mac game uninstalled
        gamefiles.refresh(dest, quiet(), is_running=lambda e: False)
        self.assertTrue(os.path.isfile(kept))
        self.assertEqual(gamefiles.check(dest)[0], True)
        # A new full install, which no longer finds the folder, too; and later refreshes.
        Copier("learn-play", src, dest, [], progress=quiet(), is_running=lambda e: False).run()
        gamefiles.refresh(dest, quiet(), is_running=lambda e: False)
        self.assertTrue(os.path.isfile(kept))

    def test_a_rename_that_only_changes_the_case_keeps_the_file(self):
        src = self.source()
        dest = os.path.join(self.tmp, "copy")
        Copier("mac", src, dest, progress=quiet(), is_running=lambda e: False).run()
        os.rename(os.path.join(src, "dlc", "song_m.psarc"), os.path.join(src, "dlc", "x"))
        os.rename(os.path.join(src, "dlc", "x"), os.path.join(src, "dlc", "Song_m.psarc"))
        gamefiles.refresh(dest, quiet(), is_running=lambda e: False)
        self.assertTrue(os.path.isfile(os.path.join(dest, "dlc", "Song_m.psarc")))

    def test_not_while_steam_changes_the_game(self):
        lib = os.path.join(self.tmp, "lib", "steamapps")
        src = os.path.join(lib, "common", "Rocksmith2014")
        for n in ("static.psarc", "songs.psarc", "metadata"):
            write(os.path.join(src, n), n.encode())
        write(os.path.join(lib, "appmanifest_221680.acf"), b'"AppState" { "StateFlags" "1026" }')
        with self.assertRaises(Failure) as e:
            Copier("mac", src, os.path.join(self.tmp, "copy"), progress=quiet(), is_running=lambda e: False).run()
        self.assertIn("updating", str(e.exception))

    def test_a_refresh_finds_dlc_that_came_after_the_first_copy(self):
        src = self.source()
        write(os.path.join(src, "Rocksmith2014.exe"), b"exe")
        steam = os.path.join(self.tmp, "Steam")
        dest = os.path.join(self.tmp, "copy")
        Copier("learn-play", src, dest, [], steam, progress=quiet(), is_running=lambda e: False).run()
        write(os.path.join(steam, "steamapps", "common", "Rocksmith2014", "dlc", "new_p.psarc"), b"new")
        gamefiles.refresh(dest, quiet(), is_running=lambda e: False)
        self.assertTrue(os.path.isfile(os.path.join(dest, "dlc", "new_p.psarc")))

    def test_new_dlc_reaches_the_copy_after_steam_cleared_its_folder(self):
        src = self.source()
        write(os.path.join(src, "Rocksmith2014.exe"), b"exe")
        extra = os.path.join(self.tmp, "dlc2")
        write(os.path.join(extra, "old_p.psarc"), b"old")
        dest = os.path.join(self.tmp, "copy")
        Copier("learn-play", src, dest, [extra], progress=quiet(), is_running=lambda e: False).run()
        shutil.rmtree(src)
        write(os.path.join(extra, "new_p.psarc"), b"new")
        gamefiles.refresh(dest, quiet(), is_running=lambda e: False)
        for name in ("songs.psarc", "Rocksmith2014.exe", os.path.join("dlc", "new_p.psarc")):
            self.assertTrue(os.path.isfile(os.path.join(dest, name)), name)
        self.assertEqual(gamefiles.check(dest)[0], True)

    def test_a_song_deleted_from_a_folder_that_is_there_goes(self):
        src = self.source()
        dest = os.path.join(self.tmp, "copy")
        Copier("mac", src, dest, progress=quiet(), is_running=lambda e: False).run()
        os.remove(os.path.join(src, "dlc", "song_m.psarc"))
        gamefiles.refresh(dest, quiet(), is_running=lambda e: False)
        self.assertFalse(os.path.exists(os.path.join(dest, "dlc", "song_m.psarc")))

    def test_a_dlc_folder_gone_from_the_game_keeps_its_songs(self):
        src = self.source()
        dest = os.path.join(self.tmp, "copy")
        Copier("mac", src, dest, progress=quiet(), is_running=lambda e: False).run()
        shutil.rmtree(os.path.join(src, "dlc"))
        os.symlink(os.path.join(self.tmp, "gone"), os.path.join(src, "dlc"))  # a disk that is not mounted
        gamefiles.refresh(dest, quiet(), is_running=lambda e: False)
        self.assertTrue(os.path.isfile(os.path.join(dest, "dlc", "song_m.psarc")))


class FakeSteamState:
    """Steam as a test says it is."""

    def __init__(self, st):
        self.st = st
        self.urls = []

    def __call__(self, steam):
        return self.st

    def open(self, url=None):
        self.urls.append(url)


class Clock:
    def __init__(self):
        self.t = 0.0
        self.hooks = []

    def __call__(self):
        return self.t

    def sleep(self, s):
        self.t += s
        while self.hooks and self.hooks[0][0] <= self.t:
            self.hooks.pop(0)[1]()


class SteamSteps(Base):
    """What the installers read from Steam's folder, and the Steam steps' messages."""

    def setUp(self):
        Base.setUp(self)
        self.steam = os.path.join(self.tmp, "Steam")
        self.stream = io.StringIO()
        self.guide = gamefiles.Guide(True, self.stream)

    def codes(self):
        return [line.split("\t")[1] for line in self.stream.getvalue().splitlines()]

    def conn(self, *lines):
        write(os.path.join(self.steam, "logs", "connection_log.txt"), "".join(l + "\n" for l in lines).encode())

    def test_connection_log(self):
        self.assertEqual(gamefiles.steam_connection(self.steam), (None, 0))
        self.conn("[2026-11-04 02:04:21] [Connected, 4, 7] [U:1:42] Logging on [U:1:42]",
                  "[2026-11-04 02:04:21] [Logged On, 4, 7] [U:1:42] RecvMsgClientLogOnResponse() : processing complete",
                  "[2026-11-04 02:04:21] CClientJobGetClientUpdateHosts: cached version not expired")
        self.assertEqual(gamefiles.steam_connection(self.steam), ("Logged On", 42))
        self.conn("[2026-11-03 22:16:49] [Logged On, 4, 7] [U:1:42] LogOff()",
                  "[2026-11-03 22:16:50] [Logged Off, 0, 0] [U:1:42] Log session ended")
        self.assertEqual(gamefiles.steam_connection(self.steam)[0], "Logged Off")

    def test_account_name(self):
        write(os.path.join(self.steam, "config", "loginusers.vdf"),
              b'"users"\n{\n\t"%d"\n\t{\n\t\t"AccountName"\t\t"somebody"\n\t}\n}\n'
              % (gamefiles.STEAMID64_BASE + 42))
        self.assertEqual(gamefiles.steam_account_name(self.steam, 42), "somebody")
        self.assertEqual(gamefiles.steam_account_name(self.steam, 43), "this account")

    def test_steam_home(self):
        self.assertEqual(gamefiles.steam_home("/Users/x/Library/Application Support/Steam"), "/Users/x")

    def gate(self, st, clock):
        self.fake = FakeSteamState(st)
        return gamefiles.SteamGate(self.steam, gamefiles.GAME_MAC, self.guide, state=self.fake,
                                   opener=self.fake.open, clock=clock)

    def installed(self, flags=b"4"):
        write(os.path.join(self.steam, "steamapps", "common", "Rocksmith2014", gamefiles.MAC_GAME_BIN), b"x")
        write(os.path.join(self.steam, "steamapps", "appmanifest_221680.acf"),
              b'"AppState" { "StateFlags" "%s" "BytesToDownload" "2097152" "BytesDownloaded" "1048576" }' % flags)

    def test_the_game_found_in_another_library(self):
        lib = os.path.join(self.tmp, "Library2")
        write(os.path.join(self.steam, "steamapps", "libraryfolders.vdf"), b'"path" "%s"' % lib.encode())
        write(os.path.join(lib, "steamapps", "common", "Rocksmith2014", gamefiles.MAC_GAME_BIN), b"x")
        write(os.path.join(lib, "steamapps", "appmanifest_221680.acf"), b'"AppState" { "StateFlags" "4" }')
        self.assertEqual(gamefiles.find_mac_game(self.steam), os.path.join(lib, "steamapps", "common", "Rocksmith2014"))

    def test_guide_in_a_terminal_says_each_thing_once(self):
        out = io.StringIO()
        g = gamefiles.Guide(False, out)
        g("sign-in", game="the game")
        g("sign-in", game="the game")
        self.assertEqual(out.getvalue().count("Sign in to Steam"), 1)
        self.assertIn("the game", out.getvalue())

    def test_every_guide_message_fills_in(self):
        for code in gamefiles.GUIDE:
            gamefiles.Guide(True, io.StringIO())(code, game="g", name="n", why="w", command="c")


def appinfo(apps, version=0x29):
    """A binary appcache/appinfo.vdf with {AppID: its parent or None}: the keys as numbers into a table of strings
    at the end from version 0x29 on, as names before."""
    names = [b"appinfo", b"common", b"parent", b"name"]
    body = b""
    for app, parent in apps.items():
        key = struct.pack("<i", names.index(b"parent")) if version >= 0x29 else b"parent\0"
        kv = b"\x00" + (struct.pack("<i", 0) if version >= 0x29 else b"appinfo\0")
        if parent is not None:
            kv += b"\x02" + key + struct.pack("<i", parent)
        kv += b"\x08\x08"
        entry = b"\0" * 60 + kv  # the state, the time, the token, two hashes and the change number
        body += struct.pack("<II", app, len(entry)) + entry
    body += struct.pack("<I", 0)
    head = struct.pack("<II", 0x07564400 | version, 1)
    if version < 0x29:
        return head + body
    table = struct.pack("<I", len(names)) + b"".join(n + b"\0" for n in names)
    return head + struct.pack("<q", 16 + len(body)) + body + table


def appinfo_shard(apps, number=0):
    """One of the 256 files of version 0x2a that a newer Steam keeps in appcache/appinfo/, with {AppID: its parent
    or None}: a header, a table of 80 bytes an app, the strings, the key-values (gamefiles.shard_children)."""
    names = [b"appinfo", b"appid", b"common", b"parent", b"name"]
    strings = b"".join(n + b"\0" for n in names)
    table, data = b"", b""
    for app, parent in apps.items():
        kv = b"\x14" * 20 + b"\x00" + struct.pack("<i", 0)  # (a hash, then the key-values)
        if parent is not None:
            kv += b"\x02" + struct.pack("<i", names.index(b"parent")) + struct.pack("<i", parent)
        kv += b"\x08\x08"
        table += struct.pack("<IIII", app, len(data), len(kv), 0x40) + b"\0" * 64
        data += kv
    head = struct.pack("<9I", 0x0756442A, 1, number, 256, len(apps), len(table), len(names), len(strings), len(data))
    return head + b"\0" * 8 + table + strings + data


APP = gamefiles.APP_ID


def lp_ticket(dlc, app=APP):
    b = struct.pack("<IIQIIII", 40, 4, 76561197960265770, app, 0, 0, 0) + struct.pack("<II", 0, 0)
    b = b[:40] + struct.pack("<HI", 1, 1182935) + struct.pack("<H", len(dlc))
    for d in dlc:
        b += struct.pack("<IHI", d, 1, 1000 + d)
    return b.hex()


class Dlc(SteamSteps):
    """Learn & Play's DLC: a depot each, fetched from the Steam the test plays."""

    ACCOUNT = 43

    def setUp(self):
        SteamSteps.setUp(self)
        self.state = os.path.join(self.tmp, "fetched.json")
        self.clock = Clock()
        self.now = 1.8e9
        self.st = gamefiles.SteamState(True, True, True, self.ACCOUNT, "x")
        self.sent = []
        self.answers = {}
        self.console = os.path.join(self.steam, "logs", "console_log.txt")
        write(self.console, b"")

    def own(self, dlc):
        write(os.path.join(self.steam, "userdata", str(self.ACCOUNT), "config", "localconfig.vdf"),
              ('"UserLocalConfigStore" { "apptickets" { "221680" "%s" } }' % lp_ticket(dlc)).encode())

    def log(self, line):
        with open(self.console, "a") as f:
            f.write("[2026-11-04 07:31:23] %s\n" % line)

    def send(self, app, depot):
        self.sent.append((app, depot))
        answer = self.answers.get((app, depot), self.answers.get(depot, "complete"))
        if answer == "complete":
            write(os.path.join(self.steam, "steamapps", "content", "app_%d" % app, "depot_%d" % depot, "dlc",
                               "s%d_p.psarc" % depot), b"song")
            self.log('Depot download complete : "x\\content\\app_%d\\depot_%d" (manifest 1) ' % (app, depot))
        elif answer:
            self.log("Depot download failed : %s " % answer)

    def fetch(self, wait=120.0):
        gate = gamefiles.SteamGate(self.steam, gamefiles.GAME_LP, self.guide, state=lambda s: self.st,
                                   opener=lambda u=None: None, clock=self.clock)
        self.out = quiet()
        f = gamefiles.DlcFetch(self.steam, self.state, self.out, self.guide, wait, gate, self.send, self.clock,
                               self.clock.sleep, now=lambda: self.now)
        return f.run()

    def send_many(self, pairs):
        """A Steam that takes TAKES commands of a line and lets the others go, and answers them last first."""
        self.lines.append(list(pairs))
        for app, depot in reversed(pairs[:self.takes]):
            self.sent, sent = [], self.sent
            self.send(app, depot)
            self.sent = sent

    def fetch_many(self, batch=4, takes=100):
        self.lines, self.takes = [], takes
        gate = gamefiles.SteamGate(self.steam, gamefiles.GAME_LP, self.guide, state=lambda s: self.st,
                                   opener=lambda u=None: None, clock=self.clock)
        self.out = quiet()
        return gamefiles.DlcFetch(self.steam, self.state, self.out, self.guide, 120.0, gate, self.send, self.clock,
                                  self.clock.sleep, now=lambda: self.now, send_many=self.send_many, batch=batch).run()

    NO_DEPOT = "Invalid default manifest (Missing configuration)"

    def kept(self):
        memo = gamefiles.read_json(self.state)
        return sorted(memo.get("done", [])), sorted(memo.get("none", []))

    def test_in_batches_each_form(self):
        self.own([1, 2, 3, 4, 5, 6])
        self.answers = {(APP, 2): self.NO_DEPOT, (APP, 5): self.NO_DEPOT, (APP, 6): self.NO_DEPOT,
                        (6, 6): "missing depot section (Missing configuration)", (5, 5): self.NO_DEPOT}
        self.assertEqual(self.fetch_many(), [])
        # the second form's 2 is downloaded and 5 and 6 have none, though the failures' lines have no number
        self.assertEqual(self.lines, [[(APP, 1), (APP, 2), (APP, 3), (APP, 4)], [(APP, 5), (APP, 6)],
                                      [(2, 2), (5, 5), (6, 6)]])
        self.assertEqual(self.sent, [])
        self.assertEqual(self.kept(), ([1, 2, 3, 4], [5, 6]))

    def test_a_steam_that_takes_one_command_of_a_line(self):
        """Then the rest go one at a time, as before, and no other line has several."""
        self.own([1, 2, 3, 4, 5, 6])
        self.answers = {(APP, 6): self.NO_DEPOT}
        self.assertEqual(self.fetch_many(takes=1), [])
        self.assertEqual(self.lines, [[(APP, 1), (APP, 2), (APP, 3), (APP, 4)]])
        self.assertEqual(self.sent, [(APP, 2), (APP, 3), (APP, 4), (APP, 5), (APP, 6), (6, 6)])
        self.assertEqual(self.kept(), ([1, 2, 3, 4, 5, 6], []))
        self.assertIn("Steam answered 1 of 4 DLC asked for at once", self.out.stream.getvalue())

    def test_a_steam_that_takes_none_of_a_line(self):
        self.own([1, 2, 3])
        start = self.clock()
        self.assertEqual(self.fetch_many(takes=0), [])
        self.assertEqual(self.sent, [(APP, 1), (APP, 2), (APP, 3)])
        self.assertLess(self.clock() - start, gamefiles.DlcFetch.QUIET + 10)

    def test_another_failure_in_a_batch_is_asked_for_alone(self):
        """Which DLC it was, its line doesn't say: each one left of that batch is asked for by itself."""
        self.own([1, 2, 3, 4, 5])
        self.answers = {(APP, 1): self.NO_DEPOT, (APP, 2): "missing license for depot (No subscription)",
                        3: "Failed downloading 1 manifests (No connection)"}
        self.assertEqual([d for d, _ in self.fetch_many()], [3])
        self.assertEqual(self.lines, [[(APP, 1), (APP, 2), (APP, 3), (APP, 4)], [(APP, 5)]])
        self.assertEqual(self.sent, [(APP, 1), (1, 1), (APP, 2), (APP, 3), (3, 3), (APP, 3), (3, 3)])
        self.assertEqual(self.kept(), ([1, 4, 5], []))
        self.assertEqual(list(gamefiles.read_json(self.state)["refused"][str(self.ACCOUNT)]), ["2"])

    def test_a_long_download_in_a_batch_is_waited_for(self):
        self.own([1, 2])
        lines = [(0, "Downloading depot 1 (3 files, 223 MB) ... "), (0, "Downloading depot 2 (3 files, 5 MB) ... "),
                 (200, "Depot download complete : \"x\\app_221680\\depot_2\" (manifest 1) "),
                 (500, "Depot download complete : \"x\\app_221680\\depot_1\" (manifest 1) ")]
        start, tick = self.clock(), self.clock.sleep

        def sleep(seconds):
            tick(seconds)
            while lines and self.clock() - start >= lines[0][0]:
                self.log(lines.pop(0)[1])
        self.clock.sleep = sleep
        with mock.patch.object(self, "send_many", lambda pairs: self.lines.append(list(pairs))):
            self.assertEqual(self.fetch_many(), [])
        self.assertEqual((len(self.lines), self.sent), (1, []))
        self.assertEqual(self.kept(), ([1, 2], []))

    def test_a_slow_line_is_waited_for_while_steam_writes(self):
        """Every download of a batch runs at once, so the first may be whole only after a long time."""
        self.own([1, 2])
        lines = [(0, "Downloading depot 1 (3 files, 223 MB) ... "), (0, "Downloading depot 2 (3 files, 5 MB) ... "),
                 (1500, "Depot download complete : \"x\\app_221680\\depot_2\" (manifest 1) "),
                 (1500, "Depot download complete : \"x\\app_221680\\depot_1\" (manifest 1) ")]
        start, tick = self.clock(), self.clock.sleep
        part = os.path.join(self.steam, "steamapps", "content", "app_%d" % APP, "depot_1", "dlc", "s1_p.psarc")

        def sleep(seconds):
            tick(seconds)
            if self.writing:
                write(part, b"song" * int(1 + (self.clock() - start) // 60))
            while lines and self.clock() - start >= lines[0][0]:
                self.log(lines.pop(0)[1])
        self.clock.sleep = sleep
        with mock.patch.object(self, "send_many", lambda pairs: self.lines.append(list(pairs))):
            self.writing = True
            self.assertEqual(self.fetch_many(), [])
        self.assertEqual((len(self.lines), self.sent, self.kept()), (1, [], ([1, 2], [])))

    def slow_beside_failures(self, takes, writes):
        """A batch of DLC 1 to 20: 11 to 20 have no depot under the game's app, which Steam says at once and with no
        line that they began, and 1 to 10 run for TAKES seconds, writing for the first WRITES."""
        self.own(range(1, 21))
        self.answers = {(APP, d): self.NO_DEPOT for d in range(11, 21)}
        start, tick, begun, send_many = self.clock(), self.clock.sleep, [], self.send_many

        def sleep(seconds):
            tick(seconds)
            t = self.clock() - start
            if begun and t < min(takes, writes):
                write(os.path.join(self.steam, "steamapps", "content", "app_%d" % APP, "depot_1", "dlc", "s1_p.psarc"),
                      b"song" * int(1 + t // 5))
            if begun and t >= takes:
                begun.clear()
                for d in range(1, 11):
                    self.log('Depot download complete : "x\\app_%d\\depot_%d" (manifest 1) ' % (APP, d))

        def begin(pairs):
            if len(pairs) < 20:
                return send_many(pairs)
            self.lines.append(list(pairs))
            for _, d in pairs[:10]:
                self.log("Downloading depot %d (3 files, 223 MB) ... " % d)
            for app, d in pairs[10:]:
                self.log("Depot download failed : %s " % self.answers[(app, d)])
            begun.append(True)
        self.clock.sleep = sleep
        with mock.patch.object(self, "send_many", begin):
            self.assertEqual(self.fetch_many(batch=20), [])

    def test_a_slow_download_beside_as_many_failures_is_waited_for(self):
        self.slow_beside_failures(90, 90)
        self.assertEqual(self.lines, [[(APP, d) for d in range(1, 21)], [(d, d) for d in range(11, 21)]])
        self.assertEqual(self.sent, [])
        self.assertEqual(self.kept(), (list(range(1, 21)), []))

    def test_once_nothing_grows_beside_as_many_failures_the_batch_is_given_up(self):
        """The ones that began may be the ones that failed: then it is QUIET's time, and not ANSWER's."""
        start = self.clock()
        self.slow_beside_failures(10000, 60)
        self.assertEqual(len(self.lines), 1)
        self.assertLess(self.clock() - start, 60 + gamefiles.DlcFetch.QUIET + 20)

    def test_a_batch_that_stops_is_given_up(self):
        self.own([1, 2])
        start, begun = self.clock(), []

        def begin(pairs):
            self.lines.append(list(pairs))
            self.log("Downloading depot 1 (3 files, 223 MB) ... ")
            begun.append(self.clock())
        with mock.patch.object(self, "send_many", begin):
            self.assertEqual(self.fetch_many(), [])
        self.assertEqual(self.sent, [(APP, 1), (APP, 2)])
        self.assertLess(self.clock() - start, gamefiles.DlcFetch.ANSWER + 30)

    def test_steam_signed_out_between_batches(self):
        self.own([1, 2, 3, 4])
        send_many = self.send_many

        def signs_out(pairs):
            send_many(pairs)
            self.st = gamefiles.SteamState(True, True, False)
        with mock.patch.object(self, "send_many", signs_out):
            failed = self.fetch_many(batch=2)
        self.assertEqual([d for d, _ in failed], [3, 4])
        self.assertEqual(self.kept(), ([1, 2], []))

    def test_the_rest_skipped(self):
        """What Steam is at is finished, nothing more is asked for, and the next run has the rest."""
        skip = [False]
        make = gamefiles.DlcFetch

        def fetch(*a, **kw):
            f = make(*a, **kw)
            f.skip = lambda: skip[0]
            return f
        self.own([1, 2, 3, 4, 5])
        plain, one = self.send_many, self.send

        def pressed(pairs):
            plain(pairs)
            skip[0] = True
        with mock.patch.object(gamefiles, "DlcFetch", fetch), mock.patch.object(self, "send_many", pressed):
            self.assertEqual(self.fetch_many(batch=2), [])
        self.assertEqual(self.kept()[0], [1, 2])
        self.assertIn("3 DLC skipped", self.out.stream.getvalue())
        skip[0] = False

        def pressed_alone(app, depot):
            one(app, depot)
            skip[0] = depot == 4
        with mock.patch.object(gamefiles, "DlcFetch", fetch), mock.patch.object(self, "send", pressed_alone):
            self.assertEqual(self.fetch_many(batch=1), [])
        self.assertEqual(self.kept()[0], [1, 2, 3, 4])
        self.assertIn("1 DLC skipped", self.out.stream.getvalue())

    def test_one_dlc_or_batches_of_one_go_as_before(self):
        self.own([1])
        self.fetch_many()
        self.own([1, 2, 3])
        self.fetch_many(batch=1)
        self.assertEqual((self.lines, self.sent), ([], [(APP, 1), (APP, 2), (APP, 3)]))
        self.assertEqual([gamefiles.dlc_batch({"RS_DLC_BATCH": v}) for v in ("1", "0", "7", "many")], [1, 1, 7, 20])
        self.assertEqual(gamefiles.dlc_batch({}), 20)

    def test_ticket(self):
        self.assertEqual(gamefiles.ticket_dlc(lp_ticket([294990, 899893])), [294990, 899893])
        self.assertEqual(gamefiles.ticket_dlc(lp_ticket([])), [])
        self.assertIsNone(gamefiles.ticket_dlc(lp_ticket([1], app=7)))
        self.assertIsNone(gamefiles.ticket_dlc("zz"))
        self.own([5, 6])
        self.assertEqual(gamefiles.account_dlc(self.steam, self.ACCOUNT), [5, 6])
        self.assertIsNone(gamefiles.account_dlc(self.steam, 44))

    def test_nothing_owned_says_nothing(self):
        self.own([])
        self.assertEqual(self.fetch(), [])
        self.assertEqual(self.sent, [])
        self.assertEqual(self.out.stream.getvalue(), "")
        self.assertEqual(self.codes(), [])

    def test_one_after_the_other_each_form(self):
        self.own([294990, 899893, 260460])
        self.answers = {(221680, 899893): "Invalid default manifest (Missing configuration)",
                        260460: "Invalid default manifest (Missing configuration)"}
        self.assertEqual(self.fetch(), [])
        self.assertEqual(self.sent, [(221680, 260460), (260460, 260460), (221680, 294990),
                                     (221680, 899893), (899893, 899893)])
        self.assertEqual(sorted(os.path.basename(os.path.dirname(d)) for d in gamefiles.dlc_depot_folders(self.steam)),
                         ["depot_294990", "depot_899893"])

    def test_what_is_done_is_not_fetched_again(self):
        self.own([1, 2])
        self.fetch()
        self.own([1, 2, 3])
        self.sent = []
        self.fetch()
        self.assertEqual(self.sent, [(221680, 3)])

    def test_a_failure_is_tried_again_and_then_named_and_the_rest_goes_on(self):
        self.own([1, 2, 3])
        self.answers = {2: "Failed downloading 1 manifests (No connection)"}
        failed = self.fetch()
        self.assertEqual([d for d, _ in failed], [2])
        self.assertEqual([s for s in self.sent if s == (221680, 2)], [(221680, 2)] * 2)
        self.assertIn((221680, 3), self.sent)
        self.assertIn("note: 1 of your 3 DLC", self.out.stream.getvalue())
        self.answers = {}
        self.sent = []
        self.fetch()
        self.assertEqual(self.sent, [(221680, 2)])

    def test_a_dlc_this_account_lacks_is_skipped_quietly(self):
        self.own([1])
        self.answers = {1: "missing license for depot (No subscription)"}
        self.assertEqual(self.fetch(), [])
        self.assertNotIn("note:", self.out.stream.getvalue())

    def test_steam_not_ready_is_only_a_note(self):
        self.st = gamefiles.SteamState(True, True, False)
        self.assertEqual(self.fetch(wait=30), [])
        self.assertIn("note: Steam isn't signed in", self.out.stream.getvalue())

    def test_nothing_that_lists_the_dlc_is_only_a_note(self):
        self.assertEqual(self.fetch(), [])
        self.assertIn("note: Steam's files don't list", self.out.stream.getvalue())
        self.assertEqual(self.sent, [])

    def caches(self, packages, apps, parents=None):
        write(os.path.join(self.steam, "appcache", "packageinfo.vdf"), packageinfo(packages, apps))
        if parents is not None:
            write(os.path.join(self.steam, "appcache", "appinfo.vdf"), appinfo(parents))

    def test_learn_and_play_without_a_ticket(self):
        """A Mac that only has Learn & Play: Steam can't start it there, so it writes no ticket (issue 26). Its
        package lists its DLC, with no app info needed."""
        self.caches({1182935: [221683], 7: [8]}, {1182935: [APP, 294990, 899893], 7: [9]})
        self.assertEqual(gamefiles.account_dlc(self.steam, self.ACCOUNT), [294990, 899893])
        self.assertEqual(self.fetch(), [])
        self.assertEqual(self.sent, [(APP, 294990), (APP, 899893)])
        self.assertEqual(self.out.stream.getvalue().count("note:"), 0)
        self.assertEqual(gamefiles.dlc_room(self.steam, 1000, 10), 1000)  # (nobody signed in, by its log)

    def test_the_dlc_of_the_licenses_in_steams_caches(self):
        # 300 is another game's, 500 the game's and nobody's here, 600 the game's by Learn & Play's package alone
        apps = {1: [APP], 2: [100, 300], 3: [200], 1182935: [APP, 600]}
        parents = {APP: None, 100: APP, 200: APP, 300: 7, 500: APP}
        self.caches({1: [221682], 2: [], 3: [], 1182935: [221683]}, apps, parents)
        self.assertEqual(gamefiles.cached_dlc(self.steam), [100, 200, 600])
        self.caches({1: [221682], 2: []}, {1: [APP, 300], 2: [100]})
        self.assertEqual(gamefiles.cached_dlc(self.steam), [100])  # another game in a bundle with the Mac game

    def test_caches_that_cant_tell(self):
        self.assertIsNone(gamefiles.cached_dlc(self.steam))
        self.caches({2: []}, {2: [100]}, {100: APP})  # no license of the game: not this account's, or not yet
        self.assertIsNone(gamefiles.cached_dlc(self.steam))
        self.caches({1: [221682], 2: []}, {1: [APP], 2: [100]})
        self.assertEqual(gamefiles.cached_dlc(self.steam), [100])
        os.unlink(os.path.join(self.steam, "appcache", "appinfo.vdf"))
        self.assertIsNone(gamefiles.cached_dlc(self.steam))

    def test_the_ticket_counts_first(self):
        self.caches({1182935: [221683]}, {1182935: [APP, 1, 2]})
        self.own([1])
        self.assertEqual(gamefiles.account_dlc(self.steam, self.ACCOUNT), [1])
        self.own([])
        self.assertEqual(gamefiles.account_dlc(self.steam, self.ACCOUNT), [])

    def test_a_refusal_is_the_signed_in_accounts_alone(self):
        """The caches are of every account of this Steam: what one is refused, another may own."""
        self.caches({1182935: [221683]}, {1182935: [APP, 1, 2]})
        self.answers = {1: "missing license for depot (No subscription)"}
        self.fetch()
        self.answers, self.sent = {}, []
        self.fetch()
        self.assertEqual(self.sent, [])
        self.assertIn("doesn't own 1 of the DLC", self.out.stream.getvalue())
        self.st = gamefiles.SteamState(True, True, True, 44, "y")
        self.fetch()
        self.assertEqual(self.sent, [(APP, 1)])

    def refuse(self, dlc):
        self.answers = {dlc: "missing license for depot (No subscription)"}
        self.fetch()
        self.answers, self.sent = {}, []

    def test_a_refused_dlc_bought_since_is_asked_for_again(self):
        """By the account's own ticket at once; by the caches alone, which had it all along, a day later."""
        self.caches({1182935: [221683]}, {1182935: [APP, 1, 2]})
        self.refuse(1)
        self.own([1, 2])
        self.fetch()
        self.assertEqual(self.sent, [(APP, 1)])
        self.assertNotIn("note:", self.out.stream.getvalue())
        self.sent = []
        self.fetch()
        self.assertEqual(self.sent, [])  # done now

    def test_a_refusal_counts_for_a_day(self):
        self.caches({1182935: [221683]}, {1182935: [APP, 1, 2]})
        self.refuse(1)
        self.now += 23 * 3600
        self.fetch()
        self.assertEqual(self.sent, [])
        self.now += 2 * 3600
        self.fetch()
        self.assertEqual(self.sent, [(APP, 1)])

    def test_a_refusal_with_no_time_or_a_later_one_does_not_count(self):
        """A list of them, as it was first kept, and a clock that was set back."""
        self.caches({1182935: [221683]}, {1182935: [APP, 1, 2]})
        for kept in ([1], {"1": self.now + 9 * 86400}):
            write(self.state, json.dumps({"done": [2], "refused": {str(self.ACCOUNT): kept}}).encode())
            self.sent = []
            self.fetch()
            self.assertEqual(self.sent, [(APP, 1)])

    def test_the_package_cache_is_read_once(self):
        """Steam may be writing it: two readings could have other packages."""
        self.caches({1182935: [221683]}, {1182935: [APP, 1]})
        whole = gamefiles._packages(os.path.join(self.steam, "appcache", "packageinfo.vdf"))
        with mock.patch.object(gamefiles, "_packages", side_effect=[whole, {}]) as read:
            self.assertEqual(gamefiles.cached_dlc(self.steam), [1])
        self.assertEqual(read.call_count, 1)

    def test_the_apps_whose_parent_is_the_game(self):
        for version in (0x28, 0x29):
            p = os.path.join(self.tmp, "appinfo-%x.vdf" % version)
            write(p, appinfo({APP: None, 100: APP, 200: APP, 300: 7, 400: None}, version))
            self.assertEqual(gamefiles.app_children(p, APP), {100, 200}, hex(version))

    def children_of(self, data):
        p = os.path.join(self.tmp, "appinfo-x.vdf")
        write(p, data)
        return gamefiles.app_children(p, APP)

    def test_a_file_that_is_no_app_info(self):
        self.assertIsNone(gamefiles.app_children(os.path.join(self.tmp, "none"), APP))
        self.assertIsNone(self.children_of(b"not app info at all"))
        self.assertIsNone(self.children_of(appinfo({100: APP})[:20]))

    def test_the_app_info_files_of_a_newer_steam(self):
        self.assertEqual(self.children_of(appinfo_shard({100: APP, 300: 7, 400: None, 500: APP})), {100, 500})
        whole = appinfo_shard({100: APP})
        self.assertIsNone(self.children_of(whole[:-3]))
        self.assertIsNone(self.children_of(whole[:30]))
        # no appinfo.vdf: the files of appcache/appinfo/ together, one that can't be read left out
        folder = os.path.join(self.steam, "appcache", "appinfo")
        write(os.path.join(folder, "appinfo_00.vdf"), appinfo_shard({100: APP, 300: 7}, 0))
        write(os.path.join(folder, "appinfo_01.vdf"), appinfo_shard({200: APP}, 1))
        write(os.path.join(folder, "appinfo_02.vdf"), b"not app info at all")
        self.assertEqual(gamefiles.steam_app_children(self.steam, APP), {100, 200})
        # a single appinfo.vdf, where there is one, is the one read
        write(os.path.join(self.steam, "appcache", "appinfo.vdf"), appinfo({200: APP}))
        self.assertEqual(gamefiles.steam_app_children(self.steam, APP), {200})

    def test_only_pc_archives_reach_the_copy_and_ownership_counts_them(self):
        self.own([294990])
        self.fetch()
        depot = os.path.join(self.steam, "steamapps", "content", "app_221680", "depot_294990", "dlc")
        write(os.path.join(depot, "s_m.psarc"), b"mac")
        src = os.path.join(self.tmp, "game")
        for n in ("static.psarc", "songs.psarc", "Rocksmith2014.exe"):
            write(os.path.join(src, n), n.encode())
        dest = os.path.join(self.tmp, "copy")
        with mock.patch.object(gamefiles, "steam_account", lambda *a: (self.ACCOUNT, gamefiles.HOW_LICENSE)):
            Copier("learn-play", src, dest, gamefiles.lp_dlc_folders(self.steam), self.steam, quiet(),
                   is_running=lambda e: False).run()
        self.assertEqual(os.listdir(os.path.join(dest, "dlc")), ["s294990_p.psarc"])
        with open(os.path.join(dest, ".rearmed", "steam.env")) as f:
            self.assertIn("294990", f.read())


class MacGame(SteamSteps):
    """The Mac game's folder: the one chosen, the game installed in Steam, else Steam's download of the Mac depot,
    got with the Steam the test plays."""

    ACCOUNT = 42
    EXE = b"the Mac game's program, as Steam ships it" * 100

    def setUp(self):
        SteamSteps.setUp(self)
        os.environ["RS_NATIVE_HOME"] = os.path.join(self.tmp, "home")
        os.environ["LP_HOME"] = os.path.join(self.tmp, "home", "learn-play")
        os.environ.pop("RS_GAME_DIR", None)
        self.clock = Clock()
        self.fake = FakeSteamState(gamefiles.SteamState(True, True, True, self.ACCOUNT, "somebody"))
        self.sends = self.pastes = 0
        self.console = os.path.join(self.steam, "logs", "console_log.txt")
        write(self.console, b"")
        target = os.path.join(self.tmp, "target.toml")
        with open(target, "w") as f:
            f.write('# the made-up Mac game\nid = "mac-x64"\ntext = [1, 2]\nsteam_app = 221680\nsteam_depot = 221682\n'
                    'depot_manifest = "77"  # the manifest\ndepot_disk_bytes = 0\ndisk_margin_bytes = 1024\n'
                    'exe_name = "%s"\nexe_size = %d\nexe_sha256 = "%s"\n'
                    % (gamefiles.MAC_GAME_BIN, len(self.EXE), hashlib.sha256(self.EXE).hexdigest()))
        self.depot = gamefiles.mac_depot(target)
        self.folder = self.depot.dir(self.steam)

    def log(self, line):
        with open(self.console, "a") as f:
            f.write("[2026-11-11 10:00:00] %s\n" % line)

    def send(self):
        self.sends += 1

    def paste(self):
        self.pastes += 1

    def downloaded(self, exe=None):
        write(os.path.join(self.folder, gamefiles.MAC_GAME_BIN), exe or self.EXE)
        for n in ("static.psarc", "songs.psarc"):
            write(os.path.join(self.folder, n), n.encode())
        write(os.path.join(self.folder, "dlc", "rs1compatibilitydlc_m.psarc"), b"rs1")

    def done(self):
        self.downloaded()
        self.log('Depot download complete : "%s" (manifest 77)' % self.folder)

    def game(self, folder=None, **kw):
        gate = gamefiles.SteamGate(self.steam, gamefiles.GAME_MAC, self.guide, state=self.fake,
                                   opener=self.fake.open, clock=self.clock)
        self.out = gamefiles.Progress(lines=True, stream=io.StringIO())
        kw.setdefault("timeout", 2000)
        return gamefiles.mac_game(self.steam, folder, self.out, self.guide, interval=1, depot=self.depot, gate=gate,
                                  clock=self.clock, sleep=self.clock.sleep, send=self.send, paste=self.paste,
                                  running=lambda *a: False, **kw)

    def installed(self, flags=b"4"):
        write(os.path.join(self.steam, "steamapps", "common", "Rocksmith2014", gamefiles.MAC_GAME_BIN), b"x")
        write(os.path.join(self.steam, "steamapps", "appmanifest_221680.acf"),
              b'"AppState" { "StateFlags" "%s" "BytesToDownload" "2097152" "BytesDownloaded" "1048576" }' % flags)

    def test_the_figures_are_the_targets(self):
        real = gamefiles.mac_depot()  # tools/targets/mac-x64/target.toml
        self.assertEqual(real.command(), "download_depot 221680 221682 2035751420671775739")
        self.assertEqual((real.depot, real.cfg["exe_name"]), (gamefiles.MAC_DEPOT, gamefiles.MAC_GAME_BIN))
        self.assertGreater(real.disk_bytes, 6 << 30)
        self.assertEqual(self.depot.command(), "download_depot 221680 221682 77")
        self.assertIsNone(gamefiles.mac_depot(os.path.join(self.tmp, "no-such.toml")))  # the installed copy's case

    def test_a_folder_the_user_chose_needs_no_steam(self):
        folder = os.path.join(self.tmp, "from-elsewhere")
        write(os.path.join(folder, gamefiles.MAC_GAME_BIN), b"x")
        self.fake.st = gamefiles.SteamState(False, False, False)
        self.assertEqual(self.game(folder), (folder, "folder"))
        self.assertEqual(self.codes(), [])
        with self.assertRaises(Failure):
            self.game(os.path.join(self.tmp, "empty"))  # and it has to be the game's
        self.assertEqual(self.sends, 0)

    def test_the_game_installed_in_steam_comes_first(self):
        self.installed()
        self.downloaded()  # a download next to it is not used
        self.fake.st = gamefiles.SteamState(False, False, False)
        self.assertEqual(self.game(), (os.path.join(self.steam, "steamapps", "common", "Rocksmith2014"), "library"))
        self.assertEqual((self.codes(), self.sends, self.fake.urls), ([], 0, []))

    def test_an_install_steam_is_at_is_waited_for(self):
        self.installed(b"1026")
        self.clock.hooks += [(30, self.installed)]
        game, where = self.game()
        self.assertEqual(where, "library")
        self.assertEqual(self.codes(), ["installing-game", "-"])
        self.assertIn("Installing the game in Steam… 1 of 2 MB", self.out.stream.getvalue())
        self.assertEqual(self.sends, 0)

    def test_not_installed_steam_downloads_the_depot(self):
        self.fake.st = gamefiles.SteamState(False, False, False)

        def state(*a):
            def set_it():
                self.fake.st = gamefiles.SteamState(*a)
            return set_it
        self.clock.hooks += [(10, state(True, False, False)), (20, state(True, True, False)),
                             (100, state(True, True, True, self.ACCOUNT, "somebody")),
                             (102, lambda: self.log("Downloading depot 221682 (103 files, 10 MB) ...")),
                             (110, self.done)]
        self.assertEqual(self.game(), (self.folder, "download"))
        self.assertEqual(self.codes(), ["steam-missing", "steam-starting", "sign-in", "downloading", "-"])
        self.assertEqual((self.sends, self.pastes, self.fake.urls), (1, 0, [None]))  # Steam opened, nothing installed
        out = self.out.stream.getvalue()
        self.assertIn("progress 0.0000 Downloading the Mac game… waiting for Steam to start", out)
        self.assertIn("Steam finished the download (manifest 77).", out)
        self.assertIn("Found the Mac game in %s (the supported build)." % self.folder, out)
        # The next run finds it there, with Steam closed.
        self.fake.st = gamefiles.SteamState(True, False, False)
        self.assertEqual(self.game(), (self.folder, "download"))
        self.assertEqual(self.sends, 1)

    def test_only_looking_starts_nothing(self):
        with self.assertRaises(Failure) as e:
            self.game(download=False)
        self.assertEqual((e.exception.code, self.sends, self.codes()), (1, 0, []))
        self.downloaded(b"another build" * 1000)
        with self.assertRaises(Failure) as e:
            self.game(download=False)
        self.assertEqual(e.exception.code, 2)
        self.assertIn("different build", str(e.exception))

    def test_an_account_without_the_mac_game(self):
        self.clock.hooks += [(2, lambda: self.log("Depot download failed : missing license for depot (No subscription)"))]
        with self.assertRaises(Failure) as e:
            self.game(timeout=100)
        self.assertEqual(e.exception.code, 3)
        self.assertEqual(self.codes(), ["downloading", "wrong-account-mac"])
        self.assertIn("Learn & Play", self.stream.getvalue())
        self.assertEqual(self.sends, 1)

    def test_no_room_is_said_before_anything_is_asked_of_steam(self):
        with mock.patch.object(gamefiles, "free_bytes", lambda p: 100):
            with self.assertRaises(Failure) as e:
                self.game()
        self.assertEqual((e.exception.code, self.sends), (4, 0))
        self.assertIn("not enough", str(e.exception))

    def test_room_and_another_disk(self):
        cfg = self.depot.cfg
        cfg.update(depot_disk_bytes=5000, dlc_disk_bytes=300, startup_margin_bytes=4096)
        with mock.patch.object(gamefiles, "on_startup_disk", lambda p: False):
            self.assertEqual(self.depot.space(self.steam)[1], 5000 + 1024 + 300)
        with mock.patch.object(gamefiles, "on_startup_disk", lambda p: True):
            self.assertEqual(self.depot.space(self.steam)[1], 5000 + 4096 + 300)  # room for macOS next to it
        other = os.path.join(self.tmp, "External", "steam-content")
        note = gamefiles.download_notes("mac")[0]
        content = gamefiles.redirect(self.steam, other, note)
        self.assertEqual(os.path.realpath(self.depot.dir(self.steam)),
                         os.path.realpath(os.path.join(other, "app_221680", "depot_221682")))
        with open(note) as f:
            self.assertEqual(f.read().strip(), other)
        cfg.update(depot_disk_bytes=0)
        self.downloaded()  # (through the link)
        os.remove(content)  # a Steam update dropped the link: the next look puts it back
        self.assertEqual(self.game(download=False)[1], "download")
        self.assertTrue(os.path.islink(content))
        # Learn & Play's note does the same: Steam has one download folder for both.
        os.remove(content)
        os.makedirs(os.environ["LP_HOME"])
        os.rename(note, gamefiles.download_notes("learn-play")[0])
        self.assertEqual(self.game(download=False)[1], "download")
        self.assertTrue(os.path.islink(content))

    def own(self, dlc):
        write(os.path.join(self.steam, "userdata", str(self.ACCOUNT), "config", "localconfig.vdf"),
              ('"UserLocalConfigStore" { "apptickets" { "221680" "%s" } }' % lp_ticket(dlc)).encode())

    def dlc_depot(self, dlc):
        d = os.path.join(self.steam, "steamapps", "content", "app_221680", "depot_%d" % dlc, "dlc")
        write(os.path.join(d, "s%d_m.psarc" % dlc), b"mac song")
        write(os.path.join(d, "s%d_p.psarc" % dlc), b"pc song")

    def copy(self, **kw):
        dest = os.path.join(self.tmp, "home", "game")
        with mock.patch.object(gamefiles, "steam_account", lambda *a: (self.ACCOUNT, gamefiles.HOW_LICENSE)):
            if kw.pop("refresh", False):
                gamefiles.refresh(dest, quiet(), is_running=lambda e: False)
            else:
                Copier("mac", self.folder, dest, gamefiles.steam_dlc_folders(self.steam), self.steam, quiet(),
                       is_running=lambda e: False).run()
        return dest

    def test_the_copy_of_a_download_has_its_dlc_and_the_accounts_facts(self):
        self.downloaded()
        self.own([294990, 899893])
        self.dlc_depot(294990)
        # Custom songs in the dlc folder of a game that is no longer installed in Steam come along.
        write(os.path.join(self.steam, "steamapps", "common", "Rocksmith2014", "dlc", "cdlc", "Custom_m.psarc"), b"c")
        dest = self.copy()
        self.assertEqual(sorted(os.listdir(os.path.join(dest, "dlc"))),
                         ["cdlc", "rs1compatibilitydlc_m.psarc", "s294990_m.psarc"])
        self.assertFalse(os.path.exists(os.path.join(dest, "Rocksmith2014.app")))
        with open(os.path.join(dest, ".rearmed", "steam.env")) as f:
            env = f.read()
        self.assertIn("RS_STEAM_DLC=248750,294990,899893\n", env)  # what the ticket lists: no appmanifest says
        self.assertIn("RS_STEAM_ID=%d\n" % (gamefiles.STEAMID64_BASE + self.ACCOUNT), env)
        self.assertNotIn("RS_STEAM_LANGUAGE", env)  # the Steam layer's own default

    def test_an_appmanifest_of_another_install_does_not_stop_the_copy(self):
        self.downloaded()
        write(os.path.join(self.steam, "steamapps", "appmanifest_221680.acf"), b'"AppState" { "StateFlags" "1026" }')
        self.copy()  # (a game folder in that library would be "Steam is updating")

    def test_the_license_names_the_account_without_an_appmanifest(self):
        self.assertEqual(gamefiles.edition_depots("mac", None), {gamefiles.MAC_DEPOT})

    def test_a_refresh_takes_new_dlc_and_outlives_steams_folder(self):
        self.downloaded()
        self.own([1, 2])
        self.dlc_depot(1)
        dest = self.copy()
        self.dlc_depot(2)
        self.copy(refresh=True)
        self.assertIn("s2_m.psarc", os.listdir(os.path.join(dest, "dlc")))
        shutil.rmtree(self.folder)  # Steam cleared its download: the copy is what counts
        self.dlc_depot(3)
        self.copy(refresh=True)
        self.assertEqual(sorted(os.listdir(os.path.join(dest, "dlc"))),
                         ["rs1compatibilitydlc_m.psarc", "s1_m.psarc", "s2_m.psarc", "s3_m.psarc"])
        self.assertTrue(os.path.isfile(os.path.join(dest, "songs.psarc")))
        self.assertTrue(gamefiles.check(dest)[0])

    def test_a_refresh_without_steams_folder_keeps_the_games_ini(self):
        self.downloaded()
        write(os.path.join(self.folder, "Rocksmith.ini"), b"[Audio]\n")
        dest = self.copy()
        ini = os.path.join(dest, ".rearmed", "Rocksmith.ini")
        self.assertTrue(os.path.isfile(ini))
        shutil.rmtree(self.folder)
        self.copy(refresh=True)
        self.assertTrue(os.path.isfile(ini))

    def test_a_download_stopped_part_way_is_unfinished_whatever_its_program(self):
        self.downloaded(b"not yet filled" * 1000)  # Steam makes every file at its full size first
        self.assertEqual(self.depot.locate_default(self.steam).status, "different")
        self.depot.cfg["depot_disk_bytes"] = 10 ** 9  # the whole depot, which the folder is far short of
        self.assertEqual(self.depot.locate_default(self.steam).status, "unfinished")
        self.downloaded()
        self.assertEqual(self.depot.locate_default(self.steam).status, "unfinished")

    def test_no_copy_from_a_folder_steam_is_still_filling(self):
        self.downloaded()
        self.log("Downloading depot 221682 (103 files, 10 MB) ...")
        with self.assertRaises(Failure) as e:
            self.copy()
        self.assertIn("Steam is still downloading the game", str(e.exception))
        self.log('Depot download complete : "%s" (manifest 77)' % self.folder)
        self.assertTrue(gamefiles.check(self.copy())[0])

    def test_dlc_is_fetched_for_a_download_and_not_for_a_game_in_steam(self):
        made = []

        class Fetch:
            def __init__(self, *a, **kw):
                made.append(kw.get("game"))

            def run(self):
                return []
        state = os.path.join(self.tmp, "home", "dlc-fetched.json")
        self.downloaded()
        dest = self.copy()
        with mock.patch.object(gamefiles, "DlcFetch", Fetch):
            self.assertEqual(gamefiles.main(["dlc-fetch", "--copy", dest, state]), 0)
            self.assertEqual(made, [gamefiles.GAME_MAC])
            self.mac_game()  # the game in Steam's library, and a copy of it
            Copier("mac", self.src, self.dest + "2", (), self.steam, quiet(), is_running=lambda e: False).run()
            self.assertEqual(gamefiles.main(["dlc-fetch", "--copy", self.dest + "2", state]), 0)
            self.assertEqual(made, [gamefiles.GAME_MAC])  # Steam installs that one's DLC
            self.assertEqual(gamefiles.main(["dlc-fetch", state]), 0)
            self.assertEqual(made, [gamefiles.GAME_MAC, gamefiles.GAME_LP])

    def test_cli(self):
        py = [sys.executable, "-I", os.path.join(HERE, "gamefiles.py")]
        env = dict(os.environ, RS_STEAM_DIR=self.steam)
        r = subprocess.run(py + ["mac-game-command"], capture_output=True, text=True, env=env)
        self.assertEqual((r.returncode, r.stdout.strip()), (0, "download_depot 221680 221682 2035751420671775739"))
        r = subprocess.run(py + ["mac-game", "--locate"], capture_output=True, text=True, env=env)
        self.assertEqual(r.returncode, 1)
        self.assertIn("No Rocksmith2014.app in", r.stdout)
        self.assertNotIn("error:", r.stdout)  # only looked for: not there is an answer, no error of the run
        self.installed()
        r = subprocess.run(py + ["mac-game", "--locate"], capture_output=True, text=True, env=env)
        self.assertEqual(r.stdout.splitlines(), ["game-from library", "game-folder " + os.path.join(
            self.steam, "steamapps", "common", "Rocksmith2014")])
        r = subprocess.run(py + ["mac-game-space"], capture_output=True, text=True, env=env)
        self.assertIn("is needed", r.stdout)


class CommandLine(Base):
    def test_cli(self):
        self.mac_game()
        py = [sys.executable, "-I", os.path.join(HERE, "gamefiles.py")]
        env = dict(os.environ, RS_STEAM_DIR=self.steam, RS_GAME_PROCESS="no-such-process")  # whatever runs here
        r = subprocess.run(py + ["check", self.dest], capture_output=True, text=True, env=env)
        self.assertEqual(r.returncode, 1)
        r = subprocess.run(py + ["--progress-lines", "sync", self.src, self.dest, "--edition", "mac"],
                           capture_output=True, text=True, env=env)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("progress 1.0000", r.stdout)
        self.assertIn("Game files: 10 files", r.stdout)
        r = subprocess.run(py + ["check", self.dest], capture_output=True, text=True, env=env)
        self.assertEqual(r.returncode, 0)
        r = subprocess.run(py + ["refresh", self.dest, "--progress-lines"], capture_output=True, text=True, env=env)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("10 unchanged", r.stdout)
        r = subprocess.run(py + ["sync", os.path.join(self.tmp, "nope"), self.dest, "--edition", "mac"],
                           capture_output=True, text=True, env=env)
        self.assertEqual(r.returncode, 1)
        self.assertIn("error:", r.stdout)


if __name__ == "__main__":
    unittest.main()
