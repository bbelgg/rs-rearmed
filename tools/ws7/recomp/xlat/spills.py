"""Registers and rc_ctx in the 32-bit front end's functions (x86_32.py): which stores and loads a spill or a fill needs.

A guest register is a C local inside a function and a field of rc_ctx between functions. The emitters write whole
SPILL...() and FILL...() of every register; narrow() replaces each with the registers that matter there:

  * a spill stores the registers the function may have written since their last spill or fill, on any path to it. The
    others' locals are what rc_ctx holds already: rc_ctx is the same, bit for bit, at every call, hook point, mid
    point, import, exception and return as with whole spills, and nothing is assumed about what is called;
  * a fill loads the registers the function names (the compiler drops the loads nothing reads). A register it never
    names has no local: rc_ctx's own is the one its callees see and leave.

It works on the C of a function, after everything that writes a part of it (the emitters, edits, mid points, x87_locals.py),
so there is one place to get right: a register is written by `reg = ...` or `reg op= ...` alone (`reg++` and
`&reg` are refused), and control flow is `if`, `else`, `while`, `switch`, `goto L_...` and `return`. A forward
may-be-written analysis over the lines, to a fixpoint over the labels; whatever it does not know (a label no `goto`
names, a statement that is not one of these) counts as written.

RC_SPILLS in the environment of a translation, for the tests and to compare builds: `whole` keeps every spill and fill
of every register (and translates no call in place: x86_32.py), `check` compares every register a spill leaves out with
rc_ctx there, and the program stops when one differs.
"""
import os
import re
import sys

GPR = ("rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi")
XMM = tuple("x%d" % k for k in range(8))
REGS = GPR + XMM
BIT = {r: 1 << k for k, r in enumerate(REGS)}
FIELD = {r: ("c->r[%d]" if k < 8 else "c->x[%d]") % (k & 7) for k, r in enumerate(REGS)}
# a general register's value is its low 32 bits: the local is zero-extended whatever host code left above them (RC_MR counts
# on it), and the compiler sees that it is
LOADED = {r: "(uint32_t)" * (k < 8) + FIELD[r] for k, r in enumerate(REGS)}
MODE = os.environ.get("RC_SPILLS", "")
# The forms of the 32-bit front end's C that aren't on a Mac, an iPhone or an iPad until a game has been built and run there with
# them (docs/windows/details/PLAN.md): an address without the wrap (rc32_gen.h: RC_MR), x87 code in locals over a whole function
# (x87_locals.py), what calls through a pointer mostly reach (likely.map), and a return address compared in place (x86_32.py:
# inline_calls). RC_FORMS=old or new in the environment of a translation decides.
NEW_FORMS = (os.environ.get("RC_FORMS") or ("old" if sys.platform == "darwin" else "new")) != "old"

NAMES = re.compile(r"\b(%s)\b" % "|".join(REGS))
WRITE = re.compile(r"\b(%s)\b(?:\[[^]]*\])?\s*(?:[-+*/%%&|^]|<<|>>)?=(?!=)" % "|".join(REGS))
OTHER_WRITE = re.compile(r"(?:\+\+|--|(?<!&)&)\(*(?:%s)\b|\b(?:%s)\b(?:\[[^]]*\])?\)*\s*(?:\+\+|--)" % (("|".join(REGS),) * 2))
WHOLE = re.compile(r"\b(SPILL_CALL|SPILL_RET|SPILL|FILL_CALL|FILL)\(\)")
FLOW = re.compile(r"\b(?:SPILL|FILL|goto|return|if|else|while|do|for|switch|case|default)\b|\b(?:SPILL|FILL)_")
JCC = re.compile(r"^\s*if \(([^;{}]*)\) goto (L_\w+);$")
GOTO = re.compile(r"^\s*goto (L_\w+);$")
JUMP = re.compile(r"\bgoto (L_\w+)")
LABEL = re.compile(r"^(L_\w+):")
TOKEN = re.compile(r"\s*(?:(\{|\}|;)|(if|while|switch|for)\b\s*|(else|do)\b|(case\b[^:]*:|default:)|goto\s+(L_\w+)\s*;|(return)\s*;)")
NEST = re.compile(r"[(){};]")
COMMENT = "  // "
REMARK = re.compile(r"/\*.*?\*/")


def mask(regs):
    m = 0
    for r in regs:
        m |= BIT[r]
    return m


def regs_of(m):
    return [r for k, r in enumerate(REGS) if m >> k & 1]


def writes(s):
    return mask(WRITE.findall(s))


class Statement:
    """The statements of one line, walked with a set of registers that may be written (a mask; None: not reached).
    sites: {offset of a spill in the line: mask}, goes: {label: mask}, both joined over the walk."""

    def __init__(self, text, sites, goes):
        self.s, self.sites, self.goes = text, sites, goes

    def join(self, a, b):
        return b if a is None else a if b is None else a | b

    def paren(self, p):
        """The end of the parenthesis that starts at p."""
        depth = 0
        for m in NEST.finditer(self.s, p):
            if m.group(0) == "(":
                depth += 1
            elif m.group(0) == ")":
                depth -= 1
                if not depth:
                    return m.end()
        raise ValueError("unbalanced: %s" % self.s)

    def run(self, state):
        p = 0
        while self.s[p:].strip():
            state, p = self.one(p, state, None)
        return state

    def simple(self, p, state):
        """An expression statement, to its `;`."""
        q, depth = len(self.s), 0
        for m in NEST.finditer(self.s, p):
            b = m.group(0)
            if b == ";" and not depth:
                q = m.start()
                break
            depth += 1 if b in "({" else -1 if b in ")}" else 0
            if depth < 0:
                raise ValueError("unexpected %r: %s" % (b, self.s))
        t = self.s[p:q]
        m = WHOLE.search(t)
        if m:
            if t.strip() != m.group(0):
                raise ValueError("a spill inside a statement: %s" % self.s)
            if state is not None:
                if m.group(1).startswith("SPILL"):
                    k = p + m.start()
                    self.sites[k] = self.sites.get(k, 0) | state
                state = 0
        elif state is not None:
            state |= writes(t)
        return state, q + 1

    def one(self, p, state, switch):
        """The statement at p with the state before it: the state after it and where the next one starts."""
        s = self.s
        m = TOKEN.match(s, p)
        if not m:
            return self.simple(p, state)
        q = m.end()
        punct, cond, word, case, label, ret = m.groups()
        if punct == "{":
            while not re.match(r"\s*\}", s[q:]):
                if not s[q:].strip():
                    raise ValueError("unbalanced: %s" % s)
                state, q = self.one(q, state, switch)
            return state, s.index("}", q) + 1
        if punct == ";":
            return state, q
        if punct or word == "else" or cond == "for":
            raise ValueError("unexpected %r: %s" % (m.group(0), s))
        if case:
            return self.join(state, switch), q
        if label:
            if state is not None:
                self.goes[label] = self.goes.get(label, 0) | state
            return None, q
        if ret:
            return None, q
        if word == "do":
            first = state
            while True:
                after, e = self.one(q, state, switch)
                k = re.compile(r"\s*while\s*").match(s, e)
                if not k:
                    raise ValueError("do without while: %s" % s)
                e2 = self.paren(k.end())
                again = self.join(first, after)
                if again == state:
                    return after, s.index(";", e2) + 1
                state = again
        q2 = self.paren(q)
        if state is not None:
            state |= writes(s[q:q2])
        if cond == "if":
            a, e = self.one(q2, state, switch)
            k = re.compile(r"\s*else\b").match(s, e)
            if not k:
                return self.join(a, state), e
            b, e = self.one(k.end(), state, switch)
            return self.join(a, b), e
        if cond == "switch":
            a, e = self.one(q2, None, state)
            return self.join(a, state), e
        while True:                                   # while: any number of times
            a, e = self.one(q2, state, switch)
            if WHOLE.search(s[q2:e]):                 # (a `break` would leave with a state of its own)
                raise ValueError("a spill in a loop: %s" % s)
            again = self.join(state, a)
            if again == state:
                return state, e
            state = again


def store(m, clean, where):
    s = ["%s = %s" % (FIELD[r], r) for r in regs_of(m)]
    if MODE == "check":
        s = ['if (%s) rc_fail("%s left out of a spill, and rc_ctx has another", 0x%sull)' % (
            "memcmp(&%s, &%s, 16)" % (FIELD[r], r) if r[0] == "x" else "%s != %s" % (FIELD[r], r), r, where)
            for r in regs_of(clean)] + s
    return "; ".join(s)


def narrow(lines):
    """The lines of a generated function, each whole spill and fill replaced by the registers it needs."""
    code, wr, written = [], [], 0
    for s in lines:
        s = "" if s.startswith("//") else s.partition(COMMENT)[0]
        if "/*" in s:
            s = REMARK.sub(lambda m: " " * len(m.group(0)), s)
        code.append(s)
        w = 0
        for r in WRITE.findall(s):
            w |= BIT[r]
        wr.append(w)
        written |= w
    text = "\n".join(code)
    if OTHER_WRITE.search(text):
        raise ValueError("%s: a register written another way: %s" % (lines[0], OTHER_WRITE.search(text).group(0)))
    named = mask(set(NAMES.findall(text)))
    if MODE == "whole":
        named = (1 << len(REGS)) - 1
    decl = next(k for k, s in enumerate(code) if s.strip() == "FILL_DECL();")
    start = decl + 1
    at = {}                  # label -> state on entry to it
    entry = re.match(r"void \w+?_([0-9a-f]+)\(", lines[decl - 1]).group(1)
    said = set(JUMP.findall(text))
    fixed = set()
    for s in code[start:]:   # a jump a macro makes (the resume points): all of it counts as written there
        if s.startswith("#"):
            fixed.update(JUMP.findall(s))
    kinds, sites = [], {}
    for k in range(start, len(code)):
        s, w = code[k], wr[k]
        if not FLOW.search(s):
            if s.startswith("L_"):
                label = LABEL.match(s).group(1)
                if label not in said or label in fixed:
                    at[label] = written
                kinds.append((k, "label", label))
            elif w and not s.startswith("#"):
                kinds.append((k, "plain", w))
        elif not s.startswith("#"):
            m = JCC.match(s)
            if m:
                kinds.append((k, "jcc", (w, m.group(2))))
            elif GOTO.match(s):
                kinds.append((k, "goto", GOTO.match(s).group(1)))
            else:
                kinds.append((k, "flow", {}))
    changed = True
    while changed:
        changed = False
        state = 0            # what FILL_DECL has loaded

        def reach(label, v):
            nonlocal changed
            if at.get(label, -1) != at.get(label, 0) | v:
                at[label] = at.get(label, 0) | v
                changed = True

        for k, kind, a in kinds:
            if kind == "plain":
                if state is not None:
                    state |= a
            elif kind == "label":
                if state is not None:
                    reach(a, state)
                state = at.get(a)
            elif state is None:
                continue
            elif kind == "jcc":
                state |= a[0]
                reach(a[1], state)
            elif kind == "goto":
                reach(a, state)
                state = None
            else:
                if state not in a:
                    goes, st = {}, {}
                    try:
                        after = Statement(code[k], st, goes).run(state)
                    except ValueError as e:
                        raise ValueError("%s: %s" % (lines[0], e))
                    a[state] = after, st, goes
                after, st, goes = a[state]
                for p, v in st.items():
                    sites[k, p] = sites.get((k, p), 0) | v
                for t, v in goes.items():
                    reach(t, v)
                state = after
    fill = "; ".join("%s = %s" % (r, LOADED[r]) for r in regs_of(named))
    out = list(lines)
    out[decl] = "  const uint64_t M_ = (uint64_t)(uintptr_t)rc_mem;%s%s" % (
        " uint64_t %s;" % ", ".join("%s = %s" % (r, LOADED[r]) for r in GPR if named & BIT[r]) if named & 0xff else "",
        " rc_v128 %s;" % ", ".join("%s = %s" % (r, LOADED[r]) for r in XMM if named & BIT[r]) if named >> 8 else "")
    for k in range(start, len(code)):
        s = code[k]
        if not WHOLE.search(s):
            continue

        def one(m):
            if m.group(1).startswith("FILL"):
                t = fill
            elif s.startswith("#"):
                raise ValueError("%s: a spill in a macro" % lines[0])
            else:
                w = named if MODE == "whole" else sites.get((k, m.start()), written)   # not there: no path to it is known
                t = store(w, named & ~w, entry)
            return t

        t = WHOLE.sub(lambda m: one(m) or "(void)0", lines[k][:len(s)])
        out[k] = t + lines[k][len(s):]
    return out
