// Three open libraries inside the Mac game, native, on x86-64, where the game's code runs as it is: libpng, libjpeg and
// Lua, each by the source both games have on Linux (docs/linux/DESIGN.md, Libraries): libpng 1.6 and libjpeg-turbo
// (linux/pictures/build-pictures.sh) and the Mac app's Lua 5.1.4 with LNUM (shims/game/third_party). The functions are
// the Mac app's override modules' (tools/targets/names/overrides/png.list, jpeg.list, lua.list), all the game calls.
//
// The two sides are x86-64 code of one calling convention, so the game's function simply becomes a jump to the
// library's (patch.c: rsl_replace): no adapter, as the translated game needs one (overrides/gen, arm64's and the
// Mac's), and what the library calls back or jumps out of is the game's code as it is.
//
// RS_NATIVE_PNG=0, RS_NATIVE_JPEG=0, RS_NATIVE_LUA=0: the game's own copy of that one runs.
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jpeglib.h"
#include "lauxlib.h"
#include "lua.h"
#include "lua_glue.h"
#include "png.h"
#include "rsl.h"
#include "rc_target_names.h"

// --- libpng ---
// The game's calls name the version it was built with, 1.5.13, and the size of its C library's jmp_buf, 148 bytes. It
// keeps the png_struct and the png_info by their addresses alone and never looks into them, so 1.6 can stand in for
// 1.5: only the version's check would refuse it. The buffer 1.6 has for a jmp_buf of this system's is the larger one.
static png_structp create_read_struct(png_const_charp version, png_voidp error, png_error_ptr error_fn,
                                      png_error_ptr warn_fn) {
  if (!version || strncmp(version, "1.5.", 4)) return NULL;
  return png_create_read_struct(PNG_LIBPNG_VER_STRING, error, error_fn, warn_fn);
}
static jmp_buf *set_longjmp_fn(png_structp png, png_longjmp_ptr fn, size_t size) {
  return png_set_longjmp_fn(png, fn, size == RC_OFF_guest_jmp_buf_size ? sizeof(jmp_buf) : size);
}
#define png_create_read_struct create_read_struct
#undef png_set_longjmp_fn
#define png_set_longjmp_fn set_longjmp_fn

// --- libjpeg ---
// The game has the jpeg_decompress_struct, its error manager and its source in its own memory, as libjpeg 8 lays them
// out, and says so in jpeg_CreateDecompress (version 80, 656 bytes): libjpeg-turbo built for that interface has every
// field where libjpeg 8 has it, and checks both.
_Static_assert(JPEG_LIB_VERSION == 80 && sizeof(struct jpeg_decompress_struct) == 656 &&
                   sizeof(struct jpeg_error_mgr) == 168 && sizeof(struct jpeg_source_mgr) == 56 && sizeof(boolean) == 4,
               "libjpeg 8's structs, as the game has them");

// --- Lua ---
// RS_LUA_TRACE=1 (lua_glue.c): chunk loads and what fails, as the Mac app's adapters log them
static int traced_pcall(lua_State *L, int nargs, int nresults, int errfunc) {
  int r = lua_pcall(L, nargs, nresults, errfunc);
  ov_lua_trace(L, r, "pcall", NULL);
  return r;
}
static int traced_load(lua_State *L, lua_Reader reader, void *data, const char *name) {
  int r = lua_load(L, reader, data, name);
  ov_lua_trace(L, r, "load", name);
  return r;
}
static int traced_error(lua_State *L) {
  ov_lua_trace(L, -1, "error", NULL);
  return lua_error(L);
}
static int traced_loadbuffer(lua_State *L, const char *buff, size_t size, const char *name) {
  int r = luaL_loadbuffer(L, buff, size, name);
  ov_lua_trace(L, r, "loadbuffer", name);
  return r;
}
static int traced_resume(lua_State *L, int nargs) {
  int r = lua_resume(L, nargs);
  ov_lua_trace(L, r, "resume", NULL);
  return r;
}
#define lua_isintvalue ov_lua_isintvalue  // an API function of the game's LNUM that ours lacks (lua_glue.c)

typedef struct {
  uint64_t address;
  const void *native;
  const char *name;
} entry;
#define OV(name) {RC_ADDR_##name, (const void *)(uintptr_t)(name), #name},
static const entry k_png[] = {
#include "overrides_png.inc"
};
static const entry k_jpeg[] = {
#include "overrides_jpeg.inc"
};
static const entry k_lua[] = {
#include "overrides_lua.inc"
};
#undef OV
static const entry k_traced[] = {
    {RC_ADDR_lua_pcall, (const void *)(uintptr_t)traced_pcall, "lua_pcall"},
    {RC_ADDR_lua_load, (const void *)(uintptr_t)traced_load, "lua_load"},
    {RC_ADDR_lua_error, (const void *)(uintptr_t)traced_error, "lua_error"},
    {RC_ADDR_luaL_loadbuffer, (const void *)(uintptr_t)traced_loadbuffer, "luaL_loadbuffer"},
    {RC_ADDR_lua_resume, (const void *)(uintptr_t)traced_resume, "lua_resume"},
};

static const void *traced(const entry *e) {
  const char *on = getenv("RS_LUA_TRACE");
  if (on && *on && *on != '0')
    for (size_t i = 0; i < sizeof k_traced / sizeof *k_traced; i++)
      if (k_traced[i].address == e->address) return k_traced[i].native;
  return e->native;
}

int rsl_install_libraries(void) {
  static const struct {
    const char *name, *what;
    const entry *list;
    size_t n;
  } k[] = {
      {"RS_NATIVE_PNG", "libpng", k_png, sizeof k_png / sizeof *k_png},
      {"RS_NATIVE_JPEG", "libjpeg", k_jpeg, sizeof k_jpeg / sizeof *k_jpeg},
      {"RS_NATIVE_LUA", "Lua", k_lua, sizeof k_lua / sizeof *k_lua},
  };
  int n = 0;
  for (size_t i = 0; i < sizeof k / sizeof *k; i++) {
    const char *off = getenv(k[i].name);
    if (off && !strcmp(off, "0")) {
      printf("the game's own %s runs (%s=0)\n", k[i].what, k[i].name);
      continue;
    }
    for (size_t j = 0; j < k[i].n; j++, n++)
      if (rsl_replace(k[i].list[j].address, traced(&k[i].list[j]), k[i].list[j].name)) return -1;
  }
  return n;
}
