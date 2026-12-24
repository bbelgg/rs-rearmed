// The Vorbis decoder both games share (shims/game/src/ak_vorbis.c) by itself.
//
//   vorbis_test made-up            sounds made up on the spot, with tables and books of the test's own: what comes out has
//                                  the same sum on every processor
//   vorbis_test damage N [SEED]    N of them damaged, for a build with the sanitizers: nothing outside a buffer
//   vorbis_test hash IMAGE FILE... the game's own sounds (.wem) decoded with the tables of its image: a sum each
//   vorbis_test compare IMAGE FILE... the same, and by the game's own decoder, its x86-64 code called where it is in the
//                                  image: every sample has to be the same (x86-64 alone). With places moved to at random.
// linux/vorbis_test.py takes the sounds out of the game's archives and runs the last two. IMAGE: the Mac game's.
#define _GNU_SOURCE
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#include "rc_target_names.h"
#include "rs_vorbis.h"

#define U16(p) ((uint32_t)((const uint8_t *)(p))[0] | (uint32_t)((const uint8_t *)(p))[1] << 8)
#define U32(p) (U16(p) | U16((const uint8_t *)(p) + 2) << 16)

static uint64_t sum(uint64_t h, const void *p, size_t n) {
  for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 0x100000001b3ull;
  return h;
}
#define SUM0 0xcbf29ce484222325ull
static uint32_t seed_ = 1;
static uint32_t any(uint32_t below) {
  seed_ ^= seed_ << 13, seed_ ^= seed_ >> 17, seed_ ^= seed_ << 5;
  return below ? seed_ % below : seed_;
}
static void state(rsv_state *d, int channels, int long_bits, uint16_t begin, uint16_t end) {
  *d = (rsv_state){channels, -1, -1, 0, 0, begin, end, {0}, {0}};
  for (int c = 0; c < channels; c++) {
    d->work[c] = calloc((size_t)1 << (long_bits - 1), sizeof(float));
    d->right[c] = calloc((size_t)1 << (long_bits - 2), sizeof(float));
  }
}
static void state_free(rsv_state *d) {
  for (int c = 0; c < RSV_CHANNELS; c++) free(d->work[c]), free(d->right[c]);
}

// --- made up ---
static float t_sincos0[1026], t_sincos1[1024], t_window[3968], t_floor[256];
static void tables(void) {
  const double half = acos(-1) / 2;
  for (int i = 0; i <= 512; i++) t_sincos0[2 * i] = (float)sin(half * i / 1024), t_sincos0[2 * i + 1] = (float)cos(half * i / 1024);
  for (int i = 0; i < 512; i++) t_sincos1[2 * i] = (float)sin(half * (i + .5) / 1024), t_sincos1[2 * i + 1] = (float)cos(half * (i + .5) / 1024);
  for (int n = 128; n <= 2048; n *= 2)
    for (int i = 0; i < n; i++) {
      double s = sin((i + .5) / n * half);
      t_window[n - 128 + i] = (float)sin(half * s * s);
    }
  for (int i = 0; i < 256; i++) t_floor[i] = (float)(65536 * pow(10, (i - 255) * 7. / 255));
}
typedef struct {
  uint8_t b[4096];
  size_t at;
} writer;
static void put(writer *w, uint32_t v, int n) {
  for (; n > 0; n--, v >>= 1, w->at++)
    if (w->at < sizeof w->b * 8 && (v & 1)) w->b[w->at >> 3] |= (uint8_t)(1 << (w->at & 7));
}
static uint32_t real(int32_t mant, int point) {  // a number of a book: mant * 2^point
  return (mant < 0 ? 0x80000000u : 0) | (uint32_t)(point + 788) << 21 | (uint32_t)abs(mant);
}
enum { BOOKS = 12 };
static writer t_book[BOOKS];
static void book_make(int k) {
  writer *w = &t_book[k];
  static const struct { int dim, entries, columns, bits; } of[BOOKS] = {
      {1, 16, 0, 0}, {1, 64, 0, 0}, {1, 256, 0, 0}, {2, 16, 0, 0}, {4, 256, 0, 0}, {1, 9, 9, 4},
      {2, 25, 5, 3}, {2, 81, 9, 4}, {4, 81, 3, 2}, {4, 625, 5, 3}, {2, 169, 13, 5}, {8, 256, 2, 9}};
  int dim = of[k].dim, n = of[k].entries, longest = 1;
  while (1 << longest < n) longest++;
  put(w, (uint32_t)dim, 4);
  put(w, (uint32_t)n, 14);
  int uneven = k % 3 == 1;
  put(w, 0, 1);
  put(w, 4, 3);
  put(w, uneven, 1);
  // a full tree: some codes a bit shorter than the longest, or 1, 2, 3 ... bits for the first and the rest under them
  int shorter = (1 << longest) - n;
  for (int i = 0; i < n; i++) {
    if (uneven) put(w, 1, 1);
    put(w, (uint32_t)(longest - (i < shorter) - 1), 4);
  }
  put(w, of[k].columns > 0, 1);
  if (of[k].columns) {
    put(w, real(-(of[k].columns / 2), k % 2 ? 0 : 2), 32);
    put(w, real(1, k % 2 ? 0 : 2), 32);
    put(w, (uint32_t)of[k].bits - 1, 4);
    put(w, 0, 1);
    for (int i = 0; i < of[k].columns; i++) put(w, (uint32_t)i, of[k].bits);
  }
}
static const uint8_t *book_of(unsigned id, size_t *size) {
  if (id >= BOOKS) return NULL;
  *size = sizeof t_book[id].b;
  return t_book[id].b;
}
typedef struct {
  int channels, short_bits, long_bits;
  writer setup;
  uint8_t *data;  // packets, each with its length before it
  uint32_t size, max;
} sound;
static void sound_make(sound *s, int channels, int short_bits, int long_bits, int packets) {
  writer *w = &s->setup;
  memset(s, 0, sizeof *s);
  s->channels = channels, s->short_bits = short_bits, s->long_bits = long_bits;
  put(w, BOOKS - 1, 8);
  for (int i = 0; i < BOOKS; i++) put(w, (uint32_t)i, 10);
  put(w, 1, 6);  // two floors, one a block size
  for (int f = 0; f < 2; f++) {
    int range = (f ? long_bits : short_bits) - 1;
    put(w, 3, 5);
    for (int i = 0; i < 3; i++) put(w, (uint32_t)i, 4);
    for (int i = 0; i < 3; i++) {
      put(w, (uint32_t)i, 3);  // 1, 2, 3 posts
      put(w, (uint32_t)i, 2);
      if (i) put(w, 3, 8);
      for (int k = 0; k < 1 << i; k++) put(w, k ? (uint32_t)(k % 3 + 1) : 0, 8);
    }
    put(w, any(4), 2);
    put(w, (uint32_t)range, 4);
    for (int i = 1; i <= 6; i++) put(w, (uint32_t)((1 << range) * (i * 5 % 7) / 7 + 1), range);
  }
  put(w, 1, 6);  // two residues
  for (int r = 0; r < 2; r++) {
    put(w, channels == 2 && r ? 2 : 1, 2);
    put(w, r ? 0 : 4, 24);
    put(w, 1u << 20, 24);
    put(w, r ? 31 : 15, 24);
    put(w, 3, 6);  // four classes, four a word
    put(w, 4, 8);
    for (int i = 0; i < 4; i++) {
      put(w, i ? (1u << i) - 1 : 0, 3);
      put(w, i == 3, 1);
      if (i == 3) put(w, 1, 5);
    }
    static const uint8_t with[7] = {5, 7, 6, 11, 9, 8, 10};
    for (int i = 0, k = 0; i < 4; i++)
      for (int j = 0; j < (i == 3 ? 4 : i); j++) put(w, with[(k++ + r) % 7], 8);
  }
  put(w, 1, 6);  // two mappings
  for (int m = 0; m < 2; m++) {
    put(w, 0, 1);
    put(w, channels > 1, 1);
    if (channels > 1) {
      int width = 0;
      while ((channels - 1) >> width) width++;
      put(w, 0, 8);
      put(w, 0, width);
      put(w, 1, width);
    }
    put(w, 0, 2);
    put(w, 0, 8);
    put(w, (uint32_t)m, 8);
    put(w, (uint32_t)m, 8);
  }
  put(w, 1, 6);  // two modes
  for (int m = 0; m < 2; m++) put(w, (uint32_t)m, 1), put(w, (uint32_t)m, 8);
  s->data = malloc((size_t)packets * 1002);
  for (int i = 0; i < packets; i++) {
    uint32_t n = 40 + any(960);
    s->data[s->size] = (uint8_t)n, s->data[s->size + 1] = (uint8_t)(n >> 8);
    for (uint32_t k = 0; k < n; k++) s->data[s->size + 2 + k] = (uint8_t)any(256);
    s->data[s->size + 2] |= 2;  // (a floor for the first channel)
    s->size += 2 + n;
    if (n > s->max) s->max = n;
  }
}
// All of a sound's frames, asked for in pieces: how many, and their sum
static uint64_t play(const rsv_setup *setup, const sound *s, uint64_t *h) {
  rsv_state d;
  rsv_result r = {0};
  int16_t out[1024 * RSV_CHANNELS];
  uint64_t frames = 0;
  uint32_t at = 0;
  state(&d, s->channels, s->long_bits, 100, 77);
  for (int stuck = 0; stuck < 3;) {
    uint32_t win = s->size - at, want = 1 + any(1024);
    if (win > 8192) win = 8192;
    uint8_t *in = malloc(win ? win : 1);  // (no byte more than it says: the sanitizer's to see)
    memcpy(in, s->data + at, win);
    rsv_decode(setup, &d, &r, s->max, in, win, at + win == s->size, out, want);
    free(in);
    *h = sum(*h, out, r.returned * (size_t)s->channels * 2);
    frames += r.returned;
    if (r.code == RSV_FAIL || r.code == RSV_NO_MORE) break;
    at += r.consumed;
    stuck = r.returned || r.consumed ? 0 : stuck + 1;
  }
  state_free(&d);
  return frames;
}
static int made_up(int damage) {
  static const uint8_t blocks[4][2] = {{8, 11}, {9, 10}, {10, 10}, {9, 12}};
  const rsv_tables t = {t_sincos0, t_sincos1, t_window, t_floor, book_of};
  uint64_t h = SUM0, frames = 0;
  int refused = 0, n = damage ? damage : 12;
  for (int i = 0; i < n; i++) {
    sound s;
    sound_make(&s, 1 + (i % 3 == 2 ? 5 : i % 3), blocks[i % 4][0], blocks[i % 4][1], damage ? 12 : 60);
    size_t bytes = (s.setup.at + 7) / 8;
    if (damage) {
      for (int k = any(4); k >= 0; k--) {
        if (any(2)) s.setup.b[any((uint32_t)bytes)] ^= (uint8_t)(1 << any(8));
        if (any(2)) s.data[any(s.size)] = (uint8_t)any(256);
      }
      if (!any(8)) bytes = any((uint32_t)bytes) + 1;
    }
    uint8_t *packet = malloc(bytes);
    memcpy(packet, s.setup.b, bytes);
    rsv_setup *setup = rsv_setup_new(&t, packet, bytes, s.channels, s.short_bits, s.long_bits);
    free(packet);
    if (setup) frames += play(setup, &s, &h);
    refused += !setup;
    rsv_setup_free(setup);
    free(s.data);
  }
  printf("made-up sounds: %d, %d refused, %llu frames, sum %016llx\n", n, refused, (unsigned long long)frames, (unsigned long long)h);
  return !damage && refused;
}

// --- the game's ---
typedef struct {
  uint8_t *file;
  const uint8_t *data;
  uint32_t size, mask, total, seek, start, max, end, memory, key;
  int channels, short_bits, long_bits;
} wem;
static int wem_open(wem *w, const char *path) {
  FILE *f = fopen(path, "rb");
  memset(w, 0, sizeof *w);
  if (!f) return 0;
  fseek(f, 0, SEEK_END);
  size_t size = (size_t)ftell(f), at = 12;
  rewind(f);
  w->file = calloc(1, size + 64);
  size = fread(w->file, 1, size, f);
  fclose(f);
  const uint8_t *fmt = NULL;
  for (uint32_t n; at + 8 <= size && !w->data; at += 8 + (size_t)n + (n & 1)) {
    const uint8_t *p = w->file + at;
    n = U32(p + 4);
    if (!memcmp(p, "fmt ", 4) && n >= 66 && at + 74 <= size) fmt = p + 8;
    if (!memcmp(p, "data", 4)) w->data = p + 8, w->size = n < size - at - 8 ? n : (uint32_t)(size - at - 8);
  }
  if (!fmt || !w->data || U16(fmt) != 0xffff) return 0;
  w->channels = (int)U16(fmt + 2), w->mask = U32(fmt + 20), w->total = U32(fmt + 24);
  w->seek = U32(fmt + 40), w->start = U32(fmt + 44), w->max = U16(fmt + 48), w->end = U16(fmt + 50);
  w->memory = U32(fmt + 56), w->key = U32(fmt + 60), w->short_bits = fmt[64], w->long_bits = fmt[65];
  return w->start < w->size && w->seek + 2 < w->size && w->seek + 2 + U16(w->data + w->seek) <= w->size;
}
// The Mac image's segments at their own addresses
static void image(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f) perror(path), exit(2);
  fseek(f, 0, SEEK_END);
  size_t size = (size_t)ftell(f), at;
  uint8_t *d = malloc(size);
  rewind(f);
  if (fread(d, 1, size, f) != size) exit(2);
  fclose(f);
  uint64_t lo = ~0ull, hi = 0;
  for (int pass = 0; pass < 2; pass++) {  // how far it goes, then what is where
    at = 32;
    for (uint32_t i = 0; i < U32(d + 16); i++, at += U32(d + at + 4)) {
      uint64_t q[4];
      if (U32(d + at) != 0x19) continue;
      memcpy(q, d + at + 24, sizeof q);  // address, size, place in the file, size there
      if (!q[0] || !q[3] || !memcmp(d + at + 8, "__LINKEDIT", 10)) continue;
      if (pass) memcpy((void *)q[0], d + q[2], q[3]);
      if (q[0] < lo) lo = q[0];
      if (q[0] + q[1] > hi) hi = q[0] + q[1];
    }
    if (!pass && mmap((void *)lo, hi - lo, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
                      -1, 0) != (void *)lo)
      perror("the image's place"), exit(2);
  }
  free(d);
}
static const uint8_t *image_book(unsigned id, size_t *size) {
  if (id >= RC_OFF_ak_vorbis_codebook_count) return NULL;
  *size = 874;
  return ((const uint8_t *const *)RC_ADDR_ak_vorbis_codebooks)[id];
}
static rsv_tables image_tables(void) {
  return (rsv_tables){(const float *)RC_ADDR_vorbis_sincos0, (const float *)RC_ADDR_vorbis_sincos1,
                      (const float *)RC_ADDR_vorbis_windows, (const float *)RC_ADDR_vorbis_floor_steps, image_book};
}
static int hashes(int n, char **file) {
  const rsv_tables t = image_tables();
  int bad = 0;
  for (int i = 0; i < n; i++) {
    wem w;
    if (!wem_open(&w, file[i])) {
      printf("%s: no Vorbis sound\n", file[i]);
      free(w.file);
      continue;
    }
    rsv_setup *setup = rsv_setup_new(&t, w.data + w.seek + 2, U16(w.data + w.seek), w.channels, w.short_bits, w.long_bits);
    uint64_t h = SUM0, frames = 0;
    if (setup) {
      sound s = {.channels = w.channels, .long_bits = w.long_bits, .data = w.file + (w.data - w.file) + w.start,
                 .size = w.size - w.start, .max = w.max};
      seed_ = 1;
      frames = play(setup, &s, &h);
    }
    printf("%s: %s%llu frames, sum %016llx\n", file[i], setup ? "" : "refused, ", (unsigned long long)frames, (unsigned long long)h);
    bad += !setup;
    rsv_setup_free(setup);
    free(w.file);
  }
  return bad > 0;
}

#ifdef __x86_64__
// Its own decoder, with this process's memory and C library under it
static void *own_malloc(int pool, size_t n) { return (void)pool, aligned_alloc(16, (n + 63) & ~(size_t)15); }
static int own_free(int pool, void *p) { return (void)pool, free(p), 1; }
static void own_bzero(void *p, size_t n) { memset(p, 0, n); }
static void own_fail(void) { fprintf(stderr, "the game's stack check\n"), abort(); }
static void lead(uint64_t from, const void *to) {
  uint8_t code[12] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};  // mov rax, to; jmp rax
  memcpy(code + 2, &to, 8);
  memcpy((void *)from, code, sizeof code);
}
#define RSV_PTR uint64_t
#define RSV_AT(p) ((void *)(uintptr_t)(p))
#include "rs_vorbis_game.h"  // (rsv_game_find: vorbis_release's, which this has the game's own do)
static void rsv_game_tables(rsv_tables *t) { *t = image_tables(); }
static double cpu(void) {
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
static int compare(int n, char **file) {
  static uint64_t guard = 0x5ca1ab1e, *to_guard = &guard;
  static rsv_game_codebooks books;
  static int16_t a[1024 * RSV_CHANNELS + 8], b[1024 * RSV_CHANNELS + 8];
  uint64_t frames = 0, samples = 0;
  int files = 0, bad = 0;
  double own = 0, native = 0;
  lead(0x100a7f3e0, own_malloc), lead(RC_ADDR_ak_free, own_free), lead(0x1013e5cd6, own_bzero);
  lead(0x1013e5f70, memcpy), lead(0x1013e5d1e, own_fail);
  *(uint64_t **)0x1017e7fa0 = to_guard;  // ___stack_chk_guard's place
  for (int i = 0; i < n; i++) {
    wem w;
    rsv_game_state g = {0}, h = {0};  // the game's own, the native one's
    if (!wem_open(&w, file[i])) {
      free(w.file);
      continue;
    }
    const uint8_t *p0 = w.data + w.seek + 2;
    int32_t info[32] = {1 << w.short_bits, 1 << w.long_bits};  // (a codec_setup_info, vorbis_info_init's part)
    rsv_game_bits packet = {0, (uint64_t)(uintptr_t)p0, (int32_t)U16(p0 - 2)};
    h.dsp.codebook = (uint64_t)(uintptr_t)info;
    int s = rsv_game_setup(h.dsp.codebook, w.channels, (uint64_t)(uintptr_t)&packet);
    g.mask = w.mask, g.memory[1] = w.memory, g.key = w.key;
    g.short_bits = (uint8_t)w.short_bits, g.long_bits = (uint8_t)w.long_bits;
    struct {
      const uint8_t *data;
      int32_t size;
      uint8_t last;
    } in = {p0, (int32_t)U16(p0 - 2), 0};
    // Decodebook, then vorbis_dsp_init and vorbis_dsp_restart, as the engine's two sources call them
    uint64_t *codebook = ((uint64_t * (*)(void *, void *, void *, void *))0x100b2b1a0)(&books, &g, NULL, &in);
    if (!codebook || !s) {
      printf("%s: %s\n", file[i], !codebook && !s ? "refused by both" : s ? "refused by the game's own" : "refused by the native one");
      bad += !codebook != !s;
      rsv_keep(h.dsp.codebook, NULL), free(w.file);
      continue;
    }
    void (*restart)(void *, uint16_t, uint16_t) = (void (*)(void *, uint16_t, uint16_t))0x100b2ef90;
    g.dsp.codebook = *codebook;
    ((int (*)(void *, int))0x100b2efc0)(&g.dsp, w.channels);
    restart(&g.dsp, 0, (uint16_t)w.end);
    rsv_state d;
    state(&d, w.channels, w.long_bits, 0, (uint16_t)w.end);
    h.dsp.channels = w.channels;
    rsv_game_out(&h, &d);
    for (int c = 0; c < w.channels; c++)
      h.dsp.work[c] = (uint64_t)(uintptr_t)d.work[c], h.dsp.right[c] = (uint64_t)(uintptr_t)d.right[c];
    const uint8_t *start = w.data + w.start, *p = start, *end = w.data + w.size;
    static uint32_t place[1 << 16];
    uint32_t places = 0;
    for (const uint8_t *q = start; q + 2 < end && places < 1 << 16; q += 2 + U16(q)) place[places++] = (uint32_t)(q - start);
    uint64_t f = 0, wrong = 0;
    for (int moves = 0;;) {
      uint32_t want = any(2) ? 1024 : 1 + any(1024), win = (uint32_t)(end - p);
      if (win > 32768) win = 32768;
      g.frames = h.frames = want, g.size = h.size = win, g.last = h.last = p + win == end;
      double t0 = cpu();
      ((void (*)(void *, uint16_t, const uint8_t *, int16_t *))RC_ADDR_vorbis_decode)(&g, (uint16_t)w.max, p, a);
      double t1 = cpu();
      rsv_game_decode(&h, w.max, p, b);
      native += cpu() - t1, own += t1 - t0;
      const rsv_result r = h.result;
      if (memcmp(&r, &g.result, sizeof r) || h.dsp.out_begin != g.dsp.out_begin || h.dsp.out_end != g.dsp.out_end ||
          h.dsp.W != g.dsp.W) {
        printf("%s: at frame %llu: %u frames, code %x, status %u, %u bytes; the game's %u, %x, %u, %u\n", file[i],
               (unsigned long long)f, r.returned, r.code, r.status, r.consumed, g.result.returned, g.result.code,
               g.result.status, g.result.consumed);
        wrong = 1;
        break;
      }
      for (size_t k = 0; k < r.returned * (size_t)w.channels; k++) wrong += a[k] != b[k];
      f += r.returned, p += r.consumed;
      int over = r.code == RSV_NO_MORE || r.code == RSV_FAIL || (!r.returned && !r.consumed);
      if (!over && any(200)) continue;
      if (moves++ >= 40 || !places) {
        if (over) break;
        continue;
      }
      uint16_t skip = (uint16_t)any(any(2) ? 6000 : 300), cut = (uint16_t)any(1500);  // a move, as to a song's place
      p = start + place[any(places)];
      restart(&g.dsp, skip, cut);
      g.result.status = h.result.status = 0;
      h.dsp.out_begin = h.dsp.out_end = -1, h.dsp.skip_begin = skip, h.dsp.skip_end = cut;
    }
    if (wrong) printf("%s: %llu samples of %llu frames are not the game's\n", file[i], (unsigned long long)wrong, (unsigned long long)f);
    frames += f, samples += wrong, files++, bad += wrong > 0;
    ((void (*)(void *))0x100b2f100)(&g.dsp);
    ((void (*)(void *, void *))RC_ADDR_vorbis_release)(&books, &g);
    state_free(&d), rsv_keep(h.dsp.codebook, NULL), free(w.file);
  }
  printf("Vorbis: %d sounds, %d not the game's own; %llu frames, %llu samples different; a second of the game's sound "
         "(48,000 frames) in %.2f ms, the game's own code %.2f ms\n",
         files, bad, (unsigned long long)frames, (unsigned long long)samples, native / (double)(frames ? frames : 1) * 48e6,
         own / (double)(frames ? frames : 1) * 48e6);
  return bad > 0;
}
#endif

int main(int argc, char **argv) {
  if (argc >= 2 && (!strcmp(argv[1], "made-up") || (argc >= 3 && !strcmp(argv[1], "damage")))) {
    int damage = argv[1][0] == 'd' ? atoi(argv[2]) : 0;
    if (damage && argc > 3) seed_ = (uint32_t)atoi(argv[3]) * 2654435761u | 1;
    tables();
    for (int i = 0; i < BOOKS; i++) book_make(i);
    return made_up(damage);
  }
  if (argc >= 4 && !strcmp(argv[1], "hash")) return image(argv[2]), hashes(argc - 3, argv + 3);
#ifdef __x86_64__
  if (argc >= 4 && !strcmp(argv[1], "compare")) return image(argv[2]), compare(argc - 3, argv + 3);
#endif
  fprintf(stderr, "usage: vorbis_test made-up | damage N [SEED] | hash IMAGE FILE... | compare IMAGE FILE...\n");
  return 2;
}
