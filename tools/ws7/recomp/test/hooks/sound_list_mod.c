// The mod of the game runs for RS_MODS_SOUND_LOCK (overrides/mods/mods_shared.c, "The sound parameters the menus
// follow"): one library, built once, for either edition's mods folder. In front of every frame it adds parameters of
// its own to the list the menus follow and takes them out again, with the game's own two functions, over and over for
// SOUND_LIST_US microseconds (8000, half a frame; 0: it only watches), while the sound thread walks that list once a
// block. The title screen is enough. With RS_MODS_SOUND_LOCK=0 the game crashes in the walk before long
// (rtpc_cache_update: 0x1013280b0 in the Mac game, 0x17cf690 in Learn & Play), and with the lock it runs on. It takes
// out all it put in, as a page that closes does: the crash wants a list that becomes empty.
// SOUND_LIST_N is how many parameters it adds at a time (4).
//
// `[sound-list]` lines, every five seconds: the changes so far and what one took, with the wait for the lock; the walks
// and what one took; and how often the game itself changed the list, with a line for a thread other than the game's
// that did.
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc_mod.h"

#define AUDIO_SERVICE 0x1000506  // the class of the game's AudioService, the same number in both games
#define MOST 32
#define NAME 64                  // room for one of the game's small strings, either game's

typedef struct {
  uint64_t n, ns, longest;  // since the last line; the longest: of one, or of g_n changes in a row
} took;
static took g_change;                       // the game thread's
static uint64_t g_clock;                    // what reading the clock takes, off every time
static _Atomic uint64_t g_walks, g_walk_ns, g_walk_longest;
static uint64_t g_walks_all, g_changes;     // since the start
static _Atomic unsigned g_own, g_elsewhere; // the game's own changes; and those of another thread than the game's
static pthread_t g_game_thread;
static int g_us, g_n, g_ours;               // g_ours: the change under way is this mod's (the game thread's)
static uint8_t *g_service, *g_names;

static uint64_t now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}
static void took_add(took *t, uint64_t ns, uint64_t n) {
  ns -= ns < g_clock ? ns : g_clock;
  t->n += n, t->ns += ns;
  if (ns > t->longest) t->longest = ns;
}
static int number(const char *name, int dflt) {
  const char *v = getenv(name);
  return v && *v ? atoi(v) : dflt;
}
static void put_ptr(uint8_t *at, const void *p) {
  uint64_t g = RC_GUEST(p);
  memcpy(at, &g, (size_t)rc_guest_ptr_size);
}

// The game's AudioService, once it is there; and the names, as the game's small strings with the text in place
static int ready(void) {
  if (g_service) return 1;
  void *manager = RC_HOST(OV_GUESTV(service_manager, NULL, 0));
  if (!manager || !*(const uint8_t *)(uintptr_t)RC_GA(ak_initialized)) return 0;
  void *base = RC_HOST(OV_VCALL((uint64_t)(uintptr_t)manager, RC_SLOT(sm_get_system_service), AUDIO_SERVICE));
  uint8_t *out = base ? rc_guest_alloc(NAME * (MOST + 1)) : NULL;
  if (!out) return 0;
  memset(out, 0, NAME * (MOST + 1));
  OV_VCALL((uint64_t)(uintptr_t)base, RC_SLOT(efd_query_interface), AUDIO_SERVICE, (uint64_t)(uintptr_t)out);
  g_names = out + NAME;
  for (int k = 0; k < g_n; k++) {
    uint8_t *s = g_names + NAME * k, *end = s + RC_OFF(efd_str_size);
    put_ptr(end, s + snprintf((char *)s, 16, "sound_list_%d", k));
    put_ptr(s + RC_OFF(efd_str_inline), end);
  }
  g_service = rc_mod_ptr(out);
  if (g_service)
    fprintf(stderr, "[sound-list] on %s: %d parameters at a time, %d us a frame\n", rc_target(), g_n, g_us);
  return g_service != NULL;
}

// All the parameters added or taken out, one call each, by the function's address: a call by name looks the name up
// each time, which takes many times what the game's function does. Learn & Play's functions take the name in eax.
static void change(int add) {
  const uint64_t f = add ? RC_GA(rtpc_cache_add) : RC_GA(rtpc_cache_drop), t = now();
  g_ours = 1;
  for (int k = 0; k < g_n; k++) {
    const uint8_t *name = g_names + NAME * k;
    const uint64_t args[2] = {(uint64_t)(uintptr_t)g_service, (uint64_t)(uintptr_t)name};
    if (rc_guest_ptr_size == 8) {
      rc_call_guest(f, args, 2, NULL, 0, NULL);
      continue;
    }
    rc_ctx *c = rc_thread_ctx();
    const uint64_t eax = c->r[0];
    c->r[0] = RC_GUEST(name);
    rc_call_guest(f, args, 1, NULL, 0, NULL);
    c->r[0] = eax;
  }
  g_ours = 0;
  took_add(&g_change, now() - t, (uint64_t)g_n);
  g_changes += (uint64_t)g_n;
}

static double us(uint64_t ns, uint64_t n) { return n ? (double)ns / (double)n / 1e3 : 0; }

static void say(void) {
  const uint64_t walks = atomic_exchange(&g_walks, 0), ns = atomic_exchange(&g_walk_ns, 0);
  const uint64_t longest = atomic_exchange(&g_walk_longest, 0);
  const unsigned elsewhere = atomic_exchange(&g_elsewhere, 0);
  g_walks_all += walks;
  fprintf(stderr, "[sound-list] %llu changes, one %.2f us, the longest %d %.0f; "
          "%llu walks, one %.2f us, the longest %.0f; the game's own changes: %u\n",
          (unsigned long long)g_changes, us(g_change.ns, g_change.n), g_n, us(g_change.longest, 1),
          (unsigned long long)g_walks_all, us(ns, walks), us(longest, 1), atomic_load(&g_own));
  if (elsewhere) fprintf(stderr, "[sound-list] %u changes by a thread that is not the game's\n", elsewhere);
  g_change = (took){0};
}

static int before_frame(rc_ctx *c, void *user) {
  (void)c, (void)user;
  static uint64_t said;
  g_game_thread = pthread_self();
  if (!ready()) return 0;
  const uint64_t start = now();
  while (g_us && now() - start < (uint64_t)g_us * 1000u) {
    change(1);
    change(0);
  }
  if (!said) said = start;
  if (start - said >= 5000000000u) said = start, say();
  return 0;
}

static int before_change(rc_ctx *c, void *user) {
  (void)c, (void)user;
  if (!pthread_equal(pthread_self(), g_game_thread)) atomic_fetch_add(&g_elsewhere, 1);
  else if (!g_ours) atomic_fetch_add(&g_own, 1);
  return 0;
}

// The sound thread's. (A walk that is left out never gets here: the fix has answered the call.)
static uint64_t g_walk_from;
static int before_walk(rc_ctx *c, void *user) {
  (void)c, (void)user;
  g_walk_from = now();
  return 0;
}
static void after_walk(rc_ctx *c, void *user) {
  (void)c, (void)user;
  uint64_t ns = now() - g_walk_from;
  ns -= ns < g_clock ? ns : g_clock;
  atomic_fetch_add(&g_walks, 1);
  atomic_fetch_add(&g_walk_ns, ns);
  if (ns > atomic_load(&g_walk_longest)) atomic_store(&g_walk_longest, ns);
}

__attribute__((constructor)) static void init(void) {
  g_us = number("SOUND_LIST_US", 8000), g_n = number("SOUND_LIST_N", 4);
  if (g_n < 1 || g_n > MOST) g_n = 4;
  g_clock = ~0ull;
  for (int k = 0; k < 1000; k++) {
    const uint64_t t = now(), ns = now() - t;
    if (ns < g_clock) g_clock = ns;
  }
  rc_hook_add_name("rtpc_cache_add", before_change, NULL, NULL);
  rc_hook_add_name("rtpc_cache_drop", before_change, NULL, NULL);
  rc_hook_add_name("rtpc_cache_update", before_walk, after_walk, NULL);
  rc_hook_add_name("game_frame", before_frame, NULL, NULL);
}
