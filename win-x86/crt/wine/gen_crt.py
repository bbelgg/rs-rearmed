#!/usr/bin/env python3
"""One of Wine's two C runtime DLLs, as build.sh makes them, translated to C.

  gen_crt.py IMAGE.dll SYMBOLS OUTDIR --module NAME [--jobs N]

The translator is the game's own, as it is (tools/ws7/recomp): its files are in the key of every translated game, so a
change there has each player's game translated again. What is known of these DLLs, and not of Microsoft's or the game, is
where each function starts: SYMBOLS is nm's listing of the DLL before it was stripped. So nothing is searched for. The
functions translated are the ones that the exports and the entry point reach, by calls, by pointers in their code and by
the pointers in the data.

OUTDIR has what gen_image_pe.py writes, and imports.txt: the imports that the translated code uses, which are what the
Windows layer has to answer (win-x86/shims).

It refuses (exit 5) a DLL that it can't translate whole, and says where:
  - an instruction, or a jump, that the translator doesn't take;
  - a call or a pointer to code where no function starts, by the symbols;
  - a switch whose table was not found, or that lacks one of its cases.
"""
import argparse
import bisect
import collections
import json
import multiprocessing
import os
import re
import sys

RECOMP = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../tools/ws7/recomp"))
sys.path[:0] = [os.path.join(RECOMP, "build"), RECOMP]
import gen_image_pe  # noqa: E402
from capstone import x86  # noqa: E402
from xlat import x86_32  # noqa: E402
from xlat.common import Unsupported  # noqa: E402

M32 = 0xffffffff
# text symbols that are no function: the linker's marks, and winebuild's tables
NO_FUNCTION = re.compile(r"\.text|_{0,3}(etext|text)$|.*(_nmarks|_[CD]TOR_LIST_)")
SETJMP = "___wine_setjmpex"      # Wine's own (its __TRY): a call of it returns twice


def read_symbols(path):
    """nm's listing: {address: name} of the functions (the first name of several)."""
    out = {}
    with open(path) as f:
        for line in f:
            p = line.split()
            if len(p) == 3 and p[1] in "tT" and not NO_FUNCTION.match(p[2]):
                out.setdefault(int(p[0], 16), p[2])
    return out


class Known(x86_32.Translator32):
    """Translator32 for an image whose functions are known."""
    symbols = {}                 # class attributes: the workers, forked from the process that read them, have them too
    setjmp = frozenset()

    def discover(self, entry):
        seen, labels = super().discover(entry)
        if entry == self.entry:  # (not a nested discovery)
            again = {a + i.size for a, i in seen.items() if i.mnemonic == "call" and
                     i.operands[0].type == x86.X86_OP_IMM and i.operands[0].imm & M32 in self.setjmp}
            if again:
                self.resume_ips = sorted(again | set(self.resume_ips))
                self.has_resume = True
                labels |= again
        return seen, labels

    def find_functions(self, verbose=False):
        img, symbols = self.img, self.symbols
        self.starts = sorted(symbols)
        self.faults, self.used = [], set()
        relocs = sorted(img.relocs)
        words = {r: img.u32(r) for r in relocs}           # every relocated word: a pointer into the image
        roots = {a for a in [img.entry, *img.exports, *img.safeseh] if a and img.is_code(a)}
        if not roots:
            self.fault("no export and no entry point")
        for a in sorted(roots - set(symbols)):
            self.fault("the export or entry point 0x%x has no symbol" % a)
        self.set_functions(roots)
        self.seh_scopes()
        work = sorted(roots | {v for r, v in words.items() if not img.is_code(r) and v in symbols})
        found = {}               # function -> its instructions' addresses
        owner = {}               # instruction -> function
        flags = set()            # functions whose callers read the flags they leave
        pointers = set()         # relocated words in code that are values, not a table's address in a memory operand
        tables = set()           # tables that an instruction reads by an index
        switches = {}            # indirect jump -> (function, table, cases)
        while work:
            f = work.pop()
            if f in found:
                continue
            self.set_functions(set(found) | set(work) | {f}, clear=False)
            self.entry = f
            try:
                seen, _ = self.discover(f)
            except Unsupported as e:
                self.fault("%s: %s" % (self.where(f), e))
                found[f] = ()
                continue
            found[f] = tuple(seen)
            for a, i in seen.items():
                owner.setdefault(a, f)
                op = i.operands[0] if i.operands else None
                if i.mnemonic == "call" and op.type == x86.X86_OP_IMM:   # (what is only jumped to is a part of f)
                    t = op.imm & M32
                    if t in symbols:
                        work.append(t)
                    else:
                        self.fault("%s calls 0x%x, where no function starts" % (self.where(a), t))
                    if x86_32.reads_flags(a + i.size, seen):
                        flags.add(t)
                for r in relocs[bisect.bisect_left(relocs, a):bisect.bisect_left(relocs, a + i.size)]:
                    if any(o.type == x86.X86_OP_IMM and o.imm & M32 == words[r] for o in i.operands):
                        pointers.add(r)
                        if words[r] in symbols:
                            work.append(words[r])
                for o in i.operands:
                    if o.type != x86.X86_OP_MEM:
                        continue
                    if o.mem.index and o.mem.scale == 4:
                        tables.add(o.mem.disp & M32)
                    elif not o.mem.base and not o.mem.index and o.mem.disp & M32 in self.imports:
                        self.used.add(self.imports[o.mem.disp & M32])
            self.note_switches(f, seen, switches)
        self.check_switches(switches, tables | {t for _, t, _ in switches.values()}, words)
        case = {w for t in tables for w in self.table_run(t)}
        for r in relocs:
            v = words[r]
            if (r in pointers or not img.is_code(r)) and r not in case and img.is_code(v) and v not in symbols:
                self.fault("the pointer at 0x%x is to %s, where no function starts" % (r, self.where(v)))
        if self.faults:
            print("gen_crt.py: %s can't be translated whole:\n  %s" % (img.path, "\n  ".join(self.faults[:40])), file=sys.stderr)
            sys.exit(5)
        self.resume, self.flag_callees = {}, flags
        self.discovery = {"symbols": len(symbols), "functions": len(found), "switches": len(switches)}
        return sorted(found)

    def fault(self, what):
        self.faults.append(what)

    def enclosing(self, a):
        """The function whose code address a is in, by the symbols; None before the first."""
        k = bisect.bisect_right(self.starts, a) - 1
        return self.starts[k] if k >= 0 else None

    def where(self, a):
        f = self.enclosing(a)
        return "0x%x" % a if f is None else "%s+0x%x (0x%x)" % (self.symbols[f], a - f, a)

    def note_switches(self, f, seen, switches):
        """The indirect jumps of f: the resolved ones into switches; one that reads a table, and was not, is a fault."""
        fn = self.__dict__.get("_jt_cache")
        for a, i in seen.items():
            if i.mnemonic != "jmp" or i.operands[0].type == x86.X86_OP_IMM or self.iat_slot(i, i.operands[0]) is not None:
                continue
            info = fn.info.get(a) if fn is not None and fn.entry == f else None
            if info:
                switches[a] = (f, info["tab"], set(info["targets"]))
            elif fn is None or fn.entry != f or self._jt_source(fn, i):
                self.fault("%s: a switch whose table was not found" % self.where(a))

    def check_switches(self, switches, bases, words):
        """Every word of a switch's table, as far as it goes on with labels of the same function, has to be a case."""
        for a, (f, tab, cases) in sorted(switches.items()):
            t = tab
            while t in words and (t == tab or t not in bases) and self.enclosing(words[t]) == f:
                if words[t] not in cases:
                    self.fault("%s: the switch lacks the case %s" % (self.where(a), self.where(words[t])))
                t += 4


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("image")
    ap.add_argument("symbols")
    ap.add_argument("outdir")
    ap.add_argument("--module", required=True)
    ap.add_argument("--jobs", type=int, default=os.cpu_count())
    args = ap.parse_args()
    Known.symbols = read_symbols(args.symbols)
    Known.setjmp = frozenset(a for a, n in Known.symbols.items() if n == SETJMP)
    used = set()

    class Noted(Known):          # (gen_image_pe.py makes one of its own, and drops it)
        def find_functions(self, verbose=False):
            out = super().find_functions(verbose)
            used.update(self.used)
            return out
    x86_32.Translator32 = Noted  # what gen_image_pe.py imports
    multiprocessing.set_start_method("fork")
    sys.argv[1:] = [args.image, args.outdir, "--module", args.module, "--jobs", str(args.jobs)]
    gen_image_pe.main()
    with open(os.path.join(args.outdir, "manifest.json")) as f:
        functions = json.load(f)["per_function"]
    bad = ["%s: %s" % (Known.symbols.get(int(a, 16), a), v[1]) for a, v in functions.items() if v[0] != "ok"]
    if bad:
        print("gen_crt.py: %s can't be translated whole:\n  %s" % (args.image, "\n  ".join(bad[:40])), file=sys.stderr)
        sys.exit(5)
    with open(os.path.join(args.outdir, "imports.txt"), "w") as f:
        f.write("".join(n + "\n" for n in sorted(used)))


if __name__ == "__main__":
    main()
