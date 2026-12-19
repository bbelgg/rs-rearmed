"""Minimal Mach-O x86_64 reader (used by xlat/core.py).

The decrypted image uses LC_DYLD_INFO_ONLY (classic rebase/bind opcodes, no
chained fixups). On disk, every rebased pointer already holds its unslid
absolute vmaddr, and every bound pointer holds 0 (or an addend). So:

  * a word is a real internal pointer  <=> its address is in the rebase table;
  * a word is an import                 <=> its address is in a bind table
    (regular or weak); the symbol name comes from the bind entry.

Rebase/bind tables are read as `objdump --macho --rebase/--bind/--weak-bind`
prints them, function starts as `--function-starts`, local symbols as `nm -U`.
On the Mac those are Xcode's tools (TOOLS). Elsewhere no tool reads a Mach-O,
so Dyld below decodes the same tables in Python and prints them as LLVM's
objdump and nm do, line for line (test_macho.py holds it to them), and the
same parsing reads that text. All results are plain dicts/sets; nothing is
cached.
"""
import re
import struct
import subprocess
import sys

# Where the tables come from: Xcode's objdump and nm on the Mac, Dyld elsewhere.
TOOLS = sys.platform == "darwin"


class Image:
    def __init__(self, path, tools=None):
        self.path = path
        self.data = open(path, "rb").read()
        self.dyld = None if (TOOLS if tools is None else tools) else Dyld(self.data, path)
        self.segs = []      # (name, vmaddr, vmsize, fileoff, filesize)
        self.sects = {}     # (seg, sect) -> (addr, size, fileoff)
        self._parse_lc()
        self.rebased = self._rebases()
        self.binds = self._binds()          # addr -> symbol (regular + weak)
        self.fstarts = self._fstarts()      # sorted list
        self.fset = set(self.fstarts)
        self.syms = self._syms()            # addr -> mangled local name
        t = self.sects[("__TEXT", "__text")]
        self.text_lo, self.text_hi = t[0], t[0] + t[1]

    # -- load commands -------------------------------------------------
    def _parse_lc(self):
        d = self.data
        ncmds = struct.unpack_from("<I", d, 16)[0]
        off = 32
        for _ in range(ncmds):
            cmd, size = struct.unpack_from("<II", d, off)
            if cmd == 0x19:  # LC_SEGMENT_64
                seg = d[off + 8:off + 24].rstrip(b"\0").decode()
                vm, vms, fo, fs = struct.unpack_from("<QQQQ", d, off + 24)
                self.segs.append((seg, vm, vms, fo, fs))
                nsects = struct.unpack_from("<I", d, off + 64)[0]
                for i in range(nsects):
                    s = off + 72 + i * 80
                    sect = d[s:s + 16].rstrip(b"\0").decode()
                    addr, sz, foff = struct.unpack_from("<QQI", d, s + 32)
                    self.sects[(seg, sect)] = (addr, sz, foff)
            off += size

    def foff(self, addr):
        for _, vm, vms, fo, fs in self.segs:
            if vm <= addr < vm + fs:
                return fo + addr - vm
        return None

    def u64(self, addr):
        o = self.foff(addr)
        return None if o is None else struct.unpack_from("<Q", self.data, o)[0]

    def u32(self, addr):
        o = self.foff(addr)
        return None if o is None else struct.unpack_from("<I", self.data, o)[0]

    def cstr(self, addr, maxlen=512):
        o = self.foff(addr)
        if o is None:
            return None
        e = self.data.find(b"\0", o, o + maxlen)
        if e < 0:
            return None
        try:
            return self.data[o:e].decode("utf-8")
        except UnicodeDecodeError:
            return None

    def section_of(self, addr):
        for (seg, sect), (a, sz, _) in self.sects.items():
            if a <= addr < a + sz:
                return seg + "," + sect
        return None

    def in_text(self, v):
        return self.text_lo <= v < self.text_hi

    # -- dyld info, as objdump prints it ------------------------------
    def _objdump(self, *args):
        if self.dyld:
            return self.dyld.objdump(*args)
        return subprocess.run(["objdump", "--macho", *args, self.path],
                              capture_output=True, text=True, check=True).stdout

    def _nm(self):
        if self.dyld:
            return self.dyld.nm()
        return subprocess.run(["nm", "-U", self.path], capture_output=True, text=True,
                              check=True).stdout

    def _rebases(self):
        out = set()
        for line in self._objdump("--rebase").splitlines():
            p = line.split()
            if len(p) >= 4 and p[0].startswith("__") and p[2].startswith("0x"):
                out.add(int(p[2], 16))
        return out

    def _binds(self):
        out = {}
        for flag in ("--bind", "--weak-bind"):
            for line in self._objdump(flag).splitlines():
                p = line.split()
                if len(p) >= 5 and p[0].startswith("__") and p[2].startswith("0x"):
                    # regular bind lines carry a dylib column before the symbol
                    out.setdefault(int(p[2], 16), p[-1])
        return out

    def _fstarts(self):
        out = self._objdump("--function-starts")
        return sorted({int(l, 16) for l in out.split() if re.fullmatch(r"[0-9a-f]{16}", l)})

    def _syms(self):
        syms = {}
        for line in self._nm().splitlines():
            p = line.split()
            if len(p) == 3:
                syms.setdefault(int(p[0], 16), p[2])
        return syms


# -- the dyld information in Python ---------------------------------------
LC_REQ_DYLD = 0x80000000
LC_SYMTAB, LC_SEGMENT_64, LC_FUNCTION_STARTS = 0x2, 0x19, 0x26
LC_DYLD_INFO, LC_DYLD_INFO_ONLY = 0x22, 0x22 | LC_REQ_DYLD
# the load commands that number the libraries a bind's ordinal counts from 1: load, weak, re-export, lazy, upward
LC_DYLIBS = (0xc, 0x18 | LC_REQ_DYLD, 0x1f | LC_REQ_DYLD, 0x20, 0x23 | LC_REQ_DYLD)
N_STAB, N_TYPE, N_EXT, N_UNDF, N_ABS, N_SECT, N_INDR = 0xe0, 0x0e, 0x01, 0x0, 0x2, 0xe, 0xa
BIND_SYMBOL_FLAGS_WEAK_IMPORT, BIND_SYMBOL_FLAGS_NON_WEAK_DEFINITION = 0x1, 0x8
TYPES = {1: "pointer", 2: "text abs32", 3: "text rel32"}
SPECIAL = {0: "this-image", -1: "main-executable", -2: "flat-namespace", -3: "weak"}
U64 = (1 << 64) - 1


class Failure(Exception):
    pass


def uleb(b, i):
    r = s = 0
    while True:
        c = b[i]
        i += 1
        r |= (c & 0x7f) << s
        s += 7
        if not c & 0x80:
            return r, i


def sleb(b, i):
    r = s = 0
    while True:
        c = b[i]
        i += 1
        r |= (c & 0x7f) << s
        s += 7
        if not c & 0x80:
            return (r - (1 << s) if c & 0x40 else r), i


def short_name(path):
    """A library's name as objdump's dylib column gives it (LLVM's guessLibraryShortName): `OpenGL` of
    .../OpenGL.framework/Versions/A/OpenGL, `libSystem` of /usr/lib/libSystem.B.dylib, `libstdc++` of
    libstdc++.6.dylib; the whole path when it is of neither form."""
    a = path.rfind("/")
    if a > 0:
        foo = path[a + 1:]
        u = foo.rfind("_")
        if u >= 0 and len(foo) >= 2 and foo[u:] in ("_debug", "_profile"):
            foo = foo[:u]
        b = path.rfind("/", 0, a)          # Foo.framework/Foo
        k = b + 1
        if path[k:k + len(foo)] == foo and path[k + len(foo):k + len(foo) + 11] == ".framework/":
            return foo
        if b > 0:                          # Foo.framework/Versions/A/Foo
            c = path.rfind("/", 0, b)
            if c > 0 and path[c + 1:].startswith("Versions/"):
                k = path.rfind("/", 0, c) + 1
                if path[k:k + len(foo)] == foo and path[k + len(foo):k + len(foo) + 11] == ".framework/":
                    return foo
    a = path.rfind(".")
    if a <= 0:
        return path
    if path[a:] == ".dylib":
        if a >= 3 and path[a - 2] == ".":  # the version letter of Foo.A.dylib
            a -= 2
        b = path.rfind("/", 0, a) + 1
        u = path.rfind("_")
        lib = path[b:a]
        if u >= 0 and u != b and path[u:a] in ("_debug", "_profile"):
            lib = path[b:u]
    elif path[a:] == ".qtx":
        lib = path[path.rfind("/", 0, a) + 1:a]
    else:
        return path
    if len(lib) >= 3 and lib[-2] == ".":   # libATS.A_profile.dylib
        lib = lib[:-2]
    return lib or path


class Dyld:
    """The dyld information of a thin x86-64 Mach-O (LC_DYLD_INFO[_ONLY]: rebase, bind, weak-bind and lazy-bind
    opcodes), its function starts and its defined symbols, decoded with no tool, and printed as `llvm-objdump
    --macho --rebase/--bind/--weak-bind/--lazy-bind/--function-starts FILE` and `llvm-nm -U FILE` print them."""

    def __init__(self, data, path=""):
        self.data, self.path = data, path
        magic, cpu, _, _, ncmds = struct.unpack_from("<5I", data)
        if magic != 0xfeedfacf or cpu != 0x01000007:
            raise Failure("%s is not a thin x86-64 Mach-O" % path)
        self.segs = []      # (name, vmaddr, vmsize, fileoff, filesize), as the load commands number them
        self.sects = []     # (segment index, segment, section, addr, size)
        self.dylibs, self.info, self.symtab, self.fstarts_at = [], None, None, None
        off = 32
        for _ in range(ncmds):
            cmd, size = struct.unpack_from("<II", data, off)
            if cmd == LC_SEGMENT_64:
                name = data[off + 8:off + 24].rstrip(b"\0").decode()
                self.segs.append((name, *struct.unpack_from("<QQQQ", data, off + 24)))
                for k in range(struct.unpack_from("<I", data, off + 64)[0]):
                    s = off + 72 + 80 * k
                    self.sects.append((len(self.segs) - 1, name, data[s:s + 16].rstrip(b"\0").decode(),
                                       *struct.unpack_from("<QQ", data, s + 32)))
            elif cmd in LC_DYLIBS:
                self.dylibs.append(short_name(self.cstr(off + struct.unpack_from("<I", data, off + 8)[0])))
            elif cmd in (LC_DYLD_INFO, LC_DYLD_INFO_ONLY):
                self.info = struct.unpack_from("<10I", data, off + 8)
            elif cmd == LC_SYMTAB:
                self.symtab = struct.unpack_from("<4I", data, off + 8)  # symoff, nsyms, stroff, strsize
            elif cmd == LC_FUNCTION_STARTS:
                self.fstarts_at = struct.unpack_from("<II", data, off + 8)
            off += size

    def cstr(self, i):
        return self.data[i:self.data.index(b"\0", i)].decode("utf-8", "replace")

    def stream(self, k):
        if self.info is None:
            return b""
        return self.data[self.info[k]:self.info[k] + self.info[k + 1]]

    def where(self, seg, addr):
        """The names objdump gives a fixup's place: its segment's, and the section of it holding the address."""
        for i, _, sect, a, sz in self.sects:
            if i == seg and a <= addr < a + sz:
                return self.segs[seg][0], sect
        return self.segs[seg][0], ""

    def library(self, ordinal):
        if ordinal > 0:
            return self.dylibs[ordinal - 1] if ordinal <= len(self.dylibs) else "<<bad library ordinal>>"
        return SPECIAL.get(ordinal, "<<unknown special ordinal>>")

    # -- the tables ----------------------------------------------------
    def rebases(self):
        """(segment index, address, type) of every rebase, in the opcodes' order."""
        b, i, seg, addr, typ = self.stream(0), 0, 0, 0, 0
        while i < len(b):
            op, imm = b[i] & 0xf0, b[i] & 0x0f
            i += 1
            if op == 0x00:    # DONE
                break
            elif op == 0x10:  # SET_TYPE_IMM
                typ = imm
            elif op == 0x20:  # SET_SEGMENT_AND_OFFSET_ULEB
                o, i = uleb(b, i)
                seg, addr = imm, self.segs[imm][1] + o
            elif op == 0x30:  # ADD_ADDR_ULEB
                o, i = uleb(b, i)
                addr = (addr + o) & U64
            elif op == 0x40:  # ADD_ADDR_IMM_SCALED
                addr += imm * 8
            elif op in (0x50, 0x60):  # DO_REBASE_IMM_TIMES, DO_REBASE_ULEB_TIMES
                n = imm
                if op == 0x60:
                    n, i = uleb(b, i)
                for _ in range(n):
                    yield seg, addr, typ
                    addr += 8
            elif op == 0x70:  # DO_REBASE_ADD_ADDR_ULEB
                o, i = uleb(b, i)
                yield seg, addr, typ
                addr = (addr + 8 + o) & U64
            elif op == 0x80:  # DO_REBASE_ULEB_TIMES_SKIPPING_ULEB
                n, i = uleb(b, i)
                skip, i = uleb(b, i)
                for _ in range(n):
                    yield seg, addr, typ
                    addr = (addr + 8 + skip) & U64
            else:
                raise Failure("rebase opcode 0x%02x" % (op | imm))

    def binds(self, kind):
        """(segment index, address, type, addend, ordinal, symbol, flags) of every bind of a table: kind "bind",
        "weak" or "lazy". A weak table's strong definition (BIND_SYMBOL_FLAGS_NON_WEAK_DEFINITION) has no place:
        its segment index and address are None."""
        b = self.stream({"bind": 2, "weak": 4, "lazy": 6}[kind])
        i, seg, addr, typ, addend, ordinal, sym, flags = 0, 0, 0, 0, 0, 0, None, 0
        while i < len(b):
            op, imm = b[i] & 0xf0, b[i] & 0x0f
            i += 1
            if op == 0x00:    # DONE: between the lazy table's entries, the end of the others
                if kind != "lazy":
                    break
            elif op == 0x10:  # SET_DYLIB_ORDINAL_IMM
                ordinal = imm
            elif op == 0x20:  # SET_DYLIB_ORDINAL_ULEB
                ordinal, i = uleb(b, i)
            elif op == 0x30:  # SET_DYLIB_SPECIAL_IMM: 0 self, -1 main executable, -2 flat lookup, -3 weak lookup
                ordinal = (imm | 0xf0) - 256 if imm else 0
            elif op == 0x40:  # SET_SYMBOL_TRAILING_FLAGS_IMM
                j = b.index(b"\0", i)
                sym, flags, i = b[i:j].decode("utf-8", "replace"), imm, j + 1
                if kind == "weak" and flags & BIND_SYMBOL_FLAGS_NON_WEAK_DEFINITION:
                    yield None, None, typ, addend, ordinal, sym, flags
            elif op == 0x50:  # SET_TYPE_IMM
                typ = imm
            elif op == 0x60:  # SET_ADDEND_SLEB
                addend, i = sleb(b, i)
            elif op == 0x70:  # SET_SEGMENT_AND_OFFSET_ULEB
                o, i = uleb(b, i)
                seg, addr = imm, self.segs[imm][1] + o
            elif op == 0x80:  # ADD_ADDR_ULEB
                o, i = uleb(b, i)
                addr = (addr + o) & U64
            elif op == 0x90:  # DO_BIND
                yield seg, addr, typ, addend, ordinal, sym, flags
                addr += 8
            elif op == 0xa0:  # DO_BIND_ADD_ADDR_ULEB
                o, i = uleb(b, i)
                yield seg, addr, typ, addend, ordinal, sym, flags
                addr = (addr + 8 + o) & U64
            elif op == 0xb0:  # DO_BIND_ADD_ADDR_IMM_SCALED
                yield seg, addr, typ, addend, ordinal, sym, flags
                addr += 8 + imm * 8
            elif op == 0xc0:  # DO_BIND_ULEB_TIMES_SKIPPING_ULEB
                n, i = uleb(b, i)
                skip, i = uleb(b, i)
                for _ in range(n):
                    yield seg, addr, typ, addend, ordinal, sym, flags
                    addr = (addr + 8 + skip) & U64
            else:
                raise Failure("bind opcode 0x%02x" % (op | imm))

    def function_starts(self):
        """LC_FUNCTION_STARTS: ULEB deltas from the segment that maps the file's start (__TEXT), to a 0."""
        if self.fstarts_at is None:
            return
        addr = next((vm for _, vm, _, fo, fs in self.segs if fo == 0 and fs), 0)
        b, i = self.data[self.fstarts_at[0]:self.fstarts_at[0] + self.fstarts_at[1]], 0
        while i < len(b):
            d, i = uleb(b, i)
            if not d:
                break
            addr += d
            yield addr

    def symbols(self):
        """(value, nm's type letter, name) of the defined symbols that are not debug ones, in nm's order: by name,
        then by value."""
        if self.symtab is None:
            return []
        symoff, nsyms, stroff, _ = self.symtab
        out = []
        for k in range(nsyms):
            strx, typ, sect, _, value = struct.unpack_from("<IBBHQ", self.data, symoff + 16 * k)
            if typ & N_STAB or typ & N_TYPE == N_UNDF:
                continue
            if typ & N_TYPE == N_SECT:
                letter = "s"
                if 1 <= sect <= len(self.sects):
                    letter = {("__TEXT", "__text"): "t", ("__DATA", "__data"): "d",
                              ("__DATA", "__bss"): "b"}.get(tuple(self.sects[sect - 1][1:3]), "s")
            else:
                letter = {N_ABS: "a", N_INDR: "i"}.get(typ & N_TYPE, "?")
            out.append((value, letter.upper() if typ & N_EXT else letter, self.cstr(stroff + strx)))
        out.sort(key=lambda s: (s[2].encode(), s[0]))
        return out

    # -- as the tools print them ----------------------------------------
    def objdump(self, *args):
        """What `llvm-objdump --macho FLAG PATH` prints, for one of the flags macho.Image and thunks/imports.py ask
        for."""
        flags = [a for a in args if a != "--macho"]
        if len(flags) != 1:
            raise Failure("objdump with %r: one table at a time" % (args,))
        out = [self.path + ":"]
        if flags[0] == "--rebase":
            out += ["", "Rebase table:", "segment  section            address     type"]
            for seg, addr, typ in self.rebases():
                out.append("%-8s %-18s 0x%08X  %s" % (*self.where(seg, addr), addr, TYPES.get(typ, "unknown")))
        elif flags[0] == "--bind":
            out += ["", "Bind table:",
                    "segment  section            address    type       addend dylib            symbol"]
            for seg, addr, typ, addend, ordinal, sym, flags in self.binds("bind"):
                out.append("%-8s %-18s 0x%08X %-8s %8d %-16s %s%s" % (
                    *self.where(seg, addr), addr, TYPES.get(typ, "unknown"), addend, self.library(ordinal), sym,
                    " (weak_import)" if flags & BIND_SYMBOL_FLAGS_WEAK_IMPORT else ""))
        elif flags[0] == "--weak-bind":
            out += ["", "Weak bind table:", "segment  section            address     type       addend   symbol"]
            for seg, addr, typ, addend, _, sym, flags in self.binds("weak"):
                if flags & BIND_SYMBOL_FLAGS_NON_WEAK_DEFINITION:
                    out.append(" " * 40 + "strong" + " " * 14 + sym)
                else:
                    out.append("%-8s %-18s 0x%08X %-8s %8d   %s" % (
                        *self.where(seg, addr), addr, TYPES.get(typ, "unknown"), addend, sym))
        elif flags[0] == "--lazy-bind":
            out += ["", "Lazy bind table:", "segment  section            address     dylib            symbol"]
            for seg, addr, _, _, ordinal, sym, _ in self.binds("lazy"):
                out.append("%-8s %-18s 0x%08X %-16s %s" % (*self.where(seg, addr), addr, self.library(ordinal), sym))
        elif flags[0] == "--function-starts":
            out += ["%016x" % a for a in self.function_starts()]
        else:
            raise Failure("objdump %s: not a table this reader prints" % flags[0])
        return "\n".join(out) + "\n"

    def nm(self):
        """What `llvm-nm -U PATH` prints."""
        return "".join("%016x %s %s\n" % s for s in self.symbols())


def demangle(names):
    names = list(names)
    if not names:
        return {}
    # (the image's names keep their leading underscore: Xcode's c++filt takes it off, GNU's and LLVM's elsewhere
    # with -_)
    out = subprocess.run(["c++filt"] + ([] if TOOLS else ["-_"]), input="\n".join(names),
                         capture_output=True, text=True).stdout.splitlines()
    return dict(zip(names, out))
