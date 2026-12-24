#!/usr/bin/env python3
"""x87 code over branches, loops and calls: what xlat/x87_locals.py does with it, on made-up functions.

  * the flags of `test ah, MASK` and `sahf` after a compare, for each mask and each answer, against the status word's bits;
  * functions written here from a seed: values pushed, computed, compared and stored, in branches and loops, with calls
    of each other that take values from the x87 stack, leave some there, or have code of their own on it; paths that meet
    with different values in the locals, or a different number of them. Each runs translated and under Unicorn
    (difftest.py), and once more with every x87 instruction on rc_ctx (RC_SPILLS=whole), where rc_ctx is compared at each
    entry and return (spillcases.py).

Usage (from tools/ws7/recomp): python3 -m test.x86.x87cases --out DIR [--functions N] [--cases N] [--seed N] [--jobs N]
The functions are skipped (exit 0) when clang cannot target i386 PE.
"""
import argparse
import os
import random
import re
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RECOMP = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, RECOMP)

# what the functions load: numbers whose sums and products stay in a double's range (the model has no wider one)
FLOATS = [0.0, -0.0, 1.0, -2.5, 0.1, 1000.25, -0.001, 3.0, 1e-3, 77.0, -512.0, 0.5, float("nan"), float("inf"), -1.0, 2.5]
DATA = [("x87_floats", ".long " + ", ".join(str(struct.unpack("<I", struct.pack("<f", v))[0]) for v in FLOATS)),
        ("x87_doubles", ".quad " + ", ".join(str(struct.unpack("<Q", struct.pack("<d", v))[0]) for v in FLOATS))]
ANSWERS = [("less", 1.0, 2.0, 0x01), ("equal", 1.0, 1.0, 0x40), ("greater", 2.0, 1.0, 0x00), ("unordered", float("nan"), 1.0, 0x45)]


def check_flags():
    """What the pass writes for a test of ah, worked out in Python for each answer of a compare."""
    from xlat import x87_locals as X

    def value(text, name, a, b):
        e = re.search(r"\b%s = ([^;]*);" % name, text).group(1)
        e = e.replace("__builtin_isunordered(x87_a, x87_b)", str(a != a or b != b)).replace(
            "__builtin_islessgreater(x87_a, x87_b)", str(a < b or a > b)).replace("!(", "not (").replace("!", "not ").replace(
            "x87_a", "a").replace("x87_b", "b")
        return bool(eval(e, {}, {"a": a, "b": b}))
    n = 0
    for name, a, b, ah in ANSWERS:
        for mask in (m for m in range(0x46) if not m & ~0x45):
            got = X.test_flags(mask)
            want = {"zf": not ah & mask, "pf": bin(ah & mask).count("1") % 2 == 0}
            for f, w in want.items():
                assert value(got, f, a, b) == w, "test ah, 0x%x after %s: %s" % (mask, name, got)
                n += 1
        for f, bit in (("cf", 0x01), ("pf", 0x04), ("zf", 0x40)):
            assert value(X.SAHF_FLAGS, f, a, b) == bool(ah & bit), "sahf after %s: %s" % (name, f)
            n += 1
    print("x87cases: the flags after a compare: %d right" % n)


class Maker:
    """One function. depth: the values it has on the x87 stack; most: the most it had, with the functions it calls."""

    def __init__(self, rnd, name, others, takes=0, leaves=0):
        self.r, self.name, self.others, self.leaves = rnd, name, others, leaves
        self.out, self.n, self.depth, self.most = [], 0, takes, takes

    def put(self, s):
        self.out.append(" " + s)
        self.most = max(self.most, self.depth + 1)       # (what s may push)

    def label(self):
        self.n += 1
        return "%s_%d" % (self.name, self.n)

    def src(self, n):
        """An integer of n bytes"""
        return "[ecx + %d]" % (self.r.randrange(0, 0x80, n))

    def number(self, n):
        return "[x87_%s + %d]" % ({4: "floats", 8: "doubles"}[n], n * self.r.randrange(len(FLOATS)))

    def dst(self, n):
        return "[edx + %d]" % (0x100 + self.r.randrange(0, 0x100, n))

    def push(self):
        r = self.r
        k = r.randrange(10)
        if k < 4:
            self.put("fild dword ptr %s" % self.src(4))
        elif k < 6:
            self.put("fld dword ptr %s" % self.number(4))
        elif k == 6:
            self.put("fld qword ptr %s" % self.number(8))
        elif k == 7 and self.depth:
            self.put("fld st(%d)" % r.randrange(self.depth))
        else:
            self.put(r.choice(["fld1", "fldz", "fild word ptr %s" % self.src(2)]))
        self.depth += 1

    def compute(self):
        r, d = self.r, self.depth
        k = r.randrange(9)
        op = r.choice(["fadd", "fsub", "fsubr", "fmul", "fadd", "fsub", "fdiv", "fdivr"])
        if k < 3:
            self.put("%s dword ptr %s" % (op, self.number(4)) if r.random() < 0.7 else "%s qword ptr %s" % (op, self.number(8)))
        elif k == 3:
            self.put("fi%s dword ptr %s" % (op[1:], self.src(4)))
        elif k < 6:
            i = r.randrange(d)
            self.put("%s st, st(%d)" % (op, i) if r.random() < 0.5 else "%s st(%d), st" % (op, i))
        elif k == 6 and d > 1:
            self.put("%sp st(%d), st" % (op, r.randrange(1, d)))
            self.depth -= 1
        elif k == 7 and d > 1:
            self.put("fxch st(%d)" % r.randrange(1, d))
        else:
            self.put(r.choice(["fchs", "fabs", "fnop", "frndint"]))

    def store(self):
        r = self.r
        k = r.randrange(7)
        pop = r.random() < 0.7
        if k < 3:
            self.put("fst%s dword ptr %s" % ("p" * pop, self.dst(4)))
        elif k < 5:
            self.put("fst%s qword ptr %s" % ("p" * pop, self.dst(8)))
        elif k == 5:
            self.put("fist%s dword ptr %s" % ("p" * pop, self.dst(4)))
        else:
            self.put("fst%s st(%d)" % ("p" * pop, r.randrange(self.depth)))
        self.depth -= pop

    def integers(self):
        r = self.r
        self.put(r.choice(["mov eax, dword ptr %s" % self.src(4), "mov ebx, eax", "xor ebx, dword ptr %s" % self.src(4), "mov dword ptr %s, ebx" % self.dst(4),
                           "add ebx, eax", "mov dword ptr %s, eax" % self.dst(4), "mov ah, 7", "push ebx\n pop edi"]))

    def compare(self):
        """A compare and what its answer is asked with: the text of a jump, without its label."""
        r, d = self.r, self.depth
        k = r.randrange(8)
        if k < 2:
            self.put("fcom%s dword ptr %s" % ("p" * k, self.number(4)))
            self.depth -= k
        elif k < 4:
            self.put("f%scom%s st(%d)" % (r.choice(["", "u"]), "p" * (k - 2), r.randrange(d)))
            self.depth -= k - 2
        elif k == 4 and d > 1:
            self.put(r.choice(["fcompp", "fucompp"]))
            self.depth -= 2
        elif k == 5:
            self.put("ftst")
        elif k == 6:
            self.put("ficomp dword ptr %s" % self.src(4))
            self.depth -= 1
        else:
            self.put("fcom st(%d)" % r.randrange(d))
        if r.random() < 0.15:
            self.integers()
        if r.random() < 0.1:
            self.put("fnstsw word ptr %s" % self.dst(2))
        self.put("fnstsw ax")
        if self.depth and r.random() < 0.3:
            self.put("fstp st(%d)" % r.randrange(self.depth))
            self.depth -= 1
        if r.random() < 0.2:
            self.put(r.choice(["mov dword ptr %s, 5" % self.dst(4), "mov ebx, eax", "xor ebx, ebx"]))
        if r.random() < 0.2:
            self.put("sahf")
            return r.choice(["ja", "jae", "jb", "jbe", "je", "jne", "jp", "jnp"])
        self.put("test ah, 0x%x" % r.choice([0x01, 0x05, 0x40, 0x41, 0x44, 0x45, 0x04, 0x05, 0x41, 0x44, 0x02, 0x38]))
        return r.choice(["je", "jne", "jp", "jnp"])

    def branch(self, level):
        """if, else: both sides leave the same number of values, or now and then not (nothing uses them after)."""
        jump = self.compare() if self.depth and self.r.random() < 0.8 else None
        if jump is None:
            self.put("test ebx, %d" % (1 << self.r.randrange(4)))
            jump = self.r.choice(["je", "jne"])
        a, b = self.label(), self.label()
        self.put("%s %s" % (jump, a))
        d = self.depth
        self.block(level + 1, self.r.randrange(1, 5))
        to = self.depth
        if self.r.random() < 0.6:
            self.put("jmp %s" % b)
            self.out.append("%s:" % a)
            self.depth = d
            self.block(level + 1, self.r.randrange(1, 5))
            self.level_to(to)
            self.out.append("%s:" % b)
        else:
            self.level_to(d)
            self.out.append("%s:" % a)

    def level_to(self, d):
        while self.depth > d:
            self.put("fstp st(%d)" % self.r.randrange(self.depth))
            self.depth -= 1
        while self.depth < d:
            self.push()

    def loop(self, level):
        a, d = self.label(), self.depth
        self.put("push esi\n mov esi, %d" % self.r.randrange(1, 4))
        self.out.append("%s:" % a)
        self.block(level + 1, self.r.randrange(2, 6))
        self.level_to(d)
        self.put("dec esi\n jne %s\n pop esi" % a)

    def call(self):
        name, takes, leaves, most = self.r.choice(self.others)
        if self.depth < takes or self.depth - takes + leaves > 5 or self.depth - takes + most > 7:
            return
        self.put("push ecx\n push edx\n call %s\n pop edx\n pop ecx" % name)
        self.most = max(self.most, self.depth - takes + most)
        self.depth += leaves - takes

    def block(self, level, n):
        for _ in range(n):
            k = self.r.random()
            if self.depth < 2 and k < 0.35 or not self.depth:
                self.push()
            elif k < 0.15 and self.depth < 5:
                self.push()
            elif k < 0.5:
                self.compute()
            elif k < 0.65:
                self.store()
            elif k < 0.72:
                self.integers()
            elif k < 0.8 and self.others:
                self.call()
            elif k < 0.94 and level < 3:
                self.branch(level)
            elif level < 2:
                self.loop(level)

    def ragged(self):
        """Paths that meet with another number of values: what comes after can't know which, and leaves by itself."""
        a, b = self.label(), self.label()
        self.level_to(1)
        self.put("test ebx, 2\n je %s" % a)
        self.push()
        self.depth = 1
        self.out.append("%s:" % a)
        self.put("fadd st, st(0)\n fst dword ptr %s\n test ebx, 2\n je %s\n fstp st(0)" % (self.dst(4), b))
        self.out.append("%s:" % b)

    def make(self, n):
        self.put("push ebx\n push edi")
        self.block(0, n)
        if self.r.random() < 0.15:
            self.ragged()
        self.level_to(self.leaves)
        self.put("mov eax, ebx\n pop edi\n pop ebx" if self.r.random() < 0.7 else "pop edi\n pop ebx")
        self.put("ret")
        return "\n".join(self.out)


def functions(seed, count):
    """[(name, body)], and {name: the values it takes, the most it has on the stack}"""
    r = random.Random(seed)
    out, others = [], []
    for k in range(count):
        takes, leaves = r.choice([(0, 0), (0, 0), (0, 0), (0, 1), (1, 0), (1, 1), (2, 1)])
        name = "x%d_%d%d" % (k, takes, leaves)
        m = Maker(r, name, others[-12:], takes, leaves)
        out.append((name, m.make(r.choice([2, 3, 5, 8, 12, 18]))))
        others.append((name, takes, leaves, m.most))
    return out, {n: (t, m) for n, t, _, m in others}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--functions", type=int, default=250)
    ap.add_argument("--cases", type=int, default=8)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--jobs", type=int, default=os.cpu_count())
    ap.add_argument("--cflags", default="")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()
    os.environ["RC_X87"] = os.environ.get("RC_X87") or "locals"      # (a Mac's translations have another by default)
    check_flags()
    try:
        subprocess.check_output(["clang", "-target", "i386-pc-windows-msvc", "-c", "-x", "assembler", "/dev/null",
                                 "-o", os.devnull], stderr=subprocess.STDOUT)
    except Exception as e:
        print("x87cases: clang cannot target i386 PE (%s); skipped" % e)
        return 0
    from test.x86 import difftest as D
    from test.x86 import spillcases
    from test.x86.handcases import build_pe
    os.makedirs(args.out, exist_ok=True)
    dll = os.path.join(args.out, "x87_%d.dll" % args.seed)
    bodies, values = functions(args.seed, args.functions)
    _, starts = build_pe(bodies, dll, DATA)
    D.POINTER_REGS = (1, 2)          # ecx, edx: the snippets' source and destination
    # as many values on the x87 stack at the start as the function takes, or some more that it leaves alone
    D.X87_VALUES = {starts[n]: (takes, takes + 8 - most) for n, (takes, most) in values.items()}
    r = D.run_image(dll, argparse.Namespace(out=args.out, cases=args.cases, sample=0, only=None, jobs=args.jobs, limit=200000,
                                            cflags=args.cflags, max_report=200, report=None, verbose=args.verbose, wrappers=None))
    c = r["cases"]
    names = {v: k for k, v in starts.items()}
    print("x87cases: %d functions, %d stubs, %d cases: %s" % (len(starts), r["stubs"], sum(c.values()), c))
    for m in r["mismatches"][:20]:
        print("   %s %s/%d [%s] %s" % (names.get(int(m["func"], 16)), m["func"], m["case"], m["status"], "; ".join(m["diff"])))
    n, recs, place, diffs = spillcases.compare_image(dll, os.path.join(args.out, "ctx"), args.cases, args.jobs, env={"RC32_RUNNER_NAN": "1"})
    print("x87cases: rc_ctx the same as with every x87 instruction on it, at %d entries and returns of %d cases, %d calls in place: %d differences%s" % (
        recs, n, place, len(diffs), "".join("\n   " + d for d in diffs[:20])))
    return 1 if c.get("mismatch") or r["stubs"] or diffs or not recs else 0


if __name__ == "__main__":
    sys.exit(main())
