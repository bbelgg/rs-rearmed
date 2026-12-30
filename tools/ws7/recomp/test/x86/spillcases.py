#!/usr/bin/env python3
"""What a spill stores and a fill loads (xlat/spills.py), and calls translated in place (Translator32.inline_calls).

  * the analysis on small generated functions written here: which registers each spill stores, by path;
  * rc_ctx against the translation with whole spills (RC_SPILLS=whole: every register stored before every call and at
    every return, loaded after, and no call in place): both run the same cases, and at every function's entry and
    return, at the import a case ends at and at its end, every register in rc_ctx, xmm and x87 ones too, is compared.
    A function translated in place has its registers in its caller's locals: its entry and return are only matched
    by address. On the snippets below, and on the images given (or $RC32_TEST_DLLS, as difftest takes them);
  * the same two translations where host code or another function reads and changes the registers (test/x86/
    spillrun.c): imports and what they call back, a wrapped function, a continued exception, setjmp and longjmp,
    threads. C++ exceptions and __except need the CRT: win-x86/crt/tests, crt_probe -eh.

difftest, handcases and innercases compare with the real instructions, with RC_SPILLS=check.

Usage (from tools/ws7/recomp): python3 -m test.x86.spillcases [IMAGE.dll ...] --out DIR [--cases N] [--jobs N]
The snippets are skipped when clang cannot target i386 PE.
"""
import argparse
import hashlib
import itertools
import json
import os
import random
import re
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RECOMP = os.path.normpath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, RECOMP)

HEAD = ["// 0x1000: 1 instructions", "void F_1000(rc_ctx *c) {", "  FILL_DECL();"]
RET = "SPILL_RET(); return;"
# name, the body, what each spill stores, in order
TEXT = [
    ("nothing written", ["  SPILL_CALL(); F_2(c); FILL_CALL();", "  rbx = rax;", "  " + RET], ["", "rbx"]),
    ("a read is no write", ["  if (rax == rcx) goto L_1;", "  rdx = rax;", "L_1:", "  " + RET], ["rdx"]),
    ("one path writes", ["  if (zf) goto L_1;", "  rsi = 1;", "  goto L_2;", "L_1:", "  rdi = 2;", "L_2:", "  " + RET], ["rsi rdi"]),
    ("a loop writes on its way round", ["L_1:", "  SPILL_CALL(); F_2(c); FILL_CALL();", "  rcx = rcx - 1;", "  if (rcx) goto L_1;", "  " + RET],
     ["rcx", "rcx"]),
    ("a call on one path", ["  rax = 1;", "  if (rcx) { SPILL_CALL(); F_2(c); FILL_CALL(); if (RC32_RET_OTHER(1)) { return; } } else { rdx = 1; }",
                            "  " + RET], ["rax", "rax rdx"]),
    ("a call that leaves", ["  rax = 1;", "  if (rcx) { SPILL_CALL(); F_2(c); return; }", "  rbx = 1;", "  " + RET], ["rax", "rax rbx"]),
    ("a switch", ["  rax = 1;", "  switch (rcx) { case 0x1u: goto L_1; case 0x2u: goto L_2; default: rc_fail(\"jump table\", 1); }",
                  "L_1:", "  rbx = 1;", "L_2:", "  " + RET], ["rax rbx"]),
    ("a mid point", ["  rax = 1;", "  if (rc_mid_on[1]) { SPILL(); int go_ = rc_mid_call(1, c, &fl_); FILL(); switch (go_) { case 1: goto L_1; default: break; } }",
                     "  rbx = 2;", "L_1:", "  " + RET], ["rax", "rax rbx"]),
    ("a loop in a line", ["  while ((uint32_t)rcx) { rsi = (uint32_t)(rsi + 1); rcx = (uint32_t)(rcx - 1); if (!zf) break; }", "  " + RET], ["rcx rsi"]),
    ("a label nothing jumps to", ["  rbx = 1;", "  SPILL_CALL(); F_2(c); FILL_CALL();", "  goto L_2;", "L_1:", "L_2:", "  " + RET], ["rbx", "rbx"]),
    ("xmm changed in place", ["  SPILL_CALL(); F_2(c); FILL_CALL();", "  x2 &= x1;", "  if (x3[0] <= x4[0]) x5 ^= x6;", "  " + RET], ["", "x2 x5"]),
    ("xmm lanes", ["  x1[0] = x0[1];", "  SPILL_CALL(); F_2(c); FILL_CALL();", "  x0 = rc_paddd(x0, x1);", "  " + RET], ["x1", "x0"]),
    ("a comment", ["  /* rax = SPILL() */ SPILL(); I_1(c); FILL();  // 1: rbx = 1", "  " + RET], ["", ""]),
]
# what has to stop the translation: a spill where the walk does not follow
BAD = [["  while (rcx) { SPILL_CALL(); F_2(c); FILL_CALL(); }"], ["  rax = f(SPILL());"], ["  if (rcx) { SPILL();"],
       ["#define X() SPILL()"], ["  rax++;"], ["  f(&x0);"], ["  ((uint32_t *)&rbx)[0] = 1;"]]

# name, body. ecx and edx are pointers into the scratch region. The functions called are small (in place), larger, jumps
# to others, and hand-written ones that change a register a compiler's function keeps or return two levels up.
SNIPPETS = [
    ("leaf_get", "mov eax, dword ptr [ecx + 4]\n ret"),
    ("leaf_pops", "push esi\n mov esi, dword ptr [esp + 8]\n lea eax, [esi + esi*2 + 1]\n pop esi\n ret 4"),
    ("leaf_loop", "xor eax, eax\n leaf_loop_1: add eax, dword ptr [ecx + eax*4]\n and eax, 15\n dec edx\n and edx, 7\n jnz leaf_loop_1\n ret"),
    ("leaf_jump", "add ecx, 8\n jmp leaf_get"),
    ("leaf_import", "jmp dword ptr [iat_GetVersion]"),
    ("leaf_icall", "mov eax, offset leaf_get\n jmp eax"),
    ("leaf_xmm", "movups xmm1, xmmword ptr [ecx]\n paddd xmm0, xmm1\n ret"),
    ("leaf_x87", "fld dword ptr [ecx]\n fadd dword ptr [ecx + 4]\n fstp dword ptr [ecx + 8]\n ret"),
    ("leaf_changes", "mov esi, dword ptr [ecx]\n xchg ebx, edi\n inc ebp\n ret"),
    ("leaf_up2", "pop eax\n mov ebx, 0x55\n ret"),
    ("big", "push ebx\n push esi\n push edi\n mov ebx, ecx\n mov esi, edx\n xor edi, edi\n" +
     "".join(" add edi, dword ptr [ebx + %d]\n xor edi, dword ptr [esi + %d]\n" % (4 * k, 4 * k) for k in range(8)) +
     " mov eax, edi\n pop edi\n pop esi\n pop ebx\n ret"),
    ("s_leaves", "mov ebx, 7\n call leaf_get\n mov edi, eax\n push eax\n call leaf_pops\n add edi, eax\n call leaf_loop\n mov eax, edi\n ret"),
    ("s_tails", "push ebp\n mov ebp, esp\n call leaf_jump\n mov esi, eax\n call leaf_icall\n add ebx, eax\n call leaf_changes\n mov eax, esi\n leave\n ret"),
    ("s_branches", "test eax, 1\n jne s_branches_1\n mov ebx, 3\n call big\n jmp s_branches_2\n s_branches_1: call leaf_get\n mov edi, eax\n"
     " s_branches_2: call leaf_changes\n mov dword ptr [ecx + 32], ebx\n ret"),
    ("s_xmm", "movups xmm2, xmmword ptr [edx]\n call leaf_xmm\n movups xmmword ptr [edx + 16], xmm0\n paddd xmm2, xmm0\n call big\n movups xmmword ptr [edx + 32], xmm2\n ret"),
    ("s_xmm_ops", "movups xmm3, xmmword ptr [edx]\n movups xmm4, xmmword ptr [ecx]\n call big\n andps xmm3, xmm4\n call big\n pxor xmm4, xmm3\n"
     " test eax, 1\n jne s_xmm_ops_1\n orps xmm5, xmm3\n s_xmm_ops_1: call big\n ret"),
    ("s_x87", "fld1\n call leaf_x87\n fadd dword ptr [ecx + 8]\n fstp dword ptr [ecx + 12]\n ret"),
    ("s_up2", "mov edi, 1\n call leaf_up2\n mov edi, 2\n ret"),
    ("s_up2_big", "mov edi, 1\n call big\n mov ebx, eax\n call s_up2\n mov edi, 3\n ret"),
    ("s_loop", "push esi\n push ebx\n mov esi, 5\n xor ebx, ebx\n s_loop_1: call leaf_get\n add ebx, eax\n test ebx, 1\n je s_loop_2\n call big\n xor ebx, eax\n"
     " s_loop_2: dec esi\n jnz s_loop_1\n mov eax, ebx\n pop ebx\n pop esi\n ret"),
    ("s_indirect", "mov ebx, offset big\n mov esi, offset leaf_changes\n call ebx\n call esi\n mov dword ptr [edx], ebp\n ret"),
    # the pointer compared with what it mostly is (likely.map; LIKELY below): the function there, in place or called, one of
    # two, none of them; one that returns two levels up; and a pointer that is another one each time round
    ("s_likely", "mov eax, offset leaf_get\n s_likely_1: call eax\n mov edi, eax\n mov eax, offset leaf_pops\n push edi\n s_likely_2: call eax\n add edi, eax\n"
     " mov eax, offset big\n s_likely_3: call eax\n xor edi, eax\n mov eax, offset leaf_changes\n s_likely_4: call eax\n mov eax, offset leaf_loop\n"
     " s_likely_5: call eax\n add eax, edi\n ret"),
    ("s_likely_up2", "mov edi, 1\n mov eax, offset leaf_up2\n s_likely_6: call eax\n mov edi, 2\n ret"),
    ("s_likely_up2_big", "mov edi, 1\n call big\n mov ebx, eax\n mov eax, offset s_likely_up2\n s_likely_7: call eax\n mov edi, 3\n ret"),
    ("s_likely_loop", "push esi\n mov esi, 4\n s_likely_loop_1: mov eax, offset leaf_get\n test esi, 1\n je s_likely_loop_2\n mov eax, offset leaf_jump\n"
     " test esi, 2\n je s_likely_loop_2\n mov eax, offset leaf_x87\n s_likely_loop_2: call eax\n add ebx, eax\n dec esi\n jnz s_likely_loop_1\n mov eax, ebx\n pop esi\n ret"),
    ("s_over", "mov ebx, 5\n test eax, 1\n jne s_over_1\n call big\n s_over_1: call big\n ret"),
    ("check_cookie", "cmp ecx, dword ptr [cookie]\n jne check_cookie_1\n ret\n check_cookie_1: jmp big"),
    ("s_cookie", "push ecx\n mov ebx, 6\n mov ecx, dword ptr [cookie]\n test eax, 1\n je s_cookie_1\n mov ecx, dword ptr [esp]\n s_cookie_1: call check_cookie\n"
     " mov ecx, dword ptr [esp]\n call big\n pop ecx\n ret"),
    ("s_import", "mov ebx, 9\n call leaf_get\n inc edi\n call leaf_import\n ret"),
    ("iat", "iat_GetVersion: .long 0\n cookie: .long 0x1234567"),
]

LIKELY = {"s_likely_1": ["leaf_get"], "s_likely_2": ["leaf_get", "leaf_pops", "..."], "s_likely_3": ["leaf_get", "leaf_changes", "big"],
          "s_likely_4": ["leaf_get", "big", "..."], "s_likely_5": ["big", "leaf_loop"], "s_likely_6": ["leaf_up2"],
          "s_likely_7": ["s_likely_up2"], "s_likely_loop_2": ["leaf_get", "leaf_x87"]}

# --- spillrun.c: (in, out) as arguments. Every register comes from in, and goes to out at the end.
LOAD = "".join(" movups xmm%d, xmmword ptr [eax + %d]\n" % (k, 16 * k) for k in range(8)) + "".join(
    " mov %s, dword ptr [eax + %d]\n" % (r, 128 + 4 * k) for k, r in enumerate(("ecx", "edx", "ebx", "ebp", "esi", "edi", "eax")))
STORE = " push eax\n mov eax, dword ptr [esp + 12]\n" + "".join(" movups xmmword ptr [eax + %d], xmm%d\n" % (16 * k, k) for k in range(8)) + "".join(
    " mov dword ptr [eax + %d], %s\n" % (128 + 4 * k, r) for k, r in enumerate(("ecx", "edx", "ebx", "ebp", "esi", "edi"))) + \
    " pop ecx\n mov dword ptr [eax + 152], ecx\n ret"
# some registers changed since the last load, others not: a different few before each stop
SOME = " add ebx, ecx\n xor edi, 0x55\n pxor xmm2, xmm5\n"
MORE = " test edi, 1\n cmovne ebx, esi\n lea ebp, [ebp + eax*2 + 3]\n paddd xmm7, xmm0\n inc edx\n"
RUN_IMPORTS = ("msvcr100.dll", ["Look", "Back", "Raise", "_setjmp3", "longjmp"])
RUN = [
    ("small", "add esi, 7\n xor ecx, ebx\n paddd xmm1, xmm2\n ret"),
    ("called_back", "push ebx\n mov ebx, edx\n call small\n call dword ptr [iat_Look]\n mov edi, ebx\n andps xmm6, xmm3\n pop ecx\n ret"),
    ("hooked", "push edi\n call small\n mov edi, dword ptr [esp + 4]\n add ebp, 5\n orps xmm4, xmm1\n call small\n pop edx\n ret"),
    ("deep", "add ebx, 9\n inc esi\n pxor xmm3, xmm1\n call small\n push 77\n lea eax, [esp + 8]\n push eax\n mov edi, 5\n call dword ptr [iat_longjmp]\n int3"),
    # its frame's registers go on as the handler left them in the CONTEXT: ebx + 1, edi with other bits, ecx
    ("handler", "mov eax, dword ptr [esp + 12]\n inc dword ptr [eax + 0xa4]\n xor dword ptr [eax + 0x9c], 0xf0f0\n mov dword ptr [eax + 0xac], esi\n"
     " mov ebx, 1\n mov esi, 2\n pxor xmm0, xmm0\n call small\n xor eax, eax\n ret"),
    ("r_import", "mov eax, dword ptr [esp + 4]\n" + LOAD + SOME + " call dword ptr [iat_Look]\n" + MORE + " call dword ptr [iat_Look]\n call small\n"
     " call dword ptr [iat_Look]\n" + STORE),
    ("r_back", "mov eax, dword ptr [esp + 4]\n" + LOAD + SOME + " call dword ptr [iat_Back]\n" + MORE + " call dword ptr [iat_Back]\n" + STORE),
    ("r_hooked", "mov eax, dword ptr [esp + 4]\n" + LOAD + SOME + " call hooked\n" + MORE + " call small\n call hooked\n" + STORE),
    ("r_pointer", "mov eax, dword ptr [esp + 4]\n" + LOAD + SOME + " mov eax, offset hooked\n call eax\n" + MORE + " mov eax, offset small\n call eax\n" + STORE),
    ("r_raise", "mov eax, dword ptr [esp + 4]\n" + LOAD + " .byte 0x68\n .long handler\n push dword ptr fs:[0]\n mov dword ptr fs:[0], esp\n" + SOME +
     " call dword ptr [iat_Raise]\n" + MORE + " call small\n call dword ptr [iat_Raise]\n pop dword ptr fs:[0]\n lea esp, [esp + 4]\n" + STORE),
    # the buffer is 24 bytes of this frame; what longjmp brings back is what setjmp found
    ("r_setjmp", "mov eax, dword ptr [esp + 4]\n" + LOAD + " sub esp, 24\n" + SOME + " call small\n mov eax, esp\n push 0\n push eax\n"
     " call dword ptr [iat__setjmp3]\n lea esp, [esp + 8]\n cmp eax, 77\n je r_setjmp_1\n" + SOME + MORE + " mov esi, 1\n call deep\n int3\n"
     " r_setjmp_1: lea esp, [esp + 24]\n" + STORE),
]
RUN_DATA = [("iat_" + n, ".long 0") for n in RUN_IMPORTS[1]]
REC = struct.Struct("<10IQ16QQ")
ENTER, LEAVE, ENTER_HERE, LEAVE_HERE, START = 0, 1, 2, 3, 0xffffffff


def check_text():
    from xlat import spills
    bad = []
    for name, body, want in TEXT:
        out = spills.narrow(HEAD + body + ["}", ""])
        got = []
        for was, now in zip(body, out[len(HEAD):]):
            n = len(re.findall(r"SPILL\w*\(\)", spills.REMARK.sub("", was)))
            # a spill ends at its call or its return: what is stored in the n pieces before those
            for piece in re.split(r"F_2\(c\);|I_1\(c\);|rc_mid_call|return;", now.partition("  // ")[0])[:n]:
                got.append(" ".join(r for r in spills.REGS if "%s = %s" % (spills.FIELD[r], r) in piece))
        if got != want:
            bad.append("%s: stores %s, expected %s" % (name, got, want))
    for body in BAD:
        try:
            spills.narrow(HEAD + body + ["  " + RET, "}", ""])
        except ValueError:
            continue
        bad.append("not refused: %s" % body)
    print("spillcases: the analysis: %d functions, %d right%s" % (len(TEXT) + len(BAD), len(TEXT) + len(BAD) - len(bad),
                                                                  "".join("\n   " + b for b in bad)))
    return not bad


def check_calls(dll, labels):
    """What is never translated in place: leaf_get, called from s_leaves, when it is a hook point, an override, has an
    edit or a mid point, answers in a flag, or when the build says so."""
    from xlat import core, x86_32

    a, caller = labels["leaf_get"], labels["s_leaves"]

    def in_place(change=lambda tr: None):
        tr = x86_32.Translator32(dll)
        change(tr)
        text = "\n".join(tr.function(caller))
        return "in place: 0x%x," % a in text, "F_%x(c)" % a in text and a in tr.callees
    keep, calls_ok = dict(core.RELAXED), set(core.CALLS_OK)
    want = [("as it is", lambda tr: None, True), ("a hook point or an override", lambda tr: tr.keep_calls.add(a), False),
            ("a mid point", lambda tr: tr.set_inner({}, {a + 3: (0, [], "t")}), False),
            ("an edit", lambda tr: tr.edits.update({a: (0, 3, hashlib.sha256(tr.image_bytes(a, 3)).hexdigest()[:8], [(2, b"\x08")], "t")}), False),
            ("an answer in a flag", lambda tr: tr.flag_callees.add(a), False),
            ("a resume point", lambda tr: tr.resume.update({a: {a + 3}}), False),
            ("a relaxed function", lambda tr: core.RELAXED.update({a: "t"}), False),
            ("a call from a relaxed function", lambda tr: (core.RELAXED.update({caller: "t"}), core.CALLS_OK.add(caller)), False)]
    bad = []
    for name, change, place in want:
        if in_place(change) != (place, not place):
            bad.append(name)
        core.RELAXED.clear()
        core.RELAXED.update(keep)
        core.CALLS_OK.intersection_update(calls_ok)
    print("spillcases: which functions are called, not put in place: %d, %d right%s" % (
        len(want), len(want) - len(bad), "".join("\n   " + b for b in bad)))
    return not bad


def records(path):
    """The runner's records, a list for each case in turn (a DLL's are gigabytes in Python)."""
    case = None
    with open(path, "rb") as f:
        while block := f.read(REC.size * 4096):
            for e in REC.iter_unpack(block):
                if e[0] != START:
                    case.append(e)
                    continue
                if case is not None:
                    yield case
                case = [e]
    if case is not None:
        yield case


def compare_image(dll, out, cases, jobs, sample=0, only=None, extra=(), env=()):
    """(cases, records compared, functions in place, differences) of the two translations of an image. extra: more
    options of the generator's; env: of the runner's environment."""
    from test.x86 import difftest as D
    logs, runs, place = {}, {}, 0
    for side in ("whole", ""):
        d = os.path.join(out, side or "narrow")
        os.makedirs(d, exist_ok=True)
        exe, man = D.build(dll, d, jobs, "-DRC87_WATCH" if side else "", trace=True, spills=side, extra=extra)
        funcs = sorted(int(a, 16) for a, v in man["per_function"].items() if v[0] == "ok")
        if not side:
            gen = os.path.join(d, "gen-trace")
            place = sum(open(os.path.join(gen, f)).read().count("RC32_OWN_FLAGS();") for f in os.listdir(gen) if f.startswith("part_") and f.endswith(".c"))
        if only:
            funcs = only
        elif sample and sample < len(funcs):
            funcs = sorted(random.Random(1).sample(funcs, sample))
        tr = D.translator(dll, argparse.Namespace(wrappers=None))
        logs[side] = os.path.join(d, "ctx.bin")
        runner = D.Runner(exe, dll, dict(os.environ, RC32_RUNNER_CTX=logs[side], **dict(env)))
        ld = D.Loaded(tr.img, runner.imp_area, tr.import_slots())
        res = []
        for f in funcs:
            for k in range(cases):
                case = D.make_case(f, (f << 8) | k, ld, False)
                r = runner.run(case)
                if "dump" in r:
                    r["dump"] = hashlib.sha256(b"".join(r["dump"])).digest()   # (megabytes a function)
                    f_ = r["fpu"]           # an empty register's value is nobody's (xlat/x87_locals.py)
                    f_["st"] = [0.0 if f_["tag"] >> n & 1 else float("nan") if v != v else v for n, v in enumerate(f_["st"])]
                res.append((f, k, r))
                if r.get("info") == "runner crashed":      # (a new runner starts its file again)
                    raise SystemExit("spillcases: the runner crashed at %x/%d" % (f, k))
        runner.p.stdin.close()
        runner.p.wait()
        runs[side] = res
    diffs, n = [], 0
    for ra, rb, ea, eb in itertools.zip_longest(runs["whole"], runs[""], records(logs["whole"]), records(logs[""])):
        if None in (ra, rb, ea, eb):
            diffs.append("another number of cases in the logs")
            break
        (f, k, ra), (_, _, rb) = ra, rb
        where = "%x/%d" % (f, k)
        ends = "timeout" in (ra["status"], rb["status"]) or "abnormal" in (ra["status"], rb["status"])
        if ra.get("fpu", {}).get("top") == 0xff:      # an x87 stack that overflowed or ran empty (RC87_WATCH): not modelled
            ra["fpu"] = rb.get("fpu")
        if ra["status"] != rb["status"] and not ends:
            diffs.append("%s: ends with %s, with whole spills %s" % (where, rb["status"], ra["status"]))
        elif not ends and repr(ra) != repr(rb):    # (repr: a NaN is itself)
            diffs.append("%s: another end state: %s" % (where, ", ".join(
                "memory" if v == "dump" else "%s %s, with whole spills %s" % (v, rb[v], ra[v]) for v in ra if repr(ra[v]) != repr(rb.get(v)))))
        if len(ea) != len(eb) and not ends:
            diffs.append("%s: %d entries and returns, with whole spills %d" % (where, len(eb), len(ea)))
        for x, y in zip(ea, eb):
            if not x[-1]:
                y = y[:-1] + (0,)
            here = y[0] in (ENTER_HERE, LEAVE_HERE)
            n += not here
            if y[1] != x[1] or (y[0] - 2 if here else y[0]) != x[0] or (not here and x != y):
                diffs.append("%s: at %s of %x: %s, with whole spills %s" % (
                    where, {ENTER: "the entry", LEAVE: "a return"}.get(y[0], "a call in place"), y[1],
                    " ".join("%x" % v for v in y[2:11]), " ".join("%x" % v for v in x[2:11])))
                break
    return len(runs[""]), n, place, diffs


def check_run(out, jobs):
    """spillrun.c on RUN, translated both ways: what the two print has to be the same, and what each function ends with
    is checked against numbers worked out here."""
    from test.x86 import difftest as D
    from test.x86.handcases import build_pe
    os.makedirs(out, exist_ok=True)
    dll, labels = os.path.join(out, "run.dll"), {}
    build_pe(RUN, dll, RUN_DATA, RUN_IMPORTS, labels)
    a = labels["hooked"]
    wrap = os.path.join(out, "run.wrap")
    open(wrap, "w").write("%x wrap\n" % a)
    text = {}
    comp, flags, libs = D.host_cc()
    for side in ("whole", ""):
        d = os.path.join(out, side or "narrow")
        gen = os.path.join(d, "gen")
        os.makedirs(d, exist_ok=True)
        subprocess.check_call([sys.executable, "-I", os.path.join(RECOMP, "build", "gen_image_pe.py"), dll, gen, "--jobs", str(jobs),
                               "--skip", wrap, "--cflags=-w"], stdout=subprocess.DEVNULL, env=dict(os.environ, RC_SPILLS=side))
        stubs = [f for f, v in json.load(open(os.path.join(gen, "manifest.json")))["per_function"].items() if v[0] not in ("ok", "wrapped")]
        if stubs:
            print("spillcases: not translated: %s" % stubs)
            return False
        subprocess.check_call(["ninja", "-C", gen, "-j", str(jobs)], stdout=subprocess.DEVNULL)
        exe = os.path.join(d, "spillrun")
        subprocess.check_call(comp + flags + ["-O1", "-w", "-DRC_GUEST32", "-DHOOKED_F=F_%x" % a, "-DHOOKED_W=W_%x" % a, "-I", os.path.join(RECOMP, "runtime"),
                                              os.path.join(HERE, "spillrun.c")] + D.runtime_sources(d, comp, flags) +
                              [os.path.join(gen, "obj", "libgame_rc.a"), "-o", exe] + libs)
        r = subprocess.run([exe, dll] + ["%s=%x" % (n, labels[n]) for n, _ in RUN if n == "called_back" or n.startswith("r_")],
                           stdout=subprocess.PIPE, text=True)
        if r.returncode:
            print("spillcases: spillrun ends with %d (%s spills)" % (r.returncode, side or "narrow"))
            return False
        text[side] = r.stdout.splitlines()
    a, b = text["whole"], text[""]
    n = sum(s.startswith("  ") for s in a)
    where, diffs = "", []
    for x, y in zip(a, b):
        where = x if not x.startswith(" ") else where
        if x != y:
            diffs.append("%s:%s\n     with whole spills%s" % (where, y, x))
    if len(a) != len(b):
        diffs.append("%d and %d lines" % (len(a), len(b)))
    # the first r_setjmp: longjmp brings ebx, ebp, esi and edi back as they were at the setjmp
    k = a.index("r_setjmp 0")
    at, out_ = next(s for s in b[k:] if s.startswith("  _setjmp3:")).split()[1:9], next(s for s in b[k:] if s.startswith("  out:")).split()[1:]
    if [at[3], at[5], at[6], at[7], "4d"] != [out_[34], out_[35], out_[36], out_[37], out_[38]]:
        diffs.append("r_setjmp: %s after longjmp, %s at setjmp" % (out_[34:39], at))
    # and r_raise: at its second raise ebx is one more and edi has other bits, by the handler; or MORE has put esi in ebx
    k = a.index("r_raise 0")
    ends = [s.split() for s in b[k:] if s.startswith("  ")]
    raised, then = ends[0], ends[1]
    if (int(raised[7], 16) if int(raised[8], 16) & 1 else (int(raised[4], 16) + 1) & 0xffffffff) != int(then[4], 16) or int(raised[8], 16) ^ 0xf0f0 != int(then[8], 16):
        diffs.append("r_raise: %s, then %s" % (raised[1:9], then[1:9]))
    print("spillcases: imports, a wrapped function, exceptions, setjmp, threads: the same registers at %d stops: %d differences%s" % (
        n, len(diffs), "".join("\n   " + d for d in diffs[:12])))
    return not diffs and n >= 1000


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("images", nargs="*")
    ap.add_argument("--out", required=True)
    ap.add_argument("--cases", type=int, default=6)
    ap.add_argument("--sample", type=int, default=0)
    ap.add_argument("--only")
    ap.add_argument("--jobs", type=int, default=os.cpu_count())
    args = ap.parse_args()
    ok = check_text()
    images = args.images or [p for p in os.environ.get("RC32_TEST_DLLS", "").split(os.pathsep) if p and os.path.exists(p)]
    os.makedirs(args.out, exist_ok=True)
    from test.x86 import difftest as D
    todo = [(p, os.path.splitext(os.path.basename(p))[0], args.cases) for p in images]
    try:
        subprocess.check_output(["clang", "-target", "i386-pc-windows-msvc", "-c", "-x", "assembler", "/dev/null",
                                 "-o", os.devnull], stderr=subprocess.STDOUT)
    except (OSError, subprocess.CalledProcessError) as e:
        print("spillcases: clang cannot target i386 PE (%s); the snippets are skipped" % e)
    else:
        from test.x86.handcases import build_pe
        dll = os.path.join(args.out, "spill.dll")
        labels = {}
        build_pe(SNIPPETS[:-1], dll, SNIPPETS[-1:], ("kernel32.dll", ["GetVersion"]), labels)
        ok = check_calls(dll, labels) and ok
        ok = check_run(os.path.join(args.out, "run"), args.jobs) and ok
        todo.insert(0, (dll, "snippets", 4 * args.cases))
        likely = os.path.join(args.out, "likely.map")
        with open(likely, "w") as f:
            f.write("# made up\n" + "".join("0x%x %s\n" % (labels[s] + 2, " ".join("0x%x" % labels[t] if t in labels else t for t in ts))  # behind `call eax`
                                            for s, ts in LIKELY.items()))
    for path, name, cases in todo:
        D.POINTER_REGS = (1, 2) if name == "snippets" else ()
        n, recs, place, diffs = compare_image(path, os.path.join(args.out, name), cases, args.jobs, args.sample,
                                              [int(a, 16) for a in args.only.split(",")] if args.only else None,
                                              ("--likely", likely) if name == "snippets" else ())
        print("spillcases: %s: %d cases, rc_ctx the same at %d entries and returns, %d calls in place: %d differences%s" % (
            name, n, recs, place, len(diffs), "".join("\n   " + d for d in diffs[:20])))
        ok = ok and not diffs and recs > 0
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
