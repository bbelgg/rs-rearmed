// The game's JSON and what it makes of it, run natively (docs/windows/DESIGN.md "Libraries"). Learn & Play keeps its
// songs' manifests, the player's profile and its menus' data as JSON values in memory, and most of a menu's pause is
// that: a member looked up by name makes an interned key (an allocation, a lock and a hash table), searches with it and
// frees it again; the Learn a Song list asks some sixty times for each song; Lessons looks for each of its records in
// the whole list of songs, over a copy of that list with a reference to every one of them; a profile's save copies the
// whole tree, prints the copy a token at a time and destroys it; and each member an object gets is brought to its place
// past all the others by swaps. Here the same answers are read from the game's own values, in place, and a member goes
// to its place in one move. The functions are the built-in fixes' (tools/targets/names/overrides/win32.list): each
// native one is F_, and what it doesn't know goes, untouched, to the game's own (W_).
//
// LP_NATIVE_JSON=0: the game's own, all of them. =check: both, compared; what differs is logged and counted.
//
// How a value is read in place, and what a save has of it, is overrides/mods/json_values.h, which the Mac game's native
// JSON is made of too (Linux's: overrides/src/json_glue.c). A value of a kind not known there makes the whole call the
// game's own.
//
// Every read here is one the game's code makes too, on the same thread and with the same locks (none: the game's
// threads keep off each other's trees). A reference the original took and gave back before it returned is not taken
// here: nothing on this thread lets the value go in between.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_abi.h"
#include "rc_mid.h"
#include "json_values.h"
#include "win32_efd.h"

extern const rc_mid_name rc_target_mids[];  // rc_target.c

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline const char *text_at(uint32_t g) { return (const char *)RC32_H(g); }
static int jv_fixed6(double x, char *t) { return w32_crt_fixed6(x, t); }

// --- LP_NATIVE_JSON -------------------------------------------------------------------------------
enum { N_MEMBER, N_RECORD, N_TUNING, N_PROFILE, N_FORMAT, N_KEY, N_TEXT, N_LIST, N_STATS, N_PLACE, N_KINDS };
static const char *const kind_name[N_KINDS] = {"members", "records by id", "tuning names", "profile texts", "formats",
                                                 "keys", "texts", "lists", "song records", "members put in place"};
static struct { uint64_t native, own, bad; } count[N_KINDS];
static int mode_ = -1;  // 0 the game's own, 1 native, 2 both, compared
static int asked_;      // the switch is set, to anything
static void counts(void) {
  for (int k = 0; k < N_KINDS; k++)
    if (count[k].native + count[k].own)
      fprintf(stderr, "lp: native JSON: %s: %llu native, %llu the game's own, %llu different\n", kind_name[k],
              (unsigned long long)count[k].native, (unsigned long long)count[k].own, (unsigned long long)count[k].bad);
}
static __attribute__((noinline)) int mode_set(void) {
  const char *e = getenv("LP_NATIVE_JSON");
  int m = !e || !*e ? 1 : !strcmp(e, "0") ? 0 : !strcmp(e, "check") ? 2 : 1;
  if (mode_ < 0 && m != 1)
    fprintf(stderr, "lp: the game's JSON runs %s (LP_NATIVE_JSON=%s)\n", m ? "twice, compared" : "translated", e);
  asked_ = e && *e, mode_ = m;
  return m;
}
static inline int mode(void) { return __builtin_expect(mode_ < 0, 0) ? mode_set() : mode_; }
static void checked(int kind, int known, int same) {
  if (!known) __atomic_fetch_add(&count[kind].own, 1, __ATOMIC_RELAXED);
  else __atomic_fetch_add(&count[kind].native, 1, __ATOMIC_RELAXED);
  if (known && !same) {
    uint64_t n = __atomic_fetch_add(&count[kind].bad, 1, __ATOMIC_RELAXED);
    if (n < 20) fprintf(stderr, "lp: native JSON: %s: a difference\n", kind_name[kind]);
  }
  static uint64_t all;
  uint64_t n = __atomic_add_fetch(&all, 1, __ATOMIC_RELAXED);
  if (!(n & 0x3ffff) || kind == N_PROFILE) counts();
}

// --- the game's own methods -----------------------------------------------------------------------
static void node_call(rc_ctx *c, uint32_t v, uint32_t slot) { rc32_call(c, rd(rd(v) + 4 * slot), 0, 0, v, 0, 0); }
// A place on the guest's stack for a function's result, below everything in use: esp is set under it
static uint32_t guest_slot(rc_ctx *c, uint32_t bytes) {
  uint32_t g = ((uint32_t)c->r[4] - bytes - 64) & ~15u;
  memset(RC32_H(g), 0, bytes);
  c->r[4] = g - 32;
  return g;
}

// --- a member by name -----------------------------------------------------------------------------
// thiscall (object, const char *name), `ret 4`; a name with a dot is a path, the game's own. The first is the slot for
// a value to change, the second for one to read: the same search.
static inline void get(rc_ctx *c, rc_fn own) {
  int md = mode();
  uint32_t v = JV_NOT_KNOWN;
  if (md) {
    const char *s = text_at(rd((uint32_t)c->r[4] + 4));
    if (!strchr(s, '.')) {
      jv_name nm = jv_name_of(s);
      v = jv_member((uint32_t)c->r[1], &nm);
      w32_fence_read();
    }
  }
  if (__builtin_expect(md == 2, 0)) {
    own(c);
    checked(N_MEMBER, v != JV_NOT_KNOWN, (uint32_t)c->r[0] == v);
  } else if (v == JV_NOT_KNOWN) {
    own(c);
  } else {
    w32_guest_ret(c, v, 4);
  }
}
void RC_WFN(json_object_find)(rc_ctx *c);
void RC_WFN(json_object_member)(rc_ctx *c);
void RC_FN(json_object_find)(rc_ctx *c) { get(c, RC_WFN(json_object_find)); }
void RC_FN(json_object_member)(rc_ctx *c) { get(c, RC_WFN(json_object_member)); }

// --- a member put in its place ----------------------------------------------------------------------
// cdecl (deque, first, deque, middle, deque, last): MSVC's std::rotate over the pairs of an object's deque, from the
// first up to the last: those from the middle on come to the front. A new member goes in at one end of the deque and is
// brought to its place by it, one pair past all between. The original swaps the pairs one by one through a copy, with
// three counts up and three down for each, most of them under a lock, so a profile of thousands of members was read in
// a second. A swap leaves every count as it was: here the pairs are moved as they are. Any other turn than that of one
// pair is the game's own. So is every turn on the Mac and iOS without the switch, until somebody has run this there.
void RC_WFN(json_members_turn)(rc_ctx *c);
static inline uint64_t *pair_at(const jv_members *m, uint32_t k) { return (uint64_t *)RC32_H(jv_member_at(m, k)); }
static void turn(const jv_members *m, uint32_t middle) {
  uint64_t *to, one;
  if (middle == 1) {  // the first to the end
    for (one = *(to = pair_at(m, 0)), middle = 1; middle < m->n; middle++) {
      uint64_t *from = pair_at(m, middle);
      *to = *from, to = from;
    }
  } else {  // the last to the front
    for (one = *(to = pair_at(m, middle)); middle--;) {
      uint64_t *from = pair_at(m, middle);
      *to = *from, to = from;
    }
  }
  *to = one;
}
void RC_FN(json_members_turn)(rc_ctx *c) {
  uint32_t sp = (uint32_t)c->r[4], d = rd(sp + 4), first = rd(sp + 8), middle = rd(sp + 0x10) - first;
  jv_members m = {rd(d + 4), rd(d + 8), first, rd(sp + 0x18) - first};
  int md = mode();
#ifndef __linux__
  if (!asked_) md = 0;
#endif
  int known = m.n > 1 && m.n <= 2 * m.blocks && (middle == 1 || middle == m.n - 1);
  if (__builtin_expect(md == 2, 0)) {
    uint64_t *want = known ? malloc((size_t)m.n * sizeof *want) : 0;
    for (uint32_t k = 0; want && k < m.n; k++) want[k] = *pair_at(&m, k + middle < m.n ? k + middle : k + middle - m.n);
    RC_WFN(json_members_turn)(c);
    int same = 1;
    for (uint32_t k = 0; want && k < m.n; k++) same &= want[k] == *pair_at(&m, k);
    checked(N_PLACE, want != 0, same);
    free(want);
    return;
  }
  if (!md || !known) {
    RC_WFN(json_members_turn)(c);
    return;
  }
  w32_fence_write();
  turn(&m, middle);
  w32_fence_read();
  w32_guest_ret(c, 0, 0);
}

// --- an object's text of a name -------------------------------------------------------------------
// json_get_text: ecx = the object, eax = the name, cdecl (string *out): out is that text and al 1; or al 0
void RC_WFN(json_get_text)(rc_ctx *c);
void RC_FN(json_get_text)(rc_ctx *c) {
  int md = mode(), r = -1;
  uint32_t obj = (uint32_t)c->r[1], nm = (uint32_t)c->r[0], out = rd((uint32_t)c->r[4] + 4);
  const char *t = 0;
  if (md && obj && nm && !strchr(text_at(nm), '.')) {
    jv_name n = jv_name_of(text_at(nm));
    r = jv_text(obj, &n, &t);
  }
  if (r < 0 || md == 2) {
    RC_WFN(json_get_text)(c);
    if (md == 2)
      checked(N_TEXT, r >= 0, r < 0 || ((uint8_t)c->r[0] == r && (!r || !strcmp(text_at(efd_str_begin(out)), t))));
    return;
  }
  w32_fence_write();
  if (r) efd_str_assign(c, out, t, (uint32_t)strlen(t));
  w32_guest_ret(c, (uint32_t)r, 0);
}

// --- a text among an array's ----------------------------------------------------------------------
// json_list_has: stdcall (owner, const string *text): al = one of the array's texts is that one. The array is the
// owner's; the song list asks it of each song.
void RC_WFN(json_list_has)(rc_ctx *c);
static int list_has(uint32_t array, uint32_t s) {
  jv_each e;
  if (!array || rd(array) != RC_ADDR(json_array_vtable) || !jv_each_of(array, &e)) return -1;
  const char *t = text_at(efd_str_begin(s));
  uint32_t n = efd_str_len(s);
  while (e.k < e.n) {
    uint32_t v = jv_each_next(&e);
    if (!v) continue;
    if (v == JV_NOT_KNOWN || !(v = jv_string(v)) || v == JV_NOT_KNOWN) return -1;
    if (!(v = rd(v + RC_OFF(json_string_text)))) return -1;
    const char *x = jv_key_text(v);
    if (!strncmp(x, t, n) && !x[n] && strnlen(t, n) == n) return 1;
  }
  return 0;
}
void RC_FN(json_list_has)(rc_ctx *c) {
  int md = mode();
  uint32_t sp = (uint32_t)c->r[4];
  int r = md ? list_has(rd(rd(sp + 4) + RC_OFF(json_list_array)), rd(sp + 8)) : -1;
  w32_fence_read();
  if (r < 0 || md == 2) {
    RC_WFN(json_list_has)(c);
    if (md == 2) checked(N_LIST, r >= 0, r < 0 || (uint8_t)c->r[0] == r);
    return;
  }
  w32_guest_ret(c, (uint32_t)r, 8);
}

// --- a player's record of a song ------------------------------------------------------------------
// song_stats_of: cl = make it where there is none, edx = the song's id (16 bytes), stdcall (JSON **out, int player):
// out is the "Stats" / "Songs" / <the id in hexadecimal> of the player's entry (profile_of_player, a hook point: called
// as the game calls it), with a reference, or null. The list of songs asks two or three times for each. To make one is
// the game's own.
void RC_WFN(song_stats_of)(rc_ctx *c);
void RC_FN(song_stats_of)(rc_ctx *c) {
  int md = mode();
  uint32_t sp = (uint32_t)c->r[4], out = rd(sp + 4), id = (uint32_t)c->r[2], ecx = (uint32_t)c->r[1], v = JV_NOT_KNOWN;
  if (md && !(ecx & 0xff) && id) {
    uint64_t esp = c->r[4];
    uint32_t slot = guest_slot(c, 4);
    c->r[0] = rd(RC_ADDR(tone_context));
    rc32_call(c, RC_ADDR(profile_of_player), (uint32_t[]){slot, rd(sp + 8)}, 2, 0, 0, 0);
    uint32_t entry = rd(slot);
    c->r[4] = esp;
    v = entry ? jv_song_stats(entry, RC32_H(id), 0) : 0;
    w32_fence_read();
    if (v && v != JV_NOT_KNOWN && md == 1) node_call(c, v, RC_SLOT(json_node_add_ref));
    if (entry) node_call(c, entry, RC_SLOT(json_node_release));
  }
  if (v == JV_NOT_KNOWN || md == 2) {
    c->r[1] = ecx;
    c->r[2] = id;
    RC_WFN(song_stats_of)(c);
    if (md == 2) checked(N_STATS, v != JV_NOT_KNOWN, v == rd(out));
    return;
  }
  w32_fence_write();
  w32_wr32(out, v);
  w32_guest_ret(c, out, 8);
}

// --- the interned keys ----------------------------------------------------------------------------
// Every key and text of the JSON is one of a table's, with a count of who has it: a Dinkumware hash_map, whose nodes
// {next, prev, the text, its hash, the key} are one list, a bucket the first and the last of its own, in the order of
// the hash and the text. json_key_intern: thiscall (const char *text, void **out), `ret 4`; json_key_of: edi = a game
// string, the key in eax; json_key_free: esi = the key, its new count in eax. All under the table's lock, a critical
// section whose owner and depth the game keeps after it. Native here: a key that is there, and one that stays there.
static uint32_t keys_lock(rc_ctx *c) {
  uint32_t l = rd(RC_ADDR(json_key_lock));
  w32_cs_enter(c, l);
  w32_wr32(l + RC_OFF(cs_lock_depth), rd(l + RC_OFF(cs_lock_depth)) + 1);
  w32_wr32(l + RC_OFF(cs_lock_owner), *w32_teb(c, RC32_TEB_TID));
  return l;
}
static void keys_unlock(uint32_t l) {
  uint32_t n = rd(l + RC_OFF(cs_lock_depth)) - 1;
  w32_wr32(l + RC_OFF(cs_lock_depth), n);
  if (!n) w32_wr32(l + RC_OFF(cs_lock_owner), 0);
  w32_cs_leave(l);
}
static uint32_t key_find(const char *t, uint32_t n, uint32_t hash) {
  uint32_t map = rd(RC_ADDR(json_keys)), mask = rd(map + 0x20);
  int32_t a = (int32_t)((hash ^ 0xdeadbeefu) & 0x7fffffffu), x = a % 127773 * 16807 - a / 127773 * 2836;
  if (x < 0) x += 0x7fffffff;
  uint32_t b = (uint32_t)x & mask;
  if (rd(map + 0x24) <= b) b += 0xffffffffu - (mask >> 1);
  uint32_t bucket = rd(map + 0x10) + 8 * b, node = rd(bucket), end = rd(map + 4);
  if (node == end) return 0;
  for (end = rd(rd(bucket + 4)); node != end; node = rd(node)) {
    uint32_t h = rd(node + 12);
    if (h < hash) continue;
    if (h != hash) return 0;
    uint32_t s = rd(node + 8), len = efd_str_len(s);
    if (len == n && !memcmp(RC32_H(efd_str_begin(s)), t, n)) return rd(node + 16);
  }
  return 0;
}
// The key of the text with a reference more, or 0 when there is none yet
static uint32_t key_take(rc_ctx *c, const char *t, uint32_t n, uint32_t hash) {
  if (!*(const uint8_t *)RC32_H(RC_ADDR(json_keys_shared))) return 0;  // (before the first thread: no lock)
  uint32_t l = keys_lock(c), key = key_find(t, n, hash);
  if (key) __atomic_fetch_add((uint32_t *)RC32_H(key + JV_KEY_REFS), 1, __ATOMIC_SEQ_CST);
  keys_unlock(l);
  return key;
}
void RC_WFN(json_key_intern)(rc_ctx *c);
void RC_FN(json_key_intern)(rc_ctx *c) {
  int md = mode();
  uint32_t out = rd((uint32_t)c->r[4] + 4), key = 0;
  if (md) {
    jv_name nm = jv_name_of(text_at((uint32_t)c->r[1]));
    key = key_take(c, nm.s, nm.n, nm.hash);
  }
  if (!key || md == 2) {
    RC_WFN(json_key_intern)(c);
    if (md == 2) {
      checked(N_KEY, key != 0, rd(out) == key);
      // (ours: the original has its own)
      if (key) __atomic_fetch_sub((uint32_t *)RC32_H(key + JV_KEY_REFS), 1, __ATOMIC_SEQ_CST);
    }
    return;
  }
  w32_wr32(out, key);
  w32_guest_ret(c, out, 4);
}
void RC_WFN(json_key_of)(rc_ctx *c);
void RC_FN(json_key_of)(rc_ctx *c) {
  int md = mode();
  uint32_t s = (uint32_t)c->r[7], key = 0;
  if (md) {
    const char *t = text_at(efd_str_begin(s));
    uint32_t n = efd_str_len(s), h = 0x811c9dc5u;
    for (uint32_t k = 0; k < n; k++) h = h * 0x1000193u ^ (uint32_t)(int32_t)(int8_t)t[k];
    key = key_take(c, t, n, h);
  }
  if (!key || md == 2) {
    RC_WFN(json_key_of)(c);
    if (md == 2) {
      checked(N_KEY, key != 0, (uint32_t)c->r[0] == key);
      if (key) __atomic_fetch_sub((uint32_t *)RC32_H(key + JV_KEY_REFS), 1, __ATOMIC_SEQ_CST);
    }
    return;
  }
  w32_guest_ret(c, key, 0);
}
// The last reference takes the key out of the table: the game's own.
void RC_WFN(json_key_free)(rc_ctx *c);
void RC_FN(json_key_free)(rc_ctx *c) {
  uint32_t key = (uint32_t)c->r[6];
  if (mode() == 1 && *(const uint8_t *)RC32_H(RC_ADDR(json_keys_shared))) {
    uint32_t l = keys_lock(c), *refs = (uint32_t *)RC32_H(key + JV_KEY_REFS), n = __atomic_load_n(refs, __ATOMIC_ACQUIRE);
    while (n > 1 && !__atomic_compare_exchange_n(refs, &n, n - 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE)) {}
    keys_unlock(l);
    if (n > 1) {
      w32_guest_ret(c, n - 1, 0);
      return;
    }
  }
  RC_WFN(json_key_free)(c);
}

// --- a printf into a game string ------------------------------------------------------------------
// ecx = the format, (string *out, va_list), `ret 8`: the text's length. The original asks the CRT for the length, makes
// room, has the text made, and gives the string a copy of it; the names, ids and paths a song's row is found by are
// made so.
void RC_WFN(string_format)(rc_ctx *c);
void RC_FN(string_format)(rc_ctx *c) {
  int md = mode();
  uint32_t sp = (uint32_t)c->r[4], out = rd(sp + 4), fmt = (uint32_t)c->r[1];
  char t[2048];
  int n = md && out && fmt ? w32_crt_format(t, sizeof t, fmt, rd(sp + 8)) : -1;
  if (n < 0 || md == 2) {
    RC_WFN(string_format)(c);
    if (md == 2) {
      uint32_t b = efd_str_begin(out), len = efd_str_end(out) - b;
      int same = n >= 0 && c->r[0] == (uint32_t)n && len == strnlen(t, (size_t)n) && !memcmp(RC32_H(b), t, len);
      checked(N_FORMAT, n >= 0, same);
    }
    return;
  }
  w32_fence_write();
  efd_str_assign(c, out, t, (uint32_t)strnlen(t, (size_t)n));
  w32_guest_ret(c, (uint32_t)n, 8);
}

// --- a song's record by a lesson's key ------------------------------------------------------------
// record_by_etude: stdcall (JSON **out, JSON *lesson), the lesson's reference its to let go: the "Attributes" of the
// first song of the manifests' headers whose "SongKey" is the lesson's "EtudeKey", with a reference; null when there is
// none. Lessons asks for each lesson's, over every song. The original makes a list of the songs for each question (a
// reference to every one) and reads each one's key into a string of its own.
void RC_WFN(record_by_etude)(rc_ctx *c);
static uint32_t record_find(rc_ctx *c, uint32_t lesson, uint32_t *headers) {
  jv_name ek = jv_name_of("EtudeKey");
  uint32_t manifests = rd(RC_ADDR(tone_context));
  const char *key;
  *headers = 0;
  if (!lesson || !manifests) return JV_NOT_KNOWN;
  int r = jv_text(lesson, &ek, &key);
  if (r < 0) return JV_NOT_KNOWN;
  if (!r || !*key) return 0;
  uint64_t esp = c->r[4];
  uint32_t slot = guest_slot(c, 4);
  rc32_call(c, RC_ADDR(manifest_songs), (uint32_t[]){manifests, slot, 1}, 3, 0, 0, 0);
  uint32_t list = *headers = rd(slot);
  c->r[4] = esp;
  return list ? jv_song_of_key(list, key) : JV_NOT_KNOWN;
}
void RC_FN(record_by_etude)(rc_ctx *c) {
  int md = mode();
  uint32_t sp = (uint32_t)c->r[4], out = rd(sp + 4), lesson = rd(sp + 8), headers = 0;
  uint32_t found = md ? record_find(c, lesson, &headers) : JV_NOT_KNOWN;
  w32_fence_read();
  if (md != 2 && found != JV_NOT_KNOWN) {
    if (found) node_call(c, found, RC_SLOT(json_node_add_ref));
    w32_fence_write();
    w32_wr32(out, found);
  }
  if (headers) node_call(c, headers, RC_SLOT(json_node_release));
  if (md == 2 || found == JV_NOT_KNOWN) {
    RC_WFN(record_by_etude)(c);
    if (md == 2) checked(N_RECORD, found != JV_NOT_KNOWN, rd(out) == found);
    return;
  }
  node_call(c, lesson, RC_SLOT(json_node_release));
  w32_guest_ret(c, out, 8);
}

// --- a tuning's name ------------------------------------------------------------------------------
// tuning_name: ecx = where the name goes, edx = and once more, cdecl (JSON *tuning, int cents), the tuning's reference
// its to let go. The name is the "UIName" of the first of the manifests' "TuningDefinitions" whose "Strings" (string0,
// string1 ...) are the tuning's; with none, the text for a custom tuning. The list of songs asks once or twice for each
// of them. With cents the name has the pitch after it: the game's own makes that.
void RC_WFN(tuning_name)(rc_ctx *c);
// A mod's hook on a mid point inside the original (names/mids.list: Seven-String Guitar's two) needs the original to
// run. The points' switches are fixed before the game starts.
static int tuning_has_mids(void) {
  static int on = -1;
  if (on >= 0) return on;
  int any = 0, k = 0;
  for (const rc_mid_name *m = rc_target_mids; m->name; m++, k++)
    if (!strcmp(m->name, "seven_tj") || !strcmp(m->name, "seven_tj_ret")) any |= rc_mid_on[k];
  return on = any;
}
void RC_FN(tuning_name)(rc_ctx *c) {
  int md = tuning_has_mids() ? 0 : mode(), r = -1;
  uint32_t sp = (uint32_t)c->r[4], out = (uint32_t)c->r[1], again = (uint32_t)c->r[2], tuning = rd(sp + 4), doc = 0;
  uint32_t manifests = rd(RC_ADDR(tone_context));
  const char *text = 0;
  uint64_t esp = c->r[4];
  if (md && manifests && tuning && !rd(sp + 8)) {
    uint32_t slot = guest_slot(c, 4);
    c->r[0] = manifests;
    rc32_call(c, RC_ADDR(manifest_document), &slot, 1, 0, 0, 0);
    if ((doc = rd(slot))) r = jv_tuning_name(doc, tuning, &text);
    c->r[4] = esp;
    w32_fence_read();
  }
  char own[256];
  if (r > 0 && strlen(text) < sizeof own) strcpy(own, text);  // (the document's reference goes before it is compared)
  else if (r > 0) r = -1;
  if (r >= 0 && md != 2) {
    w32_fence_write();
    if (r) {
      efd_str_assign(c, out, own, (uint32_t)strlen(own));
      if (again != out) efd_str_assign(c, again, own, (uint32_t)strlen(own));
    } else {  // the text for a custom tuning, in the player's language
      uint32_t g = guest_slot(c, EFD_STR_SIZE);
      uint32_t args[] = {rd(RC_ADDR(service_holder)), 1, RC_ADDR(text_custom_tuning)};
      rc32_call(c, RC_ADDR(localize_texts), args, 3, g, 0, 0);
      uint32_t b = efd_str_begin(g), n = efd_str_end(g) - b;
      efd_str_assign(c, again, text_at(b), n);
      if (again != out) efd_str_assign(c, out, text_at(b), n);
      rc32_call(c, RC_ADDR(efd_str_destroy), 0, 0, g, 0, 0);
      c->r[4] = esp;
    }
  }
  if (doc) node_call(c, doc, RC_SLOT(json_node_release));
  if (r < 0 || md == 2) {
    c->r[1] = out;
    c->r[2] = again;
    RC_WFN(tuning_name)(c);
    if (md == 2) {
      uint32_t a = efd_str_begin(out), b = efd_str_begin(again);
      int same = !strcmp(text_at(a), text_at(b)) && (r <= 0 || !strcmp(text_at(a), own));
      checked(N_TUNING, r >= 0, r < 0 || same);
    }
    return;
  }
  node_call(c, tuning, RC_SLOT(json_node_release));
  w32_guest_ret(c, (uint32_t)c->r[0], 0);
}

// --- the profile's text ---------------------------------------------------------------------------
// profile_text: ecx = the string, edx = the database, stdcall (int player): the player's entry (profile_of_player, a
// hook point: called as the game calls it), then an object of a copy of each member the database lists, printed into
// the string a token at a time and let go. Here the members are printed from where they are, in the order the copy has
// them, as each kind of value prints itself (json_object_print, _array_, _number_, _string_ and the rest).
void RC_WFN(profile_text)(rc_ctx *c);
void RC_FN(profile_text)(rc_ctx *c) {
  int md = mode(), known = 0;
  uint32_t sp = (uint32_t)c->r[4], out = (uint32_t)c->r[1], database = (uint32_t)c->r[2];
  jv_sink o = {0};
  if (md) {
    uint64_t esp = c->r[4];
    uint32_t slot = guest_slot(c, 4);
    c->r[0] = database;
    rc32_call(c, RC_ADDR(profile_of_player), (uint32_t[]){slot, rd(sp + 4)}, 2, 0, 0, 0);
    uint32_t entry = rd(slot);
    known = w32_crt_plain() && jv_print_members(database + RC_OFF(profile_members), entry, &o);
    w32_fence_read();
    if (entry) node_call(c, entry, RC_SLOT(json_node_release));
    c->r[4] = esp;
  }
  if (!known || md == 2) {
    uint32_t was = efd_str_end(out) - efd_str_begin(out);
    c->r[1] = out;
    c->r[2] = database;
    RC_WFN(profile_text)(c);
    if (md == 2) {
      uint32_t b = efd_str_begin(out) + was, n = efd_str_end(out) - b;
      checked(N_PROFILE, known, !known || (n == o.n && !memcmp(RC32_H(b), o.p, n)));
    }
  } else {
    w32_fence_write();
    efd_str_append(c, out, o.p, (uint32_t)o.n);
    w32_guest_ret(c, (uint32_t)c->r[0], 4);
  }
  free(o.p);
}
