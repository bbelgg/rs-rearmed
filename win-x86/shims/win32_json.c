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
// The values (tools/targets/win-x86: json_*): a vtable, a reference count, and by kind
//   object   members in a deque sorted by the key's hash, then its text: {key, value} pairs, two a block
//   array    a vector of values                 string   a pointer to an interned text
//   number   a double                           null, true and false
// and a reference to another value, which a look-up follows. What a value is, it says by its vtable: a slot for each
// kind answers itself or null, by two functions every kind shares. A slot with any other function, or a kind not known
// here, makes the whole call the game's own.
//
// Every read here is one the game's code makes too, on the same thread and with the same locks (none: the game's
// threads keep off each other's trees). A reference the original took and gave back before it returned is not taken
// here: nothing on this thread lets the value go in between.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc_abi.h"
#include "rc_mid.h"
#include "win32_efd.h"

extern const rc_mid_name rc_target_mids[];  // rc_target.c

#define NOT_KNOWN 0xffffffffu  // no guest address: the answer is the game's own code's to give

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline const char *text_at(uint32_t g) { return (const char *)RC32_H(g); }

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

// --- values ---------------------------------------------------------------------------------------
// What the value says of itself as a kind, by its vtable's slot for that kind: itself, 0, or NOT_KNOWN
static inline uint32_t as(uint32_t v, uint32_t slot) {
  uint32_t f = rd(rd(v) + 4 * slot);
  return f == RC_ADDR(json_answer_none) ? 0 : f == RC_ADDR(json_answer_self) ? v : NOT_KNOWN;
}
// The value a reference is for (0: none), any other value itself, or NOT_KNOWN
static inline uint32_t unwrap(uint32_t v) {
  uint32_t w = as(v, RC_SLOT(json_node_unwrap));
  if (!w) return v;
  if (w == NOT_KNOWN) return w;
  uint32_t n = rd(rd(w + RC_OFF(json_wrapped_ref)) + RC_OFF(json_ref_node));
  return n ? n : rd(w + RC_OFF(json_wrapped_node));
}
// An object's members: a deque of {key, value}, two pairs a block, `first` counted from the first block
typedef struct { uint32_t map, blocks, first, n; } members;
static inline members members_of(uint32_t obj) {
  uint32_t d = obj + RC_OFF(json_object_members);
  return (members){rd(d + 4), rd(d + 8), rd(d + 12), rd(d + 16)};
}
static inline uint32_t member_at(const members *m, uint32_t k) {
  uint32_t at = m->first + k, b = at >> 1;
  if (m->blocks <= b) b -= m->blocks;
  return rd(m->map + 4 * b) + 8 * (at & 1);
}
// A key: its text (a game string), the text's hash and the count of its references
#define KEY_HASH EFD_STR_SIZE
#define KEY_REFS (EFD_STR_SIZE + 4)
static inline const char *key_text(uint32_t key) { return text_at(efd_str_begin(key)); }

typedef struct { const char *s; uint32_t n, hash; } name;
static inline name name_of(const char *s) {
  uint32_t h = 0x811c9dc5u, n = 0;
  for (; s[n]; n++) h = h * 0x1000193u ^ (uint32_t)(int32_t)(int8_t)s[n];
  return (name){s, n, h};
}

// The member of an object by name: its value, 0 for none, or NOT_KNOWN. A song's record has the members the last
// one had, so the place the name was last found at is looked at first: an object has a name once, so a pair with that
// name is the one the search would come to.
static uint32_t member(uint32_t obj, const name *nm) {
  static uint16_t seen[256];
  members m = members_of(obj);
  uint32_t hint = __atomic_load_n(&seen[(uint8_t)(nm->hash ^ nm->hash >> 13)], __ATOMIC_RELAXED), at = 0, v = 0;
  if (hint < m.n) {
    uint32_t e = member_at(&m, hint), k = rd(e);
    if (k && rd(k + KEY_HASH) == nm->hash && !strcmp(key_text(k), nm->s)) {
      v = rd(e + 4);
      return v ? unwrap(v) : NOT_KNOWN;
    }
  }
  for (uint32_t left = m.n; left;) {  // the first that is not before the name
    uint32_t half = left / 2, k = rd(member_at(&m, at + half));
    if (!k) return NOT_KNOWN;
    uint32_t kh = rd(k + KEY_HASH);
    if (kh != nm->hash ? kh < nm->hash : strcmp(key_text(k), nm->s) < 0) at += half + 1, left -= half + 1;
    else left = half;
  }
  if (at == m.n) return 0;
  uint32_t e = member_at(&m, at), k = rd(e);
  if (!k) return NOT_KNOWN;
  if (rd(k + KEY_HASH) != nm->hash || strcmp(key_text(k), nm->s)) return 0;
  __atomic_store_n(&seen[(uint8_t)(nm->hash ^ nm->hash >> 13)], (uint16_t)at, __ATOMIC_RELAXED);
  v = rd(e + 4);
  return v ? unwrap(v) : NOT_KNOWN;
}
// The member of any value, as its own slot answers it: an object's by name
static inline uint32_t find(uint32_t v, const name *nm) {
  uint32_t o = as(v, RC_SLOT(json_node_object));
  uint32_t get = rd(rd(v) + 4 * RC_SLOT(json_node_member));
  return o && o != NOT_KNOWN && get == RC_ADDR(json_object_member) ? member(o, nm) : NOT_KNOWN;
}
// An object's text of that name: 1 with it, 0 for none (json_get_text), or -1 not known
static int text_of(uint32_t obj, const name *nm, const char **t) {
  uint32_t v = find(obj, nm);
  if (v == NOT_KNOWN) return -1;
  if (!v) return 0;
  uint32_t s = as(v, RC_SLOT(json_node_string));
  if (s == NOT_KNOWN) return -1;
  if (!s) return 0;
  uint32_t p = rd(s + RC_OFF(json_string_text));
  if (!p) return -1;
  *t = key_text(p);
  return 1;
}

// --- an object's members, or an array's values, in turn ---------------------------------------------
typedef struct { members m; uint32_t items, n, k; } each;
static int each_of(uint32_t v, each *e) {
  uint32_t lists = rd(rd(v) + 4 * RC_SLOT(json_node_members));
  e->k = 0;
  if (lists == RC_ADDR(json_object_list)) {
    e->m = members_of(v);
    e->n = e->m.n;
    e->items = 0;
  } else if (lists == RC_ADDR(json_array_list)) {
    e->items = rd(v + RC_OFF(json_array_items));
    e->n = (rd(v + RC_OFF(json_array_items) + 4) - e->items) / 4;
  } else {
    return 0;
  }
  return 1;
}
static inline uint32_t each_next(each *e) {
  uint32_t v = e->items ? rd(e->items + 4 * e->k) : rd(member_at(&e->m, e->k) + 4);
  e->k++;
  return v ? unwrap(v) : NOT_KNOWN;
}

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
  uint32_t v = NOT_KNOWN;
  if (md) {
    const char *s = text_at(rd((uint32_t)c->r[4] + 4));
    if (!strchr(s, '.')) {
      name nm = name_of(s);
      v = member((uint32_t)c->r[1], &nm);
      w32_fence_read();
    }
  }
  if (__builtin_expect(md == 2, 0)) {
    own(c);
    checked(N_MEMBER, v != NOT_KNOWN, (uint32_t)c->r[0] == v);
  } else if (v == NOT_KNOWN) {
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
static inline uint64_t *pair_at(const members *m, uint32_t k) { return (uint64_t *)RC32_H(member_at(m, k)); }
static void turn(const members *m, uint32_t middle) {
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
  members m = {rd(d + 4), rd(d + 8), first, rd(sp + 0x18) - first};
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
    name n = name_of(text_at(nm));
    r = text_of(obj, &n, &t);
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
  each e;
  if (!array || rd(array) != RC_ADDR(json_array_vtable) || !each_of(array, &e)) return -1;
  const char *t = text_at(efd_str_begin(s));
  uint32_t n = efd_str_len(s);
  while (e.k < e.n) {
    uint32_t v = each_next(&e);
    if (!v) continue;
    if (v == NOT_KNOWN || !(v = as(v, RC_SLOT(json_node_string))) || v == NOT_KNOWN) return -1;
    if (!(v = rd(v + RC_OFF(json_string_text)))) return -1;
    const char *x = key_text(v);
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
static uint32_t stats_find(uint32_t entry, const uint8_t *id) {
  static const char hex[] = "0123456789ABCDEF", stats[] = "Stats", songs[] = "Songs";
  static const uint8_t order[16] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
  char t[33];
  for (int k = 0; k < 16; k++) t[2 * k] = hex[id[order[k]] >> 4], t[2 * k + 1] = hex[id[order[k]] & 15];
  t[32] = 0;
  name nm[3] = {name_of(stats), name_of(songs), name_of(t)};
  uint32_t v = entry;
  for (int k = 0; v && k < 3; k++) {
    if ((v = find(v, &nm[k])) == NOT_KNOWN) return v;
    if (v && (v = as(v, RC_SLOT(json_node_object))) == NOT_KNOWN) return v;
  }
  return v;
}
void RC_FN(song_stats_of)(rc_ctx *c) {
  int md = mode();
  uint32_t sp = (uint32_t)c->r[4], out = rd(sp + 4), id = (uint32_t)c->r[2], ecx = (uint32_t)c->r[1], v = NOT_KNOWN;
  if (md && !(ecx & 0xff) && id) {
    uint64_t esp = c->r[4];
    uint32_t slot = guest_slot(c, 4);
    c->r[0] = rd(RC_ADDR(tone_context));
    rc32_call(c, RC_ADDR(profile_of_player), (uint32_t[]){slot, rd(sp + 8)}, 2, 0, 0, 0);
    uint32_t entry = rd(slot);
    c->r[4] = esp;
    v = entry ? stats_find(entry, RC32_H(id)) : 0;
    w32_fence_read();
    if (v && v != NOT_KNOWN && md == 1) node_call(c, v, RC_SLOT(json_node_add_ref));
    if (entry) node_call(c, entry, RC_SLOT(json_node_release));
  }
  if (v == NOT_KNOWN || md == 2) {
    c->r[1] = ecx;
    c->r[2] = id;
    RC_WFN(song_stats_of)(c);
    if (md == 2) checked(N_STATS, v != NOT_KNOWN, v == rd(out));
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
  if (key) __atomic_fetch_add((uint32_t *)RC32_H(key + KEY_REFS), 1, __ATOMIC_SEQ_CST);
  keys_unlock(l);
  return key;
}
void RC_WFN(json_key_intern)(rc_ctx *c);
void RC_FN(json_key_intern)(rc_ctx *c) {
  int md = mode();
  uint32_t out = rd((uint32_t)c->r[4] + 4), key = 0;
  if (md) {
    name nm = name_of(text_at((uint32_t)c->r[1]));
    key = key_take(c, nm.s, nm.n, nm.hash);
  }
  if (!key || md == 2) {
    RC_WFN(json_key_intern)(c);
    if (md == 2) {
      checked(N_KEY, key != 0, rd(out) == key);
      // (ours: the original has its own)
      if (key) __atomic_fetch_sub((uint32_t *)RC32_H(key + KEY_REFS), 1, __ATOMIC_SEQ_CST);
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
      if (key) __atomic_fetch_sub((uint32_t *)RC32_H(key + KEY_REFS), 1, __ATOMIC_SEQ_CST);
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
    uint32_t l = keys_lock(c), *refs = (uint32_t *)RC32_H(key + KEY_REFS), n = __atomic_load_n(refs, __ATOMIC_ACQUIRE);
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
  static const char attributes[] = "Attributes", song_key[] = "SongKey", etude_key[] = "EtudeKey";
  name at = name_of(attributes), sk = name_of(song_key), ek = name_of(etude_key);
  uint32_t manifests = rd(RC_ADDR(tone_context));
  const char *key, *k;
  *headers = 0;
  if (!lesson || !manifests) return NOT_KNOWN;
  int r = text_of(lesson, &ek, &key);
  if (r < 0) return NOT_KNOWN;
  if (!r || !*key) return 0;
  uint64_t esp = c->r[4];
  uint32_t slot = guest_slot(c, 4);
  rc32_call(c, RC_ADDR(manifest_songs), (uint32_t[]){manifests, slot, 1}, 3, 0, 0, 0);
  uint32_t list = *headers = rd(slot);
  c->r[4] = esp;
  each e;
  if (!list || !each_of(list, &e)) return NOT_KNOWN;
  size_t n = strlen(key) + 1;
  while (e.k < e.n) {
    uint32_t v = each_next(&e);
    if (!v) continue;  // a reference to nothing is not in the original's list
    if (v == NOT_KNOWN || (v = as(v, RC_SLOT(json_node_object))) == NOT_KNOWN) return NOT_KNOWN;
    if (!v) continue;
    if ((v = find(v, &at)) == NOT_KNOWN || (v && (v = as(v, RC_SLOT(json_node_object))) == NOT_KNOWN)) return NOT_KNOWN;
    if (!v) continue;
    if ((r = text_of(v, &sk, &k)) < 0) return NOT_KNOWN;
    if (r && !strncmp(k, key, n)) return v;
  }
  return 0;
}
void RC_FN(record_by_etude)(rc_ctx *c) {
  int md = mode();
  uint32_t sp = (uint32_t)c->r[4], out = rd(sp + 4), lesson = rd(sp + 8), headers = 0;
  uint32_t found = md ? record_find(c, lesson, &headers) : NOT_KNOWN;
  w32_fence_read();
  if (md != 2 && found != NOT_KNOWN) {
    if (found) node_call(c, found, RC_SLOT(json_node_add_ref));
    w32_fence_write();
    w32_wr32(out, found);
  }
  if (headers) node_call(c, headers, RC_SLOT(json_node_release));
  if (md == 2 || found == NOT_KNOWN) {
    RC_WFN(record_by_etude)(c);
    if (md == 2) checked(N_RECORD, found != NOT_KNOWN, rd(out) == found);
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
// v's number of that name into *n (left as it is where there is none), as the game's code truncates it: 0 not known
static int whole_of(uint32_t v, const name *nm, int32_t *n) {
  if ((v = find(v, nm)) == NOT_KNOWN) return 0;
  if (!v) return 1;
  if ((v = as(v, RC_SLOT(json_value_number))) == NOT_KNOWN) return 0;
  if (!v) return 1;
  double d;
  memcpy(&d, RC32_H(v + RC_OFF(json_number_value)), 8);
  if (!(d > -2147483648.0 && d < 2147483648.0)) return 0;
  *n = (int32_t)d;
  return 1;
}
// 1 with the definition's name, 0 when no definition has these strings, -1 not known
static int tuning_find(uint32_t doc, uint32_t tuning, const char **text) {
  static const char ui[] = "UIName", defs[] = "TuningDefinitions", strings[] = "Strings";
  char string_n[6][8];
  name un = name_of(ui), dn = name_of(defs), sn = name_of(strings), nm[6];
  each e;
  uint32_t list = find(doc, &dn);
  if (!list || list == NOT_KNOWN || !each_of(list, &e)) return -1;
  for (int k = 0; k < 6; k++) {
    memcpy(string_n[k], "string0", 8);
    string_n[k][6] += (char)k;
    nm[k] = name_of(string_n[k]);
  }
  int32_t its = 0, ours = 0;  // kept from one string, and one definition, to the next, as the original's two are
  while (e.k < e.n) {
    uint32_t v = each_next(&e), def, k = 0;
    if (!v) continue;
    if (v == NOT_KNOWN || (def = as(v, RC_SLOT(json_node_object))) == NOT_KNOWN) return -1;
    if (!def) continue;
    if ((v = find(def, &sn)) == NOT_KNOWN || (v && (v = as(v, RC_SLOT(json_node_object))) == NOT_KNOWN)) return -1;
    if (!v) continue;
    uint32_t n = members_of(v).n;
    if (n > 6) return -1;
    for (; k < n; k++) {
      if (!whole_of(v, &nm[k], &its) || !whole_of(tuning, &nm[k], &ours)) return -1;
      if (its != ours) break;
    }
    if (k < n) continue;
    int r = text_of(def, &un, text);
    if (!r) *text = "";
    return r < 0 ? -1 : 1;
  }
  return 0;
}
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
    if ((doc = rd(slot))) r = tuning_find(doc, tuning, &text);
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
typedef struct { char *p; size_t n, cap; int bad; } sink;
static __attribute__((noinline)) int sink_grow(sink *o, size_t n) {
  size_t cap = o->cap ? o->cap * 2 : 1u << 18;
  while (cap < o->n + n) cap *= 2;
  char *p = o->bad || cap > 1u << 30 ? 0 : realloc(o->p, cap);
  if (!p) return o->bad = 1, 0;
  o->p = p;
  o->cap = cap;
  return 1;
}
static inline char *room(sink *o, size_t n) { return o->n + n <= o->cap || sink_grow(o, n) ? o->p + o->n : 0; }
static inline void emit(sink *o, const char *s, size_t n) {
  char *p = room(o, n);
  if (p) memcpy(p, s, n), o->n += n;
}
#define EMIT(o, s) emit(o, s, sizeof s - 1)
// A member's name goes as it is. (Each token went through a count of its UTF-8 characters: ASCII alone is known here.)
static void emit_name(sink *o, const char *s) {
  size_t n = strlen(s);
  char *p = room(o, n + 5);
  if (!p) return;
  *p++ = '"';
  for (size_t k = 0; k < n; k++) {
    if ((signed char)s[k] < 0) o->bad = 1;
    p[k] = s[k];
  }
  memcpy(p + n, "\" : ", 4);
  o->n += n + 5;
}
// A text, as json_escape writes it: the eight characters with a letter of their own, and what is past ASCII by its
// byte's number (msvcr100's mbtowc in the "C" locale)
static void emit_text(sink *o, const char *s) {
  static const char hex[] = "0123456789ABCDEF";
  size_t n = strlen(s);
  char *p = room(o, 6 * n + 2);
  if (!p) return;
  char *q = p;
  *q++ = '"';
  for (size_t k = 0; k < n; k++) {
    uint8_t ch = (uint8_t)s[k];
    char e = ch == '"' ? '"' : ch == '\\' ? '\\' : ch == '/' ? '/' : ch == 8 ? 'b' : ch == 9 ? 't' : ch == 10 ? 'n' :
             ch == 12 ? 'f' : ch == 13 ? 'r' : 0;
    if (e) *q++ = '\\', *q++ = e;
    else if (ch < 0x80) *q++ = (char)ch;
    else *q++ = '\\', *q++ = 'u', *q++ = '0', *q++ = '0', *q++ = hex[ch >> 4], *q++ = hex[ch & 15];
  }
  *q++ = '"';
  o->n += (size_t)(q - p);
}
static void emit_value(sink *o, uint32_t v, int depth) {
  uint32_t vt = v ? rd(v) : 0;
  if (o->bad) return;
  if (vt == RC_ADDR(json_number_vtable)) {
    double d;
    memcpy(&d, RC32_H(v + RC_OFF(json_number_value)), 8);
    char *p = room(o, 1024);
    int n = p ? w32_crt_fixed6(d, p) : -1;
    if (n < 0) o->bad = 1;
    else o->n += (size_t)n;
  } else if (vt == RC_ADDR(json_string_vtable)) {
    uint32_t t = rd(v + RC_OFF(json_string_text));
    emit_text(o, t ? key_text(t) : "");
  } else if (vt == RC_ADDR(json_object_vtable) && depth < 64) {
    members m = members_of(v);
    EMIT(o, "{\n");
    for (uint32_t k = 0; k < m.n && !o->bad; k++) {
      uint32_t e = member_at(&m, k), key = rd(e);
      if (!key) o->bad = 1;
      else emit_name(o, key_text(key));
      emit_value(o, rd(e + 4), depth + 1);
      if (k + 1 < m.n) EMIT(o, ",\n");
      else EMIT(o, "\n");
    }
    EMIT(o, "}");
  } else if (vt == RC_ADDR(json_array_vtable) && depth < 64) {
    uint32_t p = rd(v + RC_OFF(json_array_items)), n = (rd(v + RC_OFF(json_array_items) + 4) - p) / 4;
    EMIT(o, "\n[\n");
    for (uint32_t k = 0; k < n && !o->bad; k++) {
      emit_value(o, rd(p + 4 * k), depth + 1);
      if (k + 1 < n) EMIT(o, ",\n");
      else EMIT(o, "\n");
    }
    EMIT(o, "]");
  } else if (vt == RC_ADDR(json_bool_vtable)) {
    if (*(uint8_t *)RC32_H(v + RC_OFF(json_bool_value))) EMIT(o, "true");
    else EMIT(o, "false");
  } else if (vt == RC_ADDR(json_null_vtable)) {
    EMIT(o, "null");
  } else {
    o->bad = 1;
  }
}
typedef struct { name nm; uint32_t v; } listed;
static int listed_cmp(const void *a, const void *b) {
  const name *x = &((const listed *)a)->nm, *y = &((const listed *)b)->nm;
  return x->hash != y->hash ? (x->hash < y->hash ? -1 : 1) : strcmp(x->s, y->s);
}
static int profile_print(uint32_t database, uint32_t entry, sink *o) {
  enum { MOST = 256 };
  listed l[MOST];
  uint32_t at = rd(database + RC_OFF(profile_members)), m = 0;
  uint32_t n = (rd(database + RC_OFF(profile_members) + 4) - at) / EFD_STR_SIZE;
  if (!entry || n > MOST || !w32_crt_plain()) return 0;
  for (uint32_t k = 0; k < n; k++) {
    const char *s = text_at(efd_str_begin(at + EFD_STR_SIZE * k));
    if (!*s || strchr(s, '.')) return 0;  // a path: the original makes an object for each part
    l[m].nm = name_of(s);
    if ((l[m].v = find(entry, &l[m].nm)) == NOT_KNOWN) return 0;
    if (l[m].v) m++;
  }
  qsort(l, m, sizeof *l, listed_cmp);
  for (uint32_t k = 1; k < m; k++)
    if (!listed_cmp(&l[k - 1], &l[k])) return 0;
  EMIT(o, "{\n");
  for (uint32_t k = 0; k < m; k++) {
    emit_name(o, l[k].nm.s);
    emit_value(o, l[k].v, 0);
    if (k + 1 < m) EMIT(o, ",\n");
    else EMIT(o, "\n");
  }
  EMIT(o, "}");
  return !o->bad;
}
void RC_WFN(profile_text)(rc_ctx *c);
void RC_FN(profile_text)(rc_ctx *c) {
  int md = mode(), known = 0;
  uint32_t sp = (uint32_t)c->r[4], out = (uint32_t)c->r[1], database = (uint32_t)c->r[2];
  sink o = {0};
  if (md) {
    uint64_t esp = c->r[4];
    uint32_t slot = guest_slot(c, 4);
    c->r[0] = database;
    rc32_call(c, RC_ADDR(profile_of_player), (uint32_t[]){slot, rd(sp + 4)}, 2, 0, 0, 0);
    uint32_t entry = rd(slot);
    known = profile_print(database, entry, &o);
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
