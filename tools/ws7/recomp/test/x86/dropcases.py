#!/usr/bin/env python3
"""What the 32-bit generator leaves out (build/gen_image_pe.py --skip's `drop` and `empty`, --no-gaps), on hand-written
code, with no game image.

The snippets are assembled into a minimal PE32 (test.x86.handcases.build_pe) and translated twice, whole and with what is
dead left out. Checked, by the manifests and by test/x86/droprun.c running the second:

  * a function on the list is not translated and not in the table, and a call of it through a pointer writes a line with
    its address and the caller's, and ends the run by the program's own exit (rc32_end_run), or by rc_fail without one;
  * one on the list that translated code calls or jumps to directly is translated after all, and so is what it calls;
  * an empty function stands in for a start-up function: a call through the pointer table returns and does nothing;
  * --no-gaps leaves out what nothing refers to: the alignment before a loop (which the discovery's last pass takes for a
    function that is the rest of the one around it) and a function nobody calls. A call that lands there says so too.
    A function only a pointer table leads to stays, also where that table lies right behind a jump table;
  * what is left is translated to the same C as when nothing is left out;
  * one that an override module has beside its original (`wrap`) loses the original alone;
  * --hot's list of functions puts the others into files of their own, which are compiled with --cold-opt,
    and changes none of them; a list of another image changes nothing;
  * a list that leaves out a function an override module defines, and one given for a DLL, are refused;
  * whether a call returns is decided once, for every worker (Translator.noreturn_table): on a cycle of calls the answer
    depends on the function asked about first, and the C would depend on the order the workers get theirs in.

Usage (from tools/ws7/recomp): python3 -m test.x86.dropcases --out DIR [--jobs N]
Skips (exit 0) when clang cannot target i386 PE.
"""
import argparse
import hashlib
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RECOMP = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, RECOMP)

# The exported functions, with the ones only they or the table refer to behind them. (The padding between two of them is
# the linker's int3, as in MSVC's images. The nops: a function of up to 16 instructions is translated in place of its call,
# xlat/x86_32.py's inline_body, and the one on the list isn't called then.)
CASES = [
    ("add_one", """
        lea eax, [ecx + 1]
        ret
        int3
    """),
    ("calls_listed", """
        push ecx
        call listed_called
        pop ecx
        jmp listed_jumped
        int3
        int3
    listed_called:
        mov eax, dword ptr [esp + 4]
        call listed_below
        .rept 16
        nop
        .endr
        ret
        int3
        int3
    listed_below:
        add eax, 0x10
        .rept 16
        nop
        .endr
        ret
        int3
        int3
    listed_jumped:
        add eax, 0x200
        ret
        int3
        int3
    """),
    ("calls_pointer", """
        push 7
        call dword ptr [pointers]
        add esp, 4
        ret
        int3
        int3
    dead_pointed:
        mov eax, dword ptr [esp + 4]
        call dead_below
        ret
        int3
        int3
    dead_below:
        add eax, 0x40
        ret
        int3
        int3
    """),
    ("starts_up", """
        mov eax, 0x55
        call dword ptr [pointers + 4]
        ret
        int3
        int3
    dead_start:
        call dead_start_does
        ret
        int3
        int3
    dead_start_does:
        mov eax, 0x66
        ret
        int3
        int3
    """),
    ("loop", """
        xor eax, eax
        mov edx, 4
        jmp loop_head
        .byte 0x8d, 0x49, 0
    loop_head:
        add eax, ecx
        dec edx
        jnz loop_head
        ret
        int3
        int3
    nobody_calls:
        mov eax, 0x77
        ret
        int3
        int3
    """),
    ("jumps_by_table", """
        cmp ecx, 2
        ja other_case
        jmp dword ptr [ecx*4 + case_table]
    case_0:
        mov eax, 0x30
        ret
    case_1:
        mov eax, 0x31
        ret
    case_2:
        mov eax, 0x32
        ret
    other_case:
        mov eax, 0x3f
        ret
        .p2align 2, 0xcc
    case_table:
        .long case_0
        .long case_1
        .long case_2
    methods:
        .long only_a_method
        .p2align 4, 0xcc
    only_a_method:
        mov eax, 0x88
        ret
        int3
        int3
    """),
    ("calls_method", """
        mov eax, offset methods
        call dword ptr [eax]
        ret
        int3
    """),
    ("calls_nothing", """
        mov eax, offset loop
        .att_syntax prefix
        addl $(nobody_calls - loop), %eax
        .intel_syntax noprefix
        call eax
        ret
        int3
    """),
]
DATA = [("pointers", """
        .long dead_pointed
        .long dead_start
        .long listed_jumped
""")]
LIST = ("listed_called", "listed_below", "listed_jumped", "dead_pointed", "dead_below", "dead_start_does")
EMPTY = ("dead_start",)

# A cycle of calls: `spins` never returns, and `calls_spins` is taken to return when it is asked about by way of `spins`,
# not to when it is asked about first. In address order `spins` comes first, so `calls_it`'s call returns.
CYCLE = [
    ("spins", """
        call calls_spins
    again:
        jmp again
        int3
    """),
    ("calls_spins", """
        call spins
        ret
        int3
    """),
    ("calls_it", """
        call calls_spins
        add eax, 1
        ret
        int3
    """),
]


def generate(dll, out, jobs, extra, ok=True):
    from test.x86 import difftest as D
    cmd = [sys.executable, "-I", os.path.join(RECOMP, "build", "gen_image_pe.py"), dll, out, "--jobs", str(jobs),
           "--opt=-O1", "--cflags=-w"] + extra
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if not ok:
        return r
    if r.returncode:
        raise SystemExit("dropcases: the generator failed:\n%s%s" % (r.stdout, r.stderr))
    subprocess.check_call(["ninja", "-C", out, "-j", str(jobs)], stdout=subprocess.DEVNULL)
    exe = os.path.join(out, "droprun")
    cc, flags, libs = D.host_cc()
    subprocess.check_call(cc + flags + ["-O1", "-w", "-DRC_GUEST32", "-I", os.path.join(RECOMP, "runtime"),
                                        os.path.join(HERE, "droprun.c")] + D.runtime_sources(out, cc, flags) +
                          [os.path.join(out, "obj", "libgame_rc.a"), "-o", exe] + libs)
    return exe, json.load(open(os.path.join(out, "manifest.json"))), r.stdout


def bodies(gen):
    """{address: the C of its function} of a generated tree."""
    out = {}
    for f in sorted(os.listdir(gen)):
        if f.startswith("part_") and f.endswith(".c"):
            for m in re.finditer(r"^void F_([0-9a-f]+)\(rc_ctx \*c\) \{\n.*?^\}$", open(os.path.join(gen, f)).read(), re.M | re.S):
                out[int(m.group(1), 16)] = m.group(0)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--jobs", type=int, default=os.cpu_count())
    args = ap.parse_args()
    try:
        subprocess.check_output(["clang", "-target", "i386-pc-windows-msvc", "-c", "-x", "assembler", "/dev/null",
                                 "-o", os.devnull], stderr=subprocess.STDOUT)
    except Exception as e:
        print("dropcases: clang cannot target i386 PE (%s); skipped" % e)
        return 0
    from test.x86.handcases import build_pe
    os.makedirs(args.out, exist_ok=True)
    dll = os.path.join(args.out, "drop.dll")
    at = {}
    build_pe(CASES, dll, DATA, labels=at)
    pad = at["loop_head"] - 3       # the alignment the jump goes over
    bad = []

    def check(what, got, want):
        if got != want:
            bad.append("%s: %s, not %s" % (what, got, want))

    skip = os.path.join(args.out, "drop.skip")
    with open(skip, "w") as f:
        f.write("# what is left out\n" + "".join("%x drop\n" % at[n] for n in LIST) +
                "".join("%x empty\n" % at[n] for n in EMPTY) + "%x drop\n" % (at["loop"] + 1))
    whole_exe, whole, _ = generate(dll, os.path.join(args.out, "whole"), args.jobs, [])
    exe, man, said = generate(dll, os.path.join(args.out, "lean"), args.jobs, ["--skip", skip, "--no-gaps"])

    # what is translated
    per, all_ = man["per_function"], whole["per_function"]
    named = {n: "%x" % a for n, a in at.items()}
    for n in LIST + EMPTY + ("nobody_calls", "only_a_method"):
        check("whole, %s" % n, all_.get(named[n], ["-"])[0], "ok")
    check("whole, the alignment before a loop", all_.get("%x" % pad, ["-"])[0], "ok")
    for n in ("dead_pointed", "dead_below", "dead_start_does", "nobody_calls"):
        check("lean, %s" % n, per.get(named[n], ["-"])[0], "-")
    check("lean, the alignment before a loop", "%x" % pad in per, False)
    for n in ("listed_called", "listed_below", "listed_jumped", "only_a_method"):
        check("lean, %s" % n, per.get(named[n], ["-"])[0], "ok")
    check("lean, dead_start", per.get(named["dead_start"], ["-"])[0], "empty")
    check("lean, counted", (man["dropped"], sorted(man["taken_back"]), man["not_starts"]),
          (3, sorted(named[n] for n in ("listed_called", "listed_below", "listed_jumped")), ["%x" % (at["loop"] + 1)]))
    check("lean, the generator's line", bool(re.search(r"^left out: 3 functions, and 1 with an empty one in their place; 3 on "
                                                       r"the list translated after all.*; 1 are no functions", said, re.M)), True)
    a, b = bodies(os.path.join(args.out, "whole")), bodies(os.path.join(args.out, "lean"))
    same = [x for x in b if x != at["dead_start"]]
    check("the C of what is left", [hex(x) for x in same if a.get(x) != b[x]], [])

    # what it does
    def run(program, what, *how):
        r = subprocess.run([program, dll, "%x" % at[what], *how], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        return r.returncode, r.stdout.strip(), r.stderr
    for name, want in (("add_one", 0x6), ("calls_listed", 0x215), ("calls_pointer", 0x47), ("starts_up", 0x66),
                       ("loop", 0x14), ("calls_nothing", 0x77), ("jumps_by_table", 0x3f), ("calls_method", 0x88)):
        check("whole, %s run" % name, run(whole_exe, name)[:2], (0, "0x%x" % want))
    for name, want in (("add_one", 0x6), ("calls_listed", 0x215), ("starts_up", 0x55), ("loop", 0x14),
                       ("jumps_by_table", 0x3f), ("calls_method", 0x88)):
        check("lean, %s run" % name, run(exe, name)[:2], (0, "0x%x" % want))
    for name, where, why in (("calls_pointer", "dead_pointed", "drops.map"), ("calls_nothing", "nobody_calls", "refer to it")):
        code, out, err = run(exe, name, "exit")
        line = [ln for ln in err.splitlines() if "0x%x " % at[where] in ln]
        check("lean, %s run" % name, (code, out, len(line)), (7, "", 1))   # 7: droprun.c's exit
        if line:
            ret = re.search(r"returns to 0x([0-9a-f]+)\)", line[0])
            check("lean, %s: who called" % name, bool(ret) and at[name] < int(ret.group(1), 16) < at[name] + 0x20, True)
            check("lean, %s: why" % name, why in line[0], True)
        code, out, err = run(exe, name)     # no exit of the program's own: as any failure
        check("lean, %s run without the program's exit" % name, (code < 0, "rc_fail" in err, "0x%x " % at[where] in err),
              (True, True, True))

    # an override module's function with no original beside it: its own F_, which this image hasn't (so it isn't linked)
    for lines, w in (("%x wrap\n", True), ("%x wrap\n%x drop\n", False), ("%x drop\n%x wrap\n", False)):
        with open(skip + ".alone", "w") as f:
            f.write(lines.replace("%x", "%x" % at["add_one"]))
        out = os.path.join(args.out, "alone")
        r = generate(dll, out, args.jobs, ["--skip", skip + ".alone"], ok=False)
        text = "".join(open(os.path.join(out, f)).read() for f in sorted(os.listdir(out)) if f.endswith((".c", ".h")))
        st = json.load(open(os.path.join(out, "manifest.json")))["per_function"][named["add_one"]][0]
        what = "an override module's function, " + lines.split()[1] + (" and " + lines.split()[3] if not w else "")
        check(what, (r.returncode, st, "W_" + named["add_one"] in text, "F_%s(rc_ctx *c) {" % named["add_one"] in text,
                     "0x%su, F_%s}" % (named["add_one"], named["add_one"]) in text),
              (0, "wrapped" if w else "skipped", w, False, True))

    # the functions of a hot.map, and the others in files of their own
    sys.path.insert(0, os.path.join(RECOMP, "..", "..", "targets"))
    import hot
    listed = {at[n] for n in ("add_one", "calls_listed", "loop", "starts_up")}
    lists = os.path.join(args.out, "hot.map")
    cold_opt = "-O1 -foptimize-sibling-calls"
    for what, of in (("hot", dll), ("another's list", skip)):
        with open(of, "rb") as f, open(lists, "w") as g:
            g.write(hot.text([("game", hashlib.sha256(f.read()).hexdigest(), listed)]))
        gen = os.path.join(args.out, "split" if of == dll else "one")
        split_exe, m, said = generate(dll, gen, args.jobs, ["--hot", lists, "--cold-opt", cold_opt])
        opts = dict(re.findall(r"^build \S*/(part_[0-9a-f]+)\.o: cc .*\n(?:  extra.*\n)?  opt = (.*)$",
                               open(os.path.join(gen, "build.ninja")).read(), re.M))
        files = {int(f, 16): v[3] for f, v in m["per_function"].items()}
        light = {f for f, name in files.items() if opts.get(name)}
        check("%s: compiled at %s" % (what, cold_opt), (light, set(opts.values())),
              (set(files) - listed, {cold_opt}) if of == dll else (set(), set()))
        check("%s: the same C" % what, bodies(gen), a)
        check("%s: said" % what, "4 of %d functions are hot" % len(files) in said, of == dll)
        for name, want in (("calls_listed", 0x215), ("loop", 0x14), ("calls_method", 0x88)):
            check("%s: %s run" % (what, name), run(split_exe, name)[:2], (0, "0x%x" % want))

    # a cycle of calls, one worker and one function at a time and all of them at once
    cycle, cat = os.path.join(args.out, "cycle.dll"), {}
    build_pe(CYCLE, cycle, [], labels=cat)
    said = []
    for jobs, batch in ((1, 1), (1, 100), (4, 1)):
        gen = os.path.join(args.out, "cycle%d_%d" % (jobs, batch))
        r = generate(cycle, gen, jobs, ["--batch", str(batch)], ok=False)
        check("a cycle of calls, translated", r.returncode, 0)
        said.append(bodies(gen))
    check("a cycle of calls: the same C", said[1:], said[:1] * 2)
    check("a cycle of calls: the call returns", "no-return" in said[0].get(cat["calls_it"], "no-return"), False)

    # lists that can't be
    with open(skip + ".bad", "w") as f:
        f.write("%x drop\n%x\n" % (at["add_one"], at["add_one"]))
    r = generate(dll, os.path.join(args.out, "bad"), args.jobs, ["--skip", skip + ".bad"], ok=False)
    check("a function left out and overridden", (r.returncode != 0, "left out and overridden" in r.stderr), (True, True))
    r = generate(dll, os.path.join(args.out, "bad"), args.jobs, ["--skip", skip, "--module", "m"], ok=False)
    check("a list for a DLL", (r.returncode != 0, "main image only" in r.stderr), (True, True))
    print("dropcases: %d functions whole, %d with what is dead left out%s"
          % (whole["functions"], man["functions"], "".join("\n   " + x for x in bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
