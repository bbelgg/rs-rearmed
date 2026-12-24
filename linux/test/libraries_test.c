// The game's libpng, libjpeg and Lua and the libraries the Linux build puts in their place (linux/src/libraries.c), on
// the same inputs: the game's image loaded and its initializers run as the program does it, everything asked of the
// game's own functions first; then the libraries put in as the program puts them in, and all of it asked again of the
// same addresses.
//
//   libraries_test IMAGE [png|jpeg|lua...] [SCRIPT.lua...] [PICTURE.png|PICTURE.jpg...] [--write FILE | --against FILE]
//
// SCRIPT.lua is a script of the game's own, compiled and run by both, as it is and driven (lua_drive.h). It has 473, in
// the 7-Zip archives among its own archives' entries. PICTURE is a picture from anywhere, read by the game's own loader
// both ways; with pictures and no part named, they alone.
//
// --write keeps the game's own answers, --against takes them from there. arm64 has nothing but that: its program has
// the libraries in the translation's place (linux/mac/mac.mk), so it is held to the answers of the game's own x86-64
// code.
//
// - PNG: the Mac's cases (shims/game/test/png_cases.h: 1500 made-up files, one in five damaged, read with the game's
//   settings and with none), and the game's own picture loader (Scaleform's) on the same files.
// - JPEG: the Mac's cases (jpeg_cases.h: 600 files, five ways), and the game's own loader on the same files. What
//   libjpeg-turbo does otherwise than libjpeg 8 is allowed and counted: the colours of a picture that stores them at a
//   lower resolution than its brightness, whose brightness has to be the same still.
// - Lua: the Mac's scripts (lua_cases.h) through the game's own standard libraries, and every function of the
//   interface from C (lua_api_cases.h).
//
// Neither game has a PNG or a JPEG in its files, so there is no picture of the game's to try: hence PICTURE.
#include <fcntl.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "jpeglib.h"
#include "lauxlib.h"
#include "lua.h"
#include "png.h"
#include "rc.h"
#include "rc_rt.h"
#include "rc_target_names.h"
#include "rsl.h"
int lua_isintvalue(lua_State *L, int idx);  // (the game's; lua_glue.h: ov_lua_isintvalue)
int lua_pushvalue_as_number(lua_State *L, int idx);

#include "jpeg_cases.h"
#include "lua_api_cases.h"
#include "lua_cases.h"
#include "lua_drive.h"
#include "picture_loaders.h"
#include "png_cases.h"

static int failures, checks;
#define CHECK(cond, ...)                       \
  do {                                         \
    checks++;                                  \
    if (!(cond) && failures++ < 20) {          \
      fprintf(stderr, "FAILED: " __VA_ARGS__); \
      fprintf(stderr, "\n");                   \
    }                                          \
  } while (0)
// A function of the game: on arm64 the translation's, called through the runtime
#ifdef __x86_64__
#define GAME(T, address) ((T)(uintptr_t)(address))
#else
#define GAME(T, address) ((T)rc_tramp_get(RC_A(address)))
void rcapp_on_big_stack(void (*fn)(void *), void *arg);  // (the app's seam)
#endif
#define AT(name) GAME(__typeof__(&(name)), RC_ADDR_##name)
static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

// --- the game's own picture loaders -------------------------------------------------------------------------------
// Scaleform's PNGInput and JPEGInput: this build's addresses, as the only callers of the two libraries. They read from
// a file object of Scaleform's (its methods by slot) and take memory of its heap: made-up ones here.
typedef struct {
  const void *const *vtable;
  volatile int refs;
  const uint8_t *p;
  size_t n, at;
} file;
static uint64_t f_zero(void) { return 0; }
static uint64_t f_one(void) { return 1; }
static const char *f_path(file *f) { return (void)f, "made-up"; }
static int f_read(file *f, uint8_t *to, int n) {
  size_t k = (size_t)n < f->n - f->at ? (size_t)n : f->n - f->at;
  memcpy(to, f->p + f->at, k);
  f->at += k;
  return (int)k;
}
static int f_seek(file *f, int to) { return f->at = (size_t)to < f->n ? (size_t)to : f->n, (int)f->at; }
static const void *k_file[32], *k_heap[32];
static void *h_alloc(void *h, size_t n) { return (void)h, malloc(n); }
static void h_free(void *h, void *p) { (void)h, free(p); }
static struct {
  const void *const *vtable;
} heap = {k_heap};
static void loaders_begin(void) {
  for (int i = 0; i < 32; i++) k_file[i] = k_heap[i] = (const void *)f_zero;
  k_file[0x10 / 8] = (const void *)f_path, k_file[0x18 / 8] = (const void *)f_one;
  k_file[0x58 / 8] = (const void *)f_read, k_file[0x60 / 8] = (const void *)f_seek;
  k_heap[0x50 / 8] = k_heap[0x58 / 8] = (const void *)h_alloc, k_heap[0x68 / 8] = (const void *)h_free;
  *(void **)RC_A(0x10191af80ull) = &heap;  // Scaleform's global heap
}

// The libraries' warnings of damage, and libpng's of each interlaced file, which the game leaves to stderr
static void quiet(int on) {
  static int out, null;
  if (!null) out = dup(2), null = open("/dev/null", O_WRONLY);
  dup2(on ? null : out, 2);
}

// PNGInput: +8 the png_struct, +0x10 the png_info, then width, height, depth, type, interlaced, row bytes; the message
// of an error at +0x30, the file at +0x198, +0x1a0 whether it is open. Its Decode gives each line to a function.
typedef struct {
  uint32_t w, h;
  size_t pitch, size;
  uint8_t *data;
} plane;
static void f_line(uint8_t *to, const uint8_t *from, size_t n, const void *palette, void *arg) {
  (void)palette, (void)arg;
  memcpy(to, from, n);
}
static void load_png(const uint8_t *p, size_t n, loaded *o) {
  static uint64_t in[0x1a8 / 8];
  file f = {k_file, 1, p, n, 0};
  uint8_t *const at = (uint8_t *)in;
  memset(o, 0, sizeof *o);
  memset(in, 0, sizeof in);
  quiet(1);
  GAME(void (*)(void *, file *), 0x100d04d70ull)(in, &f);
  o->opened = at[0x1a0];
  if (o->opened) {
    memcpy(&o->w, at + 0x18, 4), memcpy(&o->h, at + 0x1c, 4), memcpy(&o->rowbytes, at + 0x2c, 4);
    o->n = (size_t)o->rowbytes * (size_t)o->h;
    o->pixels = calloc(1, o->n + 1);
    plane d = {(uint32_t)o->w, (uint32_t)o->h, (size_t)o->rowbytes, o->n, o->pixels};
    const void *image[4] = {NULL, NULL, &d, NULL};
    typedef int (*decode_fn)(void *, int, const void *,
                             void (*)(uint8_t *, const uint8_t *, size_t, const void *, void *), void *);
    o->done = GAME(decode_fn, 0x100d05020ull)(in, 0, image, f_line, NULL) & 0xff;
    o->crc = (uint32_t)crc32(0, o->pixels, (uInt)o->n);
  }
  snprintf(o->message, sizeof o->message, "%.100s", at + 0x30);
  f.refs = 100;
  GAME(void (*)(void *), 0x100d04f30ull)(in);
  quiet(0);
}

// JPEGInput: +8 the jpeg_decompress_struct, +0x298 the error manager with its message at +0xa8; +0x410: 4 opened, 2
// failed. Two of its constructors: one starts the picture, the other reads the header alone, as for a film's tables,
// after which OWN sets what the game never asks for, the file's own colours, whose first is the brightness.
static void load_jpeg(const uint8_t *p, size_t n, int own, loaded *o) {
  static uint64_t in[0x418 / 8];
  file f = {k_file, 1, p, n, 0};
  uint8_t *const at = (uint8_t *)in;
  struct jpeg_decompress_struct *c = (struct jpeg_decompress_struct *)(in + 1);
  memset(o, 0, sizeof *o);
  memset(in, 0, sizeof in);
  quiet(1);
  if (own) {
    GAME(void (*)(void *, void *, file *), 0x100d041a0ull)(in, NULL, &f);
    if ((at[0x410] & 6) == 4) {
      c->out_color_space = c->jpeg_color_space;
      GAME(int (*)(void *), 0x100d03ed0ull)(in);
    }
  } else {
    GAME(void (*)(void *, file *), 0x100d03c90ull)(in, &f);
  }
  o->opened = (at[0x410] & 6) == 4;
  if (o->opened) {
    int size[2];
    GAME(int *(*)(int *, void *), 0x100d040a0ull)(size, in);
    o->w = size[0], o->h = size[1], o->rowbytes = o->w * c->output_components;
    o->n = (size_t)o->rowbytes * (size_t)o->h;
    o->pixels = calloc(1, o->n + 1);
    int y = 0;
    while (y < o->h &&
           GAME(int (*)(void *, void *), 0x100d040c0ull)(in, o->pixels + (size_t)y * (size_t)o->rowbytes) & 0xff)
      y++;
    o->done = y == o->h && (GAME(int (*)(void *), 0x100d03fc0ull)(in) & 0xff);
    o->crc = (uint32_t)crc32(0, o->pixels, (uInt)o->n);
  }
  o->warnings = (int)((const struct jpeg_error_mgr *)(at + 0x298))->num_warnings;
  snprintf(o->message, sizeof o->message, "%.100s", at + 0x298 + 0xa8);
  f.refs = 100;
  GAME(void (*)(void *), 0x100d03da0ull)(in);
  quiet(0);
}
_Static_assert(offsetof(struct jpeg_decompress_struct, global_state) == 0x24 &&
                   offsetof(struct jpeg_decompress_struct, src) == 0x28 &&
                   offsetof(struct jpeg_decompress_struct, output_width) == 0x88 &&
                   offsetof(struct jpeg_decompress_struct, output_height) == 0x8c,
               "what the game's loader reads and writes of it");

// --- PNG ----------------------------------------------------------------------------------------------------------
static picture_file pngs[PNG_CASES];
static png_outcome (*png_by_game)[2];
static loaded *png_loaded;

#ifdef __x86_64__
#define GET_IHDR (__typeof__(((png_api *)0)->get_IHDR))AT(png_get_IHDR)
#else
static png_uint_32 GET_IHDR(png_structp png, png_infop info, png_uint_32 *w, png_uint_32 *h, int *depth, int *type,
                            int *interlace, int *compression,
                            // Nine arguments: more than a function pointer of the runtime's hands over
                            int *filter) {
  const uint64_t a[] = {(uint64_t)png,  (uint64_t)info,      (uint64_t)w,           (uint64_t)h,     (uint64_t)depth,
                        (uint64_t)type, (uint64_t)interlace, (uint64_t)compression, (uint64_t)filter};
  uint64_t out[4];
  rc_call_guest_ex(RC_A(RC_ADDR_png_get_IHDR), a, 9, NULL, 0, out);
  return (png_uint_32)out[0];
}
#endif
static png_api game_png(void) {
  png_api a = {
      .create_read_struct = (__typeof__(a.create_read_struct))AT(png_create_read_struct),
      .create_info_struct = (__typeof__(a.create_info_struct))AT(png_create_info_struct),
      .destroy_read_struct = (__typeof__(a.destroy_read_struct))AT(png_destroy_read_struct),
      .set_read_fn = (__typeof__(a.set_read_fn))AT(png_set_read_fn),
      .set_sig_bytes = (__typeof__(a.set_sig_bytes))AT(png_set_sig_bytes),
      .sig_cmp = (__typeof__(a.sig_cmp))AT(png_sig_cmp),
      .read_info = (__typeof__(a.read_info))AT(png_read_info),
      .get_IHDR = GET_IHDR,
      .get_valid = (__typeof__(a.get_valid))AT(png_get_valid),
      .get_gAMA = (__typeof__(a.get_gAMA))AT(png_get_gAMA),
      .get_rowbytes = (__typeof__(a.get_rowbytes))AT(png_get_rowbytes),
      .set_strip_16 = (__typeof__(a.set_strip_16))AT(png_set_strip_16),
      .set_palette_to_rgb = (__typeof__(a.set_palette_to_rgb))AT(png_set_palette_to_rgb),
      .set_expand_gray_1_2_4_to_8 = (__typeof__(a.set_expand_gray_1_2_4_to_8))AT(png_set_expand_gray_1_2_4_to_8),
      .set_tRNS_to_alpha = (__typeof__(a.set_tRNS_to_alpha))AT(png_set_tRNS_to_alpha),
      .set_gray_to_rgb = (__typeof__(a.set_gray_to_rgb))AT(png_set_gray_to_rgb),
      .set_gamma = (__typeof__(a.set_gamma))AT(png_set_gamma),
      .read_update_info = (__typeof__(a.read_update_info))AT(png_read_update_info),
      .read_image = (__typeof__(a.read_image))AT(png_read_image),
      .read_row = (__typeof__(a.read_row))AT(png_read_row),
      .read_end = (__typeof__(a.read_end))AT(png_read_end),
  };
  return a;
}

// The game's answers, kept: written to a file, or read from one
static FILE *kept;
static int reading;
static void keep(void *p, size_t n) {
  size_t k = !n ? 0 : reading ? fread(p, 1, n, kept) : fwrite(p, 1, n, kept);
  if (k != n) perror("libraries_test: the answers' file"), exit(2);
}
static void keep_bytes(void **p, size_t *n) {  // (with a byte past them, 0)
  keep(n, sizeof *n);
  if (reading) *p = calloc(1, *n + 1);
  keep(*p, *n);
}
static void keep_loaded(loaded *l, int count) {
  keep(l, (size_t)count * sizeof *l);
  for (int i = 0; i < count; i++) keep_bytes((void **)&l[i].pixels, &l[i].n);
}

static double png_took[2];
static void png_begin(void) {
  png_by_game = calloc(PNG_CASES, sizeof *png_by_game), png_loaded = calloc(PNG_CASES, sizeof *png_loaded);
  for (int i = 0; i < PNG_CASES; i++) pngs[i].n = png_gen_case(i, &pngs[i].p);
}
// The made-up files too: another processor's zlib may write them otherwise
static void keep_files(picture_file *b, int count) {
  for (int i = 0; i < count; i++) keep_bytes((void **)&b[i].p, &b[i].n);
}
static void png_keep(void) {
  keep_files(pngs, PNG_CASES);
  keep(png_by_game, PNG_CASES * sizeof *png_by_game), keep_loaded(png_loaded, PNG_CASES);
}
static void png_game_side(void) {
  png_api a = game_png();
  for (int i = 0; i < PNG_CASES; i++) {
    for (int m = 0; m < 2; m++) png_decode(&a, pngs[i].p, pngs[i].n, m, &png_by_game[i][m]);
    double t = now();
    load_png(pngs[i].p, pngs[i].n, &png_loaded[i]);
    png_took[0] += now() - t;
  }
}
static void png_native_side(void) {
  png_api a = game_png();
  int same = 0, words = 0, more = 0, rounded = 0;
  for (int i = 0; i < PNG_CASES; i++) {
    const uint8_t *p = pngs[i].p;
    const int deep = pngs[i].n > 24 && p[24] == 16;
    for (int m = 0; m < 2; m++) {
      png_outcome g = png_by_game[i][m], o;
      png_decode(&a, p, pngs[i].n, m, &o);
      const int shape = g.w == o.w && g.h == o.h && g.depth == o.depth && g.type == o.type && g.w2 == o.w2 &&
                        g.h2 == o.h2 && g.depth2 == o.depth2 && g.type2 == o.type2 && g.rowbytes == o.rowbytes;
      // 1.6 reads on past a damage in the file's last part, IEND, of which nothing is missing
      const int past_end = g.stage == 4 && o.stage == 5 && g.crc == o.crc && strstr(o.msgs, "W:IEND: CRC error");
      // a file cut off is noticed as soon as the data ends, or a row later
      const int cut = strstr(g.msgs, "<eof>") && strstr(o.msgs, "<eof>");
      const int pixels = g.crc == o.crc || cut || (deep && m);  // (deep ones: the loader's, below, pixel by pixel)
      CHECK((g.stage == o.stage && shape && pixels) || (g.stage != 5 && o.stage != 5 && (shape || g.stage == 1)) ||
                past_end,
            "png file %d, %s: the game's stage %d %ux%u crc %08x [%s], libpng's %d %ux%u crc %08x [%s]", i,
            m ? "the game's settings" : "none", g.stage, g.w, g.h, g.crc, g.msgs, o.stage, o.w, o.h, o.crc, o.msgs);
      if (past_end) more++;
      else if (strcmp(g.msgs, o.msgs)) words++;
      else same++;
    }
    loaded o, *g = &png_loaded[i];
    double t = now();
    load_png(p, pngs[i].n, &o);
    png_took[1] += now() - t;
    const char *why = png_loads_differ(&pngs[i], g, &o);
    rounded += g->done && o.done && most_apart(g, &o) == 1;
    CHECK(!why, "png file %d in the game's loader: %s: %d %dx%d [%s], libpng's %d %dx%d [%s]", i, why, g->done, g->w,
          g->h, g->message, o.done, o.w, o.h, o.message);
    free(o.pixels);
  }
  printf(
      "PNG: %d files, %d reads: %d the same, %d damaged ones refused in other words, %d with a damaged end read by "
      "libpng 1.6 alone; "
      "in the game's loader %d of 16 bits a colour differ, each by 1 in a few values; its time %.1f ms, native %.1f\n",
      PNG_CASES, 2 * PNG_CASES, same, words, more, rounded, png_took[0] * 1e3, png_took[1] * 1e3);
}

// --- JPEG ---------------------------------------------------------------------------------------------------------
static picture_file jpegs[JPEG_FILES];
static int jpeg_scale[JPEG_FILES];
static jpeg_outcome (*jpeg_by_game)[JPEG_MODES];
static loaded *jpeg_loaded, *jpeg_luma;
static double jpeg_took[2];

static jpeg_api game_jpeg(void) {
  jpeg_api a = {AT(jpeg_std_error),          AT(jpeg_CreateDecompress),  AT(jpeg_read_header),
                AT(jpeg_start_decompress),   AT(jpeg_read_scanlines),    AT(jpeg_finish_decompress),
                AT(jpeg_destroy_decompress), AT(jpeg_read_coefficients), AT(jpeg_resync_to_restart)};
  return a;
}
static void jpeg_begin(void) {
  jpeg_by_game = calloc(JPEG_FILES, sizeof *jpeg_by_game);
  jpeg_loaded = calloc(JPEG_FILES, sizeof *jpeg_loaded), jpeg_luma = calloc(JPEG_FILES, sizeof *jpeg_luma);
  for (int i = 0; i < JPEG_FILES; i++) {
    jpegs[i].n = jpeg_gen_case(i, &jpegs[i].p), jpegs[i].damaged = jpeg_gen_damaged;
    jpeg_scale[i] = (int)(1 + vec_next() % 16);
  }
}
static void jpeg_keep(void) {
  keep_files(jpegs, JPEG_FILES);
  keep(jpeg_by_game, JPEG_FILES * sizeof *jpeg_by_game), keep_loaded(jpeg_loaded, JPEG_FILES),
      keep_loaded(jpeg_luma, JPEG_FILES);
}
static void jpeg_game_side(void) {
  jpeg_api a = game_jpeg();
  for (int i = 0; i < JPEG_FILES; i++) {
    for (int m = 0; m < JPEG_MODES; m++) jpeg_decode(&a, jpegs[i].p, jpegs[i].n, m, jpeg_scale[i], &jpeg_by_game[i][m]);
    double t = now();
    load_jpeg(jpegs[i].p, jpegs[i].n, 0, &jpeg_loaded[i]);
    jpeg_took[0] += now() - t;
    load_jpeg(jpegs[i].p, jpegs[i].n, 1, &jpeg_luma[i]);
  }
}
static void jpeg_native_side(void) {
  jpeg_api a = game_jpeg();
  int same = 0, colours = 0, words = 0, files = 0;
  double apart = 0, values = 0;
  for (int i = 0; i < JPEG_FILES; i++) {
    const int full = jpeg_full_colour(&jpegs[i]);
    for (int m = 0; m < JPEG_MODES; m++) {
      jpeg_outcome g = jpeg_by_game[i][m], o;
      jpeg_decode(&a, jpegs[i].p, jpegs[i].n, m, jpeg_scale[i], &o);
      const uint32_t gc = g.crc, oc = o.crc;
      const int ok = !jpegs[i].damaged && !*g.msgs && !*o.msgs;
      g.crc = o.crc = 0;
      CHECK(!memcmp(&g, &o, offsetof(jpeg_outcome, msgs)),
            "jpeg file %d mode %d: the game's stage %d %ux%u -> %ux%u [%s], libjpeg-turbo's %d %ux%u -> %ux%u [%s]", i,
            m, g.stage, g.w, g.h, g.ow, g.oh, g.msgs, o.stage, o.w, o.h, o.ow, o.oh, o.msgs);
      // the coefficients (4) always; the pixels where the colours are whole and the size is the file's own (0, 3)
      const int exact = m == 4 || (full && ok && (m == 0 || m == 3));
      CHECK(!exact || gc == oc, "jpeg file %d mode %d: other %s", i, m, m == 4 ? "coefficients" : "pixels");
      if (strcmp(g.msgs, o.msgs)) words++;
      else if (gc == oc) same++;
      else colours++;
    }
    loaded o, l, *g = &jpeg_loaded[i];
    double t = now();
    load_jpeg(jpegs[i].p, jpegs[i].n, 0, &o);
    jpeg_took[1] += now() - t;
    load_jpeg(jpegs[i].p, jpegs[i].n, 1, &l);
    const char *why = jpeg_loads_differ(&jpegs[i], g, &o, &jpeg_luma[i], &l);
    CHECK(!why, "jpeg file %d in the game's loader: %s: %d %dx%d %d [%s], libjpeg-turbo's %d %dx%d %d [%s]", i, why,
          g->opened, g->w, g->h, g->done, g->message, o.opened, o.w, o.h, o.done, o.message);
    if (jpeg_undamaged(&jpegs[i], g, &o)) {
      files++;
      for (size_t k = 0; k < o.n; k++) apart += abs(g->pixels[k] - o.pixels[k]);
      values += (double)o.n;
    }
    free(o.pixels), free(l.pixels);
  }
  printf(
      "JPEG: %d files, %d reads: %d the same, %d with other pixels, %d damaged ones with other words; in the game's "
      "loader %d undamaged "
      "files, a value %.2f of 255 apart in the mean; its time %.1f ms, native %.1f\n",
      JPEG_FILES, JPEG_FILES * JPEG_MODES, same, colours, words, files, apart / values, jpeg_took[0] * 1e3,
      jpeg_took[1] * 1e3);
}

// --- pictures from anywhere ----------------------------------------------------------------------------------------
static char **picture;
static int pictures;
static loaded (*picture_by_game)[2];  // a JPEG in its own colours too
static void picture_load(int kind, const picture_file *f, loaded o[2]) {
  if (kind == 1) load_png(f->p, f->n, &o[0]);
  if (kind == 2) load_jpeg(f->p, f->n, 0, &o[0]), load_jpeg(f->p, f->n, 1, &o[1]);
}
static void pictures_game_side(void) {
  picture_by_game = calloc((size_t)pictures, sizeof *picture_by_game);
  for (int i = 0; i < pictures; i++) {
    picture_file f;
    picture_load(picture_file_of(picture[i], &f), &f, picture_by_game[i]);
    free(f.p);
  }
}
static void pictures_native_side(void) {
  int read[3] = {0}, refused = 0, whole = 0, apart = 0, most = 0;
  double sum = 0, values = 0;
  for (int i = 0; i < pictures; i++) {
    picture_file f;
    loaded o[2] = {{0}}, *g = picture_by_game[i];
    const int kind = picture_file_of(picture[i], &f);
    picture_load(kind, &f, o);
    const char *why = !kind ? "no picture"
                      : kind == 1 ? png_loads_differ(&f, &g[0], &o[0])
                                  : jpeg_loads_differ(&f, &g[0], &o[0], &g[1], &o[1]);
    CHECK(!why, "%s: %s: the game's %d %dx%d [%s], ours %d %dx%d [%s]", picture[i], why, g->done, g->w, g->h,
          g->message, o->done, o->w, o->h, o->message);
    read[kind] += g->done, refused += !g->done;
    if (kind == 2 && g->done && o->done) {
      whole += jpeg_full_colour(&f);
      const int d = most_apart(g, o);
      if (d) {
        apart++, most = d > most ? d : most;
        for (size_t k = 0; k < o->n; k++) sum += abs(g->pixels[k] - o->pixels[k]);
        values += (double)o->n;
      }
    }
    for (int k = 0; k < 2; k++) free(o[k].pixels), free(g[k].pixels);
    free(f.p);
  }
  printf(
      "pictures: %d PNGs, %d JPEGs, %d the game doesn't read; %d of the JPEGs have their colours in full; %d differ in "
      "their colours, by %.2f of 255 in the mean, %d at most\n",
      read[1], read[2], refused, whole, apart, values ? sum / values : 0, most);
}

// --- Lua ----------------------------------------------------------------------------------------------------------
#define LUA_RUNS 40
static char **lua_file;  // the game's own, each as it is and driven (lua_drive.h), after the made-up ones
static int lua_cases = LUA_CASES;
static lua_outcome *lua_by_game;
static char **lua_code, *api_by_game[2];
static double lua_took[2], lua_files_took[2];
static lua_api game_lua(void) {
  lua_api a = {
      .newstate = AT(lua_newstate),
      .close = AT(lua_close),
#define OPEN(name) GAME(lua_cfn, RC_ADDR_luaopen_##name)
      .open = {OPEN(base), OPEN(package), OPEN(table), OPEN(os), OPEN(string), OPEN(math), OPEN(debug)},
      .pushcclosure = AT(lua_pushcclosure),
      .pushstring = AT(lua_pushstring),
      .call = AT(lua_call),
      .loadbuffer = AT(luaL_loadbuffer),
      .pcall = AT(lua_pcall),
      .gettop = AT(lua_gettop),
      .settop = AT(lua_settop),
      .insert = AT(lua_insert),
      .getfield = AT(lua_getfield),
      .pushlstring = AT(lua_pushlstring),
      .tolstring = AT(lua_tolstring),
  };
  return a;
}
static lua_all game_lua_all(void) {
  lua_all a = {
#define OV(name) .name = AT(name),
#include "overrides_lua.inc"
#undef OV
  };
  return a;
}
// What a script does all day: calls, tables, texts
static const char lua_busy[] =
    "local t = {} for i = 1, 20000 do t[i] = (i * 7919) % 10007 end table.sort(t) local s = {} "
    "for i = 1, 5000 do s[#s + 1] = string.format('%d:%s', t[i], tostring(i)):gsub('1', 'one') end "
    "local function fib(n) if n < 2 then return n end return fib(n - 1) + fib(n - 2) end "
    "return fib(24), #table.concat(s, ',')";
static double lua_busy_time(const lua_api *a) {
  lua_outcome o;
  double t = now();
  for (int k = 0; k < LUA_RUNS; k++) lua_run_case(a, lua_busy, &o), lua_free_outcome(&o);
  return now() - t;
}
static void lua_begin(void) {
  char src[2048];
  lua_by_game = calloc((size_t)lua_cases, sizeof *lua_by_game), lua_code = calloc((size_t)lua_cases, sizeof *lua_code);
  for (int i = LUA_CASES; i < lua_cases; i += 2) {
    FILE *f = fopen(lua_file[(i - LUA_CASES) / 2], "rb");
    if (!f) perror(lua_file[(i - LUA_CASES) / 2]), exit(2);
    lua_code[i] = calloc(1, 1 << 20);
    if (!fread(lua_code[i], 1, (1 << 20) - 1, f) && ferror(f)) perror("libraries_test"), exit(2);
    fclose(f);
    lua_code[i + 1] = lua_driven(lua_code[i]);
  }
  for (int i = 0; i < LUA_CASES; i++) {
    if (i < LUA_FIXED_CASES) lua_code[i] = strdup(lua_fixed_cases[i]);
    else lua_gen_case(src, sizeof src, i - LUA_FIXED_CASES), lua_code[i] = strdup(src);
  }
}
static void lua_keep(void) {
  for (int i = 0; i < lua_cases; i++) {
    lua_outcome *o = &lua_by_game[i];
    // The script too: another compiler makes up others, by the order of its arguments
    size_t n = strlen(lua_code[i]) + 1;
    keep_bytes((void **)&lua_code[i], &n);
    keep(&o->load, sizeof o->load), keep(&o->run, sizeof o->run);
    keep_bytes((void **)&o->result, &o->result_len), keep_bytes((void **)&o->dump, &o->dump_len);
  }
  for (int k = 0; k < 2; k++) {
    size_t n = api_by_game[k] ? strlen(api_by_game[k]) : 0;
    keep_bytes((void **)&api_by_game[k], &n);
  }
}
static void lua_game_side(void) {
  lua_api a = game_lua();
  for (int i = 0; i < lua_cases; i++) {
    const double t = now();
    lua_run_case(&a, lua_code[i], &lua_by_game[i]);
    if (i >= LUA_CASES) lua_files_took[0] += now() - t;
  }
  lua_took[0] = lua_busy_time(&a);
  lua_all f = game_lua_all();
  for (int k = 0; k < 2; k++) lac_reset(), lac_run(&f, k * 200000), api_by_game[k] = strdup(lac_tx);
}
// A number that is none has its sign bit set by x86's arithmetic and not by arm64's, and glibc prints it
static void nan_signs_off(lua_outcome *o) {
#ifndef __x86_64__
  char *to = o->result;
  for (const char *p = o->result, *end = p + o->result_len; p < end; p++)
    if (!(p[0] == '-' && end - p >= 4 && !memcmp(p + 1, "nan", 3))) *to++ = *p;
  if (o->result) o->result_len = (size_t)(to - o->result), *to = 0;
#else
  (void)o;
#endif
}
static void lua_native_side(void) {
  lua_api a = game_lua();
  int differ = 0, functions = 0;
  size_t said = 0;
  for (int i = 0; i < lua_cases; i++) {
    lua_outcome *g = &lua_by_game[i], o;
    const double t = now();
    lua_run_case(&a, lua_code[i], &o);
    if (i >= LUA_CASES) lua_files_took[1] += now() - t;
    nan_signs_off(g);
    int same = g->load == o.load && g->run == o.run && g->result_len == o.result_len &&
               !memcmp(g->result, o.result, o.result_len) && g->dump_len == o.dump_len &&
               !memcmp(g->dump, o.dump, o.dump_len);
    differ += !same;
    if (i > LUA_CASES && (i - LUA_CASES) & 1) {
      const char *n = strstr(g->result, "functions ");
      functions += n ? atoi(n + 10) : 0, said += g->result_len;
    }
    CHECK(same, "lua case %d: %.2000s\n  the game's: %d %d %.2000s\n  ours:       %d %d %.2000s", i, lua_code[i], g->load,
          g->run, g->result, o.load, o.run, o.result);
    lua_free_outcome(&o);
  }
  lua_took[1] = lua_busy_time(&a);
  lua_all f = game_lua_all();
  int lines = 0;
  for (int k = 0; k < 2; k++) {
    lac_reset(), lac_run(&f, k * 200000);
    const char *g = api_by_game[k], *o = lac_tx;
    while (*g || *o) {  // line by line, to say which
      size_t gn = strcspn(g, "\n"), on = strcspn(o, "\n");
      lines++;
      // (how much memory it had, and how often asked: another compiler's order of a call's arguments changes it)
      const int by_order = reading && ((!strncmp(g, "memory ", 7) && !strncmp(o, "memory ", 7)) ||
                                       (!strncmp(g, "used ", 5) && !strncmp(o, "used ", 5)));
      CHECK(by_order || (gn == on && !memcmp(g, o, gn)), "lua from C, line %d\n  the game's: %.*s\n  ours:       %.*s",
            lines, (int)gn, g, (int)on, o);
      g += gn + (g[gn] == '\n'), o += on + (o[on] == '\n');
    }
  }
  CHECK(!lac_missing(), "functions of the interface that nothing called");
  if (lua_cases > LUA_CASES)
    printf(
        "Lua: %d scripts from files, as they are and driven: %d functions of theirs called, %zu bytes of what they did; "
        "%.1f ms, native %.1f\n",
        (lua_cases - LUA_CASES) / 2, functions, said, lua_files_took[0] * 1e3, lua_files_took[1] * 1e3);
  printf(
      "Lua: %d scripts, %d differ; %d functions of its interface from C, %d lines of results; a busy script %d times: "
      "%.1f ms, native %.1f\n",
      lua_cases, differ, LAC_COUNT, lines, LUA_RUNS, lua_took[0] * 1e3, lua_took[1] * 1e3);
}

static const struct {
  const char *name, *off;
  void (*begin)(void), (*game)(void), (*keep)(void), (*native)(void);
} parts[] = {{"png", "RS_NATIVE_PNG", png_begin, png_game_side, png_keep, png_native_side},
             {"jpeg", "RS_NATIVE_JPEG", jpeg_begin, jpeg_game_side, jpeg_keep, jpeg_native_side},
             {"lua", "RS_NATIVE_LUA", lua_begin, lua_game_side, lua_keep, lua_native_side}};
static int parts_on[3];
static void run(void *arg) {
  (void)arg;
  int there[3];  // the parts the file has
  loaders_begin();
  memcpy(there, parts_on, sizeof there);
  if (kept) keep(there, sizeof there);
  for (int k = 0; k < 3; k++) {  // (each part's made-up inputs always, as one draws on what the one before left)
    parts[k].begin();
    unsetenv(parts[k].off);
    if (!there[k]) continue;
    if (!reading) parts[k].game();
    if (kept) parts[k].keep();
  }
  if (kept) fclose(kept);
  if (kept) pictures = 0;  // (no answers of these are kept)
  pictures_game_side();
#ifdef __x86_64__
  int n = rsl_install_libraries();
  CHECK(n == 142, "%d functions replaced, not 142", n);
#endif
  for (int k = 0; k < 3; k++)
    if (parts_on[k] && there[k]) parts[k].native();
  if (pictures) pictures_native_side();
}
static int ends_in(const char *s, const char *end) {
  const size_t n = strlen(s), k = strlen(end);
  return n > k && !strcasecmp(s + n - k, end);
}

int main(int argc, char **argv, char **envp) {
  int some = 0;
  picture = calloc((size_t)argc + 1, sizeof *picture), lua_file = calloc((size_t)argc + 1, sizeof *lua_file);
  for (int i = 2; i < argc; i++) {
    if (!strcmp(argv[i], "--write") || !strcmp(argv[i], "--against")) {
      reading = argv[i][2] == 'a';
      if (!argv[++i] || !(kept = fopen(argv[i], reading ? "rb" : "wb"))) return perror("libraries_test"), 2;
      continue;
    }
    if (ends_in(argv[i], ".lua")) lua_file[(lua_cases - LUA_CASES) / 2] = argv[i], lua_cases += 2;
    if (ends_in(argv[i], ".png") || ends_in(argv[i], ".jpg") || ends_in(argv[i], ".jpeg"))
      picture[pictures++] = argv[i], some = 1;
    for (int k = 0; k < 3; k++)
      if (!strcmp(argv[i], parts[k].name)) parts_on[k] = some = 1;
  }
  if (argc < 2) {
    fprintf(stderr,
            "usage: libraries_test IMAGE [png|jpeg|lua...] [SCRIPT.lua...] [PICTURE.png|PICTURE.jpg...] "
            "[--write FILE | --against FILE]\n");
    return 2;
  }
  if (!some) parts_on[0] = parts_on[1] = parts_on[2] = 1;
  setenv("RS_DARWIN_LOG", "0", 1);
  rsl_info info;
  if (rsl_load(argv[1], 0, &info)) return 1;
  rsl_direct_image(info.lo, info.hi);
  rsl_run_initializers(argc, argv, envp);
#ifdef __x86_64__
  run(NULL);
#else
  if (!reading)
    return fprintf(stderr, "libraries_test: on arm64 --against FILE, the answers x86-64's --write kept\n"), 2;
  rcapp_on_big_stack(run, NULL);
#endif
  if (failures) printf("libraries test: %d of %d checks failed\n", failures, checks);
  else printf("libraries test: all %d checks passed\n", checks);
  return failures != 0;
}
