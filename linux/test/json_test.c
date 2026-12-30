// The Mac game's JSON as the Linux build runs it natively (tools/ws7/recomp/overrides/src/json_glue.c), against the
// game's own functions, in this process: the game's image loaded and its initializers run as the program does it.
//
//   json_test IMAGE [PROFILE [KEEP]]
//
// - Values are made by the game's own parser of made-up texts (every kind, numbers of every size, texts with every
//   byte), and with a profile's file (its save, <id>_PRFLDB, or its text) of that.
// - Each function is asked by the game's own code first, then again with the native ones in front: the answers, the
//   texts and the counts of references are to be the same.
// - Objects get members, lose some and get them again; what they hold and every count are to be the same.
// - The time each side takes, for the record (PERFORMANCE.md).
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rc_ov.h"
#include "rs_crypto.h"
#include "rsl.h"

// The native functions put in: on x86-64 in front of the game's code, which had run alone; on arm64 they are in front of
// the translation from the start, and only let it through before
void rs_json_set_mode(int m);
uint64_t rs_json_different(void);
#if defined(__x86_64__)
extern const ov_entry ov_mods_entries[];
extern const int OV_MODS_COUNT;
static void begin(void) {
  // The table of numbers as the program has it: without, every number under 1 is in one list
  for (const ov_entry *e = ov_mods_entries; e < ov_mods_entries + OV_MODS_COUNT; e++)
    if (!strncmp(e->name, "num_", 4)) rsl_override(e->vmaddr, e->fn, e->name);
}
static int put_in(void) { return rsl_install_json(); }
#else
extern const int rs_json_count;
static void begin(void) { rs_json_set_mode(0); }
static int put_in(void) {
  const char *e = getenv("RS_NATIVE_JSON");
  rs_json_set_mode(e && !strcmp(e, "check") ? 2 : 1);
  return rs_json_count;
}
#endif

static int failures, checks;
#define CHECK(cond, ...)                                    \
  do {                                                      \
    checks++;                                               \
    if (!(cond) && failures++ < 20) {                       \
      fprintf(stderr, "FAILED: " __VA_ARGS__);              \
      fprintf(stderr, "\n");                                \
    }                                                       \
  } while (0)
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
#define DATA(T, name) ((T)(uintptr_t)RC_GA(name))
#define A(x) ((uint64_t)(uintptr_t)(x))  // an argument of the game's (OV_GUEST: the game's own code, or its translation)
typedef struct { void *w[4]; } gstr;  // the game's small string: 16 bytes or a pointer, the end, the end of the room
static void gstr_make(gstr *s) { memset(s, 0, sizeof *s), s->w[2] = s, s->w[3] = &s->w[2]; }
static const char *gstr_begin(const gstr *s) { return s->w[3] == &s->w[2] ? (const char *)s : s->w[0]; }
static size_t gstr_len(const gstr *s) { return (size_t)((const char *)s->w[2] - gstr_begin(s)); }
static void gstr_set(gstr *s, const char *t) {
  gstr_make(s);
  OV_GUEST(string_append, A(s), A(t), A(t + strlen(t)));
}
static void gstr_free(gstr *s) { OV_GUEST(efd_str_destroy, A(s)); }

static uint64_t *parse(const char *text) {
  const char *t = text;
  uint64_t *v = NULL;
  OV_GUEST(json_parse, A(&v), 0, A(&t));
  return v;
}
static void let_go(uint64_t *v) { OV_VCALL(v, RC_SLOT(json_node_release)); }

// --- made-up texts --------------------------------------------------------------------------------------------------
static char *mt;
static size_t mn, mcap;
static void put(const char *s, size_t n) {
  if (mn + n + 1 > mcap) mt = realloc(mt, mcap = (mn + n + 1) * 2);
  memcpy(mt + mn, s, n);
  mt[mn += n] = 0;
}
#define PUT(...) do { char b_[512]; put(b_, (size_t)snprintf(b_, sizeof b_, __VA_ARGS__)); } while (0)
static uint64_t rnd_state = 1;
static uint64_t rnd(uint64_t n) {
  rnd_state ^= rnd_state << 13, rnd_state ^= rnd_state >> 7, rnd_state ^= rnd_state << 17;
  return n ? rnd_state % n : rnd_state;
}
static uint64_t named;
static void put_name(void) {  // (a name twice in an object is rare, and the game's own code's to answer)
  static const char *const some[] = {"Stats", "Songs",       "PlayedCount", "Attributes", "SongKey",
                                     "a",     "",            "MasteryPeak", "string0",    "UIName"};
  if (rnd(3)) PUT("\"%s%llu\"", some[rnd(10)], (unsigned long long)(rnd(3000) ? named++ : rnd(400)));
  else PUT("\"%016llX%016llX\"", (unsigned long long)rnd(0), (unsigned long long)rnd(0));
}
static void put_number(void) {
  switch (rnd(9)) {
    case 0: PUT("%llu", (unsigned long long)rnd(1000)); break;
    case 1: PUT("%.6f", (double)(int64_t)rnd(0) / 9.3e15); break;
    case 2: PUT("-%.3f", (double)rnd(100000) / 1000); break;
    case 3: PUT("%.17g", (double)rnd(0) / 4294967296.0 / 4294967296.0); break;
    case 4: PUT("%llu.5", (unsigned long long)rnd(1u << 20)); break;
    case 5: PUT("0.%07llu5", (unsigned long long)rnd(10000000)); break;
    case 6: PUT("%llu", (unsigned long long)rnd(0) >> 11); break;
    case 7: PUT("0"); break;
    default: PUT("1400000000.%03llu", (unsigned long long)rnd(1000)); break;
  }
}
static void put_text(void) {
  static const char *const esc[] = {"\\\"", "\\\\", "\\/",             "\\b",     "\\t", "\\n",
                                    "\\f",  "\\r",  "\\u00C3\\u00A9", "\\u0041", "/",   "'"};
  put("\"", 1);
  for (uint64_t k = rnd(40); k; k--) {
    if (rnd(6)) PUT("%c", (int)("abcdefghijklmnopqrstuvwxyz ABCXYZ0189_-+.,:;{}[]()#%&!?"[rnd(55)]));
    else PUT("%s", esc[rnd(12)]);
  }
  put("\"", 1);
}
static void put_value(int depth) {
  uint64_t k = rnd(depth > 5 ? 6 : 10);
  if (k < 3) put_number();
  else if (k < 5) put_text();
  else if (k == 5) PUT("%s", (const char *[]){"true", "false", "null"}[rnd(3)]);
  else if (k < 8) {
    put("[", 1);
    for (uint64_t n = rnd(rnd(8) ? 6 : 80), i = 0; i < n; i++) {
      if (i) put(", ", 2);
      put_value(depth + 1);
    }
    put("]", 1);
  } else {
    put("{", 1);
    for (uint64_t n = rnd(rnd(8) ? 8 : 200), i = 0; i < n; i++) {
      if (i) put(", ", 2);
      put_name();
      put(" : ", 3);
      put_value(depth + 1);
    }
    put("}", 1);
  }
}

// --- a player's profile as the text of its save ---------------------------------------------------------------------
// The database as profile_text reads it: the document, whose Persistent.Profiles has the players' entries, and the
// names of the members a save has
typedef struct { uint8_t room[0x200]; } fake_db;
static void db_make(fake_db *db, uint64_t *document, gstr *names, int n) {
  memset(db, 0, sizeof *db);
  memcpy(db->room + 0x38, &document, 8);  // (profile_of_player reads it there)
  gstr *end = names + n;
  memcpy(db->room + RC_OFF(profile_members), &names, 8);
  memcpy(db->room + RC_OFF(profile_members) + 8, &end, 8);
}
static char *text_of(fake_db *db, size_t *n, double *took) {
  gstr s;
  gstr_make(&s);
  double t = now();
  OV_GUEST(profile_text, A(db), 0, A(&s));
  *took = now() - t;
  char *r = malloc((*n = gstr_len(&s)) + 1);
  memcpy(r, gstr_begin(&s), *n);
  r[*n] = 0;
  gstr_free(&s);
  return r;
}

// The names of an object's members, from its text: the top level alone
static int names_in(const char *t, char (*out)[128], int most) {
  int n = 0, depth = 0;
  for (; *t; t++) {
    if (*t == '"') {
      const char *b = ++t;
      while (*t && *t != '"') t += *t == '\\' && t[1] ? 2 : 1;
      const char *e = t++;
      while (*t == ' ') t++;
      if (depth == 1 && *t == ':' && e - b < 128 && n < most) memcpy(out[n], b, (size_t)(e - b)), out[n++][e - b] = 0;
      t--;
    } else if (*t == '{' || *t == '[') {
      depth++;
    } else if (*t == '}' || *t == ']') {
      depth--;
    }
  }
  return n;
}

enum { DOCS = 60, AGAIN = 40 };
typedef struct {
  char *text;         // the profile's
  uint64_t *document;
  gstr names[300];
  char name[300][128];
  int n;
  fake_db db;
  char *want;
  size_t want_n;
  double game, mine;
} doc;
static doc docs[DOCS + 1];

static void doc_make(doc *d, const char *profile) {
  d->text = strdup(profile);
  d->n = names_in(profile, d->name, 299);
  strcpy(d->name[d->n], "NotThere"), d->n++;
  for (int k = 0; k < d->n; k++) gstr_set(&d->names[k], d->name[k]);
  size_t n = strlen(profile) + 100;
  char *t = malloc(n);
  snprintf(t, n, "{\"Persistent\" : {\"Profiles\" : [%s]}}", profile);
  d->document = parse(t);
  free(t);
  CHECK(d->document, "the game's parser takes no text of mine");
  db_make(&d->db, d->document, d->names, d->n);
}

// --- a member by name -----------------------------------------------------------------------------------------------
static uint64_t *member(uint64_t *o, const char *name) {
  return (uint64_t *)(uintptr_t)OV_GUEST(json_object_member, A(o), A(name));
}
typedef struct { const char *name; uint64_t *object, *got[2]; } asked;
static asked *qs;
static size_t nq;
static void ask(uint64_t *o, const char *name) {
  static size_t cap;
  if (nq == cap) qs = realloc(qs, (cap = cap ? 2 * cap : 1024) * sizeof *qs);
  qs[nq++] = (asked){strdup(name), o, {0, 0}};
}
static uint64_t *object_in(uint64_t *v) { return (uint64_t *)(uintptr_t)OV_VCALL(v, RC_SLOT(json_node_object)); }
static uint64_t *entry_of(fake_db *db) {
  uint64_t *entry = NULL;
  OV_GUEST(profile_of_player, A(&entry), A(db), 0);
  return entry;
}

// --- a printf into a game string ------------------------------------------------------------------------------------
// (the arguments all on the stack, as an x86-64 va_list may have them, whichever processor this is)
static int format(gstr *out, const char *fmt, const uint64_t *args) {
  struct { uint32_t gp, fp; const uint64_t *overflow; void *saved; } va = {48, 176, args, NULL};
  return (int)OV_GUEST(string_format, A(out), A(fmt), A(&va));
}
static uint64_t dbl(double d) {
  uint64_t u;
  memcpy(&u, &d, 8);
  return u;
}
// Each line's length and text, one after another; the strings keep what they had, so short, long and in place come by
static void formats(void) {
  static gstr s[2];
  if (!s[0].w[2]) gstr_make(&s[0]), gstr_set(&s[1], "a text that is too long for the string itself");
  char longer[1500];
  memset(longer, 'x', sizeof longer - 1), longer[sizeof longer - 1] = 0;
#define F(fmt, ...) for (int k = 0; k < 2; k++) { \
    int r_ = format(&s[k], fmt, (uint64_t[]){__VA_ARGS__}); \
    PUT("%d %zu ", r_, gstr_len(&s[k])); \
    put(gstr_begin(&s[k]), gstr_len(&s[k])); }
  const uint64_t minus = (uint64_t)-1;
  F("%s", A(""))
  F("%02X%02X%02X%02X", 1, 0xab, 0, 255)
  F("urn:%s:%s:%s", A("application"), A("gamebryo-scenegraph"), A("aceshigh_lead"))
  F("string%d", 5)
  F("%.2f of %d, %5.1f%%", dbl(1.5), 7, dbl(99.95))
  F("%s_%s_%s.xblock %u %lld %c", A("a"), A("b"), A("c"), 4000000000u, (uint64_t)-9000000000ll, 'q')
  F("%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X", 0x9a, 1, 2, 0xff, 4, 5, 6, 7, 8, 9, 10, 11, 12,
    13, 14, 0x1ff)
  F("%d %d %d %u %x %X", 0, minus, 0x80000000, 0xffffffff, 0xdeadbeef, 0xffffffffcafe0000)
  F("%ld %lld %lu %lx", 1ull << 63, minus, minus, 1ull << 60)
  F("[%5d] [%05d] [%5d] [%05d] [%3x] [%08X] [%1d]", 42, 42, (uint64_t)-42, (uint64_t)-42, 0xabcd, 0xabc, 1234)
  F("100%% of %c%c", 'a', 'b')
  F("%-5d|%+d|%5s|%.3s|% d|%#x|%i|%o", 1, 2, A("ab"), A("abcdef"), 3, 4, 5, 6)
  F("%hhd %hd %zu %p", 300, 70000, 8, 0x1234)
  F("%s", A(longer))
  F("%s and more", A(longer + 480))
  F("%f %f %f %f %f %f %f", dbl(1), dbl(2), dbl(3), dbl(4), dbl(5), dbl(6), dbl(1e300))
  F("x", 0)
#undef F
}

// --- a text by its name, and among a list's -------------------------------------------------------------------------
// (string *out, object, name) of every question about a member, the strings with what they had before, short, long and
// in place; and a list's texts, each asked for, and some that are nearly there
enum { LISTS = 5 };
static uint64_t *lists[LISTS];
static void lists_make(void) {
  static const int sizes[LISTS] = {0, 1, 7, 64, 900};
  for (int k = 0; k < LISTS; k++) {
    mn = 0;
    put("[", 1);
    for (int j = 0; j < sizes[k]; j++)
      PUT("%s\"%s%d\"", j ? ", " : "", j % 3 ? "Song" : j ? "A song with a name of its own " : "", j ? j : 5);
    put("]", 1);
    lists[k] = parse(mt);
    CHECK(lists[k], "no list of %d", sizes[k]);
  }
}
static void texts_ask(double took[2]) {
  gstr s[2];
  gstr_make(&s[0]), gstr_set(&s[1], "a text that is too long for the string itself");
  size_t n = 0, there = 0;
  double t = now();
  for (int again = 0; again < 8; again++)
    for (size_t i = 0; i < nq; i++, n++) {
      uint64_t r = OV_GUEST(json_get_text, A(&s[i & 1]), A(qs[i].object), A(qs[i].name)) & 0xff;
      if (!again) {
        PUT("\n%d ", (int)r);
        put(gstr_begin(&s[i & 1]), gstr_len(&s[i & 1]));
      }
      there += r;
    }
  took[0] = (now() - t) / (double)n;
  PUT("\n%zu there; nothing: %d %d\n", there, (int)(OV_GUEST(json_get_text, A(&s[0]), 0, A("a")) & 0xff),
      (int)(OV_GUEST(json_get_text, A(&s[0]), A(qs[0].object), 0) & 0xff));
  took[1] = 0, n = 0;
  for (int k = 0; k < LISTS; k++) {
    uint64_t *owner[8] = {0};
    owner[RC_OFF(json_list_array) / 8] = lists[k];
    for (int j = 0; j < 60; j++, n++) {
      char name[80];
      snprintf(name, sizeof name, j % 4 == 3 ? "Son%d" : j % 3 ? "Song%d" : "A song with a name of its own %d",
               j * (k + 1));
      gstr_free(&s[0]), gstr_set(&s[0], j == 1 ? "" : j == 2 ? "5" : name);
      t = now();
      int r = (int)(OV_GUEST(json_list_has, A(owner), A(&s[0])) & 0xff);
      took[1] += now() - t;
      PUT("%d", r);
    }
    PUT("\n");
  }
  took[1] /= (double)n;
  gstr_free(&s[0]), gstr_free(&s[1]);
}

// --- the interned keys ----------------------------------------------------------------------------------------------
// Four threads take and let go the same few hundred names, so that a key comes, stays and goes all the time
enum { KEY_STEPS = 100000 };
static void key_name(char t[48], int k) {
  snprintf(t, 48, "%s%d", k & 1 ? "json test " : "json test, a longer name than a string has room for ", k);
}
static void *keys_thread(void *arg) {
  uint64_t r = (uint64_t)(uintptr_t)arg * 0x9e3779b97f4a7c15ull | 1, bad = 0;
  uint64_t *held[64] = {0};
  int which[64];
  for (int i = 0; i < KEY_STEPS; i++) {
    r ^= r << 13, r ^= r >> 7, r ^= r << 17;
    int k = (int)(r >> 20 & 63);
    char t[48];
    if (held[k]) {
      key_name(t, which[k]);
      bad += strcmp(gstr_begin((const gstr *)held[k]), t) != 0 || *(int32_t *)((uint8_t *)held[k] + 0x28) < 1;
      OV_GUEST(json_key_free, A(&held[k]));
      held[k] = NULL;
    } else {
      which[k] = (int)(r >> 40 & 255);
      key_name(t, which[k]);
      if (r >> 50 & 1) {
        OV_GUEST(json_key_make, A(&held[k]), A(t));
      } else {
        gstr s;
        gstr_set(&s, t);
        held[k] = (uint64_t *)(uintptr_t)OV_GUEST(json_key_of, A(&s));
        gstr_free(&s);
      }
    }
  }
  for (int k = 0; k < 64; k++)
    if (held[k]) OV_GUEST(json_key_free, A(&held[k]));
  return (void *)(uintptr_t)bad;
}
static uint64_t keys_there(void) { return (*DATA(uint64_t **, json_key_table))[4]; }
static double keys(void) {
  pthread_t th[4];
  uint64_t before = keys_there(), bad = 0;
  double t = now();
  for (int k = 0; k < 4; k++) pthread_create(&th[k], NULL, keys_thread, (void *)(uintptr_t)(k + 1));
  for (int k = 0; k < 4; k++) {
    void *r;
    pthread_join(th[k], &r);
    bad += (uint64_t)(uintptr_t)r;
  }
  t = now() - t;
  CHECK(!bad, "%llu keys held by a thread were not theirs", (unsigned long long)bad);
  CHECK(keys_there() == before, "%lld keys are left in the table", (long long)(keys_there() - before));
  return t;
}

// --- an object that gets members, and loses some --------------------------------------------------------------------
typedef struct { uint8_t *at[4], *end; } pairs;  // its pairs in turn: the pair, its block, the block's end, the map
static pairs walk(uint64_t *o) {
  pairs w;
  memcpy(w.at, (uint8_t *)o + RC_OFF(json_object_members) + 0x10, sizeof w.at);
  memcpy(&w.end, (uint8_t *)o + RC_OFF(json_object_members) + 0x30, 8);
  return w;
}
static void walk_on(pairs *w) {
  if ((w->at[0] += 16) == w->at[2]) memcpy(&w->at[1], w->at[3] += 8, 8), w->at[0] = w->at[1], w->at[2] = w->at[1] + 0x200;
}
// What it holds, written down: each member's name, the count of its key, its value's count and place in the text
static void members_put(uint64_t *o) {
  for (pairs w = walk(o); w.at[0] != w.end; walk_on(&w)) {
    uint64_t *pair = (uint64_t *)w.at[0], *v = (uint64_t *)pair[1];
    PUT("%s %d %d ", gstr_begin((const gstr *)pair[0]), *(int32_t *)(pair[0] + 0x28), v ? *(int32_t *)(v + 1) : -1);
    uint64_t *in = v ? object_in(v) : NULL, *n = in ? member(in, "n") : NULL;
    if (n) PUT("%.0f\n", *(double *)((uint8_t *)n + RC_OFF(json_number_value)));
  }
  PUT(";\n");
}
static char *objects(double *took) {
  static const int sizes[] = {0, 1, 2, 3, 5, 31, 32, 33, 34, 63, 64, 65, 200, 1000, 4000};
  enum { SIZES = sizeof sizes / sizeof *sizes };
  uint64_t before = keys_there();
  size_t cap = 1u << 20, n;
  char *text = malloc(cap), name[48];
  mn = 0;
  *took = 0;
  for (int k = 0; k < SIZES; k++) {
    const int many = sizes[k];
    n = (size_t)sprintf(text, "{");
    for (int j = 0; j < many; j++) {
      n += (size_t)sprintf(text + n, "%s\"put %d %d\" : {\"n\" : %d}", j ? ", " : "", k, j, j);
      if (n > cap - 200) text = realloc(text, cap *= 2);
    }
    sprintf(text + n, "}");
    double t = now();
    uint64_t *v = parse(text), *o = v ? object_in(v) : NULL;
    *took += now() - t;
    CHECK(o, "no object of %d members", many);
    if (!o) continue;
    members_put(o);
    uint64_t r = 88172645463325252ull;
    for (int i = 0; i < 2 * many && i < 400; i++) {  // some taken out, and some of those put in again
      r ^= r << 13, r ^= r >> 7, r ^= r << 17;
      uint64_t *key = NULL, *value = NULL;
      snprintf(name, sizeof name, "put %d %d", k, (int)(r % (uint64_t)many));
      OV_GUEST(json_key_make, A(&key), A(name));
      if (OV_GUEST(json_object_remove, A(o), A(&key)) & 1) PUT("-%s\n", name);
      else if (r >> 40 & 1) {
        value = parse("{\"n\" : 7}");
        OV_GUEST(json_object_set, A(o), A(&key), A(&value));
        PUT("+%s\n", name);
        let_go(value);
      }
      OV_GUEST(json_key_free, A(&key));
      if (many < 100 || i % 64 == 0) members_put(o);
    }
    members_put(o);
    let_go(v);
  }
  free(text);
  CHECK(keys_there() == before, "%lld keys of objects let go are left", (long long)(keys_there() - before));
  return strdup(mt);
}

// --- what the menus ask for ------------------------------------------------------------------------------------------
// The manifests as the database has them: a document of songs' headers and tuning definitions, made up. (A tuning that is
// not among them is the text for a custom one, which needs the game's localizer: a run's.)
static uint64_t *manifests, reference[8];
static fake_db menus;
typedef struct { uint64_t *lesson[40], *tuning[40]; int nl, nt; uint64_t *entry; uint8_t id[64][16]; int nid; } asks;
static asks m;
static void menus_make(doc *profile) {
  mn = 0;
  PUT("{\"Songs\" : {\"Headers\" : {");
  for (int k = 0; k < 1500; k++)
    PUT("%s\"%016llX%016llX\" : {\"%s\" : {\"SongName\" : \"A song\", \"%s\" : \"key%d\", \"AlbumArt\" : \"urn:%d\"}}",
        k ? ", " : "", (unsigned long long)rnd(0), (unsigned long long)rnd(0), k % 97 == 5 ? "Other" : "Attributes",
        k % 89 == 3 ? "Key" : "SongKey", k % 700, k);
  PUT("}, \"Entries\" : {}}, \"TuningDefinitions\" : {");
  for (int k = 0; k < 25; k++) {
    PUT("%s\"Tuning%d\" : {\"UIName\" : \"$[%d]Tuning number %d\", \"Strings\" : {", k ? ", " : "", k, 34000 + k, k);
    for (int j = 0; j < 6; j++) PUT("%s\"string%d\" : %d", j ? ", " : "", j, j ? -(k * j) % 5 : -k);
    PUT("}}");
  }
  PUT("}}");
  manifests = parse(mt);
  CHECK(manifests, "no manifests");
  menus = profile->db;
  reference[2] = A(manifests);
  uint64_t *r = reference;
  memcpy(menus.room + 0x40, &r, 8);  // (manifest_document and manifest_songs read it there)
  *DATA(uint64_t *, tone_context) = A(&menus);
  for (int k = 0; k < 40; k++) {
    char t[400];
    snprintf(t, sizeof t, k % 7 == 6 ? "{\"LessonKey\" : \"x\"}" : "{\"EtudeKey\" : \"key%d\"}", k * 23);
    m.lesson[m.nl++] = parse(t);
    int d = k % 25, n = snprintf(t, sizeof t, "{");
    for (int j = 0; j < 6; j++)
      n += snprintf(t + n, sizeof t - (size_t)n, "%s\"string%d\" : %d", j ? ", " : "", j, j ? -(d * j) % 5 : -d);
    snprintf(t + n, sizeof t - (size_t)n, "}");
    m.tuning[m.nt++] = parse(t);
  }
  uint64_t *songs = member(entry_of(&menus), "Stats.Songs");
  static char all[300][128];
  const char *at = strstr(profile->text, "\"Songs\""), *b = at ? strstr(at, "{") : NULL;
  int found = songs && b ? names_in(b, all, 60) : 0;
  for (int k = 0; k < 64; k++) {
    static const uint8_t order[16] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
    for (int j = 0; j < 16; j++) {
      unsigned byte = (unsigned)rnd(256);
      if (k < found && strlen(all[k]) == 32) sscanf(all[k] + 2 * j, "%2X", &byte);
      m.id[k][order[j]] = (uint8_t)byte;
    }
    m.nid++;
  }
}
// The answers of one side: addresses, and the texts; the counts of what was asked for are to be as they were
static size_t menus_ask(uint64_t *got, char *texts, double took[3]) {
  size_t n = 0;
  gstr a, b;
  double t0 = now();
  for (int k = 0; k < m.nid; k++)
    for (int part = 0; part < 4; part++) {
      uint64_t *v = NULL;
      OV_GUEST(song_stats_of, A(&v), 0, 0, A(m.id[k]), part, 0);
      got[n++] = A(v);
      if (v) got[n++] = *(uint32_t *)((uint8_t *)v + 8), let_go(v);  // (its count, with the reference it gave)
    }
  double t1 = now();
  for (int k = 0; k < m.nl; k++) {
    uint64_t *v = NULL;
    OV_GUEST(record_by_etude, A(&v), 0, A(&m.lesson[k]));
    got[n++] = A(v);
    if (v) got[n++] = *(uint32_t *)((uint8_t *)v + 8), let_go(v);
  }
  double t2 = now();
  for (int k = 0; k < m.nt; k++) {
    gstr_set(&a, "was"), gstr_set(&b, "a text longer than sixteen characters");
    OV_GUEST(tuning_name, A(&a), A(&b), A(&m.tuning[k]), 0);
    texts += sprintf(texts, "%s|%s\n", gstr_begin(&a), gstr_begin(&b));
    gstr_free(&a), gstr_free(&b);
  }
  took[0] = (t1 - t0) / (4 * m.nid), took[1] = (t2 - t1) / m.nl, took[2] = (now() - t2) / m.nt;
  return n;
}

// Songs that go and come between a lesson's questions, both ways compared for each (RS_NATIVE_JSON=check's mode)
static void songs_come_and_go(void) {
  uint64_t *headers = member(manifests, "Songs.Headers");
  for (int k = 0; k < 400; k++) {
    uint64_t *v = NULL, *lesson = m.lesson[rnd((uint64_t)m.nl)], *key = NULL;
    OV_GUEST(record_by_etude, A(&v), 0, A(&lesson));
    if (v) let_go(v);
    if (k % 3) continue;
    char t[128];
    if (k % 2) {  // the first with a key goes, or its key is another; else one more comes, to any place
      pairs first = walk(headers);
      for (uint64_t n = rnd(1000); n && first.at[0] != first.end; n--) walk_on(&first);
      OV_GUEST(json_key_make, A(&key), A(gstr_begin((const gstr *)((uint64_t *)first.at[0])[0])));
      OV_GUEST(json_object_remove, A(headers), A(&key));
    } else {
      snprintf(t, sizeof t, "%016llX", (unsigned long long)rnd(0));
      OV_GUEST(json_key_make, A(&key), A(t));
    }
    if (k % 4) {
      snprintf(t, sizeof t, "{\"Attributes\" : {\"SongKey\" : \"key%d\"}}", (int)rnd(900));
      v = parse(t);
      OV_GUEST(json_object_set, A(headers), A(&key), A(&v));
      let_go(v);
    }
    OV_GUEST(json_key_free, A(&key));
  }
}

static char *read_file(const char *path, size_t *n) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  char *b = malloc(1u << 26);
  *n = fread(b, 1, (1u << 26) - 1, f);
  b[*n] = 0;
  fclose(f);
  return b;
}

int main(int argc, char **argv, char **envp) {
  if (argc < 2) {
    fprintf(stderr, "usage: json_test IMAGE [PROFILE [KEEP]]\n");
    return 2;
  }
  setenv("RS_DARWIN_LOG", "0", 1);
  rsl_info info;
  if (rsl_load(argv[1], 0, &info)) return 1;
  rsl_direct_image(info.lo, info.hi);
  rsl_run_initializers(argc, argv, envp);
  begin();
  OV_GUESTV(json_tables_make, NULL, 0);
  *DATA(uint8_t *, json_keys_shared) = 1;  // as with the game's threads there

  int n = 0, most = getenv("RS_EMULATED") ? 12 : DOCS;  // (an emulated processor's time)
  if (argc > 2) {
    size_t size;
    char *b = read_file(argv[2], &size);
    uint8_t *t = NULL;
    uint32_t tn = 0;
    if (b && !memcmp(b, "EVAS", 4)) {
      rsg_profile_decode((uint8_t *)b, (uint32_t)size, DATA(const uint8_t *, key_profile), false, 0, &t, &tn);
      b = (char *)t;
      if (b && argc > 3) {
        FILE *f = fopen(argv[3], "wb");
        if (f) fwrite(b, 1, strlen(b), f), fclose(f);
      }
    }
    CHECK(b, "no profile in %s", argv[2]);
    if (b) doc_make(&docs[n++], b);
  }
  int real = n;
  for (; n < most; n++) {
    mn = 0;
    put("{", 1);
    for (uint64_t k = 0, m = 1 + rnd(20); k < m; k++) {
      if (k) put(", ", 2);
      put_name();
      put(" : ", 3);
      put_value(1);
    }
    put("}", 1);
    doc_make(&docs[n], mt);
  }
  for (int k = 0; k < n; k++) {  // every name of a document's top two levels, some that aren't there, and paths
    uint64_t *o = object_in(docs[k].document);
    ask(o, "Persistent"), ask(o, "Persisten"), ask(o, "Persistent.Profiles"), ask(o, "");
    uint64_t *entry = entry_of(&docs[k].db);
    for (int j = 0; j < docs[k].n; j++) {
      ask(entry, docs[k].name[j]);
      uint64_t *v = member(entry, docs[k].name[j]), *in = v ? object_in(v) : NULL;
      char some[8][128];
      if (in) {
        char path[300];
        for (int i = 0; i < 8; i++) {
          snprintf(some[i], 128, "%s%llu", i & 1 ? "Songs" : "string", (unsigned long long)rnd(400));
          ask(in, some[i]);
        }
        snprintf(path, sizeof path, "%s.%s", docs[k].name[j], some[0]);
        ask(entry, path);
      }
    }
  }
  if (real) {  // and every name anywhere in the profile, of its busiest objects
    static char all[300][128];
    const char *p = strstr(docs[0].text, "\"Songs\"");
    uint64_t *entry = entry_of(&docs[0].db);
    uint64_t *v = member(entry, "Stats.Songs"), *in = v ? object_in(v) : NULL;
    int m = p && in ? names_in(strchr(p, '{'), all, 300) : 0;
    for (int i = 0; i < m; i++) ask(in, all[i]);
  }

  menus_make(&docs[0]);
  lists_make();
  double lookups[2] = {0, 0}, keys_took[2], menus_took[2][3], texts_took[2][2];
  static uint64_t answers[2][1024];
  static char names[2][8192];
  size_t nanswers[2];
  char *formatted[2], *held[2];
  double objects_took[2];
  for (int side = 0; side < 2; side++) {
    if (side) {
      int in = put_in();
      CHECK(in > 0, "no native function put in");
      printf("json test: %d of the game's functions run natively\n", in);
    }
    for (int k = 0; k < n; k++) {
      doc *d = &docs[k];
      size_t len;
      double took, best = 1e9;
      char *t = NULL;
      for (int i = 0; i < (k < real ? 20 : 1); i++) {
        free(t);
        t = text_of(&d->db, &len, &took);
        if (took < best) best = took;
      }
      if (!side) d->want = t, d->want_n = len, d->game = best;
      else {
        d->mine = best;
        size_t at = 0;
        while (at < len && at < d->want_n && t[at] == d->want[at]) at++;
        CHECK(len == d->want_n && at == len, "document %d: the texts differ at %zu (%zu and %zu bytes): %.40s | %.40s", k,
              at, d->want_n, len, d->want + (at > 10 ? at - 10 : 0), t + (at > 10 ? at - 10 : 0));
      }
    }
    mn = 0;
    formats();
    texts_ask(texts_took[side]);
    formatted[side] = strdup(mt);
    held[side] = objects(&objects_took[side]);
    keys_took[side] = keys();
    nanswers[side] = menus_ask(answers[side], names[side], menus_took[side]);
    double t0 = now();
    for (int again = 0; again < AGAIN; again++)
      for (size_t i = 0; i < nq; i++) qs[i].got[side] = member(qs[i].object, qs[i].name);
    lookups[side] = now() - t0;
    for (size_t i = 0; i < nq; i++)
      CHECK(OV_GUEST(json_object_find, A(qs[i].object), A(qs[i].name)) == A(qs[i].got[side]),
            "the two look-ups of %s differ", qs[i].name);
  }
  size_t found = 0;
  for (size_t i = 0; i < nq; i++) {
    CHECK(qs[i].got[0] == qs[i].got[1], "the member %s: %p and %p", qs[i].name, (void *)qs[i].got[0],
          (void *)qs[i].got[1]);
    found += qs[i].got[0] != NULL;
  }
  const double ns = 1e9 / AGAIN / (double)nq, key_ns = 1e9 / (4 * KEY_STEPS);
  printf("members by name: %zu asked, %zu there; the game's %.0f ns each, the native %.0f\n", nq, found,
         lookups[0] * ns, lookups[1] * ns);
  size_t at = 0;
  while (formatted[0][at] && formatted[0][at] == formatted[1][at]) at++;
  CHECK(formatted[0][at] == formatted[1][at], "the texts differ at %zu: %.60s | %.60s", at, formatted[0] + at,
        formatted[1] + at);
  at = 0;
  while (held[0][at] && held[0][at] == held[1][at]) at++;
  CHECK(held[0][at] == held[1][at], "what objects hold differs at %zu: %.60s | %.60s", at, held[0] + at, held[1] + at);
  CHECK(nanswers[0] == nanswers[1] && !memcmp(answers[0], answers[1], 8 * nanswers[0]),
        "the songs' records differ (%zu and %zu answers)", nanswers[0], nanswers[1]);
  CHECK(!strcmp(names[0], names[1]), "the tunings' names differ: %.200s | %.200s", names[0], names[1]);
  printf("objects of up to 4,000 members made of their texts: the game's %.1f ms, the native %.1f; %zu bytes of what they hold\n",
         objects_took[0] * 1e3, objects_took[1] * 1e3, strlen(held[0]));
  static const char *const what[3] = {"a player's record of a song", "a lesson's song", "a tuning's name"};
  for (int k = 0; k < 3; k++)
    printf("%s: the game's %.1f us, the native %.1f\n", what[k], menus_took[0][k] * 1e6, menus_took[1][k] * 1e6);
  printf("a text by its name: the game's %.0f ns, the native %.0f; "
         "a text among a list's: the game's %.1f us, the native %.1f\n",
         texts_took[0][0] * 1e9, texts_took[1][0] * 1e9, texts_took[0][1] * 1e6, texts_took[1][1] * 1e6);
  printf("keys taken and let go by four threads: the game's %.0f ns each, the native %.0f\n", keys_took[0] * key_ns,
         keys_took[1] * key_ns);
  double game = 0, mine = 0;
  size_t bytes = 0;
  for (int k = real; k < n; k++) game += docs[k].game, mine += docs[k].mine, bytes += docs[k].want_n;
  printf("a save's text: %d made-up profiles, %.1f MB: the game's %.1f ms, the native %.1f\n", n - real,
         (double)bytes / 1e6, game * 1e3, mine * 1e3);
  if (real)
    printf("a save's text: the profile given, %.2f MB: the game's %.2f ms, the native %.2f\n",
           (double)docs[0].want_n / 1e6, docs[0].game * 1e3, docs[0].mine * 1e3);
  rs_json_set_mode(2);
  songs_come_and_go();
  double unused[2];
  texts_ask(unused);
  for (int k = 0; k < LISTS; k++) let_go(lists[k]);
  for (int k = 0; k < n; k++) let_go(docs[k].document);
  CHECK(!rs_json_different(), "the two ways differ (RS_NATIVE_JSON=check)");
  if (failures) printf("json test: %d of %d checks failed\n", failures, checks);
  else printf("json test: all %d checks passed\n", checks);
  return failures != 0;
}
