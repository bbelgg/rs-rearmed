"""Edits and mid points (runtime/rc_mid.h): what the target's tables put inside a function.

  * An edit (tools/targets/<id>/edits.map: GROUP ADDRESS LEN:CHECK EDIT) is a range of whole instructions the
    function has twice: as the game has them, and as the edit makes them, decoded from the range's address. The
    table has no bytes of the game: the old ones are read from the image here and must match its check (the
    SHA-256's first 8 hex digits); the edit is patches inside the range (the same length) or instructions that
    replace it (any length; flow goes on at the range's end; a branch in them may not land inside the range, and a
    call in them pushes the address after it in the new code). Which runs is the group's switch, rc_edit_on[group]
    (a mod's rc_edit_enable, fixed before the game runs). When the range is one instruction both ways and the two
    translate to the same C but for numbers (a displacement, an immediate: most edits), it is that one statement
    with each number that differs chosen by the switch; else the two are branches of their own, both going on at
    the end of the range. A group that comes in several numbers (GROUP_128, GROUP_64: the sound engine's block) has
    the range once more for each, with a switch each, of which one is on at most.
  * A mid point (mids.map: NAME ADDRESS (VALUES) [-> CONT=ADDRESS, ...]) is a call before the instruction at its
    address, when a mod has hooked it (rc_mid_on[point]): the registers go to rc_ctx, the flags are packed, and
    rc_mid_call's answer picks a continuation (a label of this function) or none.

Both are checked as the function is translated: the old bytes must match the check, a range must start and end on
an instruction with no jump into it, the new bytes must decode to whole instructions, a continuation must be an
instruction of the function. Anything else is a TableError, which stops the build (build/gen_image*.py), and so is
an entry that no translated function reached (the generators compare inner_done with the tables).
"""
import hashlib
import re

from capstone import x86

from .common import TableError, Unsupported

LIT = re.compile(r"(?<![\w.])(0x[0-9a-f]+(?:ull|ll|u)?|\d+(?:ull|ll|u)?)(?![\w.])")


def merge_literals(old, news, groups):
    """One statement list for the game's statements and each edit's (NEWS, switched on by GROUPS) when they differ in
    number literals only, else None."""
    if any(len(new) != len(old) for new in news):
        return None
    out = []
    for so, *sn in zip(old, *news):
        po, pn = LIT.split(so), [LIT.split(x) for x in sn]
        if any(len(p) != len(po) or p[::2] != po[::2] for p in pn):
            return None
        s = []
        for k, a in enumerate(po):
            picks = [(g, p[k]) for g, p in zip(groups, pn) if p[k] != a]
            s.append("(%s%s)" % ("".join("rc_edit_on[%d] ? %s : " % x for x in picks), a) if picks else a)
        out.append("".join(s))
    return out


class InnerMixin:
    edits = {}   # addr -> (group index, length, check, patches, where, others): tools/targets/targets.py inner_points
    mids = {}    # addr -> (point index, [continuation addrs], name)
    edit_parent = {}   # a split edit's parts -> the table's address (set_inner)

    def set_inner(self, edits, mids):
        """The tables' entries. A patch over several instructions that keeps every instruction where it was (a
        byte here and there in each) becomes one edit per changed instruction: a jump to any of them, from inside
        the range or outside it, is then a jump to an instruction, as in the game."""
        self.edits, self.mids, self.edit_parent = {}, dict(mids or {}), {}
        for a, e in sorted((edits or {}).items()):
            self.edits[a] = e
            every = self.edit_numbers(a)
            if any(patches and patches[0][0] is None for _, patches, _ in every):
                continue
            try:
                orig, news, _ = self.edit_insns(a)
            except (TableError, Unsupported):
                continue      # reported where a function reaches it
            at = [(i.address, i.size) for i in orig]
            if len(orig) < 2 or any([(i.address, i.size) for i in eds] != at for eds in news):
                continue
            del self.edits[a]
            for k, i in enumerate(orig):
                changed = [(g, [(None, bytes(eds[k].bytes))], "%s (+%d)" % (where, i.address - a))
                           for (g, _, where), eds in zip(every, news) if bytes(eds[k].bytes) != bytes(i.bytes)]
                if changed:
                    (g, patches, where), *others = changed
                    self.edits[i.address] = (g, i.size, hashlib.sha256(bytes(i.bytes)).hexdigest()[:8], patches, where,
                                             tuple(others))
                    self.edit_parent[i.address] = a

    def edit_numbers(self, a):
        """[(group index, patches, where)] of the edit at a: one, or one for each number its group comes in."""
        g, _, _, patches, where, *others = self.edits[a]
        return [(g, patches, where), *(others[0] if others else ())]

    # --- what a front end provides -------------------------------------------------------------
    def image_bytes(self, a, n):
        o = self.text_fo + (a - self.text_lo)
        if not (self.text_lo <= a and a + n <= self.text_hi):
            raise TableError("0x%x: not in __text" % a)
        return bytes(self.img.data[o:o + n])

    def decode_at(self, code, a):
        return list(self.md.disasm(code, a))

    # --- edits --------------------------------------------------------------------------------
    def edit_insns(self, a):
        """(original instructions, [edited instructions, for each of edit_numbers], end) of the edit at a, checked."""
        _, n, check, _, where = self.edits[a][:5]
        old = self.image_bytes(a, n)
        if hashlib.sha256(old).hexdigest()[:8] != check:
            raise TableError("%s: the %d bytes at 0x%x are not the ones the table was made for (check %s, these %s)"
                             % (where, n, a, check, hashlib.sha256(old).hexdigest()[:8]))
        orig, p = [], a
        while p < a + n:
            try:
                i = self.insn(p)
            except Unsupported as e:
                raise TableError("%s: %s" % (where, e))
            orig.append(i)
            p += i.size
        if p != a + n:
            raise TableError("%s: 0x%x..0x%x doesn't end on an instruction" % (where, a, a + n))
        news = []
        for _, patches, where in self.edit_numbers(a):
            if patches and patches[0][0] is None:
                new = patches[0][1]
            else:
                new = bytearray(old)
                for off, b in patches:
                    new[off:off + len(b)] = b
                new = bytes(new)
            eds = self.decode_at(new, a)
            if sum(i.size for i in eds) != len(new):
                raise TableError("%s: the new bytes don't decode to whole instructions" % where)
            news.append(eds)
        return orig, news, a + n

    def ends_flow(self, i):
        from .common import NORETURN
        return i.mnemonic in ("jmp",) + self.STOP or (
            i.mnemonic == "call" and i.operands and i.operands[0].type == x86.X86_OP_IMM
            and getattr(self, "stubs", {}).get(i.operands[0].imm, (0, ""))[1] in NORETURN)

    def inner_discover(self, a, entry, labels, work):
        """Discovery at an instruction that has a mid point or starts an edit: their targets are the function's too."""
        if a in self.mids:
            for t in self.mids[a][1]:
                if t != entry and t in self.fset:
                    raise TableError("mid point %s: continuation 0x%x is another function" % (self.mids[a][2], t))
                labels.add(t)
                work.append(t)
        if a in self.edits:
            _, news, end = self.edit_insns(a)
            for (_, _, where), eds in zip(self.edit_numbers(a), news):
                for i in eds:
                    t = self.branch_target(i)
                    if t is None:
                        continue
                    if a < t < end:
                        raise TableError("%s: a branch to 0x%x, inside the range" % (where, t))
                    if t == entry or t not in self.fset:
                        labels.add(t)
                        work.append(t)
            labels.add(end)
            if any(not self.ends_flow(eds[-1]) for eds in news):
                work.append(end)

    def emit_all(self, insns, what, labels=()):
        out = []
        for i in insns:
            if i.address in labels:
                out.append("L_%x:" % i.address)
            stmts = []
            try:
                self.emit(i, stmts)
            except Unsupported as e:
                raise TableError("%s: %s" % (what, e))
            for s in stmts:
                out.append("  %s  // %x: %s %s" % (s, i.address, i.mnemonic, i.op_str) if s is stmts[0] else "  " + s)
            if not stmts:
                out.append("  ;  // %x: %s %s" % (i.address, i.mnemonic, i.op_str))
        return out

    def branch_target(self, i):
        """The target of a direct jump (or loop) i, else None."""
        if (x86.X86_GRP_JUMP in i.groups or i.mnemonic in self.LOOPS) and i.operands \
                and i.operands[0].type == x86.X86_OP_IMM:
            return i.operands[0].imm & ((1 << 64) - 1)
        return None

    def own_targets(self, orig, a, end):
        """The places inside the range a..end that the range's original instructions jump to, each the start of one."""
        starts = {i.address for i in orig}
        return {t for t in map(self.branch_target, orig) if t is not None and a < t < end and t in starts}

    def entered_from_outside(self, t, a, end):
        """True if anything of the function but the range a..end goes to t: the entry, a jump, a table, a mid point."""
        if t == self.entry:
            return True
        for b, i in getattr(self, "cur_seen", {}).items():
            if not a <= b < end and self.branch_target(i) == t:
                return True
        if any(t in tg for b, tg in self.tables.items() if not a <= b < end):
            return True
        return any(t in m[1] for m in self.mids.values())

    def edit_block(self, a, labels):
        """The C of the edit at a, and the address after its range."""
        numbers, where = self.edit_numbers(a), self.edits[a][4]
        orig, news, end = self.edit_insns(a)
        # a label inside the range is refused unless it is the original code's own: a jump of its instructions to
        # one of them, which the edit's switch off takes and the edit replaces with the rest of the range
        own = self.own_targets(orig, a, end)
        inside = sorted(t for t in labels if a < t < end and (t not in own or self.entered_from_outside(t, a, end)))
        if inside:
            raise TableError("%s: a jump goes into the range 0x%x..0x%x (to 0x%x)" % (where, a, end, inside[0]))
        own = {t for t in own if t in labels}
        if any(a < t < end for t in self.mids):
            raise TableError("%s: a mid point is inside the range" % where)
        if len(orig) == 1 and all(len(eds) == 1 for eds in news):
            said = []
            for i in (orig[0], *(eds[0] for eds in news)):
                said.append([])
                try:
                    self.emit(i, said[-1])
                except Unsupported as e:
                    raise TableError("%s: %s" % (where, e))
            merged = merge_literals(said[0], said[1:], [g for g, _, _ in numbers])
            if merged is not None:
                note = "  // %x: %s %s" % (a, orig[0].mnemonic, orig[0].op_str) + "".join(
                    ", edit %d: %s %s" % (g, eds[0].mnemonic, eds[0].op_str) for (g, _, _), eds in zip(numbers, news))
                lines = ["  %s%s" % (s, note if k == 0 else "") for k, s in enumerate(merged)] or ["  ;" + note]
                if not self.ends_flow(orig[0]) and not any(self.ends_flow(eds[0]) for eds in news):
                    lines.append("  goto L_%x;" % end)
                return lines, end
        label = ["L_e%x" % a] + ["L_e%x_%d" % (a, g) for g, _, _ in numbers[1:]]
        lines = ["  if (__builtin_expect(rc_edit_on[%d], 0)) goto %s;  // %x: edit %d (%s)" % (g, to, a, g, w)
                 for (g, _, w), to in zip(numbers, label)]
        lines += self.emit_all(orig, where, own)
        if not self.ends_flow(orig[-1]):
            lines.append("  goto L_%x;" % end)
        for (_, _, w), to, eds in zip(numbers, label, news):
            lines.append("%s:" % to)
            lines += self.emit_all(eds, w)
            if not self.ends_flow(eds[-1]):
                lines.append("  goto L_%x;" % end)
        return lines, end

    # --- mid points ---------------------------------------------------------------------------
    def mid_block(self, a, seen):
        k, conts, name = self.mids[a]
        for t in conts:
            # discovery decodes from a continuation as from any target: one inside another instruction is decoded
            # too, and is no instruction of the function
            if t not in seen or any(b < t < b + i.size for b, i in seen.items() if t - 16 < b < t):
                raise TableError("mid point %s: continuation 0x%x is not an instruction of the function" % (name, t))
        go = "switch (go_) { %s default: break; }" % " ".join(
            "case %d: goto L_%x;" % (n + 1, t) for n, t in enumerate(conts)) if conts else "(void)go_;"
        return ("  if (__builtin_expect(rc_mid_on[%d], 0)) { uint32_t fl_ = (uint32_t)rc_flags_pack(cf, pf, zf, sf, of); "
                "SPILL(); int go_ = rc_mid_call(%d, c, &fl_); FILL(); cf = fl_ & 1; pf = (fl_ >> 2) & 1; "
                "zf = (fl_ >> 6) & 1; sf = (fl_ >> 7) & 1; of = (fl_ >> 11) & 1; %s }  // %x: mid point %s"
                % (k, k, go, a, name))
