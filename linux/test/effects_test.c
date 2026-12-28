// The native forms of the Mac game's sound effects (overrides/src/effects_glue.c) against the game's own machine code
// (busy_test.h says how, on x86-64 and on arm64): made-up effects and blocks of sound, some with odd numbers in them
// (NaNs, infinities, zeros, the smallest), and every fourth case with the smallest numbers taken as zero, as a thread
// that mixes sound may ask of its processor.
//
// A case is made in one piece of memory, a pointer in it as a place in that memory, so that its answer is the same
// wherever it was made: what is kept in the answers' file is a sum of the whole of it.
#include <stddef.h>

#include "busy_test.h"

#define ROOM (1 << 18)
static uint8_t made[ROOM] __attribute__((aligned(64))), one[ROOM] __attribute__((aligned(64))),
    two[ROOM] __attribute__((aligned(64)));
static size_t used, pointers[64];
static int pointers_n, odd_one_in;  // 0: no odd numbers
static int odd_sound;               // 1: they are in the sound alone, not in what the effect is set to

static float some(void) {
  static const uint32_t odd[] = {0x7fc00001, 0xffc12345, 0x7f800000, 0xff800000, 0x7f800001, 0, 0x80000000, 1};
  const uint64_t r = busy_rnd(0);
  if (odd_one_in && !((r >> 32) % (uint64_t)odd_one_in)) return rc_f32(odd[r & 7]);
  return (float)(r & 0xffffff) / (1 << 23) - 1;
}
static float set(void) {
  const int often = odd_one_in;
  if (odd_sound) odd_one_in = 0;
  const float f = some();
  odd_one_in = often;
  return f;
}
static float between(float a, float b) { return a + (b - a) * (set() * 0.5f + 0.5f); }

// Memory of the case: a place for n bytes, all zero, at a multiple of 64
static size_t room(size_t n) {
  const size_t at = used;
  used = (used + n + 63) & ~(size_t)63;
  if (used > ROOM - 64) fprintf(stderr, "the test: a case too large\n"), exit(2);
  memset(made + at, 0, used - at);
  return at;
}
static size_t floats(size_t n) {
  const size_t at = room(4 * n);
  for (size_t i = 0; i < n; i++) ((float *)(made + at))[i] = some();
  return at;
}
static size_t settings(size_t n) {
  const size_t at = room(4 * n);
  for (size_t i = 0; i < n; i++) ((float *)(made + at))[i] = set();
  return at;
}
#define PUT(at, T, v) (*(T *)(made + (at)) = (v))
static void pointer(size_t at, size_t to) {
  PUT(at, uint64_t, to);
  pointers[pointers_n++] = at;
}
static void begin(int t) {
  used = 0, pointers_n = 0;
  odd_one_in = 0;
  room(64);  // (a place of 0 is no pointer)
  static const int often[] = {0, 0, 0, 0, 2000, 300, 40, 6};
  odd_one_in = busy_timing ? 0 : often[busy_rnd(8)], odd_sound = (int)busy_rnd(2);
}
static void turn(uint8_t *m, int into) {
  for (int i = 0; i < pointers_n; i++) {
    uint64_t *p = (uint64_t *)(m + pointers[i]);
    *p = into ? *p + (uint64_t)(uintptr_t)m : *p - (uint64_t)(uintptr_t)m;
  }
}
static uint64_t sum_of(const uint8_t *m) {
  uint64_t h = 14695981039346656037ull;
  for (size_t i = 0; i < used; i += 8) h = (h ^ *(const uint64_t *)(m + i)) * 1099511628211ull, h ^= h >> 29;
  return h;
}

static uint64_t control(void) {
#if defined(__x86_64__)
  return __builtin_ia32_stmxcsr();
#else
  uint64_t v;
  __asm__("mrs %0, fpcr" : "=r"(v));
  return v;
#endif
}
static void control_set(uint64_t v) {
#if defined(__x86_64__)
  __builtin_ia32_ldmxcsr((unsigned)v);
#else
  __asm__ volatile("msr fpcr, %0" ::"r"(v));
#endif
}
static uint64_t small_as_zero(uint64_t v) {
#if defined(__x86_64__)
  return v | 0x8040;
#else
  return v | 1u << 24;
#endif
}

#define AT(x) ((uint64_t)(x) | 1ull << 63)  // an argument that is a place in the case's memory
static float gain_asked;  // the one argument in a vector register
static void both(const char *what, int t, uint64_t addr, rc_fn fn, const uint64_t *args, int n, int returns) {
  uint64_t a[6], out[4];
  const uint64_t fl[1] = {rc_u32f(gain_asked)};
  const uint64_t before = control();
  memcpy(one, made, used), memcpy(two, made, used);
  turn(one, 1), turn(two, 1);
  for (int i = 0; i < n; i++) a[i] = args[i] >> 63 ? (args[i] << 1 >> 1) + (uint64_t)(uintptr_t)one : args[i];
  if (!(t & 3)) control_set(small_as_zero(before));
  const int ran = busy_game(addr, a, n, fl, 1, out);
  control_set(before);
  turn(one, 0);
  uint64_t is[2] = {sum_of(one), returns ? out[0] - (uint64_t)(uintptr_t)one : 0}, was[2];
  busy_answer(is, sizeof is);
  for (int i = 0; i < n; i++) a[i] = args[i] >> 63 ? (args[i] << 1 >> 1) + (uint64_t)(uintptr_t)two : args[i];
  if (!(t & 3)) control_set(small_as_zero(before));
  busy_native(fn, a, n, fl, 1, out);
  control_set(before);
  turn(two, 0);
  was[0] = sum_of(two), was[1] = returns ? out[0] - (uint64_t)(uintptr_t)two : 0;
  size_t i = 0;
  while (ran && i < used && one[i] == two[i]) i++;
  BUSY_CHECK(is[0] == was[0] && is[1] == was[1], "%s, case %d%s: from %zu of %zu on", what, t,
             odd_one_in ? " (odd numbers)" : "", i, used);
}
#define BOTH(name, t, n, returns, ...) \
  both(#name, t, RC_ADDR(name), RC_FN(name), (const uint64_t[]){__VA_ARGS__}, n, returns)

void RC_FN(parametric_eq_biquad)(rc_ctx *c);
void RC_FN(expander_gain)(rc_ctx *c);
void RC_FN(roomverb_fdn)(rc_ctx *c);
void RC_FN(roomverb_early_reflections)(rc_ctx *c);
void RC_FN(roomverb_allpass)(rc_ctx *c);
void RC_FN(biquad_block)(rc_ctx *c);
void RC_FN(biquad_scalar)(rc_ctx *c);
void RC_FN(mix_stereo_ramp)(rc_ctx *c);
void RC_FN(level_shaper)(rc_ctx *c);
void RC_FN(delay_network_wide)(rc_ctx *c);
void RC_FN(peak_limiter_follower)(rc_ctx *c);
void RC_FN(peak_limiter_linked)(rc_ctx *c);
void RC_FN(fft_complex_mac)(rc_ctx *c);
void RC_FN(biquad_cascade)(rc_ctx *c);
void RC_FN(dc_filter)(rc_ctx *c);
void RC_FN(dc_filter_gain)(rc_ctx *c);
void RC_FN(delay_swap)(rc_ctx *c);
void RC_FN(flanger_delay)(rc_ctx *c);

// A block of sound: `channels` of them, `most` floats apart, n in use
static size_t sound_made(uint32_t channels, uint32_t most, uint32_t n) {
  const size_t s = room(0x20);
  pointer(s, floats((size_t)channels * most + 4));
  PUT(s + 0x10, uint16_t, (uint16_t)most);
  PUT(s + 0x12, uint16_t, (uint16_t)n);
  return s;
}

static void equalizer(int t) {
  begin(t);
  const uint32_t channels = busy_rnd(9), most = 8 * (1 + busy_rnd(32)), n = busy_rnd(4) ? most : busy_rnd(most + 1);
  // (a channel longer than the way to the next one overlaps it: then one after the other counts)
  const size_t s = sound_made(channels, most, busy_rnd(16) ? n : most + 4), k = settings(5), m = settings(36);
  BOTH(parametric_eq_biquad, t, 4, 0, AT(s), AT(k), AT(m), channels);
}

static void expander(int t) {
  begin(t);
  const uint32_t channels = 1 + busy_rnd(8), most = 8 * (1 + busy_rnd(32)), n = busy_rnd(4) ? most : busy_rnd(most + 1);
  const size_t s = sound_made(channels, most, n), x = room(0x60), asked = room(16), was = room(8 * channels);
  static const float louds[] = {1, 0.1f, 0.01f, 1e-3f, 1e-4f, 1e-5f};
  const float loud = louds[busy_rnd(6)];
  for (uint32_t i = 0; i < channels * most; i++) ((float *)(made + *(uint64_t *)(made + s)))[i] *= loud;
  PUT(s + 8, uint32_t, (uint32_t)busy_rnd(64));
  PUT(x + 0x24, uint32_t, channels);
  PUT(x + 0x28, uint32_t, busy_rnd(2) ? 48000 : 44100);
  PUT(x + 0x30, float, between(0.9f, 1));
  pointer(x + 0x38, was);
  PUT(asked, float, between(-96, 0));
  PUT(asked + 4, float, between(1, 50));
  PUT(asked + 8, float, between(0, 2));
  PUT(asked + 12, float, between(0, 2));
  PUT(x + 0x40, float, busy_rnd(4) ? *(float *)(made + asked + 8) : some());
  PUT(x + 0x44, float, between(0, 1));
  PUT(x + 0x48, float, busy_rnd(4) ? *(float *)(made + asked + 12) : some());
  PUT(x + 0x4c, float, between(0, 1));
  PUT(x + 0x50, uint8_t, (uint8_t)busy_rnd(2));
  for (uint32_t i = 0; i < channels; i++) {
    PUT(was + 8 * i, float, between(0, 60));
    PUT(was + 8 * i + 4, float, between(0, 1) * loud * loud);
  }
  BOTH(expander_gain, t, 3, 0, AT(x), AT(s), AT(asked));
}

static void reverb_network(int t) {
  begin(t);
  const size_t s = room(0x90);
  const uint32_t n = busy_rnd(8) ? 4 * busy_rnd(65) : busy_rnd(200);
  for (int l = 0; l < 4; l++) {
    const uint32_t size = busy_rnd(4) ? 4 * (1 + busy_rnd(50)) : 1 + busy_rnd(200);
    PUT(s + 0x18 * l, uint32_t, size);
    pointer(s + 0x18 * l + 8, floats(size));
    PUT(s + 0x18 * l + 0x10, uint32_t, busy_rnd(2) ? 4 * busy_rnd((size + 3) / 4) : busy_rnd(size));
    for (int k = 0; k < 3; k++) PUT(s + 0x60 + 12 * l + 4 * k, float, set());
  }
  const size_t in = floats(n + 1), out = busy_rnd(16) ? floats(n + 1) : in;
  BOTH(roomverb_fdn, t, 4, 0, AT(s), AT(in), n, AT(out));
}

static void reverb_reflections(int t) {
  begin(t);
  const size_t s = room(0x320);
  const uint32_t size = 4 * (2 + busy_rnd(120)), n = busy_rnd(8) ? 4 * busy_rnd(65) : busy_rnd(200);
  PUT(s, uint32_t, size);
  pointer(s + 8, floats(size));
  PUT(s + 0x10, uint32_t, 4 * busy_rnd(size / 4));
  for (int i = 0; i < 128; i++) PUT(s + 0x14 + 4 * i, float, set());
  for (int k = 0; k < 2; k++) {
    // The places go round one after the other: from the next one on, each is behind the one before
    const uint32_t count = 1 + busy_rnd(64), next = busy_rnd(count);
    uint32_t place[64];
    for (uint32_t i = 0; i < count; i++) {
      uint32_t j = i;
      const uint32_t p = 4 * busy_rnd(size / 4);
      for (; j && place[j - 1] < p; j--) place[j] = place[j - 1];
      place[j] = p;
    }
    for (uint32_t i = 0; i < count; i++)
      PUT(s + 0x214 + 0x80 * k + 2 * ((i + next) % count), uint16_t, (uint16_t)place[i]);
    PUT(s + 0x314 + 2 * k, uint16_t, (uint16_t)next);
    PUT(s + 0x318 + 2 * k, uint16_t, (uint16_t)count);
  }
  const size_t in = floats(n + 4), left = floats(n + 4), right = floats(n + 4);
  BOTH(roomverb_early_reflections, t, 5, 0, AT(s), AT(in), AT(left), AT(right), n);
}

static void reverb_allpass(int t) {
  begin(t);
  const size_t s = room(0x18);
  const uint32_t size = 1 + busy_rnd(100), n = busy_rnd(260);
  PUT(s, uint32_t, size);
  pointer(s + 8, floats(2 * size));
  PUT(s + 0x10, uint32_t, busy_rnd(size));
  PUT(s + 0x14, float, set());
  BOTH(roomverb_allpass, t, 3, 0, AT(s), AT(floats(n + 1)), n);
}

static void filter(int t) {
  begin(t);
  const size_t s = settings(0x2c), p = floats(140);
  const uint32_t n = busy_rnd(130), off = 4 * busy_rnd(4);
  if (t & 4) BOTH(biquad_scalar, t, 3, 0, AT(s), AT(p + off), n);
  else BOTH(biquad_block, t, 3, 0, AT(s), AT(p + off), n);
}

static void ramp(int t) {
  begin(t);
  const uint32_t most = 8 * (1 + busy_rnd(32)), n = 8 * busy_rnd(most / 8 + 1);
  const size_t frames = room(8), in = sound_made(2, most + 8, n), out = sound_made(2, most + 8, n);
  PUT(frames, uint16_t, (uint16_t)n);
  PUT(frames + 4, float, busy_rnd(16) ? 1.0f / (float)most : some());
  const float from = busy_rnd(6) ? some() : 0;
  PUT(in + 0x18, float, from);
  PUT(in + 0x14, float, busy_rnd(3) ? some() : from);
  BOTH(mix_stereo_ramp, t, 3, 0, AT(frames), AT(in), AT(out));
}

static void shaper(int t) {
  begin(t);
  // (its level goes out of the curve on either side, where it reads what is there)
  const size_t s = settings(2 * 4096 + 0x498 / 4) + 4 * 4096, in = floats(65), out = floats(65);
  const uint32_t n = busy_rnd(65);
  PUT(s + 0x08, float, between(0, 0.1f));
  PUT(s + 0x10, float, between(0, 1));
  PUT(s + 0x14, float, between(0, 1));
  PUT(s + 0x18, float, between(-0.8f, 0.2f));
  PUT(s + 0x2c, float, between(-0.5f, 0.1f));
  PUT(s + 0x50, float, between(0, 4));
  PUT(s + 0x60, float, busy_rnd(8) ? 1.0f : some());
  PUT(s + 0x6c, float, between(0, 3));
  BOTH(level_shaper, t, 4, 1, AT(s), AT(in), AT(out), n);
}

static void network_of_sixteen(int t) {
  begin(t);
  const size_t s = settings(0x260 / 4), asked = settings(8);
  const uint32_t most = 8 * (1 + busy_rnd(16)), n = busy_rnd(4) ? most : busy_rnd(most + 1);
  pointer(s + 0x18, asked);
  PUT(asked + 0x18, uint32_t, busy_rnd(8) ? 16 : busy_rnd(40));
  if (busy_rnd(2)) {
    const uint32_t size = 1 + busy_rnd(60);
    const size_t p = floats(size);
    pointer(s + 0x30, p), pointer(s + 0x38, p + 4 * busy_rnd(size)), pointer(s + 0x40, p + 4 * size);
  } else {
    PUT(s + 0x30, uint64_t, 0);
  }
  for (int k = 0; k < 4; k++) {
    const uint32_t size = 1 + busy_rnd(busy_timing ? 500 : 60);  // (a song's are some hundreds long)
    const size_t p = floats(4 * size);
    for (int l = 0; l < 4; l++) pointer(s + 0x98 + 32 * k + 8 * l, p + 16 * busy_rnd(size) + 4 * l);
    pointer(s + 0x118 + 8 * k, p), pointer(s + 0x138 + 8 * k, p + 16 * busy_rnd(size));
    pointer(s + 0x158 + 8 * k, p + 16 * size);
  }
  BOTH(delay_network_wide, t, 2, 0, AT(s), AT(sound_made(2, most, n)));
}

static void limiter(int t) {
  begin(t);
  static const uint32_t masks[] = {3, 0xc, 0xf, 0x3f, 0x63f, 1, 8};
  const int linked = t >> 2 & 1;
  const uint32_t mask = masks[busy_rnd(7)], channels = (uint32_t)__builtin_popcount(mask), ahead = 1 + busy_rnd(130);
  const uint32_t most = 8 * (1 + busy_rnd(32)), n = busy_rnd(8) ? most : busy_rnd(most + 1);
  const size_t s = room(0x68), asked = room(0x24), kept = room(12 * channels);
  const int low_too = busy_rnd(2), low = (mask & 8) && !low_too;
  pointer(s + 0x18, asked);
  PUT(asked + 8, float, between(-60, 0));
  PUT(asked + 0xc, float, between(1, 50));
  PUT(asked + 0x20, uint8_t, (uint8_t)low_too);
  PUT(s + 0x30, uint32_t, mask);
  PUT(s + 0x34, uint32_t, channels - low);
  PUT(s + 0x3c, uint32_t, ahead);
  pointer(s + 0x40, kept);
  pointer(s + 0x48, floats(ahead * channels));
  PUT(s + 0x50, uint32_t, busy_rnd(ahead));
  PUT(s + 0x5c, float, between(0, 1));
  PUT(s + 0x60, float, between(0, 1));
  PUT(s + 0x64, uint8_t, !busy_rnd(4));
  for (uint32_t i = 0; i < channels; i++) {
    PUT(kept + 12 * i, float, between(0, 40));
    PUT(kept + 12 * i + 4, float, busy_rnd(4) ? between(0, 1) : 0);
    PUT(kept + 12 * i + 8, uint32_t, busy_rnd(ahead + 1));
  }
  const size_t b = sound_made(channels, most, n);
  PUT(b + 8, uint32_t, mask);
  if (linked) BOTH(peak_limiter_linked, t, 2, 0, AT(s), AT(b));
  else BOTH(peak_limiter_follower, t, 2, 0, AT(s), AT(b));
}

static void spectra(int t) {
  begin(t);
  const size_t sse3 = room(1), sum = floats(260), a = floats(260), b = floats(260);
  PUT(sse3, uint8_t, (uint8_t)(t >> 2 & 1));
  BOTH(fft_complex_mac, t, 5, 0, AT(sse3), AT(sum), AT(a), AT(b), busy_rnd(8) ? 2 * busy_rnd(65) : busy_rnd(129));
}

static void filters_small(int t) {
  begin(t);
  const uint32_t n = busy_rnd(130), size = 1 + busy_rnd(200);
  const size_t s = settings(0xc0 / 4), p = floats(130), out = busy_rnd(2) ? floats(130) : p, line = room(0x18);
  gain_asked = set();
  PUT(line, uint32_t, size);
  pointer(line + 8, floats(size));
  PUT(line + 0x10, uint32_t, busy_rnd(size));
  switch (t >> 2 & 3) {
    case 0: BOTH(biquad_cascade, t, 4, 1, AT(s), AT(p), AT(out), n); break;
    case 1: BOTH(dc_filter, t, 3, 0, AT(s), AT(p), n); break;
    case 2: BOTH(dc_filter_gain, t, 3, 0, AT(s), AT(p), n); break;
    case 3: BOTH(delay_swap, t, 3, 0, AT(line), AT(p), n); break;
  }
}

static void flanger(int t) {
  begin(t);
  const uint32_t size = 8 + busy_rnd(400), sway = busy_rnd(size / 2), back = busy_rnd(size + 1), n = busy_rnd(300);
  const size_t s = settings(0x34 / 4), p = floats(300), by = floats(300), line = floats(2 * size + 4);
  for (int i = 0; i < 300; i++) ((uint32_t *)(made + by))[i] &= 0x7fffffff;  // (0 to 1)
  PUT(s, uint32_t, back);
  PUT(s + 4, uint32_t, sway);
  PUT(s + 8, uint32_t, size);
  PUT(s + 0x18, uint32_t, busy_rnd(size));
  BOTH(flanger_delay, t, 5, 0, AT(s), AT(p), n, AT(by), AT(line));
}

static void run(void) {
  static void (*const each[])(int) = {equalizer, expander, reverb_network, reverb_reflections, reverb_allpass, filter,
                                      ramp,      shaper,   network_of_sixteen, limiter,        spectra,
                                      filters_small, flanger};
  for (size_t i = 0; i < sizeof each / sizeof *each; i++)
    for (int t = 0; t < 2000; t++) each[i](t);
}
int main(int argc, char **argv, char **envp) { return busy_main("the sound effects", run, argc, argv, envp); }
