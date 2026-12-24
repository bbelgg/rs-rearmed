// What the games' own picture loaders (Scaleform's PNGInput and JPEGInput) make of the made-up files of png_cases.h and
// jpeg_cases.h, with the game's own libpng 1.5.13 and libjpeg 8d, and with the libraries that stand in for them on
// Linux, libpng 1.6 and libjpeg-turbo: where the two have to agree to the last bit, and where not. The includer runs
// the loaders (linux/test/libraries_test.c the Mac game's, win-x86/test/pictures_compare.c Learn & Play's).
#ifndef RS_GAME_PICTURE_LOADERS_H
#define RS_GAME_PICTURE_LOADERS_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  uint8_t *p;
  size_t n;
  int damaged;  // JPEG: jpeg_gen_damaged
} picture_file;
// One from anywhere
static int picture_file_of(const char *path, picture_file *f) {  // 1 a PNG, 2 a JPEG, 0 neither
  FILE *in = fopen(path, "rb");
  *f = (picture_file){NULL, 0, 0};
  if (!in) return perror(path), 0;
  if (!fseek(in, 0, SEEK_END)) f->n = (size_t)ftell(in), rewind(in);
  f->p = malloc(f->n + 1);
  f->n = fread(f->p, 1, f->n, in);
  fclose(in);
  return f->n > 8 && !memcmp(f->p, "\x89PNG", 4) ? 1 : f->n > 8 && f->p[0] == 0xff && f->p[1] == 0xd8 ? 2 : 0;
}

typedef struct {
  int opened;  // the header was read
  int w, h, rowbytes;
  int done;           // all of it was
  int warnings;       // JPEG: damage the library read past
  uint32_t crc;       // of the pixels
  char message[128];  // the error's, as the game keeps it
  uint8_t *pixels;
  size_t n;
} loaded;

static int most_apart(const loaded *a, const loaded *b) {
  int most = 0;
  for (size_t i = 0; a->n == b->n && i < a->n; i++) {
    int d = abs(a->pixels[i] - b->pixels[i]);
    if (d > most) most = d;
  }
  return most;
}
static int same_shape(const loaded *g, const loaded *o) {
  return g->opened == o->opened && g->w == o->w && g->h == o->h && g->rowbytes == o->rowbytes;
}

// PNG: what the game's own reads, libpng 1.6 reads too, with the same pixels; but where 16 bits a colour are cut to 8
// with a gamma, a value may come out one apart. A damaged file is refused in 1.6's words. One whose last part alone
// is damaged, of which nothing is missing, 1.6 reads where 1.5 refuses it. NULL, or what is wrong.
static const char *png_loads_differ(const picture_file *f, const loaded *g, const loaded *o) {
  const int deep = f->n > 24 && f->p[24] == 16;
  if (!same_shape(g, o)) return "another shape";
  if (g->done && !o->done) return "not read whole";
  if (g->done && most_apart(g, o) > deep) return "other pixels";
  if (!g->message[0] != !o->message[0] && !o->done) return "an error alone";
  return NULL;
}

// JPEG: every number of its colours' own, the coefficients, is the same (libraries_test.c compares them). So are the
// pixels where every colour is stored at the full resolution; where not, libjpeg 8 makes the colours between with a
// larger transform and libjpeg-turbo with the filter libjpeg 6 had, so there the brightness has to be the same: GL
// and OL, the same file in its own colours, brightness first. Of a damaged file only the shape and the outcome are
// compared, and two kinds have another outcome (jpeg_read_by_one): one with a quantization table cut short is refused
// by libjpeg-turbo alone, as libjpeg 8 takes a table of fewer than 64 numbers, a part of its own extension of JPEG
// (blocks of other sizes) that it alone reads; one without its Huffman tables is refused by libjpeg 8 alone, as
// libjpeg-turbo has the standard's for a file that names none, as a frame of motion JPEG does.
static int jpeg_full_colour(const picture_file *f) {  // by its frame header
  const uint8_t *p = f->p;
  for (size_t i = 2; i + 9 < f->n && p[i] == 0xff;) {
    int m = p[i + 1];
    if (m >= 0xc0 && m <= 0xcf && m != 0xc4 && m != 0xc8 && m != 0xcc) {
      for (int k = 0; k < p[i + 9] && i + 11 + 3 * (size_t)k < f->n; k++)
        if (p[i + 11 + 3 * (size_t)k] != p[i + 11]) return 0;
      return 1;
    }
    i += 2 + ((size_t)p[i + 2] << 8 | p[i + 3]);
  }
  return 0;
}
static int jpeg_undamaged(const picture_file *f, const loaded *g, const loaded *o) {
  return !f->damaged && g->done && o->done && !g->warnings && !o->warnings;
}
static int jpeg_read_by_one(const picture_file *f, const loaded *g, const loaded *o) {
  return f->damaged && ((!o->done && strstr(o->message, "Bogus marker length")) ||
                        (!g->done && strstr(g->message, "Huffman table 0x")));
}
static const char *jpeg_loads_differ(const picture_file *f, const loaded *g, const loaded *o, const loaded *gl,
                                     const loaded *ol) {
  if (jpeg_read_by_one(f, g, o)) return NULL;
  if (!same_shape(g, o)) return "another shape";
  if (g->done != o->done || !g->message[0] != !o->message[0]) return "another outcome";
  if (!jpeg_undamaged(f, g, o)) return NULL;
  if (jpeg_full_colour(f) && g->crc != o->crc) return "other pixels";
  if (!same_shape(gl, ol) || gl->n != ol->n) return "another shape in its own colours";
  const size_t step = ol->w ? (size_t)(ol->rowbytes / ol->w) : 1;
  for (size_t k = 0; k < ol->n; k += step)
    if (gl->pixels[k] != ol->pixels[k]) return "another brightness";
  return NULL;
}

#endif
