// The recompiler's 64-bit runtime on arm64 Linux (tools/ws7/recomp/runtime: what the Mac game's translation runs on
// there), with no game: functions of the test's own stand in for translated ones, at made-up guest addresses. Native
// code calling them through trampolines, and they calling native code through the untyped bridge; setjmp and longjmp
// as the generated code makes them, over native frames, and a native longjmp over guest calls; each thread's FPCR,
// id and native stack; a guest printf's arguments as glibc's va_list (AAPCS64), from registers and from an x86-64
// va_list; native code calling a guest variadic function; and a call on the big native stack, on the main thread.
// `make -C linux check` runs it on arm64 (under qemu-user too). Given the Mac image (rt64_test IMAGE), it also binds
// the image as rc_image.c does on Linux and holds it to the x86-64 build's import report.
#include <dlfcn.h>
#include <pthread.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "rc.h"
#include "rc_call.h"
#include "rc_int.h"
#include "rc_rt.h"

void rcapp_on_big_stack(void (*fn)(void *), void *arg);  // tools/ws7/recomp/app/seam_platform.c
uint64_t rcapp_gcall(uint64_t vmaddr, int nargs, const uint64_t *args);

static int g_failed, g_checks;
#define CHECK(cond, ...)                          \
  do {                                            \
    g_checks++;                                   \
    if (!(cond)) {                                \
      g_failed++;                                 \
      printf("FAILED %s:%d: ", __FILE__, __LINE__); \
      printf(__VA_ARGS__);                        \
      printf("\n");                               \
    }                                             \
  } while (0)

// The guest's image: rc_in_image is true inside it, and guest address A is at its start + A (rc_slide).
static uint8_t g_image[0x1000] __attribute__((aligned(16)));
#define G(a) ((uint64_t)(uintptr_t)g_image + (a))

static double d_of(uint64_t b) {
  double d;
  memcpy(&d, &b, 8);
  return d;
}
static uint64_t bits_of(double d) {
  uint64_t b;
  memcpy(&b, &d, 8);
  return b;
}

// --- the guest's functions, as translated code is: the context, the return address at rsp, popped by the callee ---

// long add(long a, long b, double d): rdi + rsi + (long)xmm0
static void g_add(rc_ctx *c) {
  c->r[0] = c->r[7] + c->r[6] + (uint64_t)(long)d_of(c->x[0][0]);
  c->r[4] += 8;
}
// the host's FPCR, its rounding and flush-to-zero bits: what the thread's guest code runs with
static void g_fpcr(rc_ctx *c) {
  uint64_t f;
  __asm__ volatile("mrs %0, fpcr" : "=r"(f));
  c->r[0] = f & ((3ull << 22) | (1ull << 24));
  c->r[4] += 8;
}
// a thread's start routine: what the runtime and the FPCR say of the new thread
static uint64_t seen_tid, seen_fpcr, seen_nlo, seen_nhi, seen_gettid;
static void g_thread(rc_ctx *c) {
  rc_thread *t = rc_thread_self();
  seen_tid = t->tid, seen_nlo = t->nstack_lo, seen_nhi = t->nstack_hi, seen_gettid = (uint64_t)gettid();
  uint64_t f;
  __asm__ volatile("mrs %0, fpcr" : "=r"(f));
  seen_fpcr = f & ((3ull << 22) | (1ull << 24));
  c->r[0] = 7;
  c->r[4] += 8;
}
// long sum(const char *fmt, ...), "%d" an int and "%f" a double: each argument weighed by its place, so that one
// taken out of order shows
static void g_vsum(rc_ctx *c) {
  rc_args a;
  rc_args_init(&a, c);
  a.sp = c->r[4] + 8;
  const char *fmt = (const char *)(uintptr_t)rc_arg_i(&a);
  double tot = 0;
  int k = 1;
  for (const char *p = fmt; *p; p++)
    if (*p == '%') tot += k++ * (p[1] == 'd' ? (double)(int)rc_arg_i(&a) : d_of(rc_arg_f(&a)));
  c->r[0] = (uint64_t)(long)(tot * 10);
  c->r[4] += 8;
}

// setjmp in a guest function as xlat/calls_special.py emits it, then a native call that calls back into guest code,
// which longjmps out over the native frames (as a guest error handler called from a native qsort would)
static uint64_t g_jbuf[19];
static long native_calls_back(long (*cb)(long)) {
  volatile long pad = 1;
  return cb(5) + pad;
}
static void g_jump_out(rc_ctx *c) { rc_longjmp(c, (uint64_t)(uintptr_t)g_jbuf, 77); }
static void g_setjmp(rc_ctx *c) {
  uint64_t *volatile j = rc_jmp_enter(c, (uint64_t)(uintptr_t)g_jbuf);
  if (_setjmp(*(jmp_buf *)j)) {
    c->r[0] = (uint32_t)j[RC_JMP_VAL];
  } else {
    c->r[4] -= 8;  // the native call's return address
    *(uint64_t *)(uintptr_t)c->r[4] = 0x5e7;
    c->r[7] = (uint64_t)(uintptr_t)rc_tramp_get(G(0x600));
    rc_native_generic(c, (uint64_t)(uintptr_t)native_calls_back, 8);
    c->r[4] += 8;
    c->r[0] = 99;  // not reached: the callback jumps
  }
  c->r[4] += 8;
}

// a native call that longjmps out of guest code, back to the native code that called it
static jmp_buf host_jb;
static void native_jumper(void) { longjmp(host_jb, 1); }
static void g_calls_jumper(rc_ctx *c) {
  c->r[4] -= 8;
  *(uint64_t *)(uintptr_t)c->r[4] = 0x5e7;
  rc_native_generic(c, (uint64_t)(uintptr_t)native_jumper, 8);
  c->r[4] += 16;  // not reached
}

typedef struct {
  uint64_t vmaddr;
  rc_fn fn;
} rc_entry;
const rc_entry rc_table[] = {{0x100, g_add}, {0x200, g_fpcr}, {0x300, g_thread}, {0x400, g_vsum},
                             {0x500, g_setjmp}, {0x600, g_jump_out}, {0x700, g_calls_jumper}};
const int rc_table_len = sizeof rc_table / sizeof rc_table[0];

// --- native callees -------------------------------------------------------------------------------------------------
static long native8(long a, long b, long c, long d, long e, long f, long g, long h) {
  return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h;
}
static double nativef(double a, long b, double c) { return a * (double)b + c; }

// --- the checks -----------------------------------------------------------------------------------------------------
static void calls_each_way(void) {
  long (*add)(long, long, double) = rc_tramp_get(G(0x100));
  CHECK(add(40, 1, 1.9) == 42, "native -> guest through a trampoline: add(40, 1, 1.9) = %ld", add(40, 1, 1.9));

  rc_ctx *c = rc_thread_ctx();
  uint64_t rsp0 = c->r[4];
  uint64_t stk[3] = {0x5e7 /* the return address */, 7, 8};
  c->r[4] = (uint64_t)(uintptr_t)stk;
  c->r[7] = 1, c->r[6] = 2, c->r[2] = 3, c->r[1] = 4, c->r[8] = 5, c->r[9] = 6;
  rc_native_generic(c, (uint64_t)(uintptr_t)native8, 8);
  CHECK(c->r[0] == (uint64_t)native8(1, 2, 3, 4, 5, 6, 7, 8), "guest -> native, 6 integers in registers and 2 on the stack");
  c->x[0][0] = bits_of(1.5), c->x[1][0] = bits_of(0.25), c->r[7] = 4;
  rc_native_generic(c, (uint64_t)(uintptr_t)nativef, 8);
  CHECK(d_of(c->x[0][0]) == 6.25, "guest -> native, doubles: %g", d_of(c->x[0][0]));
  // a trampoline the game gave away and got back, called as a pointer: the guest function itself
  c->r[7] = 2, c->r[6] = 3, c->x[0][0] = bits_of(4.0);
  rc_icall_native(c, (uint64_t)(uintptr_t)add);
  CHECK(c->r[0] == 9 && c->r[4] == (uint64_t)(uintptr_t)stk + 8, "a trampoline called from guest code: %llu",
        (unsigned long long)c->r[0]);
  c->r[4] = rsp0;
}

static void jumps(void) {
  rc_ctx *c = rc_thread_ctx();
  rc_thread *t = rc_thread_self();
  uint64_t rsp0 = c->r[4];
  uint64_t r = rc_call_guest(G(0x500), NULL, 0, NULL, 0, NULL);
  CHECK(r == 77 && t->ncg == 0 && c->r[4] == rsp0,
        "a guest longjmp over native frames to a guest setjmp: %llu, %u calls open (jmp_buf %zu bytes, the value at word %d)",
        (unsigned long long)r, t->ncg, sizeof(jmp_buf), RC_JMP_VAL);
}

// A native longjmp over a guest call leaves its record and the guest's context as they were at the native call; the
// next call from native code puts them back. On the main thread's stack, and on the big stack (rcapp_on_big_stack).
static int native_longjmp_case(void) {
  static rc_ctx *c;
  static rc_thread *t;
  static uint64_t rsp0;
  c = rc_thread_ctx(), t = rc_thread_self(), rsp0 = c->r[4];
  if (!setjmp(host_jb)) rc_call_guest(G(0x700), NULL, 0, NULL, 0, NULL);
  int left = t->ncg == 1 && c->r[4] != rsp0;
  uint64_t args[2] = {20, 22};
  uint64_t r = rc_call_guest(G(0x100), args, 2, NULL, 0, NULL);
  return left && r == 42 && t->ncg == 0 && c->r[4] == rsp0;
}

static __attribute__((noinline)) uint64_t deep(int n) {
  volatile uint8_t pad[65536];
  pad[0] = (uint8_t)n, pad[65535] = 1;
  return n ? deep(n - 1) + pad[65535] : 0;
}
static struct {
  int in_range, deep_ok, gcall_ok, longjmp_ok;
} big;
static void on_big(void *arg) {
  (void)arg;
  rc_thread *t = rc_thread_self();
  uint64_t fp = (uint64_t)(uintptr_t)__builtin_frame_address(0);
  big.in_range = fp >= t->nstack_lo && fp < t->nstack_hi;
  big.deep_ok = deep(512) == 512;  // 32 MB of frames: more than Linux's main thread has, often 8 MB
  uint64_t args[2] = {1, 2};
  big.gcall_ok = rcapp_gcall(0x100, 2, args) == 3;
  big.longjmp_ok = native_longjmp_case();
}

static void threads_and_stacks(void) {
  rc_ctx *c = rc_thread_ctx();
  rc_ldmxcsr(c, 0x1f80 | (3u << 13) | (1u << 15));  // a guest's ldmxcsr: toward zero, flush to zero
  uint64_t f = rc_call_guest(G(0x200), NULL, 0, NULL, 0, NULL);
  CHECK(f == ((3ull << 22) | (1ull << 24)), "this thread's FPCR after the guest's ldmxcsr: 0x%llx", (unsigned long long)f);
  pthread_t th;
  pthread_create(&th, NULL, (void *(*)(void *))rc_tramp_get(G(0x300)), NULL);
  pthread_join(th, NULL);
  rc_ldmxcsr(c, 0x1f80);
  CHECK(seen_fpcr == 0, "a new thread's FPCR at its first guest call: 0x%llx (the default, not its maker's)",
        (unsigned long long)seen_fpcr);
  CHECK(seen_tid == seen_gettid && seen_tid != (uint64_t)getpid(), "a new thread's id: %llu", (unsigned long long)seen_tid);
  CHECK(seen_nhi > seen_nlo && seen_nhi - seen_nlo >= 65536, "a new thread's native stack: 0x%llx..0x%llx",
        (unsigned long long)seen_nlo, (unsigned long long)seen_nhi);
  rc_thread *t = rc_thread_self();
  uint64_t fp = (uint64_t)(uintptr_t)__builtin_frame_address(0), lo = t->nstack_lo, hi = t->nstack_hi;
  CHECK(fp >= lo && fp < hi, "the main thread's frame in its native stack");
  CHECK(native_longjmp_case(), "a native longjmp over a guest call, on the main thread's stack");
  rcapp_on_big_stack(on_big, NULL);
  CHECK(big.in_range && big.deep_ok && big.gcall_ok, "the main thread on the big stack: its frames in the native stack %d, "
        "32 MB of them %d, a guest call %d", big.in_range, big.deep_ok, big.gcall_ok);
  CHECK(big.longjmp_ok, "a native longjmp over a guest call, on the big stack");
  CHECK(t->nstack_lo == lo && t->nstack_hi == hi, "the main thread's native stack once off the big one");
}

// glibc's functions by their names, as the thunks reference them: not the compiler's own vsnprintf, which it may turn
// into another call (gcc with _FORTIFY_SOURCE: __vsnprintf_chk, with a va_list it copies by its type)
extern char ref_vsnprintf __asm__("vsnprintf"), ref_vsscanf __asm__("vsscanf");

static void variadic(void) {
  rc_ctx *c = rc_thread_ctx();
  uint64_t rsp0 = c->r[4];
  int (*vsn)(char *, size_t, const char *, void *) = (int (*)(char *, size_t, const char *, void *))(void *)&ref_vsnprintf;
  char out[256];

  // a guest's printf: the format in rdi, 5 integers, 8 doubles in xmm0-7, and on the stack 2 more doubles, an
  // integer and an x87 long double (class MEMORY: 16-aligned)
  {
    uint64_t gstk[8] __attribute__((aligned(16))) = {0x5e7};
    gstk[1] = bits_of(9.5), gstk[2] = bits_of(10.25), gstk[3] = 11;
    uint64_t mant = 0xa000000000000000ull;  // x87 2.5: 1.25 * 2^1
    uint16_t se = 16384;
    memcpy(&gstk[4], &mant, 8), memcpy(&gstk[5], &se, 2);
    const char *fmt = "%d %s %ld %c %u|%.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f|%.2f %.2f %d %.1Lf";
    c->r[4] = (uint64_t)(uintptr_t)gstk;
    c->r[7] = (uint64_t)(uintptr_t)fmt, c->r[6] = (uint64_t)-3, c->r[2] = (uint64_t)(uintptr_t)"str";
    c->r[1] = 1234567890123ull, c->r[8] = 'x', c->r[9] = 4000000000u;
    for (int i = 0; i < 8; i++) c->x[i][0] = bits_of(i + 0.5);
    rc_args ar;
    rc_args_init(&ar, c);
    ar.sp = c->r[4] + 8;
    (void)rc_arg_i(&ar);  // the format
    uint64_t slots[rc_va_max(fmt)];
    void *va = rc_va_from_regs(&ar, fmt, RC_VA_PRINTF, slots);
    vsn(out, sizeof out, fmt, va);
    const char *want = "-3 str 1234567890123 x 4000000000|0.5 1.5 2.5 3.5 4.5 5.5 6.5 7.5|9.50 10.25 11 2.5";
    CHECK(!strcmp(out, want), "a guest's printf to glibc's vsnprintf: \"%s\"", out);
  }
  // a guest's x86-64 va_list (vprintf): one integer register used, the other five, the last two SSE registers, then
  // the stack for both kinds
  {
    uint8_t save[176] = {0};  // the register save area: rdi..r9, then xmm0..7, 16 bytes each
    uint64_t gp[6] = {0, 5, (uint64_t)(uintptr_t)"va", 6, 7, 8}, over[3] = {9, bits_of(3.75), 10};
    uint64_t x6 = bits_of(1.25), x7 = bits_of(2.5);
    memcpy(save, gp, sizeof gp), memcpy(save + 48 + 16 * 6, &x6, 8), memcpy(save + 48 + 16 * 7, &x7, 8);
    struct { uint32_t gp, fp; const void *overflow, *reg_save; } xva = {8, 48 + 16 * 6, over, save};
    const char *fmt = "%d %s %d %d %d %.2f %.1f %d %.2f %d";
    uint64_t slots[rc_va_max(fmt)];
    void *va = rc_va_from_x86(&xva, fmt, RC_VA_PRINTF, slots);
    vsn(out, sizeof out, fmt, va);
    CHECK(!strcmp(out, "5 va 6 7 8 1.25 2.5 9 3.75 10"), "a guest's x86-64 va_list to glibc's vsnprintf: \"%s\"", out);
  }
  // a guest's sscanf: its pointers, to glibc's vsscanf
  {
    int i = 0;
    double d = 0;
    char s[16] = "";
    uint64_t gstk[2] = {0x5e7};
    const char *fmt = "%d %lf %15s";
    c->r[4] = (uint64_t)(uintptr_t)gstk;
    c->r[7] = (uint64_t)(uintptr_t)"-12 6.5 word", c->r[6] = (uint64_t)(uintptr_t)fmt;
    c->r[2] = (uint64_t)(uintptr_t)&i, c->r[1] = (uint64_t)(uintptr_t)&d, c->r[8] = (uint64_t)(uintptr_t)s;
    rc_args ar;
    rc_args_init(&ar, c);
    ar.sp = c->r[4] + 8;
    (void)rc_arg_i(&ar), (void)rc_arg_i(&ar);
    uint64_t slots[rc_va_max(fmt)];
    void *va = rc_va_from_regs(&ar, fmt, RC_VA_SCANF, slots);
    int (*vss)(const char *, const char *, void *) = (int (*)(const char *, const char *, void *))(void *)&ref_vsscanf;
    int n = vss("-12 6.5 word", fmt, va);
    CHECK(n == 3 && i == -12 && d == 6.5 && !strcmp(s, "word"), "a guest's sscanf to glibc's vsscanf: %d, %d %g %s", n, i, d, s);
  }
  c->r[4] = rsp0;

  // native code calling a guest variadic function (RC_TR_VA, the format its argument 0): 10 integers and 10 doubles,
  // past the registers of each kind, so that the stack has some of both, in their order
  long (*vsum)(const char *, ...) = rc_tramp_get_ex(G(0x400), RC_TR_VA_FMT(0));
  long v = vsum("%d %f %d %f %d %f %d %f %d %f %d %f %d %f %d %f %d %f %d %f", 1, 1.5, 2, 2.5, 3, 3.5, 4, 4.5, 5, 5.5, 6,
                6.5, 7, 7.5, 8, 8.5, 9, 9.5, 10, 10.5);
  double want = 0;
  for (int k = 1; k <= 10; k++) want += (2 * k - 1) * (double)k + 2 * k * (k + 0.5);
  CHECK(v == (long)(want * 10), "native code calling a guest variadic function: %ld, not %ld", v, (long)(want * 10));
}

// --- the Mac image, bound as rc_image.c binds it on Linux ----------------------------------------------------------
// What the program's import table answers each (library, symbol) with: here an address of the test's own per pair.
#define MAX_PAIRS 1024
static struct {
  const char *dylib, *name;
  int lazy;
} pairs[MAX_PAIRS];
static int npairs, n_null_dylib, n_dollar;
static uint8_t answers[MAX_PAIRS];

void *rc_image_bind(const char *dylib, const char *name, int lazy) {
  int i = 0;
  while (i < npairs && !(!strcmp(pairs[i].name, name) && (pairs[i].dylib == dylib || (pairs[i].dylib && dylib &&
                                                                                  !strcmp(pairs[i].dylib, dylib)))))
    i++;
  if (i == npairs) {
    if (npairs == MAX_PAIRS) return NULL;
    pairs[npairs].dylib = dylib, pairs[npairs].name = strdup(name), npairs++;
    n_null_dylib += !dylib;
    n_dollar += strchr(name, '$') != NULL;
  }
  pairs[i].lazy |= lazy;
  return &answers[i];
}
static uint64_t answer_of(const char *name) {
  for (int i = 0; i < npairs; i++)
    if (!strcmp(pairs[i].name, name)) return (uint64_t)(uintptr_t)&answers[i];
  return 0;
}

static void image(const char *path) {
  if (rc_image_load(path)) {
    CHECK(0, "the image at %s: not loaded", path);
    return;
  }
  int called = 0;
  for (int i = 0; i < npairs; i++) called += pairs[i].lazy;
  const uint64_t *inits;
  int ninit = rc_image_inits(&inits);
  // the x86-64 build's report of the same image (linux/src/imports.c): "imports: 681 (597 called)", every one by a
  // library the image names; and its 3487 initializers
  CHECK(rc_slide == 0, "the image at its own address: slide 0x%llx", (unsigned long long)rc_slide);
  CHECK(npairs == 681 && called == 597, "the image's imports: %d (%d called), as the x86-64 build's 681 (597 called)",
        npairs, called);
  CHECK(n_null_dylib == 0 && n_dollar > 0, "each import with its library (%d without) and its Mach-O name (%d with a $)",
        n_null_dylib, n_dollar);
  CHECK(ninit == 3487, "the image's initializers: %d", ninit);
  // the lazy pointers hold the answers, the operators new and delete's too, which a weak bind leaves as they are
  int bound = 0, other = 0;
  uint64_t lo = (uint64_t)(uintptr_t)answers, hi = lo + sizeof answers;
  for (int k = 0; k < RC_LA_MAX; k++)
    if (rc_la_bound[k] != ~0ull) (rc_la_bound[k] >= lo && rc_la_bound[k] < hi) ? bound++ : other++;
  int ops = 0;
  const char *op[] = {"__Znwm", "__ZdlPv", "__Znam", "__ZdaPv"};
  for (int i = 0; i < 4; i++)
    for (int k = 0; k < RC_LA_MAX; k++)
      if (answer_of(op[i]) && rc_la_bound[k] == answer_of(op[i])) {
        ops++;
        break;
      }
  CHECK(bound > 0 && other == 0 && ops == 4, "the lazy pointers: %d answered, %d otherwise; the operators new and delete "
        "%d of 4", bound, other, ops);
  printf("the Mac image bound as on Linux: %d imports (%d called), %d initializers, at its own address\n", npairs, called,
         ninit);
}

// tools/ws7/recomp/app/seam_platform.c's calls into the shell, which its big stack doesn't make
void rsp_config_global(void) { abort(); }
void rsp_log(void) { abort(); }
void rsp_path_copy_root(void) { abort(); }
void rsp_path_root(void) { abort(); }

int main(int argc, char **argv) {
  rc_slide = (uint64_t)(uintptr_t)g_image;
  rc_img_lo = (uint64_t)(uintptr_t)g_image, rc_img_hi = rc_img_lo + sizeof g_image;
  calls_each_way();
  jumps();
  threads_and_stacks();
  variadic();
  if (argc > 1) image(argv[1]);
  if (g_failed) {
    printf("the 64-bit runtime on arm64 Linux: %d of %d checks failed\n", g_failed, g_checks);
    return 1;
  }
  printf("the 64-bit runtime on arm64 Linux: calls each way, setjmp and longjmp, threads, the big stack, variadic "
         "calls: all %d checks passed\n", g_checks);
  return 0;
}
