// Override module `json`: the Mac game's JSON and what it makes of it, run natively, as Learn & Play's is
// (win-x86/shims/win32_json.c; docs/windows/DESIGN.md "Libraries"). The rules they share, how a value is read in
// place, are overrides/mods/json_values.h. So far Linux's: the Mac's, iPhone's and iPad's builds don't have it.
//
// RS_NATIVE_JSON=0: the game's own, all of them. =check: both, compared; what differs is logged and counted.
//
// Each function here is in front of the game's own, which it calls for what it doesn't know. On x86-64 that is the
// game's code (linux/src/patch.c moves its first instructions and says where it goes on: rs_json_own); on arm64 the
// translation keeps the function beside this one (json.list `wrap`: its W_).
//
// Every read of a value here is one the game's code makes too, on the same thread and with the same locks (none: the
// game's threads keep off each other's trees). A reference the original took and gave back before it returned is not
// taken here: nothing on this thread lets the value go in between.
#include <pthread.h>
#include <stdarg.h>

#include "json_values.h"
#include "rc_mid.h"
#include "rc_ov.h"

extern const rc_mid_name rc_target_mids[];  // rc_target.c

// --- RS_NATIVE_JSON -------------------------------------------------------------------------------
enum { N_MEMBER, N_RECORD, N_TUNING, N_PROFILE, N_FORMAT, N_KEY, N_STATS, N_PLACE, N_TEXT, N_LIST, N_KINDS };
static const char *const kind_name[N_KINDS] = {"members", "records by id", "tuning names", "profile texts", "formats",
                                                 "keys", "song records", "members put in place", "texts by name",
                                                 "texts of a list"};
static struct { uint64_t native, own, bad; } count[N_KINDS];
static int mode_ = -1;  // 0 the game's own, 1 native, 2 both, compared
static void counts(void) {
  for (int k = 0; k < N_KINDS; k++)
    if (count[k].native + count[k].own)
      fprintf(stderr, "[rs-rearmed] native JSON: %s: %llu native, %llu the game's own, %llu different\n", kind_name[k],
              (unsigned long long)count[k].native, (unsigned long long)count[k].own, (unsigned long long)count[k].bad);
}
static __attribute__((noinline)) int mode_set(void) {
  const char *e = getenv("RS_NATIVE_JSON");
  int m = !e || !*e ? 1 : !strcmp(e, "0") ? 0 : !strcmp(e, "check") ? 2 : 1;
  if (mode_ < 0 && m != 1)
    fprintf(stderr, "[rs-rearmed] the game's JSON runs %s (RS_NATIVE_JSON=%s)\n",
            m ? "twice, compared" : "in its own code", e);
  mode_ = m;
  return m;
}
// (linux/test/json_test.c)
void rs_json_set_mode(int m) { mode_ = m; }
uint64_t rs_json_different(void) {
  uint64_t n = 0;
  for (int k = 0; k < N_KINDS; k++) n += count[k].bad;
  return n;
}
int rs_json_mode(void) { return __builtin_expect(mode_ < 0, 0) ? mode_set() : mode_; }
#define mode rs_json_mode
static void checked(int kind, int known, int same) {
  if (!known) __atomic_fetch_add(&count[kind].own, 1, __ATOMIC_RELAXED);
  else __atomic_fetch_add(&count[kind].native, 1, __ATOMIC_RELAXED);
  if (known && !same) {
    uint64_t n = __atomic_fetch_add(&count[kind].bad, 1, __ATOMIC_RELAXED);
    if (n < 20) fprintf(stderr, "[rs-rearmed] native JSON: %s: a difference\n", kind_name[kind]);
  }
  static uint64_t all;
  uint64_t n = __atomic_add_fetch(&all, 1, __ATOMIC_RELAXED);
  if (!(n & 0x3ffff) || kind == N_PROFILE) counts();
}

// The module's functions (json.list), and the game's own of each: OWN(name, c)
enum {
#define OV(name) OWN_##name,
#include "overrides_json.inc"
#undef OV
  OWN_COUNT
};
#define OV(name) void RC_FN(name)(rc_ctx *c);
#include "overrides_json.inc"
#undef OV
const ov_entry rs_json_entries[OWN_COUNT] = {
#define OV(name) {RC_ADDR(name), #name, RC_FN(name)},
#include "overrides_json.inc"
#undef OV
};
const int rs_json_count = OWN_COUNT;
#if defined(__x86_64__)
rc_fn rs_json_own[OWN_COUNT];
#else
#define OV(name) void RC_WFN(name)(rc_ctx *c);
#include "overrides_json.inc"
#undef OV
const rc_fn rs_json_own[OWN_COUNT] = {
#define OV(name) RC_WFN(name),
#include "overrides_json.inc"
#undef OV
};
#endif
#define OWN(name, c) rs_json_own[OWN_##name](c)

// Around plain loads and stores of the game's memory, in x86's order (rc_int.h, RC_MO_TSO): what was read before stays
// before anything that follows; and what follows after all that was read and written before.
#if defined(__aarch64__)
static inline void fence_read(void) { __asm__ volatile("dmb ishld" ::: "memory"); }
static inline void fence_write(void) { __asm__ volatile("dmb ish" ::: "memory"); }
#else
static inline void fence_read(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
static inline void fence_write(void) { __atomic_signal_fence(__ATOMIC_SEQ_CST); }
#endif

#define G(p) ((uint64_t)(uintptr_t)(p))
static inline void let_go(jv v) { OV_VCALL(v, RC_SLOT(json_node_release)); }

// "%f" as the C library writes it: six digits after the point, the exact value rounded to the nearest and a tie to the
// even digit
static int jv_fixed6(double x, char *t) {
  uint64_t b, whole = 0, frac = 0;
  memcpy(&b, &x, 8);
  int e = (int)(b >> 52 & 0x7ff);
  uint64_t m = b & 0xfffffffffffffull;
  if (e > 1075 + 10) return snprintf(t, 1001, "%f", x);  // (2^63 and more, infinity, not a number)
  if (e) m |= 1ull << 52;
  else e = 1;
  if (e >= 1075) {
    whole = m << (e - 1075);
  } else if (1075 - e < 120) {  // (less: under half of the last digit)
    int k = 1075 - e;
    uint64_t rest = k < 64 ? m & ((1ull << k) - 1) : m;
    whole = k < 64 ? m >> k : 0;
    unsigned __int128 p = (unsigned __int128)rest * 1000000, half = (unsigned __int128)1 << (k - 1);
    unsigned __int128 r = p & (2 * half - 1);
    frac = (uint64_t)(p >> k);
    if (r > half || (r == half && (frac & 1))) frac++;
    if (frac == 1000000) whole++, frac = 0;
  }
  char d[24], *q = t;
  int n = 0;
  if (b >> 63) *q++ = '-';
  do d[n++] = (char)('0' + whole % 10);
  while (whole /= 10);
  while (n) *q++ = d[--n];
  *q++ = '.';
  for (int k = 5; k >= 0; k--) q[k] = (char)('0' + frac % 10), frac /= 10;
  return (int)(q + 6 - t);
}

// --- a member by name -----------------------------------------------------------------------------
// (object, const char *name); a name with a dot is a path, the game's own. The first is the slot for a value to
// change, the second for one to read: the same search.
static inline void get(rc_ctx *c, int k) {
  int md = mode();
  jv v = JV_NOT_KNOWN;
  if (md) {
    const char *s = jv_chars(c->r[6]);
    if (!strchr(s, '.')) {
      jv_name nm = jv_name_of(s);
      v = jv_member(c->r[7], &nm);
      fence_read();
    }
  }
  if (__builtin_expect(md == 2, 0)) {
    rs_json_own[k](c);
    checked(N_MEMBER, v != JV_NOT_KNOWN, c->r[0] == v);
  } else if (v == JV_NOT_KNOWN) {
    rs_json_own[k](c);
  } else {
    ov_ret_u64(c, v);
  }
}
void RC_FN(json_object_find)(rc_ctx *c) { get(c, OWN_json_object_find); }
void RC_FN(json_object_member)(rc_ctx *c) { get(c, OWN_json_object_member); }

// --- the members moved for one that comes or goes -------------------------------------------------
// json_members_copy, json_members_copy_back (place *out, place *first, place *last, place *result): the C++ library's
// std::copy and std::copy_backward over the pairs of an object's deque, whose two callers move all of them by one place,
// for a new member or one taken out. The pairs are moved as they are. Then the one that is there twice is counted, and
// the one that isn't there any more is let go. A place is {the pair, its block, the block's end, its place in the map}.
// Any other distance is the game's own.
static jv_members from_place(uint64_t place) {
  uint64_t p[4];
  memcpy(p, RC_HOST(place), sizeof p);
  return (jv_members){p[3], (jv)-1, (p[0] - p[1]) >> 4, 0};
}
static void place_at(uint64_t place, const jv_members *m, uint64_t k) {
  uint64_t node = m->map + 8 * ((m->first + k) >> JV_BLOCK_SHIFT), b = jv_rd(node);
  uint64_t p[4] = {jv_member_at(m, k), b, b + (16u << JV_BLOCK_SHIFT), node};
  memcpy(RC_HOST(place), p, sizeof p);
}
static inline int64_t place_less(const jv_members *a, const jv_members *b) {  // a - b
  return ((int64_t)(a->map - b->map) >> 3) * (1 << JV_BLOCK_SHIFT) + (int64_t)(a->first - b->first);
}
static void moved_on(rc_ctx *c, int k, int up) {
  int md = mode();
  const uint64_t out = c->r[7], first = c->r[6], last = c->r[2], result = c->r[1];
  jv_members f = from_place(first), l = from_place(last), r = from_place(result), *m = up ? &f : &r;
  int64_t n = place_less(&l, &f);
  int known = md && n > 0 && n < 1 << 24 && place_less(&r, up ? &l : &f) == (up ? 1 : -1);
  if (!known || md == 2) {
    uint64_t(*want)[2] = known ? malloc((size_t)n * sizeof *want) : 0, ends[2][4];
    for (int64_t i = 0; want && i < n; i++) memcpy(want[i], RC_HOST(jv_member_at(m, (uint64_t)i + !up)), 16);
    if (want) place_at(G(ends[0]), m, up ? 0 : (uint64_t)n + 1), place_at(G(ends[1]), m, up ? 1 : (uint64_t)n);
    rs_json_own[k](c);
    if (md == 2) {
      int same = !want || (!memcmp(ends[0], RC_HOST(up ? last : first), 32) &&
                           !memcmp(ends[1], RC_HOST(result), 32) && !memcmp(ends[1], RC_HOST(out), 32));
      for (int64_t i = 0; want && i < n; i++) same &= !memcmp(want[i], RC_HOST(jv_member_at(m, (uint64_t)i + up)), 16);
      checked(N_PLACE, want != 0, same);
    }
    free(want);
    return;
  }
  uint64_t gone[2], twice[2];
  memcpy(gone, RC_HOST(jv_member_at(m, up ? (uint64_t)n : 0)), 16);
  memcpy(twice, RC_HOST(jv_member_at(m, up ? 0 : (uint64_t)n)), 16);
  if (twice[0]) {
    int32_t *refs = RC_HOST(twice[0] + JV_KEY_REFS);
    if (*(const volatile uint8_t *)RC_HOST(RC_GA(json_keys_shared))) __atomic_fetch_add(refs, 1, __ATOMIC_SEQ_CST);
    else ++*refs;
  }
  if (twice[1]) OV_VCALL(twice[1], RC_SLOT(json_node_add_ref));
  fence_write();
  jv_move_on(m, (uint64_t)n, up);
  if (up) place_at(last, m, 0), place_at(result, m, 1);
  else place_at(first, m, (uint64_t)n + 1), place_at(result, m, (uint64_t)n);
  memcpy(RC_HOST(out), RC_HOST(result), 32);
  fence_write();
  if (gone[1]) let_go(gone[1]);
  if (gone[0]) OV_GUEST(json_key_release, gone[0]);
  ov_ret_u64(c, out);
}
void RC_FN(json_members_copy)(rc_ctx *c) { moved_on(c, OWN_json_members_copy, 0); }
void RC_FN(json_members_copy_back)(rc_ctx *c) { moved_on(c, OWN_json_members_copy_back, 1); }

// --- the interned keys ----------------------------------------------------------------------------
// Every key and text of the JSON is one of a table's, with a count of who has it: buckets, and nodes {next, ?, the
// text's hash, the key}. A text is told by its hash alone, 64 bits of it. The table has a lock, whose owner and depth the
// game keeps after it. Native here: a key that is there, and one that stays there when it is let go.
static uint64_t key_take(uint64_t hash) {
  if (!*(const volatile uint8_t *)RC_HOST(RC_GA(json_keys_shared))) return 0;  // (before the first thread: no lock)
  pthread_mutex_t *l = RC_HOST(jv_rd(RC_GA(json_key_table_lock)));
  uint64_t key = 0;
  pthread_mutex_lock(l);
  uint64_t t = jv_rd(RC_GA(json_key_table)), b = t ? jv_rd(t + 8) : 0, n = t ? (jv_rd(t + 16) - b) >> 3 : 0;
  for (uint64_t node = n ? jv_rd(b + 8 * (hash % n)) : 0; node; node = jv_rd(node))
    if (jv_rd(node + 16) == hash) {
      key = jv_rd(node + 24);
      __atomic_fetch_add((int32_t *)RC_HOST(key + JV_KEY_REFS), 1, __ATOMIC_SEQ_CST);
      break;
    }
  pthread_mutex_unlock(l);
  return key;
}
// The counts' other side: the key let go where another has it still, so the table keeps it, and needs no lock for that.
// Its new count, or 0 where that is the game's own to do
static int32_t key_let_go(uint64_t key) {
  int32_t *refs = RC_HOST(key + JV_KEY_REFS), n = __atomic_load_n(refs, __ATOMIC_ACQUIRE);
  while (n > 1)
    if (__atomic_compare_exchange_n(refs, &n, n - 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE)) return n - 1;
  return 0;
}
// json_key_make (void **out, const char *text)
void RC_FN(json_key_make)(rc_ctx *c) {
  int md = mode();
  uint64_t out = c->r[7], key = md ? key_take(jv_name_of(jv_chars(c->r[6])).hash) : 0;
  if (!key || md == 2) {
    OWN(json_key_make, c);
    if (md == 2) {
      checked(N_KEY, key != 0, jv_rd(out) == key);
      if (key) key_let_go(key);  // (ours: the original has its own)
    }
    return;
  }
  RC_ST(uint64_t, out, key);
  ov_ret_u64(c, out);
}
// json_key_of (string *text): its key
void RC_FN(json_key_of)(rc_ctx *c) {
  int md = mode();
  uint64_t s = c->r[7], b = jv_str_begin(s), key = md ? key_take(jv_hash_of(jv_chars(b), jv_str_end(s) - b)) : 0;
  if (!key || md == 2) {
    OWN(json_key_of, c);
    if (md == 2) {
      checked(N_KEY, key != 0, c->r[0] == key);
      if (key) key_let_go(key);
    }
    return;
  }
  ov_ret_u64(c, key);
}
// json_key_release (void *key): the last reference takes the key out of the table, the game's own.
void RC_FN(json_key_release)(rc_ctx *c) {
  int32_t n = mode() == 1 && *(const volatile uint8_t *)RC_HOST(RC_GA(json_keys_shared)) ? key_let_go(c->r[7]) : 0;
  if (n) ov_ret_u32(c, (uint32_t)n);
  else OWN(json_key_release, c);
}

// A game string set to a text, in the room it has or a block of the game's
static void assign(uint64_t s, const char *t) {
  uint64_t b = jv_str_begin(s);
  *(char *)RC_HOST(b) = 0;
  RC_ST(uint64_t, s + 16, b);
  OV_GUEST(string_append, s, G(t), G(t + strlen(t)));
}

// --- an object's text of a name -------------------------------------------------------------------
// json_get_text (string *out, object, const char *name): out is that text, and 1; or 0
void RC_FN(json_get_text)(rc_ctx *c) {
  int md = mode(), r = -1;
  const uint64_t out = c->r[7], obj = c->r[6], name = c->r[2];
  const char *t = 0;
  if (md && obj && name && !strchr(jv_chars(name), '.')) {
    jv_name n = jv_name_of(jv_chars(name));
    r = jv_text(obj, &n, &t);
    fence_read();
  }
  if (r < 0 || md == 2) {
    OWN(json_get_text, c);
    if (md == 2)
      checked(N_TEXT, r >= 0, r < 0 || ((uint8_t)c->r[0] == r && (!r || !strcmp(jv_chars(jv_str_begin(out)), t))));
    return;
  }
  if (r) assign(out, t);
  ov_ret_u32(c, (uint32_t)r);
}

// --- a text among an array's ----------------------------------------------------------------------
// json_list_has (owner, const string *text): one of the array's texts is that one. The array is the owner's; the song
// list asks it of each song.
static int list_has(uint64_t array, uint64_t s) {
  jv_each e;
  if (!array || jv_holds(array) != 2 || !jv_each_of(array, &e)) return -1;
  uint64_t b = jv_str_begin(s), n = jv_str_end(s) - b;
  const char *t = jv_chars(b);
  while (e.k < e.n) {
    jv v = jv_each_next(&e);
    if (!v) continue;
    if (v == JV_NOT_KNOWN || !(v = jv_string(v)) || v == JV_NOT_KNOWN) return -1;
    if (!(v = jv_rd(v + RC_OFF(json_string_text)))) return -1;
    const char *x = jv_key_text(v);
    if (strlen(x) == n && !memcmp(x, t, n)) return 1;
  }
  return 0;
}
void RC_FN(json_list_has)(rc_ctx *c) {
  int md = mode(), r = md ? list_has(jv_rd(c->r[7] + RC_OFF(json_list_array)), c->r[6]) : -1;
  fence_read();
  if (r < 0 || md == 2) {
    OWN(json_list_has, c);
    if (md == 2) checked(N_LIST, r >= 0, r < 0 || (uint8_t)c->r[0] == r);
    return;
  }
  ov_ret_u32(c, (uint32_t)r);
}

// --- a printf into a game string ------------------------------------------------------------------
// string_format (string *out, const char *format, va_list): the text's length. The original asks the C library for the
// length, makes room, has the text made, and gives the string a copy of it. The formats the menus' data is found by
// (a song's id in hexadecimal, "string%d", names with a %s or two) are made here; the others by the C library, once.
typedef struct { uint32_t gp, fp; uint64_t overflow, saved; } x86_va_list;  // the game's, on arm64 too
static uint64_t next_word(x86_va_list *a) {
  uint64_t at = a->gp < 48 ? a->saved + a->gp : a->overflow;
  if (a->gp < 48) a->gp += 8;
  else a->overflow += 8;
  return jv_rd(at);
}
// The text of a format of %s, %c, %d, %u, %x, %X (with 0 and a width, l or ll) and %%, or -1 for the C library's to make
static int format_plain(char *t, size_t room, const char *f, x86_va_list a) {
  char *q = t, *end = t + room - 1;
  for (; *f; f++) {
    if (*f != '%') {
      if (q == end) return -1;
      *q++ = *f;
      continue;
    }
    int zero = *++f == '0', width = 0, wide = 0;
    for (; *f >= '0' && *f <= '9'; f++) width = width * 10 + *f - '0';
    if (width > 32) return -1;
    for (; *f == 'l'; f++) wide = 1;
    char digits[40];
    int n = 0;
    if (*f == 's' && !width && !wide) {
      const char *s = jv_chars(next_word(&a));
      size_t len = s ? strlen(s) : 0;
      if (!s || len > (size_t)(end - q)) return -1;
      memcpy(q, s, len);
      q += len;
      continue;
    } else if (*f == 'c' && !width && !wide) {
      char c = (char)next_word(&a);
      if (!c) return -1;
      digits[n++] = c;
    } else if (*f == '%' && !width && !wide) {
      digits[n++] = '%';
    } else if (*f == 'x' || *f == 'X' || *f == 'u' || *f == 'd') {
      uint64_t v = next_word(&a);
      int minus = *f == 'd' && (wide ? (int64_t)v : (int32_t)v) < 0;
      if (!wide) v = minus ? (uint64_t)-(int64_t)(int32_t)v : (uint32_t)v;
      else if (minus) v = -v;
      const char *const d = *f == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
      const unsigned base = *f == 'x' || *f == 'X' ? 16 : 10;
      do digits[n++] = d[v % base];
      while (v /= base);
      if (zero) while (n < width - minus) digits[n++] = '0';
      if (minus) digits[n++] = '-';
      while (n < width) digits[n++] = ' ';
    } else {
      return -1;
    }
    if (n > end - q) return -1;
    while (n) *q++ = digits[--n];
  }
  *q = 0;
  return (int)(q - t);
}
void RC_FN(string_format)(rc_ctx *c) {
  int md = mode(), n = -1;
  const uint64_t out = c->r[7], fmt = c->r[6], ap = c->r[2];
  char t[1024];
  if (md) {
    x86_va_list args;
    memcpy(&args, RC_HOST(ap), sizeof args);
    n = format_plain(t, sizeof t, jv_chars(fmt), args);
    if (n < 0) {
      va_list va;
#if defined(__x86_64__)
      va_copy(va, *(va_list *)RC_HOST(ap));
      n = vsnprintf(t, sizeof t, jv_chars(fmt), va);
      va_end(va);
#else
      uint64_t slots[128];
      if (rc_va_max(jv_chars(fmt)) <= 128) {
        memcpy(&va, rc_va_from_x86(RC_HOST(ap), jv_chars(fmt), RC_VA_PRINTF, slots), sizeof va);
        n = vsnprintf(t, sizeof t, jv_chars(fmt), va);
      }
#endif
      if (n >= (int)sizeof t) n = -1;
    }
  }
  if (n < 0 || md == 2) {
    OWN(string_format, c);
    if (md == 2) {
      uint64_t b = jv_str_begin(out), len = jv_str_end(out) - b;
      checked(N_FORMAT, n >= 0, n < 0 || ((int32_t)c->r[0] == n && len == strlen(t) && !memcmp(jv_chars(b), t, len)));
    }
    return;
  }
  fence_write();
  assign(out, t);
  ov_ret_u32(c, (uint32_t)n);
}

// --- a player's record of a song ------------------------------------------------------------------
// song_stats_of (JSON **out, statistics, int player, const void *id, int part, bool make): out is the "Stats" / "Songs" /
// <the id in hexadecimal> of the player's entry (profile_of_player, a hook point: called as the game calls it), or its
// "Max" (part 1) or "Min" (2), with a reference, or null. The list of songs asks a few times for each. To make one is the
// game's own.
void RC_FN(song_stats_of)(rc_ctx *c) {
  int md = mode();
  const uint64_t out = c->r[7], this = c->r[6], player = c->r[2], id = c->r[1], part = c->r[8], make = c->r[9];
  jv v = JV_NOT_KNOWN;
  if (md && !(uint8_t)make) {
    uint64_t entry = 0;
    OV_GUEST(profile_of_player, G(&entry), jv_rd(RC_GA(tone_context)), (uint32_t)player);
    v = entry ? jv_song_stats(entry, RC_HOST(id), (uint32_t)part == 1 ? "Max" : (uint32_t)part == 2 ? "Min" : 0) : 0;
    fence_read();
    if (v && v != JV_NOT_KNOWN && md == 1) OV_VCALL(v, RC_SLOT(json_node_add_ref));
    if (entry) let_go(entry);
  }
  if (v == JV_NOT_KNOWN || md == 2) {
    c->r[7] = out, c->r[6] = this, c->r[2] = player, c->r[1] = id, c->r[8] = part, c->r[9] = make;
    OWN(song_stats_of, c);
    if (md == 2) checked(N_STATS, v != JV_NOT_KNOWN, v == jv_rd(out));
    return;
  }
  RC_ST(uint64_t, out, v);
  ov_ret_u64(c, out);
}

// --- a song's record by a lesson's key ------------------------------------------------------------
// record_by_etude (JSON **out, page, JSON **lesson): the "Attributes" of the first song of the manifests' headers whose
// "SongKey" is the lesson's "EtudeKey", with a reference; null when there is none. Lessons asks for each lesson's, over
// every song.
void RC_FN(record_by_etude)(rc_ctx *c) {
  int md = mode();
  const uint64_t out = c->r[7], page = c->r[6], lesson = c->r[2], manifests = jv_rd(RC_GA(tone_context));
  uint64_t headers = 0;
  jv v = JV_NOT_KNOWN;
  if (md && manifests && jv_rd(lesson)) {
    jv_name ek = jv_name_of("EtudeKey");
    const char *key;
    int r = jv_text(jv_rd(lesson), &ek, &key);
    if (r >= 0 && (!r || !*key)) v = 0;
    else if (r > 0) {
      OV_GUEST(manifest_songs, G(&headers), manifests, 1);
      if (headers) v = jv_song_of_key(headers, key);
    }
    fence_read();
    if (v && v != JV_NOT_KNOWN && md == 1) OV_VCALL(v, RC_SLOT(json_node_add_ref));
    if (headers) let_go(headers);
  }
  if (v == JV_NOT_KNOWN || md == 2) {
    c->r[7] = out, c->r[6] = page, c->r[2] = lesson;
    OWN(record_by_etude, c);
    if (md == 2) checked(N_RECORD, v != JV_NOT_KNOWN, v == jv_rd(out));
    return;
  }
  RC_ST(uint64_t, out, v);
  ov_ret_u64(c, out);
}

// --- a tuning's name ------------------------------------------------------------------------------
// tuning_name (string *out, string *again, JSON **tuning, int cents): the name of the definition that has the tuning's
// strings, in both; with none, the text for a custom tuning. The list of songs asks once for each of them. With cents
// `again` has the pitch after it: the game's own makes that.
//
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
  const uint64_t out = c->r[7], again = c->r[6], tuning = c->r[2], cents = c->r[1];
  const uint64_t manifests = jv_rd(RC_GA(tone_context));
  char own[256];
  if (md && manifests && jv_rd(tuning) && !(uint32_t)cents) {
    uint64_t doc = 0;
    const char *text = 0;
    OV_GUEST(manifest_document, G(&doc), manifests);
    if (doc) r = jv_tuning_name(doc, jv_rd(tuning), &text);
    fence_read();
    if (r > 0 && strlen(text) < sizeof own) strcpy(own, text);  // (the document's reference goes)
    else if (r > 0) r = -1;
    if (doc) let_go(doc);
  }
  if (r < 0 || md == 2) {
    c->r[7] = out, c->r[6] = again, c->r[2] = tuning, c->r[1] = cents;
    OWN(tuning_name, c);
    if (md == 2) {
      const char *a = jv_chars(jv_str_begin(out)), *b = jv_chars(jv_str_begin(again));
      checked(N_TUNING, r >= 0, r < 0 || (!strcmp(a, b) && (!r || !strcmp(a, own))));
    }
    return;
  }
  fence_write();
  if (r) {
    assign(again, own);
    if (out != again) assign(out, own);
  } else {  // the text for a custom tuning, in the player's language
    static const char custom[] = "$[36576]CUSTOM TUNING";
    uint64_t in[4] = {G(custom), 0, G(custom) + sizeof custom - 1, G(custom) + sizeof custom}, local[4];  // game strings
    OV_GUEST(loc_text, G(local), G(in));
    const char *text = jv_chars(jv_str_begin(G(local)));
    assign(again, text);
    if (out != again) assign(out, text);
    OV_GUEST(efd_str_destroy, G(local));
  }
  ov_ret_void(c);
}

// --- the profile's text ---------------------------------------------------------------------------
// profile_text (database, int player, string *text): the player's entry (profile_of_player, a hook point: called as the
// game calls it), then an object of a copy of each member the database lists, printed into the string a token at a
// time and let go. Here the members are printed from where they are, in the order the copy has them.
void RC_FN(profile_text)(rc_ctx *c) {
  int md = mode(), known = 0;
  const uint64_t database = c->r[7], player = c->r[6], text = c->r[2];
  jv_sink o = {0};
  if (md) {
    uint64_t entry = 0;
    OV_GUEST(profile_of_player, G(&entry), database, (uint32_t)player);
    known = jv_print_members(database + RC_OFF(profile_members), entry, &o);
    fence_read();
    if (entry) let_go(entry);
  }
  if (!known || md == 2) {
    uint64_t was = jv_str_end(text) - jv_str_begin(text);
    c->r[7] = database, c->r[6] = player, c->r[2] = text;
    OWN(profile_text, c);
    if (md == 2) {
      uint64_t b = jv_str_begin(text) + was, n = jv_str_end(text) - b;
      checked(N_PROFILE, known, !known || (n == o.n && !memcmp(jv_chars(b), o.p, n)));
    }
  } else {
    fence_write();
    OV_GUEST(string_append, text, G(o.p), G(o.p + o.n));
    ov_ret_void(c);
  }
  free(o.p);
}
