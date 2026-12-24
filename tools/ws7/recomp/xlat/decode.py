"""Capstone's instructions as plain Python objects, for the translator. (They are shared: not to be changed.)

The capstone module makes an instruction a view of the C library's structures, and every look at it (its groups, an
operand, a register) copies some of them again. A translation looks at each instruction dozens of times, and more than
half its time went into those copies. Decoder.disasm reads an instruction once, all that the translator asks of one,
and gives it back as an Insn. The names are the module's own, and so are the values.

RC_CAPSTONE_INSNS=1 gives the module's own instructions, as before; so does a capstone whose structures are not where
version 5 has them."""
import ctypes
import os
import struct

import capstone
from capstone import x86

REG, IMM, MEM, RELATIVE = x86.X86_OP_REG, x86.X86_OP_IMM, x86.X86_OP_MEM, x86.X86_GRP_BRANCH_RELATIVE
MEMORY, NUMBER = struct.Struct("<IIIiq").unpack_from, struct.Struct("<q").unpack_from
CACHED = 1 << 16    # encodings of which a decoder keeps what it read


class Mem:
    __slots__ = ("segment", "base", "index", "scale", "disp")

    def __init__(self, segment, base, index, scale, disp):
        self.segment, self.base, self.index, self.scale, self.disp = segment, base, index, scale, disp


class Op:
    """An operand: type and size, and reg, imm or mem, the one its type says."""
    __slots__ = ("type", "size", "reg", "imm", "mem")

    def __init__(self, type, size):
        self.type, self.size = type, size


class Insn:
    __slots__ = ("address", "size", "mnemonic", "op_str", "bytes", "prefix", "groups", "operands", "_md",
                 "disp_offset", "disp_size", "imm_offset", "imm_size")   # (sweep's alone)

    def reg_name(self, r):
        return self._md.name(r)

    def regs_access(self):
        """(the registers read, the registers written), those an instruction implies among them."""
        return self._md.access(self.bytes)


def layout():
    """Where Insn's fields are in the library's structures (cs_insn as a struct format, cs_detail as offsets). An
    AttributeError when they are not as in version 5."""
    I, D, C, O, V, M = (capstone._cs_insn, capstone._cs_detail, x86.CsX86, x86.X86Op, x86.X86OpValue, x86.X86OpMem)
    fields = [(getattr(I, f).offset, getattr(I, f).size) for f in ("address", "size", "bytes", "mnemonic", "op_str", "detail")]
    if (I.id.offset or [n for _, n in fields] != [8, 2, 24, 32, 160, ctypes.sizeof(ctypes.c_void_p)] or fields != sorted(fields) or
            [getattr(M, f).offset for f in Mem.__slots__] != [0, 4, 8, 12, 16] or ctypes.sizeof(M) != 24 or
            [f.offset for f in (O.type, V.reg, V.imm, V.mem)] != [0] * 4 or O.type.size != 4 or O.size.size != 1):
        raise AttributeError("capstone's structures are others")
    fmt, at = "<", 0
    for (off, n), code in zip(fields, ("Q", "H", "24s", "32s", "160s", "Q")):
        fmt += "%dx%s" % (off - at, code)
        at = off + n
    fmt += "%dx" % (ctypes.sizeof(I) - at)
    arch = D.arch.offset + capstone._cs_arch.x86.offset
    ops = arch + C.operands.offset
    places = [getattr(x86.CsX86Encoding, f).offset for f in ("disp_offset", "disp_size", "imm_offset", "imm_size")]
    scan = struct.Struct("<I%dxQ%dxH%dx" % (I.address.offset - 4, I.size.offset - I.address.offset - 8,
                                             ctypes.sizeof(I) - I.size.offset - 2))
    return {"insn": struct.Struct(fmt), "scan": scan, "encoding": [arch + C.encoding.offset + p for p in places],
            "groups": D.groups.offset, "ngroups": D.groups_count.offset,
            "prefix": arch + C.prefix.offset, "nops": arch + C.op_count.offset, "ops": ops, "op": ctypes.sizeof(O),
            "opsize": O.size.offset - O.value.offset, "value": O.value.offset,
            "detail": ctypes.c_char * (arch + C.encoding.offset + C.encoding.size)}


class Decoder(capstone.Cs):
    """capstone.Cs with detail on, whose disasm gives Insns."""

    def __init__(self, mode):
        capstone.Cs.__init__(self, capstone.CS_ARCH_X86, mode)
        self.detail = True
        self._names, self._access, self._words, self._known = {}, {}, {}, {}
        self._at = None
        if os.environ.get("RC_CAPSTONE_INSNS") != "1":
            try:
                self._at = layout()
            except AttributeError:
                pass
        self.plain = self._at is not None
        self._out = ctypes.POINTER(capstone._cs_insn)()
        self._ref = ctypes.byref(self._out)

    def name(self, r):
        if r not in self._names:
            n = capstone._cs.cs_reg_name(self.csh, r)
            self._names[r] = None if n is None else n.decode("ascii")
        return self._names[r]

    def access(self, code):
        """capstone's regs_access of the instruction CODE: what it reads and writes doesn't hang on where it is."""
        r = self._access.get(code)
        if r is None:
            if len(self._access) >= CACHED:
                self._access.clear()
            for i in capstone.Cs.disasm(self, code, 0, 1):
                r = self._access[code] = i.regs_access()
        return r

    def disasm(self, code, offset, count=0):
        return iter(self.insns(bytes(code), offset, count))

    def insns(self, code, offset, count):
        """The instructions of CODE (bytes), up to COUNT of them (0: all), as a list."""
        if not self.plain:
            return list(capstone.Cs.disasm(self, code, offset, count))
        n = capstone._cs.cs_disasm(self.csh, code, len(code), offset, count, self._ref)
        if not n:
            return []
        known, out, insn = self._known, [], self._at["insn"]
        try:
            for a, size, raw, name, text, at in insn.iter_unpack(ctypes.string_at(self._out, n * insn.size)):
                i = Insn()
                i._md, i.address, i.size, i.bytes = self, a, size, raw[:size]
                same = known.get(i.bytes)
                if same:
                    i.mnemonic, i.op_str, i.groups, i.prefix, i.operands = same
                else:
                    self._read(i, name, text, at)
                    if RELATIVE not in i.groups:   # (a branch's target hangs on where it is)
                        if len(known) >= CACHED:
                            known.clear()
                        known[i.bytes] = (i.mnemonic, i.op_str, i.groups, i.prefix, i.operands)
                out.append(i)
        finally:
            capstone._cs.cs_free(self._out, n)
        return out

    def _read(self, i, name, text, at):
        """The rest of I, from cs_insn's texts and the cs_detail at AT, which it returns."""
        L, words = self._at, self._words
        m = name[:name.index(0)]
        i.mnemonic = words.get(m) or words.setdefault(m, m.decode("ascii"))
        i.op_str = text[:text.index(0)].decode("ascii")
        d = L["detail"].from_address(at).raw
        g, x, value, size = L["groups"], L["prefix"], L["value"], L["opsize"]
        i.groups = d[g:g + d[L["ngroups"]]]
        i.prefix = d[x:x + 4]
        i.operands = ops = []
        o = L["ops"] + value
        for _ in range(d[L["nops"]]):
            t = d[o - value]
            p = Op(t, d[o + size])
            if t == MEM:
                p.mem = Mem(*MEMORY(d, o))
            elif t == IMM:
                p.imm, = NUMBER(d, o)
            elif t == REG:
                p.reg = d[o] | d[o + 1] << 8
            ops.append(p)
            o += L["op"]
        return d

    def sweep(self, code, offset, wanted):
        """A linear sweep of CODE (bytes), over what is no instruction too, a byte of it at a time (Capstone's skipdata):
        the instructions of more than four bytes that have one before their last three marked in WANTED (as long as CODE,
        1 where a word that is looked for starts, else 0), with where their displacement and immediate are, and the
        address the sweep ended at. Of the others only the size is looked at."""
        self.skipdata = True
        try:
            if not self.plain:
                all_ = list(capstone.Cs.disasm(self, code, offset))
                return ([i for i in all_ if i.id and i.size > 4 and
                         wanted.find(1, i.address - offset, i.address - offset + i.size - 3) >= 0],
                        all_[-1].address + all_[-1].size if all_ else offset)
            n = capstone._cs.cs_disasm(self.csh, code, len(code), offset, 0, self._ref)
            if not n:
                return [], offset
            out, find, insn, where = [], wanted.find, self._at["insn"], self._at["encoding"]
            try:
                buf = ctypes.string_at(self._out, n * insn.size)
                for k, (id, a, size) in enumerate(self._at["scan"].iter_unpack(buf)):
                    if size < 5 or find(1, a - offset, a - offset + size - 3) < 0 or not id:   # (0: no instruction)
                        continue
                    _, _, raw, name, text, at = insn.unpack_from(buf, k * insn.size)
                    i = Insn()
                    i._md, i.address, i.size, i.bytes = self, a, size, raw[:size]
                    d = self._read(i, name, text, at)
                    i.disp_offset, i.disp_size, i.imm_offset, i.imm_size = (d[w] for w in where)
                    out.append(i)
                return out, a + size
            finally:
                capstone._cs.cs_free(self._out, n)
        finally:
            self.skipdata = False
