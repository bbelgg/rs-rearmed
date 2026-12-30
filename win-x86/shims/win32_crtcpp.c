// C++'s part of our own C runtime DLLs (win32_crtown.c): the exceptions that they throw, the types that their classes have,
// the tables of the streams' base classes, and what the native functions (win32_crteh.c, win32_crtstream.c) leave to the
// pair's own.
//
// The tables are the ones that every compiler for Windows writes and that a catch, a typeid or a dynamic_cast of the
// game's reads (clang: lib/CodeGen/MicrosoftCXXABI.cpp): a type is {a table, 0, its decorated name}; before a class's
// virtual functions stands a locator, which leads to the type and its bases; a throw has the list of the types that catch
// it. Which classes there are, and which bases they have, is C++'s, and what Microsoft's catch and typeid tell
// (win-x86/crt/tests, left_probe.c has the lists of both compared).
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rc32.h"
#include "win32_crt.h"
#include "win32_crtown.h"
#include "win32_shims.h"

#define ld w32_rd32
#define st w32_wr32
static uint32_t self(rc_ctx *c) { return (uint32_t)c->r[1]; }
static uint32_t arg(rc_ctx *c, int k) { return ld((uint32_t)c->r[4] + 4 + 4 * (uint32_t)k); }
static void leave(rc_ctx *c, uint32_t v, int n) {  // `ret 4n`
  w32_crt_ret(c);
  c->r[0] = v;
  c->r[4] = (uint32_t)(c->r[4] + 4 * (uint32_t)n);
}
// The export of the pair that the program has, by its name
static uint32_t of_pair(const char *dll, const char *name) {
  uint32_t g = rc32_image_export(rc32_image_base(dll), name);
  if (!g) fprintf(stderr, "lp: %s has no %s\n", dll, name), rc_fail("w32: an export is missing", 0);
  return g;
}
#define CRT(name) of_pair("msvcr100.dll", name)
#define CPP(name) of_pair("msvcp100.dll", name)
static uint32_t member(rc_ctx *c, uint32_t fn, uint32_t o, const uint32_t *a, int n) {
  return w32_guest_call(c, fn, W32_THISCALL, o, a, n, 0);
}

// --- tables -----------------------------------------------------------------------------------------------------------
static uint32_t words(int cpp, const uint32_t *w, int n) {
  uint32_t g = w32_own_room(cpp, 4 * (uint32_t)n);
  memcpy(RC32_H(g), w, 4 * (size_t)n);
  return g;
}
#define WORDS(cpp, ...) words(cpp, (uint32_t[]){__VA_ARGS__}, (int)(sizeof((uint32_t[]){__VA_ARGS__}) / 4))
static uint32_t vt_type;  // type_info's own table
static uint32_t type(int cpp, const char *name) {
  uint32_t g = w32_own_room(cpp, 8 + (uint32_t)strlen(name) + 1);
  st(g, vt_type), strcpy(RC32_H(g + 8), name);
  return g;
}
// One of the classes in a hierarchy's list: {type, how many of the next are its bases, where it lies: from the object's
// start, the place of its table of virtual bases (-1: none), its place in that, 0x40: a hierarchy of its own follows; 0x10:
// a virtual base}
#define NO 0xffffffffu
static uint32_t base(int cpp, uint32_t ty, uint32_t bases, uint32_t at, uint32_t pd, uint32_t vd, uint32_t flags, uint32_t hier) {
  return WORDS(cpp, ty, bases, at, pd, vd, flags | 0x40, hier);
}
static uint32_t locator(int cpp, uint32_t offset, uint32_t ty, uint32_t hier) { return WORDS(cpp, 0, offset, 0, ty, hier); }

// --- the exceptions: {the table, the text, whether it is the object's own copy} -------------------------------------------
#define OWN(k) W32_OWN_##k
static const struct { const char *name; int base, cpp; } classes[OWN(CLASSES)] = {
    [OWN(EXCEPTION)] = {".?AVexception@std@@", -1, 0},
    [OWN(BAD_ALLOC)] = {".?AVbad_alloc@std@@", OWN(EXCEPTION), 0},
    [OWN(BAD_CAST)] = {".?AVbad_cast@std@@", OWN(EXCEPTION), 0},
    [OWN(BAD_TYPEID)] = {".?AVbad_typeid@std@@", OWN(EXCEPTION), 0},
    [OWN(NON_RTTI)] = {".?AV__non_rtti_object@std@@", OWN(BAD_TYPEID), 0},
    [OWN(LENGTH_ERROR)] = {".?AVlength_error@std@@", -2, 1},   // -2: std::logic_error, which nothing throws by itself
    [OWN(OUT_OF_RANGE)] = {".?AVout_of_range@std@@", -2, 1},
    [OWN(FAILURE)] = {".?AVfailure@ios_base@std@@", -3, 1},    // -3: std::system_error, a runtime_error with a code after it
};
#define LOGIC OWN(CLASSES)
#define RUNTIME (OWN(CLASSES) + 1)
#define SYSTEM (OWN(CLASSES) + 2)
#define ALL (OWN(CLASSES) + 3)
#define HAS_CODE(k) ((k) == OWN(FAILURE) || (k) == SYSTEM)
static const char *name_of(int k) {
  return k == LOGIC ? ".?AVlogic_error@std@@" : k == RUNTIME ? ".?AVruntime_error@std@@" :
         k == SYSTEM ? ".?AVsystem_error@std@@" : classes[k].name;
}
static int base_of(int k) {
  int b = k == SYSTEM ? RUNTIME : k >= OWN(CLASSES) ? OWN(EXCEPTION) : classes[k].base;
  return b == -2 ? LOGIC : b == -3 ? SYSTEM : b;
}
static struct { uint32_t type, bcd, hier, table, thrown; } X[ALL];

static uint32_t crt_of(rc_ctx *c, const char *name, uint32_t o, const uint32_t *a, int n) { return member(c, CRT(name), o, a, n); }
static void copy_as(rc_ctx *c, int k) {  // the copy a handler takes by value: (the thrown one)
  uint32_t o = self(c), a = arg(c, 0);
  crt_of(c, "??0exception@std@@QAE@ABV01@@Z", o, &a, 1);
  st(o, X[k].table);
  if (HAS_CODE(k)) st(o + 12, ld(a + 12)), st(o + 16, ld(a + 16));
  leave(c, o, 1);
}
static void ends(rc_ctx *c) {  // every one of the classes' destructor
  crt_of(c, "??1__non_rtti_object@std@@UAE@XZ", self(c), 0, 0);
  leave(c, 0, 0);
}
static void give_back(rc_ctx *c, uint32_t p) { w32_guest_call(c, CRT("??3@YAXPAX@Z"), W32_CDECL, 0, &p, 1, 0); }
static void deletes(rc_ctx *c) {  // (1: the memory too, 2: an array, its count before it)
  uint32_t o = self(c), how = arg(c, 0);
  if (how & 2) {
    uint32_t n = ld(o - 4);
    while (n--) crt_of(c, "??1__non_rtti_object@std@@UAE@XZ", o + 12 * n, 0, 0);
    o -= 4;
  } else {
    crt_of(c, "??1__non_rtti_object@std@@UAE@XZ", o, 0, 0);
  }
  if (how & 1) give_back(c, o);
  leave(c, o, 1);
}
#define COPY(k) static void copy_##k(rc_ctx *c) { copy_as(c, k); }
COPY(0) COPY(1) COPY(2) COPY(3) COPY(4) COPY(5) COPY(6) COPY(7) COPY(8) COPY(9) COPY(10)

static void exceptions(void) {
  static const char *const copies[ALL] = {"!copy 0", "!copy 1", "!copy 2", "!copy 3", "!copy 4", "!copy 5", "!copy 6", "!copy 7",
                                          "!copy 8", "!copy 9", "!copy 10"};
  uint32_t what = CRT("?what@exception@std@@UBEPBDXZ"), caught[ALL];
  static const int order[ALL] = {OWN(EXCEPTION), LOGIC, RUNTIME, SYSTEM, OWN(BAD_ALLOC), OWN(BAD_CAST), OWN(BAD_TYPEID), OWN(NON_RTTI),
                                 OWN(LENGTH_ERROR), OWN(OUT_OF_RANGE), OWN(FAILURE)};
  for (int i = 0; i < ALL; i++) {
    int k = order[i], cpp = k >= OWN(CLASSES) || classes[k].cpp, chain[5], n = 0;
    for (int b = k; b >= 0; b = base_of(b)) chain[n++] = b;
    X[k].type = type(cpp, name_of(k));
    X[k].hier = w32_own_room(cpp, 16);
    X[k].bcd = base(cpp, X[k].type, (uint32_t)n - 1, 0, NO, 0, 0, X[k].hier);
    uint32_t list = w32_own_room(cpp, 4 * (uint32_t)n), types = w32_own_room(cpp, 4 * (uint32_t)n + 4);
    st(X[k].hier + 8, (uint32_t)n), st(X[k].hier + 12, list), st(types, (uint32_t)n);
    caught[k] = WORDS(cpp, 0, X[k].type, 0, NO, 0, HAS_CODE(k) ? 20 : 12, w32_own_at(copies[k]));
    for (int j = 0; j < n; j++) st(list + 4 * (uint32_t)j, X[chain[j]].bcd), st(types + 4 + 4 * (uint32_t)j, caught[chain[j]]);
    X[k].table = WORDS(cpp, locator(cpp, 0, X[k].type, X[k].hier), w32_own_at(cpp ? "!delete an exception " : "!delete an exception"), what) + 4;
    X[k].thrown = WORDS(cpp, 0, w32_own_at(cpp ? "!end an exception " : "!end an exception"), 0, types);
  }
}
_Noreturn void w32_own_throw_at(rc_ctx *c, int which, uint32_t text) {
  uint32_t esp = (uint32_t)c->r[4], o = (esp - 32) & ~15u, at = o - 16;
  st(at, text);
  c->r[4] = at - 16;
  rc32_call(c, CRT("??0exception@std@@QAE@ABQBD@Z"), &at, 1, o, 0, 0);
  st(o, X[which].table);
  if (HAS_CODE(which)) st(o + 12, 1), st(o + 16, w32_own_at("?_BADOFF@std@@3_JB"));  // ("stream", of a kind that says nothing)
  rc32_call(c, CRT("_CxxThrowException"), (uint32_t[]){o, X[which].thrown}, 2, 0, 0, 0);
  rc_fail("w32: _CxxThrowException came back", 0);
}
_Noreturn void w32_own_throw(rc_ctx *c, int which, const char *text) { w32_own_throw_at(c, which, w32_gstr(text)); }
_Noreturn void w32_own_rethrow(rc_ctx *c) {
  rc32_call(c, CRT("_CxxThrowException"), (uint32_t[]){0, 0}, 2, 0, 0, 0);
  rc_fail("w32: _CxxThrowException came back", 0);
}
// std::exception's constructor, which win32_crteh.c runs once for the table that it writes
static void exc_ctor(rc_ctx *c) {
  uint32_t o = self(c);
  st(o, X[OWN(EXCEPTION)].table), st(o + 4, 0), st(o + 8, 0);
  leave(c, o, 0);
}

// --- the names of types for people ---------------------------------------------------------------------------------------
// ".?AV?$vector@HV?$allocator@H@std@@@std@@" is "class std::vector<int,class std::allocator<int> >". What this can't read (a
// name within a function, a template of a function's address) stays as it is
typedef struct und { const char *p; int bad, names, types; const char *name[10], *type[10]; void **made; int depth; } und;
static const char *join(und *u, const char *f, ...) {  // a text, for as long as the name is made
  va_list ap;
  char *t = 0;
  va_start(ap, f);
  int n = vsnprintf(0, 0, f, ap);
  va_end(ap);
  void **block = n >= 0 && n < 1 << 16 ? malloc(sizeof(void *) + (size_t)n + 1) : 0;
  if (!block) return u->bad = 1, "";
  block[0] = *u->made, *u->made = block, t = (char *)(block + 1);
  va_start(ap, f);
  vsnprintf(t, (size_t)n + 1, f, ap);
  va_end(ap);
  return t;
}
static const char *und_type(und *u, const char *around);
static long und_number(und *u) {
  int neg = *u->p == '?';
  long v = 0;
  u->p += neg;
  if (*u->p >= '0' && *u->p <= '9') return v = *u->p++ - '0' + 1, neg ? -v : v;
  for (; *u->p >= 'A' && *u->p <= 'P'; u->p++) v = v * 16 + (*u->p - 'A');
  if (*u->p++ != '@') u->bad = 1, u->p--;
  return neg ? -v : v;
}
// Types up to `last`; a longer one can be meant by its number later
static const char *und_list(und *u, int is_template) {
  const char *t = "";
  while (!u->bad && *u->p && *u->p != '@' && !(*u->p == 'Z' && !is_template)) {
    const char *from = u->p, *one;
    if (*u->p >= '0' && *u->p <= '9') {
      int k = *u->p++ - '0';
      one = k < u->types ? u->type[k] : (u->bad = 1, "");
    } else {
      if (is_template && !strncmp(u->p, "$0", 2)) u->p += 2, one = join(u, "%ld", und_number(u));
      else one = und_type(u, "");
      if (u->p - from > 1 && u->types < 10) u->type[u->types++] = one;
    }
    t = join(u, "%s%s%s", t, *t ? "," : "", one);
    if (!is_template && !strcmp(t, "void")) return t;  // (no parameters: nothing ends the list)
  }
  if (*u->p == 'Z') t = join(u, "%s%s...", t, *t ? "," : "");  // (any number of them)
  if (*u->p) u->p++;
  else u->bad = 1;
  return t;
}
static const char *und_word(und *u) {
  const char *e = strchr(u->p, '@');
  if (!e) return u->bad = 1, "";
  const char *t = join(u, "%.*s", (int)(e - u->p), u->p);
  u->p = e + 1;
  return t;
}
static const char *und_name(und *u) {  // parts, the innermost first, up to an @
  const char *whole = "";
  while (!u->bad && *u->p != '@') {
    const char *t;
    int keep = 1;
    if (*u->p >= '0' && *u->p <= '9') {
      int k = *u->p++ - '0';
      t = k < u->names ? u->name[k] : (u->bad = 1, "");
      keep = 0;
    } else if (!strncmp(u->p, "?$", 2)) {
      und in = {.p = u->p + 2, .made = u->made, .depth = u->depth};  // (numbers in it count its own)
      const char *n = und_word(&in);
      in.name[in.names++] = n;
      const char *a = und_list(&in, 1);
      t = join(u, "%s<%s%s>", n, a, *a && a[strlen(a) - 1] == '>' ? " " : "");
      u->p = in.p, u->bad |= in.bad;
    } else if (!strncmp(u->p, "?A", 2)) {
      u->p += 2, und_word(u), t = "`anonymous namespace'";
    } else if (*u->p == '?' || !*u->p) {
      return u->bad = 1, "";
    } else {
      t = und_word(u);
    }
    if (keep && u->names < 10) u->name[u->names++] = t;
    whole = *whole ? join(u, "%s::%s", t, whole) : t;
  }
  if (!u->bad) u->p++;
  return whole;
}
static const char *und_type(und *u, const char *around) {  // around: what is written about it so far, "*" or "(__cdecl*)(int)"
  static const char *const plain[] = {['C'] = "signed char", ['D'] = "char", ['E'] = "unsigned char", ['F'] = "short",
                                      ['G'] = "unsigned short", ['H'] = "int", ['I'] = "unsigned int", ['J'] = "long",
                                      ['K'] = "unsigned long", ['M'] = "float", ['N'] = "double", ['O'] = "long double",
                                      ['X'] = "void"};
  static const char *const cv[] = {"", " const", " volatile", " const volatile"};
  static const char *const calls[] = {['A'] = "__cdecl", ['E'] = "__thiscall", ['G'] = "__stdcall", ['I'] = "__fastcall"};
  char ch = *u->p ? *u->p++ : 0;
  const char *t = 0, *sep = *around ? " " : "";
  if (++u->depth > 60) u->bad = 1;
  if (u->bad) return "";
  if (ch == '_') {
    char k = *u->p ? *u->p++ : 0;
    t = k == 'N' ? "bool" : k == 'J' ? "__int64" : k == 'K' ? "unsigned __int64" : k == 'W' ? "wchar_t" : 0;
  } else if (ch == 'V' || ch == 'U' || ch == 'T') {
    t = join(u, "%s %s", ch == 'V' ? "class" : ch == 'U' ? "struct" : "union", und_name(u));
  } else if (ch == 'W' && *u->p == '4') {
    u->p++, t = join(u, "enum %s", und_name(u));
  } else if (ch == 'P' || ch == 'Q' || ch == 'A') {
    const char *mark = ch == 'A' ? "&" : ch == 'Q' ? "* const" : "*";
    char k = *u->p ? *u->p++ : 0;
    if (k == '6') {
      char how = *u->p ? *u->p++ : 0;
      const char *call = how >= 'A' && how <= 'I' ? calls[(int)how] : 0;
      if (!call) return u->bad = 1, "";
      // the result comes first, in the name and in the text: what is around it goes where \1 is
      const char *r = und_type(u, "\1"), *hole = strchr(r, 1);
      const char *a = und_list(u, 0);
      if (*u->p == 'Z') u->p++;
      if (!hole) return u->bad = 1, "";
      t = join(u, "%.*s(%s%s%s)(%s)%s", (int)(hole - r), r, call, mark, around, a, hole + 1);
      return u->depth--, t;
    }
    if (k < 'A' || k > 'D') return u->bad = 1, "";
    // the qualifiers of what it points to stand before the mark, and one that is said twice there once
    if (ch == 'Q' && !strncmp(around, "const", 5)) mark = "*";
    t = join(u, "%s%s%s%s%s", cv[k - 'A'] + (k > 'A'), k > 'A' ? " " : "", mark, sep, around);
    if (*u->p == 'Y') {  // an array: how many counts, and they
      u->p++, t = join(u, "(%s)", t);
      for (long n = und_number(u); n > 0 && !u->bad; n--) t = join(u, "%s[%ld]", t, und_number(u));
    }
    t = und_type(u, t);
    return u->depth--, t;
  } else if (ch == '$' && !strncmp(u->p, "$C", 2) && u->p[2] >= 'A' && u->p[2] <= 'D') {  // a const one, as a template's type
    int k = u->p[2] - 'A';
    u->p += 3, t = und_type(u, k ? join(u, "%s %s", cv[k] + 1, around) : around);
    return u->depth--, t;
  } else if (ch >= 'C' && ch <= 'X') {
    t = plain[(int)ch];
  }
  if (!t) return u->bad = 1, "";
  u->depth--;
  return join(u, "%s%s%s", t, sep, around);
}
void w32_own_undecorate(const char *name, char *out, size_t n) {
  void *made = 0;
  und u = {.p = name + (*name == '.'), .made = &made};
  static const char *const cv[] = {"", " const", " volatile", " const volatile"};
  int q = 0;
  if (*u.p == '?' && u.p[1] >= 'A' && u.p[1] <= 'D') q = u.p[1] - 'A', u.p += 2;
  const char *t = und_type(&u, "");
  if (u.bad || *u.p) snprintf(out, n, "%s", name);
  else snprintf(out, n, "%s%s", t, cv[q]);
  while (made) {
    void *next = *(void **)made;
    free(made);
    made = next;
  }
}

// --- types ------------------------------------------------------------------------------------------------------------
// type_info: {the table, the name for people, the decorated name}. The first who asks for the name makes it
static void type_name(rc_ctx *c) {  // (a list of names, which ours has no use for)
  uint32_t o = self(c), was = 0;
  if (!ld(o + 4)) {
    char t[2048];
    w32_own_undecorate(RC32_H(o + 8), t, sizeof t);
    uint32_t n = (uint32_t)strlen(t) + 1, g = w32_heap_get(n, 0);
    if (g) memcpy(RC32_H(g), t, n);
    if (g && !__atomic_compare_exchange_n((uint32_t *)RC32_H(o + 4), &was, g, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) w32_heap_free(g);
  }
  leave(c, ld(o + 4), 1);
}
static void type_end(rc_ctx *c) {
  uint32_t g = __atomic_exchange_n((uint32_t *)RC32_H(self(c) + 4), 0, __ATOMIC_ACQ_REL);
  if (g) w32_heap_free(g);
  leave(c, 0, 0);
}
static void type_delete(rc_ctx *c) {
  uint32_t o = self(c);
  if (arg(c, 0) & 1) give_back(c, o);
  leave(c, o, 1);
}
// __RTDynamicCast where the native one has no answer: a reference that is of no such class, or an object without a table
static void cast(rc_ctx *c) {
  uint32_t o = arg(c, 0), loc = o ? ld(ld(o) - 4) : 0;
  if (o && (!loc || ld(loc))) w32_own_throw(c, OWN(NON_RTTI), "Access violation - no RTTI data!");
  if (arg(c, 4)) w32_own_throw(c, OWN(BAD_CAST), "Bad dynamic_cast!");
  leave(c, 0, 0);
}
static void no_answer(rc_ctx *c, const char *name) {
  fprintf(stderr, "lp: %s of our C runtime has no answer for this call\n", name);
  rc_fail("w32: a call our C runtime has no answer for", (uint32_t)c->r[4]);
}
#define NONE_M(id, name) static void l_##id(rc_ctx *c) { no_answer(c, name); }
// (the native functions answer every call of these)
#define CPP_R(X)                                                                                                           \
  X(exc_s, "??0exception@std@@QAE@ABQBD@Z") X(exc_si, "??0exception@std@@QAE@ABQBDH@Z") X(exc_copy, "??0exception@std@@QAE@ABV01@@Z") \
  X(non_rtti_end, "??1__non_rtti_object@std@@UAE@XZ") X(exc_end, "??1exception@std@@UAE@XZ") X(what, "?what@exception@std@@UBEPBDXZ") \
  X(delete, "??3@YAXPAX@Z") X(delete_array, "??_V@YAXPAX@Z") X(type_eq, "??8type_info@@QBE_NABV0@@Z")                        \
  X(type_ne, "??9type_info@@QBE_NABV0@@Z")
#define CPP_P(X)                                                                                                           \
  X(p0, "??0?$basic_ios@DU?$char_traits@D@std@@@std@@IAE@XZ") \
  X(p4, "??0_Container_base12@std@@QAE@XZ") \
  X(p5, "??0_Lockit@std@@QAE@H@Z") \
  X(p6, "??1?$basic_ios@DU?$char_traits@D@std@@@std@@UAE@XZ") \
  X(p7, "??1?$basic_iostream@DU?$char_traits@D@std@@@std@@UAE@XZ") \
  X(p8, "??1?$basic_streambuf@DU?$char_traits@D@std@@@std@@UAE@XZ") \
  X(p9, "??1_Container_base12@std@@QAE@XZ") \
  X(p10, "??1_Lockit@std@@QAE@XZ") \
  X(p11, "??5?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV01@AA_K@Z") \
  X(p12, "??5?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV01@AAG@Z") \
  X(p13, "??5?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV01@AAI@Z") \
  X(p14, "??5?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV01@P6AAAV?$basic_ios@DU?$char_traits@D@std@@@1@AAV21@@Z@Z") \
  X(p15, "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@G@Z") \
  X(p16, "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@I@Z") \
  X(p17, "??6?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV01@N@Z") \
  X(p21, "?clear@?$basic_ios@DU?$char_traits@D@std@@@std@@QAEXH_N@Z") \
  X(p22, "?denorm_min@?$numeric_limits@_J@std@@SA_JXZ") \
  X(p23, "?denorm_min@?$numeric_limits@F@std@@SAFXZ") \
  X(p24, "?flush@?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV12@XZ") \
  X(p25, "?_Init@?$codecvt@DDH@std@@IAEXABV_Locinfo@2@@Z") \
  X(p26, "?_Lock@?$basic_streambuf@DU?$char_traits@D@std@@@std@@UAEXXZ") \
  X(p27, "?_Osfx@?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEXXZ") \
  X(p28, "?_Pninc@?$basic_streambuf@DU?$char_traits@D@std@@@std@@IAEPADXZ") \
  X(p29, "?put@?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV12@D@Z") \
  X(p30, "?read@?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV12@PAD_J@Z") \
  X(p31, "?seekg@?$basic_istream@DU?$char_traits@D@std@@@std@@QAEAAV12@_JH@Z") \
  X(p32, "?seekp@?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV12@_JH@Z") \
  X(p33, "?set_new_handler@std@@YAP6AXXZP6AXXZ@Z") \
  X(p34, "?setbuf@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAEPAV12@PAD_J@Z") \
  X(p35, "?setstate@?$basic_ios@DU?$char_traits@D@std@@@std@@QAEXH_N@Z") \
  X(p36, "?setw@std@@YA?AU?$_Smanip@_J@1@_J@Z") \
  X(p37, "?sputc@?$basic_streambuf@DU?$char_traits@D@std@@@std@@QAEHD@Z") \
  X(p38, "?sputn@?$basic_streambuf@DU?$char_traits@D@std@@@std@@QAE_JPBD_J@Z") \
  X(p39, "?tellg@?$basic_istream@DU?$char_traits@D@std@@@std@@QAE?AV?$fpos@H@2@XZ") \
  X(p40, "?uflow@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAEHXZ") \
  X(p41, "?uncaught_exception@std@@YA_NXZ") \
  X(p42, "?_Unlock@?$basic_streambuf@DU?$char_traits@D@std@@@std@@UAEXXZ") \
  X(p43, "?write@?$basic_ostream@DU?$char_traits@D@std@@@std@@QAEAAV12@PBD_J@Z") \
  X(p46, "?xsgetn@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAE_JPAD_J@Z") \
  X(p47, "?xsputn@?$basic_streambuf@DU?$char_traits@D@std@@@std@@MAE_JPBD_J@Z")
CPP_R(NONE_M) CPP_P(NONE_M)
#define ROW_M(id, name) {name, l_##id, 0},

// --- the streams' classes ---------------------------------------------------------------------------------------------
#define C8 "?$char_traits@D@std@@@std@@"
#define SB "?$basic_streambuf@DU" C8
#define IOS "?$basic_ios@DU" C8
#define OS "?$basic_ostream@DU" C8
#define ISOS "?$basic_iostream@DU" C8
#define A_SB "PAV?$basic_streambuf@DU?$char_traits@D@std@@@1@"
static w32_own_streams T;
// A stream's own table is its basic_ios's, which lies behind it: `this` is that when the table's one function is called
static void stream_deletes(rc_ctx *c, uint32_t before, int both) {
  uint32_t io = self(c), how = arg(c, 0), o = io - before;
  if (both) member(c, CPP("??1" ISOS "UAE@XZ"), io, 0, 0);
  member(c, CPP("??1" IOS "UAE@XZ"), io, 0, 0);
  if (how & 1) give_back(c, o);
  leave(c, o, 1);
}
static void ios_deletes(rc_ctx *c) { stream_deletes(c, 0, 0); }
static void os_deletes(rc_ctx *c) { stream_deletes(c, 8, 0); }
static void ios2_deletes(rc_ctx *c) { stream_deletes(c, 0x18, 1); }
static void sb_deletes(rc_ctx *c) {
  uint32_t o = self(c), how = arg(c, 0);
  member(c, CPP("??1" SB "UAE@XZ"), o, 0, 0);
  if (how & 1) give_back(c, o);
  leave(c, o, 1);
}
// What a buffer does that no class has made better: no room and no characters
static void sb_none1(rc_ctx *c) { leave(c, NO, 1); }   // overflow, pbackfail
static void sb_none0(rc_ctx *c) { leave(c, NO, 0); }   // underflow
static void sb_zero64(rc_ctx *c) { c->r[2] = 0, leave(c, 0, 0); }  // showmanyc
static void sb_zero(rc_ctx *c) { leave(c, 0, 0); }     // sync
static void sb_imbue(rc_ctx *c) { leave(c, 0, 1); }
static void no_place(rc_ctx *c, int n) {               // seekoff, seekpos: a place that is none, where the caller says
  uint32_t to = arg(c, 0);
  w32_wr64(to, ~0ull), w32_wr64(to + 8, 0), st(to + 16, 0);
  leave(c, to, n);
}
static void sb_seekoff(rc_ctx *c) { no_place(c, 5); }  // (to, offset 64, way, which)
static void sb_seekpos(rc_ctx *c) { no_place(c, 8); }  // (to, place 24, which)
static void set_width(rc_ctx *c) {                     // what setw's answer names: (ios_base &, width 64), cdecl
  memcpy(RC32_H(arg(c, 0) + 0x20), RC32_H((uint32_t)c->r[4] + 8), 8);
  leave(c, 0, 0);
}
static void facet_deletes(rc_ctx *c) { leave(c, self(c), 1); }  // the shared locale is never without a user

static void streams(void) {
  // the classes, and their bases: ios of ios_base of _Iosb, which has the flags' names and lies 8 behind; that is the
  // virtual base of an ostream and an istream, and an iostream is both
  uint32_t ty[7], hier[7], bcd[7], virt[7];
  static const char *const name[7] = {".?AV" SB, ".?AV?$_Iosb@H@std@@", ".?AVios_base@std@@", ".?AV" IOS, ".?AV" OS,
                                      ".?AV?$basic_istream@DU" C8, ".?AV" ISOS};
  enum { BUF, BITS, BASE, IO, OUT, IN, BOTH };
  for (int k = 0; k < 7; k++) ty[k] = type(1, name[k]), hier[k] = w32_own_room(1, 16);
  static const uint32_t bases[7] = {0, 0, 1, 2, 3, 3, 8};
  for (int k = 0; k < 7; k++) bcd[k] = base(1, ty[k], bases[k], k == BITS ? 8 : 0, NO, 0, 0, hier[k]);
  for (int k = BITS; k <= IO; k++) virt[k] = base(1, ty[k], bases[k], k == BITS ? 8 : 0, 0, 4, k == IO ? 0x10 : 0, hier[k]);
  uint32_t alone = base(1, ty[BITS], 0, 0, NO, 0, 0, hier[BITS]), out_in_both = base(1, ty[OUT], 3, 0x10, NO, 0, 0, hier[OUT]);
  const struct { int n; uint32_t attr, w[9]; } lists[7] = {
      {1, 0, {bcd[BUF]}}, {1, 0, {alone}}, {2, 0, {bcd[BASE], bcd[BITS]}}, {3, 0, {bcd[IO], bcd[BASE], bcd[BITS]}},
      {4, 0, {bcd[OUT], virt[IO], virt[BASE], virt[BITS]}}, {4, 0, {bcd[IN], virt[IO], virt[BASE], virt[BITS]}},
      {9, 3, {bcd[BOTH], bcd[IN], virt[IO], virt[BASE], virt[BITS], out_in_both, virt[IO], virt[BASE], virt[BITS]}}};
  for (int k = 0; k < 7; k++)
    st(hier[k] + 4, lists[k].attr), st(hier[k] + 8, (uint32_t)lists[k].n), st(hier[k] + 12, words(1, lists[k].w, lists[k].n));

  T.vt_streambuf = WORDS(1, locator(1, 0, ty[BUF], hier[BUF]), w32_own_at("!delete a streambuf"), CPP("?_Lock@" SB "UAEXXZ"),
                         CPP("?_Unlock@" SB "UAEXXZ"), w32_own_at("!overflow"), w32_own_at("!pbackfail"),
                         w32_own_at("!showmanyc"), w32_own_at("!underflow"), CPP("?uflow@" SB "MAEHXZ"),
                         CPP("?xsgetn@" SB "MAE_JPAD_J@Z"), CPP("?xsputn@" SB "MAE_JPBD_J@Z"),
                         w32_own_at("!seekoff"), w32_own_at("!seekpos"), CPP("?setbuf@" SB "MAEPAV12@PAD_J@Z"),
                         w32_own_at("!sync"), w32_own_at("!imbue")) + 4;
  T.vt_ios = w32_own_at("??_7" IOS "6B@"), T.vt_ostream = w32_own_at("??_7" OS "6B@");  // (exports: their locators before them)
  st(T.vt_ios - 4, locator(1, 0, ty[IO], hier[IO])), st(T.vt_ios, w32_own_at("!delete an ios"));
  st(T.vt_ostream - 4, locator(1, 8, ty[OUT], hier[OUT])), st(T.vt_ostream, w32_own_at("!delete an ostream"));
  T.vt_iostream = WORDS(1, locator(1, 0x18, ty[BOTH], hier[BOTH]), w32_own_at("!delete an iostream")) + 4;
  T.vb_ostream = WORDS(1, 0, 8), T.vb_in = WORDS(1, 0, 0x18), T.vb_out = WORDS(1, 0, 8);

  // the "C" locale, shared by all: {its table, how many use it, none of its own facets...}. One user is this file
  uint32_t imp = type(1, ".?AV_Locimp@locale@std@@"), facet = type(1, ".?AVfacet@locale@std@@");
  uint32_t h_imp = w32_own_room(1, 16), h_facet = w32_own_room(1, 16);
  uint32_t b_imp = base(1, imp, 1, 0, NO, 0, 0, h_imp), b_facet = base(1, facet, 0, 0, NO, 0, 0, h_facet);
  st(h_facet + 8, 1), st(h_facet + 12, WORDS(1, b_facet)), st(h_imp + 8, 2), st(h_imp + 12, WORDS(1, b_imp, b_facet));
  uint32_t vt = WORDS(1, locator(1, 0, imp, h_imp), w32_own_at("!delete a facet")) + 4;
  T.locale = WORDS(1, vt, 1, 0, 0, 0x3f, 0, 0, 0);
  st(T.locale + 24, w32_own_room(1, 4)), *w32_crt_s(ld(T.locale + 24)) = 'C';
  for (int k = 0; k < 4; k++) w32_cs_init(T.lock[k] = w32_own_room(1, 24));
  T.setw = w32_own_at("!set the width");
  w32_wr64(w32_own_at("?_BADOFF@std@@3_JB"), ~0ull);
}
void w32_own_streams_get(w32_own_streams *s) { *s = T; }

// no memory for a stream, or for its lock and locale
static void no_memory(rc_ctx *c) { w32_own_throw(c, OWN(BAD_ALLOC), "bad allocation"); }
static void xlength(rc_ctx *c) { w32_own_throw_at(c, OWN(LENGTH_ERROR), arg(c, 0)); }
static void xrange(rc_ctx *c) { w32_own_throw_at(c, OWN(OUT_OF_RANGE), arg(c, 0)); }

void w32_own_cpp_data(void) {
  uint32_t ti = w32_own_room(0, 64);  // (type_info's type is itself made with its table)
  vt_type = ti + 4;
  uint32_t ty = type(0, ".?AVtype_info@@"), hier = w32_own_room(0, 16);
  st(hier + 8, 1), st(hier + 12, WORDS(0, base(0, ty, 0, 0, NO, 0, 0, hier)));
  st(ti, locator(0, 0, ty, hier)), st(ti + 4, w32_own_at("!delete a type_info"));
  exceptions();
  streams();
}

const w32_own_row w32_own_cpp_r[] = {
    {"!delete an exception", deletes, 0}, {"!end an exception", ends, 0}, {"!delete a type_info", type_delete, 0},
    {"!copy 0", copy_0, 0}, {"!copy 1", copy_1, 0}, {"!copy 2", copy_2, 0}, {"!copy 3", copy_3, 0}, {"!copy 4", copy_4, 0},
    {"??0exception@std@@QAE@XZ", exc_ctor, 0},
    {"?_name_internal_method@type_info@@QBEPBDPAU__type_info_node@@@Z", type_name, 0},
    {"?_type_info_dtor_internal_method@type_info@@QAEXXZ", type_end, 0}, {"__RTDynamicCast", cast, 0},
    CPP_R(ROW_M)
    {0, 0, 0}};
const w32_own_row w32_own_cpp_p[] = {
    {"!delete an exception ", deletes, 0}, {"!end an exception ", ends, 0},
    {"!copy 5", copy_5, 0}, {"!copy 6", copy_6, 0}, {"!copy 7", copy_7, 0}, {"!copy 8", copy_8, 0}, {"!copy 9", copy_9, 0}, {"!copy 10", copy_10, 0},
    {"!delete a streambuf", sb_deletes, 0}, {"!overflow", sb_none1, 0}, {"!pbackfail", sb_none1, 0},
    {"!showmanyc", sb_zero64, 0}, {"!underflow", sb_none0, 0}, {"!seekoff", sb_seekoff, 0}, {"!seekpos", sb_seekpos, 0},
    {"!sync", sb_zero, 0}, {"!imbue", sb_imbue, 0}, {"!delete an ios", ios_deletes, 0}, {"!delete an ostream", os_deletes, 0},
    {"!delete an iostream", ios2_deletes, 0}, {"!delete a facet", facet_deletes, 0}, {"!set the width", set_width, 0},
    {"??_7" IOS "6B@", 0, 4}, {"??_7" OS "6B@", 0, 4}, {"?_BADOFF@std@@3_JB", 0, 8},
    {"??0" SB "IAE@XZ", no_memory, 0}, {"??0" OS "QAE@" A_SB "_N@Z", no_memory, 0},
    {"??0" ISOS "QAE@" A_SB "@Z", no_memory, 0},
    {"?_Xlength_error@std@@YAXPBD@Z", xlength, 0}, {"?_Xout_of_range@std@@YAXPBD@Z", xrange, 0},
    CPP_P(ROW_M)
    {0, 0, 0}};
