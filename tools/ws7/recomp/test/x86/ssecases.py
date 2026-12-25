#!/usr/bin/env python3
"""The SSE helpers of runtime/rc_sse.h and rc32_sse.h, held to each other and to the processor.

A helper has up to three forms: the one for arm64 (NEON), the one for x86-64 (the instruction itself), and the per-lane
one, which says in C what the instruction does (-DRC_SSE_GENERIC). This compiles the form of the PC it runs on and the
per-lane one, and on x86-64 the form as a build with AVX flags has it and the instruction written out as asm, and gives
all of them the same operands. The answers have to be the same bits:

  * for every pair of a list of special values (zeros, denormals, infinities, quiet and signalling NaNs, the limits of
    the conversions, ties) in every lane, and as the two halves of one register, for the horizontal instructions;
  * for random ones (--cases for each helper): any bits, numbers of like size, and numbers with special values among
    them;
  * in every state of MXCSR a guest can set (rounding, flush to zero, denormals as zero), set as its ldmxcsr sets it;
  * for shuffles that take each lane to each place (--immediates: all 256 of each), and every immediate of the others.

What differs on purpose:

  * rcpps, rcpss, rsqrtps and rsqrtss are exact 1/x and 1/sqrt(x) in every form, and the processor's are estimates,
    Intel's and AMD's not the same ones. They are held to the estimates' error.
  * With denormals as zero, which nothing in Learn & Play sets, min and max give the denormal itself in the per-lane
    form and a zero on the processor.
  * For the Mac game on arm64, hsubps, addsubps and their doubles turn the sign of a NaN they subtract, as Rosetta 2
    does (rc_sse.h, RC_SUB_NEGATED). There those four are tried a second time so, NEON against the per-lane form.
    What they give for a NaN is held to its bits as well, as arm64 has no such instruction to ask.

Each helper the two headers define has to have its instruction here: one that is added without it fails.

Usage (from tools/ws7/recomp; the standard library alone, and a C compiler, $CC or cc):
  python3 -m test.x86.ssecases --out DIR [--cases N] [--jobs N] [--immediates] [--cflags "..."] [--only NAME,...]
"""
import argparse
import os
import platform
import re
import shlex
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RUNTIME = os.path.normpath(os.path.join(HERE, "..", "..", "runtime"))
CC = shlex.split(os.environ.get("CC") or ("clang" if sys.platform == "darwin" else "cc"))


def machine():
    """The processor the compiler makes code for (a cross compiler's runs under emulation: make check EMULATED=1)."""
    try:
        said = subprocess.run(CC + ["-dumpmachine"], capture_output=True, text=True).stdout
    except OSError:
        said = ""
    return said.split("-")[0].strip() or platform.machine()


X86 = machine() in ("x86_64", "AMD64")

# rc_<name>(a, b) is the instruction <name>, a its destination. By what its operands are, for the special values:
# floats, doubles, integers, and an integer with a count
TWO = {
    "f": "addps subps mulps divps minps maxps addss subss mulss divss minss maxss sqrtps sqrtss rcpps rcpss rsqrtps "
         "rsqrtss haddps hsubps addsubps cvtps2dq cvttps2dq cvtps2pd unpcklps unpckhps movshdup movsldup movss",
    "d": "addpd subpd mulpd divpd minpd maxpd addsd subsd mulsd divsd minsd maxsd sqrtpd sqrtsd haddpd hsubpd addsubpd "
         "cvtpd2ps cvtpd2dq cvttpd2dq unpcklpd unpckhpd movddup",
    "i": "cvtdq2ps cvtdq2pd paddb paddw paddd paddq psubb psubw psubd psubq paddsb paddsw paddusb paddusw psubsb "
         "psubsw psubusb psubusw pcmpeqb pcmpeqw pcmpeqd pcmpgtb pcmpgtw pcmpgtd pminub pmaxub pminsw pmaxsw pavgb "
         "pavgw pmullw pmulhw pmulhuw pmuludq pmaddwd psadbw packsswb packuswb packssdw phaddd phsubd phaddw phsubw "
         "pshufb punpcklbw punpckhbw punpcklwd punpckhwd punpckldq punpckhdq punpcklqdq punpckhqdq",
    "s": "psllw pslld psllq psrlw psrld psrlq psraw psrad",
}
ESTIMATES = ("rcpps", "rcpss", "rsqrtps", "rsqrtss")
# rc_<name>(a, b, immediate), and the immediates tried: of a shuffle, each lane to each place, or --immediates
LANES = (0x00, 0x1b, 0x27, 0x39, 0x4e, 0x55, 0x72, 0x8d, 0x93, 0xaa, 0xb1, 0xd8, 0xe4, 0xff)
IMM = {"shufps": LANES, "shufpd": range(4), "pshufd": LANES, "pshufhw": LANES, "pshuflw": LANES,
       "palignr": [*range(33), 255], "cmpps": range(8), "cmppd": range(8), "cmpss": range(8), "cmpsd": range(8)}
# The others: the operands, the call, the instruction in asm (%0 the result, a before it; %1 = b; %2 a general
# register, its result moved to %0), and the immediates that stand at @
BYTES = [*range(18), 255]
TO_XMM = "; movq %q2, %0"
CALLS = {
    "pslldq": ("i", "rc_pslldq(a, ((rc_v128){@, 0}))", "pslldq $@, %0", BYTES),
    "psrldq": ("i", "rc_psrldq(a, ((rc_v128){@, 0}))", "psrldq $@, %0", BYTES),
    "movmskps": ("f", "(rc_v128){rc_movmskps(b), 0}", "movmskps %1, %k2" + TO_XMM, None),
    "movmskpd": ("d", "(rc_v128){rc_movmskpd(b), 0}", "movmskpd %1, %k2" + TO_XMM, None),
    "pmovmskb": ("i", "(rc_v128){rc_pmovmskb(b), 0}", "pmovmskb %1, %k2" + TO_XMM, None),
    "pextrw": ("i", "(rc_v128){rc_pextrw(b, @), 0}", "pextrw $@, %1, %k2" + TO_XMM, range(8)),
    "pinsrw": ("i", "rc_pinsrw(a, b[0], @)", "movq %1, %q2; pinsrw $@, %k2, %0", range(8)),
    "pmaddubsw": ("i", "rc32_pmaddubsw(a, b)", "pmaddubsw %1, %0", None),
    "aesenc": ("i", "rc32_aes_round(a, b, 0, 0)", "aesenc %1, %0", None),
    "aesenclast": ("i", "rc32_aes_round(a, b, 0, 1)", "aesenclast %1, %0", None),
    "aesdec": ("i", "rc32_aes_round(a, b, 1, 0)", "aesdec %1, %0", None),
    "aesdeclast": ("i", "rc32_aes_round(a, b, 1, 1)", "aesdeclast %1, %0", None),
    "aesimc": ("i", "rc32_aesimc(b)", "aesimc %1, %0", None),
    "aeskeygenassist": ("i", "rc32_aeskeygenassist(b, @)", "aeskeygenassist $@, %1, %0", (0, 1, 0x1b, 0x80, 0xff)),
}
for _t in ("", "t"):       # cvtss2si, cvttsd2si and the rest, to a 32-bit and a 64-bit register
    for _s, _k, _n in (("ss", "f", 32), ("sd", "d", 64)):
        CALLS["cvt%s%s2si" % (_t, _s)] = (_k, "(rc_v128){(uint32_t)rc_cvt%s_f%d_i32(rc_lf%d(b)), 0}" % (_t, _n, _n),
                                          "cvt%s%s2si %%1, %%k2" % (_t, _s) + TO_XMM, None)
        CALLS["cvt%s%s2si64" % (_t, _s)] = (_k, "(rc_v128){(uint64_t)rc_cvt%s_f%d_i64(rc_lf%d(b)), 0}" % (_t, _n, _n),
                                            "cvt%s%s2si %%1, %%q2" % (_t, _s) + TO_XMM, None)
SSSE3 = {"pshufb", "palignr", "phaddd", "phsubd", "phaddw", "phsubw", "pmaddubsw"}   # what not every x86-64 has
# What the headers define that is no instruction of its own: lanes read and written, the parts of the forms, the
# scalar conversions (CALLS has them by their instructions' names) and AES's steps
PARTS = set("lf32 lf64 setf32 setf64 set32 xnanf xnand xsubf xsubd dzf rcpf rsqrtf clampi cmp_pred xdz xall "
            "cvt_f32_i32 cvt_f32_i64 cvt_f64_i32 cvt_f64_i64 vf vd v8 v16 v32 v64 vxnanf vxnand vcvtfix aes_mul "
            "aes_mix aes_round aes_subword".split())

FLOATS = """0 80000000 1 80000001 7fffff 807fffff 800000 80800000 3f800000 bf800000 3f800001 3f7fffff 3f000000 bf000000
3fc00000 bfc00000 40200000 c0200000 40400000 3eaaaaab 4b000001 cb7fffff 4effffff 4f000000 cf000000 cf000001 5effffff
5f000000 df000000 df000001 1f800000 7e800000 7e800001 7f7fffff ff7fffff 7f800000 ff800000 7fc00000 ffc00000 7fc12345
ffd54321 7f800001 ff812345 7fbfffff""".split()
DOUBLES = """0 8000000000000000 1 8000000000000001 fffffffffffff 10000000000000 8010000000000000 3ff0000000000000
bff0000000000000 3ff0000000000001 3fefffffffffffff 3fe0000000000000 bfe0000000000000 3ff8000000000000 bff8000000000000
4004000000000000 c004000000000000 4008000000000000 3fd5555555555555 41dfffffff800000 41dfffffffc00000 41dfffffffe00000
41dfffffffdfffff 41e0000000000000 c1e0000000000000 c1e0000000100000 c1e00000001fffff c1e0000000200000 43dfffffffffffff
43e0000000000000 c3e0000000000000 c3e0000000000001 47efffffe0000000 47efffffefffffff 47effffff0000000 c7f0000000000000
3810000000000000 380fffffffffffff 36a0000000000000 3690000000000000 3690000000000001 7fefffffffffffff ffefffffffffffff
7ff0000000000000 fff0000000000000 7ff8000000000000 fff8000000000000 7ff8123456789abc fffabcdef0123456 7ff0000000000001
fff0123456789abc 7ff0000020000000""".split()
INTS = """0 1 ffffffff ffff 10000 7fffffff 80000000 80000001 7fff8000 80007fff 7f7f7f7f 80808080 ff00ff 1000100 8000
ffff8000 12345678 fedcba98 4b7fffff 1000001 7fffff80 80""".split()
COUNTS = "0 1 7 8 f 10 11 1f 20 21 3f 40 41 ff 100 100000000 8000000000000000 ffffffffffffffff".split()

FN = "void %s%d(const rc_v128 *x, const rc_v128 *y, rc_v128 *r, int n)"
PLACE = """#ifdef __x86_64__
#define PLACE(a, b) do { \\
  register rc_v128 l_ __asm__("xmm1") = a, h_ __asm__("xmm9") = b; \\
  __asm__("" : "+x"(l_), "+x"(h_)); a = l_; b = h_; } while (0)
#else
#define PLACE(a, b)
#endif
"""
OPS_H = r"""typedef void (*form)(const rc_v128 *, const rc_v128 *, rc_v128 *, int);
static struct {
  const char *name, *key;
  form here, lane, vex, insn;            // this PC's form, the per-lane one, this PC's with AVX, the instruction
  char type;                             // of the operands: f, d, i, s (TWO)
  int needs, share, estimate, minmax;    // SSSE3 1, AES 2; the immediates its cases are shared by
  unsigned bad;
} ops[] = {
"""
MAIN = r"""
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "rc.h"
#include "rc_int.h"
#include "ops.h"
#define N 1024
typedef union { rc_v128 v; uint32_t d[4]; uint64_t q[2]; } V;
typedef unsigned long long ull;
static const uint64_t fs[] = {%(floats)s}, ds[] = {%(doubles)s}, is[] = {%(ints)s}, cs[] = {%(counts)s};
#define COUNT(x) (int)(sizeof(x) / sizeof(x)[0])
static uint64_t rng;
static uint64_t rnd(void) {
  rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
  return rng * 0x9e3779b97f4a7c15ull;
}
static rc_v128 a[N], b[N], h[N], g[N], v[N], p[N];
static rc_ctx ctx;
static unsigned bad;

static void line(const char *what, rc_v128 v) { printf("  %%-12s %%016llx %%016llx\n", what, (ull)v[1], (ull)v[0]); }
static void show(int op, const char *what, const char *other, rc_v128 v, uint32_t csr, int k) {
  printf("%%s: %%s (mxcsr %%04x)\n", ops[op].name, what, csr);
  line("a", a[k]); line("b", b[k]); line("form", h[k]); line(other, v);
}
// an estimate of the processor's against the exact value: 1.5 * 2^-12 of it, and what is about to be denormal is 0
static int near_(uint32_t e, uint32_t x) {
  float f = rc_f32(e), y = rc_f32(x), d = __builtin_fabsf(f - y), m = __builtin_fabsf(y);
  return e == x || (m <= 2.4e-38f && f == 0 && (e ^ x) >> 31 == 0) || (m > 0 && m < 3.4e38f && d <= m * 0.0003662f);
}
// min and max with denormals as zero: v has the zero of w's sign where w has a denormal
static int zero_for(rc_v128 v, rc_v128 w, char t) {
  V x = {v}, y = {w};
  for (int i = 0; i < 4 && t == 'f'; i++)
    if (x.d[i] != y.d[i] && (x.d[i] != (y.d[i] & 0x80000000u) || y.d[i] << 1 >> 24)) return 0;
  for (int i = 0; i < 2 && t == 'd'; i++)
    if (x.q[i] != y.q[i] && (x.q[i] != (y.q[i] & 1ull << 63) || y.q[i] << 1 >> 53)) return 0;
  return 1;
}
static void run(int op, uint32_t csr) {      // the N operands through each form
  rc_ldmxcsr(&ctx, csr);
  ops[op].here(a, b, h, N);
  ops[op].lane(a, b, g, N);
  if (ops[op].vex) ops[op].vex(a, b, v, N);
  if (ops[op].insn) ops[op].insn(a, b, p, N);
  rc_ldmxcsr(&ctx, 0x1f80);
  for (int k = 0; k < N; k++) {
    if (ops[op].vex && memcmp(&h[k], &v[k], 16)) {
      if (!ops[op].bad++) show(op, "this PC's form is another one with AVX", "with AVX", v[k], csr, k);
      bad++;
    }
    if (memcmp(&h[k], &g[k], 16) && !(ops[op].minmax && csr & 0x40 && zero_for(h[k], g[k], ops[op].type))) {
      if (!ops[op].bad++) show(op, "this PC's form is not the per-lane one", "per lane", g[k], csr, k);
      bad++;
    } else if (ops[op].insn && memcmp(&h[k], &p[k], 16)) {
      V x = {h[k]}, y = {p[k]};
      int same = ops[op].estimate;
      for (int i = 0; i < 4 && same; i++) same = near_(y.d[i], x.d[i]);
      if (same) continue;
      if (!ops[op].bad++) show(op, "not what the processor gives", "instruction", p[k], csr, k);
      bad++;
    }
  }
}

static uint64_t special(char t, int k) {     // the k-th special value of a type
  switch (t) {
    case 'f': return fs[k %% COUNT(fs)];
    case 'd': return ds[k %% COUNT(ds)];
    case 's': return cs[k %% COUNT(cs)];
    default: return is[k %% COUNT(is)];
  }
}
static uint64_t number(char t) {             // a number of moderate size; any bits for an integer
  uint64_t r = rnd();
  if (t == 'f') return (uint32_t)(r & 0x807fffff) | (uint32_t)(120 + (r >> 32) %% 16) << 23;
  if (t == 'd') return (r & 0x800fffffffffffffull) | (uint64_t)(1016 + (rnd() >> 32) %% 16) << 52;
  return r >> 32;
}
static void put(V *v, char t, int lane, uint64_t x) {
  if (t == 'd') v->q[lane] = x;
  else v->d[lane] = (uint32_t)x;
}
static const uint32_t rounding[4] = {0, 0x2000, 0x4000, 0x6000}, flush[4] = {0, 0x40, 0x8000, 0x8040};

// each pair of special values, in every state of MXCSR: in every lane at once (each lane another pair), then as the
// halves of one register
static void pairs(int op) {
  char t = ops[op].type, u = t == 's' ? 'i' : t;
  int lanes = u == 'd' ? 2 : 4, first = u == 'f' ? COUNT(fs) : u == 'd' ? COUNT(ds) : COUNT(is);
  int second = t == 's' ? COUNT(cs) : first, all = first * second;
  for (int way = 0; way < 2; way++)
    for (int at = 0; at < all; at += N) {
      for (int k = 0; k < N; k++) {
        V x = {{0, 0}}, y = {{0, 0}};
        for (int i = 0; i < lanes; i++) {
          int m = (at + k + 37 * i * (second + 1)) %% all;
          uint64_t v = special(u, m / second), w = special(t, m %% second);
          if (t == 's') {
            put(&x, u, i, v);
            if (!i) y.q[0] = w, y.q[1] = rnd();
          } else if (!way) {
            put(&x, u, i, v), put(&y, u, i, w);
          } else {
            V *z = i < lanes / 2 ? &x : &y;
            int j = i %% (lanes / 2);
            put(z, u, 2 * j, v), put(z, u, 2 * j + 1, w);
          }
        }
        a[k] = x.v; b[k] = y.v;
      }
      for (int m = 0; m < 16; m++) run(op, 0x1f80 | rounding[m >> 2] | flush[m & 3]);
    }
}
// random ones: any bits, numbers, numbers with special values among them, numbers in any state of MXCSR; the first
// three in the state a thread starts in, and in the one the game's sound thread sets (flush to zero)
static void random_ones(int op, long long cases) {
  char t = ops[op].type, u = t == 's' ? 'i' : t;
  int lanes = u == 'd' ? 2 : 4;
  for (long long n = 0; n < cases; n += N) {
    int kind = (int)(n / N %% 4);
    for (int k = 0; k < N; k++) {
      V x = {{rnd(), rnd()}}, y = {{rnd(), rnd()}};
      for (int i = 0; i < lanes && kind; i++) {
        uint64_t r = rnd();
        put(&x, u, i, kind == 2 && !(r >> 30 & 3) ? special(u, (int)(r >> 40)) : number(u));
        put(&y, u, i, kind == 2 && !(r >> 32 & 3) ? special(u, (int)(r >> 50)) : number(u));
      }
      if (t == 's' && kind) y.q[0] = rnd() %% 80;
      a[k] = x.v; b[k] = y.v;
    }
    uint64_t r = rnd();
    run(op, 0x1f80 | (kind < 3 ? flush[r & 2] : rounding[r >> 8 & 3] | flush[r >> 12 & 3]));
  }
}

// hsub and addsub of a NaN that is subtracted: as it is, or for the Mac game on arm64 with its sign turned
static void subtracted(int op) {
  char t = ops[op].type;
  int across = !strncmp(ops[op].name, "hsub", 4), d = t == 'd';
  if (!across && strncmp(ops[op].name, "addsub", 6)) return;
  uint64_t one = d ? 0x3ff0000000000000 : 0x3f800000, nan = d ? 0x7ff8000000012345 : 0x7fc12345, turned = nan;
#ifdef RC_SUB_NEGATED
  turned |= 1ull << (d ? 63 : 31);
#endif
  V x = {{0, 0}}, y = {{0, 0}}, want = {{0, 0}};
  for (int i = 0; i < (d ? 2 : 4); i++) {
    put(&x, t, i, across && i & 1 ? nan : one);
    put(&y, t, i, across && !(i & 1) ? one : nan);
    put(&want, t, i, across || !(i & 1) ? turned : nan);
  }
  a[0] = x.v; b[0] = y.v;
  ops[op].here(a, b, h, 1);
  ops[op].lane(a, b, g, 1);
  if (memcmp(&h[0], &want, 16) || memcmp(&g[0], &want, 16)) {
    if (!ops[op].bad++) show(op, "another sign of a NaN that is subtracted", "to be", want.v, 0x1f80, 0);
    bad++;
  }
}

int main(int argc, char **argv) {
  long long cases = atoll(argv[1]), total = 0;
  rng = strtoull(argv[2], 0, 0) * 0x2545f4914f6cdd1dull | 1;
  int n = 0, vex = 0, insn = 0;
  for (int k = 0; ops[k].name; k++) {
    if (argc > 3 && !strstr(argv[3], ops[k].key)) continue;
#if defined(__x86_64__)
    if (ops[k].needs == 1 && !__builtin_cpu_supports("ssse3")) continue;    // (nor would the form run)
    if (ops[k].needs == 2 && !__builtin_cpu_supports("aes")) ops[k].insn = 0;
    if (!__builtin_cpu_supports("avx")) ops[k].vex = 0;
#endif
    subtracted(k);
    pairs(k);
    random_ones(k, cases / ops[k].share);
    total += cases / ops[k].share, n++, vex += ops[k].vex != 0, insn += ops[k].insn != 0;
  }
  if (!bad) {
    printf("%%d forms, %%d of them with AVX too, %%d against the processor's instruction: the same for every pair of "
           "the special values and %%lld random operands\n", n, vex, insn, total);
    return 0;
  }
  printf("%%u operands with another answer:", bad);
  for (int k = 0; ops[k].name; k++)
    if (ops[k].bad) printf(" %%s (%%u)", ops[k].name, ops[k].bad);
  printf("\n");
  return 1;
}
"""


def helpers():
    """The names of what the two headers define: rc_<name>, rc32_<name>."""
    out = set()
    for f in ("rc_sse.h", "rc32_sse.h"):
        with open(os.path.join(RUNTIME, f)) as h:
            text = h.read()
        out |= set(re.findall(r"^\s*(?:static inline|RC_AI) [\w ]*?\brc(?:32)?_(\w+)\(", text, re.M))
        out |= set(re.findall(r"^#define rc_(\w+)\(", text, re.M))
        for line in re.findall(r"^RC_\w+\(.*", text, re.M):     # a macro's: RC_PS(rc_addps, ...), RC_X2(addps)
            for macro, name in re.findall(r"\bRC_(?!VR\b|U\b|XASM)(\w+)\((\w+)", line):
                out.add("cmp" + name if macro == "XCMP" else re.sub(r"^rc_", "", name))
    return out


def operations():
    """[(name, its instruction's, operands, the call, the instruction, what the processor has to have, its immediates)]
    """
    out = []
    for t, names in TWO.items():
        for n in names.split():
            out.append((n, n, t, "rc_%s(a, b)" % n, "%s %%1, %%0" % n, n in SSSE3, 1))
    for n, imms in IMM.items():
        t = "f" if n.endswith(("ps", "ss")) else "d" if n.endswith(("pd", "sd")) else "i"
        out += [("%s,%d" % (n, k), n, t, "rc_%s(a, b, %d)" % (n, k), "%s $%d, %%1, %%0" % (n, k), n in SSSE3,
                 len(imms)) for k in imms]
    for n, (t, call, asm, imms) in CALLS.items():
        needs = 2 if n.startswith("aes") else n in SSSE3
        out += [(n if k is None else "%s,%d" % (n, k), n, t, call.replace("@", str(k)), asm.replace("@", str(k)), needs,
                 len(imms or "1")) for k in imms or (None,)]
    return out


def write(out):
    """OUT's C: form.c, the calls (compiled as h<k>, per lane as g<k>, and on x86-64 with AVX as v<k>), insn.c, the
    instructions (p<k>), and main.c with its table of them, ops.h. On x86-64 a call has its first operand in a low
    register and its second in a high one, where turning the two round saves an assembler a byte (rc_sse.h)."""
    ops = operations()
    with open(os.path.join(out, "form.c"), "w") as f:
        f.write('#include "rc32.h"\n#include "rc32_sse.h"\n#define NAME_(p, k) p##k\n#define NAME(p, k) NAME_(p, k)\n'
                + PLACE)
        for k, (_, _, _, call, _, _, _) in enumerate(ops):
            f.write("%s {\n  for (int i = 0; i < n; i++) { rc_v128 a = x[i], b = y[i]; PLACE(a, b); r[i] = %s; }\n}\n"
                    % (FN.replace("%s%d", "NAME(FORM, %d)" % k), call))
    with open(os.path.join(out, "insn.c"), "w") as f:
        f.write('#include "rc.h"\n')
        for k, (_, _, _, _, asm, _, _) in enumerate(ops if X86 else ()):
            f.write('%s {\n  for (int i = 0; i < n; i++) { rc_v128 a = x[i]; uint64_t t = 0; __asm__ volatile("%s" : '
                    '"+x"(a), "+r"(t) : "x"(y[i])); r[i] = a; }\n}\n'
                    % (FN % ("p", k), re.sub(r"%([kq]?)([12])", lambda m: "%" + m[1] + "21"[int(m[2]) - 1], asm)))
    with open(os.path.join(out, "ops.h"), "w") as f:
        f.write("".join(FN % (form, k) + ";\n" for k in range(len(ops)) for form in "hgvp") + OPS_H)
        for k, (name, key, t, _, _, needs, share) in enumerate(ops):
            f.write("  {\"%s\", \",%s,\", h%d, g%d, %s, '%s', %d, %d, %d, %d, 0},\n"
                    % (name, key, k, k, "v%d, p%d" % (k, k) if X86 else "0, 0", t, needs, share, key in ESTIMATES,
                       key.startswith(("min", "max"))))
        f.write("  {0}};\n")
    lists = {"floats": FLOATS, "doubles": DOUBLES, "ints": INTS, "counts": COUNTS}
    with open(os.path.join(out, "main.c"), "w") as f:
        f.write(MAIN % {n: ", ".join("0x%sull" % v for v in values) for n, values in lists.items()})


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", required=True)
    ap.add_argument("--cases", type=int, default=200000, help="random operands for each helper, all its immediates'")
    ap.add_argument("--jobs", type=int, default=1, help="processes, each with random operands of its own")
    ap.add_argument("--immediates", action="store_true", help="every immediate of the shuffles")
    ap.add_argument("--cflags", default="-O2", help="how the forms are compiled")
    ap.add_argument("--only", help="helpers, by their instructions' names")
    ap.add_argument("--seed", type=int, default=1)
    args = ap.parse_args()
    if args.immediates:
        IMM.update({n: range(256) for n, k in IMM.items() if k is LANES})
    missing = helpers() - set(" ".join(TWO.values()).split()) - set(IMM) - set(CALLS) - PARTS
    if missing:
        print("ssecases: rc_sse.h or rc32_sse.h has rc_%s, and no instruction is named for it in %s"
              % (", rc_".join(sorted(missing)), os.path.basename(__file__)))
        return 1
    os.makedirs(args.out, exist_ok=True)
    write(args.out)

    def out(name):
        return os.path.join(args.out, name)
    base = CC + ["-DRC_GUEST32", "-w", "-I", RUNTIME, "-I", args.out]

    def tried(only, *flags):
        """The forms compiled with FLAGS too and compared, ONLY some helpers or all: whether one is another."""
        # (the forms as the game's C is compiled: gen_image.py)
        form = base + ["-fno-strict-aliasing", "-ffp-contract=off"] + shlex.split(args.cflags) + list(flags)
        subprocess.check_call(form + ["-c", out("form.c"), "-DFORM=h", "-o", out("h.o")])
        subprocess.check_call(form + ["-c", out("form.c"), "-DFORM=g", "-DRC_SSE_GENERIC", "-o", out("g.o")])
        objects = [out("h.o"), out("g.o"), out("insn.o")]
        if X86:
            subprocess.check_call(form + ["-c", out("form.c"), "-DFORM=v", "-mavx", "-o", out("v.o")])
            objects.append(out("v.o"))
        subprocess.check_call(base + ["-O1", "-c", out("insn.c"), "-o", out("insn.o")])
        subprocess.check_call(base + ["-O2", out("main.c")] + list(flags) + objects + ["-o", out("ssecases"), "-lm"])
        named = [",%s," % only] if only else []
        runs = [subprocess.Popen([out("ssecases"), str(args.cases), str(args.seed + k)] + named)
                for k in range(args.jobs)]
        return any([r.wait() for r in runs])
    other = tried(args.only)
    if not X86 and not args.only:
        other |= tried("hsubps,addsubps,hsubpd,addsubpd", "-DRC_SUB_NEGATED")
    return int(other)


if __name__ == "__main__":
    sys.exit(main())
