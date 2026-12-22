// What rc_ctx holds where host code or another function reads or changes it, on hand-written code (test/x86/
// spillcases.py translates it twice, with whole spills and as it ships, and compares what this prints): at an import
// and in a guest function it calls back, around a wrapped function (as a hook point's hooks see it), at an exception
// whose handler changes registers and continues, across setjmp and longjmp, and with several threads at once.
//
// usage: spillrun IMAGE called_back=ADDR NAME=ADDR...   (-DHOOKED_F=F_<addr> -DHOOKED_W=W_<addr>: the wrapped one)
// Each NAME is a function (uint32_t in[40], uint32_t out[40]): every register loaded from in, something that leaves the
// function, every register stored to out. Prints, for each, the registers at every stop on the way, and out.
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"

enum { ROUNDS = 40, THREADS = 6 };
typedef struct { char *text; size_t n, room; } record;
static __thread record rec;
static uint32_t called_back;

static void say(const char *fmt, ...) {
  va_list ap;
  if (rec.room - rec.n < 4096) rec.text = realloc(rec.text, rec.room = rec.room * 2 + 65536);
  va_start(ap, fmt);
  rec.n += (size_t)vsnprintf(rec.text + rec.n, rec.room - rec.n, fmt, ap);
  va_end(ap);
}
// Every register; esp, and an address of the stack in eax, as the distance from the stack's top, which is another in each
// thread
static void regs(rc_ctx *c, const char *where) {
  uint32_t top;
  memcpy(&top, RC32_H(c->fs + RC32_TEB_STACKBASE), 4);
  say("  %s:", where);
  for (int k = 0; k < 8; k++) {
    if ((k == 0 || k == 4) && top - (uint32_t)c->r[k] < 0x200) say(" top-%llx", (unsigned long long)(top - c->r[k]));
    else say(" %llx", (unsigned long long)c->r[k]);
  }
  for (int k = 0; k < 8; k++) say(" %llx.%llx", (unsigned long long)c->x[k][0], (unsigned long long)c->x[k][1]);
  say("\n");
}
static void change(rc_ctx *c, uint32_t by) {  // every register but esp
  for (uint32_t k = 0; k < 8; k++) {
    if (k != 4) c->r[k] = (uint32_t)c->r[k] * 5 + by + k;
    c->x[k][0] = c->x[k][0] * 3 + by;
    c->x[k][1] ^= (uint64_t)by << (k + 8);
  }
}

// The wrapped function: what a hook point's F_ does with its hooks
void HOOKED_W(rc_ctx *c);
void HOOKED_F(rc_ctx *c) {
  regs(c, "before");
  change(c, 0x100);
  sched_yield();
  HOOKED_W(c);
  regs(c, "after");
  change(c, 0x200);
}

static uint32_t arg(rc_ctx *c, int k) {
  uint32_t v;
  memcpy(&v, RC32_H(c->r[4] + 4 * (uint32_t)k), 4);
  return v;
}
void rc32_import_call(rc_ctx *c, int k) {
  const char *n = strchr(rc32_imports[k].name, '!') + 1;
  regs(c, n);
  sched_yield();
  if (!strcmp(n, "Look")) {  // void __stdcall (void), and no convention kept
    change(c, 1);
  } else if (!strcmp(n, "Back")) {  // calls the guest, which changes registers of its own accord
    rc32_call(c, called_back, 0, 0, (uint32_t)c->r[1], (uint32_t)c->r[2], 0);
    regs(c, "called back");
  } else if (!strcmp(n, "Raise")) {
    rc32_raise(c, 0x1234, 0, 0, 0);
  } else if (!strcmp(n, "_setjmp3")) {  // cdecl (buf, 0): ebp ebx edi esi esp, the return address
    uint32_t b[6] = {(uint32_t)c->r[5], (uint32_t)c->r[3], (uint32_t)c->r[7], (uint32_t)c->r[6], (uint32_t)c->r[4], c->ret_to};
    memcpy(RC32_H(arg(c, 0)), b, sizeof b);
    c->r[0] = 0;
  } else if (!strcmp(n, "longjmp")) {
    uint32_t b[6], v = arg(c, 1);
    memcpy(b, RC32_H(arg(c, 0)), sizeof b);
    c->r[5] = b[0], c->r[3] = b[1], c->r[7] = b[2], c->r[6] = b[3], c->r[4] = b[4];
    c->r[0] = v;
    rc32_icall(c, b[5]);  // the return address in the middle of a function: a resume point
  } else {
    fprintf(stderr, "spillrun: import %s\n", n);
    exit(2);
  }
}
uint64_t rc32_rdtsc(void) { return 0; }

static int nfuncs;
static struct { const char *name; uint32_t addr; } func[64];

static void *run(void *p) {
  uint32_t seed = (uint32_t)(uintptr_t)p;
  rc_ctx *c = rc32_thread_ctx();
  uint32_t in = (uint32_t)(c->r[4] - 0x4000) & ~15u, out = in + 0x200;  // well below what the calls use
  for (int i = 0; i < ROUNDS * nfuncs; i++) {
    uint32_t *w = RC32_H(in), x = seed + (uint32_t)i;
    for (int k = 0; k < 40; k++) w[k] = x = x * 1664525u + 1013904223u;
    memset(RC32_H(out), 0, 160);
    memset(c->x, 0, sizeof c->x);
    for (int k = 0; k < 8; k++)
      if (k != 4) c->r[k] = 0;
    say("%s %d\n", func[i % nfuncs].name, i / nfuncs);
    rc32_call(c, func[i % nfuncs].addr, (uint32_t[]){in, out}, 2, 0, 0, 0);
    say("  out:");
    for (int k = 0; k < 40; k++) say(" %x", ((uint32_t *)RC32_H(out))[k]);
    say("\n");
  }
  record *r = malloc(sizeof *r);
  *r = rec;
  return r;
}

int main(int argc, char **argv) {
  if (argc < 4 || rc32_mem_init() || rc32_image_load(argv[1])) return 1;
  for (int i = 2; i < argc; i++) {
    char *eq = strchr(argv[i], '=');
    if (!eq || nfuncs == 64) return 1;
    *eq = 0;
    uint32_t a = (uint32_t)strtoul(eq + 1, 0, 16);
    if (!strcmp(argv[i], "called_back")) called_back = a;
    else func[nfuncs].name = argv[i], func[nfuncs++].addr = a;
  }
  pthread_t t[THREADS];
  record *r[THREADS + 1];
  r[THREADS] = run((void *)1);  // alone, then all at once: each the same
  for (int k = 0; k < THREADS; k++)
    if (pthread_create(&t[k], 0, run, (void *)1)) return 1;
  for (int k = 0; k < THREADS; k++) pthread_join(t[k], (void **)&r[k]);
  int bad = 0;
  const char *one = r[THREADS]->text;
  for (int k = 0; k < THREADS; k++) {
    if (!strcmp(r[k]->text, one)) continue;
    size_t at = 0;  // the line that differs
    for (size_t i = 0; r[k]->text[i] && r[k]->text[i] == one[i]; i++)
      if (one[i] == '\n') at = i + 1;
    if (!bad++) fprintf(stderr, "thread %d: %.*s\nalone:%.*s\n", k, (int)strcspn(r[k]->text + at, "\n"), r[k]->text + at, (int)strcspn(one + at, "\n"), one + at);
  }
  fputs(one, stdout);
  if (bad) fprintf(stderr, "spillrun: %d of %d threads have other registers than one alone\n", bad, THREADS);
  return bad ? 1 : 0;
}
