// Every function of Lua's C interface the game calls (tools/targets/names/overrides/lua.list), called in a fixed order
// on made-up values, each result written into a transcript: the game's own functions and the ones in their place have
// to write the same one. lua_cases.h runs scripts; this is for what scripts don't reach: userdata, references, buffers,
// threads made from C, hooks, reader and writer functions, formatted texts, and errors that leave C functions.
//
// The includer has lua.h, lauxlib.h and a struct of every function's pointer (lua_all). C(name) marks a function as
// called: lac_missing() names the ones that were not.
#ifndef RS_GAME_LUA_API_CASES_H
#define RS_GAME_LUA_API_CASES_H

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
#define OV(name) LAC_##name,
#include "overrides_lua.inc"
#undef OV
  LAC_COUNT
};
typedef struct {
#define OV(name) __typeof__(name) *name;
#include "overrides_lua.inc"
#undef OV
} lua_all;

static const lua_all *lac_f;
static unsigned char lac_called[LAC_COUNT];
static const lua_all *lac_use(int i) { return lac_called[i] = 1, lac_f; }
#define C(name) (lac_use(LAC_##name)->name)

static char *lac_tx;
static size_t lac_len, lac_cap;
static void lac_reset(void) { lac_len = 0; }
static void T(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void T(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  if (lac_cap - lac_len < 4096) lac_tx = (char *)realloc(lac_tx, lac_cap = lac_cap * 2 + 8192);
  int n = vsnprintf(lac_tx + lac_len, lac_cap - lac_len, fmt, ap);
  va_end(ap);
  if (n > 0) lac_len += (size_t)n < lac_cap - lac_len ? (size_t)n : lac_cap - lac_len - 1;
}
// The value at IDX: its type, and what it is where that doesn't hold an address
static void lac_show(lua_State *L, int idx) {
  int t = C(lua_type)(L, idx);
  T("%s", t < 0 ? "none" : C(lua_typename)(L, t));
  if (t == LUA_TNUMBER)
    T("(%.17g,%lld,%d%d)", C(lua_tonumber)(L, idx), (long long)C(lua_tointeger)(L, idx), C(lua_isinteger)(L, idx),
      C(lua_isintvalue)(L, idx));
  if (t == LUA_TBOOLEAN) T("(%d)", C(lua_toboolean)(L, idx));
  if (t == LUA_TSTRING) {
    size_t n;
    const char *s = C(lua_tolstring)(L, idx, &n);
    T("(%zu:%.200s)", n, s);
  }
}
static void lac_stack(lua_State *L, const char *what) {
  int n = C(lua_gettop)(L);
  T("%s:", what);
  for (int i = 1; i <= n; i++) T(" "), lac_show(L, i);
  T("\n");
}

// A small block's allocator, with a limit: what fails for want of memory has to fail the same way
typedef struct {
  size_t used, limit, calls;
} lac_mem;
static void *lac_alloc(void *ud, void *p, size_t osize, size_t nsize) {
  lac_mem *m = (lac_mem *)ud;
  m->calls++;
  if (!nsize) {
    m->used -= osize;
    free(p);
    return NULL;
  }
  if (m->limit && m->used - osize + nsize > m->limit) return NULL;
  void *q = realloc(p, nsize);
  if (q) m->used += nsize - osize;
  return q;
}

static int lac_add(lua_State *L) {
  C(lua_pushnumber)(L, C(luaL_checknumber)(L, 1) + C(luaL_optnumber)(L, 2, 10));
  C(lua_pushinteger)(L, C(luaL_checkinteger)(L, 1) + C(luaL_optinteger)(L, 2, 20));
  return 2;
}
static int lac_counter(lua_State *L) {  // its upvalue, one more each time
  lua_Integer n = C(lua_tointeger)(L, lua_upvalueindex(1)) + 1;
  C(lua_pushinteger)(L, n);
  C(lua_pushvalue)(L, -1);
  C(lua_replace)(L, lua_upvalueindex(1));
  return 1;
}
static const char *const lac_options[] = {"red", "green", "blue", NULL};
static int lac_picky(lua_State *L) {
  size_t n;
  int what = (int)C(luaL_checkinteger)(L, 1);
  C(luaL_checkstack)(L, 20, "room for twenty");
  switch (what) {
    case 0: C(lua_pushinteger)(L, C(luaL_checkoption)(L, 2, "green", lac_options)); return 1;
    case 1: C(luaL_checktype)(L, 2, LUA_TTABLE); break;
    case 2: C(luaL_checkany)(L, 2); break;
    case 3:
      C(lua_pushstring)(L, C(luaL_optlstring)(L, 2, "nothing", &n)), C(lua_pushinteger)(L, (lua_Integer)n);
      return 2;
    case 4: C(lua_pushstring)(L, C(luaL_checklstring)(L, 2, &n)), C(lua_pushinteger)(L, (lua_Integer)n); return 2;
    case 5: C(lua_pushboolean)(L, C(luaL_checkudata)(L, 2, "lac.box") != NULL); return 1;
    case 6: return C(luaL_argerror)(L, 2, "made up");
    case 7: return C(luaL_error)(L, "%s %d %f %c %% %s", "text", 42, 2.5, 'x', "end");
    case 8: C(lua_pushstring)(L, "thrown"); return C(lua_error)(L);
    case 9: C(luaL_checkstack)(L, 100000000, "too many"); break;
    case 10: return C(luaL_callmeta)(L, 2, "__tostring") ? 1 : 0;
    case 11: C(lua_error)(L); break;
  }
  C(lua_pushstring)(L, "passed");
  return 1;
}
static int lac_yields(lua_State *L) {
  C(lua_pushinteger)(L, C(lua_gettop)(L));
  return C(lua_yield)(L, C(lua_gettop)(L));
}
static int lac_freed;
static int lac_gc(lua_State *L) {
  lac_freed += *(int *)C(lua_touserdata)(L, 1);
  return 0;
}
static int lac_hooked[5];
static void lac_hook(lua_State *L, lua_Debug *ar) {
  lac_hooked[ar->event < 5 ? ar->event : 4]++;
  if (C(lua_getinfo)(L, "Sl", ar) && ar->event == LUA_HOOKLINE && lac_hooked[LUA_HOOKLINE] < 6)
    T("  line %d of %s\n", ar->currentline, ar->short_src);
}
typedef struct {
  const char *p;
  size_t n, step;
} lac_text;
static const char *lac_reader(lua_State *L, void *ud, size_t *size) {
  lac_text *t = (lac_text *)ud;
  (void)L;
  *size = t->n < t->step ? t->n : t->step;
  const char *p = t->p;
  t->p += *size, t->n -= *size;
  return *size ? p : NULL;
}
typedef struct {
  char *p;
  size_t n;
  int refuse;
} lac_bytes;
static int lac_writer(lua_State *L, const void *p, size_t n, void *ud) {
  lac_bytes *b = (lac_bytes *)ud;
  (void)L;
  if (b->refuse && b->n > 20) return 7;
  b->p = (char *)realloc(b->p, b->n + n + 1);
  memcpy(b->p + b->n, p, n);
  b->n += n;
  return 0;
}

static void lac_values(lua_State *L) {
  static const lua_Number nums[] = {0,      -0.0,         1,  1.5, -7, 1e15, 1e16, 9007199254740993.0, 9.3e18,
                                    -1e300, 4294967296.0, 0.1};
  for (size_t i = 0; i < sizeof nums / sizeof *nums; i++) C(lua_pushnumber)(L, nums[i]);
  lac_stack(L, "numbers");
  C(lua_settop)(L, 0);
  C(lua_pushinteger)(L, INT64_MAX);
  C(lua_pushinteger)(L, INT64_MIN);
  C(lua_pushinteger)(L, -1);
  C(lua_pushboolean)(L, 5);
  C(lua_pushnil)(L);
  C(lua_pushlstring)(L, "a\0b", 3);
  C(lua_pushstring)(L, " 0x1F ");
  C(lua_pushstring)(L, "12.50");
  C(lua_pushstring)(L, NULL);
  C(lua_pushlightuserdata)(L, (void *)(uintptr_t)0x1234);
  C(lua_pushcclosure)(L, lac_add, 0);
  T("thread %d\n", C(lua_pushthread)(L));
  lac_stack(L, "values");
  for (int i = 1; i <= C(lua_gettop)(L) + 1; i++)
    T(" %d%d%d%d%d%d %zu", C(lua_isnumber)(L, i), C(lua_isstring)(L, i), C(lua_iscfunction)(L, i),
      C(lua_isuserdata)(L, i), C(lua_isinteger)(L, i), C(lua_toboolean)(L, i), C(lua_objlen)(L, i));
  T("\npointers %d %d %d %d\n", C(lua_touserdata)(L, 10) == (void *)(uintptr_t)0x1234,
    C(lua_tocfunction)(L, 11) == lac_add, C(lua_tothread)(L, 12) == L, C(lua_topointer)(L, 12) == (const void *)L);
  T("compare %d %d %d %d %d\n", C(lua_rawequal)(L, 1, 1), C(lua_rawequal)(L, 1, 2), C(lua_lessthan)(L, 2, 1),
    C(lua_lessthan)(L, 1, 2), C(lua_rawequal)(L, 40, 1));
  C(lua_pushvalue)(L, 7);
  int as_number = C(lua_pushvalue_as_number)(L, -1);
  T("as number %d ", as_number), lac_show(L, -1), T("\n");
  C(lua_settop)(L, 6);
  C(lua_pushvalue)(L, 2);
  C(lua_insert)(L, 1);
  C(lua_remove)(L, 3);
  C(lua_pushstring)(L, "last");
  C(lua_replace)(L, 2);
  C(lua_settop)(L, -3);
  lac_stack(L, "moved");
  C(lua_settop)(L, 0);
  T("%s|", C(lua_pushfstring)(L, "%s is %d or %f, %c%%, %s", "x", -3, 0.25, 'q', "done"));
  T("%s\n", C(luaL_gsub)(L, "one two one", "one", "1"));
  C(lua_pushinteger)(L, 7), C(lua_pushstring)(L, " of "), C(lua_pushnumber)(L, 2.5);
  C(lua_concat)(L, 3);
  C(lua_concat)(L, 0);
  C(lua_concat)(L, 1);
  T("room %d %d\n", C(lua_checkstack)(L, 500), C(lua_checkstack)(L, 100000000));
  lac_stack(L, "texts");
  C(lua_settop)(L, 0);
}

static void lac_tables(lua_State *L) {
  C(lua_createtable)(L, 4, 4);
  for (int i = 1; i <= 6; i++) C(lua_pushinteger)(L, i * i), C(lua_rawseti)(L, 1, i);
  C(lua_pushstring)(L, "v"), C(lua_setfield)(L, 1, "k");
  C(lua_pushnumber)(L, 2.0), C(lua_pushstring)(L, "two"), C(lua_settable)(L, 1);
  C(lua_pushnumber)(L, 2.5), C(lua_pushstring)(L, "half"), C(lua_rawset)(L, 1);
  C(lua_getfield)(L, 1, "k"), C(lua_getfield)(L, 1, "none"), C(lua_rawgeti)(L, 1, 2), C(lua_rawgeti)(L, 1, 9);
  C(lua_pushnumber)(L, 2.5), C(lua_gettable)(L, 1), C(lua_pushnumber)(L, 2.5), C(lua_rawget)(L, 1);
  lac_stack(L, "table");
  T("length %zu\n", C(lua_objlen)(L, 1));
  C(lua_settop)(L, 1);
  int n = 0;
  long long sum = 0;
  C(lua_pushnil)(L);
  while (C(lua_next)(L, 1)) n++, sum += C(lua_tointeger)(L, -1), C(lua_settop)(L, -2);
  T("next %d %lld\n", n, sum);
  // a metatable, and what it answers
  T("metatable %d", C(lua_getmetatable)(L, 1));
  C(lua_createtable)(L, 0, 0);
  C(lua_pushcclosure)(L, lac_add, 0), C(lua_setfield)(L, -2, "__index");
  C(lua_pushstring)(L, "a table"), C(lua_setfield)(L, -2, "__name");
  T(" %d", C(lua_setmetatable)(L, 1));
  T(" %d", C(lua_getmetatable)(L, 1));
  C(lua_settop)(L, 1);
  T(" %d", C(luaL_getmetafield)(L, 1, "__name"));
  T(" %d\n", C(luaL_getmetafield)(L, 1, "__none"));
  lac_stack(L, "metafield");
  // an environment
  C(lua_settop)(L, 0);
  C(lua_pushcclosure)(L, lac_add, 0);
  C(lua_createtable)(L, 0, 0);
  T("environment %d", C(lua_setfenv)(L, 1));
  C(lua_getfenv)(L, 1);
  C(lua_pushinteger)(L, 1), C(lua_createtable)(L, 0, 0);
  T(" %d", C(lua_setfenv)(L, -2));
  C(lua_getfenv)(L, -1);
  lac_stack(L, "");
  // references
  C(lua_settop)(L, 0);
  C(lua_createtable)(L, 0, 0);
  int r[4];
  for (int i = 0; i < 3; i++) C(lua_pushinteger)(L, 100 + i), r[i] = C(luaL_ref)(L, 1);
  C(lua_pushnil)(L), r[3] = C(luaL_ref)(L, 1);
  T("references %d %d %d %d", r[0], r[1], r[2], r[3]);
  C(luaL_unref)(L, 1, r[1]), C(luaL_unref)(L, 1, r[0]), C(luaL_unref)(L, 1, r[3]);
  C(lua_pushstring)(L, "new"), T(" %d", C(luaL_ref)(L, 1));
  C(lua_pushstring)(L, "newer"), T(" %d", C(luaL_ref)(L, 1));
  C(lua_pushstring)(L, "newest"), T(" %d\n", C(luaL_ref)(L, 1));
  C(lua_rawgeti)(L, 1, r[1]);
  lac_stack(L, "reference");
  C(lua_settop)(L, 0);
}

static void lac_functions(lua_State *L) {
  static const luaL_Reg reg[] = {{"add", lac_add}, {"picky", lac_picky}, {"yields", lac_yields}, {NULL, NULL}};
  C(luaL_register)(L, "lac.sub", reg);
  C(luaL_register)(L, NULL, reg);
  lac_stack(L, "registered");
  C(lua_settop)(L, 0);
  T("found %s", C(luaL_findtable)(L, LUA_GLOBALSINDEX, "lac.other.deep", 2) ? "a clash" : "a table");
  C(lua_pushstring)(L, "no table"), C(lua_setfield)(L, LUA_GLOBALSINDEX, "clash");
  const char *clash = C(luaL_findtable)(L, LUA_GLOBALSINDEX, "clash.deep", 1);
  T(", %s\n", clash ? clash : "a table");
  C(lua_settop)(L, 0);
  // calls, with too few and too many results, and what every way to fail leaves
  C(lua_pushcclosure)(L, lac_add, 0), C(lua_pushinteger)(L, 4), C(lua_call)(L, 1, 4);
  lac_stack(L, "call");
  C(lua_settop)(L, 0);
  C(lua_pushinteger)(L, 5), C(lua_pushcclosure)(L, lac_counter, 1);
  for (int i = 0; i < 3; i++) C(lua_pushvalue)(L, 1), C(lua_call)(L, 0, 1);
  const char *up = C(lua_getupvalue)(L, 1, 1);
  T("upvalue '%s' ", up ? up : "none"), lac_show(L, -1);
  C(lua_pushinteger)(L, 50), up = C(lua_setupvalue)(L, 1, 1), T(" '%s'", up ? up : "none");
  up = C(lua_getupvalue)(L, 1, 2), T(" '%s'\n", up ? up : "none");
  C(lua_pushvalue)(L, 1), C(lua_call)(L, 0, 1);
  lac_stack(L, "closure");
  C(lua_settop)(L, 0);
  for (int what = 0; what <= 12; what++)
    for (int arg = 0; arg < 5; arg++) {
      C(lua_pushcclosure)(L, lac_picky, 0);
      C(lua_pushinteger)(L, what);
      if (arg == 1) C(lua_pushstring)(L, "blue");
      if (arg == 2) C(lua_createtable)(L, 0, 0);
      if (arg == 3) C(lua_pushstring)(L, "violet");
      if (arg == 4)
        *(int *)C(lua_newuserdata)(L, sizeof(int)) = 0, C(lua_getfield)(L, LUA_REGISTRYINDEX, "lac.box"),
                                      C(lua_setmetatable)(L, -2);
      T("picky %d %d -> %d", what, arg, C(lua_pcall)(L, arg ? 2 : 1, LUA_MULTRET, 0));
      lac_stack(L, "");
      C(lua_settop)(L, 0);
    }
  C(luaL_where)(L, 0), C(luaL_where)(L, 1);
  lac_stack(L, "where");
  C(lua_settop)(L, 0);
}

static void lac_objects(lua_State *L) {
  T("new metatable %d", C(luaL_newmetatable)(L, "lac.box"));
  T(" %d\n", C(luaL_newmetatable)(L, "lac.box"));
  C(lua_pushcclosure)(L, lac_gc, 0), C(lua_setfield)(L, -2, "__gc");
  C(lua_settop)(L, 0);
  lac_freed = 0;
  for (int i = 1; i <= 10; i++) {
    int *p = (int *)C(lua_newuserdata)(L, sizeof(int) + (size_t)i);
    memset(p, 0, sizeof(int) + (size_t)i);
    *p = i;
    C(lua_getfield)(L, LUA_REGISTRYINDEX, "lac.box");
    C(lua_setmetatable)(L, -2);
    T(" %zu", C(lua_objlen)(L, -1));
    if (i % 2) C(lua_settop)(L, -2);
  }
  T(" %d userdata", C(lua_isuserdata)(L, 1));
  C(lua_gc)(L, LUA_GCCOLLECT, 0);
  T(", %d freed\n", lac_freed);
  C(lua_settop)(L, 0);
  C(lua_gc)(L, LUA_GCCOLLECT, 0);
  T("then %d; pause %d", lac_freed, C(lua_gc)(L, LUA_GCSETPAUSE, 150));
  T(" %d, step %d", C(lua_gc)(L, LUA_GCSETPAUSE, 200), C(lua_gc)(L, LUA_GCSETSTEPMUL, 300));
  T(" %d, %d %d\n", C(lua_gc)(L, LUA_GCSETSTEPMUL, 200), C(lua_gc)(L, LUA_GCSTOP, 0), C(lua_gc)(L, LUA_GCRESTART, 0));
  // texts put together
  luaL_Buffer b;
  C(luaL_buffinit)(L, &b);
  C(luaL_addlstring)(&b, "one and no more", 4);
  for (int i = 0; i < 300; i++) C(lua_pushinteger)(L, i), C(luaL_addvalue)(&b), C(luaL_addlstring)(&b, "-\0+", 3);
  memcpy(C(luaL_prepbuffer)(&b), " end", 4), b.p += 4;
  C(luaL_pushresult)(&b);
  size_t n;
  const char *s = C(lua_tolstring)(L, -1, &n);
  T("buffer %zu %.30s %s\n", n, s, s + n - 20);
  C(lua_settop)(L, 0);
}

static void lac_threads(lua_State *L) {
  static const char code[] =
      "local a = ... local b = lac.sub.yields(a, 'in') local t = {} for i = 1, 3 do b = b + i t[i] = b end return b, "
      "'end', t[2]";
  lua_State *t = C(lua_newthread)(L);
  T("status %d, its pointer %d\n", C(lua_status)(t), C(lua_tothread)(L, 1) == t);
  T("load %d", C(luaL_loadbuffer)(t, code, sizeof code - 1, "=thread"));
  C(lua_pushinteger)(L, 11), C(lua_pushstring)(L, "stays"), C(lua_insert)(L, -2);
  C(lua_xmove)(L, t, 1);
  C(lua_setlevel)(L, t);
  T(" resume %d", C(lua_resume)(t, 1));
  T(" status %d", C(lua_status)(t));
  lac_stack(t, "");
  lua_Debug ar;
  memset(&ar, 0, sizeof ar);
  T("level %d %d", C(lua_getstack)(t, 1, &ar), C(lua_getstack)(t, 9, &ar));
  if (C(lua_getstack)(t, 1, &ar) && C(lua_getinfo)(t, "nSlu", &ar)) {
    T(" %s %s %d %d %d %d", ar.what, ar.short_src, ar.currentline, ar.linedefined, ar.lastlinedefined, ar.nups);
    const char *local = C(lua_getlocal)(t, &ar, 1);
    T(" %s ", local ? local : "none"), lac_show(t, -1);
    if (local) C(lua_settop)(t, -2);
    C(lua_pushinteger)(t, 5), local = C(lua_setlocal)(t, &ar, 1);
    T(" %s", local ? local : "none");
    local = C(lua_getlocal)(t, &ar, 40), T(" %s\n", local ? local : "none");
  }
  C(lua_settop)(t, 0), C(lua_pushinteger)(t, 30);
  T("resume %d", C(lua_resume)(t, 1)), lac_stack(t, "");
  T("resume %d", C(lua_resume)(t, 0)), lac_stack(t, "");
  T("a thread that fails: load %d", C(luaL_loadstring)(t, "local t = {} t.x.y = 1"));
  T(" resume %d", C(lua_resume)(t, 0));
  T(" status %d", C(lua_status)(t)), lac_stack(t, "");
  C(lua_settop)(L, 0);
  // hooks
  memset(lac_hooked, 0, sizeof lac_hooked);
  T("hook %d", C(lua_sethook)(L, lac_hook, LUA_MASKCALL | LUA_MASKRET | LUA_MASKLINE | LUA_MASKCOUNT, 100));
  T(" %d mask %d count %d\n", C(lua_gethook)(L) == lac_hook, C(lua_gethookmask)(L), C(lua_gethookcount)(L));
  C(luaL_loadstring)(L, "local n = 0\nfor i = 1, 200 do\n n = n + i\nend\nreturn n");
  T("ran %d", C(lua_pcall)(L, 0, 1, 0));
  T(" hook off %d", C(lua_sethook)(L, NULL, 0, 0));
  T(" calls %d returns %d lines %d counts %d", lac_hooked[LUA_HOOKCALL], lac_hooked[LUA_HOOKRET],
    lac_hooked[LUA_HOOKLINE], lac_hooked[LUA_HOOKCOUNT]);
  T(" none %d %d", C(lua_gethook)(L) == NULL, C(lua_gethookmask)(L)), lac_stack(L, "");
  C(lua_settop)(L, 0);
}

static void lac_chunks(lua_State *L) {
  static const char code[] =
      "local x, y = ... local function f(n) if n < 2 then return n end return f(n - 1) + f(n - 2) end "
      "return f(15), (x or 1) * 123456789012345678, 'text\\0' .. (y and 'yes' or 'no'), 0.1, 2^63";
  for (size_t step = 1; step < 300; step = step * 3 + 1) {
    lac_text t = {code, sizeof code - 1, step};
    int r = C(lua_load)(L, lac_reader, &t, "=read");
    lac_bytes b = {NULL, 0, 0};
    T("load %d dump %d", r, C(lua_dump)(L, lac_writer, &b));
    unsigned sum = 0;
    for (size_t i = 0; i < b.n; i++) sum = sum * 31 + (unsigned char)b.p[i];
    T(" %zu bytes %08x", b.n, sum);
    lac_bytes refused = {NULL, 0, 1};
    T(" refused %d", C(lua_dump)(L, lac_writer, &refused));
    free(refused.p);
    C(lua_settop)(L, 0);
    lac_text again = {b.p, b.n, step};
    T(" again %d", C(lua_load)(L, lac_reader, &again, "=dumped"));
    C(lua_pushinteger)(L, 3), C(lua_pushboolean)(L, 1);
    T(" ran %d", C(lua_pcall)(L, 2, LUA_MULTRET, 0)), lac_stack(L, "");
    C(lua_settop)(L, 0);
    // the compiled chunk cut off: an error, whatever is missing
    for (size_t cut = 1; cut < b.n; cut += 1 + b.n / 40) {
      lac_text half = {b.p, b.n - cut, 1000};
      T("%d", C(lua_load)(L, lac_reader, &half, "=cut"));
      C(lua_settop)(L, 0);
    }
    T("\n");
    free(b.p);
  }
  T("a C function's dump %d\n",
    (C(lua_pushcclosure)(L, lac_add, 0), C(lua_dump)(L, lac_writer, &(lac_bytes){NULL, 0, 1})));
  C(lua_settop)(L, 0);
  T("bad text %d", C(luaL_loadstring)(L, "return )")), lac_stack(L, "");
  C(lua_settop)(L, 0);
  // an error function, and one that fails itself
  for (int k = 0; k < 2; k++) {
    C(luaL_loadstring)(L, k ? "local t = nil t.again = 1" : "local m = ... return 'handled ' .. m");
    C(luaL_loadstring)(L, "local t = nil return t.x");
    T("handler %d", C(lua_pcall)(L, 0, 1, 1)), lac_stack(L, "");
    C(lua_settop)(L, 0);
  }
}

// One state's life, and one with memory for LIMIT bytes
static void lac_run(const lua_all *f, size_t limit) {
  lac_f = f;
  lac_mem m = {0, 0, 0};
  lua_State *L = C(lua_newstate)(lac_alloc, &m);
  T("state %d top %d\n", L != NULL, C(lua_gettop)(L));
  lac_values(L);
  lac_tables(L);
  lac_objects(L);
  lac_functions(L);
  lac_threads(L);
  lac_chunks(L);
  T("memory %d KB and %d, %zu calls\n", C(lua_gc)(L, LUA_GCCOUNT, 0), C(lua_gc)(L, LUA_GCCOUNTB, 0), m.calls);
  T("step %d\n", C(lua_gc)(L, LUA_GCSTEP, 1000));
  if (limit) {  // everything after it fails at the same block
    m.limit = m.used + limit;
    T("little memory: load %d",
      C(luaL_loadstring)(L, "local t = {} for i = 1, 100000 do t[i] = i .. 'x' end return #t"));
    T(" ran %d", C(lua_pcall)(L, 0, LUA_MULTRET, 0)), lac_stack(L, "");
    T("used %zu after %zu calls\n", m.used, m.calls);
    m.limit = 0;
  }
  C(lua_close)(L);
  T("closed: %zu bytes left, %d freed\n", m.used, lac_freed);
}

// The functions lac_run called none of, on stderr; how many
static int lac_missing(void) {
  static const char *const names[] = {
#define OV(name) #name,
#include "overrides_lua.inc"
#undef OV
  };
  int n = 0;
  for (int i = 0; i < LAC_COUNT; i++)
    if (!lac_called[i]) fprintf(stderr, "%s%s", n++ ? " " : "not called: ", names[i]);
  if (n) fprintf(stderr, "\n");
  return n;
}

#undef C
#endif
