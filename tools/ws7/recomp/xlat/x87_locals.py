"""x87 code in C locals, over a whole function of the 32-bit front end (x86_32.py).

The emitters write an x87 instruction on rc_ctx (emit_x87.py): ST(k) is c->fpu.st at c->fpu.top + k, a push or a pop
moves TOP and a tag bit there, a compare leaves its answer in the status word. A guest load or store has a barrier for
the compiler in it, so each of these was a load, a store or both, and an fld with its fstp two dozen instructions.

x87_locals() rewrites the generated C of a function so that all of that is in locals:

  * x87_t is TOP as the function found it, or as a call left it, and ST(k) the local x87_0 ... x87_7 named after its
    register counted from there. Compiled code has the same number of values on the x87 stack each time it comes to
    an instruction, so which local an ST(k) is, is known at the translation, over jumps too. So is what TOP and the
    tags have to be;
  * x87_a and x87_b are the last compare's operands. A `test ah, 5` or a `sahf` behind its `fnstsw ax` asks for them by
    a compare of the host's.

rc_ctx is complete wherever something looks at it: at every spill (a call, a return, a mid point, a jump out of the
function) and at the instructions the runtime has on c->fpu itself (fxam, fprem, fnsave, MMX ...). What the locals have
newer than c->fpu is written there, and after a call everything is read again. So c->fpu holds the same as with every
instruction on it, but for two things no program reads: the value of an empty register (one pushed and popped between two
such places was never written), and, when the x87 stack overflowed or ran empty, which registers the tag word says are
empty.

It is a forward analysis over the lines, to a fixpoint over the labels, as spills.py's is. What a point of the function
knows is a State. Where paths meet, a jump writes first what its label doesn't expect to find in locals (Pass.edge). A
label that two paths reach with a different number of values on the stack, or that is entered in a way the walk doesn't see (a
resume point's longjmp), finds everything in c->fpu.

RC_X87 in the environment of a translation, for the tests and to compare builds: `memory` leaves every instruction on
c->fpu, as RC_SPILLS=whole does; `runs` is the form before this one (emit_x87.x87_runs), and what a Mac makes
(spills.NEW_FORMS); `locals` is this.
"""
import os
import re

from . import spills
from .emit_x87 import x87_runs

MODE = os.environ.get("RC_X87") or ("locals" if spills.NEW_FORMS else "runs")
COMMENT = "  // "
WRITE = re.compile(r"\s*=(?!=)")
TOKEN = re.compile(r"(?<![A-Za-z_])ST\((\d)\)|rc87_push\(c, |rc87_pop\(c\);|rc87_cmp\(c, |rc87_fnstsw\(c\)")
ANY = re.compile(r"(?<![A-Za-z_])ST\(\d\)|rc87_|c->fpu\.(?:top|tag|st|mm)\b")
# what may stand in a rewritten statement: these take values, and the control word of c (rc87_round)
VALUES = {"rc87_push", "rc87_pop", "rc87_cmp", "rc87_fnstsw", "rc87_round", "rc87_i16", "rc87_i32", "rc87_i64", "rc87_from80", "rc87_to80"}
FLOW = re.compile(r"\bgoto (L_\w+);|\b(?:SPILL\w*|FILL\w*)\(\);|\breturn;")
LABEL = re.compile(r"^(L_\w+):")
BLOCK = re.compile(r"\b(if|while|switch|for)\b\s*(?=\()|\belse\b|[(){}]")
AH_TEST = re.compile(r"\{ uint64_t a = \(uint64_t\)\(uint8_t\)\(rax >> 8\) & 0xffull, b = 0x([0-9a-f]+)ull & 0xffull; "
                     r"uint64_t t = \(a & b\) & 0xffull; cf = 0; of = 0; zf = [^;]*; sf = [^;]*; pf = [^;]*; \}$")
SAHF = "{ uint64_t f = rax >> 8; cf = f & 1; pf = (f >> 2) & 1; zf = (f >> 6) & 1; sf = (f >> 7) & 1; }"
FNSTSW_AX = "rax = (rax & ~0xffffull) | (uint16_t)(rc87_fnstsw(c));"
RAX = re.compile(r"\brax\b\s*(?:[-+*/%&|^]|<<|>>)?=(?!=)")
LESS, EQUAL, GREATER, UNORDERED = 1, 2, 4, 8
# a set of a compare's four answers as a C condition on x87_a and x87_b
ASK = {0: "0", LESS: "x87_a < x87_b", EQUAL: "x87_a == x87_b", GREATER: "x87_a > x87_b", LESS | EQUAL: "x87_a <= x87_b",
       GREATER | EQUAL: "x87_a >= x87_b", LESS | GREATER: "__builtin_islessgreater(x87_a, x87_b)",
       LESS | EQUAL | GREATER: "!__builtin_isunordered(x87_a, x87_b)"}
AH_BITS = {LESS: 0x01, EQUAL: 0x40, GREATER: 0, UNORDERED: 0x45}   # C0, C2 and C3 in ah


def ask(answers):
    if answers & UNORDERED:
        return "!(%s)" % ASK[15 & ~answers]
    return ASK[answers]


def test_flags(mask):
    """The flags of `test ah, mask` after a compare's fnstsw ax, mask within C0 C2 C3."""
    zero = sum(a for a, bits in AH_BITS.items() if not bits & mask)
    even = sum(a for a, bits in AH_BITS.items() if bin(bits & mask).count("1") % 2 == 0)
    return "{ cf = 0; of = 0; sf = 0; zf = %s; pf = %s; }" % (ask(zero), ask(even))


SAHF_FLAGS = "{ cf = %s; pf = __builtin_isunordered(x87_a, x87_b); zf = %s; sf = (rax >> 15) & 1; }" % (
    ask(LESS | UNORDERED), ask(EQUAL | UNORDERED))


class State:
    """What is known of the x87 state at a point of the function. State(): it is all in c->fpu."""
    __slots__ = ("loaded", "depth", "top", "valid", "dirty", "cmp")

    def __init__(self, loaded=False, depth=0, top=0, valid=0, dirty=0, cmp=False):
        self.loaded = loaded    # x87_t is set: x87_n stands for the register x87_t + n
        self.depth = depth      # pushes less pops since then: TOP is x87_t - depth
        self.top = top          # ... as c->fpu.top and the tags have them
        self.valid = valid      # a bit for each x87_n that has its register's value
        self.dirty = dirty      # ... and c->fpu.st has an older one
        self.cmp = cmp          # the status word lacks the answer of the compare of x87_a and x87_b

    def key(self):
        return self.loaded, self.depth, self.top, self.valid, self.dirty, self.cmp

    def copy(self):
        return State(*self.key())

    def complete(self):
        """c->fpu has everything"""
        return self.top == self.depth and not self.dirty and not self.cmp


def join(a, b):
    """The state at a label that is reached with a and with b (Pass.edge makes each of them it)."""
    if not a.loaded or not b.loaded or a.depth != b.depth:
        return State()
    s = State(True, a.depth, a.top if a.top == b.top else a.depth, a.valid & b.valid, 0, a.cmp and b.cmp)
    s.dirty = (a.dirty | b.dirty) & s.valid
    return s


def bits(m):
    return [n for n in range(8) if m >> n & 1]


class Line:
    """A line of the function, sorted by what it is to the x87 state."""

    def __init__(self, text):
        self.text = text
        code = "" if text.startswith("//") else text.partition(COMMENT)[0]
        self.note = text[len(code):]
        self.code = code
        bare = spills.REMARK.sub(lambda m: " " * len(m.group(0)), code)
        self.bare = bare
        self.label = LABEL.match(code).group(1) if code.startswith("L_") else None
        self.macro = code.startswith("#")
        self.flow = [] if self.macro else list(FLOW.finditer(bare))
        self.kind = None
        if self.label or self.macro:
            return
        if ANY.search(bare):
            helpers = set(re.findall(r"rc87_\w+", bare))
            whole = helpers <= VALUES and not re.search(r"c->fpu\.(?:top|tag|st|mm)\b", bare)
            under = re.search(r"\b(?:if|while|switch|for)\b", bare)
            # a push or a pop on a condition: the depth after it isn't known
            self.kind = "x87" if whole and not (under and helpers & {"rc87_push", "rc87_pop", "rc87_cmp", "rc87_fnstsw"}) else "native"
            self.under = bool(under)
            if self.flow:
                raise ValueError("x87 and a jump in one statement: %s" % text)
        elif self.flow:
            self.kind = "flow"
            self.fills = any(m.group(0).startswith("FILL") for m in self.flow)
            self.spill = next((m for m in self.flow if m.group(0).startswith("SPILL")), None)
            self.stays = spills.Statement(bare, {}, {}).run(0) is not None      # flow goes on behind it

    def conditional(self, at):
        """Is the statement at this offset inside an if, an else, a while or a switch of its line?"""
        depth, under, paren, waits = [], False, 0, False
        for m in BLOCK.finditer(self.bare, 0, at):
            t = m.group(0).strip()
            if t in ("(", ")"):
                paren += 1 if t == "(" else -1
            elif paren:
                continue
            elif t == "{":
                depth.append(under)
                under, waits = under or waits, False
            elif t == "}":
                under, waits = depth.pop(), False
            else:
                waits = True
        return under or waits


class Pass:
    def __init__(self, lines):
        self.lines = [Line(s) for s in lines]
        self.at = {}                 # label -> the state its code starts with
        named = set(re.findall(r"\bgoto (L_\w+)", "\n".join(x.bare for x in self.lines if not x.macro)))
        by_macro = {t for x in self.lines if x.macro for t in re.findall(r"\bgoto (L_\w+)", x.code)}
        # entered by no jump of the function's statements, or by a macro's (a resume point, after a longjmp)
        self.unseen = {x.label for x in self.lines if x.label and x.label not in named} | by_macro
        self.out = None              # the lines written, in the last walk
        self.used = set()            # the locals they name

    # --- pieces of C ----------------------------------------------------------------------------------------------
    def put(self, text):
        if self.out is not None:
            self.out.append(text)

    def local(self, n):
        self.used.add("x87_%d" % n)
        return "x87_%d" % n

    @staticmethod
    def top(n):
        """The register n above x87_t"""
        return "x87_t" if not n & 7 else "(x87_t + %d) & 7" % (n & 7)

    def write(self, s, regs, top, cmp):
        """The statements that bring to c->fpu what s has newer: these registers' values; TOP and the tags; the compare."""
        out = ["c->fpu.st[%s] = %s;" % (self.top(n), self.local(n)) for n in bits(regs)]
        if top and s.top != s.depth:
            mask = sum(1 << (-n & 7) for n in range(min(s.top, s.depth) + 1, max(s.top, s.depth) + 1))
            out.append("rc87_top(c, %s, x87_t, %s);" % (self.top(-s.depth), "0, 0x%x" % mask if s.depth > s.top else "0x%x, 0" % mask))
        if cmp and s.cmp:
            out.append("c->fpu.cc = rc87_answer(x87_a, x87_b);")
        return " ".join(out)

    def flush(self, s):
        """All of it, and s with that done."""
        return self.write(s, s.dirty, True, True), State(s.loaded, s.depth, s.depth, s.valid)

    def edge(self, s, label):
        """What a jump from s to label has to do first. Joins s to what the label is known to be reached with."""
        if label in self.unseen:
            return self.flush(s)[0]
        was = self.at.get(label)
        if self.out is None:
            now = s if was is None else join(was, s)
            if was is None or now.key() != was.key():
                self.at[label], self.changed = now.copy(), True
            return ""
        if not was.loaded:
            return self.flush(s)[0]
        assert s.depth == was.depth and s.top in (was.top, s.top if was.top == was.depth else None) and not was.valid & ~s.valid
        return self.write(s, s.dirty & ~was.valid, was.top == was.depth, not was.cmp)

    # --- a statement of x87 code -----------------------------------------------------------------------------------
    def x87(self, x, s):
        """Writes the statement on the locals; the state behind it."""
        s = s.copy()
        if not s.loaded:
            self.put("  x87_t = c->fpu.top;")
            s = State(True)
        load = wrote = 0

        def rewrite(t):
            nonlocal load, wrote
            out, at = [], 0
            while True:
                m = TOKEN.search(t, at)
                if m is None:
                    return "".join(out) + t[at:]
                out.append(t[at:m.start()])
                at, w = m.end(), m.group(0)
                if m.group(1) is not None:
                    n = (int(m.group(1)) - s.depth) & 7
                    write = WRITE.match(t, at) is not None
                    # from c->fpu, before the statement: what it reads, and what it writes on a condition alone
                    if not s.valid >> n & 1 and (x.under or not write):
                        load |= 1 << n
                        s.valid |= 1 << n
                    if write:
                        wrote |= 1 << n
                        s.dirty |= 1 << n
                    out.append(self.local(n))
                elif w.startswith("rc87_pop"):
                    s.dirty &= ~(1 << (-s.depth & 7))
                    s.depth -= 1
                    out.append(";")
                elif w.startswith("rc87_fnstsw"):
                    out.append("rc87_status(c->fpu.sw, %s, %s)" % ("rc87_answer(x87_a, x87_b)" if s.cmp else "c->fpu.cc", self.top(-s.depth)))
                else:                # rc87_push(c, VALUE); or rc87_cmp(c, A, B)
                    level, e = 1, at
                    while level:
                        level += {"(": 1, ")": -1}.get(t[e], 0)
                        e += 1
                    v = rewrite(t[at:e - 1])
                    at = e
                    if w.startswith("rc87_cmp"):
                        s.cmp = True
                        out.append("(x87_a = (%s), x87_b = (%s))" % self.two(v))
                        continue
                    s.depth += 1
                    n = -s.depth & 7
                    s.valid |= 1 << n
                    s.dirty |= 1 << n
                    out.append("%s = %s" % (self.local(n), v))

        text = rewrite(x.code)
        if not -8 <= s.depth <= 8:
            raise ValueError("%s: %d values on the x87 stack" % (x.text, s.depth))
        s.valid |= wrote
        for n in bits(load):
            self.put("  %s = c->fpu.st[%s];" % (self.local(n), self.top(n)))
        self.put(text + x.note)
        return s

    @staticmethod
    def two(args):
        """The two arguments of a call."""
        level = 0
        for k, ch in enumerate(args):
            level += {"(": 1, ")": -1}.get(ch, 0)
            if ch == "," and not level:
                return args[:k].strip(), args[k + 1:].strip()
        raise ValueError("one argument: %s" % args)

    # --- a walk over the function ---------------------------------------------------------------------------------
    def walk(self):
        s = State()              # None: no path comes here
        sure = in_ah = False     # x87_a and x87_b are the last compare's on every path here; and ah has its answer
        for x in self.lines:
            if x.macro:
                self.put(x.text)
            elif x.label:
                fix = s and self.edge(s, x.label)
                if fix:
                    self.put("  " + fix)
                self.put(x.text)
                s = State() if x.label in self.unseen else self.at.get(x.label)
                sure = in_ah = False
            elif s is None:                           # behind a jump, with no label: nothing goes there
                self.put(x.text)
            elif x.kind is None:
                text, code = x.text, x.code.strip()
                if in_ah:
                    m = AH_TEST.match(code)
                    if m and not int(m.group(1), 16) & ~0x45:
                        text = "  " + test_flags(int(m.group(1), 16)) + x.note
                    elif code == SAHF:
                        text = "  " + SAHF_FLAGS + x.note
                    elif RAX.search(x.bare):
                        in_ah = False
                self.put(text)
            elif x.kind == "native":
                fix = self.flush(s)[0]
                if fix:
                    self.put("  " + fix)
                self.put(x.text)
                s, sure, in_ah = State(), False, False
            elif x.kind == "x87":
                s = self.x87(x, s)
                if "rc87_cmp(" in x.bare:
                    sure, in_ah = True, False
                elif RAX.search(x.bare):
                    in_ah = sure and x.code.strip() == FNSTSW_AX
            else:
                s = self.jumps(x, s)
                if x.fills or x.spill:
                    sure = in_ah = False

    def jumps(self, x, s):
        """A statement with a spill, a jump or a return in it: the state behind it."""
        text = x.code
        many = len({m.group(1) for m in x.flow if m.group(1)}) > 2
        if x.fills or many or (x.spill and not x.conditional(x.spill.start())):
            fix, s = self.flush(s)
            if fix:
                self.put("  " + fix)
            if x.fills or x.spill:
                s = State()
        put = []                                  # (offset, end, text), from the front
        for m in x.flow:
            w = m.group(0)
            if m.group(1):
                fix = self.edge(s, m.group(1))
                if fix:
                    put.append((m.start(), m.end(), "{ %s %s }" % (fix, w)))
            elif w.startswith("SPILL") and not x.fills:
                fix = self.flush(s)[0]
                if fix:
                    put.append((m.start(), m.end(), "%s %s" % (fix, w)))
            elif w == "return;" and not x.spill and not x.fills and not s.complete():
                raise ValueError("a return with no spill: %s" % x.text)
        for a, b, t in reversed(put):
            text = text[:a] + t + text[b:]
        self.put(text + x.note)
        return s if x.stays else None

    def run(self):
        while True:
            for _ in range(500):
                self.changed = False
                self.walk()
                if not self.changed:
                    break
            else:
                raise ValueError("%s: the x87 state doesn't settle" % self.lines[0].text)
            lost = {x.label for x in self.lines if x.label and x.label not in self.at and x.label not in self.unseen}
            if not lost:
                break
            self.unseen |= lost                   # named by code no path comes to
        self.out = []
        self.walk()
        return self.out


def x87_locals(lines):
    """The lines of a generated function with its x87 state in locals."""
    if MODE == "memory" or spills.MODE == "whole" or not ANY.search("\n".join(lines)):
        return lines
    if MODE == "runs":
        return x87_runs(lines)
    p = Pass(lines)
    out = "\n".join(p.run()).split("\n")
    decl = next(k for k, s in enumerate(out) if s.strip() == "FILL_DECL();")
    out.insert(decl + 1, "  RC87_LOCALS(); double x87_0 = 0%s;" % "".join(", %s = 0" % n for n in sorted(p.used - {"x87_t", "x87_0"})))
    return out
