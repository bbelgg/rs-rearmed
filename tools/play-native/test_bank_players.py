#!/usr/bin/env python3
"""Tests of bank_players.py (players 3 and 4 in the sound banks) with small made-up banks that have the shape of
the game's: two players' chains of buses under a shared parent, effects shared and a chain's own, parameters
shared and a player's, each player's input sound and events. With the game's own banks (RS_TEST_BANKS: a folder
with init.bnk and core.bnk) also the real files; that test skips without them.

    python3 tools/play-native/test_bank_players.py
"""
import io
import json
import os
import struct
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bank_players as bp  # noqa: E402

fnv = bp.fnv
PARENT, GEAR, GATE_1, GATE_2, SHARED_PARAM = 0x11110001, 0x22220001, 0x33330001, 0x33330002, 0x44440001
SECRET_1, SECRET_2 = 0x55550001, 0x55550002  # a parameter of each player's that the game never names
OTHER_BUS, CLICK = 0x66660001, 0x77770001


def u32(*values):
    return struct.pack("<%dI" % len(values), *values)


def obj(kind, oid, body):
    return struct.pack("<BII", kind, len(body) + 4, oid) + body


def chunk(tag, body):
    return tag + struct.pack("<I", len(body)) + body


def chain(n, gate, secret):
    """A player's buses, parent first: Player_n, the two effects buses, the bus the input enters."""
    top, st, fx, leaf = fnv("Player_%d" % n), fnv("StEffects_P%d_1" % n), fnv("EffectsPlayer%d" % n), 0x88880000 + n
    return [obj(bp.BUS, top, u32(PARENT) + b"\x01\x1c" + u32(SHARED_PARAM, fnv("Mixer_Player%d" % n))),
            obj(bp.BUS, st, u32(top) + b"\x00" + u32(GEAR)),
            obj(bp.BUS, fx, u32(st) + b"\x00\x00"),
            obj(bp.BUS, leaf, u32(fx) + b"\x02" + u32(gate) + b"\x00" + u32(secret) + b"\x07")]


def init_bank(extra=b"", count=0):
    objects = [obj(bp.BUS, PARENT, u32(0) + b"\x00"), obj(bp.BUS, OTHER_BUS, u32(PARENT) + u32(GEAR))]
    objects += chain(1, GATE_1, SECRET_1) + chain(2, GATE_2, SECRET_2)
    objects += [obj(bp.FX_SHARED, GEAR, b"\x6e\x00gear"),
                obj(bp.FX_OWN, GATE_1, b"\x6d\x00" + u32(fnv("P1_NoiseFloor")) + b"\x01"),
                obj(bp.FX_OWN, GATE_2, b"\x6d\x00" + u32(fnv("P2_NoiseFloor")) + b"\x01")]
    params = [(SHARED_PARAM, -48.0), (SECRET_1, 100.0), (SECRET_2, 100.0)]
    for n in (1, 2):
        params += [(fnv("Mixer_Player%d" % n), 100.0), (fnv("P%d_NoiseFloor" % n), -90.0),
                   (fnv("P%d_Instrument_Volume" % n), 50.0 + n)]
    # One state group with a transition, one switch group with a curve point, then the parameters
    stmg = struct.pack("<fH", -96.0, 256) + u32(1, 9, 0, 1) + b"T" * 12 + u32(1, 8, 7, 1) + b"C" * 12
    stmg += u32(len(params)) + b"".join(struct.pack("<If", *p) for p in sorted(params))
    hirc = u32(len(objects) + count) + b"".join(objects) + extra
    return chunk(b"BKHD", u32(91, 0x50C63A23, 0, 0)) + chunk(b"STMG", stmg) + chunk(b"HIRC", hirc) + \
        chunk(b"ENVS", b"e" * 8)


def core_bank():
    objects = [obj(bp.SOUND, CLICK, b"\x01\x00click")]
    for n in (1, 2):
        src, snd, leaf = 0x99990000 + n, 0xAAAA0000 + n, 0x88880000 + n
        play, stop, plug = 0xBBBB0000 + n, 0xCCCC0000 + n, 0xDDDD0000 + n
        objects += [obj(bp.FX_OWN, src, b"\x02\x00\xc8\x00\x04"),
                    obj(bp.SOUND, snd, b"\x02\x00\xc8\x00" + u32(0, src, 0) + b"\x00\x01\x00" + u32(leaf, 0)),
                    obj(bp.ACTION, play, b"\x03\x04" + u32(snd) + b"\x00"),
                    obj(bp.ACTION, stop, b"\x03\x01" + u32(snd) + b"\x00"),
                    obj(bp.ACTION, plug, b"\x03\x04" + u32(CLICK) + b"\x00"),
                    obj(bp.EVENT, fnv("Play_Player%d_Input" % n), u32(2, plug, play)),
                    obj(bp.EVENT, fnv("Stop_Player%d_Input" % n), u32(1, stop)),
                    obj(bp.EVENT, fnv("P%d_ToneCable_PlugIn" % n), u32(1, plug)),
                    obj(bp.EVENT, fnv("P%d_ToneCable_UnPlug" % n), u32(1, plug))]
    return chunk(b"BKHD", u32(91, 0xE1C5A72C, 0, 0, 0, 0, 0)) + chunk(b"DIDX", b"d" * 12) + \
        chunk(b"DATA", b"w" * 40) + chunk(b"HIRC", u32(len(objects)) + b"".join(objects)) + chunk(b"STID", b"s" * 9)


SETTINGS = {"Static": {"ToneManager": {"Tones": [], "audio_nodes": [
    {"name": "Player_%d" % n,
     "audio_node_mono": [{"name": "EffectsPlayer%d" % n, "id": fnv("EffectsPlayer%d" % n)}],
     "audio_node_stereo": [{"name": "StEffects_P%d_1" % n, "id": fnv("StEffects_P%d_1" % n)}]} for n in (1, 2)]}}}


class Reading(unittest.TestCase):
    def test_hash(self):
        # The game's own numbers for names its settings give (tonemanager.database.json)
        self.assertEqual(fnv("EffectsPlayer1"), 1579336107)
        self.assertEqual(fnv("StEffects_P2_1"), 2579801715)

    def test_round_trip(self):
        for data in (init_bank(), core_bank()):
            self.assertEqual(bp.Bank(data).bytes(), data)

    def test_parameters_read(self):
        bank = bp.Bank(init_bank())
        self.assertEqual(len(bank.params), 9)
        self.assertEqual(bank.params, sorted(bank.params))
        self.assertEqual(dict(bank.params)[fnv("P2_Instrument_Volume")], 52.0)

    def test_broken_banks(self):
        for data in (b"", b"RIFF" + u32(0), init_bank()[:-3], init_bank(extra=b"\x02\x05", count=1)):
            with self.assertRaises(bp.BankError):
                bp.Bank(data)
        stmg_short = chunk(b"BKHD", u32(91)) + chunk(b"STMG", struct.pack("<fH", 0, 0) + u32(0, 0, 5))
        with self.assertRaises(bp.BankError):
            bp.Bank(stmg_short)


class Plan(unittest.TestCase):
    def setUp(self):
        self.init, self.core = bp.Bank(init_bank()), bp.Bank(core_bank())
        self.plans = bp.plan(self.init, self.core)

    def test_source_set(self):
        src = self.plans["source"]
        self.assertEqual(src["buses"], [fnv("Player_2"), fnv("StEffects_P2_1"), fnv("EffectsPlayer2"), 0x88880002])
        self.assertEqual(src["effects"], [GATE_2])  # the gear is shared: any bus may use it
        self.assertEqual(set(src["params"]), {fnv("Mixer_Player2"), SECRET_2, fnv("P2_NoiseFloor"),
                                              fnv("P2_Instrument_Volume")})  # not the one both chains read
        self.assertEqual(src["sounds"], [0xAAAA0002])
        self.assertEqual(src["sources"], [0x99990002])
        self.assertEqual(src["actions"], [0xDDDD0002, 0xBBBB0002, 0xCCCC0002])  # the shared one once

    def test_numbers(self):
        p3 = self.plans[3]
        self.assertEqual(p3["init"][fnv("Player_2")], fnv("Player_3"))
        self.assertEqual(p3["init"][fnv("EffectsPlayer2")], fnv("EffectsPlayer3"))
        self.assertEqual(p3["params"][fnv("P2_NoiseFloor")], fnv("P3_NoiseFloor"))
        self.assertEqual(p3["core"][fnv("Play_Player2_Input")], fnv("Play_Player3_Input"))
        self.assertEqual(p3["init"][0x88880002], bp.unnamed(3, 0x88880002))
        new = [n for p in (3, 4) for part in ("init", "params", "core") for n in self.plans[p][part].values()]
        self.assertEqual(len(new), len(set(new)))
        self.assertFalse(set(new) & (self.init.ids() | self.core.ids()))

    def test_number_taken(self):
        taken = init_bank(extra=obj(bp.BUS, fnv("EffectsPlayer3"), u32(PARENT)), count=1)
        with self.assertRaises(bp.BankError):
            bp.plan(bp.Bank(taken), self.core)

    def test_missing_pieces(self):
        no_player = init_bank().replace(u32(fnv("Player_2")), u32(0x12345678))
        with self.assertRaises(bp.BankError):
            bp.plan(bp.Bank(no_player), self.core)
        no_event = core_bank().replace(u32(fnv("Stop_Player2_Input")), u32(0x12345678))
        with self.assertRaises(bp.BankError):
            bp.plan(self.init, bp.Bank(no_event))

    def test_buses_of_another_shape(self):
        """A bus with no parent in it is refused as a bank is, and one under itself does not go on for ever."""
        with self.assertRaises(bp.BankError):
            bp.plan(bp.Bank(init_bank(extra=obj(bp.BUS, 0x12121212, b""), count=1)), self.core)
        top = u32(fnv("Player_2"))
        own = bp.Bank(init_bank().replace(top + u32(PARENT), top + top))
        self.assertEqual(bp.subtree(own, fnv("Player_2")), bp.subtree(self.init, fnv("Player_2")))


class Make(unittest.TestCase):
    def setUp(self):
        self.init, self.core, self.report = bp.make(init_bank(), core_bank())

    def test_originals_kept(self):
        # Every object and parameter the banks had is there as it was, in its place
        before, after = bp.Bank(init_bank()), bp.Bank(self.init)
        self.assertEqual(after.objects[:len(before.objects)], before.objects)
        self.assertTrue(set(before.params) <= set(after.params))
        before, after = bp.Bank(core_bank()), bp.Bank(self.core)
        self.assertEqual(after.objects[:len(before.objects)], before.objects)
        self.assertEqual([c for c in after.chunks if c[0] != b"HIRC"], [c for c in before.chunks if c[0] != b"HIRC"])

    def test_copies(self):
        init, core = bp.Bank(self.init), bp.Bank(self.core)
        self.assertEqual(init.params, sorted(init.params))
        self.assertEqual(len(init.params), 9 + 2 * 4)
        for n in (3, 4):
            leaf, gate, secret = bp.unnamed(n, 0x88880002), bp.unnamed(n, GATE_2), bp.unnamed(n, SECRET_2)
            self.assertEqual(init.find(fnv("Player_%d" % n))[2],
                             u32(PARENT) + b"\x01\x1c" + u32(SHARED_PARAM, fnv("Mixer_Player%d" % n)))
            self.assertEqual(init.find(fnv("StEffects_P%d_1" % n))[2], u32(fnv("Player_%d" % n)) + b"\x00" + u32(GEAR))
            self.assertEqual(init.find(leaf)[2],
                             u32(fnv("EffectsPlayer%d" % n)) + b"\x02" + u32(gate) + b"\x00" + u32(secret) + b"\x07")
            self.assertEqual(init.find(gate)[2], b"\x6d\x00" + u32(fnv("P%d_NoiseFloor" % n)) + b"\x01")
            params = dict(init.params)
            self.assertEqual(params[fnv("P%d_Instrument_Volume" % n)], 52.0)
            self.assertEqual(params[secret], 100.0)
            snd, src = bp.unnamed(n, 0xAAAA0002), bp.unnamed(n, 0x99990002)
            self.assertEqual(core.find(snd)[2], b"\x02\x00\xc8\x00" + u32(0, src, 0) + b"\x00\x01\x00" + u32(leaf, 0))
            play = core.find(fnv("Play_Player%d_Input" % n))[2]
            self.assertEqual(play, u32(2, bp.unnamed(n, 0xDDDD0002), bp.unnamed(n, 0xBBBB0002)))
            self.assertEqual(core.find(bp.unnamed(n, 0xBBBB0002))[2], b"\x03\x04" + u32(snd) + b"\x00")
            self.assertEqual(core.find(bp.unnamed(n, 0xDDDD0002))[2], b"\x03\x04" + u32(CLICK) + b"\x00")

    def test_parents_first(self):
        init = bp.Bank(self.init)
        seen = set()
        for kind, oid, body in init.objects:
            if kind == bp.BUS and oid != PARENT:
                self.assertIn(struct.unpack_from("<I", body, 0)[0], seen)
            seen.add(oid)

    def test_no_number_of_player_2_in_a_copy(self):
        init, core = bp.Bank(self.init), bp.Bank(self.core)
        src = bp.plan(bp.Bank(init_bank()), bp.Bank(core_bank()))["source"]
        old = set(src["buses"] + src["effects"] + src["params"] + src["sounds"] + src["sources"] + src["actions"] +
                  src["events"])
        n_init, n_core = len(bp.Bank(init_bank()).objects), len(bp.Bank(core_bank()).objects)
        for kind, oid, body in init.objects[n_init:] + core.objects[n_core:]:
            self.assertEqual(bp.refs(body, old), [])

    def test_again_changes_nothing(self):
        init, core, report = bp.make(self.init, self.core)
        self.assertEqual((init, core), (self.init, self.core))
        self.assertIn("already", report)

    def test_report(self):
        self.assertIn("4 buses, 1 effects, 4 parameters, 1 sounds with 1 sources, 4 events with 3 actions",
                      self.report)

    def test_show(self):
        out = io.StringIO()
        bp.show(init_bank(), core_bank(), out)
        self.assertIn("%08x Play_Player2_Input" % fnv("Play_Player2_Input"), out.getvalue())
        self.assertIn("%08x" % fnv("Play_Player4_Input"), out.getvalue())


class Nodes(unittest.TestCase):
    def test_added(self):
        s = json.loads(json.dumps(SETTINGS))
        self.assertEqual(bp.add_nodes(s), 2)
        nodes = s["Static"]["ToneManager"]["audio_nodes"]
        self.assertEqual([n["name"] for n in nodes], ["Player_1", "Player_2", "Player_3", "Player_4"])
        self.assertEqual(nodes[3]["audio_node_mono"], [{"name": "EffectsPlayer4", "id": fnv("EffectsPlayer4")}])
        self.assertEqual(nodes[2]["audio_node_stereo"], [{"name": "StEffects_P3_1", "id": fnv("StEffects_P3_1")}])
        self.assertEqual(nodes[:2], SETTINGS["Static"]["ToneManager"]["audio_nodes"])
        self.assertEqual(bp.add_nodes(s), 0)

    def test_numbers_match_the_banks(self):
        s = json.loads(json.dumps(SETTINGS))
        bp.add_nodes(s)
        init = bp.Bank(bp.make(init_bank(), core_bank())[0])
        for node in s["Static"]["ToneManager"]["audio_nodes"]:
            for key in ("audio_node_mono", "audio_node_stereo"):
                self.assertEqual(init.find(node[key][0]["id"])[0], bp.BUS)

    def test_unknown_bus(self):
        s = json.loads(json.dumps(SETTINGS))
        s["Static"]["ToneManager"]["audio_nodes"][1]["audio_node_mono"][0]["id"] = 5
        with self.assertRaises(bp.BankError):
            bp.add_nodes(s)


class RealBanks(unittest.TestCase):
    """The game's own banks: what the copies are made of, and that nothing else of the banks changes."""

    def setUp(self):
        d = os.environ.get("RS_TEST_BANKS", "")
        self.paths = [os.path.join(d, n) for n in ("init.bnk", "core.bnk")]
        if not d or not all(os.path.isfile(p) for p in self.paths):
            self.skipTest("no init.bnk and core.bnk (set RS_TEST_BANKS to their folder)")

    def test_make(self):
        init_in, core_in = (bp.read(p) for p in self.paths)
        init_out, core_out, report = bp.make(init_in, core_in)
        self.assertIn("7 buses, 4 effects, 12 parameters, 1 sounds with 1 sources, 4 events with 6 actions", report)
        for before, after in ((bp.Bank(init_in), bp.Bank(init_out)), (bp.Bank(core_in), bp.Bank(core_out))):
            self.assertEqual(after.objects[:len(before.objects)], before.objects)
            self.assertEqual([c for c in after.chunks if c[0] not in (b"HIRC", b"STMG")],
                             [c for c in before.chunks if c[0] not in (b"HIRC", b"STMG")])
        self.assertEqual(len(bp.Bank(init_out).objects), len(bp.Bank(init_in).objects) + 2 * 11)
        self.assertEqual(len(bp.Bank(core_out).objects), len(bp.Bank(core_in).objects) + 2 * 12)
        self.assertEqual(bp.make(init_out, core_out)[:2], (init_out, core_out))


if __name__ == "__main__":
    unittest.main()
