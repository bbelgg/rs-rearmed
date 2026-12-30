// The native note detection and loops (overrides/src/loops_glue.c) against the game's own code: busy_test.h says how.
// vForce's vcosf and vpowf are the test's own here, the same sums on both processors; the host's are vector_test.c's.
#include <sys/mman.h>

#include "busy_test.h"

void RC_FN(dsp_fft)(rc_ctx *c);
void RC_FN(dsp_spectrum)(rc_ctx *c);
void RC_FN(note_repeats)(rc_ctx *c);
void RC_FN(note_levels)(rc_ctx *c);
void RC_FN(crowd_sort)(rc_ctx *c);
void RC_FN(mesh_stream_of)(rc_ctx *c);
void RC_FN(numbered_find)(rc_ctx *c);
void RC_FN(numbered_or_made)(rc_ctx *c);
void RC_FN(sphere_followed)(rc_ctx *c);
void RC_FN(steam_request_of)(rc_ctx *c);
#if defined(__aarch64__)
#include "dsp_glue.c"  // the window's, which a spectrum calls: the game's own on x86-64
#endif

#define P(x) ((uint64_t)(uintptr_t)(x))
#define ARGS(...) (uint64_t[]){__VA_ARGS__}, (int)(sizeof((uint64_t[]){__VA_ARGS__}) / 8), NULL, 0, out
#define AT(p, off, T) (*(T *)((uint8_t *)(p) + (off)))
static uint64_t out[4];

// A sample; one in `odd` is no number, too large, tiny or a zero
static float some(int odd) {
  static const uint32_t those[] = {0x7fc00001, 0xffc12345, 0x7f800000, 0xff800000, 0x7f800001, 0xff812345,
                                   0,          0x80000000, 1,          0x80000001, 0x7f7fffff, 0x7effffff};
  union { uint32_t u; float f; } v;
  if (odd && !busy_timing && !busy_rnd((uint64_t)odd)) return v.u = those[busy_rnd(12)], v.f;
  // (one busy_rnd a statement, here and below: which of two in one comes first is the compiler's choice)
  const float a = (float)busy_rnd(1 << 24) / (1 << 23) - 1;
  return busy_rnd(8) ? a : a * 100.0f;
}
static void fill(float *p, int n, int odd) {
  for (int k = 0; k < n; k++) p[k] = some(odd);
}

// --- the transform and a spectrum
#define MOST 65536
static int32_t *places[16];
static void *work_first = places;  // the transform's work: its first word leads to the tables of the turned places
static void places_make(void) {
  for (int b = 1; b <= 16; b++) {
    places[b - 1] = malloc(sizeof(int32_t) << b);
    for (int k = 0; k < 1 << b; k++) {
      int t = 0;
      for (int j = 0; j < b; j++) t |= (k >> j & 1) << (b - 1 - j);
      places[b - 1][k] = t;
    }
  }
}
static void transforms(void) {
  static float in[2][MOST], y[2][MOST], z[2][MOST] __attribute__((aligned(16)));
  for (int t = 0; t < 700; t++) {
    const int bits = t < 64 ? t / 4 + 1 : 1 + (int)busy_rnd(12), n = 1 << bits, odd = t % 3 ? 0 : 4 * n;
    const uint64_t back = busy_rnd(2), im = busy_rnd(2);
    fill(in[0], n, odd), fill(in[1], n, odd);
    if (!busy_rnd(8)) for (int k = 0; k < n; k++) in[0][k] *= 0x1p126f;  // sums too large
    busy_game(RC_ADDR(dsp_fft), ARGS(P(&work_first), (uint64_t)n, back, P(in[0]), im ? P(in[1]) : 0, P(y[0]), P(y[1])));
    busy_answer(y[0], (size_t)n * 4), busy_answer(y[1], (size_t)n * 4);
    busy_native(RC_FN(dsp_fft), ARGS(P(&work_first), (uint64_t)n, back, P(in[0]), im ? P(in[1]) : 0, P(z[0]), P(z[1])));
    BUSY_CHECK(!memcmp(y[0], z[0], (size_t)n * 4) && !memcmp(y[1], z[1], (size_t)n * 4), "transform %d of %d", t, n);
  }
}
typedef float f4 __attribute__((vector_size(16)));
typedef uint32_t w4 __attribute__((vector_size(16)));
static f4 a_cosine(f4 x) {
  f4 r;
  for (int k = 0; k < 4; k++) {
    const float turn = x[k] * 0.15915494f, t = turn - (float)(int)turn;
    r[k] = 1.0f - 8.0f * t * (1.0f - t);
  }
  return r;
}
static f4 a_power(f4 x, f4 y) {  // (as whole numbers: a NaN gives the same on both; a 0 gives -0)
  const w4 of = (w4)y ^ (w4){0x3eaaaaab, 0x3eaaaaab, 0x3eaaaaab, 0x3eaaaaab};
  w4 r = (((w4)x >> 2) + 0x2fa00000u) ^ of;
  for (int k = 0; k < 4; k++)
    if (x[k] == 0) r[k] = 0x80000000u;
  return (f4)r;
}
typedef struct { void *own; float *at; int32_t n, more; } block;
typedef struct {
  _Alignas(16) uint8_t self[0x140];
  float sound[4096], re[4096], im[4096], half[4096], out[4096 + 8];
  block to;
} spectra;
static void spectra_at(spectra *s) {
  AT(s->self, RC_OFF(dsp_sound), float *) = s->sound, AT(s->self, RC_OFF(dsp_re) + 8, float *) = s->re;
  AT(s->self, RC_OFF(dsp_im) + 8, float *) = s->im, AT(s->self, RC_OFF(dsp_half), float *) = s->half;
  AT(s->self, RC_OFF(dsp_fft_work), void *) = &work_first;
  s->to = (block){NULL, s->out, 0, 0};
}
#if defined(__x86_64__)
// In the place of dsp_forward, which takes memory of the game's allocator: a jump to this one
static int forwards;
static void forward(uint8_t *self, const block *sound, const void *none, block *re, block *im) {
  forwards += (const uint8_t *)sound == self + RC_OFF(dsp_sound) - 8 && !none;
  for (int k = 0; k < sound->n; k++) re->at[k] = sound->at[k] * 3.0f, im->at[k] = sound->at[sound->n - 1 - k];
}
static void forward_put(void) {
  uint8_t *at = (uint8_t *)(uintptr_t)RC_GA(dsp_forward), *page = (uint8_t *)((uintptr_t)at & ~(uintptr_t)4095);
  void (*const to)(uint8_t *, const block *, const void *, block *, block *) = forward;
  if (mprotect(page, 8192, PROT_READ | PROT_WRITE | PROT_EXEC)) perror("mprotect"), exit(2);
  memcpy(at, "\xff\x25\0\0\0\0", 6), memcpy(at + 6, &to, 8);
  if (mprotect(page, 8192, PROT_READ | PROT_EXEC)) perror("mprotect"), exit(2);
}
#endif
static void a_spectrum(void) {
  static spectra x, y, z;
  static float sound[4096] __attribute__((aligned(16)));
  AT(RC_GA(la_vcosf), 0, void *) = (void *)a_cosine;
  AT(RC_GA(la_vpowf), 0, void *) = (void *)a_power;
#if defined(__x86_64__)
  forward_put();
#endif
  for (int t = 0; t < 600; t++) {
    const int n = 8 << busy_rnd(10), odd = t % 4 ? 0 : 8 * n;
    const uint64_t rooted = busy_rnd(4) != 0;
    memset(&x, 0, sizeof x);
    AT(x.self, 0, int32_t) = n;
    AT(x.self, RC_OFF(dsp_lags), int32_t) = busy_rnd(5) ? (int)busy_rnd((uint64_t)n / 2 + 1) : -1;
    AT(x.self, RC_OFF(dsp_re_count), int32_t) = (int)busy_rnd((uint64_t)n + 1);
    fill(sound, n, odd), fill(x.re, n, odd), fill(x.im, n, odd), fill(x.half, n, 0), fill(x.out, n, 0);
    if (odd) {  // two NaNs in one sum
      const int k = (int)busy_rnd((uint64_t)n);
      const uint32_t two[2] = {0x7fc00123, 0xffc00456};
      memcpy(&x.re[k], &two[0], 4), memcpy(&x.im[k], &two[1], 4);
    }
    if (t % 16 == 5) memset(x.re, 0, sizeof x.re), memset(x.im, 0, sizeof x.im);
    const block from = {NULL, sound, busy_rnd(3) ? n : (int)busy_rnd((uint64_t)n + 1), 0};
    y = x, z = x, spectra_at(&y), spectra_at(&z);
    busy_game(RC_ADDR(dsp_spectrum), ARGS(P(y.self), P(&from), 1, P(&y.to), 2, 0, 0, rooted));
    busy_answer(y.sound, sizeof y - offsetof(spectra, sound) - sizeof(block)), busy_answer(&y.to.n, 4);
    busy_native(RC_FN(dsp_spectrum), ARGS(P(z.self), P(&from), 1, P(&z.to), 2, 0, 0, rooted));
    BUSY_CHECK(!memcmp(y.sound, z.sound, sizeof y - offsetof(spectra, sound) - sizeof(block)) && y.to.n == z.to.n,
               "spectrum %d of %d", t, n);
#if defined(__x86_64__)
    if (n >= 256 && from.n == n && t % 4) {  // with places for the transform of the block itself, made by forward
      static spectra g, h;
      static float parts[2][2][4096] __attribute__((aligned(16)));
      memset(parts, 0, sizeof parts);
      for (int j = 0; j < 2; j++) {
        spectra *const s = j ? &h : &g;
        block re = {NULL, parts[j][0], n, 0}, im = {NULL, parts[j][1], n, 0};
        *s = x, spectra_at(s), forwards = 0;
        const uint64_t a[8] = {P(s->self), P(&from), 1, P(&s->to), 2, P(&re), P(&im), rooted};
        if (j) busy_native(RC_FN(dsp_spectrum), a, 8, NULL, 0, out);
        else busy_game(RC_ADDR(dsp_spectrum), a, 8, NULL, 0, out);
        BUSY_CHECK(forwards == 1 && AT(s->self, RC_OFF(dsp_re_now), block *) == &re &&
                       AT(s->self, RC_OFF(dsp_im_now), block *) == &im, "the parts of spectrum %d", t);
      }
      BUSY_CHECK(!memcmp(g.sound, h.sound, sizeof g - offsetof(spectra, sound) - sizeof(block)) && g.to.n == h.to.n &&
                     !memcmp(parts[0], parts[1], sizeof parts[0]), "spectrum %d of %d with its parts", t, n);
    }
#endif
    BUSY_CHECK(AT(z.self, RC_OFF(dsp_sound_count), int32_t) == from.n &&
                   AT(z.self, RC_OFF(dsp_re_now), uint8_t *) == z.self + RC_OFF(dsp_re) &&
                   AT(z.self, RC_OFF(dsp_im_now), uint8_t *) == z.self + RC_OFF(dsp_im), "what spectrum %d keeps", t);
  }
}

// --- the detection's loops
#define BLOCKS 100
#define DETECTOR 0x14c0
static uint8_t blocks[3][BLOCKS + 1][0x7d0] __attribute__((aligned(16)));  // the last: one that isn't in the ring
static uint8_t detector[DETECTOR] __attribute__((aligned(16)));
static void repeated(void) {
  for (int t = 0; t < 3000; t++) {
    const int room = 1 + (int)busy_rnd(BLOCKS), of = (int)busy_rnd(5) ? (int)busy_rnd((uint64_t)room) : BLOCKS;
    const int often = 1 + (int)busy_rnd(20);
    memset(blocks[0], 0, sizeof blocks[0]);
    for (int k = 0; k <= BLOCKS; k++) {
      blocks[0][k][RC_OFF(block_marked)] = busy_rnd((uint64_t)often) ? 0 : (uint8_t)(1 + busy_rnd(255));
      const double when = t % 2 ? (double)busy_rnd(4000) / 1000 : (double)busy_rnd(20) / 20;
      AT(blocks[0][k], RC_OFF(block_time), double) = busy_rnd(50) ? when : (double)some(2);
      AT(blocks[0][k], RC_OFF(block_repeats), int32_t) = (int)busy_rnd(9);
    }
    AT(detector, RC_OFF(detector_step), uint32_t) = busy_rnd(9) ? 256u << busy_rnd(6) : (uint32_t)(1 + busy_rnd(60000));
    AT(detector, RC_OFF(detector_count), int32_t) = busy_rnd(9) ? (int)busy_rnd((uint64_t)room + 1) : -(int)busy_rnd(3);
    AT(detector, RC_OFF(detector_room), int32_t) = room;
    AT(detector, RC_OFF(detector_newest), int32_t) = (int)busy_rnd((uint64_t)room);
    memcpy(blocks[1], blocks[0], sizeof blocks[0]), memcpy(blocks[2], blocks[0], sizeof blocks[0]);
    AT(detector, RC_OFF(detector_blocks), void *) = blocks[1];
    busy_game(RC_ADDR(note_repeats), ARGS(P(detector), P(blocks[1][of])));
    busy_answer(blocks[1][of], sizeof blocks[1][of]);
    AT(detector, RC_OFF(detector_blocks), void *) = blocks[2];
    busy_native(RC_FN(note_repeats), ARGS(P(detector), P(blocks[2][of])));
    BUSY_CHECK(!memcmp(blocks[1][of], blocks[2][of], sizeof blocks[1][of]), "repeats %d", t);
  }
}
typedef struct { float last[128], peak[128], slow[128], highest; } rows;
static void rows_at(rows *r, int n) {
  AT(detector, RC_OFF(detector_last), float *) = r->last, AT(detector, RC_OFF(detector_last) + 8, int32_t) = n;
  AT(detector, RC_OFF(detector_peak), float *) = r->peak, AT(detector, RC_OFF(detector_peak) + 8, int32_t) = n;
  AT(detector, RC_OFF(detector_slow), float *) = r->slow, AT(detector, RC_OFF(detector_highest), float) = r->highest;
}
static void leveled(void) {
  static rows x, y, z;
  for (int t = 0; t < 3000; t++) {
    const int odd = t % 3 ? 0 : 60;
    for (int b = 0; b < 2; b++) {
      const int n = (int)busy_rnd(21), many = busy_rnd(2) ? 128 : 12;
      AT(blocks[0][b], RC_OFF(block_note_count), int32_t) = n;
      for (int k = 0; k < 20; k++) {
        const int note = busy_rnd(20) ? (int)busy_rnd((uint64_t)many) : (int)busy_rnd(900) - 300;
        AT(blocks[0][b], RC_OFF(block_notes) + 8 * k, int32_t) = note;
        AT(blocks[0][b], RC_OFF(block_notes) + 8 * k + 4, float) = some(odd) * 50;
      }
    }
    fill((float *)&x, sizeof x / 4, odd);
    for (int k = 0; k < 20; k++) {  // some levels are what the rows have
      const int note = AT(blocks[0][0], RC_OFF(block_notes) + 8 * k, int32_t);
      const float level = AT(blocks[0][0], RC_OFF(block_notes) + 8 * k + 4, float);
      if (note >= 0 && note < 128 && !busy_rnd(4)) (busy_rnd(2) ? x.last : x.slow)[note] = level;
    }
    AT(detector, RC_OFF(detector_blocks), void *) = blocks[0];
    AT(detector, RC_OFF(detector_newest), int32_t) = (int)busy_rnd(2);
    AT(detector, RC_OFF(detector_loudness), float) = busy_rnd(8) ? -20.0f : busy_rnd(2) ? -55.0f : some(3) * 60;
    AT(detector, RC_OFF(detector_sure), float) = busy_rnd(8) ? 80.0f : busy_rnd(2) ? 50.0f : some(3) * 60;
    const int n = busy_rnd(9) ? 128 : (int)busy_rnd(129) - 3;
    y = z = x;
    rows_at(&y, n);
    busy_game(RC_ADDR(note_levels), ARGS(P(detector), P(blocks[0][0])));
    y.highest = AT(detector, RC_OFF(detector_highest), float);
    busy_answer(&y, sizeof y);
    rows_at(&z, n);
    busy_native(RC_FN(note_levels), ARGS(P(detector), P(blocks[0][0])));
    z.highest = AT(detector, RC_OFF(detector_highest), float);
    BUSY_CHECK(!memcmp(&y, &z, sizeof y), "levels %d", t);
  }
}

// --- the crowd: its materials and pictures are in one array each, so that they have the same order on both
#define SPRITES 2048
typedef struct {
  uint32_t head[4];
  uint8_t *material, *picture;
  uint32_t tail[4];
} sprite;
typedef struct { uint32_t head[4], material, picture, tail[4], shown_by; } told;
static uint8_t materials[24][0x870], pictures[2][SPRITES][0x38];
static void crowd_told(const sprite *s, uint8_t (*p)[0x38], told *to) {
  for (int k = 0; k < SPRITES; k++) {
    memcpy(to[k].head, s[k].head, 16), memcpy(to[k].tail, s[k].tail, 16);
    to[k].material = s[k].material ? (uint32_t)((s[k].material - materials[0]) / 0x870) : 99;
    to[k].picture = (uint32_t)((s[k].picture - p[0]) / 0x38);
    const sprite *by = AT(p[k], 0, const sprite *);
    to[k].shown_by = by ? (uint32_t)(by - s) : 0xffffffffu;
  }
}
static void crowds(void) {
  static uint8_t crowd[0x28110];
  static sprite s[2][SPRITES] __attribute__((aligned(16)));
  static told y[SPRITES], z[SPRITES];
  for (int t = 0; t < 120; t++) {
    const int kinds = 1 + (int)busy_rnd(24), layers = 1 + (int)busy_rnd(3), looks = 1 + (int)busy_rnd(40);
    const int sorted = t % 3;
    for (int k = 0; k < 24; k++) AT(materials[k], RC_OFF(material_order), uint32_t) = (uint32_t)busy_rnd(9);
    for (int k = 0; k < SPRITES; k++) {
      sprite *a = &s[0][k];
      for (int j = 0; j < 4; j++) a->head[j] = (uint32_t)busy_rnd(0), a->tail[j] = (uint32_t)busy_rnd(0);
      const float far = sorted ? (float)(SPRITES - k) + (busy_rnd(60) ? 0.0f : (float)busy_rnd(40)) : some(500);
      memcpy(a->head, &far, 4);
      a->tail[2] = (uint32_t)busy_rnd(1 << 26);
      if (sorted == 2 || busy_rnd(3)) a->tail[2] |= 0x4000000u;  // it has a picture
      if (!sorted) a->tail[2] |= (uint32_t)busy_rnd((uint64_t)layers) << 28;
      a->material = sorted ? materials[0] : busy_rnd(9) ? materials[busy_rnd((uint64_t)kinds)] : NULL;
      a->picture = pictures[0][k];
      memset(pictures[0][k], 0, 0x38);
      AT(pictures[0][k], RC_OFF(picture_order), uint64_t) = sorted ? 7 : busy_rnd((uint64_t)looks) << 30;
    }
    memcpy(s[1], s[0], sizeof s[0]), memcpy(pictures[1], pictures[0], sizeof pictures[0]);
    for (int k = 0; k < SPRITES; k++) s[1][k].picture = pictures[1][k];
    crowd[RC_OFF(crowd_shown)] = busy_rnd(10) != 0;
    AT(crowd, RC_OFF(crowd_sprites), void *) = s[0];
    busy_game(RC_ADDR(crowd_sort), ARGS(P(crowd)));
    crowd_told(s[0], pictures[0], y);
    busy_answer(y, sizeof y);
    AT(crowd, RC_OFF(crowd_sprites), void *) = s[1];
    busy_native(RC_FN(crowd_sort), ARGS(P(crowd)));
    crowd_told(s[1], pictures[1], z);
    BUSY_CHECK(!memcmp(y, z, sizeof y), "crowd %d", t);
  }
}

// --- the look-ups
static uint8_t followers[300][0x30], owner[0x1b0];
static int moved;  // how many had another sphere
// A follower whose sphere is its object's is left alone; one that isn't is changed by the game's own function
static void spheres(int t, uint8_t *of, uint64_t key, int n) {
  static uint8_t object[0x60], *place = object, *list[2][4];
  static uint8_t before[300][0x30], y[300][0x30];
  float *s = &AT(object, RC_OFF(followed_sphere), float);
  fill(s, 4, t % 5 ? 0 : 3), AT(object, 8, int32_t) = 5;
  for (int k = 0; k < 300; k++) {
    memset(followers[k], 0, sizeof followers[k]), AT(followers[k], 0x28, void *) = object;
    memcpy(followers[k] + RC_OFF(follower_centre), s, 12), memcpy(followers[k] + RC_OFF(follower_radius), s + 3, 4);
    if (busy_rnd(8)) continue;
    const uint64_t at = busy_rnd(4);  // the centre or the radius
    AT(followers[k], at < 3 ? at * 4 + 4 : 0x14, float) = some(2);
  }
  memcpy(before, followers, sizeof before), memcpy(owner, of, 0x90);
  AT(owner, 0x1a8, uint8_t) = 0;
  AT(owner, 0x150, void *) = AT(owner, 0x158, void *) = list[0], AT(owner, 0x160, void *) = list[0] + 4;
  uint8_t changed;
  busy_game(RC_ADDR(sphere_followed), ARGS(P(owner), P(&place), P(&key)));
  changed = AT(owner, 0x1a8, uint8_t), busy_answer(&changed, 1);
  moved += changed;
  memcpy(y, followers, sizeof y), memcpy(followers, before, sizeof y);
  AT(owner, 0x1a8, uint8_t) = 0;
  AT(owner, 0x150, void *) = AT(owner, 0x158, void *) = list[1], AT(owner, 0x160, void *) = list[1] + 4;
#if defined(__aarch64__)
  if (changed) return;  // the game's own code does it: not here
  memcpy(y, before, sizeof y);
#endif
  busy_native(RC_FN(sphere_followed), ARGS(P(owner), P(&place), P(&key)));
  BUSY_CHECK(!memcmp(y, followers, sizeof y) && AT(owner, 0x1a8, uint8_t) == changed &&
                 AT(owner, 0x158, uint8_t *) - (uint8_t *)list[1] == 8 * changed, "sphere %d of %d", t, n);
}
static void looked_up(void) {
  static uint8_t thing[0x80];
  static uint8_t streams[0x20], format[0x50], names[8], nodes[300][0x30], of[0x90];
  static struct { uint64_t a; const void *name; uint32_t number, b; } meanings[24];
  uint32_t own;
  AT(streams, RC_OFF(streams_format), void *) = format, AT(streams, RC_OFF(streams_meanings), void *) = meanings;
  for (int t = 0; t < 4000; t++) {
    AT(format, RC_OFF(format_count), uint32_t) = (uint32_t)busy_rnd(25);
    for (int k = 0; k < 24; k++) meanings[k].name = names + busy_rnd(8), meanings[k].number = (uint32_t)busy_rnd(3);
    const void *name = names + busy_rnd(8);
    const uint64_t number = busy_rnd(3);
    busy_game(RC_ADDR(mesh_stream_of), ARGS(P(streams), P(&name), number));
    own = (uint32_t)out[0], busy_answer(&own, 4);
    busy_native(RC_FN(mesh_stream_of), ARGS(P(streams), P(&name), number));
    BUSY_CHECK((uint32_t)out[0] == own, "a mesh's stream %d: %d, not %d", t, (int)out[0], (int)own);
  }
  for (int t = 0; t < 6000; t++) {
    const int n = t % 20 ? (int)busy_rnd(300) : 0, spread = busy_rnd(2) ? 400 : 0;
    const int made = t % 3 == 1, followed = t % 3 == 2;  // which of the three has the tree
    memset(of, 0, sizeof of), memset(nodes, 0, sizeof nodes);
    for (int k = 0; k < n; k++) {  // a tree as it comes, each number once
      const uint32_t key = (uint32_t)busy_rnd((uint64_t)spread);
      const int64_t tree = made ? RC_OFF(made_tree) : followed ? RC_OFF(followers_tree) : RC_OFF(numbered_tree);
      uint8_t **at = &AT(of, tree + RC_OFF(tree_parent), uint8_t *);
      while (*at && AT(*at, RC_OFF(tree_key), uint32_t) != key)
        at = &AT(*at, AT(*at, RC_OFF(tree_key), uint32_t) > key ? RC_OFF(tree_left) : RC_OFF(tree_right), uint8_t *);
      if (*at) continue;
      *at = nodes[k], AT(nodes[k], RC_OFF(tree_key), uint32_t) = key;
      AT(nodes[k], RC_OFF(tree_value), uint64_t) = busy_rnd(0);
      if (followed) AT(nodes[k], RC_OFF(tree_value), void *) = busy_rnd(9) ? followers[k] : NULL;
      if (followed) AT(nodes[k], RC_OFF(tree_key) + 4, uint32_t) = 0x90000007;  // (these keys are twice as long)
    }
    const uint64_t key = n && busy_rnd(2) ? AT(nodes[busy_rnd((uint64_t)n)], RC_OFF(tree_key), uint32_t)
                                          : (uint32_t)busy_rnd((uint64_t)spread);
    uint64_t value;
    if (made) {  // (one that is there: to make one is the game's own work)
      if (!n) continue;
      AT(thing, RC_OFF(thing_number), uint32_t) = AT(nodes[busy_rnd((uint64_t)n)], RC_OFF(tree_key), uint32_t);
      if (!AT(thing, RC_OFF(thing_number), uint32_t)) continue;  // (a number that came twice left its node empty)
      busy_game(RC_ADDR(numbered_or_made), ARGS(P(of), P(thing)));
      value = out[0], busy_answer(&value, 8);
      busy_native(RC_FN(numbered_or_made), ARGS(P(of), P(thing)));
      BUSY_CHECK(out[0] == value, "what was made for a number %d", t);
      continue;
    }
    if (followed) {
      spheres(t, of, busy_rnd(9) ? 0x90000007ull << 32 | key : key, n);
      continue;
    }
    busy_game(RC_ADDR(numbered_find), ARGS(P(of), key));
    value = out[0], busy_answer(&value, 8);
    busy_native(RC_FN(numbered_find), ARGS(P(of), key));
    BUSY_CHECK(out[0] == value, "a number's %d", t);
  }
  BUSY_CHECK(moved > 50 && moved < 1950, "spheres that had changed: %d", moved);
}
typedef struct { char at[16], *end, **room; } text;  // the game's string, a short one: room leads to its own end
typedef struct { uint32_t number; uint8_t answered, more[3]; text answer; } request;
_Static_assert(offsetof(request, answer) == 8, "a request");
static void text_set(text *t, const char *s) {
  memset(t->at, 0, sizeof t->at), strcpy(t->at, s), t->end = t->at + strlen(s), t->room = &t->end;
}
static void asked(void) {
  static uint8_t steam[0x40];
  static request r[40];
  request *list[40];
  text y, z;
  int found = 0;
  for (int t = 0; t < 4000; t++) {
    const int n = (int)busy_rnd(41);
    for (int k = 0; k < 40; k++) {
      r[k].number = (uint32_t)busy_rnd(60), r[k].answered = busy_rnd(3) ? 0 : (uint8_t)(1 + busy_rnd(255));
      char s[16];
      snprintf(s, sizeof s, "answer %d", k);
      text_set(&r[k].answer, s);
      list[k] = busy_rnd(10) ? &r[k] : NULL;
    }
    AT(steam, RC_OFF(requests), void *) = list, AT(steam, RC_OFF(requests) + 8, void *) = list + n;
    const uint64_t number = busy_rnd(60);
    uint8_t own[17] = {0};
    text_set(&y, "was"), text_set(&z, "was");
    busy_game(RC_ADDR(steam_request_of), ARGS(P(steam), number, P(&y)));
    own[0] = (uint8_t)out[0], memcpy(own + 1, y.at, 16);
    busy_answer(own, sizeof own);
    found += own[0];
#if defined(__aarch64__)
    if (own[0]) continue;  // the game's own code gives it: not here
#endif
    busy_native(RC_FN(steam_request_of), ARGS(P(steam), number, P(&z)));
    BUSY_CHECK((uint8_t)out[0] == own[0] && !memcmp(z.at, own + 1, 16), "a request's answer %d", t);
  }
  BUSY_CHECK(found > 100 && found < 3900, "requests with an answer: %d", found);
}

static void run(void) {
  places_make();
  transforms();
  a_spectrum();
  repeated();
  leveled();
  crowds();
  looked_up();
  asked();
}
int main(int argc, char **argv, char **envp) {
  return busy_main("the note detection and the loops", run, argc, argv, envp);
}
