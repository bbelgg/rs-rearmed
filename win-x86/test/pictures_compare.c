// Learn & Play's libpng and libjpeg (win-x86/shims/win32_png.c, win32_jpeg.c) held to the game's own, translated, in
// one process: the game's own picture loaders (Scaleform's PNGInput, JPEGInput and PNG writer), run on the same
// made-up files with the switch on the game's own library and on the host's, and what they make of them compared.
//
//   pictures_compare IMAGE DLLS [PICTURE...]
//     IMAGE  the game's code image (lp_game.exe beside the program, build/image of an install)
//     DLLS   the folder with Microsoft's msvcr100.dll and msvcp100.dll, for a build that has them (LP_MSCRT=1)
//     PICTURE  a PNG or a JPEG from anywhere, read both ways too; with pictures, no made-up files
//   env PICTURES_SEED=N: other made-up files; PICTURES_KEEP=FOLDER: the files the two differ on are written there;
//       PICTURES_DAMAGED=N: N damaged copies of each file too, by the native ones alone (with these built with the
//       address sanitizer)
//
// Built by library_compare.sh beside this file, with the translation of an install's build and the program's own host
// part. The files are the Mac's cases (shims/game/test/png_cases.h, jpeg_cases.h), one in five damaged, and the rules
// for where the two have to agree the Mac game's test's too (picture_loaders.h). What a loader is given to write to
// ends at a page nothing may touch. Neither game has a PNG or a JPEG in its files, so there is no picture of the
// game's to try: hence PICTURE.
#include <stddef.h>
#include <stdio.h>

#include <jpeglib.h>
#include <png.h>

#include "lp_game_code.h"

#include "jpeg_cases.h"
#include "picture_loaders.h"
#include "png_cases.h"

extern w32_native w32_native_png, w32_native_jpeg;
// Where a block of up to ROOM bytes has to end: at a page nothing may touch
#define ROOM (60u << 20)
#define PAGE 65536u  // (the largest a Linux has)
static uint32_t edge(void) {
  uint32_t end = (galloc(ROOM + 3 * PAGE) + ROOM + 2 * PAGE) & ~(PAGE - 1);
  if (mprotect(RC32_H(end), PAGE, PROT_NONE)) perror("mprotect"), exit(2);
  return end;
}

// --- Scaleform's file and heap, made up ----------------------------------------------------------------------------
static struct {
  const uint8_t *p;  // what is read
  size_t n, at;
  uint8_t *out;  // and what was written
  size_t written, room;
} F;
static uint32_t g_path;
static uint64_t f_path(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, (void)self, (void)a, g_path; }
static uint64_t f_one(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, (void)self, (void)a, 1; }
static uint64_t f_zero(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, (void)self, (void)a, 0; }
static uint64_t f_write(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self;
  if (F.written + a[1] > F.room) F.out = realloc(F.out, F.room = (F.written + a[1]) * 2);
  memcpy(F.out + F.written, RC32_H(a[0]), a[1]);
  F.written += a[1];
  return a[1];
}
static uint64_t f_read(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self;
  size_t k = a[1] < F.n - F.at ? a[1] : F.n - F.at;
  memcpy(RC32_H(a[0]), F.p + F.at, k);
  F.at += k;
  return (uint32_t)k;
}
static uint64_t f_seek(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self;
  return F.at = a[0] < F.n ? a[0] : F.n, (uint32_t)F.at;
}
static const w32_slot k_file[] = {
    {"~File", 1, 0, f_zero},          {"GetFilePath", 0, 0, f_path}, {"IsValid", 0, 0, f_one},
    {"IsWritable", 0, 0, f_one},      {"Tell", 0, 0, f_zero},        {"LTell", 0, 0, f_zero},
    {"GetLength", 0, 0, f_zero},      {"LGetLength", 0, 0, f_zero},  {"GetErrorCode", 0, 0, f_zero},
    {"Write", 2, 0, f_write},         {"Read", 2, 0, f_read},        {"SkipBytes", 1, 0, f_seek},
    {"BytesAvailable", 0, 0, f_zero}, {"Flush", 0, 0, f_one},        {"Seek", 2, 0, f_zero},
    {"LSeek", 3, 0, f_zero},          {"SeekToBegin", 0, 0, f_zero},
};
// The heap. Its blocks are kept to the end of a file: the loader of an interlaced PNG whose end is damaged frees its
// lines twice (0x18149da, then 0x1814830 after the longjmp out of png_read_end).
static struct {
  uint32_t at, size;
} g_block[64];
static int blocks;
static uint32_t block(uint32_t n, uint32_t align) {
  uint32_t b = galloc(n + align), g = (b + align - 1) & ~(align - 1);
  if (blocks == SLOTS(g_block)) fprintf(stderr, "more blocks than expected\n"), exit(2);
  g_block[blocks].at = b, g_block[blocks++].size = n + align;
  return g;
}
static uint64_t h_alloc(rc_ctx *c, uint32_t self, const uint32_t *a) { return (void)c, (void)self, block(a[0], 16); }
static uint64_t h_alloc_aligned(rc_ctx *c, uint32_t self, const uint32_t *a) {
  return (void)c, (void)self, block(a[0], a[1] < 16 ? 16 : a[1]);
}
static uint64_t h_free(rc_ctx *c, uint32_t self, const uint32_t *a) {
  (void)c, (void)self;
  int k = 0;
  while (a[0] && k < blocks && a[0] - g_block[k].at >= g_block[k].size) k++;
  CHECK(!a[0] || k < blocks, "0x%x freed, which is no block", a[0]);
  return 0;
}
static void blocks_end(void) {
  for (int k = 0; k < blocks; k++) w32_gfree(g_block[k].at, g_block[k].size);
  blocks = 0;
}
static const w32_slot k_heap[] = {
    {"0", 0, 0, f_zero},      {"1", 0, 0, f_zero},
    {"2", 0, 0, f_zero},      {"3", 0, 0, f_zero},
    {"4", 0, 0, f_zero},      {"5", 0, 0, f_zero},
    {"6", 0, 0, f_zero},      {"7", 0, 0, f_zero},
    {"8", 0, 0, f_zero},      {"AllocAligned", 3, 0, h_alloc_aligned},
    {"Alloc", 2, 0, h_alloc}, {"Realloc", 2, 0, f_zero},
    {"Free", 1, 0, h_free},
};
#define SCALEFORM_HEAP 0x1e78dc8u  // its global heap
static uint32_t g_file, e_pixels;
static uint64_t f_line(rc_ctx *c, uint32_t self, const uint32_t *a) {  // (to, from, size, palette, arg)
  (void)c, (void)self;
  memcpy(RC32_H(a[0]), RC32_H(a[1]), a[2]);
  return 0;
}
static uint32_t g_line;
static void begin(void) {
  g_path = w32_gstr("made-up");
  g_file = w32_object(w32_vtable(k_file, SLOTS(k_file), W32_THISCALL, 0), 16);
  w32_wr32(SCALEFORM_HEAP, w32_object(w32_vtable(k_heap, SLOTS(k_heap), W32_THISCALL, 0), 16));
  g_line = w32_hostfn_new("a line", W32_STDCALL, 5, f_line, 0);
  e_pixels = edge();
}
static void file_is(const uint8_t *p, size_t n) {
  F.p = p, F.n = n, F.at = 0, F.written = 0;
  w32_wr32(g_file + 4, 1000);  // its references: never the last
}

// --- the loaders ---------------------------------------------------------------------------------------------------
static uint32_t pixels_at(loaded *o) {
  uint32_t g = e_pixels - (uint32_t)o->n;
  memset(RC32_H(g), 0x5a, o->n);
  return g;
}
static void pixels_from(loaded *o, uint32_t g) {
  o->pixels = malloc(o->n + 1);
  memcpy(o->pixels, RC32_H(g), o->n);
  o->crc = (uint32_t)crc32(0, o->pixels, (uInt)o->n);
}
// PNGInput: +4 the png_struct, +8 the png_info, then width, height, depth, type, interlaced, row bytes; the message
// of an error at +0x24, the file at +0x188, +0x18c whether it is open. Its Decode gives each line to a function.
static void load_png(const uint8_t *p, size_t n, loaded *o) {
  uint32_t in = galloc(0x190), image = galloc(0x40);
  memset(o, 0, sizeof *o);
  memset(RC32_H(in), 0, 0x190);
  file_is(p, n);
  METHOD(0x1814610, in, g_file);
  o->opened = *(uint8_t *)RC32_H(in + 0x18c);
  if (o->opened) {
    o->w = (int)w32_rd32(in + 0xc), o->h = (int)w32_rd32(in + 0x10), o->rowbytes = (int)w32_rd32(in + 0x20);
    o->n = (size_t)o->rowbytes * (size_t)o->h;
  }
  if (o->opened && o->n <= ROOM) {  // (a damaged header's may be of any size)
    uint32_t g = pixels_at(o), plane = image + 0x20;
    w32_wr32(image + 0xc, plane);
    w32_wr32(plane, (uint32_t)o->w), w32_wr32(plane + 4, (uint32_t)o->h), w32_wr32(plane + 8, (uint32_t)o->rowbytes);
    w32_wr32(plane + 0xc, (uint32_t)o->n), w32_wr32(plane + 0x10, g);
    o->done = METHOD(0x1814710, in, 0, image, g_line, 0) & 0xff;
    pixels_from(o, g);
  }
  snprintf(o->message, sizeof o->message, "%.100s", (const char *)RC32_H(in + 0x24));
  method(0x1814a40, in, NULL, 0);
  w32_gfree(in, 0x190), w32_gfree(image, 0x40), blocks_end();
}
// JPEGInput: +8 the jpeg_decompress_struct, +0x1c8 the error manager with its message at +0x84; +0x318: 4 opened, 2
// failed. OWN: the file's own colours, which the game never asks for (libraries_test.c). HOW: 0 all lines, 1 a few
// and then given up, 2 the coefficients.
static void load_jpeg(const uint8_t *p, size_t n, int own, int how, loaded *o) {
  uint32_t in = galloc(0x320), size = galloc(8);
  memset(o, 0, sizeof *o);
  memset(RC32_H(in), 0, 0x320);
  file_is(p, n);
#define FLAGS *(uint8_t *)RC32_H(in + 0x318)
  if (own || how == 2) {
    METHOD(0x18160c0, in, 0, g_file);
    if ((FLAGS & 6) == 4 && how == 2) {
      if (METHOD(0x1815cb0, in, size) & 0xff) o->done = w32_rd32(size) != 0;
      o->opened = (FLAGS & 6) == 4;
    } else if ((FLAGS & 6) == 4) {
      w32_wr32(in + 8 + 0x2c, w32_rd32(in + 8 + 0x28));  // out_color_space = jpeg_color_space
      method(0x1815750, in, NULL, 0);
    }
  } else {
    METHOD(0x1816030, in, g_file);
  }
  if (how != 2) o->opened = (FLAGS & 6) == 4;
  if (o->opened && how != 2) {
    METHOD(0x18161c0, in, size);
    o->w = (int)w32_rd32(size), o->h = (int)w32_rd32(size + 4), o->rowbytes = o->w * (int)w32_rd32(in + 8 + 0x68);
    o->n = (size_t)o->rowbytes * (size_t)o->h;
  }
  if (o->opened && how != 2 && o->n <= ROOM) {
    uint32_t g = pixels_at(o);
    int y = 0, lines = how == 1 ? o->h / 3 : o->h;
    while (y < lines && METHOD(0x1815c40, in, g + (uint32_t)y * (uint32_t)o->rowbytes) & 0xff) y++;
    o->done = y == lines && method(how == 1 ? 0x1815bd0 : 0x1815b60, in, NULL, 0) & 0xff;
    pixels_from(o, g);
  }
  o->warnings = (int)w32_rd32(in + 0x1c8 + 0x6c);
  snprintf(o->message, sizeof o->message, "%.100s", (const char *)RC32_H(in + 0x1c8 + 0x84));
  // Either says there is damage, not as often
  if (o->warnings && w32_native_jpeg.mode == W32_GAMES_OWN) o->warnings = 1;
  method(0x1816160, in, NULL, 0);
  w32_gfree(in, 0x320), w32_gfree(size, 8), blocks_end();
}

// env PICTURES_KEEP=FOLDER: a file the two differ on is written there
static void keep(const picture_file *f, const char *kind, int i) {
  const char *dir = getenv("PICTURES_KEEP");
  char path[4096];
  FILE *out =
      dir && snprintf(path, sizeof path, "%s/%d.%s", dir, i, kind) < (int)sizeof path ? fopen(path, "wb") : NULL;
  if (out) fwrite(f->p, 1, f->n, out), fclose(out);
}

static double took[2];
static void as(int native) { w32_native_png.mode = w32_native_jpeg.mode = native ? W32_NATIVE : W32_GAMES_OWN; }

static void png_files(void) {
  int read = 0, refused = 0, rounded = 0, more = 0;
  took[0] = took[1] = 0;
  for (int i = 0; i < PNG_CASES; i++) {
    picture_file f = {0};
    loaded l[2];
    f.n = png_gen_case(i, &f.p);
    for (int s = 0; s < 2; s++) {
      double t = now();
      as(s);
      load_png(f.p, f.n, &l[s]);
      took[s] += now() - t;
    }
    const char *why = png_loads_differ(&f, &l[0], &l[1]);
    if (why) keep(&f, "png", i);
    CHECK(!why, "png file %d: %s: the game's %d %dx%d [%s], native %d %dx%d [%s]", i, why, l[0].done, l[0].w, l[0].h,
          l[0].message, l[1].done, l[1].w, l[1].h, l[1].message);
    read += l[0].done && l[1].done, refused += !l[1].done, more += l[1].done && !l[0].done;
    rounded += l[0].done && l[1].done && most_apart(&l[0], &l[1]) == 1;
    free(f.p), free(l[0].pixels), free(l[1].pixels);
  }
  printf(
      "PNG: %d files: %d read by both, %d refused by both, %d by the native one alone, %d of 16 bits a colour with "
      "values 1 apart; in the loader the "
      "game's %.0f ms, native %.0f\n",
      PNG_CASES, read, refused, more, rounded, took[0] * 1e3, took[1] * 1e3);
}

// Each file in the ways above, by one of the two. The game's own, translated, may have no code for it: its decoder
// starts in a function (0x199eba0, the entropy decoder's start of a pass) with a jump table the translator reads a
// word too far, and what it can't read ends the program. So the native one is on its own with those, which are most
// of the files.
typedef struct {
  picture_file f;
  loaded l, own, part, coefficients;
  double took;
} jpeg_ways;
static void load_jpeg_ways(void *x) {
  jpeg_ways *w = x;
  double t = now();
  load_jpeg(w->f.p, w->f.n, 0, 0, &w->l);
  w->took = now() - t;
  load_jpeg(w->f.p, w->f.n, 1, 0, &w->own);
  load_jpeg(w->f.p, w->f.n, 0, 1, &w->part);
  load_jpeg(w->f.p, w->f.n, 0, 2, &w->coefficients);
}
static void jpeg_files(void) {
  int whole = 0, refused = 0, same = 0, alone = 0;
  took[0] = took[1] = 0;
  for (int i = 0; i < JPEG_FILES; i++) {
    jpeg_ways w[2] = {0};
    w[0].f.n = jpeg_gen_case(i, &w[0].f.p), w[0].f.damaged = jpeg_gen_damaged, w[1].f = w[0].f;
    vec_next();
    as(1);
    load_jpeg_ways(&w[1]);
    as(0);
    const loaded *o = &w[1].l;
    if (!attempt(load_jpeg_ways, &w[0])) {
      blocks_end();
      CHECK(w[0].f.damaged || (o->done && !o->warnings), "jpeg file %d, by the native one alone: %d %d [%s]", i,
            o->opened, o->done, o->message);
      alone++;
    } else {
      const loaded *g = &w[0].l;
      const char *why = jpeg_loads_differ(&w[0].f, g, o, &w[0].own, &w[1].own);
      if (why) keep(&w[0].f, "jpg", i);
      CHECK(!why, "jpeg file %d: %s: the game's %d %dx%d %d [%s], native %d %dx%d %d [%s]", i, why, g->opened, g->w,
            g->h, g->done, g->message, o->opened, o->w, o->h, o->done, o->message);
      for (int k = 0; k < 2; k++) {
        const loaded *a = k ? &w[0].coefficients : &w[0].part, *b = k ? &w[1].coefficients : &w[1].part;
        CHECK(jpeg_read_by_one(&w[0].f, g, o) || (a->done == b->done && !a->message[0] == !b->message[0]),
              "jpeg file %d, %s: the game's %d [%s], native %d [%s]", i, k ? "its coefficients" : "given up", a->done,
              a->message, b->done, b->message);
      }
      whole += jpeg_undamaged(&w[0].f, g, o), refused += !g->done && !o->done,
          same += g->done && o->done && g->crc == o->crc;
      took[0] += w[0].took, took[1] += w[1].took;
    }
    free(w[0].f.p);
    for (int s = 0; s < 2; s++) free(w[s].l.pixels), free(w[s].own.pixels), free(w[s].part.pixels);
  }
  printf(
      "JPEG: %d files: %d by the native one alone, as the translation has no code for them; of the others %d "
      "undamaged, %d refused by both, %d with "
      "every pixel the same; in the loader the game's %.0f ms, native %.0f\n",
      JPEG_FILES, alone, whole, refused, same, took[0] * 1e3, took[1] * 1e3);
}

// --- pictures from anywhere ----------------------------------------------------------------------------------------
static int g_pictures;
static char **g_picture;
static void pictures(void) {
  int read[3] = {0}, refused = 0, alone = 0, same = 0;
  for (int i = 0; i < g_pictures; i++) {
    jpeg_ways w[2] = {0};
    const int kind = picture_file_of(g_picture[i], &w[0].f);
    const loaded *g = &w[0].l, *o = &w[1].l;
    const char *why = "no picture";
    w[1].f = w[0].f;
    if (kind == 1) {
      for (int s = 0; s < 2; s++) as(s), load_png(w[s].f.p, w[s].f.n, &w[s].l);
      why = png_loads_differ(&w[0].f, g, o);
    } else if (kind) {
      as(1), load_jpeg_ways(&w[1]);
      as(0);
      if (attempt(load_jpeg_ways, &w[0])) why = jpeg_loads_differ(&w[0].f, g, o, &w[0].own, &w[1].own);
      else blocks_end(), alone++, why = o->done && !o->warnings ? NULL : "not read by the native one, which is alone";
    }
    CHECK(!why, "%s: %s: the game's %d %dx%d [%s], native %d %dx%d [%s]", g_picture[i], why, g->done, g->w, g->h,
          g->message, o->done, o->w, o->h, o->message);
    read[kind] += o->done, refused += !o->done, same += g->done && o->done && g->crc == o->crc;
    free(w[0].f.p);
    for (int s = 0; s < 2; s++) free(w[s].l.pixels), free(w[s].own.pixels), free(w[s].part.pixels);
  }
  printf(
      "pictures: %d PNGs, %d JPEGs, %d not read; %d of the JPEGs by the native one alone; %d with every pixel the "
      "same\n",
      read[1], read[2], refused, alone, same);
}

// --- the writer: a picture of random pixels written by both, and read back here ------------------------------------
static size_t read_back(uint8_t *file, size_t n, uint8_t *out, int w, int h, int channels) {
  png_image im = {.version = PNG_IMAGE_VERSION};
  if (!png_image_begin_read_from_memory(&im, file, n) || (int)im.width != w || (int)im.height != h) return 0;
  im.format = channels == 4 ? PNG_FORMAT_RGBA : PNG_FORMAT_RGB;
  return png_image_finish_read(&im, NULL, out, 0, NULL) ? PNG_IMAGE_SIZE(im) : 0;
}
static void png_writer(void) {
  int pictures = 0;
  size_t bytes[2] = {0, 0};
  for (int i = 0; i < 200; i++) {
    const int channels = i % 2 ? 4 : 3, w = 1 + (int)(vec_next() % 90), h = 1 + (int)(vec_next() % 60);
    const uint32_t n = (uint32_t)(w * h * channels), pitch = (uint32_t)(w * channels);
    uint32_t image = galloc(0x40), g = e_pixels - n, plane = image + 0x20;
    uint8_t *from = malloc(n), *back = malloc(n);
    for (uint32_t k = 0; k < n; k++) from[k] = (uint8_t)(vec_next() % 3 ? k * 5 : vec_next());
    memcpy(RC32_H(g), from, n);
    // Scaleform's formats: 1 four channels, 3 three
    w32_wr32(image, channels == 4 ? 1 : 3), w32_wr32(image + 0xc, plane);
    w32_wr32(plane, (uint32_t)w), w32_wr32(plane + 4, (uint32_t)h), w32_wr32(plane + 8, pitch),
        w32_wr32(plane + 0xc, n), w32_wr32(plane + 0x10, g);
    for (int s = 0; s < 2; s++) {
      as(s);
      file_is(NULL, 0);
      int r = METHOD(0x1814200, 0, g_file, image, 0) & 0xff;
      memset(back, 0, n);
      size_t got = r ? read_back(F.out, F.written, back, w, h, channels) : 0;
      CHECK(r && got == n && !memcmp(back, from, n), "a written png %d, %dx%dx%d, by %s: %d, %zu bytes", i, w, h,
            channels, s ? "the native" : "the game's own", r, got);
      bytes[s] += F.written;
    }
    pictures++;
    free(from), free(back);
    w32_gfree(image, 0x40), blocks_end();
  }
  printf("PNG writer: %d pictures written by both and read back; the game's %zu bytes, native %zu\n", pictures,
         bytes[0], bytes[1]);
}

// --- damaged copies: the native ones alone, which have to come back from them, whatever they say -------------------
static void damage(uint8_t *p, size_t *n) {
  for (int k = 1 + (int)(vec_next() % 4); k > 0; k--) {
    const size_t at = vec_next() % *n;
    switch (vec_next() % 5) {
      case 0: p[at] ^= (uint8_t)(1u << vec_next() % 8); break;
      case 1: p[at] = (uint8_t)vec_next(); break;
      case 2: p[at] = vec_next() % 2 ? 0xff : 0; break;
      case 3: memmove(p + at, p + vec_next() % *n, 1 + vec_next() % 16 < *n - at ? 1 : 0); break;
      default:
        if (vec_next() % 4 == 0 && at > 8) *n = at;  // cut short
        else if (at + 4 < *n) memcpy(p + at, &(uint32_t){(uint32_t)vec_next()}, 4);
    }
  }
}
static void png_sums(uint8_t *p, size_t n) {  // the chunks' sums made right again, or libpng goes no further
  for (size_t i = 8; i + 12 <= n;) {
    const size_t k = (size_t)p[i] << 24 | (size_t)p[i + 1] << 16 | (size_t)p[i + 2] << 8 | p[i + 3];
    if (k > n - i - 12) return;
    const uint32_t c = (uint32_t)crc32(0, p + i + 4, (uInt)k + 4);
    for (int b = 0; b < 4; b++) p[i + 8 + k + (size_t)b] = (uint8_t)(c >> (24 - 8 * b));
    i += k + 12;
  }
}
static void damaged_copies(int copies) {
  int files = 0, whole = 0;
  as(1);
  for (int i = 0; i < PNG_CASES + JPEG_FILES; i++) {
    const int png = i < PNG_CASES;
    uint8_t *f, *p;
    const size_t n = png ? png_gen_case(i, &f) : jpeg_gen_case(i - PNG_CASES, &f);
    for (int c = 0; c < copies; c++) {
      size_t k = n;
      loaded l;
      p = malloc(n + 16), memcpy(p, f, n);
      damage(p, &k);
      if (png && vec_next() % 8) png_sums(p, k);
      if (png) load_png(p, k, &l);
      else load_jpeg(p, k, c & 1, c % 3, &l);
      files++, whole += l.done;
      free(l.pixels), free(p);
    }
    free(f);
  }
  printf("damaged copies, by the native ones: %d files, %d read whole\n", files, whole);
}

static void run(void) {
  const char *seed = getenv("PICTURES_SEED"), *copies = getenv("PICTURES_DAMAGED");
  if (seed) vec_rng += strtoull(seed, NULL, 0) * 0xbf58476d1ce4e5b9ull;
  begin();
  if (g_pictures) {
    pictures();
    return;
  }
  png_files();
  jpeg_files();
  png_writer();
  if (copies) damaged_copies(atoi(copies));
}
int main(int argc, char **argv) {
  g_pictures = argc > 3 ? argc - 3 : 0, g_picture = argv + 3;
  return start(argc, argv, run);
}
