#!/usr/bin/env python3
"""The menu overlay (Direct Connect, Enumerate, Exit Game, Multiplayer's notice, the lists' scroll bars,
RS Re-ARMed's options in Adv Display Settings): a small patch archive made from the user's own cache.psarc and
static.psarc.

    cache_overlay.py make GAME_DIR [EDITION]     write GAME_DIR/Update/patcharchives.psarc (or remove it: nothing
                                                 to change)
    cache_overlay.py players GAME_DIR [EDITION]  make it again when players 3 and 4 were switched on or off since
    cache_overlay.py show CACHE.psarc [EDITION]  print what the overlay would change, write nothing (with the
                                                 static.psarc beside it: static_of)
    EDITION                                      the game's: mac (when not given) or learn-play

The game's cable screen ("HOW WOULD YOU LIKE TO CONNECT?") offers a real tone cable, a microphone or no input.
The game code also handles a fourth button, "othercable" (Direct Connect: any audio interface), and a fourth
value of the INPUT slider, but the menu data leaves both out. They are menu entries in two JSON files inside
cache.psarc (manifests/ui_menu_pillar_startup.database.json and manifests/ui_menu_pillar_mission.database.json,
in one of its cacheN.7z archives).

The main menu's SHOP can't work offline: the game checks the Steam overlay before it opens the Shop and, with
the overlay off, shows a notice instead. So the entry (manifests/ui_menu_pillar_main.database.json) becomes
ENUMERATE, in second place, its OnSelect left as it is, and the notice (row 36675 of localization/maingame.csv,
all languages) says what now happens: the offline Steam layer takes the overlay check as the press, brings new
songs into the copy and has the game scan dlc/ again (shims/steam/src/enumerate.h). Row 37359, the notice MULTIPLAYER
INPUT SUPPORT, says what two players can use now.

The main menu's UPLAY can't work either: there is no Uplay here. So the same file's entry becomes EXIT GAME, the
game's own label (row 19651, in every language) and its own action, which the file's help list has too.

Learn a Song's scroll bar can be dragged only near the top of the list: the rows of songs below the one in focus
take the clicks on it. Its menu (gfxassets/views/las_songslist.gfx, a Scaleform movie) gives the game the bar's
clickable area; the edit makes that area the bar's whole track, above the rows, by changing a few bytes of its
ActionScript (edit_songs_list). It is the one optional edit: an archive with the movie that can't be read or
rewritten leaves the movie out, not the menu's edits with it. The game's other lists with a scroll bar, the Tone
Designer's among them, are movies of static.psarc with the same script (gfxassets/views/<name>.gfx): they get the
same edit, and the overlay holds them as they are, beside the archives (plan_movies). They are optional too. Most of
the game's lists have no bar at all, Nonstop Play's songs among them: the edit also gives each of those one, where
the lists with a bar have theirs (_edit_bar_shown).

In both editions, Adv Display Settings also lists RS Re-ARMed's picture switches: the overlay adds their buttons to
the menu (manifests/ui_menu_pillar_options.database.json) and their texts to the game's (edit_maingame), and its movie
(gfxassets/views/displaysettings.gfx of static.psarc) greys a row that can't be used and scrolls its list, which no
longer fits (edit_display_settings). The rest is native (tools/ws7/recomp/overrides/mods/menu_options.c), on the Mac
game's own menu code; Learn & Play's list leaves out the renderer and the OpenGL engine (LP_MENU_OPTIONS), and its
native half is win-x86/shims/win32_menu_options.c. On Linux each game has a list of its own, of the switches its
Linux program has, in Linux's words (LINUX_MENU_OPTIONS, LP_LINUX_MENU_OPTIONS).

This makes those edits in the user's own copies of the files and packs each archive that holds them, rewritten
with only those files changed, into the patch container the engine mounts at start when it is there,
<game>/Update/patcharchives.psarc:

    patcharchives.psarc             mounted by the engine at PatchUpdate/
      cache4.7z, cache7.7z, ...     the cache.psarc archives with the changed files (whichever cacheN.7z has them)
      gfxassets/views/<name>.gfx    the static.psarc menu movies with the changed lists

      players/...                   players 3 and 4, unless they are switched off (below)

The engine's own patch layer takes only .new/.delta archives from the container, so the game reads them from
there through a hook: FrontEnd_OpenFile opens PatchUpdate/cacheN.7z or PatchUpdate/gfxassets/views/<name>.gfx
first and the game's own when the overlay has none (rs_mods_overlay_name in
tools/ws7/recomp/overrides/mods/mods_shared.c, both editions). Without the hook the overlay does nothing.

Players 3 and 4 (the setting Players, RS_MODS_PLAYERS: the environment's, else the one in the options.env beside
GAME_DIR, where Settings and switches writes it). Unless that is 2 when the overlay is made, it also holds the game's sound
for a third and a fourth player (bank_players.py, next to this file, which says what that is), made from the user's own
audio.psarc and cache.psarc:

      players/audio/mac/init.bnk    the two sound banks with Player 2's sound twice more (Learn & Play's in
      players/audio/mac/core.bnk    players/audio/windows/)
      players/cacheN.7z             the overlay's archive (or the game's) that has
                                    manifests/tonemanager.database.json, with the two players in ToneManager.audio_nodes
                                    and, where the same archive has the Multiplayer menus (the game's does), the
                                    options' pages for players 3 and 4 (edit_players_options) and an entry for each
                                    in what a song keeps for a player (edit_players_session)
                                    and, where it has the Learn a Song menus, their page of the results after a song
                                    (edit_players_review)
                                    and, where it has the options' menus, the mixer's rows for their volumes
                                    (edit_players_mixer)
                                    and, where it has Learn a Song's menus, a button for each on a song's page that
                                    lists the arrangements for them (edit_players_arrangements)
      gfxassets/views/mixermenu.gfx the mixer's movie of static.psarc with room for those rows (edit_mixer); without it
                                    the mixer gets no rows for them
      gfxassets/views/mp_main.gfx   the Multiplayer menu's movie with its locked entries grey (edit_multiplayer)
      gfxassets/views/pausemenu.gfx a song's pause menu's movie with a small tuner for each of them (edit_pause)
      gfxassets/views/tunermenu.gfx the tuner's movie, whose lines of a tuning are written again for players 3 and 4
                                    (edit_tuner)
      gfxassets/views/dialog.gfx    the panel of the players' names, with theirs too and each where the pause menu
                                    of a song for them has it (edit_names)

and, beside it, Update/game_split.psarc: base/game_split.psarc with players 3 and 4 in the scene of a song for several
(edit_players_scene), which the game gets in that file's place (players_scene.c).

The game opens these in place of its own only when it runs with the same switch (rs_mods_players_name, beside
rs_mods_overlay_name); without it they are never read. When they can't be made (no audio.psarc, banks that aren't
the game's) the overlay is made without them, with a line saying why. An overlay made again without the switch has
none. GAME_DIR/.rearmed/overlay-players is there when the overlay was made with the switch, so that a start can tell
whether it has to be made again: the Mac launcher runs `players` then (launch.sh), Linux's start does the same
(linux/install/rs_install.py), and so does Learn & Play's (`players GAME_DIR learn-play`, win-x86/app/lp_main.c; on
Linux its start, linux/install/rs_lp.py).

cache.psarc itself is never written, so a modded cache works too: files that already have the entries are left
as they are, and with nothing to change there is no overlay. Both editions use it (gamefiles.py runs it after a copy
or refresh of the game files). Nothing of the game is in this file: the archives are read and written here.

Standard library only (any Python 3.9+); the archive tables are AES-encrypted, done with /usr/bin/openssl, with
the key read from the player's own game (psarc_key.py, next to this file).
"""
import hashlib
import json
import lzma
import os
import re
import struct
import subprocess
import sys
import zlib

# Run with python3 -I, so the folder is not on the path by itself.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import psarc_key  # noqa: E402
del sys.path[0]

# --- psarc -------------------------------------------------------------------------------------------------

PSARC_VERSION = 0x00010004
BLOCK = 0x10000
FLAG_TOC_ENCRYPTED = 4
ENTRY_SIZE = 30


class Unsupported(Exception):
    """An archive this module cannot read (the overlay is then left out; the game runs without it)."""


def _toc_crypt(data, decrypt, near=()):
    """A table of contents de- or encrypted with the game's key (psarc_key.py: found near the archive NEAR, in
    the player's game). Reading one of the game's archives also tells the IV that writing needs."""
    try:
        key = psarc_key.toc_key(*near)
        if decrypt:
            psarc_key.table_iv(data[:16], key)
            return psarc_key.crypt_toc(data, True, key)
        _learn_iv(near, key)
        return psarc_key.crypt_toc(data, False, key, psarc_key.toc_iv())
    except psarc_key.NoKey as e:
        raise Unsupported(str(e))
    except (OSError, subprocess.CalledProcessError) as e:
        raise Unsupported("openssl failed: %s" % e)


def _learn_iv(near, key):
    """The IV comes from a game archive read earlier; when none was (a cache.psarc some tool wrote without
    encryption), from another archive in the folders of NEAR."""
    for start in near:
        folder = start if os.path.isdir(start) else os.path.dirname(os.path.abspath(start))
        try:
            names = sorted(n for n in os.listdir(folder) if n.lower().endswith(".psarc"))
        except OSError:
            continue
        for name in names:
            try:
                with open(os.path.join(folder, name), "rb") as f:
                    hdr = f.read(48)
            except OSError:
                continue
            if (len(hdr) == 48 and hdr[:4] == b"PSAR" and struct.unpack(">I", hdr[28:32])[0] & FLAG_TOC_ENCRYPTED
                    and psarc_key.table_iv(hdr[32:], key)):
                return


class Psarc:
    """A psarc archive: names (entry 0 is the list of names) and the data of an entry by name."""

    def __init__(self, path):
        self.f = open(path, "rb")
        try:
            self._open(path)
        except BaseException:
            self.f.close()
            raise

    def _open(self, path):
        hdr = self.f.read(32)
        if len(hdr) < 32 or hdr[:4] != b"PSAR":
            raise Unsupported("%s is not a psarc archive" % path)
        _, _, comp, toc_len, ent_size, n, self.block, flags = struct.unpack(">4sI4sIIIII", hdr)
        if comp != b"zlib" or ent_size != ENTRY_SIZE:
            raise Unsupported("%s: psarc kind %r/%d" % (path, comp, ent_size))
        toc = self.f.read(toc_len - 32)
        if flags & FLAG_TOC_ENCRYPTED:
            toc = _toc_crypt(toc, True, (path,))
        self.entries = []
        for i in range(n):
            e = toc[i * ent_size:(i + 1) * ent_size]
            self.entries.append((struct.unpack(">I", e[16:20])[0], int.from_bytes(e[20:25], "big"),
                                 int.from_bytes(e[25:30], "big")))
        zb = 2 if self.block <= 0x10000 else 3 if self.block <= 0x1000000 else 4
        zt = toc[n * ent_size:]
        self.zsizes = [int.from_bytes(zt[i:i + zb], "big") for i in range(0, len(zt) - zb + 1, zb)]
        self.names = self._read(self.entries[0]).decode("utf-8", "replace").split("\n") if n else []
        self.index = {name: i + 1 for i, name in enumerate(self.names)}

    def close(self):
        self.f.close()

    def _read(self, entry):
        zi, length, offset = entry
        self.f.seek(offset)
        out = bytearray()
        while len(out) < length:
            z = self.zsizes[zi] or self.block
            zi += 1
            chunk = self.f.read(z)
            want = min(self.block, length - len(out))
            if len(chunk) != want:
                try:
                    chunk = zlib.decompress(chunk)
                except zlib.error:
                    pass  # a stored block
            out += chunk
        return bytes(out[:length])

    def read(self, name):
        return self._read(self.entries[self.index[name]])


def write_psarc(files, near=()):
    """A psarc (bytes) with FILES, [(name, data)]: zlib blocks of 64 KiB, encrypted table, entry 0 the names.
    NEAR: the game's archives it is made for (the key and the IV come from the game: _toc_crypt)."""
    names = [n for n, _ in files]
    datas = [b"\n".join(n.encode() for n in names)] + [d for _, d in files]
    hashes = [bytes(16)] + [hashlib.md5(n.encode()).digest() for n in names]
    blocks = []
    for d in datas:
        bl = []
        for i in range(0, len(d), BLOCK) if d else [0]:
            raw = d[i:i + BLOCK]
            z = zlib.compress(raw, 9)
            if len(z) < len(raw):
                bl.append((len(z), z))
            else:  # stored; a whole raw block is written with size 0
                bl.append((0 if len(raw) == BLOCK else len(raw), raw))
        blocks.append(bl)
    n_blocks = sum(len(b) for b in blocks)
    toc_len = 32 + len(datas) * ENTRY_SIZE + n_blocks * 2
    toc, ztab, zi, pos = bytearray(), bytearray(), 0, toc_len
    for h, d, bl in zip(hashes, datas, blocks):
        toc += h + struct.pack(">I", zi) + len(d).to_bytes(5, "big") + pos.to_bytes(5, "big")
        for z, b in bl:
            ztab += z.to_bytes(2, "big")
            pos += len(b)
        zi += len(bl)
    toc = _toc_crypt(bytes(toc + ztab), False, near)
    out = bytearray(struct.pack(">4sI4sIIIII", b"PSAR", PSARC_VERSION, b"zlib", toc_len, ENTRY_SIZE, len(datas),
                                BLOCK, FLAG_TOC_ENCRYPTED))
    out += toc
    for bl in blocks:
        for _, b in bl:
            out += b
    return bytes(out)


# --- 7z (reading only: LZMA, LZMA2 and stored streams, one coder per folder) --------------------------------

SIG = b"7z\xbc\xaf\x27\x1c"


def _num(b, i):
    """7z's variable-length number at b[i]: (value, next offset)."""
    first = b[i]
    i += 1
    mask, val = 0x80, 0
    for n in range(8):
        if not first & mask:
            return val | ((first & (mask - 1)) << (8 * n)), i
        val |= b[i] << (8 * n)
        i += 1
        mask >>= 1
    return val, i


def _bits(b, i, n):
    """A 7z bit vector of N items (with its all-defined byte): (list of bools, next offset)."""
    if b[i]:
        return [True] * n, i + 1
    i += 1
    out = [bool(b[i + k // 8] & (0x80 >> (k % 8))) for k in range(n)]
    return out, i + (n + 7) // 8


def _decode(coder, props, data, size):
    if coder == b"\x00":
        return data[:size]
    if coder == b"\x03\x01\x01" and len(props) == 5:
        d = props[0]
        f = {"id": lzma.FILTER_LZMA1, "lc": d % 9, "lp": (d // 9) % 5, "pb": d // 45,
             "dict_size": struct.unpack("<I", props[1:5])[0]}
    elif coder == b"\x21" and len(props) == 1:
        p = props[0]
        dict_size = 0xFFFFFFFF if p == 40 else (2 | (p & 1)) << (p // 2 + 11)
        f = {"id": lzma.FILTER_LZMA2, "dict_size": min(dict_size, 1 << 30)}
    else:
        raise Unsupported("7z coder %s" % coder.hex())
    try:
        out = lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[f]).decompress(data, size)
    except lzma.LZMAError as e:
        raise Unsupported("7z data: %s" % e)
    if len(out) < size:
        raise Unsupported("7z data: short stream")
    return out


class SevenZip:
    """The files of a 7z archive (bytes): names, and the data of a file by name."""

    def __init__(self, data):
        if data[:6] != SIG:
            raise Unsupported("not a 7z archive")
        off, size = struct.unpack("<QQ", data[12:28])
        self.d = data
        self.files = {}  # name -> (folder, offset in the folder's output, size)
        self._out = {}
        try:
            self._header(data[32 + off:32 + off + size])
        except (IndexError, struct.error) as e:
            raise Unsupported("7z header: %s" % e)

    def _header(self, h):
        while h[0] == 0x17:  # an encoded (packed) header
            pack, folders, _, _ = self._streams(h, 1)
            h = self._unpack(pack, folders, 0)
        if h[0] != 0x01:
            raise Unsupported("7z header kind %d" % h[0])
        i = 1
        if h[i] == 0x02:  # archive properties
            raise Unsupported("7z archive properties")
        if h[i] == 0x03:  # additional streams
            raise Unsupported("7z additional streams")
        pack = folders = sub = None
        if h[i] == 0x04:
            pack, folders, sub, i = self._streams(h, i + 1)
        self.pack, self.folders = pack, folders or []
        names, empty = [], []
        self.props = {}  # the file properties as stored (times, attributes, ...), for a rewrite
        if h[i] == 0x05:
            n, i = _num(h, i + 1)
            empty = [False] * n
            while h[i] != 0x00:
                t = h[i]
                size, i = _num(h, i + 1)
                body = h[i:i + size]
                i += size
                self.props[t] = bytes(body)
                if t == 0x0E:  # empty streams: a plain bit vector
                    empty = [bool(body[k // 8] & (0x80 >> (k % 8))) for k in range(n)]
                elif t == 0x11:
                    if body[0] != 0:
                        raise Unsupported("7z external names")
                    names = body[1:].decode("utf-16-le").split("\0")[:n]
        # Non-empty files take the folders' substreams in order.
        nums = sub["num"] if sub else [1] * len(self.folders)
        sizes = sub["sizes"] if sub else [f["unpack"] for f in self.folders]
        streams = []
        k = 0
        for fi, cnt in enumerate(nums):
            o = 0
            for _ in range(cnt):
                streams.append((fi, o, sizes[k]))
                o += sizes[k]
                k += 1
        self.order = names  # every file as stored, empty ones too
        self.solid = any(c != 1 for c in nums)
        s = 0
        for name, is_empty in zip(names, empty or [False] * len(names)):
            key = name.replace("\\", "/")
            if is_empty:
                continue
            self.files[key] = streams[s]
            s += 1

    def _streams(self, h, i):
        pack = folders = sub = None
        while True:
            t = h[i]
            i += 1
            if t == 0x00:
                return pack, folders, sub, i
            if t == 0x06:  # pack info
                pos, i = _num(h, i)
                n, i = _num(h, i)
                sizes = []
                while h[i] != 0x00:
                    if h[i] == 0x09:
                        i += 1
                        for _ in range(n):
                            v, i = _num(h, i)
                            sizes.append(v)
                    elif h[i] == 0x0A:
                        defined, i = _bits(h, i + 1, n)
                        i += 4 * sum(defined)
                    else:
                        raise Unsupported("7z pack info %d" % h[i])
                i += 1
                pack = (pos, sizes)
            elif t == 0x07:  # unpack info: folders
                if h[i] != 0x0B:
                    raise Unsupported("7z folders")
                n, i = _num(h, i + 1)
                if h[i] != 0x00:
                    raise Unsupported("7z external folders")
                i += 1
                folders = []
                for _ in range(n):
                    nc, i = _num(h, i)
                    if nc != 1:
                        raise Unsupported("7z folder with %d coders" % nc)
                    flag = h[i]
                    i += 1
                    cid = h[i:i + (flag & 0x0F)]
                    i += flag & 0x0F
                    if flag & 0x10:
                        raise Unsupported("7z complex coder")
                    props = b""
                    if flag & 0x20:
                        pl, i = _num(h, i)
                        props = h[i:i + pl]
                        i += pl
                    folders.append({"coder": bytes(cid), "props": bytes(props)})
                if h[i] != 0x0C:
                    raise Unsupported("7z folder sizes")
                i += 1
                for f in folders:
                    f["unpack"], i = _num(h, i)
                if h[i] == 0x0A:
                    defined, i = _bits(h, i + 1, len(folders))
                    i += 4 * sum(defined)
                    for f, d in zip(folders, defined):
                        f["crc"] = d
                if h[i] != 0x00:
                    raise Unsupported("7z unpack info %d" % h[i])
                i += 1
            elif t == 0x08:  # substreams
                sub = {"num": [1] * len(folders), "sizes": []}
                have_sizes = False
                while True:
                    s = h[i]
                    i += 1
                    if s == 0x00:
                        break
                    if s == 0x0D:
                        sub["num"] = []
                        for _ in folders:
                            v, i = _num(h, i)
                            sub["num"].append(v)
                    elif s == 0x09:
                        have_sizes = True
                        for fi, f in enumerate(folders):
                            if not sub["num"][fi]:
                                continue
                            tot = 0
                            for _ in range(sub["num"][fi] - 1):
                                v, i = _num(h, i)
                                sub["sizes"].append(v)
                                tot += v
                            sub["sizes"].append(f["unpack"] - tot)
                    elif s == 0x0A:
                        n = sum(c for fi, c in enumerate(sub["num"]) if not (c == 1 and folders[fi].get("crc")))
                        defined, i = _bits(h, i, n)
                        i += 4 * sum(defined)
                    else:
                        raise Unsupported("7z substreams %d" % s)
                if not have_sizes:
                    for fi, f in enumerate(folders):
                        if sub["num"][fi] == 1:
                            sub["sizes"].append(f["unpack"])
            else:
                raise Unsupported("7z streams %d" % t)

    def _unpack(self, pack, folders, fi):
        pos, sizes = pack
        start = 32 + pos + sum(sizes[:fi])
        f = folders[fi]
        return _decode(f["coder"], f["props"], self.d[start:start + sizes[fi]], f["unpack"])

    def names(self):
        return list(self.files)

    def read(self, name):
        fi, o, size = self.files[name]
        if fi not in self._out:
            self._out = {fi: self._unpack(self.pack, self.folders, fi)}
        return self._out[fi][o:o + size]

    def packed(self, fi):
        """The stored (packed) bytes of folder FI."""
        pos, sizes = self.pack
        start = 32 + pos + sum(sizes[:fi])
        return self.d[start:start + sizes[fi]]


def _wnum(v):
    """7z's variable-length number."""
    for n in range(8):
        if v < 1 << (7 * (n + 1)):
            return bytes([((0xFF00 >> n) & 0xFF) | (v >> (8 * n))]) + v.to_bytes(8, "little")[:n]
    return b"\xff" + v.to_bytes(8, "little")


def _lzma1(data):
    f = {"id": lzma.FILTER_LZMA1, "lc": 3, "lp": 0, "pb": 2, "dict_size": 1 << 20}
    return lzma.compress(data, lzma.FORMAT_RAW, filters=[f]), b"\x5d\x00\x00\x10\x00"


def rewrite_7z(data, replace):
    """A 7z archive (bytes) like DATA with the files in REPLACE ({name: bytes}) changed: one LZMA2 stream
    each; every other file keeps its stored stream byte for byte, the files their order, times and
    attributes. The layout is the one the game's own archives have and its 7z reader takes: one file per
    folder, the CRCs in the substreams, the header packed (LZMA). Solid archives are not rewritten."""
    z = SevenZip(data)
    if z.solid:
        raise Unsupported("solid 7z archive")
    by_folder = {fi: name for name, (fi, _, _) in z.files.items()}
    coders, packs, crcs = [], [], []
    for fi, f in enumerate(z.folders):
        name = by_folder[fi]
        if name in replace:
            new = replace[name]
            dict_props = 16  # 1 MiB
            packs.append(lzma.compress(new, lzma.FORMAT_RAW, filters=[{"id": lzma.FILTER_LZMA2,
                                                                        "dict_size": 1 << 20}]))
            coders.append((b"\x21", bytes([dict_props]), len(new)))
            crcs.append(zlib.crc32(new))
        else:
            packs.append(z.packed(fi))
            coders.append((f["coder"], f["props"], f["unpack"]))
            crcs.append(zlib.crc32(z.read(name)))
    h = bytearray(b"\x01\x04\x06" + _wnum(0) + _wnum(len(packs)) + b"\x09")
    for p in packs:
        h += _wnum(len(p))
    h += b"\x00\x07\x0b" + _wnum(len(coders)) + b"\x00"
    for cid, props, _ in coders:
        h += b"\x01" + bytes([len(cid) | (0x20 if props else 0)]) + cid
        if props:
            h += _wnum(len(props)) + props
    h += b"\x0c"
    for _, _, size in coders:
        h += _wnum(size)
    h += b"\x00\x08\x0a\x01" + b"".join(struct.pack("<I", c) for c in crcs) + b"\x00\x00"
    names = b"\x00" + b"".join(n.encode("utf-16-le") + b"\x00\x00" for n in z.order)
    h += b"\x05" + _wnum(len(z.order)) + b"\x11" + _wnum(len(names)) + names
    for t in sorted(z.props):
        if t not in (0x11, 0x19):  # names (above), padding
            h += bytes([t]) + _wnum(len(z.props[t])) + z.props[t]
    h += b"\x00\x00"
    body = b"".join(packs)
    hp, hprops = _lzma1(bytes(h))
    eh = (b"\x17\x06" + _wnum(len(body)) + _wnum(1) + b"\x09" + _wnum(len(hp)) + b"\x00"
          + b"\x07\x0b" + _wnum(1) + b"\x00\x01\x23\x03\x01\x01" + _wnum(len(hprops)) + hprops
          + b"\x0c" + _wnum(len(h)) + b"\x0a\x01" + struct.pack("<I", zlib.crc32(bytes(h))) + b"\x00\x00")
    start = struct.pack("<QQI", len(body) + len(hp), len(eh), zlib.crc32(eh))
    return SIG + b"\x00\x04" + struct.pack("<I", zlib.crc32(start)) + start + body + hp + eh


# --- the menu edits ----------------------------------------------------------------------------------------

STARTUP = "manifests/ui_menu_pillar_startup.database.json"
MISSION = "manifests/ui_menu_pillar_mission.database.json"
LABEL = "DIRECT CONNECT"
# 37291 is the game's own (localised) description of the button: "Use a cable other than the Real Tone Cable
# to plug in your electric guitar or bass."
DESCRIPTION = "$[37291]Use a cable other than the Real Tone Cable to plug in your electric guitar or bass."
ICON = "InputMode_DirectConnect.png"  # static.psarc has it (gfxassets/views/inputmode_directconnect.png.dds)
MAIN = "manifests/ui_menu_pillar_main.database.json"
NOTICES = "localization/maingame.csv"
ENUMERATE = "ENUMERATE"
ENUMERATE_ORDER = 1  # after LEARN A SONG
EXIT_LABEL = "$[19651]EXIT GAME"
# 36675 is "You must enable Steam Community In-Game to access the Shop."
NOTICE_ID = "36675"
NOTICE = "Looking for new songs. They will be in the song list in a moment."
# 37359 is the notice MULTIPLAYER INPUT SUPPORT, which says Player 2 must use the Real Tone cable.
MULTIPLAYER_ID = "37359"
MULTIPLAYER = ("Each player can use any valid input device. To choose one load that profile on its own. "
               "Multiplayer is not available in Disconnected Mode.")
# With players 3 and 4 the options that follow have an INPUT row for each player, and Player 1 gets there in
# Disconnected Mode too (players_menu.c). The words hold without that row as well: the iPhone and iPad app reads the same
# copy and refuses the switch, and the players' files may not have been made. (Not a second archive under players/ for
# them: rearmed-mods' Custom Tunings answers for cache4.7z, the localization's, by that name alone.)
MULTIPLAYER_MORE = ("Each player can use any valid input device. Choose it with INPUT on the options that follow. "
                    "If there is no INPUT row load that profile on its own.")
_notice_more = False  # the overlay being made is for players 3 and 4 (build)


def _close(text, i):
    """The index just past the brace that closes the one at text[i] (strings skipped)."""
    depth, j, n = 0, i, len(text)
    while j < n:
        c = text[j]
        if c == '"':
            j += 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return j + 1
        j += 1
    raise ValueError("unbalanced braces")


def _open_of(text, i):
    """The index of the brace that opens the object containing text[i]."""
    depth = 0
    for j in range(i - 1, -1, -1):  # strings in these files hold no braces before an entry's key
        c = text[j]
        if c == "}":
            depth += 1
        elif c == "{":
            if depth == 0:
                return j
            depth -= 1
    raise ValueError("no enclosing object")


def _entries(text, key):
    """(start of the key, start of its object, end of its object) of each `"key": { ... }` in text."""
    for m in re.finditer(r'"%s"\s*:\s*\{' % re.escape(key), text):
        o = m.end() - 1
        yield m.start(), o, _close(text, o)


def _layout(text, key_start):
    nl = "\r\n" if "\r\n" in text else "\n"
    line = text.rfind("\n", 0, key_start) + 1
    return nl, text[line:key_start]


def _obj(nl, ind, key, fields):
    inner = ind + "\t"
    body = ("," + nl).join('%s"%s": %s' % (inner, k, v) for k, v in fields)
    return '"%s":%s%s{%s%s%s%s}' % (key, nl, ind, nl, body, nl, ind)


def edit_startup(text):
    """The cable screen with the "othercable" button (and its image) after the real tone cable, the buttons
    after it one place down; None when it has the button already or is not the expected file."""
    view = None
    for k, o, e in _entries(text, "realtone"):
        if '"$[37286]' in text[o:e] or "REAL TONE CABLE" in text[o:e]:
            view = (k, o, e)  # the button
    if not view:
        return None
    k, o, e = view
    bo = _open_of(text, k)  # the Buttons object
    be = _close(text, bo)
    if re.search(r'"othercable"\s*:', text[bo:be]):
        return None
    m = re.search(r'"SortOrder"\s*:\s*(\d+)', text[o:e])
    order = int(m.group(1)) if m else 0
    nl, ind = _layout(text, k)

    def bump(mm):
        v = int(mm.group(2))
        return mm.group(1) + str(v + 1) if v > order else mm.group(0)

    buttons = text[bo:o] + text[o:e] + "," + nl + ind + _obj(nl, ind, "othercable", [
        ("ID", '"othercable"'), ("Label", '"%s"' % LABEL), ("Description", '"%s"' % DESCRIPTION),
        ("State", '"up"'), ("SortOrder", str(order + 1))]) + re.sub(r'("SortOrder"\s*:\s*)(\d+)', bump, text[e:be])
    out = text[:bo] + buttons + text[be:]
    # The image the screen shows for the choice, next to the real tone cable's.
    for ik, io_, ie in _entries(out, "realtone"):
        if "InputMode_RealToneCable.png" in out[io_:ie]:
            ibo = _open_of(out, ik)
            if not re.search(r'"othercable"\s*:', out[ibo:_close(out, ibo)]):
                nl2, ind2 = _layout(out, ik)
                out = out[:ie] + "," + nl2 + ind2 + _obj(nl2, ind2, "othercable", [
                    ("ID", '"othercable"'), ("File", '"%s"' % ICON),
                    ("InputModeIconFileText", '"Directcon_"')]) + out[ie:]
            break
    return out


def edit_mission(text):
    """The INPUT slider with a fourth value, Direct Connect; None when it has one or is not the expected file."""
    for k, o, e in _entries(text, "inputMode"):
        for ak, ao, ae in _entries(text[o:e], "AcceptedValues"):
            ao, ae = o + ao, o + ae
            vals = text[ao:ae]
            if re.search(r'"3"\s*:', vals) or not re.search(r'"2"\s*:', vals):
                return None
            m = re.search(r'"2"\s*:\s*"[^"]*"', vals)
            nl, ind = _layout(text, ao + m.start())
            end = ao + m.end()
            rest = text[end:ae - 1]
            sep = "" if rest.lstrip().startswith(",") else ","
            if sep == "":
                end = end + rest.index(",") + 1
            return text[:end] + sep + nl + ind + '"3": "%s"' % LABEL + text[end:]
    return None


def edit_exit(text):
    """The main menu's UPLAY entry as EXIT GAME: its label and action. None when it does something else already
    (RSMods' edit counts as there) or is not the expected file."""
    for k, o, e in _entries(text, "uplay"):
        entry, actions = re.subn(r'("id"\s*:\s*")Uplay"', r'\1ExitGame"', text[o:e], count=1)
        entry, labels = re.subn(r'("Label"\s*:\s*")[^"]*', lambda m: m.group(1) + EXIT_LABEL, entry, count=1)
        return text[:o] + entry + text[e:] if actions and labels else None
    return None


def edit_main(text):
    """The main menu's two entries that can't work here; None when neither needs a change."""
    out = text
    for edit in (edit_enumerate, edit_exit):
        edited = edit(out)
        if edited is not None:
            out = edited
    return None if out == text else out


def edit_enumerate(text):
    """The main menu's SHOP entry as ENUMERATE, second in the list, the entries it passes one place down: only
    the label and the sort orders change, its OnSelect stays. None when it has that label or is not the expected
    file."""
    for k, o, e in _entries(text, "shop"):
        if not re.search(r'"StageId"\s*:\s*"Shop"', text[o:e]):
            continue
        label = re.search(r'"Label"\s*:\s*"([^"]*)"', text[o:e])
        order = re.search(r'"SortOrder"\s*:\s*(\d+)', text[o:e])
        if not label or not order or ENUMERATE in label.group(1):
            return None
        old = int(order.group(1))
        bo = _open_of(text, k)  # the Buttons object
        be = _close(text, bo)

        def bump(mm):
            v = int(mm.group(2))
            return mm.group(1) + str(v + 1) if ENUMERATE_ORDER <= v < old else mm.group(0)

        sort = r'("SortOrder"\s*:\s*)(\d+)'
        entry = text[o:o + label.start(1)] + ENUMERATE + text[o + label.end(1):e]
        entry = re.sub(sort, lambda mm: mm.group(1) + str(ENUMERATE_ORDER), entry)
        return text[:bo] + re.sub(sort, bump, text[bo:o]) + entry + re.sub(sort, bump, text[e:be]) + text[be:]
    return None


# --- RS Re-ARMed's options in Adv Display Settings -------------------------------------------------------

OPTIONS = "manifests/ui_menu_pillar_options.database.json"
OPTIONS_MENU = '"AdvancedDisplaySettings"'
# The buttons tools/ws7/recomp/overrides/mods/menu_options.c gives a value and a control to: (id, label row, label,
# description row, description, sort order). The rows are new rows of the game's text table, after its own last
# (37382), in every language for now; a comma in a text is {C}, as in the game's.
MENU_OPTIONS = [
    ("rsFrameRate", "38911", "FRAME RATE", "38912",
     "DISPLAY follows the screen's refresh rate. A fixed rate turns vertical sync off. Takes effect the next time the "
     "game starts.", 10),
    ("rsAnyWindowShape", "38913", "ANY WINDOW SHAPE", "38914",
     "Lets the game's window take any shape{C} the picture drawn to fit it. Disabling this keeps 16:9 with bars. "
     "Takes effect the next time the game starts.", 11),
    ("rsRenderer", "38915", "RENDERER", "38916",
     "METAL is the default. OPENGL is the original renderer{C} should Metal have a problem. Takes effect the next "
     "time the game starts.", 12),
    ("rsMultithreadedGL", "38917", "MULTITHREADED GL ENGINE", "38918",
     "Apple's multithreaded OpenGL engine{C} used only with the OPENGL renderer. Takes effect the next time the game "
     "starts.", 13),
    ("rsLowLatency", "38921", "LOW LATENCY", "38922",
     "Queues two frames for the screen instead of three: each one shows a refresh sooner{C} and a late one as a "
     "repeat. Takes effect at once.", 14),
    ("rsMetalFXUpscaling", "38901", "METALFX UPSCALING", "38902",
     "Scales the picture up to a Retina screen's pixels with MetalFX. Disabling this uses a plain scale{C} improving "
     "performance. Takes effect the next time the game starts.", 15),
    ("rsFullRetina", "38903", "FULL RETINA RESOLUTION", "38904",
     "Draws every pixel of a Retina screen{C} for the sharpest picture. Enabling this takes about four times the "
     "graphics work. Takes effect the next time the game starts.", 16),
    ("rsRenderScale", "38919", "RENDER SCALE", "38920",
     "Below 100%{C} draws fewer pixels{C} for less graphics work and a softer picture. Above 100%{C} draws more "
     "pixels{C} for a cleaner picture and more graphics work. Takes effect the next time the game starts.", 17),
    ("rsSharpening", "38925", "SHARPENING", "38926",
     "Sharpens the picture on the screen{C} after any upscaling. Takes effect at once.", 18),
    ("rsAntiAliasing", "38905", "ANTI-ALIASING", "38906",
     "Smooths the edges of the 3D scene with MSAA. Lower settings improve performance. Takes effect at once.", 19),
    ("rsTextureFiltering", "38907", "TEXTURE FILTERING", "38908",
     "Keeps textures sharp when seen at an angle. 1X is the game's own. Takes effect at once.",
     20),
    ("rsColor", "38909", "COLOR", "38910",
     "SRGB shows the game's colors as it made them. VIVID leaves them unmatched{C} more saturated on a wide-color "
     "screen. Takes effect at once.", 21),
    ("rsPerformanceOverlay", "38923", "PERFORMANCE OVERLAY", "38924",
     "Shows Apple's Metal performance HUD (macOS 13 and later): frame rate{C} frame times and memory. Takes effect "
     "at once if the game started with it on{C} otherwise the next time it starts.", 22),
    ("rsModSettings", "38927", "MOD SETTINGS", "38928",
     "For mods that keep their settings here. Others have an app of their own{C} as Re-ARMed Mods does{C} and without a "
     "mod for it this page doesn't open. Control+O opens it too{C} also while you play.", 23),
]
TEXT_COLUMNS = 8  # the table's languages after a row's id
# Learn & Play has Metal only: its list leaves out the renderer's choice and the OpenGL engine (menu_options_common.c,
# mac_only). The renderer's switches take effect at once there too (win32_menu_options.c's rs_menu_live_switch), but
# LOW LATENCY and PERFORMANCE OVERLAY are its window's layer's, set as it starts (lp_window.m): those say the next start.
MAC_ONLY_OPTIONS = ("rsRenderer", "rsMultithreadedGL")
LP_AT_START = ("rsLowLatency", "rsPerformanceOverlay")
AT_ONCE, AT_START = "Takes effect at once.", "Takes effect the next time the game starts."
HUD_AT_ONCE = "Takes effect at once if the game started with it on{C} otherwise the next time it starts."
LP_MENU_OPTIONS = [o[:4] + (o[4].replace(AT_ONCE, AT_START).replace(HUD_AT_ONCE, AT_START) if o[0] in LP_AT_START
                            else o[4],) + o[5:]
                   for o in MENU_OPTIONS if o[0] not in MAC_ONLY_OPTIONS]


# On Linux the Mac game runs untranslated on OpenGL alone (linux/): its list has the switches that are not Metal's,
# without the renderer's choice, and the OpenGL engine's row is Mesa's own there; and the Metal renderer's switches
# the Linux build has on OpenGL (LINUX_PICTURE: linux/src/upscale.c, linux/gl/picture_gl.c, the launcher's MangoHud),
# in Linux's words where the Mac's name a Mac thing (menu_options_common.c has the same list: linux_has).
LINUX_PICTURE = ("rsLowLatency", "rsMetalFXUpscaling", "rsFullRetina", "rsRenderScale", "rsSharpening",
                 "rsAntiAliasing", "rsTextureFiltering", "rsPerformanceOverlay")
LINUX_OPTIONS = ("rsFrameRate", "rsAnyWindowShape", "rsMultithreadedGL") + LINUX_PICTURE + ("rsModSettings",)
LINUX_LABEL = {"rsMetalFXUpscaling": "SHARPER UPSCALING", "rsFullRetina": "FULL RESOLUTION"}
LINUX_TEXT = {"rsMultithreadedGL": "Mesa's multithreaded OpenGL{C} used only with the OPENGL renderer: the driver "
                                   "carries out the game's drawing calls on a thread of its own. Takes effect the next "
                                   "time the game starts.",
              "rsLowLatency": "Finishes each frame before the next is begun{C} so none waits in a queue for the "
                              "screen. At the display's rate. Takes effect at once.",
              "rsFullRetina": "Draws every pixel of a scaled desktop's screen{C} for the sharpest picture. Enabling "
                              "this takes up to four times the graphics work. Takes effect the next time the game "
                              "starts.",
              "rsMetalFXUpscaling": "Scales a lower render scale up to the screen with a sharper filter. Disabling "
                                    "this uses a plain scale. Takes effect the next time the game starts.",
              "rsAntiAliasing": "Smooths the edges of the 3D scene with MSAA. Costly with graphics built into the "
                                "processor: lower settings improve performance. Takes effect at once.",
              "rsTextureFiltering": "Keeps textures sharp when seen at an angle. 1X is the game's own{C} and the default "
                                    "on a Raspberry Pi{C} where more lowers the frame rate. Takes effect at once.",
              "rsPerformanceOverlay": "Shows MangoHud over the game where it is installed: frame rate{C} frame times "
                                      "and the processor's and graphics' load. Takes effect the next time the game "
                                      "starts."}
# HDR (RS_HDR, linux/src/hdr.h) is Linux's alone, and has COLOR's place, whose Vivid is one of its levels. The window
# is made for it as the game starts.
LINUX_HDR = ("rsHdr", "38929", "HDR", "38930",
             "For an HDR screen{C} with HDR on in a Wayland desktop. VIVID COLORS is more saturated{C} no brighter. "
             "AUTO HDR shows lights brighter than white. REAL GLOW adds up overlapping lights too. Takes "
             "effect the next time the game starts.", 21)
LINUX_MENU_OPTIONS = sorted([(o[0], o[1], LINUX_LABEL.get(o[0], o[2]), o[3], LINUX_TEXT.get(o[0], o[4]), o[5])
                             for o in MENU_OPTIONS if o[0] in LINUX_OPTIONS] + [LINUX_HDR], key=lambda o: o[5])
# Learn & Play on Linux draws on the same OpenGL, with the same window passes and launcher: its list is the Mac game's
# on Linux, in the same words (menu_options_common.c has the same rule: rs_menu_opt_here).
LP_LINUX_MENU_OPTIONS = LINUX_MENU_OPTIONS
# Which system's lists the games get: this one's (a test sets it).
HOST = "linux" if sys.platform.startswith("linux") else "mac"


def edit_options(text, options=MENU_OPTIONS):
    """Adv Display Settings' definition with RS Re-ARMed's buttons (OPTIONS) first among its own, laid out as
    the game's; None when it has them already or has no such menu."""
    if '"%s":' % options[0][0] in text:
        return None
    at = text.find(OPTIONS_MENU)
    at = text.find('"Buttons"', at) if at >= 0 else -1
    at = text.find("{", at) if at >= 0 else -1
    if at < 0:
        return None
    nl = "\r\n" if "\r\n" in text else "\n"
    m = re.compile(r"[\r\n]+(\t*)\"", re.S).search(text, at)  # the first button's indentation
    ind = m.group(1) if m else "\t" * 5
    entries = "".join(
        '%s%s"%s":%s%s{%s%s\t"ID": "%s",%s%s\t"Label": "$[%s]%s",%s%s\t"Description" : "$[%s]%s",%s'
        '%s\t"State": "up",%s%s\t"SortOrder" : %d,%s%s\t"Component": "RSButton"%s%s},'
        % (nl, ind, bid, nl, ind, nl, ind, bid, nl, ind, lrow, label, nl, ind, drow, desc.replace("{C}", ","), nl,
           ind, nl, ind, order, nl, ind, nl, ind)
        for bid, lrow, label, drow, desc, order in options)
    return text[:at + 1] + entries + text[at + 1:]


def edit_text_rows(text, options=MENU_OPTIONS):
    """The text table with OPTIONS' rows added where missing; None when it has them all."""
    nl = "\r\n" if "\r\n" in text else "\n"
    rows = []
    for _, lrow, label, drow, desc, _ in options:
        for row, t in ((lrow, label), (drow, desc)):
            if not re.search(r"^%s," % row, text, re.M):
                rows.append(row + "," + ",".join([t] * (TEXT_COLUMNS - 1) + [""]))
    if not rows:
        return None
    body = text if text.endswith(nl) or not text else text + nl
    return body + nl.join(rows) + nl


def edit_maingame(text, options=MENU_OPTIONS):
    """The text table's edits: the notices (edit_notice) and RS Re-ARMed's rows (edit_text_rows)."""
    out = edit_notice(text) or text
    out = edit_text_rows(out, options) or out
    return None if out == text else out


def edit_options_linux(text):
    """Linux's edit_options: its own list (LINUX_MENU_OPTIONS)."""
    return edit_options(text, LINUX_MENU_OPTIONS)


def edit_maingame_linux(text):
    """Linux's edit_maingame: the rows of its own list (LINUX_MENU_OPTIONS)."""
    return edit_maingame(text, LINUX_MENU_OPTIONS)


def edit_options_lp(text):
    """Learn & Play's edit_options: its own list (LP_MENU_OPTIONS)."""
    return edit_options(text, LP_MENU_OPTIONS)


def edit_maingame_lp(text):
    """Learn & Play's edit_maingame: the rows of its own list (LP_MENU_OPTIONS)."""
    return edit_maingame(text, LP_MENU_OPTIONS)


def edit_options_lp_linux(text):
    """Learn & Play's edit_options on Linux: its own list there (LP_LINUX_MENU_OPTIONS)."""
    return edit_options(text, LP_LINUX_MENU_OPTIONS)


def edit_maingame_lp_linux(text):
    """Learn & Play's edit_maingame on Linux: the rows of its own list there (LP_LINUX_MENU_OPTIONS)."""
    return edit_maingame(text, LP_LINUX_MENU_OPTIONS)


def edit_notice(text):
    """The notices of the Shop's overlay check and of Multiplayer's inputs, in every language; None when they say
    that already or the table has no such rows. A row is `id,text,text,...`, a comma in a text written {C}."""
    out = text
    for row, notice in ((NOTICE_ID, NOTICE), (MULTIPLAYER_ID, MULTIPLAYER_MORE if _notice_more else MULTIPLAYER)):
        m = re.search(r'^%s,([^\r\n]*)' % row, out, re.M)
        if m and not m.group(1).startswith(notice + ","):
            fields = [notice if f else f for f in m.group(1).split(",")]
            out = out[:m.start(1)] + ",".join(fields) + out[m.end(1):]
    return None if out == text else out


# --- the song list's scroll bar ----------------------------------------------------------------------------

SONGS_LIST = "gfxassets/views/las_songslist.gfx"
LIST_SCENE, THUMB_ID = "ListScene", "ListSceneThumb"
DO_INIT_ACTION = 59  # Flash tag: a sprite's script
DO_ACTION = 12  # and a frame's
A_CONSTANT_POOL, A_PUSH, A_GET_MEMBER, A_SET_MEMBER, A_CALL_METHOD, A_JUMP, A_POP = (
    0x88, 0x96, 0x4E, 0x4F, 0x52, 0x99, 0x17)
P_STRING, P_REGISTER, P_DOUBLE, P_INT, P_POOL = 0, 4, 6, 7, 8  # a push's value kinds
P_SIZES = {1: 4, 2: 0, 3: 0, 4: 1, 5: 1, 6: 8, 7: 4, 8: 1, 9: 2}  # (a string's ends at its zero byte)
THUMB_READS = 6  # the area's bounds: the thumb's _x, _y, _x and _width, _y and _height
THUMB_TOP = 1000000  # the area's depth: the list's own are small numbers


def _swf_tag_list(movie):
    """Each tag of an uncompressed Flash movie: (code, its start, the start of its body, its end)."""
    bits = movie[8] >> 3
    at = 8 + (5 + 4 * bits + 7) // 8 + 4  # past the frame's size, the rate and the frame count
    tags = []
    while at + 2 <= len(movie):
        word = struct.unpack_from("<H", movie, at)[0]
        code, length, body = word >> 6, word & 0x3F, at + 2
        if length == 0x3F:
            length, body = struct.unpack_from("<I", movie, at + 2)[0], at + 6
        tags.append((code, at, body, body + length))
        if code == 0:
            break
        at = body + length
    return tags


def _swf_tags(movie):
    """Each tag of an uncompressed Flash movie: (code, start of its body, its end)."""
    return [(code, body, end) for code, _, body, end in _swf_tag_list(movie)]


def _as_pool(code):
    """An ActionScript's constant pool, its first action; None when it has none."""
    if not code or code[0] != A_CONSTANT_POOL:
        return None
    size, count = struct.unpack_from("<HH", code, 1)
    return [s.decode("latin-1") for s in code[5:3 + size].split(b"\x00")[:count]]


def _as_pushes(code, pool):
    """The pool strings each push of a script pushes, in order: [(string, where its index byte is)]. A function's
    body follows its header as more actions, so this walks them all. None for a push it doesn't know."""
    out, at = [], 0
    while at < len(code):
        op = code[at]
        length = struct.unpack_from("<H", code, at + 1)[0] if op >= 0x80 else 0
        body = at + (3 if op >= 0x80 else 1)
        if op == A_PUSH:
            names, i = [], body
            while i < body + length:
                kind = code[i]
                if kind == P_STRING:
                    i = code.index(b"\x00", i + 1) + 1
                    continue
                if kind not in P_SIZES:
                    return None
                if kind == P_POOL and code[i + 1] < len(pool):
                    names.append((pool[code[i + 1]], i + 1))
                i += 1 + P_SIZES[kind]
            out.append(names)
        at = body + length
    return out


def _thumb_reads(pushes, part):
    """Where the list reads the bounds of the thumb's clickable area from PART (mScrollBarThumb, or mScrollBarTrack
    once edited): the index bytes of PART's name in the pushes from the bounds' xMin to the area's id."""
    ids = [k for k, push in enumerate(pushes) if any(name == THUMB_ID for name, _ in push)]
    if len(ids) != 1:
        return []
    starts = [k for k, push in enumerate(pushes[:ids[0]])
              if [name for name, _ in push][:2] in (["xMin", "mScrollBarThumb"], ["xMin", "mScrollBarTrack"])]
    if not starts:
        return []
    return [at for push in pushes[starts[-1]:ids[0]] for name, at in push if name == part]


def _thumb_depth(pool, edited):
    """The area's depth as the list gives it: push r4, "depth", 0, r1, "mScrollBarThumb"; getMember;
    push "getDepth"; callMethod; setMember. Edited, as many bytes: push r4, "depth", THUMB_TOP; a jump over pops
    that never run; setMember."""
    depth = pool.index("depth")
    old = (bytes([A_PUSH]) + struct.pack("<H", 17) + bytes([P_REGISTER, 4, P_POOL, depth, P_DOUBLE]) + bytes(8)
           + bytes([P_REGISTER, 1, P_POOL, pool.index("mScrollBarThumb"), A_GET_MEMBER, A_PUSH])
           + struct.pack("<H", 2) + bytes([P_POOL, pool.index("getDepth"), A_CALL_METHOD, A_SET_MEMBER]))
    if not edited:
        return old
    head = (bytes([A_PUSH]) + struct.pack("<H", 9) + bytes([P_REGISTER, 4, P_POOL, depth, P_INT])
            + struct.pack("<i", THUMB_TOP))
    pops = len(old) - len(head) - 5 - 1  # (the jump is 5 bytes, setMember 1)
    return head + bytes([A_JUMP]) + struct.pack("<Hh", 2, pops) + bytes([A_POP]) * pops + bytes([A_SET_MEMBER])


def _edit_list_script(script):
    """The list's script with the thumb's clickable area the whole track's, on top; None when it has that already
    or is not the script this knows. Each change is as long as what it replaces, so nothing in the script moves."""
    pool = _as_pool(script)
    names = ("xMin", "depth", "getDepth", "mScrollBarThumb", "mScrollBarTrack", THUMB_ID, LIST_SCENE)
    if pool is None or any(n not in pool or pool.index(n) > 0xFF for n in names):
        return None
    pushes = _as_pushes(script, pool)
    if pushes is None:
        return None
    code = bytearray(script)
    reads = _thumb_reads(pushes, "mScrollBarThumb")
    if reads:
        if len(reads) != THUMB_READS:
            return None
        for at in reads:
            code[at] = pool.index("mScrollBarTrack")
    elif len(_thumb_reads(pushes, "mScrollBarTrack")) != THUMB_READS:
        return None
    old, new = _thumb_depth(pool, False), _thumb_depth(pool, True)
    if new not in script:
        if script.count(old) != 1:
            return None
        at = script.index(old)
        code[at:at + len(old)] = new
    return None if code == script else bytes(code)


# --- a scroll bar for each list ---------------------------------------------------------------------------
# The lists' class (ListScene, one script in every list's movie) draws the bar only for a list that asks for it,
# with ShowScrollBar(true) and SetScrollBarXPos: Learn a Song, the inlays, the rewards, the shop's and the Tone
# Designer's songs do. The others scroll with none: Nonstop Play's songs, the Tone Designer's amps, pedals, cabinets
# and the rest, Session Mode's bands and instruments, the profiles, the settings. The edit gives a list that doesn't
# ask a bar where the lists that do have it, BAR_GAP right of the list's panel, unless that is past the class's own
# place for a bar at the screen's right edge (Load Tone's short list and the skins have no room there). The bar also
# needs the game's count of the list's entries; for a list it doesn't give one, the edit takes the list's own (the
# inlays ask for a bar, but the game gives them no count, so they had none).
# In ActionScript, where UpdateScrollBar starts:
#
#   if (!this.mShowScrollBar) {                     // r9: a register the method has and doesn't use
#     r9 = this.mTopListPanelXPos + this.mTopListPanelWidth + BAR_GAP;
#     if (!(BAR_RIGHTMOST < r9)) { this.mShowScrollBar = true; this.mScrollBarXPos = r9; }
#   }
#   if (this.mDataObj.ListEntriesCount == undefined) this.mDataObj.ListEntriesCount = this.mSortedData.length;
A_EQUALS2, A_TRY, A_WITH, A_IF, A_DEFINE_FUNCTION, A_DEFINE_FUNCTION2 = 0x49, 0x8F, 0x94, 0x9D, 0x9B, 0x8E
P_BOOL, P_POOL16 = 5, 9
BAR_GAP, BAR_RIGHTMOST, BAR_REGISTER = 2, 1270, 9  # (BAR_RIGHTMOST: mScrollBarXPos as the class has it)
BAR_NAMES = ("mShowScrollBar", "mTopListPanelXPos", "mTopListPanelWidth", "mScrollBarXPos", "mDataObj",
             "ListEntriesCount", "mSortedData")


def _as_actions(code):
    """Each action of a script in order, a function's body as more actions: (its start, op, its body, its end)."""
    out, at = [], 0
    while at < len(code):
        op = code[at]
        length = struct.unpack_from("<H", code, at + 1)[0] if op >= 0x80 else 0
        body = at + (3 if op >= 0x80 else 1)
        out.append((at, op, body, body + length))
        at = body + length
    if at != len(code):
        raise Unsupported("a script's last action past its end")
    return out


def _as_replace(code, at, end, new):
    """CODE with its actions [AT, END) replaced by NEW (which has its own branches right): each branch around them and
    each function that holds them kept right. Unsupported for a branch from outside into them, or a try or with block
    (they have sizes too)."""
    delta = len(new) - (end - at)
    out = bytearray(code[:at] + new + code[end:])

    def moved(x):
        return x + delta if x >= end else x
    for start, op, body, stop in _as_actions(code):
        if op in (A_TRY, A_WITH):
            raise Unsupported("a try or with block in the script")
        if at <= start < end:
            continue
        if op in (A_IF, A_JUMP):
            target = stop + struct.unpack_from("<h", code, body)[0]
            if at < target < end:
                raise Unsupported("a branch into the edit")
            struct.pack_into("<h", out, moved(body), moved(target) - moved(stop))
        elif op in (A_DEFINE_FUNCTION, A_DEFINE_FUNCTION2):  # (its body's size is the header's last word)
            size = struct.unpack_from("<H", code, stop - 2)[0]
            if stop <= at and end <= stop + size:
                struct.pack_into("<H", out, moved(stop - 2), size + delta)
    return bytes(out)


def _as_push(*items):
    data = b"".join(items)
    return bytes([A_PUSH]) + struct.pack("<H", len(data)) + data


def _as_name(pool, name):  # a push's item: a name of the constant pool
    i = pool.index(name)
    return bytes([P_POOL, i]) if i <= 0xFF else bytes([P_POOL16]) + struct.pack("<H", i)


def _as_text(text):  # a push's item: a string of its own
    return bytes([P_STRING]) + text.encode("latin-1") + b"\0"


def _as_branch(op, offset):
    return bytes([op]) + struct.pack("<Hh", 2, offset)


# A few actions put together (_as_asm): ("label", name) marks a place, ("if" | "jump", name) branches to it,
# ("push", value, ...) pushes strings (the pool's, else their own), whole numbers, booleans, None (undefined) and
# ("r", n) registers, ("store", n) stores the top in register n, ("function", registers, items[, parameters]) is a
# method (this in r1, its parameters from r2, as the game's: no arguments or super), and an int is an action without
# data.
A_ADD2, A_SUBTRACT, A_MULTIPLY, A_DIVIDE, A_LESS2, A_OR, A_NOT, A_STORE_REGISTER = (
    0x47, 0x0B, 0x0C, 0x0D, 0x48, 0x11, 0x12, 0x87)
A_GET_VARIABLE = 0x1C
P_UNDEFINED = 3
AS_METHOD_FLAGS = 0x29  # preload this, suppress arguments and super


def _as_value(pool, v):
    if v is None:
        return bytes([P_UNDEFINED])
    if isinstance(v, bool):
        return bytes([P_BOOL, int(v)])
    if isinstance(v, int):
        return bytes([P_INT]) + struct.pack("<i", v)
    if isinstance(v, tuple):  # ("r", n)
        return bytes([P_REGISTER, v[1]])
    return _as_name(pool, v) if v in pool else _as_text(v)


def _as_asm(pool, items):
    def size(item):
        if isinstance(item, int):
            return 1
        kind = item[0]
        return {"label": 0, "if": 5, "jump": 5, "store": 4}.get(kind) or len(piece(item, {}, 0))

    def piece(item, labels, end):
        if isinstance(item, int):
            return bytes([item])
        kind = item[0]
        if kind == "label":
            return b""
        if kind in ("if", "jump"):
            return _as_branch(A_IF if kind == "if" else A_JUMP, labels[item[1]] - end if labels else 0)
        if kind == "store":
            return bytes([A_STORE_REGISTER]) + struct.pack("<HB", 1, item[1])
        if kind == "push":
            return _as_push(*(_as_value(pool, v) for v in item[1:]))
        if kind == "function":
            body, params = _as_asm(pool, item[2]), item[3] if len(item) > 3 else ()
            head = (b"\x00" + struct.pack("<HBH", len(params), item[1], AS_METHOD_FLAGS)
                    + b"".join(bytes([2 + i]) + p.encode("latin-1") + b"\x00" for i, p in enumerate(params))
                    + struct.pack("<H", len(body)))
            return bytes([A_DEFINE_FUNCTION2]) + struct.pack("<H", len(head)) + head + body
        raise ValueError(kind)
    labels, at = {}, 0
    for item in items:
        if not isinstance(item, int) and item[0] == "label":
            labels[item[1]] = at
        at += size(item)
    out, at = b"", 0
    for item in items:
        part = piece(item, labels, at + size(item))
        out += part
        at += len(part)
    return out


def _bar_shown(pool):
    """The actions put where UpdateScrollBar starts (a scroll bar for each list, above)."""
    this, x = ("r", 1), ("r", BAR_REGISTER)
    get, put = A_GET_MEMBER, A_SET_MEMBER
    return _as_asm(pool, [
        ("push", this, "mShowScrollBar"), get, ("if", "placed"),
        ("push", this, "mTopListPanelXPos"), get, ("push", this, "mTopListPanelWidth"), get, A_ADD2,
        ("push", BAR_GAP), A_ADD2, ("store", BAR_REGISTER), A_POP,
        ("push", BAR_RIGHTMOST, x), A_LESS2, ("if", "placed"),
        ("push", this, "mShowScrollBar", True), put, ("push", this, "mScrollBarXPos", x), put,
        ("label", "placed"),
        ("push", this, "mDataObj"), get, ("push", "ListEntriesCount"), get, ("push", None), A_EQUALS2, A_NOT,
        ("if", "counted"),
        ("push", this, "mDataObj"), get, ("push", "ListEntriesCount", this, "mSortedData"), get, ("push", "length"),
        get, put,
        ("label", "counted")])


def _as_registers(code):
    """The registers CODE's actions use: those its pushes read, its stores write and its functions' parameters are
    given (a function's body follows its header as more actions, so its too); None for a push it doesn't know."""
    used = set()
    for _, op, body, stop in _as_actions(code):
        if op == A_STORE_REGISTER:
            used.add(code[body])
        elif op == A_DEFINE_FUNCTION2:  # name, parameters' count, registers, flags, then each parameter's register
            at = code.index(b"\x00", body) + 1
            count, at = struct.unpack_from("<H", code, at)[0], at + 5
            for _ in range(count):
                used.add(code[at])
                at = code.index(b"\x00", at + 1) + 1
        elif op == A_PUSH:
            at = body
            while at < stop:
                kind = code[at]
                if kind == P_STRING:
                    at = code.index(b"\x00", at + 1) + 1
                    continue
                if kind not in P_SIZES:
                    return None
                if kind == P_REGISTER:
                    used.add(code[at + 1])
                at += 1 + P_SIZES[kind]
    return used


def _edit_bar_shown(script):
    """The lists' script with a bar for each list (_bar_shown, where UpdateScrollBar starts: the one method that
    begins by reading mShowScrollBar, with a register BAR_REGISTER that nothing in it uses); None when it has that
    already or is not the script this knows."""
    pool = _as_pool(script)
    if pool is None or any(n not in pool for n in BAR_NAMES):
        return None
    shown = _bar_shown(pool)
    if shown in script:
        return None
    first = _as_asm(pool, [("push", ("r", 1), "mShowScrollBar"), A_GET_MEMBER, A_NOT])  # (as UpdateScrollBar starts)
    starts = []
    for start, op, body, stop in _as_actions(script):
        if op == A_DEFINE_FUNCTION2 and script[stop:stop + len(first)] == first:
            registers = script[script.index(b"\x00", body) + 3]  # (after its name and its parameters' count)
            used = _as_registers(script[start:stop + struct.unpack_from("<H", script, stop - 2)[0]])
            free = registers > BAR_REGISTER and used is not None and BAR_REGISTER not in used
            starts.append(stop if free else None)
    if len(starts) != 1 or starts[0] is None:
        return None
    return _as_replace(script, starts[0], starts[0], shown)


def _swf_with_tag(movie, start, end, code, content):
    """MOVIE with CONTENT in place of its tag at [START, END), in a long tag, and the movie's length made right."""
    out = bytearray(movie[:start] + struct.pack("<HI", (code << 6) | 0x3F, len(content)) + content + movie[end:])
    struct.pack_into("<I", out, 4, len(out))
    return bytes(out)


def edit_songs_list(data):
    """A list's movie (Learn a Song's, or another with the same script) with its scroll bar's thumb grabbed anywhere
    on the track, and a bar for a list that doesn't ask for one; None when it has that already or is not the
    expected file. The bar's edit is left out of a script it can't be made in. The script gets longer, so its tag
    and the movie say their new lengths."""
    if len(data) < 9 or data[:3] not in (b"GFX", b"FWS"):  # (an uncompressed movie, as the game's is)
        return None
    try:
        for code, start, body, end in _swf_tag_list(data):
            if code != DO_INIT_ACTION:
                continue
            script = _edit_list_script(data[body + 2:end])  # (after the sprite's id)
            if script is None:
                continue
            try:
                script = _edit_bar_shown(script) or script
            except (Unsupported, struct.error, ValueError, IndexError):
                pass
            return _swf_with_tag(data, start, end, code, data[body:body + 2] + script)
    except (struct.error, ValueError, IndexError):
        return None
    return None


# --- Adv Display Settings' rows -------------------------------------------------------------------------
# The menu's movie (static.psarc's gfxassets/views/displaysettings.gfx, Display Settings' too) colors a row's label
# WHITE_CLR, or BLUE_CLR_HILITE while it has the focus: it has no look for a row that can't be used. The edit gives it
# one in the movie's own greys, GREY_CLR and GREY_CLR_HILITE, for a row whose States.Locked is set (a field of the
# game's own StatesTemplate; menu_options.c sets it for the options of the renderer not chosen). Its rows' scripts get
# longer, so what holds them is made to say so (_as_replace, edit_display_settings).

DISPLAY_SETTINGS = "gfxassets/views/displaysettings.gfx"


def _edit_row_color(script):
    """The rows' script with a locked row's color (GREY_CLR, GREY_CLR_HILITE with the focus); None when it has that
    already or is not the script this knows. Its color is the pushes of

        "fontColor", rows[i].States.Focus == true ? rs.common.Prefs.BLUE_CLR_HILITE : rs.common.Prefs.WHITE_CLR

    and the edit makes the choice one of four, by States.Locked as well."""
    pool = _as_pool(script)
    names = ("fontColor", "States", "Focus", "rs", "common", "Prefs", "WHITE_CLR", "BLUE_CLR_HILITE")
    if pool is None or any(n not in pool for n in names) or _as_text("GREY_CLR_HILITE") in script:
        return None
    prefs = (_as_push(_as_name(pool, "rs")) + bytes([A_GET_VARIABLE]) + _as_push(_as_name(pool, "common"))
             + bytes([A_GET_MEMBER]) + _as_push(_as_name(pool, "Prefs")) + bytes([A_GET_MEMBER]))

    def color(item):
        return prefs + _as_push(item) + bytes([A_GET_MEMBER])
    white, blue = color(_as_name(pool, "WHITE_CLR")), color(_as_name(pool, "BLUE_CLR_HILITE"))
    focus = (bytes([A_GET_MEMBER]) + _as_push(_as_name(pool, "Focus")) + bytes([A_GET_MEMBER])
             + _as_push(bytes([P_BOOL, 1])) + bytes([A_EQUALS2]))
    choice = _as_branch(A_IF, len(white) + 5) + white + _as_branch(A_JUMP, len(blue)) + blue
    font, states = _as_name(pool, "fontColor"), _as_name(pool, "States")
    head = bytes([A_PUSH]) + struct.pack("<H", len(font) + 2 + len(states)) + font + bytes([P_REGISTER])
    found = [(m.start(), m.group(1)[0]) for m in re.finditer(
        re.escape(head) + b"(.)" + re.escape(states + focus + choice), script, re.S)]  # (the row's register)
    if len(found) != 1:
        return None
    at, row = found[0]
    at += len(head) + 1 + len(states) + len(focus)  # the choice's start (its if)
    if at not in {start for start, _, _, _ in _as_actions(script)}:
        return None
    locked = (_as_push(bytes([P_REGISTER, row]), _as_name(pool, "States")) + bytes([A_GET_MEMBER])
              + _as_push(_as_text("Locked")) + bytes([A_GET_MEMBER]))
    grey, grey_hilite = color(_as_text("GREY_CLR")), color(_as_text("GREY_CLR_HILITE"))
    focused = locked + _as_branch(A_IF, len(blue) + 5) + blue + _as_branch(A_JUMP, len(grey_hilite)) + grey_hilite
    unfocused = (locked + _as_branch(A_IF, len(white) + 5) + white + _as_branch(A_JUMP, len(grey) + 5 + len(focused))
                 + grey + _as_branch(A_JUMP, len(focused)))
    return _as_replace(script, at, at + len(choice), _as_branch(A_IF, len(unfocused)) + unfocused + focused)


# --- Adv Display Settings' list, scrolled -----------------------------------------------------------------
# SettingsScene (the list of the settings menus: Display, Visual Quality, Play, ...) lays its rows out from
# mEntryInitialPosY down, the focused row's CURRENT SETTING line and description under it, and has no scroll: rows past
# its panel run off the screen. The edit wraps its PopulateButtons on the class's prototype: the rows laid out from a
# scroll's distance higher (rsScroll, the least change that shows the focused row with its description), those outside
# the panel hidden, and the game's own scroll bar beside the panel (rsTrack, rsThumb: CommonLib's clips, attached as
# its lists do in ListScene.UpdateScrollBar) while the list is longer than the panel.
# A list that fits is as it was. In ActionScript:
#
#   if (proto.rsPopulateButtons == undefined) {
#     proto.rsPopulateButtons = proto.PopulateButtons;
#     proto.PopulateButtons = function () {      // r2 top, r3 the panel's height for rows, r4 rows, r5 a row's
#       if (this.rsScroll == undefined) this.rsScroll = 0;  // height, r6 the description's, r7 the most scroll,
#       r2 = this.mEntryInitialPosY;             // r8 the focused row (-1 none), r9 the scroll, r10 a row, r11 a y,
#       this.mEntryInitialPosY = r2 - this.rsScroll; this.rsPopulateButtons(); this.mEntryInitialPosY = r2;
#       ... r9 from the focused row, kept within 0 and r7; laid out again when it changed;
#       ... each row's _visible: inside the panel; the bar shown, sized and placed, or hidden
#     };
#   }
LIST_MARGIN = 24  # between the last row and the panel's bottom
SETTINGS_BAR_GAP, THUMB_LEAST = 8, 100  # the bar right of the panel; the thumb's least height, the game's lists' own


def _scroll_method():
    R = lambda n: ("r", n)  # noqa: E731
    G, S, ADD, SUB, MUL, DIV, LT, NOT, POP = (A_GET_MEMBER, A_SET_MEMBER, A_ADD2, A_SUBTRACT, A_MULTIPLY, A_DIVIDE,
                                              A_LESS2, A_NOT, A_POP)

    def member(*path):  # this.a.b... pushed
        return [("push", R(1), path[0]), G] + [x for name in path[1:] for x in (("push", name), G)]

    def cls():  # rs.views.optionsmenu.controls.SettingsScene
        return ([("push", "rs"), A_GET_VARIABLE]
                + [x for name in ("views", "optionsmenu", "controls", "SettingsScene") for x in (("push", name), G)])

    def call(obj, name, *args):  # obj.name(args) with its result popped; args: lists of items, each one value
        return [x for a in reversed(args) for x in a] + [("push", len(args))] + obj + [("push", name),
                                                                                         A_CALL_METHOD, POP]

    def layout(scroll):  # the game's layout, its rows from r2 - scroll
        return ([("push", R(1), "mEntryInitialPosY", R(2))] + scroll + [SUB, S]
                + call([("push", R(1))], "rsPopulateButtons")
                + [("push", R(1), "mEntryInitialPosY", R(2)), S])

    def row_id(reg):  # this.mSortedData[reg].objId
        return member("mSortedData") + [("push", reg), G, ("push", "objId"), G]

    def attach(linkage, name):  # this[name] = this.attachMovie(linkage, name, this.getNextHighestDepth())
        return [("push", R(1), name, 0, R(1), "getNextHighestDepth"), A_CALL_METHOD,
                ("push", name, linkage, 3, R(1), "attachMovie"), A_CALL_METHOD, S]

    def put(clip, name, value):  # this[clip][name] = value
        return member(clip) + [("push", name)] + value + [S]

    body = (
        member("rsScroll") + [("push", None), A_EQUALS2, NOT, ("if", "scrolled"), ("push", R(1), "rsScroll", 0), S,
                              ("label", "scrolled")]
        + member("mEntryInitialPosY") + [("store", 2), POP]
        + layout(member("rsScroll"))
        # r3: the panel's bottom less the margin, from r2
        + cls() + [("store", 13), POP, ("push", R(13), "BACKGROUND_Y"), G, ("push", R(13), "BACKGROUND_HEIGHT"), G, ADD,
                   ("push", LIST_MARGIN), SUB, ("push", R(2)), SUB, ("store", 3), POP]
        + member("mSortedData", "length") + [("store", 4), POP]
        + [("push", R(4), 0), A_EQUALS2, ("if", "bar")]  # (no rows: no scroll, no bar)
        + member("mEntryHeight") + [("store", 5), POP]
        + member("mEntryCurrentPosY") + [("push", R(2))] + member("rsScroll") + [SUB, SUB, ("store", 6), POP]
        + [("push", R(4), R(5)), MUL, ("push", R(6)), ADD, ("push", R(3)), SUB, ("store", 7), POP,
           ("push", R(7), 0), LT, NOT, ("if", "most"), ("push", 0), ("store", 7), POP, ("label", "most")]
        # r8: the focused row
        + [("push", -1), ("store", 8), POP, ("push", 0), ("store", 10), POP, ("label", "find"),
           ("push", R(10), R(4)), LT, NOT, ("if", "found"),
           ("push", R(1), "mDataObj"), G, ("push", "Buttons"), G] + row_id(R(10)) + [G, ("push", "States"), G,
                                                                                    ("push", "Focus"), G,
                                                                                    ("push", True), A_EQUALS2, NOT,
                                                                                    ("if", "next")]
        + [("push", R(10)), ("store", 8), POP, ("label", "next"), ("push", R(10), 1), ADD, ("store", 10), POP,
           ("jump", "find"), ("label", "found")]
        # r9: the least change that shows it and its description, within 0 and r7
        + member("rsScroll") + [("store", 9), POP, ("push", R(8), 0), LT, ("if", "kept"),
                                ("push", R(8), R(5)), MUL, ("push", R(5)), ADD, ("push", R(6)), ADD, ("push", R(3)),
                                SUB, ("store", 11), POP, ("push", R(9), R(11)), LT, NOT, ("if", "low"),
                                ("push", R(11)), ("store", 9), POP, ("label", "low"),
                                ("push", R(8), R(5)), MUL, ("store", 11), POP, ("push", R(11), R(9)), LT, NOT,
                                ("if", "kept"), ("push", R(11)), ("store", 9), POP, ("label", "kept")]
        + [("push", R(7), R(9)), LT, NOT, ("if", "under"), ("push", R(7)), ("store", 9), POP, ("label", "under"),
           ("push", R(9), 0), LT, NOT, ("if", "over"), ("push", 0), ("store", 9), POP, ("label", "over")]
        + [("push", R(9))] + member("rsScroll") + [A_EQUALS2, ("if", "shown"), ("push", R(1), "rsScroll", R(9)), S]
        + layout([("push", R(9))]) + [("label", "shown")]
        # each row inside the panel shown, the others hidden
        + [("push", 0), ("store", 10), POP, ("label", "row"), ("push", R(10), R(4)), LT, NOT, ("if", "bar"),
           ("push", R(10), R(5)), MUL, ("push", R(9)), SUB, ("store", 11), POP,
           ("push", R(8), 0), LT, ("if", "placed"), ("push", R(8), R(10)), LT, NOT, ("if", "placed"),
           ("push", R(11), R(6)), ADD, ("store", 11), POP, ("label", "placed")]
        + member("mButtons") + row_id(R(10)) + [G, ("push", "_visible"),  # = !(y < -1 || r3 + 1 < y + r5)
                                                ("push", R(11), -1), LT, ("push", R(3), 1), ADD, ("push", R(11), R(5)),
                                                ADD, LT, A_OR, NOT, S]
        + [("push", R(10), 1), ADD, ("store", 10), POP, ("jump", "row")]
        # the game's scroll bar (CommonLib's clips, as its lists attach them): made when first needed, shown while the
        # list is longer than the panel, its thumb at the focused row's place (at the scroll's without one)
        + [("label", "bar")] + member("rsTrack") + [("push", None), A_EQUALS2, NOT, ("if", "made"),
                               ("push", 0, R(7)), LT, NOT, ("if", "end")]
        + attach("scrollBar_trackUp", "rsTrack") + attach("scrollBar_thumbDown", "rsThumb") + [("label", "made")]
        + [("push", R(4), 0), A_EQUALS2, ("push", 0, R(7)), LT, NOT, A_OR, NOT, ("store", 11), POP]
        + put("rsTrack", "_visible", [("push", R(11))]) + put("rsThumb", "_visible", [("push", R(11))])
        + [("push", R(11)), NOT, ("if", "end")]
        + cls() + [("store", 13), POP, ("push", R(13), "BACKGROUND_X"), G, ("push", R(13), "BACKGROUND_WIDTH"), G, ADD,
                   ("push", SETTINGS_BAR_GAP), ADD, ("store", 15), POP]
        + put("rsTrack", "_x", [("push", R(15))]) + put("rsThumb", "_x", [("push", R(15))])
        + put("rsTrack", "_y", [("push", R(13), "BACKGROUND_Y"), G])
        + put("rsTrack", "_height", [("push", R(13), "BACKGROUND_HEIGHT"), G])
        + [("push", R(13), "BACKGROUND_HEIGHT"), G, ("push", R(4)), DIV, ("store", 14), POP,
           ("push", R(14), THUMB_LEAST), LT, NOT, ("if", "thumb"), ("push", THUMB_LEAST), ("store", 14), POP,
           ("label", "thumb")]
        + put("rsThumb", "_height", [("push", R(14))])
        + [("push", R(9), R(7)), DIV, ("store", 11), POP, ("push", R(8), 0), LT, ("if", "at"), ("push", R(4), 1), SUB,
           ("push", 0), A_EQUALS2, ("if", "at"), ("push", R(8), R(4), 1), SUB, DIV, ("store", 11), POP, ("label", "at")]
        + put("rsThumb", "_y", [("push", R(13), "BACKGROUND_Y"), G, ("push", R(13), "BACKGROUND_HEIGHT"), G,
                                ("push", R(14)), SUB, ("push", R(11)), MUL, ADD])
        + [("label", "end")])
    return body


SCROLL_REGISTERS = 16  # the method's: r1 this, r2-r15 its own


def _scroll_install(pool):
    """The actions that wrap SettingsScene.prototype.PopulateButtons, once (register 2 as the class's script has it)."""
    path = [x for name in ("views", "optionsmenu", "controls", "SettingsScene", "prototype")
            for x in (("push", name), A_GET_MEMBER)]
    proto = ("r", 2)
    return _as_asm(pool, [("push", "rs"), A_GET_VARIABLE] + path + [
        ("store", 2), A_POP,
        ("push", proto, "rsPopulateButtons"), A_GET_MEMBER, ("push", None), A_EQUALS2, A_NOT, ("if", "done"),
        ("push", proto, "rsPopulateButtons", proto, "PopulateButtons"), A_GET_MEMBER, A_SET_MEMBER,
        ("push", proto, "PopulateButtons"), ("function", SCROLL_REGISTERS, _scroll_method()), A_SET_MEMBER,
        ("label", "done")])


def _edit_list_scroll(script):
    """SettingsScene's script with its list scrolled (_scroll_method), the wrapping added where it ends (so it runs
    also when the class was made already); None when it has it or is not that script."""
    pool = _as_pool(script)
    names = ("SettingsScene", "PopulateButtons", "mEntryInitialPosY", "mEntryCurrentPosY", "mEntryHeight",
             "mSortedData", "objId", "mButtons", "mDataObj", "BACKGROUND_Y", "BACKGROUND_HEIGHT", "CLASS_NAME")
    if pool is None or any(n not in pool for n in names) or _as_text("rsPopulateButtons") in script:
        return None
    if _as_push(_as_name(pool, "CLASS_NAME"))[3:] not in script or b"SettingsScene\0" not in script:
        return None
    acts = _as_actions(script)
    if not acts or acts[-1][1] != 0:  # (it ends with End)
        return None
    at = acts[-1][0]
    return _as_replace(script, at, at + 1, _scroll_install(pool) + b"\x00")


def _edit_scripts(data, *edits, tag=DO_INIT_ACTION):
    """A movie with each of EDITS made, in turn, in each class's script (with TAG DO_ACTION, each of its frames'; an
    edit gives the new script, or None for one it leaves); None when no script changes or DATA is not a movie this can
    read. A script gets longer: its tag and the movie say their new lengths."""
    if len(data) < 9 or data[:3] not in (b"GFX", b"FWS"):  # (an uncompressed movie, as the game's is)
        return None
    try:
        out, last = [], 0
        for code, start, body, end in _swf_tag_list(data):
            if code != tag:
                continue
            own = body + (2 if tag == DO_INIT_ACTION else 0)  # (after the sprite's id)
            old = data[own:end]
            script = old
            for edit in edits:
                script = edit(script) or script
            if script == old:
                continue
            content = data[body:own] + script
            out += [data[last:start], struct.pack("<HI", (code << 6) | 0x3F, len(content)), content]
            last = end
        if not out:
            return None
        movie = bytearray(b"".join(out) + data[last:])
        struct.pack_into("<I", movie, 4, len(movie))
        return bytes(movie)
    except (struct.error, ValueError, IndexError, Unsupported):
        return None


def edit_display_settings(data):
    """Adv Display Settings' movie with a locked row greyed and its list scrolled; None when it has that already
    or is not the expected file."""
    return _edit_scripts(data, _edit_row_color, _edit_list_scroll)


# --- the mixer's list, with rows for players 3 and 4 ------------------------------------------------------
# MixerScene (the one list of the mixer's movie) draws row i at MIXER_ENTRY_STARTPOS_Y (157) + i * mEntryHeight, a
# slider's height and 8: its eight rows end at about 570 on a panel that ends at 680, and it has no scroll. With the
# rows edit_players_mixer adds there are ten or twelve. The edit makes a row's y, where there are more than eight,
#
#   yPos: this.mSortedData.length < 9 ? <as it was> : MIXER_TOP + i * (MIXER_LAST - MIXER_TOP) / (length - 1)
#
# so a longer list starts higher, its rows closer together as far as it takes. Eight rows are drawn as before.
MIXER = "gfxassets/views/mixermenu.gfx"
MIXER_ROWS, MIXER_TOP, MIXER_LAST = 8, 84, 600  # the game's rows; the first and last row's y in a longer list


def _edit_mixer_places(script):
    """MixerScene's script with the places of a list longer than the game's (above); None when it has them already or
    is not the script this knows."""
    pool = _as_pool(script)
    names = ("MixerScene", "yPos", "MIXER_ENTRY_STARTPOS_Y", "mEntryHeight", "mSortedData", "length")
    if pool is None or any(n not in pool for n in names):
        return None
    this = bytes([P_REGISTER, 1])
    head = _as_push(_as_name(pool, "yPos"), this, _as_name(pool, "MIXER_ENTRY_STARTPOS_Y")) + bytes([A_GET_MEMBER])
    tail = this + _as_name(pool, "mEntryHeight")
    step = bytes([A_PUSH]) + struct.pack("<H", 2 + len(tail)) + bytes([P_REGISTER])
    found = [(m.start(), m.end(), m.group(1)[0]) for m in re.finditer(  # (the row's register)
        re.escape(head + step) + b"(.)" + re.escape(tail + bytes([A_GET_MEMBER, A_MULTIPLY, A_ADD2])), script, re.S)]
    if len(found) != 1:
        return None
    at, end, row = found[0]
    if at not in {start for start, _, _, _ in _as_actions(script)}:
        return None
    this, row, get = ("r", 1), ("r", row), A_GET_MEMBER
    count = [("push", this, "mSortedData"), get, ("push", "length"), get]
    return _as_replace(script, at, end, _as_asm(pool, [
        ("push", "yPos")] + count + [("push", MIXER_ROWS + 1), A_LESS2, ("if", "game"),
        ("push", MIXER_TOP, row, MIXER_LAST - MIXER_TOP), A_MULTIPLY] + count + [
        ("push", 1), A_SUBTRACT, A_DIVIDE, A_ADD2, ("jump", "placed"), ("label", "game"),
        ("push", this, "MIXER_ENTRY_STARTPOS_Y"), get, ("push", row, this, "mEntryHeight"), get, A_MULTIPLY, A_ADD2,
        ("label", "placed")]))


def edit_mixer(data):
    """The mixer's movie with the places of a longer list; None when it has them already or is not the expected file."""
    return _edit_scripts(data, _edit_mixer_places)


# --- the Multiplayer menu, with its locked entries greyed ---------------------------------------------------
# The game marks an entry of the Multiplayer menu that is not open with "Disabled", and the arrow keys pass it by, but
# the menu's movie draws it as it draws the others. With more than two players three entries are locked so
# (players_menu.c). MPMainScene's PopulateButtons has a colour for a demo's menu, though:
#
#   if (this.mDataObj.IsE3MainMenu && id != "sessionmode") entry.fontColor = rs.common.Prefs.GREY_CLR;
#
# and it is the grey of a button that is off on the options (SWAP CABLE ASSIGNMENT). The edit asks the button's own
# "Disabled" in place of the demo.
MP_MAIN = "gfxassets/views/mp_main.gfx"


def _edit_locked_entries(script):
    """MPMainScene's script with a locked entry grey (above); None when it has that already or is not the script this
    knows."""
    pool = _as_pool(script)
    names = ("MPMainScene", "mDataObj", "IsE3MainMenu", "label", "Label", "fontColor", "rs", "common", "Prefs",
             "GREY_CLR")
    if pool is None or any(n not in pool for n in names):
        return None
    get = A_GET_MEMBER
    demo = _as_asm(pool, [("push", ("r", 1), "mDataObj"), get, ("push", "IsE3MainMenu"), get, A_NOT]) + bytes([A_IF])
    at = script.find(demo)
    if at < 0 or script.count(demo) != 1 or at not in {start for start, _, _, _ in _as_actions(script)}:
        return None
    body = at + len(demo) + 4  # (the branch's offset, past the colour)
    end = body + struct.unpack_from("<h", script, body - 2)[0]
    # the button is the register `"label": button.Label` reads, where the entry starts; the entry the one coloured
    label = re.escape(bytes([A_PUSH]) + struct.pack("<H", 6) + _as_name(pool, "label") + bytes([P_REGISTER]))
    button = re.findall(label + b"(.)" + re.escape(_as_name(pool, "Label")), script[:at], re.S)

    def grey(entry):
        return _as_asm(pool, [("push", ("r", entry), "fontColor", "rs"), A_GET_VARIABLE, ("push", "common"), get,
                              ("push", "Prefs"), get, ("push", "GREY_CLR"), get, A_SET_MEMBER])
    colour = [c for c in map(grey, range(256)) if script[body:end].endswith(c)]
    if len(button) != 1 or len(colour) != 1:
        return None
    return _as_replace(script, at, end, _as_asm(pool, [("push", ("r", button[0][0]), "Disabled"), get, A_NOT])
                       + _as_branch(A_IF, len(colour[0])) + colour[0])


def edit_multiplayer(data):
    """The Multiplayer menu's movie with its locked entries grey; None when it has that already or is not the expected
    file."""
    return _edit_scripts(data, _edit_locked_entries)


# --- the notices over a song, with a place given ------------------------------------------------------------
# A song's title, a switch of tone and the rest are clips of one movie, each kind at a place of its own on the whole
# screen. Its UpdateFromObject makes one from the data the game gives:
#
#   mNotifications[data.ID] = this.attachMovie(data.Style, "notificationMC_" + data.ID, ..., {_x: ..., _y: ..., ...});
#   mNotifications[data.ID].Init(data);
#
# The edit, between the two, puts it where the data says when that has a PlaceScale, which only a song for three or
# four gives (players_text.c): its corner in PlaceX and PlaceY, and its size in percent.
NOTIFICATIONS = "gfxassets/views/notifications.gfx"
NOTICE_PLACE = (("_x", "PlaceX"), ("_y", "PlaceY"), ("_xscale", "PlaceScale"), ("_yscale", "PlaceScale"))


def _edit_notice_place(script):
    """The movie's script with a notice's place (above); None when it has that already or is not the script this
    knows."""
    pool = _as_pool(script)
    if pool is None or any(n not in pool for n in ("attachMovie", "mNotifications", "ID", "Init")):
        return None
    if any(_as_text(key) in script for _, key in NOTICE_PLACE):
        return None
    get = A_GET_MEMBER
    made = _as_asm(pool, [("push", 4, ("r", 1), "attachMovie"), A_CALL_METHOD, A_SET_MEMBER])
    rest = _as_value(pool, 1) + _as_name(pool, "mNotifications")  # (after the register that has the data)
    push = bytes([A_PUSH]) + struct.pack("<H", 2 + len(rest)) + bytes([P_REGISTER])
    found = [(m.start() + len(made), m.group(1)[0]) for m in re.finditer(
        re.escape(made + push) + b"(.)" + re.escape(rest + bytes([A_GET_VARIABLE])), script, re.S)]
    if len(found) != 1 or found[0][0] not in {start for start, _, _, _ in _as_actions(script)}:
        return None
    at, data = found[0][0], ("r", found[0][1])
    place = [("push", data, "PlaceScale"), get, A_NOT, ("if", "own")]
    for member, key in NOTICE_PLACE:
        place += [("push", "mNotifications"), A_GET_VARIABLE, ("push", data, "ID"), get, get,
                  ("push", member, data, key), get, A_SET_MEMBER]
    return _as_replace(script, at, at, _as_asm(pool, place + [("label", "own")]))


def edit_notifications(data):
    """The notices' movie with a place for one that is given it; None when it has that already or is not the expected
    file."""
    return _edit_scripts(data, _edit_notice_place, tag=DO_ACTION)


# --- the pause menu's small tuners, for players 3 and 4 too ------------------------------------------------
# A song's pause menu has a small tuner at its bottom left for each of the game's two players. Its movie's InitOthers
# makes the first, and the second when the game gives data for it (ChromaticTunerP2), a step above which the first
# then goes:
#
#   mChromaticTuner = this.AttachMovie("ChromaticTuner", "chromaticTunerMC", depth, {_x: 72, _y: 665});
#   mDataObj.ChromaticTuner.ID = "ChromaticTuner";  mChromaticTuner.Init(mDataObj.ChromaticTuner);
#   if (mDataObj.ChromaticTunerP2 != undefined) { <the same for it>;  mChromaticTuner._y -= 60; }
#
# The edit, after that, makes one more for each of PAUSE_TUNERS that has data, which only a song for three or four
# gives (players_pause.c): where the second was made, of its size, with those before it a step further up.
PAUSE = "gfxassets/views/pausemenu.gfx"
PAUSE_TUNERS = ("ChromaticTunerP3", "ChromaticTunerP4")  # the data, and the ID, of a tuner of players 3 and 4
PAUSE_TUNER_STEP = 60  # the movie's own, from one to the next
A_INIT_OBJECT = 0x43


def _edit_pause_tuners(script):
    """PauseMenu's script with a small tuner for players 3 and 4 (above); None when it has them already or is not the
    script this knows."""
    pool = _as_pool(script)
    game = ("ChromaticTuner", "ChromaticTunerP2")
    names = ("PauseMenu", "InitOthers", "mDataObj", "AttachMovie", "getNextHighestDepth", "Init", "ID", "_x", "_y",
             "_xscale", "_yscale") + game + tuple("m" + t for t in game)
    if pool is None or any(n not in pool for n in names) or any(_as_text(t) in script for t in PAUSE_TUNERS):
        return None
    this, get, put = ("r", 1), A_GET_MEMBER, A_SET_MEMBER

    def up(tuner):  # (as the game's own, whose step is the number here)
        return [("push", this, "m" + tuner), get, ("push", "_y", this, "m" + tuner), get, ("push", "_y"), get,
                ("push", PAUSE_TUNER_STEP), A_SUBTRACT, put]
    last = _as_asm(pool, up(game[0]))
    at = script.find(last) + len(last)
    if script.count(last) != 1 or at not in {start for start, _, _, _ in _as_actions(script)}:
        return None
    whole = re.escape(bytes([P_INT])) + b"(.{4})"  # where the second is made: the numbers after "_x" and "_y"
    place = re.findall(re.escape(bytes([P_REGISTER, 1]) + _as_name(pool, "m" + game[1]) + _as_name(pool, "_x")) + whole
                       + re.escape(_as_name(pool, "_y")) + whole, script, re.S)
    if len(place) != 1:
        return None
    x, y = (struct.unpack("<i", v)[0] for v in place[0])
    more, before = [], list(game)
    for tuner in PAUSE_TUNERS:
        clip, data = "m" + tuner, [("push", this, "mDataObj"), get, ("push", tuner), get]
        more += data + [("push", None), A_EQUALS2, ("if", "made"),
                        ("push", this, clip, "_x", x, "_y", y, 2), A_INIT_OBJECT,
                        ("push", 0, this, "getNextHighestDepth"), A_CALL_METHOD,
                        ("push", tuner[0].lower() + tuner[1:] + "MC", game[0], 4, this, "AttachMovie"), A_CALL_METHOD,
                        put]
        for scale in ("_xscale", "_yscale"):
            more += [("push", this, clip), get, ("push", scale, this, "m" + game[1]), get, ("push", scale), get, put]
        more += data + [("push", "ID", tuner), put] + data + [("push", 1, this, clip), get, ("push", "Init"),
                                                               A_CALL_METHOD, A_POP]
        for earlier in before:
            more += up(earlier)
        before.append(tuner)
    return _as_replace(script, at, at, _as_asm(pool, more + [("label", "made")]))


def edit_pause(data):
    """The pause menu's movie with a small tuner for players 3 and 4; None when it has them already or is not the
    expected file."""
    return _edit_scripts(data, _edit_pause_tuners)


# The tuner's stage: TunerScene makes a text for each of its lines of a tuning (InitTextFields, CreateText) when it is
# first shown, and has no UpdateTextFields, which the scenes' base calls (if there is one) each time the game gives
# new data. So with three or four the stage, shown again for players 3 and 4, kept the first pair's lines.
TUNER = "gfxassets/views/tunermenu.gfx"
TUNER_LINES = ("P1Tuning", "P2Tuning")  # the IDs of the lines in the data's TextFields, and of their texts
TUNER_RIGHT = 1280 - 70  # where a line ends, as CreateText puts it: 1280 less its width and 70


def _tuner_lines_method():
    """UpdateTextFields: each line that the data and the scene have gets the data's text, and its place again."""
    this, data, text, get, put = ("r", 1), ("r", 2), ("r", 3), A_GET_MEMBER, A_SET_MEMBER
    body = []
    for line in TUNER_LINES:
        body += [("push", this, "mDataObj"), get, ("push", "TextFields"), get, ("push", line), get, ("store", 2), A_POP,
                 ("push", data, None), A_EQUALS2, ("if", line),
                 ("push", this, "mTextFields"), get, ("push", line), get, ("store", 3), A_POP,
                 ("push", text, None), A_EQUALS2, ("if", line),
                 ("push", text, "text", data, "Text"), get, put,
                 ("push", text, "_x", TUNER_RIGHT, text, "textWidth"), get, A_SUBTRACT, put,
                 ("label", line)]
    return body


def _tuner_lines_install(pool):
    """The actions that give TunerScene.prototype its UpdateTextFields, unless it has one (register 2 as the class's
    script has it)."""
    path = [x for name in ("views", "tuner", "TunerScene", "prototype") for x in (("push", name), A_GET_MEMBER)]
    proto = ("r", 2)
    return _as_asm(pool, [("push", "rs"), A_GET_VARIABLE] + path + [
        ("store", 2), A_POP,
        ("push", proto, "UpdateTextFields"), A_GET_MEMBER, ("push", None), A_EQUALS2, A_NOT, ("if", "done"),
        ("push", proto, "UpdateTextFields"), ("function", 4, _tuner_lines_method()), A_SET_MEMBER,
        ("label", "done")])


def _edit_tuner_lines(script):
    """TunerScene's script with its lines of a tuning written again with new data (above), added where it ends; None
    when it has that or is not that script."""
    pool = _as_pool(script)
    names = ("TunerScene", "InitTextFields", "CreateText", "mTextFields", "mDataObj", "TextFields", "CLASS_NAME")
    if pool is None or any(n not in pool for n in names) or any(_as_text(n) not in script for n in TUNER_LINES):
        return None
    install = _tuner_lines_install(pool)
    acts = _as_actions(script)
    if install in script or not acts or acts[-1][1] != 0:  # (it ends with End)
        return None
    at = acts[-1][0]
    return _as_replace(script, at, at + 1, install + b"\x00")


def edit_tuner(data):
    """The tuner's movie with its lines of a tuning shown again when the game changes them; None when it has that
    already or is not the expected file."""
    return _edit_scripts(data, _edit_tuner_lines)


# --- the names over the highways in a song's pause menu, for players 3 and 4 too ----------------------------------
# Over a song's pause menu is the game's panel of its players' names (BibDialog). Its UpdatePathIndicators makes, from
# the data's Player1Path, Player1InputMode and Player1Name and Player2's, an icon of a path and an input
# (mImages[BibDialog.PLAYER_1_PATH_ID], ...) and a name (mTextFields[BibDialog.PLAYER_1_NAME_ID], ...), each time
# they change (it keeps what it made them of in mPlayer1Path, ...); its AdjustPathIndicatorLayouts then puts them in
# their places, and OnUpdate_TransitionOut hides the names as the panel goes. The panel's other texts are in
# mTextFields too, which its other methods place as a title's and fade in.
#
# The edit, at the end of the class's script, has each of the three do what it did, and then the same again for a
# third and a fourth player when the data has Player3Path (which only a song for three or four gives,
# players_names.c): with Player3... and Player4... given as Player1... and Player2..., and the panel's members of
# NAMES_SWAPPED swapped for those of players 3 and 4, so that what it makes, places and hides for them is theirs, kept
# apart from the game's own, of the same look and at the same places as the game's two. A panel without that data
# has theirs taken away. After the places, each player's icon and name goes as far as the data's Player<n>MoveX and
# Player<n>MoveY say, for each player who has them.
DIALOG = "gfxassets/views/dialog.gfx"
NAMES_MORE = ("Player3", "Player4")  # the data of players 3 and 4, as the game's of Player1 and Player2
NAMES_MOVE = ("MoveX", "MoveY")  # Player<n>MoveX, ...: how far the n-th player's icon and name go, in _x and _y
NAMES_SWAPPED = (("mImages", "mMoreImages"), ("mTextFields", "mMoreTextFields"),  # (the game's, players 3 and 4's)
                 ("mPlayer1Path", "mPlayer3Path"), ("mPlayer2Path", "mPlayer4Path"),
                 ("mPlayer1InputMode", "mPlayer3InputMode"), ("mPlayer2InputMode", "mPlayer4InputMode"))
NAMES_KEPT = "mMorePlayers"  # the panel's data, while it has players 3 and 4
NAMES_METHODS = ("UpdatePathIndicators", "AdjustPathIndicatorLayouts", "OnUpdate_TransitionOut")


def _names_class():
    return [("push", "rs"), A_GET_VARIABLE, ("push", "controls"), A_GET_MEMBER, ("push", "BibDialog"), A_GET_MEMBER]


def _names_swap(this, temp):
    """Each of NAMES_SWAPPED's pairs of the panel swapped (TEMP free)."""
    out = []
    for game, ours in NAMES_SWAPPED:
        out += [("push", this, game), A_GET_MEMBER, ("store", temp[1]), A_POP,
                ("push", this, game, this, ours), A_GET_MEMBER, A_SET_MEMBER, ("push", this, ours, temp), A_SET_MEMBER]
    return out


def _names_ours(this, cls, kind, n):
    """Players 3 and 4's of KIND (mImages, mTextFields): the n-th's, of the game's name for the first or second."""
    return [("push", this, "mMore" + kind[1:]), A_GET_MEMBER, ("push", cls, "PLAYER_%d_%s_ID" % (
        n, "PATH" if kind == "mImages" else "NAME")), A_GET_MEMBER, A_GET_MEMBER]


def _names_update():
    """UpdatePathIndicators(data): the game's, and the same for players 3 and 4 (above)."""
    this, data, more, cls, temp, get, put = ("r", 1), ("r", 2), ("r", 3), ("r", 4), ("r", 5), A_GET_MEMBER, A_SET_MEMBER
    body = [("push", data, 1, this, "UpdatePathIndicatorsGame"), A_CALL_METHOD, A_POP] + _names_class() + [
        ("store", 4), A_POP,
        ("push", data, NAMES_MORE[0] + "Path"), get, ("push", None), A_EQUALS2, A_NOT, ("if", "more"),
        ("push", this, NAMES_KEPT, None), put]
    for kind in ("mImages", "mTextFields"):  # (a method of nothing does nothing)
        for n in (1, 2):
            body += [("push", 0)] + _names_ours(this, cls, kind, n) + [
                ("push", "removeMovieClip" if kind == "mImages" else "removeTextField"), A_CALL_METHOD, A_POP]
    body += [x for game, ours in NAMES_SWAPPED for x in (("push", this, ours, None), put)]
    body += [("jump", "done"), ("label", "more"), ("push", this, NAMES_KEPT, data), put]
    for kind in ("mImages", "mTextFields"):
        body += [("push", this, "mMore" + kind[1:]), get, ("push", None), A_EQUALS2, A_NOT, ("if", kind),
                 ("push", this, "mMore" + kind[1:], 0), A_INIT_OBJECT, put, ("label", kind)]
    body += [("push", 0), A_INIT_OBJECT, ("store", 3), A_POP]
    for i, player in enumerate(NAMES_MORE):
        for what in ("Name", "Path", "InputMode"):
            body += [("push", more, "Player%d%s" % (i + 1, what), data, player + what), get, put]
    body += _names_swap(this, temp) + [("push", more, 1, this, "UpdatePathIndicatorsGame"), A_CALL_METHOD,
                                       A_POP] + _names_swap(this, temp) + [("label", "done")]
    return body


def _names_layout():
    """AdjustPathIndicatorLayouts(): the game's, the same for players 3 and 4, and each player's moved (above)."""
    this, data, dx, cls, temp, dy, it, get, put = (("r", 1), ("r", 2), ("r", 3), ("r", 4), ("r", 5), ("r", 6),
                                                   ("r", 7), A_GET_MEMBER, A_SET_MEMBER)
    body = [("push", 0, this, "AdjustPathIndicatorLayoutsGame"), A_CALL_METHOD, A_POP,
            ("push", this, NAMES_KEPT), get, ("store", 2), A_POP, ("push", data, None), A_EQUALS2, ("if", "done")]
    body += _names_class() + [("store", 4), A_POP] + _names_swap(this, temp) + [
        ("push", 0, this, "AdjustPathIndicatorLayoutsGame"), A_CALL_METHOD, A_POP] + _names_swap(this, temp)
    for n in range(1, 5):
        last = "player%d" % n
        body += [("push", data, "Player%d%s" % (n, NAMES_MOVE[0])), get, ("store", 3), A_POP,
                 ("push", data, "Player%d%s" % (n, NAMES_MOVE[1])), get, ("store", 6), A_POP,
                 ("push", dx, None), A_EQUALS2, ("push", dy, None), A_EQUALS2, A_OR, ("if", last)]
        for kind in ("mImages", "mTextFields"):
            game = "PLAYER_%d_%s_ID" % (n, "PATH" if kind == "mImages" else "NAME")
            body += (_names_ours(this, cls, kind, n - 2) if n > 2 else [("push", this, kind), get, ("push", cls, game),
                                                                        get, get])
            body += [("store", 7), A_POP, ("push", it, None), A_EQUALS2, ("if", last + kind)]
            for member, by in (("_x", dx), ("_y", dy)):
                body += [("push", it, member, it, member), get, ("push", by), A_ADD2, put]
            body += [("label", last + kind)]
        body += [("label", last)]
    return body + [("label", "done")]


def _names_out():
    """OnUpdate_TransitionOut(): the game's, and the same for players 3 and 4's (above)."""
    this, temp = ("r", 1), ("r", 5)
    return [("push", 0, this, "OnUpdate_TransitionOutGame"), A_CALL_METHOD, A_POP,
            ("push", this, NAMES_KEPT), A_GET_MEMBER, ("push", None), A_EQUALS2, ("if", "done")] + _names_swap(
        this, temp) + [("push", 0, this, "OnUpdate_TransitionOutGame"), A_CALL_METHOD, A_POP] + _names_swap(
        this, temp) + [("label", "done")]


def _names_install(pool):
    """The actions that give BibDialog.prototype the methods of NAMES_METHODS for players 3 and 4 too (above), the
    game's kept as ...Game, unless it has them (register 2 as the class's script has it)."""
    proto = ("r", 2)
    out = _names_class() + [("push", "prototype"), A_GET_MEMBER, ("store", 2), A_POP,
                            ("push", proto, NAMES_METHODS[0] + "Game"), A_GET_MEMBER, ("push", None), A_EQUALS2, A_NOT,
                            ("if", "done")]
    for method, body, params in zip(NAMES_METHODS, (_names_update(), _names_layout(), _names_out()),
                                    (("data",), (), ())):
        out += [("push", proto, method + "Game", proto, method), A_GET_MEMBER, A_SET_MEMBER,
                ("push", proto, method), ("function", 8, body, params), A_SET_MEMBER]
    return _as_asm(pool, out + [("label", "done")])


def _edit_names(script):
    """BibDialog's script with a name, an icon and a place for players 3 and 4 and each player moved (above), added
    where it ends; None when it has that or is not that script."""
    pool = _as_pool(script)
    names = (("BibDialog", "mImages", "mTextFields", "_x", "_y") + NAMES_METHODS
             + tuple(game for game, _ in NAMES_SWAPPED)
             + tuple("PLAYER_%d_%s_ID" % (n, what) for n in (1, 2) for what in ("PATH", "NAME"))
             + tuple("Player%d%s" % (n, what) for n in (1, 2) for what in ("Name", "Path", "InputMode")))
    if pool is None or any(n not in pool for n in names) or _as_text(NAMES_KEPT) in script:
        return None
    acts = _as_actions(script)
    if not acts or acts[-1][1] != 0:  # (it ends with End)
        return None
    at = acts[-1][0]
    return _as_replace(script, at, at + 1, _names_install(pool) + b"\x00")


def edit_names(data):
    """The panel's movie with the names of players 3 and 4 too, and each player's where the data says; None when it
    has that already or is not the expected file."""
    return _edit_scripts(data, _edit_names)


EDITS = {STARTUP: edit_startup, MISSION: edit_mission, MAIN: edit_main, NOTICES: edit_maingame,
         OPTIONS: edit_options}
BYTE_EDITS = {SONGS_LIST: edit_songs_list}  # (a movie, not text)
MOVIE_EDITS = {DISPLAY_SETTINGS: edit_display_settings}  # a static.psarc movie's own edit, after the lists'
# Learn & Play's: its own list of RS Re-ARMed's options in Adv Display Settings (LP_MENU_OPTIONS; the native half is
# win-x86/shims/win32_menu_options.c)
LP_EDITS = dict(EDITS, **{OPTIONS: edit_options_lp, NOTICES: edit_maingame_lp})
# The Mac game on Linux: its own list too (LINUX_MENU_OPTIONS; the native half is the Mac's, menu_options.c)
LINUX_EDITS = dict(EDITS, **{OPTIONS: edit_options_linux, NOTICES: edit_maingame_linux})
# Learn & Play on Linux: the Mac game's Linux list (LP_LINUX_MENU_OPTIONS; the native half is win32_menu_options.c's,
# built for Linux)
LP_LINUX_EDITS = dict(EDITS, **{OPTIONS: edit_options_lp_linux, NOTICES: edit_maingame_lp_linux})
EDITIONS = ("mac", "learn-play")


def edits_of(edition):
    """(text edits, static.psarc movies' own edits) of EDITION's overlay."""
    if edition not in EDITIONS:
        raise ValueError("no such edition: %s" % edition)
    if edition == "mac":
        return (LINUX_EDITS if HOST == "linux" else EDITS, MOVIE_EDITS)
    return (LP_LINUX_EDITS if HOST == "linux" else LP_EDITS, MOVIE_EDITS)


def edit_file(name, data, edits=EDITS):
    """A file's bytes with its edit made (NAME in lower case, in EDITS or BYTE_EDITS); None when it needs none."""
    if name in BYTE_EDITS:
        edited = BYTE_EDITS[name](data)
        return None if edited is None or edited == data else edited
    # surrogateescape: the main menu's file has bytes that are not UTF-8, and they stay as they are
    text = data.decode("utf-8", "surrogateescape")
    edited = edits[name](text)
    return None if edited is None or edited == text else edited.encode("utf-8", "surrogateescape")


# --- the lists of static.psarc ----------------------------------------------------------------------------

STATIC, STATIC_ORIGINAL = "static.psarc", "static.psarc.original"
VIEWS = "gfxassets/views/"


def static_of(game_dir):
    """The game's own static.psarc in GAME_DIR: static.psarc.original when the copy has it (static.psarc is a link to
    it or to the title logo's static.psarc.rearmed), else static.psarc; None without one."""
    for name in (STATIC_ORIGINAL, STATIC):
        p = os.path.join(game_dir, name)
        if os.path.isfile(p):
            return p
    return None


def plan_movies(static_path, edition="mac"):
    """{movie name: edited bytes} of the menu movies in static.psarc (gfxassets/views/<name>.gfx) whose list
    edit_songs_list changes, or that have an edit of their own (MOVIE_EDITS); the song list's own is cache.psarc's
    (BYTE_EDITS). {} when the archive can't be read, and a movie that can't be is passed by: these are optional, as
    the song list's."""
    movie_edits = edits_of(edition)[1]
    out = {}
    try:
        ps = Psarc(static_path) if static_path else None
    except Exception:  # (any damage: these are optional)
        return out
    if ps is None:
        return out
    try:
        for name in ps.names:
            low = name.lower()
            if not low.startswith(VIEWS) or not low.endswith(".gfx") or "/" in low[len(VIEWS):] or low in BYTE_EDITS:
                continue
            try:
                data = ps.read(name)
                edited = edit_songs_list(data)
                if low in movie_edits:
                    edited = movie_edits[low](edited or data) or edited
            except Exception:  # (a damaged movie or archive entry: passed by)
                continue
            if edited is not None:
                out[low] = edited
    finally:
        ps.close()
    return out


# --- the overlay -------------------------------------------------------------------------------------------

PATCH_DIR = "Update"
PATCH_NAME = "patcharchives.psarc"


def plan(cache_path, edition="mac"):
    """{archive name in cache.psarc: {file name in it: edited bytes}} of what EDITION's overlay changes. An archive
    that can't be read once the menu's files are found, or a BYTE_EDITS file that can't be, is passed by."""
    edits = edits_of(edition)[0]
    out = {}
    ps = Psarc(cache_path)
    try:
        found = set()
        for name in ps.names:
            if not name.lower().endswith(".7z"):
                continue
            try:
                z = SevenZip(ps.read(name))
            except Unsupported:
                if found.issuperset(edits):
                    continue  # (only the song list's movie can be in it)
                raise
            for inner in z.names():
                want = inner.lower()
                if want in found or (want not in edits and want not in BYTE_EDITS):
                    continue
                found.add(want)
                try:
                    edited = edit_file(want, z.read(inner), edits)
                except Unsupported:
                    if want in edits:
                        raise
                    continue
                if edited is not None:
                    out.setdefault(name, {})[inner] = edited
            if len(found) == len(edits) + len(BYTE_EDITS):
                break
    finally:
        ps.close()
    return out


# --- players 3 and 4 ---------------------------------------------------------------------------------------

PLAYERS_ENV = "RS_MODS_PLAYERS"  # the game's switch (mods_shared.h): 4 when it isn't set, 3, or another for the game's two
PLAYERS_DIR = "players/"
PLAYERS_AUDIO = {"mac": "audio/mac", "learn-play": "audio/windows"}  # where an edition's audio.psarc has the banks
PLAYERS_BANKS = ("init.bnk", "core.bnk")
TONE_MANAGER = "manifests/tonemanager.database.json"
# what a song keeps for each player while it is on, a list entry a player: the song's place, the Riff Repeater's
# settings and a replay's name, and the tuner's
PLAYERS_SESSION = {"manifests/games.transient.json": ("Song", "GamePlayers", "Replay", "Beats/VisualDensities"),
                   "manifests/tuning.transient.json": ("Tuning",)}

# the scene a song for several is in, and the second player's things there. The engine loads its archive whole, not
# by a name the overlay can have: the changed one is a file of its own, which the game is given for it (players_scene.c)
SPLIT_ARCHIVE = "base/game_split.psarc"
SPLIT_NAME = "game_split.psarc"
SPLIT_SCENE = "gamexblocks/games/game_split.xblock"
PLAYERS_SCENE = {"GuitarReferencePositionB": ("Position",), "GRCameraBotB": ("Position",),
                 "GRGame_PlaySong_FlowB": ("GameId", "mRenderingViewOverwrite")}


def players_wanted(env=None, options=None):
    """Whether the overlay is to hold players 3 and 4: the game's switch as a start has it, the environment's (ENV) when
    it has one, else the first line for it in OPTIONS, the install's options.env, else yes."""
    value = (os.environ if env is None else env).get(PLAYERS_ENV, "").strip()
    if not value and options:
        try:
            with open(options, encoding="utf-8", errors="replace") as f:
                lines = [[p.strip() for p in line.split("=", 1)] for line in f if "=" in line]
        except OSError:
            lines = []
        value = next((v for k, v in lines if k == PLAYERS_ENV and v), "")
    return value in ("", "3", "4")


def options_of(game_dir):
    """The options.env of the install whose copy GAME_DIR is (<home>/game, which may be a link to another drive)."""
    return os.path.join(os.path.dirname(os.path.abspath(game_dir)), "options.env")


PLAYERS_MARK = (".rearmed", "overlay-players")  # in the copy: its overlay was made with players 3 and 4 asked for


def players_marked(game_dir):
    return os.path.isfile(os.path.join(game_dir, *PLAYERS_MARK))


def mark_players(game_dir, players):
    """Keep what the overlay was made for, also where they could not be made: a start doesn't try that each time."""
    mark = os.path.join(game_dir, *PLAYERS_MARK)
    if not players:
        if os.path.isfile(mark):
            os.unlink(mark)
    elif os.path.isdir(os.path.dirname(mark)):  # (a game folder that is no copy of ours gets no note)
        with open(mark, "w") as f:
            f.write("Update/ was made with RS_MODS_PLAYERS (cache_overlay.py)\n")


PLAYERS_MENU = "manifests/ui_menu_pillar_multiplayer.database.json"
PLAYERS_ROWS = ("Name", "Instrument", "Hand", "HeadStock", "Strings")  # a player's rows on the Multiplayer options
PLAYERS_MAX = ("Max", "OVERRIDE TO MAX")  # a row of ours after them: Override to Max, the profile's (players_menu.c)
PLAYERS_PROFILE = ("Profile", "PROFILE")  # and one after the name of a player of ours: the saved profile to read
PLAYERS_PROFILES = 16  # its places after the first, a profile each (players_menu.c's PROFILES)
PLAYERS_INPUT = ("Input", "INPUT")  # and one after that: the player's input
PLAYERS_INPUTS = 10  # its places after the first, an input each (players_menu.c's INPUTS), and again as microphones
PLAYERS_MODES = 2  # a player of the game's has that many places before the inputs (its GAME_MODES)
PLAYERS_NO_WORDS = r'("ValueText"\s*:\s*)\[(?:\s*"[^"]*"\s*,?)*\s*\]', r'\g<1>[]'  # a row worded by that file


def _players_row(text, nl, after, name, label, more=()):
    """TEXT with the row NAME, labelled LABEL, after the row AFTER and made from the row "Strings" + its player
    (a slider), with the (pattern, replacement) pairs of MORE applied to it; None when a row isn't there."""
    player = after[-2:]
    made = next(iter(_entries(text, "Strings" + player)), None)
    at = next(iter(_entries(text, after)), None)
    if made is None or at is None:
        return None
    row = text[made[0]:made[2]].replace("Strings" + player, name)
    for pat, new in ((r'("Label"\s*:\s*")[^"]*', r'\g<1>%s' % label),) + tuple(more):
        row, n = re.subn(pat, new, row, count=1)
        if n != 1:
            return None
    return text[:at[2]] + "," + nl + _layout(text, at[0])[1] + row + text[at[2]:]


def _players_places(text, rows, first):
    """TEXT with the rows ROWS, a player's in their order, sharing the five places from FIRST that the game's five
    had: the movie puts a row at its place in the order, and a player's panel has room for five. None when a row
    isn't there."""
    for i in reversed(range(1, len(rows))):
        found = next(iter(_entries(text, rows[i])), None)
        if found is None:
            return None
        k, _, end = found
        at = ("%.3f" % (first + i * len(PLAYERS_ROWS) / len(rows))).rstrip("0").rstrip(".")
        row, n = re.subn(r'("SortOrder"\s*:\s*)[\d.]+', r'\g<1>%s' % at, text[k:end], count=1)
        if n != 1:
            return None
        text = text[:k] + row + text[end:]
    return text
PLAYERS_PAGES = (("MP_Options3", {1: 3}), ("MP_Options34", {1: 3, 2: 4}))  # a page: whose rows become whose


def edit_players_options(text):
    """The Multiplayer menus with the options' pages for players 3 and 4 (the game's players_menu.c): two more
    stages of the options' class and movie, MP_Options3 with Player 1's rows as Player 3's and none of Player 2's,
    MP_Options34 with Player 2's as Player 4's too, back from which is MP_Options; and the mark "Players" in the
    action of MP_Options' CONTINUE, by which the game knows the pages are there (an empty object: the game's
    lookup of a member finds objects). Every player also gets a row the game doesn't have, MaxP<n> after
    StringsP<n> and made from it (a slider of NO and YES; the player's six rows then share the five places of the
    game's order, where the movie draws them), which the game shows and players_menu.c fills and reads; and a
    player of the next pages ProfileP<n> and InputP<n> after the name, sliders of no words with a place for each of
    PLAYERS_PROFILES profiles and PLAYERS_INPUTS inputs twice, the second time as microphones, which that file words;
    players 1 and 2 have InputP<n> on the game's page, with PLAYERS_MODES places before the same, and Player 2
    ProfileP2 (edit_players_main). None when the file is not the expected one, or has the pages."""
    stage = next(iter(_entries(text, "MP_Options")), None)
    if stage is None or '"MP_Options3"' in text:
        return None
    key, o, e = stage
    nl, ind = _layout(text, key)
    body = text[o:e]
    ready = next(iter(_entries(body, "ready")), None)
    if ready is None:
        return None
    marked, n = re.subn(r'("OnSelect"\s*:\s*\{)', r'\1 "Players" : {},', body[ready[1]:ready[2]], count=1)
    if n != 1:
        return None
    body = body[:ready[1]] + marked + body[ready[2]:]
    for player in (2, 1):
        body = _players_row(body, nl, "StringsP%d" % player, "%sP%d" % (PLAYERS_MAX[0], player), PLAYERS_MAX[1])
        if body is None:
            return None
    first = body
    for player in (2, 1):  # the game's page: its players' input, which is their profile's
        first = _players_row(first, nl, "NameP%d" % player, "%sP%d" % (PLAYERS_INPUT[0], player), PLAYERS_INPUT[1],
                             (PLAYERS_NO_WORDS, (r'("AcceptedRange"\s*:\s*)\[[^\]]*\]',
                                                 r'\g<1>[0, %d]' % (PLAYERS_MODES - 1 + 2 * PLAYERS_INPUTS))))
        profile = PLAYERS_PROFILE[:1] if player == 2 else ()  # Player 2's profile, which a screen before this asked for
        if first is not None and profile:
            first = _players_row(first, nl, "NameP2", "ProfileP2", PLAYERS_PROFILE[1],
                                 (PLAYERS_NO_WORDS, (r'("AcceptedRange"\s*:\s*)\[[^\]]*\]',
                                                     r'\g<1>[0, %d]' % PLAYERS_PROFILES)))
        if first is None:
            return None
        rows = PLAYERS_ROWS[:1] + profile + PLAYERS_INPUT[:1] + PLAYERS_ROWS[1:] + PLAYERS_MAX[:1]
        first = _players_places(first, ["%sP%d" % (r, player) for r in rows],
                                (player - 1) * len(PLAYERS_ROWS))
        if first is None:
            return None
    pages = ""
    for name, who in PLAYERS_PAGES:
        page = body
        for old, new in (('"Id" : "MP_Options"', '"Id" : "%s"' % name),
                         ('"Alias" : "mp_options"', '"Alias" : "%s"' % name.lower()),
                         ('"BackStage" : "MainMenu"', '"BackStage" : "MP_Options"')):
            pat = re.escape(old).replace(r'\ :\ ', r'\s*:\s*')
            page, n = re.subn(pat, new, page, count=1)
            if n != 1:
                return None
        for row in PLAYERS_ROWS + PLAYERS_MAX[:1]:
            for player in (2, 1):
                found = next(iter(_entries(page, "%sP%d" % (row, player))), None)
                if found is None:
                    return None
                k, _, end = found
                if player not in who:  # the row goes, with the comma after it
                    end = re.compile(r'\s*,?').match(page, end).end()
                    page = page[:k] + page[end:]
                    continue
                entry = page[k:end].replace("%sP%d" % (row, player), "%sP%d" % (row, who[player]))
                if row == "Name":
                    entry, n = re.subn(r'("Label"\s*:\s*")[^"]*', r'\g<1>PLAYER %d' % who[player], entry, count=1)
                    if n != 1:
                        return None
                page = page[:k] + entry + page[end:]
        for player in sorted(who, reverse=True):  # a player of ours: the profile's row after the name, of no words
            n = who[player]
            for (row, label), places in ((PLAYERS_INPUT, 2 * PLAYERS_INPUTS), (PLAYERS_PROFILE, PLAYERS_PROFILES)):
                page = _players_row(page, nl, "NameP%d" % n, "%sP%d" % (row, n), label,
                                    (PLAYERS_NO_WORDS,
                                     (r'("AcceptedRange"\s*:\s*)\[[^\]]*\]', r'\g<1>[0, %d]' % places)))
                if page is None:
                    return None
            rows = (PLAYERS_ROWS[:1] + PLAYERS_PROFILE[:1] + PLAYERS_INPUT[:1] + PLAYERS_ROWS[1:] +
                    PLAYERS_MAX[:1])
            page = _players_places(page, ["%sP%d" % (r, n) for r in rows], (player - 1) * len(PLAYERS_ROWS))
            if page is None:
                return None
        pages += ',%s%s"%s" : %s' % (nl, ind, name, page)
    body = first
    return text[:o] + body + pages + text[e:]


LAS_MENU = "manifests/ui_menu_pillar_learnasong.database.json"
PLAYERS_REVIEW = ("LearnASong_SongReview", "las_songreview")  # the results page after a song: its stage and alias


def edit_players_review(text):
    """The Learn a Song menus with a second stage of the results page after a song, LearnASong_SongReview34, the
    game's again under a name of its own: a page can't lead to itself, and the game's leads to this one for players 3
    and 4 (players_results.c). None when the file is not the expected one, or has the stage."""
    name, alias = PLAYERS_REVIEW
    # (other stages have an entry of its name, of how the one page gives way to the other)
    stage = next((s for s in _entries(text, name) if '"Controller"' in text[s[1]:s[2]]), None)
    if stage is None or '"%s34"' % name in text:
        return None
    key, o, e = stage
    nl, ind = _layout(text, key)
    page = text[o:e]
    for member, value in (("Id", name), ("Alias", alias)):
        page, n = re.subn(r'("%s"\s*:\s*"%s)"' % (member, value), r'\g<1>34"', page, count=1)
        if n != 1:
            return None
    return text[:e] + ',%s%s"%s34" : %s' % (nl, ind, name, page) + text[e:]


PLAYERS_ASKS_KEPT = "OnSelectMPKept"  # players_menu.c's ASKS_KEPT


def edit_players_main(text):
    """The main menu with MULTIPLAYER going straight to the Multiplayer options: its way by ProfileSelect, the screen
    that asks for Player 2's profile ("OnSelectMP"; the game takes "OnSelect" where there is none), is kept under
    another name, as the options have the row ProfileP2 for it. players_menu.c gives it its name back where that row
    has no profile for Player 2. None when the file is not the expected one, or has the way gone."""
    entry = next(iter(_entries(text, "multiplayer")), None)
    if entry is None:
        return None
    key, o, e = entry
    way = next(iter(_entries(text[o:e], "OnSelectMP")), None)
    if way is None or '"ProfileSelect"' not in text[o + way[1]:o + way[2]] or '"MP_Options"' not in text[o:e]:
        return None
    at = o + way[0]
    return text[:at] + text[at:].replace('"OnSelectMP"', '"%s"' % PLAYERS_ASKS_KEPT, 1)


PLAYERS_MIXER = (("guitarVolume", "GUITAR"), ("bassVolume", "BASS"))  # a player's rows on the mixer: <row>Player<n>


def edit_players_mixer(text):
    """The options' menus with rows for players 3 and 4 on the mixer (the stage MixerMenu, the options' and the pause
    menu's): guitarVolumePlayer<n> and bassVolumePlayer<n>, after Player 2's and made from them, the rows after them
    four places down. Only in multiplayer (the game takes a row marked NotInSP from the list in single player);
    players_mixer.c takes those of a player who isn't in, gives the rest their value and makes their sound follow.
    None when the file is not the expected one, or has the rows."""
    stage = next(iter(_entries(text, "MixerMenu")), None)
    if stage is None:
        return None
    body = text[stage[1]:stage[2]]
    if '"guitarVolumePlayer3"' in body:
        return None
    last = next(iter(_entries(body, PLAYERS_MIXER[-1][0] + "Player2")), None)
    if last is None:
        return None
    nl, ind = _layout(body, last[0])
    sort = r'("SortOrder"\s*:\s*)(\d+)'
    order = re.search(sort, body[last[1]:last[2]])
    if order is None:
        return None
    after, rows = int(order.group(2)), ""
    for player in (3, 4):
        for row, word in PLAYERS_MIXER:
            made = next(iter(_entries(body, row + "Player2")), None)
            if made is None:
                return None
            after += 1
            entry = body[made[0]:made[2]].replace(row + "Player2", "%sPlayer%d" % (row, player))
            for pat, new in ((r'("Label"\s*:\s*")[^"]*', r'\g<1>PLAYER %d %s VOLUME' % (player, word)),
                             (sort, r'\g<1>%d, "NotInSP" : true' % after)):
                entry, n = re.subn(pat, new, entry, count=1)
                if n != 1:
                    return None
            rows += "," + nl + ind + entry
    old, more = int(order.group(2)), 2 * len(PLAYERS_MIXER)
    buttons = _open_of(body, last[0])
    end = _close(body, buttons)

    def down(m):
        return m.group(1) + str(int(m.group(2)) + (more if int(m.group(2)) > old else 0))
    body = (body[:buttons] + re.sub(sort, down, body[buttons:last[2]]) + rows + re.sub(sort, down, body[last[2]:end])
            + body[end:])
    return text[:stage[1]] + body + text[stage[2]:]


PLAYERS_CHOICES = ("techniquesMP", "guitarcadeMP")  # players 3 and 4's on a song's page (players_arrangement.c)


def edit_players_arrangements(text):
    """The menus of Learn a Song with a button for each of players 3 and 4 on a song's page (the stage
    LearnASong_SongOptions), after Player 2's (songOptions2P) and made from it: the list of the song's arrangements,
    for that player. The page's movie places a button by its ID, and one it doesn't know nowhere; the IDs of
    PLAYERS_CHOICES are two it has for multiplayer that the game gives no button. players_arrangement.c takes off those
    of a player who isn't in, gives the rest their words and makes the list theirs. None when the file is not the
    expected one, or has a button of those IDs."""
    if any('"%s"' % b in text for b in PLAYERS_CHOICES):
        return None
    stage = next((s for s in _entries(text, "LearnASong_SongOptions") if '"songOptions2P"' in text[s[1]:s[2]]), None)
    if stage is None:
        return None
    body = text[stage[1]:stage[2]]
    second = next(iter(_entries(body, "songOptions2P")), None)
    if second is None:
        return None
    nl, ind = _layout(body, second[0])
    made, rows = body[second[0]:second[2]], ""
    order = re.search(r'"SortOrder"\s*:\s*(\d+)', made)
    if order is None:
        return None
    for i, button in enumerate(PLAYERS_CHOICES):
        row = made.replace('"songOptions2P"', '"%s"' % button)
        row = re.sub(r'("SortOrder"\s*:\s*)\d+', r'\g<1>%d' % (int(order.group(1)) + 1 + i), row, count=1)
        rows += "," + nl + ind + row
    at = stage[1] + second[2]
    return text[:at] + rows + text[at:]


def plan_movie(static_path, movie, edit):
    """MOVIE of static.psarc with its EDIT made, or None when it can't be. Without the mixer's (edit_mixer) the mixer
    gets no rows for players 3 and 4 either, as they would run off its panel; without the Multiplayer menu's
    (edit_multiplayer) its locked entries look like the others; without the notices' (edit_notifications) a song's
    title and the names of its tones are where the game has them."""
    try:
        ps = Psarc(static_path) if static_path else None
        if ps is None:
            return None
        try:
            name = next((n for n in ps.names if n.lower() == movie), None)
            return None if name is None else edit(ps.read(name))
        finally:
            ps.close()
    except Exception:  # (any damage: optional, as plan_movies' are)
        return None


def edit_players_session(text, keys):
    """A session file with an entry for players 3 and 4 in each list of KEYS (a list in an object: its path, with
    slashes), a copy of the second player's."""
    data = json.loads(text)
    for key in keys:
        entries = data
        for part in key.split("/"):
            entries = entries[part]
        if not isinstance(entries, list) or len(entries) < 2:
            raise ValueError("%s has no entry for each player" % key)
        while len(entries) < 4:
            entries.append(json.loads(json.dumps(entries[1])))
    return json.dumps(data, indent=2, ensure_ascii=False)


def edit_players_scene(text):
    """The split game's scene with a highway's place, a camera and a part of the song for players 3 and 4: copies of
    the second player's three, one further along each, with the player's number and group of drawn things."""
    ends = text.rindex("</entitySet>")
    entities = {}
    for m in re.finditer(r"[ \t]*<entity\s(?:(?!<entity\s).)*?</entity>\r?\n", text[:ends], re.S):
        name = re.search(r'\sname="([^"]*)"', m.group())
        entities[name.group(1) if name else ""] = m.group()
    second = {}
    for name in PLAYERS_SCENE:
        found = re.search(r'\sid="([0-9a-f]{32})"', entities.get(name, ""))
        if not found:
            raise ValueError("%s has no %s" % (SPLIT_SCENE, name))
        second[name] = found.group(1)

    def dashed(i):
        return "-".join((i[:8], i[8:12], i[12:16], i[16:20], i[20:]))

    def value(entity, prop, change):
        new, n = re.subn(r'(name="%s">\s*<set\s+value=")([^"]*)' % prop,
                         lambda m: m.group(1) + change(m.group(2)), entity)
        if n != 1:
            raise ValueError("%s: no %s" % (SPLIT_SCENE, prop))
        return new

    def further(player):  # the first player's highway is at 0 of the second axis, the second's at 1000
        def change(v):
            x, y, z = v.split(",")
            return "%s, %s,%s" % (x, repr(float(y) + 1000 * (player - 2)), z)
        return change

    out = ""
    for player in (3, 4):
        for name, props in PLAYERS_SCENE.items():
            entity = entities[name]
            for old in second.values():
                new = hashlib.md5(("%s player %d" % (old, player)).encode()).hexdigest()
                entity = entity.replace(old, new).replace(dashed(old), dashed(new))
            entity = entity.replace('name="%s"' % name, 'name="%s"' % (name[:-1] + "ABCD"[player - 1]))
            for prop in props:
                entity = value(entity, prop, {"GameId": lambda v: str(player), "Position": further(player),
                                              "mRenderingViewOverwrite": lambda v: str(9 + player)}[prop])
            out += entity
    at = text.rindex("\n", 0, ends) + 1
    return text[:at] + out + text[at:]


def plan_players_scene(path):
    """The archive PATH, base/game_split.psarc, with players 3 and 4 in its scene."""
    if not os.path.isfile(path):
        raise Unsupported("no %s" % SPLIT_ARCHIVE)
    ps = Psarc(path)
    try:
        files = [(n, ps.read(n)) for n in ps.names]
    finally:
        ps.close()
    packed = SPLIT_SCENE + ".7z"
    data = next((d for n, d in files if n.lower() == packed), None)
    if data is None:
        raise Unsupported("no %s in %s" % (packed, SPLIT_ARCHIVE))
    try:
        new = edit_players_scene(SevenZip(data).read(SPLIT_SCENE).decode("utf-8")).encode("utf-8")
    except (KeyError, ValueError) as e:
        raise Unsupported(str(e) or type(e).__name__)
    data = rewrite_7z(data, {SPLIT_SCENE: new})
    return write_psarc([(n, data if n.lower() == packed else d) for n, d in files], (path,))


def plan_players(cache_path, audio_path, changes, edition="mac", mixer=None):
    """[(name in the overlay, bytes)] of players 3 and 4 for EDITION's cache.psarc and audio.psarc: the two banks,
    and the archive with the tone manager's settings, which also gets what the overlay changes in it (CHANGES,
    plan's). With MIXER, the mixer's movie with room for their rows (plan_movie's), also that and the rows. Raises
    Unsupported when they can't be made."""
    folder = PLAYERS_AUDIO.get(edition)
    if folder is None:
        raise Unsupported("not for the %s game yet" % edition)
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))  # (python3 -I, as psarc_key above)
    try:
        import bank_players
    except ImportError:
        raise Unsupported("bank_players.py is not beside cache_overlay.py")
    finally:
        del sys.path[0]
    if not audio_path or not os.path.isfile(audio_path):
        raise Unsupported("no audio.psarc beside cache.psarc")
    try:
        au = Psarc(audio_path)
        try:
            banks = [au.read("%s/%s" % (folder, b)) for b in PLAYERS_BANKS]
        finally:
            au.close()
        init, core, _ = bank_players.make(*banks)
        out = [("%s%s/%s" % (PLAYERS_DIR, folder, b), data) for b, data in zip(PLAYERS_BANKS, (init, core))]
        ps = Psarc(cache_path)
        try:
            for name in ps.names:
                if not name.lower().endswith(".7z"):
                    continue
                data = ps.read(name)
                try:
                    z = SevenZip(data)
                except Unsupported:
                    continue
                inner = next((n for n in z.names() if n.lower() == TONE_MANAGER), None)
                if inner is None:
                    continue
                text = z.read(inner).decode("utf-8")
                settings = json.loads(text)
                bank_players.add_nodes(settings)
                files = dict(changes.get(name, {}))
                files[inner] = json.dumps(settings, indent=2, ensure_ascii=False).encode("utf-8")
                # The launchers take the scene as the sign that the players are ready. Without both the options
                # and the way straight to them, leave out their whole overlay so no scene is made.
                for path, edit, encoding in ((PLAYERS_MENU, edit_players_options, "utf-8"),
                                             (MAIN, edit_players_main, "latin-1")):
                    menu = next((n for n in z.names() if n.lower() == path), None)
                    if menu is None:
                        raise Unsupported("no %s in %s" % (path, name))
                    changed = edit(files.get(menu, z.read(menu)).decode(encoding))
                    if changed is None:
                        raise Unsupported("can't edit %s in %s" % (path, name))
                    files[menu] = changed.encode(encoding)
                options = next((n for n in z.names() if n.lower() == OPTIONS), None)
                if options is not None and mixer is not None:  # and their volumes on the mixer
                    rows = edit_players_mixer(files.get(options, z.read(options)).decode("utf-8"))
                    if rows is not None:
                        files[options] = rows.encode("utf-8")
                        out.append((MIXER, mixer))
                songs = next((n for n in z.names() if n.lower() == LAS_MENU), None)
                for edit in (edit_players_review, edit_players_arrangements) if songs is not None else ():
                    # and their page of the results after a song, and their arrangements on a song's page
                    more = edit(files.get(songs, z.read(songs)).decode("utf-8"))
                    if more is not None:
                        files[songs] = more.encode("utf-8")
                for n in z.names():  # and what a song keeps for each of them
                    if n.lower() in PLAYERS_SESSION:
                        text = files.get(n, z.read(n)).decode("utf-8")
                        files[n] = edit_players_session(text, PLAYERS_SESSION[n.lower()]).encode("utf-8")
                return out + [(PLAYERS_DIR + name, rewrite_7z(data, files))]
        finally:
            ps.close()
    except (bank_players.BankError, KeyError, ValueError, TypeError, AttributeError, IndexError, struct.error) as e:
        # (banks or settings of another shape than the game's: the overlay is made without the players' files)
        raise Unsupported(str(e) or type(e).__name__)
    raise Unsupported("no %s in cache.psarc" % TONE_MANAGER)


def audio_of(game_dir):
    return os.path.join(game_dir, "audio.psarc")


def build(cache_path, static_path=None, edition="mac", players=False, audio_path=None):
    """(patcharchives.psarc as bytes, [changed file names]) for EDITION's cache.psarc and the static.psarc beside it;
    (None, []) when they need no change. With PLAYERS also players 3 and 4 from AUDIO_PATH (plan_players), left out
    with a line on stderr when they can't be made. The psarc holds the changed cacheN.7z archives under their own names and
    the changed menu movies under theirs. An archive with a menu file that can't be rewritten (Unsupported: a solid
    one) costs the whole overlay, one with only BYTE_EDITS files only those."""
    edits = edits_of(edition)[0]
    global _notice_more
    _notice_more = bool(players) and edition in PLAYERS_AUDIO
    try:
        changes = plan(cache_path, edition)
    finally:
        _notice_more = False
    movies = plan_movies(static_path, edition)
    entries, names = [], []
    if changes:
        ps = Psarc(cache_path)
        try:
            for name, files in sorted(changes.items()):
                try:
                    entries.append((name, rewrite_7z(ps.read(name), files)))
                except Unsupported:
                    if any(f.lower() in edits for f in files):
                        raise
                    continue
                names += files
        finally:
            ps.close()
    entries += sorted(movies.items())
    names += movies
    if players:
        try:
            more = plan_players(cache_path, audio_path, changes, edition,
                                plan_movie(static_path, MIXER, edit_mixer))
            for name, edit in ((MP_MAIN, edit_multiplayer), (NOTIFICATIONS, edit_notifications), (PAUSE, edit_pause),
                               (TUNER, edit_tuner), (DIALOG, edit_names)):
                movie = plan_movie(static_path, name, edit)
                more += [(name, movie)] if movie is not None else []
            entries += more
            names += [n for n, _ in more]
        except Unsupported as e:
            sys.stderr.write("players 3 and 4: not in the overlay (%s)\n" % e)
    if not entries:
        return None, []
    return write_psarc(entries, (cache_path,)), sorted(names)


def make(game_dir, edition="mac", players=None):
    """Write (or remove) GAME_DIR/Update/patcharchives.psarc for GAME_DIR/cache.psarc and its static.psarc, for
    EDITION's game (gamefiles.py's), with players 3 and 4 if PLAYERS (None: as the settings say, players_wanted).
    Returns the names of the files the overlay changes ([] when there is none). Raises Unsupported when the cache
    cannot be read (the overlay is then removed)."""
    dst = os.path.join(game_dir, PATCH_DIR, PATCH_NAME)
    cache = os.path.join(game_dir, "cache.psarc")
    if players is None:
        players = edition in PLAYERS_AUDIO and players_wanted(options=options_of(game_dir))
    try:
        data, names = (build(cache, static_of(game_dir), edition, players, audio_of(game_dir))
                       if os.path.isfile(cache) else (None, []))
    except Unsupported:
        remove(game_dir)
        mark_players(game_dir, players)
        raise
    if data is None:
        remove(game_dir)
        mark_players(game_dir, players)
        return []
    scene = None
    if any(n.startswith(PLAYERS_DIR) for n in names):
        try:
            scene = plan_players_scene(os.path.join(game_dir, *SPLIT_ARCHIVE.split("/")))
            names = names + [PATCH_DIR + "/" + SPLIT_NAME]
        except Unsupported as e:
            sys.stderr.write("players 3 and 4: no scene for a song of theirs (%s)\n" % e)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    split = os.path.join(game_dir, PATCH_DIR, SPLIT_NAME)
    if scene is None and os.path.isfile(split):
        os.unlink(split)
    for to, what in ((dst, data), (split, scene)):
        if what is not None:
            part = "%s.%d.part" % (to, os.getpid())  # (two starts at once: each its own)
            with open(part, "wb") as f:
                f.write(what)
            os.replace(part, to)
    mark_players(game_dir, players)
    return names


def follow_players(game_dir, edition="mac"):
    """Make EDITION's overlay again when players 3 and 4 were switched on or off since it was made. Returns make's
    names, or None when it is as the settings ask."""
    players = players_wanted(options=options_of(game_dir))
    return None if players == players_marked(game_dir) else make(game_dir, edition, players)


def remove(game_dir):
    """Remove the overlay (and Update/ when that leaves it empty)."""
    d = os.path.join(game_dir, PATCH_DIR)
    for p in (os.path.join(d, PATCH_NAME), os.path.join(d, SPLIT_NAME)):
        if os.path.isfile(p):
            os.unlink(p)
    try:
        os.rmdir(d)
    except OSError:
        pass


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if not 2 <= len(argv) <= 3 or argv[0] not in ("make", "players", "show") or \
            argv[2:] and argv[2] not in EDITIONS:
        sys.stderr.write(__doc__.split("\n\n")[1] + "\n")
        return 64
    try:
        if argv[0] == "show":
            for name, files in sorted(plan(argv[1], *argv[2:]).items()):
                for f in sorted(files):
                    print("%s: %s" % (name, f))
            for f in sorted(plan_movies(static_of(os.path.dirname(os.path.abspath(argv[1]))), *argv[2:])):
                print("%s: %s" % (STATIC, f))
        elif argv[0] == "players":
            names = follow_players(*argv[1:])
            if names is not None:
                print("menu overlay: made again %s players 3 and 4" % (
                    "with" if any(n.startswith(PLAYERS_DIR) for n in names) else "without"))
        else:
            names = make(*argv[1:])
            print("overlay: %s" % (", ".join(names) if names else "nothing to change"))
    except (Unsupported, OSError) as e:
        sys.stderr.write("error: %s\n" % e)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
