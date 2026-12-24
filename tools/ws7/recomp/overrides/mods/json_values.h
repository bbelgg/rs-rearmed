// The games' JSON values read in place, for the native JSON of both: Learn & Play's (win-x86/shims/win32_json.c) and
// the Mac game's on Linux (overrides/src/json_glue.c). The games have one JSON library, so the rules are here once;
// what differs is the word (32 or 64 bits), the two C++ libraries' deques, and how a value says what it is.
//
// The values (tools/targets: json_*): a vtable, a reference count, and by kind
//   object   members in a deque sorted by the key's hash, then its text: {key, value} pairs
//   array    a vector of values                 string   a pointer to an interned text
//   number   a double                           null, true and false
// and a reference to another value, which a look-up follows. A key is a game string, then its hash (FNV, in a word of
// the game's) and the count of its references.
//
// Everything here only reads, but jv_move_on. For a value of a kind not known here the answer is JV_NOT_KNOWN, and the
// caller leaves the whole question to the game's own code.
#ifndef JSON_VALUES_H
#define JSON_VALUES_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc_abi.h"

#ifdef RC_TARGET_ABI_WIN32
typedef uint32_t jv;  // a value, or any other address of the game's; 0 for none
typedef int32_t jv_signed;
#define JV_AT(name) ((jv)RC_ADDR(name))  // a function's or a global's place in the game, as the game's pointers have it
#else
typedef uint64_t jv;
typedef int64_t jv_signed;
#define JV_AT(name) RC_GA(name)
#endif
#define JV_NOT_KNOWN ((jv)-1)  // no address of the game's

static inline jv jv_rd(jv at) {
  jv v;
  memcpy(&v, RC_HOST(at), sizeof v);
  return v;
}
static inline const char *jv_chars(jv at) { return (const char *)RC_HOST(at); }

// --- the game's small string ---------------------------------------------------------------------------------------
// 16 bytes of its own or a block's address, then the end of the text, then the end of the room: where that points at
// the word before it, the text is in the string itself.
#define JV_STR_SIZE ((jv)(16 + 2 * sizeof(jv)))
static inline jv jv_str_begin(jv s) { return jv_rd(s + 16 + (jv)sizeof(jv)) == s + 16 ? s : jv_rd(s); }
static inline jv jv_str_end(jv s) { return jv_rd(s + 16); }

// --- what a value is ------------------------------------------------------------------------------------------------
// jv_object, jv_string, jv_number, jv_reference: the value itself where it is one, 0 where it is another kind, or
// JV_NOT_KNOWN.
#ifdef RC_TARGET_ABI_WIN32
// It says so by its vtable's slot for that kind: two functions every kind shares answer them all. A slot with any
// other function is not known here.
static inline jv jv_as(jv v, jv slot) {
  jv f = jv_rd(jv_rd(v) + (jv)sizeof(jv) * slot);
  return f == JV_AT(json_answer_none) ? 0 : f == JV_AT(json_answer_self) ? v : JV_NOT_KNOWN;
}
static inline jv jv_object(jv v) { return jv_as(v, RC_SLOT(json_node_object)); }
static inline jv jv_string(jv v) { return jv_as(v, RC_SLOT(json_node_string)); }
static inline jv jv_number(jv v) { return jv_as(v, RC_SLOT(json_value_number)); }
static inline jv jv_reference(jv v) { return jv_as(v, RC_SLOT(json_node_unwrap)); }
// 1 for an object whose members are found as here, 2 for an array whose values are, by the functions they have for it
static inline int jv_holds(jv v) {
  jv t = jv_rd(v), lists = jv_rd(t + (jv)sizeof(jv) * RC_SLOT(json_node_members));
  if (lists == JV_AT(json_array_list)) return 2;
  return lists == JV_AT(json_object_list) &&
         jv_rd(t + (jv)sizeof(jv) * RC_SLOT(json_node_member)) == JV_AT(json_object_member);
}
#else
// Each class has functions of its own for those slots here, all with the same two answers: so a value is told by its
// vtable's address.
static inline jv jv_is(jv v, uint64_t vtable) {
  jv t = jv_rd(v);
  if (t == vtable) return v;
  return t == JV_AT(json_object_vtable) || t == JV_AT(json_string_vtable) || t == JV_AT(json_number_vtable) ||
                 t == JV_AT(json_array_vtable) || t == JV_AT(json_bool_vtable) || t == JV_AT(json_null_vtable)
             ? 0 : JV_NOT_KNOWN;
}
static inline jv jv_object(jv v) { return jv_is(v, JV_AT(json_object_vtable)); }
static inline jv jv_string(jv v) { return jv_is(v, JV_AT(json_string_vtable)); }
static inline jv jv_number(jv v) { return jv_is(v, JV_AT(json_number_vtable)); }
static inline jv jv_reference(jv v) { return jv_is(v, JV_AT(json_reference_vtable)); }
static inline int jv_holds(jv v) {
  jv t = jv_rd(v);
  return t == JV_AT(json_object_vtable) ? 1 : t == JV_AT(json_array_vtable) ? 2 : 0;
}
#endif
// The value a reference is for (0: none), any other value itself, or JV_NOT_KNOWN
static inline jv jv_unwrap(jv v) {
  jv w = jv_reference(v);
  if (!w) return v;
  if (w == JV_NOT_KNOWN) return w;
  jv n = jv_rd(jv_rd(w + RC_OFF(json_wrapped_ref)) + RC_OFF(json_ref_node));
  return n ? n : jv_rd(w + RC_OFF(json_wrapped_node));
}

// --- keys -----------------------------------------------------------------------------------------------------------
#define JV_KEY_HASH JV_STR_SIZE
#define JV_KEY_REFS (JV_STR_SIZE + (jv)sizeof(jv))
static inline const char *jv_key_text(jv key) { return jv_chars(jv_str_begin(key)); }
static inline jv jv_hash_of(const char *s, size_t n) {
  jv h = 0x811c9dc5u;
  for (size_t k = 0; k < n; k++) h = h * 0x1000193u ^ (jv)(jv_signed)(int8_t)s[k];
  return h;
}
typedef struct { const char *s; uint32_t n; jv hash; } jv_name;
static inline jv_name jv_name_of(const char *s) {
  jv h = 0x811c9dc5u;
  uint32_t n = 0;
  for (; s[n]; n++) h = h * 0x1000193u ^ (jv)(jv_signed)(int8_t)s[n];
  return (jv_name){s, n, h};
}

// --- an object's members ----------------------------------------------------------------------------------------------
// The deque: a map of blocks, and the first pair and their number counted in pairs. A block has two (the 32-bit game's
// C++ library) or 32 (the Mac's).
typedef struct { jv map, blocks, first, n; } jv_members;
#ifdef RC_TARGET_ABI_WIN32
#define JV_BLOCK_SHIFT 1
// (a proxy, the map, how many blocks it has room for, as it goes round, the first pair and their number)
static inline jv_members jv_members_of(jv obj) {
  jv d = obj + RC_OFF(json_object_members);
  return (jv_members){jv_rd(d + 4), jv_rd(d + 8), jv_rd(d + 12), jv_rd(d + 16)};
}
#else
#define JV_BLOCK_SHIFT 5
// (the map, its size, then two places {pair, its block, the block's end, its place in the map}: the first and the end)
static inline jv_members jv_members_of(jv obj) {
  jv d = obj + RC_OFF(json_object_members), map = jv_rd(d + 0x28), blocks = (jv_rd(d + 0x48) - map) >> 3;
  jv first = (jv_rd(d + 0x10) - jv_rd(d + 0x18)) >> 4;
  jv end = (blocks << JV_BLOCK_SHIFT) + ((jv_rd(d + 0x30) - jv_rd(d + 0x38)) >> 4);
  return (jv_members){map, (jv)-1, first, end - first};
}
#endif
// The place of a pair: its key there, its value after it
static inline jv jv_member_at(const jv_members *m, jv k) {
  jv at = m->first + k, b = at >> JV_BLOCK_SHIFT;
  if (m->blocks <= b) b -= m->blocks;
  return jv_rd(m->map + (jv)sizeof(jv) * b) + 2 * (jv)sizeof(jv) * (at & ((1u << JV_BLOCK_SHIFT) - 1));
}
static inline jv jv_pair_value(jv pair) { return jv_rd(pair + (jv)sizeof(jv)); }
// N pairs moved by one place as they are: those at 0 to N-1 to 1 to N (UP), or back. A new member goes in at an end of
// the deque, and all between that and its place move so. The games do it a pair at a time, with the counts of a key and
// a value up and down for each: for an object of thousands (a player's songs, the songs' headers) that was the longest
// part of reading it. The counts are the caller's, of what is there once more or less.
static inline void jv_move_on(const jv_members *m, jv n, int up) {
  enum { MOST = 1 << JV_BLOCK_SHIFT, PAIR = 2 * sizeof(jv) };
  for (jv left = n; left;) {
    jv to = up ? left : n - left, in = (m->first + to) & (MOST - 1), run = up ? in : MOST - 1 - in;  // within one block
    uint8_t *p = RC_HOST(jv_member_at(m, to));
    if (run > left) run = left;
    if (!run) memcpy(p, RC_HOST(jv_member_at(m, up ? to - 1 : to + 1)), PAIR), run = 1;
    else if (up) memmove(p - (run - 1) * PAIR, p - run * PAIR, run * PAIR);
    else memmove(p, p + PAIR, run * PAIR);
    left -= run;
  }
}

// The member of an object by name: its value, 0 for none, or JV_NOT_KNOWN. A song's record has the members the last
// one had, so the place the name was last found at is looked at first. (The parser takes a name twice, and the search
// comes to the first of the two.)
static jv jv_member(jv obj, const jv_name *nm) {
  static uint16_t seen[256];
  jv_members m = jv_members_of(obj);
  uint8_t slot = (uint8_t)(nm->hash ^ nm->hash >> 13);
  jv hint = __atomic_load_n(&seen[slot], __ATOMIC_RELAXED), at = 0, v = 0;
  if (hint < m.n) {
    jv e = jv_member_at(&m, hint), k = jv_rd(e);
    if (k && jv_rd(k + JV_KEY_HASH) == nm->hash && !strcmp(jv_key_text(k), nm->s) &&
        (!hint || jv_rd(jv_member_at(&m, hint - 1)) != k)) {
      v = jv_pair_value(e);
      return v ? jv_unwrap(v) : JV_NOT_KNOWN;
    }
  }
  for (jv left = m.n; left;) {  // the first that is not before the name
    jv half = left / 2, k = jv_rd(jv_member_at(&m, at + half));
    if (!k) return JV_NOT_KNOWN;
    jv kh = jv_rd(k + JV_KEY_HASH);
    if (kh != nm->hash ? kh < nm->hash : strcmp(jv_key_text(k), nm->s) < 0) at += half + 1, left -= half + 1;
    else left = half;
  }
  if (at == m.n) return 0;
  jv e = jv_member_at(&m, at), k = jv_rd(e);
  if (!k) return JV_NOT_KNOWN;
  if (jv_rd(k + JV_KEY_HASH) != nm->hash || strcmp(jv_key_text(k), nm->s)) return 0;
  __atomic_store_n(&seen[slot], (uint16_t)at, __ATOMIC_RELAXED);
  v = jv_pair_value(e);
  return v ? jv_unwrap(v) : JV_NOT_KNOWN;
}
// The member of any value, as its own slot answers it: an object's by name
static inline jv jv_find(jv v, const jv_name *nm) {
  jv o = jv_object(v);
  return o && o != JV_NOT_KNOWN && jv_holds(v) == 1 ? jv_member(o, nm) : JV_NOT_KNOWN;
}
// An object's text of that name: 1 with it, 0 for none (json_get_text), or -1 not known
static int jv_text(jv obj, const jv_name *nm, const char **t) {
  jv v = jv_find(obj, nm);
  if (v == JV_NOT_KNOWN) return -1;
  if (!v) return 0;
  jv s = jv_string(v);
  if (s == JV_NOT_KNOWN) return -1;
  if (!s) return 0;
  jv p = jv_rd(s + RC_OFF(json_string_text));
  if (!p) return -1;
  *t = jv_key_text(p);
  return 1;
}

// --- an object's members, or an array's values, in turn ------------------------------------------------------------
typedef struct { jv_members m; jv items, n, k; } jv_each;
static int jv_each_of(jv v, jv_each *e) {
  int kind = jv_holds(v);
  e->k = 0;
  if (kind == 1) {
    e->m = jv_members_of(v);
    e->n = e->m.n;
    e->items = 0;
  } else if (kind == 2) {
    e->items = jv_rd(v + RC_OFF(json_array_items));
    e->n = (jv_rd(v + RC_OFF(json_array_items) + (jv)sizeof(jv)) - e->items) / (jv)sizeof(jv);
  } else {
    return 0;
  }
  return 1;
}
static inline jv jv_each_next(jv_each *e) {
  jv v = e->items ? jv_rd(e->items + (jv)sizeof(jv) * e->k) : jv_pair_value(jv_member_at(&e->m, e->k));
  e->k++;
  return v ? jv_unwrap(v) : JV_NOT_KNOWN;
}

// --- what the menus look for in them --------------------------------------------------------------------------------
// A player's record of a song: "Stats" / "Songs" / <the song's id, 16 bytes, in hexadecimal> of the player's ENTRY, and
// of that the member PART where one is asked for. The value, 0 for none, or JV_NOT_KNOWN.
static jv jv_song_stats(jv entry, const uint8_t *id, const char *part) {
  static const char hex[] = "0123456789ABCDEF";
  static const uint8_t order[16] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
  char t[33];
  for (int k = 0; k < 16; k++) t[2 * k] = hex[id[order[k]] >> 4], t[2 * k + 1] = hex[id[order[k]] & 15];
  t[32] = 0;
  const char *path[] = {"Stats", "Songs", t, part};
  jv v = entry;
  for (int k = 0; v && k < 4 && path[k]; k++) {
    jv_name nm = jv_name_of(path[k]);
    if ((v = jv_find(v, &nm)) == JV_NOT_KNOWN) return v;
    if (v && (v = jv_object(v)) == JV_NOT_KNOWN) return v;
  }
  return v;
}
// One of a list's songs: its "Attributes", and their "SongKey" into *KEY (0: it has none). 0 for one that is no song, or
// JV_NOT_KNOWN
static jv jv_song_at(jv_each *e, jv k, const jv_name *at, const jv_name *sk, const char **key) {
  *key = 0;
  e->k = k;
  jv v = jv_each_next(e);
  if (!v || v == JV_NOT_KNOWN) return v;  // (a reference to nothing is not in the original's list)
  if (!(v = jv_object(v)) || v == JV_NOT_KNOWN) return v;
  if (!(v = jv_find(v, at)) || v == JV_NOT_KNOWN) return v;
  if (!(v = jv_object(v)) || v == JV_NOT_KNOWN) return v;
  return jv_text(v, sk, key) < 0 ? JV_NOT_KNOWN : v;
}
// The "Attributes" of the first of a list's songs whose "SongKey" is KEY, a text of the game's: the value, 0 for none, or
// JV_NOT_KNOWN. Lessons asks for all of its lessons in one go, so the places of the keys passed on the way are kept that
// long (a text is there once, and its place says which it is). They only say where to look first: what is there is read
// again, and for a key that isn't among them the rest of the songs are looked through.
static jv jv_song_of_key(jv list, const char *key) {
  enum { KEPT_MS = 250 };
  static struct { jv list, at, first, n, upto; size_t room; const char **key; int64_t since; char busy; } seen;
  jv_each e;
  if (!jv_each_of(list, &e)) return JV_NOT_KNOWN;
  const jv at = e.items ? e.items : e.m.map, first = e.items ? 0 : e.m.first;
  const int mine = !__atomic_test_and_set(&seen.busy, __ATOMIC_ACQUIRE);  // (one thread's at a time)
  const jv_name an = jv_name_of("Attributes"), sn = jv_name_of("SongKey");
  const char *its;
  jv v = 0, k = 0;
  if (mine) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    const int64_t now = (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
    if (seen.list != list || seen.at != at || seen.first != first || seen.n != e.n || now - seen.since > KEPT_MS) {
      if (seen.room < e.n) free(seen.key), seen.key = malloc((seen.room = e.n + 1000) * sizeof *seen.key);
      if (!seen.key) seen.room = 0;
      seen.list = list, seen.at = at, seen.first = first, seen.n = e.n, seen.upto = 0, seen.since = now;
    }
    while (k < seen.upto && seen.key[k] != key) k++;
    if (k < seen.upto) {
      v = jv_song_at(&e, k, &an, &sn, &its);
      if (!v || v == JV_NOT_KNOWN || its != key) seen.upto = k = 0, v = 0;
    }
  }
  for (; !v && k < e.n; k++) {
    v = jv_song_at(&e, k, &an, &sn, &its);
    if (v == JV_NOT_KNOWN) break;
    if (mine && k < seen.room) seen.key[k] = its, seen.upto = k + 1;
    if (!v || !its || (its != key && strcmp(its, key))) v = 0;
  }
  if (mine) __atomic_clear(&seen.busy, __ATOMIC_RELEASE);
  return v;
}
// v's number of that name into *n, left as it is where there is none, as the games truncate it: 0 not known
static int jv_whole(jv v, const jv_name *nm, int32_t *n) {
  if ((v = jv_find(v, nm)) == JV_NOT_KNOWN) return 0;
  if (!v) return 1;
  if ((v = jv_number(v)) == JV_NOT_KNOWN) return 0;
  if (!v) return 1;
  double d;
  memcpy(&d, RC_HOST(v + RC_OFF(json_number_value)), 8);
  if (!(d > -2147483648.0 && d < 2147483648.0)) return 0;
  *n = (int32_t)d;
  return 1;
}
// A tuning's name: the "UIName" of the first of the manifests' "TuningDefinitions" (DOC) whose "Strings" (string0,
// string1 ...) are the tuning's. 1 with it, 0 when no definition has these strings, -1 not known
static int jv_tuning_name(jv doc, jv tuning, const char **text) {
  static const char *const string_n[6] = {"string0", "string1", "string2", "string3", "string4", "string5"};
  jv_name un = jv_name_of("UIName"), dn = jv_name_of("TuningDefinitions"), sn = jv_name_of("Strings"), nm[6];
  jv_each e;
  jv list = jv_find(doc, &dn);
  if (!list || list == JV_NOT_KNOWN || !jv_each_of(list, &e)) return -1;
  for (int k = 0; k < 6; k++) nm[k] = jv_name_of(string_n[k]);
  int32_t its = 0, ours = 0;  // kept from one string, and one definition, to the next, as the original's two are
  while (e.k < e.n) {
    jv v = jv_each_next(&e), def, k = 0;
    if (!v) continue;
    if (v == JV_NOT_KNOWN || (def = jv_object(v)) == JV_NOT_KNOWN) return -1;
    if (!def) continue;
    if ((v = jv_find(def, &sn)) == JV_NOT_KNOWN || (v && (v = jv_object(v)) == JV_NOT_KNOWN)) return -1;
    if (!v) continue;
    jv n = jv_members_of(v).n;
    if (n > 6) return -1;
    for (; k < n; k++) {
      if (!jv_whole(v, &nm[k], &its) || !jv_whole(tuning, &nm[k], &ours)) return -1;
      if (its != ours) break;
    }
    if (k < n) continue;
    int r = jv_text(def, &un, text);
    if (!r) *text = "";
    return r < 0 ? -1 : 1;
  }
  return 0;
}

// --- a value as the text a save has of it ---------------------------------------------------------------------------
// The includer's: "%f" of x as its game's C library writes it, into t (up to 1001 characters): its length, or -1
static int jv_fixed6(double x, char *t);

typedef struct { char *p; size_t n, cap; int bad; } jv_sink;
static __attribute__((noinline)) int jv_sink_grow(jv_sink *o, size_t n) {
  size_t cap = o->cap ? o->cap * 2 : 1u << 18;
  while (cap < o->n + n) cap *= 2;
  char *p = o->bad || cap > 1u << 30 ? 0 : realloc(o->p, cap);
  if (!p) return o->bad = 1, 0;
  o->p = p;
  o->cap = cap;
  return 1;
}
static inline char *jv_room(jv_sink *o, size_t n) { return o->n + n <= o->cap || jv_sink_grow(o, n) ? o->p + o->n : 0; }
static inline void jv_emit(jv_sink *o, const char *s, size_t n) {
  char *p = jv_room(o, n);
  if (p) memcpy(p, s, n), o->n += n;
}
#define JV_EMIT(o, s) jv_emit(o, s, sizeof s - 1)
// A member's name goes as it is. (Each token went through a count of its UTF-8 characters: ASCII alone is known here.)
static void jv_emit_name(jv_sink *o, const char *s) {
  size_t n = strlen(s);
  char *p = jv_room(o, n + 5);
  if (!p) return;
  *p++ = '"';
  for (size_t k = 0; k < n; k++) {
    if ((signed char)s[k] < 0) o->bad = 1;
    p[k] = s[k];
  }
  memcpy(p + n, "\" : ", 4);
  o->n += n + 5;
}
// A text, as the game's escape writes it: the eight characters with a letter of their own, and what is past ASCII by
// its byte's number (mbtowc in the "C" locale of both games' C libraries)
static void jv_emit_text(jv_sink *o, const char *s) {
  static const char hex[] = "0123456789ABCDEF";
  size_t n = strlen(s);
  char *p = jv_room(o, 6 * n + 2);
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
static void jv_emit_value(jv_sink *o, jv v, int depth) {
  jv vt = v ? jv_rd(v) : 0;
  if (o->bad) return;
  if (vt == JV_AT(json_number_vtable)) {
    double d;
    memcpy(&d, RC_HOST(v + RC_OFF(json_number_value)), 8);
    char *p = jv_room(o, 1024);
    int n = p ? jv_fixed6(d, p) : -1;
    if (n < 0) o->bad = 1;
    else o->n += (size_t)n;
  } else if (vt == JV_AT(json_string_vtable)) {
    jv t = jv_rd(v + RC_OFF(json_string_text));
    jv_emit_text(o, t ? jv_key_text(t) : "");
  } else if (vt == JV_AT(json_object_vtable) && depth < 64) {
    jv_members m = jv_members_of(v);
    jv last = 0;  // (a name twice: the copy the original prints has the two the other way round)
    JV_EMIT(o, "{\n");
    for (jv k = 0; k < m.n && !o->bad; k++) {
      jv e = jv_member_at(&m, k), key = jv_rd(e);
      if (!key || key == last) o->bad = 1;
      else jv_emit_name(o, jv_key_text(last = key));
      jv_emit_value(o, jv_pair_value(e), depth + 1);
      if (k + 1 < m.n) JV_EMIT(o, ",\n");
      else JV_EMIT(o, "\n");
    }
    JV_EMIT(o, "}");
  } else if (vt == JV_AT(json_array_vtable) && depth < 64) {
    jv p = jv_rd(v + RC_OFF(json_array_items));
    jv n = (jv_rd(v + RC_OFF(json_array_items) + (jv)sizeof(jv)) - p) / (jv)sizeof(jv);
    JV_EMIT(o, "\n[\n");
    for (jv k = 0; k < n && !o->bad; k++) {
      jv_emit_value(o, jv_rd(p + (jv)sizeof(jv) * k), depth + 1);
      if (k + 1 < n) JV_EMIT(o, ",\n");
      else JV_EMIT(o, "\n");
    }
    JV_EMIT(o, "]");
  } else if (vt == JV_AT(json_bool_vtable)) {
    if (*(const uint8_t *)RC_HOST(v + RC_OFF(json_bool_value))) JV_EMIT(o, "true");
    else JV_EMIT(o, "false");
  } else if (vt == JV_AT(json_null_vtable)) {
    JV_EMIT(o, "null");
  } else {
    o->bad = 1;
  }
}

// An object of the members of ENTRY that the names in the vector of game strings at LIST ask for, as the game writes a
// copy of each, put in a new object: 0 where something in it is not known here
typedef struct { jv_name nm; jv v; } jv_listed;
static int jv_listed_cmp(const void *a, const void *b) {
  const jv_name *x = &((const jv_listed *)a)->nm, *y = &((const jv_listed *)b)->nm;
  return x->hash != y->hash ? (x->hash < y->hash ? -1 : 1) : strcmp(x->s, y->s);
}
static int jv_print_members(jv list, jv entry, jv_sink *o) {
  enum { MOST = 256 };
  jv_listed l[MOST];
  jv at = jv_rd(list), m = 0, n = (jv_rd(list + (jv)sizeof(jv)) - at) / JV_STR_SIZE;
  if (!entry || n > MOST) return 0;
  for (jv k = 0; k < n; k++) {
    const char *s = jv_chars(jv_str_begin(at + JV_STR_SIZE * k));
    if (!*s || strchr(s, '.')) return 0;  // a path: the original makes an object for each part
    l[m].nm = jv_name_of(s);
    if ((l[m].v = jv_find(entry, &l[m].nm)) == JV_NOT_KNOWN) return 0;
    if (l[m].v) m++;
  }
  qsort(l, m, sizeof *l, jv_listed_cmp);
  for (jv k = 1; k < m; k++)
    if (!jv_listed_cmp(&l[k - 1], &l[k])) return 0;
  JV_EMIT(o, "{\n");
  for (jv k = 0; k < m; k++) {
    jv_emit_name(o, l[k].nm.s);
    jv_emit_value(o, l[k].v, 0);
    if (k + 1 < m) JV_EMIT(o, ",\n");
    else JV_EMIT(o, "\n");
  }
  JV_EMIT(o, "}");
  return !o->bad;
}

#endif
