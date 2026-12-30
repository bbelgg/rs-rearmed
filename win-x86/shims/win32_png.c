// The game's libpng (1.5.13, Scaleform's reader and writer of PNG pictures) by the host's: on Linux libpng 1.6
// (linux/pictures/build-pictures.sh), the one the Mac game's Linux program has for that game's copy. These are all the
// functions of it the game calls: 26 to read a picture, as in the Mac game, and 6 to write one.
//
// The game keeps the png_struct and the png_info by their addresses alone. So what it gets here is a small block of
// its own memory for each, which names the host's. In the first are also the things that have to be the game's: what it
// is called back with, the block its reader fills, and its jmp_buf. An error takes the game's way out: libpng calls
// the game's error function, which calls png_longjmp, and the C runtime's longjmp goes back to where the game called
// _setjmp3; the host frames between, libpng's among them, are dropped (runtime/rc32_seh.c), as libpng expects.
//
// The switch is LP_NATIVE_PNG (win32_native.h): 0, the game's own; there is no check of the two as the game runs, as
// a picture's file can be read once only (win-x86/test/pictures_compare holds them to each other). Neither game has a
// PNG in its files: of all this only png_sig_cmp has been seen to run in the game. On the Mac and iOS, whose builds
// have no such library beside these shims, the game's own runs (docs/windows/details/PLAN.md).
//
// Image VAs: in tools/targets/win-x86/symbols.map, all cdecl, with libpng's own prototypes, size_t 32 bits.
#include "win32_efd.h"
#include "win32_native.h"

#define FUNCTIONS(F) \
  F(png_create_read_struct) F(png_create_write_struct) F(png_create_info_struct) F(png_destroy_read_struct) \
  F(png_set_read_fn) F(png_set_write_fn) F(png_get_io_ptr) F(png_get_error_ptr) F(png_set_longjmp_fn) \
  F(png_longjmp) F(png_error) F(png_set_sig_bytes) F(png_sig_cmp) F(png_read_info) F(png_get_IHDR) F(png_get_valid) \
  F(png_get_gAMA) F(png_get_rowbytes) F(png_set_strip_16) F(png_set_palette_to_rgb) \
  F(png_set_expand_gray_1_2_4_to_8) F(png_set_tRNS_to_alpha) F(png_set_gray_to_rgb) F(png_set_gamma) \
  F(png_read_update_info) F(png_read_row) F(png_read_image) F(png_read_end) F(png_set_IHDR) F(png_write_info) \
  F(png_write_image) F(png_write_end)
#define OWN(name) W32_OWN(name);
FUNCTIONS(OWN)

#ifndef LP_PICTURES  // (a build without the library)
#define PASS(name) \
  void RC_FN(name)(rc_ctx *c) { RC_WFN(name)(c); }
FUNCTIONS(PASS)
#else
#include <png.h>

w32_native w32_native_png = {.name = "LP_NATIVE_PNG", .what = "PNG pictures", .mode = -1, .original = RC_WFN(png_read_info)};
// The game's own when it is asked for, and in a check, which this part has none of
#define OWN_RUNS(name) \
  if (w32_native_mode(&w32_native_png, RC_WFN(name) != 0) != W32_NATIVE) { \
    RC_WFN(name)(c); \
    return; \
  }
// Argument k of the call
static inline uint32_t stack(rc_ctx *c, int k) { return w32_rd32((uint32_t)c->r[4] + 4 + 4 * (uint32_t)k); }
static inline double stack_double(rc_ctx *c, int k) {
  double d;
  memcpy(&d, RC32_H((uint32_t)c->r[4] + 4 + 4 * (uint32_t)k), 8);
  return d;
}
static inline void *host(uint32_t g) { return g ? RC32_H(g) : NULL; }

// What a png_structp and a png_infop of the game's name
#define PNG_MAGIC 0x32474e50u
#define INFO_MAGIC 0x324f464eu
#define JMP_BUF 0x40u  // sizeof(jmp_buf) of msvcr100, which the game passes
#define BLOCK 8192u    // what its reader and writer are given at a time
typedef struct {
  uint64_t png;   // the host's png_structp
  uint64_t info;  // and its first png_infop, for the picture's height
  uint64_t rows;  // the host's list of the lines, kept until the next or the end, as an error may leave in between
  uint32_t magic;
  uint32_t error_ptr, error_fn, warn_fn, io_ptr, read_fn, write_fn, longjmp_fn;
  uint32_t block;  // BLOCK bytes, made when first needed
  uint32_t jb[JMP_BUF / 4];
  char message[256];  // the text its error function is given
} png32;
typedef struct {
  uint64_t info;
  uint32_t magic, zero;
} info32;
static png32 *png_of(uint32_t g) {
  png32 *p = host(g);
  return p && p->magic == PNG_MAGIC ? p : NULL;
}
static png_infop info_of(uint32_t g) {
  info32 *i = host(g);
  return i && i->magic == INFO_MAGIC ? (png_infop)(uintptr_t)i->info : NULL;
}
static inline uint32_t guest(const void *p) { return (uint32_t)((const uint8_t *)p - rc_mem); }
static inline png_structp of(const png32 *p) { return p ? (png_structp)(uintptr_t)p->png : NULL; }

// --- the host's calls back into the game -----------------------------------------------------------------------
static _Noreturn void leave(png32 *p, uint32_t value) {  // the game's longjmp, as png_longjmp of 1.5.13 calls it
  if (p->longjmp_fn)
    w32_guest_call(rc32_thread_ctx(), p->longjmp_fn, W32_CDECL, 0, (uint32_t[]){guest(p->jb), value}, 2, 0);
  rc_fail("lp: a PNG picture's error, and nowhere to go back to", guest(p));
}
static void tell(png32 *p, uint32_t fn, const char *message) {
  snprintf(p->message, sizeof p->message, "%s", message ? message : "undefined");
  w32_guest_call(rc32_thread_ctx(), fn, W32_CDECL, 0, (uint32_t[]){guest(p), guest(p->message)}, 2, 0);
}
static void on_error(png_structp png, png_const_charp message) {
  png32 *p = png_get_error_ptr(png);
  if (p->error_fn) tell(p, p->error_fn, message);
  leave(p, 1);  // (it came back: as libpng's own)
}
// (none asked for: the original's went to a console nobody has)
static void on_warning(png_structp png, png_const_charp message) {
  png32 *p = png_get_error_ptr(png);
  if (p->warn_fn) tell(p, p->warn_fn, message);
}
static void through_block(png_structp png, png32 *p, uint32_t fn, png_bytep data, size_t n, int out) {
  if (!fn) png_error(png, "no function to read or write with");
  if (!p->block && !(p->block = w32_galloc(BLOCK))) png_error(png, "Out of memory");
  while (n) {
    uint32_t k = n < BLOCK ? (uint32_t)n : BLOCK;
    if (out) memcpy(RC32_H(p->block), data, k);
    w32_guest_call(rc32_thread_ctx(), fn, W32_CDECL, 0, (uint32_t[]){guest(p), p->block, k}, 3, 0);
    if (!out) memcpy(data, RC32_H(p->block), k);
    data += k, n -= k;
  }
}
static void on_read(png_structp png, png_bytep data, size_t n) {
  png32 *p = png_get_io_ptr(png);
  through_block(png, p, p->read_fn, data, n, 0);
}
static void on_write(png_structp png, png_bytep data, size_t n) {
  png32 *p = png_get_io_ptr(png);
  through_block(png, p, p->write_fn, data, n, 1);
}
static void on_flush(png_structp png) { (void)png; }  // (the game has none)

// --- one and its end ---------------------------------------------------------------------------------------------
static void create(rc_ctx *c, int reads) {
  const char *version = host(stack(c, 0));
  // (1.5.13 takes a program built with a 1.5 alone)
  uint32_t g = version && !strncmp(version, "1.5.", 4) ? w32_galloc(sizeof(png32)) : 0;
  png32 *p = host(g);
  if (p) {
    p->error_ptr = stack(c, 1), p->error_fn = stack(c, 2), p->warn_fn = stack(c, 3);
    p->magic = PNG_MAGIC;
    p->png = (uint64_t)(uintptr_t)(reads ? png_create_read_struct(PNG_LIBPNG_VER_STRING, p, on_error, on_warning)
                                         : png_create_write_struct(PNG_LIBPNG_VER_STRING, p, on_error, on_warning));
    if (!p->png) w32_gfree(g, sizeof(png32)), g = 0;
  }
  w32_guest_ret(c, g, 0);
}
void RC_FN(png_create_read_struct)(rc_ctx *c) {
  OWN_RUNS(png_create_read_struct)
  create(c, 1);
}
void RC_FN(png_create_write_struct)(rc_ctx *c) {
  OWN_RUNS(png_create_write_struct)
  create(c, 0);
}
void RC_FN(png_create_info_struct)(rc_ctx *c) {
  OWN_RUNS(png_create_info_struct)
  png32 *p = png_of(stack(c, 0));
  png_infop info = p ? png_create_info_struct(of(p)) : NULL;
  uint32_t g = info ? w32_galloc(sizeof(info32)) : 0;
  if (g) *(info32 *)RC32_H(g) = (info32){(uint64_t)(uintptr_t)info, INFO_MAGIC, 0};
  else if (info) png_destroy_info_struct(of(p), &info);
  if (g && !p->info) p->info = (uint64_t)(uintptr_t)info;
  w32_guest_ret(c, g, 0);
}
static void end_info(uint32_t at, png32 *p) {  // AT: where the game has its png_infop
  uint32_t g = at ? w32_rd32(at) : 0;
  png_infop info = info_of(g);
  if (!info) return;
  png_destroy_info_struct(of(p), &info);
  memset(RC32_H(g), 0, sizeof(info32));
  w32_gfree(g, sizeof(info32));
  w32_wr32(at, 0);
}
void RC_FN(png_destroy_read_struct)(rc_ctx *c) {
  OWN_RUNS(png_destroy_read_struct)
  const uint32_t at = stack(c, 0), g = at ? w32_rd32(at) : 0;
  png32 *p = png_of(g);
  if (p) {
    png_structp png = of(p);
    end_info(stack(c, 1), p);
    end_info(stack(c, 2), p);
    png_destroy_read_struct(&png, NULL, NULL);
    free((void *)(uintptr_t)p->rows);
    if (p->block) w32_gfree(p->block, BLOCK);
    memset(p, 0, sizeof *p);
    w32_gfree(g, sizeof(png32));
    w32_wr32(at, 0);
  }
  w32_guest_ret(c, 0, 0);
}

// --- what the game sets and asks of its own things ---------------------------------------------------------------
void RC_FN(png_set_read_fn)(rc_ctx *c) {
  OWN_RUNS(png_set_read_fn)
  png32 *p = png_of(stack(c, 0));
  if (p) p->io_ptr = stack(c, 1), p->read_fn = stack(c, 2), png_set_read_fn(of(p), p, on_read);
  w32_guest_ret(c, 0, 0);
}
void RC_FN(png_set_write_fn)(rc_ctx *c) {
  OWN_RUNS(png_set_write_fn)
  png32 *p = png_of(stack(c, 0));
  if (p) p->io_ptr = stack(c, 1), p->write_fn = stack(c, 2), png_set_write_fn(of(p), p, on_write, on_flush);
  w32_guest_ret(c, 0, 0);
}
void RC_FN(png_get_io_ptr)(rc_ctx *c) {
  OWN_RUNS(png_get_io_ptr)
  png32 *p = png_of(stack(c, 0));
  w32_guest_ret(c, p ? p->io_ptr : 0, 0);
}
void RC_FN(png_get_error_ptr)(rc_ctx *c) {
  OWN_RUNS(png_get_error_ptr)
  png32 *p = png_of(stack(c, 0));
  w32_guest_ret(c, p ? p->error_ptr : 0, 0);
}
void RC_FN(png_set_longjmp_fn)(rc_ctx *c) {
  OWN_RUNS(png_set_longjmp_fn)
  png32 *p = stack(c, 2) == JMP_BUF ? png_of(stack(c, 0)) : NULL;
  if (p) p->longjmp_fn = stack(c, 1);
  w32_guest_ret(c, p ? guest(p->jb) : 0, 0);
}
void RC_FN(png_longjmp)(rc_ctx *c) {
  OWN_RUNS(png_longjmp)
  png32 *p = png_of(stack(c, 0));
  if (!p) rc_fail("lp: png_longjmp without a picture", stack(c, 0));
  leave(p, stack(c, 1));
}
void RC_FN(png_error)(rc_ctx *c) {
  OWN_RUNS(png_error)
  png32 *p = png_of(stack(c, 0));
  if (!p) rc_fail("lp: png_error without a picture", stack(c, 0));
  png_error(of(p), host(stack(c, 1)));
}

// --- reading -------------------------------------------------------------------------------------------------------
void RC_FN(png_set_sig_bytes)(rc_ctx *c) {
  OWN_RUNS(png_set_sig_bytes)
  png32 *p = png_of(stack(c, 0));
  if (p) png_set_sig_bytes(of(p), (int)stack(c, 1));
  w32_guest_ret(c, 0, 0);
}
void RC_FN(png_sig_cmp)(rc_ctx *c) {
  OWN_RUNS(png_sig_cmp)
  w32_fence_read();
  w32_guest_ret(c, (uint32_t)png_sig_cmp(host(stack(c, 0)), stack(c, 1), stack(c, 2)), 0);
}
void RC_FN(png_read_info)(rc_ctx *c) {
  OWN_RUNS(png_read_info)
  png32 *p = png_of(stack(c, 0));
  png_infop info = info_of(stack(c, 1));
  if (p && info) png_read_info(of(p), info);
  w32_guest_ret(c, 0, 0);
}
void RC_FN(png_get_IHDR)(rc_ctx *c) {
  OWN_RUNS(png_get_IHDR)
  png32 *p = png_of(stack(c, 0));
  png_infop info = info_of(stack(c, 1));
  uint32_t at[7], v[2] = {0, 0}, r = 0;
  int w[5] = {0};
  for (int k = 0; k < 7; k++) at[k] = stack(c, 2 + k);  // width, height, depth, type, interlace, compression, filter
  if (p && info && at[0] && at[1] && at[2] && at[3])
    r = png_get_IHDR(of(p), info, &v[0], &v[1], &w[0], &w[1], &w[2], &w[3], &w[4]);
  if (r)
    for (int k = 0; k < 7; k++)
      if (at[k]) w32_wr32(at[k], k < 2 ? v[k] : (uint32_t)w[k - 2]);
  w32_guest_ret(c, r != 0, 0);
}
void RC_FN(png_get_valid)(rc_ctx *c) {
  OWN_RUNS(png_get_valid)
  png32 *p = png_of(stack(c, 0));
  w32_guest_ret(c, png_get_valid(of(p), info_of(stack(c, 1)), stack(c, 2)), 0);
}
void RC_FN(png_get_gAMA)(rc_ctx *c) {
  OWN_RUNS(png_get_gAMA)
  png32 *p = png_of(stack(c, 0));
  double gamma;
  uint32_t at = stack(c, 2), r = at ? png_get_gAMA(of(p), info_of(stack(c, 1)), &gamma) : 0;
  if (r) memcpy(RC32_H(at), &gamma, 8);
  w32_guest_ret(c, r, 0);
}
void RC_FN(png_get_rowbytes)(rc_ctx *c) {
  OWN_RUNS(png_get_rowbytes)
  png32 *p = png_of(stack(c, 0));
  w32_guest_ret(c, (uint32_t)png_get_rowbytes(of(p), info_of(stack(c, 1))), 0);
}
#define SETS(name) \
  void RC_FN(name)(rc_ctx *c) { \
    OWN_RUNS(name) \
    png32 *p = png_of(stack(c, 0)); \
    if (p) name(of(p)); \
    w32_guest_ret(c, 0, 0); \
  }
SETS(png_set_strip_16)
SETS(png_set_palette_to_rgb)
SETS(png_set_expand_gray_1_2_4_to_8)
SETS(png_set_tRNS_to_alpha)
SETS(png_set_gray_to_rgb)
void RC_FN(png_set_gamma)(rc_ctx *c) {
  OWN_RUNS(png_set_gamma)
  png32 *p = png_of(stack(c, 0));
  if (p) png_set_gamma(of(p), stack_double(c, 1), stack_double(c, 3));
  w32_guest_ret(c, 0, 0);
}
void RC_FN(png_read_update_info)(rc_ctx *c) {
  OWN_RUNS(png_read_update_info)
  png32 *p = png_of(stack(c, 0));
  png_infop info = info_of(stack(c, 1));
  if (p && info) png_read_update_info(of(p), info);
  w32_guest_ret(c, 0, 0);
}
void RC_FN(png_read_row)(rc_ctx *c) {
  OWN_RUNS(png_read_row)
  png32 *p = png_of(stack(c, 0));
  if (p) png_read_row(of(p), host(stack(c, 1)), host(stack(c, 2)));
  w32_fence_write();
  w32_guest_ret(c, 0, 0);
}
// The game's list of a picture's lines, for the host
static png_bytepp rows_of(png32 *p, uint32_t g) {
  png_infop info = (png_infop)(uintptr_t)p->info;
  const uint32_t h = info ? png_get_image_height(of(p), info) : 0;
  free((void *)(uintptr_t)p->rows);
  png_bytepp rows = malloc((size_t)(h ? h : 1) * sizeof *rows);
  p->rows = (uint64_t)(uintptr_t)rows;
  if (!rows) png_error(of(p), "Out of memory");
  for (uint32_t y = 0; y < h; y++) rows[y] = host(w32_rd32(g + 4 * y));
  return rows;
}
void RC_FN(png_read_image)(rc_ctx *c) {
  OWN_RUNS(png_read_image)
  png32 *p = png_of(stack(c, 0));
  if (p) png_read_image(of(p), rows_of(p, stack(c, 1)));
  w32_fence_write();
  w32_guest_ret(c, 0, 0);
}
void RC_FN(png_read_end)(rc_ctx *c) {
  OWN_RUNS(png_read_end)
  png32 *p = png_of(stack(c, 0));
  if (p) png_read_end(of(p), info_of(stack(c, 1)));
  w32_guest_ret(c, 0, 0);
}

// --- writing: another PNG of the same picture, as another zlib makes it --------------------------------------------
void RC_FN(png_set_IHDR)(rc_ctx *c) {
  OWN_RUNS(png_set_IHDR)
  png32 *p = png_of(stack(c, 0));
  png_infop info = info_of(stack(c, 1));
  if (p && info)
    png_set_IHDR(of(p), info, stack(c, 2), stack(c, 3), (int)stack(c, 4), (int)stack(c, 5), (int)stack(c, 6),
                 (int)stack(c, 7), (int)stack(c, 8));
  w32_guest_ret(c, 0, 0);
}
void RC_FN(png_write_info)(rc_ctx *c) {
  OWN_RUNS(png_write_info)
  png32 *p = png_of(stack(c, 0));
  png_infop info = info_of(stack(c, 1));
  if (p && info) png_write_info(of(p), info);
  w32_guest_ret(c, 0, 0);
}
void RC_FN(png_write_image)(rc_ctx *c) {
  OWN_RUNS(png_write_image)
  png32 *p = png_of(stack(c, 0));
  w32_fence_read();
  if (p) png_write_image(of(p), rows_of(p, stack(c, 1)));
  w32_guest_ret(c, 0, 0);
}
void RC_FN(png_write_end)(rc_ctx *c) {
  OWN_RUNS(png_write_end)
  png32 *p = png_of(stack(c, 0));
  if (p) png_write_end(of(p), info_of(stack(c, 1)));
  w32_guest_ret(c, 0, 0);
}
#endif
