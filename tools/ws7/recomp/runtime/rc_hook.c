// Hook points (rc_hook.h).
#include "rc_hook.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc_rt.h"
#include "rc_who.h"

// Generated (table.c), which overrides these; a build without the image (app/build.sh --stub) has none.
__attribute__((weak)) const uint64_t rc_hook_points[1] = {0};
__attribute__((weak)) const int rc_hook_npoints = 0;
// Generated per target (tools/targets/targets.py gen: rc_target.c), which overrides these.
__attribute__((weak)) const rc_hook_name rc_target_hooks[1] = {{0, 0, 0}};
__attribute__((weak)) const rc_target_value rc_target_offsets[1] = {{0, 0}};
__attribute__((weak)) const rc_target_value rc_target_symbols[1] = {{0, 0}};
__attribute__((weak)) const rc_target_custom rc_target_customs[1] = {{0}};
__attribute__((weak)) const char rc_target_id[1] = "";

#ifdef RC_GUEST32
#include "rc32_hook.h"
const int rc_guest_ptr_size = 4;
#else
const int rc_guest_ptr_size = 8;
#endif

#define MAX_POINTS 512
#define MAX_HOOKS 32  // before, and as many after, on one point

typedef struct {
  int npre, npost;
  const char *trace;  // RC_HOOK_TRACE: this point's name
  int traced;
#ifdef RC_GUEST32
  const rc_hook_name *abi;
  int pops;
#endif
  rc_hook_pre_fn pre[MAX_HOOKS];
  void *pre_user[MAX_HOOKS];
  rc_hook_post_fn post[MAX_HOOKS];
  void *post_user[MAX_HOOKS];
  int32_t pre_order[MAX_HOOKS], post_order[MAX_HOOKS];
} slot;
static slot g_slots[MAX_POINTS];
#ifdef RC_GUEST32
uint8_t rc_hook_on[MAX_POINTS];
#endif

static int index_of(uint64_t vmaddr) {
  for (int i = 0; i < rc_hook_npoints && i < MAX_POINTS; i++)
    if (rc_hook_points[i] == vmaddr) return i;
  return -1;
}

int rc_hook_exists(uint64_t vmaddr) { return index_of(vmaddr) >= 0; }

const char *rc_target(void) { return rc_target_id[0] ? rc_target_id : "unknown"; }

__attribute__((weak)) int rc_hook_add_seam(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int order) {
  (void)name; (void)pre; (void)post; (void)user; (void)order;
  return -1;
}

// Hooks for a point that isn't a function of this game (h): 0, or -1 with a log line
static int add_seam(const rc_hook_name *h, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int order, const char *who) {
  int r = rc_hook_add_seam(h->name, pre, post, user, order);
  if (!r) return 0;
  if (r == RC_SEAM_FULL)
    fprintf(stderr, "[rc] hook %s: its %d hooks are taken, none left for %s\n", h->name, MAX_HOOKS, who);
  else
    fprintf(stderr, "[rc] hook %s: not on this game (%s), asked for by %s: %s\n", h->name, rc_target(), who, h->why);
  return -1;
}

// 1 while the mods load and after: a built-in feature that starts once they have (rc_feature.h) sets it to 0 meanwhile, and
// its hooks then go before the mods' of the same order, as those of the features that started before the mods do
__attribute__((weak)) int rc_hook_of_mod;
// Where a hook of this order goes among the n there: after those of its order, so equal ones run as they were added
static int place(const int32_t *order, int n, int want) {
  while (n > 0 && order[n - 1] > want) n--;
  return n;
}
#define PUT(s, k, n, field, v) \
  do { \
    memmove(&(s)->field[(k) + 1], &(s)->field[k], (size_t)((n) - (k)) * sizeof (s)->field[0]); \
    (s)->field[k] = (v); \
  } while (0)

// who: the library that asks, for the log
static int add(uint64_t vmaddr, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int order, const char *who) {
  int i = index_of(vmaddr);
  const rc_hook_name *h = rc_target_hooks, *found = 0;
  for (; h->name && !found; h++)  // this target's address, or a mac-x64 address on another target
    if (h->vmaddr == vmaddr || h->mac_vmaddr == vmaddr) found = h;
  if (i < 0 && found) i = index_of(found->vmaddr);
  if (i < 0) {
    if (found && !found->vmaddr) return add_seam(found, pre, post, user, order, who);
    fprintf(stderr, "[rc] hook: no hook point %s at 0x%llx in this build (%s), asked for by %s\n",
            found ? found->name : "of that name", (unsigned long long)vmaddr, rc_target(), who);
    return -1;
  }
  slot *s = &g_slots[i];
#ifdef RC_GUEST32
  if (rc32_hook_shown(found, i, &s->pops)) return -1;
  s->abi = found;
#endif
  if ((pre && s->npre == MAX_HOOKS) || (post && s->npost == MAX_HOOKS)) {
    const void *const *have = pre && s->npre == MAX_HOOKS ? (const void *const *)s->pre : (const void *const *)s->post;
    fprintf(stderr, "[rc] hook %s: its %d hooks are taken, none left for %s; they are of", found ? found->name : "?",
            MAX_HOOKS, who);
    for (int k = 0; k < MAX_HOOKS; k++) {  // each library once
      int seen = 0;
      for (int j = 0; j < k && !seen; j++) seen = !strcmp(rc_who(have[j]), rc_who(have[k]));
      if (!seen) fprintf(stderr, "%s %s", k ? "," : "", rc_who(have[k]));
    }
    fprintf(stderr, "\n");
    return -1;
  }
  if (order < INT16_MIN) order = INT16_MIN;
  if (order > INT16_MAX) order = INT16_MAX;
  order = 2 * order + (rc_hook_of_mod != 0);
  if (pre) {
    int k = place(s->pre_order, s->npre, order);
    PUT(s, k, s->npre, pre_user, user);
    PUT(s, k, s->npre, pre, pre);
    PUT(s, k, s->npre, pre_order, order);
    s->npre++;
  }
  if (post) {
    int k = place(s->post_order, s->npost, order);
    PUT(s, k, s->npost, post_user, user);
    PUT(s, k, s->npost, post, post);
    PUT(s, k, s->npost, post_order, order);
    s->npost++;
  }
#ifdef RC_GUEST32
  rc_hook_on[i] = 1;
#endif
  return 0;
}

static int add_name(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int order, const char *who) {
  for (const rc_hook_name *h = rc_target_hooks; name && h->name; h++)
    if (!strcmp(h->name, name)) {
      if (h->vmaddr) return add(h->vmaddr, pre, post, user, order, who);
      return add_seam(h, pre, post, user, order, who);
    }
  fprintf(stderr, "[rc] hook %s: no hook point of that name (%s), asked for by %s\n", name ? name : "(null)",
          rc_target(), who);
  return -1;
}

int rc_hook_add(uint64_t vmaddr, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) {
  return add(vmaddr, pre, post, user, 0, RC_CALLER());
}
int rc_hook_add_name(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user) {
  return add_name(name, pre, post, user, 0, RC_CALLER());
}
int rc_hook_add_order(const char *name, rc_hook_pre_fn pre, rc_hook_post_fn post, void *user, int order) {
  return add_name(name, pre, post, user, order, RC_CALLER());
}

// --- RS_MODS_TIME=1: what each library's hooks and other calls take of a frame ------------------------------------------------
// The time of a hook is its library's, less that of the hooks which ran inside it (a hook that calls the game may run
// others). A pre hook that makes the call itself has the game's time in its own. Each thread adds to the shared sums;
// the frames are game_frame's.
#define MAX_LIBS 16
static struct {
  const void *base;
  const char *name;
  uint64_t ns, calls;
} g_libs[MAX_LIBS];
static int g_timed;
static uint64_t g_frames, g_since;
static __thread uint64_t t_inner;

static uint64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

// Which of g_libs has fn, -1 for none
static int find_lib(const void *fn) {
  Dl_info d = {0};
  if (!dladdr(fn, &d) || !d.dli_fbase) return -1;
  for (int k = 0; k < MAX_LIBS; k++) {
    const void *base = __atomic_load_n(&g_libs[k].base, __ATOMIC_ACQUIRE), *none = 0;
    if (!base && __atomic_compare_exchange_n(&g_libs[k].base, &none, d.dli_fbase, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
      g_libs[k].name = rc_who(fn), base = d.dli_fbase;
    else if (!base) base = none;
    if (base == d.dli_fbase) return k;
  }
  return -1;
}
// The same, asked once for each function: dladdr goes through all of the library's symbols, and with the app's own that
// was most of a frame
static int lib_of(const void *fn) {
  enum { KNOWN = 1024, TRIES = 16 };
  static struct { const void *fn; int lib; } known[KNOWN];  // lib: 0 not known yet, else 2 more than find_lib's
  const uintptr_t at = (uintptr_t)fn >> 2;
  for (uintptr_t i = 0; i < TRIES; i++) {
    const uintptr_t k = ((at ^ at >> 10) + i) & (KNOWN - 1);
    const void *was = __atomic_load_n(&known[k].fn, __ATOMIC_ACQUIRE);
    if (!was && __atomic_compare_exchange_n(&known[k].fn, &was, fn, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) was = fn;
    if (was != fn) continue;
    int lib = __atomic_load_n(&known[k].lib, __ATOMIC_RELAXED);
    if (!lib) __atomic_store_n(&known[k].lib, lib = find_lib(fn) + 2, __ATOMIC_RELAXED);
    return lib - 2;
  }
  return find_lib(fn);
}

static void count(const void *fn, uint64_t ns) {
  const int k = lib_of(fn);
  if (k < 0) return;
  __atomic_fetch_add(&g_libs[k].ns, ns, __ATOMIC_RELAXED);
  __atomic_fetch_add(&g_libs[k].calls, 1, __ATOMIC_RELAXED);
}

static int timed_pre(rc_hook_pre_fn fn, rc_ctx *c, void *user) {
  uint64_t outer = t_inner, t = now_ns();
  t_inner = 0;
  int done = fn(c, user);
  t = now_ns() - t;
  count((const void *)fn, t > t_inner ? t - t_inner : 0);
  t_inner = outer + t;
  return done;
}
static void timed_post(rc_hook_post_fn fn, rc_ctx *c, void *user) {
  uint64_t outer = t_inner, t = now_ns();
  t_inner = 0;
  fn(c, user);
  t = now_ns() - t;
  count((const void *)fn, t > t_inner ? t - t_inner : 0);
  t_inner = outer + t;
}
// A call of a mod's that isn't a hook (shims/include/rs_mod_time.h)
typedef struct rc_mod_span { uint64_t at, outer; } rc_mod_span;
void rc_mod_call_begin(rc_mod_span *s) {
  if (__builtin_expect(!g_timed, 1)) return;
  s->outer = t_inner, t_inner = 0;
  s->at = now_ns();
}
void rc_mod_call_end(rc_mod_span *s, const void *fn) {
  uint64_t t = now_ns() - s->at;
  count(fn, t > t_inner ? t - t_inner : 0);
  t_inner = s->outer + t;
}
static void frame_done(rc_ctx *c, void *user) {
  (void)c; (void)user;
  uint64_t t = now_ns();
  if (!g_since) g_since = t;
  g_frames++;
  if (t - g_since < 10000000000u) return;
  for (int k = 0; k < MAX_LIBS && g_libs[k].base; k++) {
    uint64_t ns = __atomic_exchange_n(&g_libs[k].ns, 0, __ATOMIC_RELAXED);
    uint64_t calls = __atomic_exchange_n(&g_libs[k].calls, 0, __ATOMIC_RELAXED);
    if (calls) fprintf(stderr, "[rc] mod time: %s %.3f ms a frame (%.1f calls)\n", g_libs[k].name ? g_libs[k].name : "?",
                       (double)ns / 1e6 / (double)g_frames, (double)calls / (double)g_frames);
  }
  g_frames = 0, g_since = t;
}

static inline int run_pre(rc_hook_pre_fn fn, rc_ctx *c, void *user) {
  return __builtin_expect(g_timed, 0) ? timed_pre(fn, c, user) : fn(c, user);
}
static inline void run_post(rc_hook_post_fn fn, rc_ctx *c, void *user) {
  if (__builtin_expect(g_timed, 0)) timed_post(fn, c, user);
  else fn(c, user);
}

#ifndef RC_GUEST32
static void trace_in(const char *name, int n, const rc_ctx *c) {
  float f[2];
  memcpy(&f[0], &c->x[0], 4);
  memcpy(&f[1], &c->x[1], 4);
  fprintf(stderr, "[rc] trace %s #%d: return 0x%llx rdi 0x%llx rsi 0x%llx rdx 0x%llx rcx 0x%llx r8 0x%llx r9 0x%llx "
                  "xmm0 %g xmm1 %g\n", name, n, (unsigned long long)RC_LD(uint64_t, c->r[4]),
          (unsigned long long)c->r[7], (unsigned long long)c->r[6], (unsigned long long)c->r[2],
          (unsigned long long)c->r[1], (unsigned long long)c->r[8], (unsigned long long)c->r[9], (double)f[0], (double)f[1]);
}
static void trace_out(const char *name, int n, const rc_ctx *c) {
  float f;
  memcpy(&f, &c->x[0], 4);
  fprintf(stderr, "[rc] trace %s #%d: rax 0x%llx, xmm0 %g\n", name, n, (unsigned long long)c->r[0], (double)f);
}

void rc_hook_call(int index, rc_ctx *c, rc_fn orig) {
  slot *s = &g_slots[index];
  int traced = __builtin_expect(s->trace != 0, 0) && s->traced < RC_HOOK_TRACE_CALLS ? ++s->traced : 0;
  if (traced) trace_in(s->trace, traced, c);
  for (int i = 0; i < s->npre; i++)
    if (run_pre(s->pre[i], c, s->pre_user[i])) return;
  orig(c);
  if (traced) trace_out(s->trace, traced, c);
  for (int i = 0; i < s->npost; i++) run_post(s->post[i], c, s->post_user[i]);
}
#else
// The hooks run on a view of the call (rc32_hook.c, rc_hook.h)
void rc_hook_call(int index, rc_ctx *c, rc_fn orig) {
  slot *s = &g_slots[index];
  int traced = s->trace && s->traced < RC_HOOK_TRACE_CALLS ? ++s->traced : 0;
  if (traced) rc32_trace_in(s->trace, traced, c);
  if (!s->npre && !s->npost) {
    orig(c);
    if (traced) rc32_trace_out(s->trace, traced, c);
    return;
  }
  rc32_view w;
  rc32_view_in(&w, s->abi, c);
  for (int i = 0; i < s->npre; i++)
    if (run_pre(s->pre[i], &w.ctx, s->pre_user[i])) {
      rc32_view_return(&w, s->abi, s->pops, c);
      return;
    }
  rc32_view_args_out(&w, s->abi, c);
  orig(c);
  if (traced) rc32_trace_out(s->trace, traced, c);
  if (!s->npost) return;
  rc32_view_result_in(&w, s->abi, c);
  for (int i = 0; i < s->npost; i++) run_post(s->post[i], &w.ctx, s->post_user[i]);
  rc32_view_result_out(&w, s->abi, c);
}

#endif

void rc_hook_trace_init(void) {
  const char *e = getenv("RS_MODS_TIME");
  if (e && *e && *e != '0' && !g_timed && !add_name("game_frame", 0, frame_done, 0, INT16_MAX, "RS_MODS_TIME")) g_timed = 1;
  e = getenv("RC_HOOK_TRACE");
  if (!e || !*e) return;
  for (const rc_hook_name *h = rc_target_hooks; h->name; h++) {
    size_t n = strlen(h->name);
    for (const char *p = strstr(e, h->name); p; p = strstr(p + 1, h->name))
      if ((p == e || p[-1] == ',') && (p[n] == ',' || !p[n]) && index_of(h->vmaddr) >= 0) {
        g_slots[index_of(h->vmaddr)].trace = h->name;
#ifdef RC_GUEST32
        rc_hook_on[index_of(h->vmaddr)] = 1;
#endif
        break;
      }
  }
}

// --- names --------------------------------------------------------------------------------------
static const rc_target_value *find_name(const rc_target_value *t, const char *name) {
  for (; name && t->name; t++)
    if (!strcmp(t->name, name)) return t;
  return 0;
}

int64_t rc_off(const char *name) {
  const rc_target_value *v = find_name(rc_target_offsets, name);
  if (v) return v->value;
  fprintf(stderr, "[rc] offset %s: not on this game (%s), asked for by %s\n", name ? name : "(null)", rc_target(),
          RC_CALLER());
  return RC_NO_OFF;
}

uint64_t rc_addr(const char *name) {
  const rc_target_value *v = find_name(rc_target_symbols, name);
  if (v) return (uint64_t)v->value;
  fprintf(stderr, "[rc] symbol %s: not on this game (%s), asked for by %s\n", name ? name : "(null)", rc_target(),
          RC_CALLER());
  return 0;
}

__attribute__((weak)) int rc_call_seam(const char *name, const uint64_t *ints, int nint) {
  (void)name; (void)ints; (void)nint;
  return -1;
}

#ifdef RC_GUEST32
// A `custom` function called with the arguments its prototype has: 1, and its eax in *out; 0 when the table doesn't
// have it, or the count is another
static int call_custom(const rc_target_value *v, const char *name, const uint64_t *args, int nargs, uint64_t *out) {
  const rc_target_custom *t = rc_target_customs;
  while (t->name && strcmp(t->name, name)) t++;
  if (!t->name || t->nargs != nargs) return 0;
  uint64_t regs[8] = {0}, stack[RC_HOOK_MAXARGS] = {0};
  uint32_t mask = 0;
  int n = 0;
  for (int k = 0; k < nargs; k++) {
    const int at = t->at[k];
    if (at == RC_CUSTOM_FOLDED) continue;
    if (at < 0) regs[~at] = args[k], mask |= 1u << ~at;
    else stack[at] = args[k], n = at >= n ? at + 1 : n;
  }
  *out = rc32_call_regs((uint32_t)v->value, name, stack, n, regs, mask);
  return 1;
}
#endif

static uint64_t call_name(const char *name, const uint64_t *args, int nargs, uint32_t floats, const void *from) {
  const rc_target_value *v = find_name(rc_target_symbols, name);
  if (!v && !rc_call_seam(name, args, nargs)) return 0;
  if (!v || v->cc < 0) {
    fprintf(stderr, "[rc] call %s: no such function on this game (%s), asked for by %s\n", name ? name : "(null)",
            rc_target(), rc_who(from));
    return 0;
  }
#ifdef RC_GUEST32
  (void)floats;  // a float is a word on the stack like the others
  uint64_t out;
  if (v->cc == RC_CC_CUSTOM && call_custom(v, name, args, nargs, &out)) return out;
  return rc32_call_cc((uint32_t)v->value, v->cc, name, args, nargs);
#else
  if (!floats) return rc_call_guest(RC_A((uint64_t)v->value), args, nargs, 0, 0, 0);
  uint64_t ints[16], dbls[8];
  int ni = 0, nd = 0;
  for (int k = 0; k < nargs; k++) {
    if (floats >> k & 1 && nd < 8) dbls[nd++] = args[k];
    else if (ni < 16) ints[ni++] = args[k];
  }
  return rc_call_guest(RC_A((uint64_t)v->value), ints, ni, dbls, nd, 0);
#endif
}

uint64_t rc_call_name_f(const char *name, const uint64_t *args, int nargs, uint32_t floats) {
  return call_name(name, args, nargs, floats, __builtin_return_address(0));
}
uint64_t rc_call_name(const char *name, const uint64_t *ints, int nint) {
  return call_name(name, ints, nint, 0, __builtin_return_address(0));
}

uint64_t rc_call_name_regs(const char *name, const uint64_t *args, int nargs, const uint64_t regs[8], uint32_t mask) {
  const rc_target_value *v = find_name(rc_target_symbols, name);
  if (!v || v->cc < 0) {
    fprintf(stderr, "[rc] call %s: no such function on this game (%s), asked for by %s\n", name ? name : "(null)",
            rc_target(), RC_CALLER());
    return 0;
  }
#ifdef RC_GUEST32
  return rc32_call_regs((uint32_t)v->value, name, args, nargs, regs, mask);
#else
  (void)args; (void)nargs; (void)regs; (void)mask;
  fprintf(stderr, "[rc] call %s: register arguments are a 32-bit game's (rc_call_name here)\n", name);
  return 0;
#endif
}

#ifndef RC_GUEST32
void *rc_guest_alloc(size_t size) { return malloc(size); }
#endif
