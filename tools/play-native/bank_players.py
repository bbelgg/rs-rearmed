#!/usr/bin/env python3
"""Players 3 and 4 in the game's sound data: copies of the two sound banks and of the tone manager's settings in
which Player 2's sound exists twice more, made from the user's own files.

    bank_players.py show INIT.bnk CORE.bnk              print what would be copied, write nothing
    bank_players.py make INIT.bnk CORE.bnk OUT_DIR      write OUT_DIR/init.bnk and OUT_DIR/core.bnk
    bank_players.py nodes TONEMANAGER.json              print the settings file with the two players added

The game is made for two players, and so is its sound. What one player has of their own is small:

  * init.bnk: a chain of seven mixer buses, from the bus the guitar's sound enters to the one named Player_N,
    with the two buses a tone's effects are put on at run time (EffectsPlayerN, StEffects_PN_1); a few effects
    that belong to one bus alone (meters, a gate); and game parameters (Mixer_PlayerN, PN_NoiseFloor,
    PN_Instrument_Volume, ...).
  * core.bnk: the sound that plays the guitar's input (the Audio Input source) into that chain, and the events
    that start and stop it (Play_PlayerN_Input, Stop_PlayerN_Input) and sound the cable (PN_ToneCable_PlugIn,
    PN_ToneCable_UnPlug).
  * manifests/tonemanager.database.json: an entry of ToneManager.audio_nodes that names the two effects buses.

The gear (every amp, pedal and cabinet: effects any bus may use) and the rest of the mix are shared. So a third
and a fourth player need only that much again, and get the game's own tones, each their own.

Player 2 is the one copied: Player 1 has extras a player doesn't need (the tone balance of the Tone Designer).
An object of the sound engine is known by a number, the FNV-1 hash of its name in lower case, and the game asks for
events and parameters by name. So what the game names gets the number of the same name for the new player
(Play_Player3_Input), and what it never names gets a number of its own. A copy refers to the copies: every number
of the copied set inside a copied object is changed to the new one, and no other byte.

Nothing of the game is in this file: the objects are found in the user's banks by their names and by what refers
to what. Nothing uses the copies until the game is told of a third player; a game that isn't plays as before.
"""
import json
import os
import struct
import sys

SOURCE = 2          # the player copied
PLAYERS = (3, 4)    # the players made

BUS, AUX_BUS = 8, 20
SOUND, ACTION, EVENT = 2, 3, 4
FX_SHARED, FX_OWN = 18, 19

# What the game or its settings name, with %d the player. The first is the top of a player's chain of buses.
TOP_BUS = "Player_%d"
BUSES = ("EffectsPlayer%d", "StEffects_P%d_1")
PARAMS = ("Mixer_Player%d", "P%d_NoiseFloor", "P%d_Instrument_Volume", "P%d_Meter_Tone_Balance_Return",
          "P%d_Streak_Chord_Count", "P%d_Streak_Hit_Count", "P%d_Streak_Miss", "P%d_Streak_Note_Count",
          "P%d_Streak_Phrase_Count")
EVENTS = ("Play_Player%d_Input", "Stop_Player%d_Input", "P%d_ToneCable_PlugIn", "P%d_ToneCable_UnPlug")


class BankError(Exception):
    """A bank that isn't laid out as the game's are."""


def fnv(name):
    """The sound engine's number for a name."""
    h = 2166136261
    for c in name.lower().encode():
        h = (h * 16777619) & 0xFFFFFFFF
        h ^= c
    return h


def unnamed(player, old):
    """A number for the copy of an object the game never names."""
    return fnv("rs-rearmed player %d of %08x" % (player, old))


class Bank:
    """A sound bank: its chunks in order, the objects of HIRC and the game parameters of STMG taken apart."""

    def __init__(self, data):
        self.chunks = []    # [tag, bytes]; HIRC's and STMG's bytes are made again by bytes()
        self.objects = []   # [type, id, body after the id]
        self.params = None  # [(id, default)] in STMG, sorted by id as the bank has them
        o = 0
        while o < len(data):
            if o + 8 > len(data):
                raise BankError("a chunk header cut short at %d" % o)
            tag, size = struct.unpack_from("<4sI", data, o)
            body = data[o + 8:o + 8 + size]
            if len(body) != size:
                raise BankError("chunk %r cut short" % tag)
            if tag == b"HIRC":
                self._read_objects(body)
            elif tag == b"STMG":
                self._read_settings(body)
            self.chunks.append([tag, body])
            o += 8 + size
        if not self.chunks or self.chunks[0][0] != b"BKHD":
            raise BankError("not a sound bank")

    def _read_objects(self, body):
        (count,) = struct.unpack_from("<I", body, 0)
        o = 4
        for _ in range(count):
            if o + 9 > len(body):
                raise BankError("an object cut short at %d" % o)
            kind, size = struct.unpack_from("<BI", body, o)
            if size < 4 or o + 5 + size > len(body):
                raise BankError("an object cut short at %d" % o)
            (oid,) = struct.unpack_from("<I", body, o + 5)
            self.objects.append([kind, oid, body[o + 9:o + 5 + size]])
            o += 5 + size
        if o != len(body):
            raise BankError("HIRC has %d bytes after its objects" % (len(body) - o))

    def _read_settings(self, body):
        # Volume threshold, voice limit; state groups with their transitions; switch groups with their curves; then
        # the game parameters, a number and a default each, which end the chunk.
        try:
            o = 6
            for step in (12, 12):
                (groups,) = struct.unpack_from("<I", body, o)
                o += 4
                for _ in range(groups):
                    (items,) = struct.unpack_from("<I", body, o + 8)
                    o += 12 + items * step
            (count,) = struct.unpack_from("<I", body, o)
        except struct.error:
            raise BankError("STMG cut short") from None
        if o + 4 + count * 8 != len(body):
            raise BankError("STMG isn't laid out as the game's (its parameters don't end the chunk)")
        self._settings_head = body[:o]
        self.params = [struct.unpack_from("<If", body, o + 4 + 8 * i) for i in range(count)]

    def ids(self):
        return {oid for _, oid, _ in self.objects}

    def find(self, oid):
        for obj in self.objects:
            if obj[1] == oid:
                return obj
        return None

    def bytes(self):
        out = []
        for tag, body in self.chunks:
            if tag == b"HIRC":
                body = struct.pack("<I", len(self.objects)) + b"".join(
                    struct.pack("<BII", kind, len(rest) + 4, oid) + rest for kind, oid, rest in self.objects)
            elif tag == b"STMG":
                body = self._settings_head + struct.pack("<I", len(self.params)) + b"".join(
                    struct.pack("<If", *p) for p in self.params)
            out.append(tag + struct.pack("<I", len(body)) + body)
        return b"".join(out)


def add_new(out, values):
    """Appends the values `out` hasn't, in order."""
    for v in values:
        if v not in out:
            out.append(v)


def refs(body, known):
    """The numbers of `known` in an object's bytes: [(offset, number)]. A field may start at any byte."""
    out = []
    for o in range(len(body) - 3):
        (v,) = struct.unpack_from("<I", body, o)
        if v in known:
            out.append((o, v))
    return out


def renumber(body, mapping):
    """The body with every number of `mapping` changed, and how many were."""
    out = bytearray(body)
    hits = refs(body, mapping)
    last = -4
    for o, v in hits:
        if o < last + 4:
            raise BankError("two numbers to change overlap at %d" % o)
        struct.pack_into("<I", out, o, mapping[v])
        last = o
    return bytes(out), len(hits)


def subtree(bank, top):
    """The buses under `top`, itself first, each parent before its children: a bus starts with its parent."""
    buses = [o for o in bank.objects if o[0] in (BUS, AUX_BUS)]
    if any(len(body) < 4 for _, _, body in buses):
        raise BankError("a bus without its parent")
    out, at = [top], 0
    while at < len(out):  # (one already there: a bus under itself, which no bank of the game has)
        out += [oid for _, oid, body in buses if struct.unpack_from("<I", body, 0)[0] == out[at] and oid not in out]
        at += 1
    return out


def own_set(init, player):
    """What only this player's chain has, in init.bnk: (buses, effects, parameters), as numbers."""
    top = fnv(TOP_BUS % player)
    if not init.find(top) or init.find(top)[0] != BUS:
        raise BankError("no bus %s" % (TOP_BUS % player))
    buses = subtree(init, top)
    inside = set(buses)
    effects = {o[1] for o in init.objects if o[0] in (FX_SHARED, FX_OWN)}
    used = []
    for oid in buses:
        add_new(used, [v for _, v in refs(init.find(oid)[2], effects)])
    # An effect is the chain's own when no object outside it refers to it
    elsewhere = set()
    for kind, oid, body in init.objects:
        if oid not in inside and oid not in used:
            elsewhere |= {v for _, v in refs(body, set(used))}
    own = [fx for fx in used if fx not in elsewhere and init.find(fx)[0] == FX_OWN]
    all_params = {p for p, _ in init.params}
    params = []
    for oid in buses + own:
        add_new(params, [v for _, v in refs(init.find(oid)[2], all_params)])
    return buses, own, params


def plan(init, core, source=SOURCE, players=PLAYERS):
    """What to copy, and to which numbers. Returns {player: {"init": {old: new}, "core": {old: new},
    "params": {old: new}, "events": [...]}} and the source's sets under "source"."""
    other = 1 if source == 2 else 2
    buses, own, params = own_set(init, source)
    _, _, other_params = own_set(init, other)
    params = [p for p in params if p not in other_params]  # what both players' chains read is shared
    have = {p for p, _ in init.params}
    for name in PARAMS:
        p = fnv(name % source)
        if p in have and p not in params:
            params.append(p)

    # core.bnk: the sounds that play into the chain, their sources, and the player's events with their actions
    inside = set(buses)
    sounds = [oid for kind, oid, body in core.objects if kind == SOUND and refs(body, inside)]
    if not sounds:
        raise BankError("no sound plays into Player %d's buses" % source)
    core_fx = {o[1] for o in core.objects if o[0] == FX_OWN}
    sources = []
    for s in sounds:
        add_new(sources, [v for _, v in refs(core.find(s)[2], core_fx)])
    events, actions = [], []
    for name in EVENTS:
        ev = core.find(fnv(name % source))
        if not ev or ev[0] != EVENT or len(ev[2]) < 4:
            raise BankError("no event %s" % (name % source))
        (count,) = struct.unpack_from("<I", ev[2], 0)
        if len(ev[2]) != 4 + 4 * count:
            raise BankError("event %s isn't a list of actions" % (name % source))
        events.append(ev[1])
        named_actions = struct.unpack_from("<%dI" % count, ev[2], 4)
        if any(not core.find(a) or core.find(a)[0] != ACTION for a in named_actions):
            raise BankError("event %s names an action the bank hasn't" % (name % source))
        add_new(actions, named_actions)

    named = {fnv(n % source): n for n in (TOP_BUS,) + BUSES + PARAMS + EVENTS}
    taken = init.ids() | core.ids() | have
    out = {"source": {"buses": buses, "effects": own, "params": params, "sounds": sounds, "sources": sources,
                      "actions": actions, "events": events}}
    for player in players:
        def new(old):
            n = fnv(named[old] % player) if old in named else unnamed(player, old)
            if n in taken or n < 0x10000:
                raise BankError("the number %08x for player %d is taken" % (n, player))
            taken.add(n)
            return n
        out[player] = {"init": {old: new(old) for old in buses + own},
                       "params": {old: new(old) for old in params},
                       "core": {old: new(old) for old in sources + sounds + actions + events}}
    return out


def apply(init, core, plans, players=PLAYERS):
    """Adds the copies to both banks. Returns how many numbers were changed inside the copies."""
    changed = 0
    for player in players:
        p = plans[player]
        mapping = dict(p["init"])
        mapping.update(p["params"])
        mapping.update(p["core"])
        for bank, olds in ((init, list(p["init"])), (core, list(p["core"]))):
            # In the source's order, after everything the bank has: a parent is before its child, as the bank has
            # them, and the parent the players share is before both
            order = {o[1]: i for i, o in enumerate(bank.objects)}
            for old in sorted(olds, key=order.get):
                kind, _, body = bank.find(old)
                body, n = renumber(body, mapping)
                bank.objects.append([kind, mapping[old], body])
                changed += n
        defaults = dict(init.params)
        init.params = sorted(init.params + [(new, defaults[old]) for old, new in p["params"].items()])
    return changed


def add_nodes(settings, source=SOURCE, players=PLAYERS):
    """ToneManager.audio_nodes of the parsed settings with an entry for each new player, a copy of the source's
    with the new buses' names and numbers. Returns how many were added (0: they are there)."""
    nodes = settings["Static"]["ToneManager"]["audio_nodes"]
    src = next((n for n in nodes if n.get("name") == TOP_BUS % source), None)
    if src is None:
        raise BankError("the settings have no %s" % (TOP_BUS % source))
    by_id = {fnv(b % source): b for b in BUSES}
    added = 0
    for player in players:
        if any(n.get("name") == TOP_BUS % player for n in nodes):
            continue
        node = json.loads(json.dumps(src))
        node["name"] = TOP_BUS % player
        for key in ("audio_node_mono", "audio_node_stereo"):
            for bus in node.get(key, []):
                if bus["id"] not in by_id:
                    raise BankError("%s of %s is no bus of the player's" % (key, src["name"]))
                bus["name"] = by_id[bus["id"]] % player
                bus["id"] = fnv(bus["name"])
        nodes.append(node)
        added += 1
    return added


def has_players(init, players=PLAYERS):
    return all(init.find(fnv(TOP_BUS % p)) for p in players)


def make(init_bytes, core_bytes):
    """The two banks with players 3 and 4: (init, core, report). A bank that has them is returned as it is."""
    init, core = Bank(init_bytes), Bank(core_bytes)
    if init.params is None:
        raise BankError("the first bank has no STMG: not init.bnk")
    if has_players(init):
        return init_bytes, core_bytes, "the banks have players %d and %d already" % PLAYERS
    if init.bytes() != init_bytes or core.bytes() != core_bytes:
        raise BankError("a bank doesn't come out as it went in")  # nothing is written from a reading that loses bytes
    plans = plan(init, core)
    changed = apply(init, core, plans)
    src = plans["source"]
    report = ("players %d and %d: %d buses, %d effects, %d parameters, %d sounds with %d sources, %d events with "
              "%d actions, %d numbers changed in the copies" % (
                  PLAYERS + (len(src["buses"]), len(src["effects"]), len(src["params"]), len(src["sounds"]),
                             len(src["sources"]), len(src["events"]), len(src["actions"]), changed)))
    return init.bytes(), core.bytes(), report


def show(init_bytes, core_bytes, out=sys.stdout):
    init, core = Bank(init_bytes), Bank(core_bytes)
    plans = plan(init, core)
    names = {fnv(n % SOURCE): n % SOURCE for n in (TOP_BUS,) + BUSES + PARAMS + EVENTS}
    for title, key, mapkey in (("buses", "buses", "init"), ("effects of the chain's own", "effects", "init"),
                               ("parameters", "params", "params"), ("sources", "sources", "core"),
                               ("sounds", "sounds", "core"), ("actions", "actions", "core"),
                               ("events", "events", "core")):
        print("%s:" % title, file=out)
        for old in plans["source"][key]:
            print("  %08x %-30s -> %s" % (old, names.get(old, ""), "  ".join(
                "%08x" % plans[p][mapkey][old] for p in PLAYERS)), file=out)


def read(path):
    with open(path, "rb") as f:
        return f.read()


def main(argv):
    try:
        if len(argv) == 4 and argv[1] == "show":
            show(read(argv[2]), read(argv[3]))
        elif len(argv) == 5 and argv[1] == "make":
            init, core, report = make(read(argv[2]), read(argv[3]))
            os.makedirs(argv[4], exist_ok=True)
            for name, data in (("init.bnk", init), ("core.bnk", core)):
                with open(os.path.join(argv[4], name), "wb") as f:
                    f.write(data)
            print(report)
        elif len(argv) == 3 and argv[1] == "nodes":
            settings = json.loads(read(argv[2]).decode("utf-8"))
            add_nodes(settings)
            json.dump(settings, sys.stdout, indent=1)
        else:
            sys.exit(__doc__.split("\n\n")[1])
    except BankError as e:
        sys.exit("bank_players: %s" % e)


if __name__ == "__main__":
    main(sys.argv)
