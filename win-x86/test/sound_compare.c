// The sound engine's peak limiter, swept delay, equaliser, four filters in a row and level shaper done natively
// (win-x86/shims/win32_sound.c) held to the game's own code, translated, in one process, on the same made-up sound.
// engine_compare.h has how it is started.
//
// A sound is noise that swells and dies away, a tone, silence, clicks, numbers next to nothing, or any numbers at all
// (NaN, infinities, denormals). A limiter has made-up settings, now and then impossible ones, any number of channels,
// now and then one over the other, and goes on from where the last block left it, with the thread's setting for numbers
// next to nothing as the engine has it (they are 0) or not. A delay has a line of any length, now and then a shorter
// one than the delay, a sweep that is slow, still, or jumps about, and gains that move. A filter has numbers that make
// one, or any, and channels as the limiter's. A shaper has a made-up table and settings, and is read outside of the
// table too. All of the memory has to be the same afterwards, to the last bit but for which NaN a NaN is.
#include "engine_compare.h"
#include "rc_int.h"  // rc_ldmxcsr
#include "win32_native.h"

extern w32_native w32_native_sound;

#define SAMPLES 1024u
#define BACK_MOST 1500u
#define CHANNELS 7u
#define SOUND 0x1000u
#define LINE (SOUND + 4 * SAMPLES * CHANNELS)
#define ROOM (LINE + 4 * BACK_MOST * (CHANNELS + 1))
#define POWER_MADE 0x1ed2598u  // the static of the quick power: whether it is there
static uint32_t memory;
static uint8_t *before, *after[2];
static float *at(uint32_t g) { return (float *)RC32_H(g); }

static void sound(float *x, uint32_t n, int odd) {  // odd: engine_compare.h's numbers of that style, or 0
  const int kind = odd ? 9 : (int)below(9);
  const float loud = (float[]){3, 1, 0.3f, 1e-3f, 1e-7f}[below(5)], step = 0.01f * (float)below(60);
  for (uint32_t k = 0; k < n; k++) {
    const float noise = (float)(int32_t)rnd() / 2147483648.0f;
    switch (kind) {
      case 0: case 1: x[k] = loud * noise; break;
      case 2: x[k] = loud * noise * (float)k / (float)n; break;
      case 3: case 4: x[k] = loud * sinf(step * (float)k) * expf(-0.005f * (float)k); break;
      case 5: x[k] = 0; break;
      case 6: x[k] = below(100) ? 0.01f * noise : loud; break;
      case 7: x[k] = k / 100 % 2 ? loud : -loud; break;
      case 8: *(uint32_t *)&x[k] = rnd() & 0x81ffffff; break;  // next to nothing
      default: *(uint32_t *)&x[k] = odd_float(odd);
    }
  }
}

static double spent(void) {  // of this thread's time
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
// The call both ways from the same memory, then with the check on
static const char *const what[] = {"the limiter, linked", "the limiter, each channel", "the swept delay",
                                   "the equaliser", "the shaper", "four filters"};
static const uint32_t where[] = {0x1a35ba0, 0x1a35660, 0x1a0ab70, 0x1a34ae0, 0x1ac9dc0, 0x1ac9580};
enum { LINKED, EACH, SWEPT, BAND, SHAPER, FOUR, KINDS };
static double took[KINDS][2];
static void both_ways(int which, const uint32_t in[8], const uint32_t *a, int n, int pops, uint64_t no) {
  memcpy(before, RC32_H(memory), ROOM);
  const uint32_t made = below(50) ? rd(POWER_MADE) : 0;
  uint32_t left[2];
  for (int s = 0; s < 2; s++) {
    memcpy(RC32_H(memory), before, ROOM), wr(POWER_MADE, made);
    w32_native_sound.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    const double t = spent();
    run(rc32_lookup(where[which]), in, a, n, pops, KEPT, what[which], no);
    took[which][s] += spent() - t;
    memcpy(after[s], RC32_H(memory), ROOM), left[s] = rd(POWER_MADE);
  }
  if (!same_floats(after[0], after[1], ROOM / 4) || left[0] != left[1]) differ(what[which], no);
  memcpy(RC32_H(memory), before, ROOM);
  w32_native_sound.mode = W32_BOTH;
  run(rc32_lookup(where[which]), in, a, n, pops, KEPT, what[which], no);
  if (w32_native_sound.bad) differ("the game's check finds something", no), w32_native_sound.bad = 0;
  if (!same_floats(RC32_H(memory), after[0], ROOM / 4)) differ("the game's with the check on", no);
  checks++;
}

static uint64_t samples[KINDS];
#define SELF memory
#define ASKED (memory + 0x80)
#define BUFFER (memory + 0xc0)
#define FOLLOWERS (memory + 0x100)
// On arm64 the compiler leaves out the translated game's way of a float through the x87 and back, which makes a
// signalling NaN a quiet one and, where the thread has it so, a number next to nothing 0. The native limiter does both
// on either processor, as the game does. So there it gets none of the two, the followers' peaks and all sound.
static void as_translated(uint32_t csr) {
#ifdef __aarch64__
  for (uint32_t g = FOLLOWERS; g < memory + ROOM; g += 4) {
    if (g < FOLLOWERS + 12 * CHANNELS ? (g - FOLLOWERS) % 12 == 0 : g < memory + SOUND) continue;
    const uint32_t v = rd(g), size = v & 0x7fffffff;
    if (size > 0x7f800000) wr(g, v | 0x400000);
    else if (csr & 0x8000 && size < 0x800000) wr(g, v & 0x80000000);
  }
#else
  (void)csr;
#endif
}
static void a_limiter(int linked, uint64_t no) {
  memset(RC32_H(memory), 0, ROOM);
  uint32_t mask = 0, channels = below(3) ? 1 + below(2) : linked ? 1 + below(7) : below(7);  // (none: a division by 0)
  while ((uint32_t)__builtin_popcount(mask) < channels) mask |= 1u << below(linked ? 18 : 11);
  const int all = (int)below(2);  // the low channel is limited too
  if (!linked && mask & 8 && !all) channels--;
  const uint32_t back = below(8) ? 1 + below(BACK_MOST) : 1 + below(3);
  wr(SELF + 8, ASKED), wr(SELF + 0x18, mask), wr(SELF + 0x1c, channels), wr(SELF + 0x24, back);
  wr(SELF + 0x28, FOLLOWERS), wr(SELF + 0x2c, memory + LINE), wr(SELF + 0x30, below(3) ? below(back) : 0);
  *at(SELF + 0x3c) = below(20) ? expf(-2.2f / (48000 * 0.001f * (float)(1 + below(400)))) : (float)below(2);
  *at(SELF + 0x40) = expf(-2.2f / (0.5f * (float)back));
  *(uint8_t *)RC32_H(SELF + 0x44) = below(3) != 0;
  *at(ASKED + 4) = -(float)below(40);
  *at(ASKED + 8) = below(12) ? 1 + 0.1f * (float)below(300) : 0.1f * (float)below(20);  // (under 1 it makes louder)
  *(uint8_t *)RC32_H(ASKED + 0x1c) = (uint8_t)all;
  const int odd = below(4) ? 0 : 2 + (int)below(5);
  if (!below(10))
    for (uint32_t k = 0; k < 4; k++)
      if (below(2)) wr((uint32_t[]){SELF + 0x3c, SELF + 0x40, ASKED + 4, ASKED + 8}[k], odd_float(4));
  for (uint32_t i = 0; i < CHANNELS; i++) {
    const uint32_t f = FOLLOWERS + 12 * i;
    *at(f) = below(3) ? 0.1f * (float)below(200) : 0, *at(f + 4) = below(3) ? 0.01f * (float)below(200) : 0;
    wr(f + 8, below(back + 1));
    if (odd && !below(4)) fill(f, 2, odd);
    if (!below(30)) *at(f + 4) = -0.5f;
  }
  sound(at(memory + LINE), back * (channels + 1), odd);
  // From one channel to the next: now and then one lies over the other
  const uint32_t each = below(12) ? SAMPLES : below(below(3) ? 40 : SAMPLES);
  const uint32_t csr = below(3) ? 0x9f80 : 0x1f80;
  rc_ldmxcsr(C, csr);
  for (int more = 1 + (int)below(4); more; more--) {
    wr(BUFFER, memory + SOUND), wr(BUFFER + 4, mask);
    const uint32_t n = below(12) ? below(4) ? 1024 : 1 + below(SAMPLES) : 0;
    *(uint16_t *)RC32_H(BUFFER + 12) = (uint16_t)each, *(uint16_t *)RC32_H(BUFFER + 14) = (uint16_t)n;
    for (uint32_t i = 0; i < CHANNELS; i++) sound(at(memory + SOUND + 4 * SAMPLES * i), SAMPLES, odd);
    as_translated(csr);
    both_ways(!linked, (uint32_t[8]){[ECX] = SELF}, (uint32_t[]){BUFFER}, 1, 1, no);
    samples[!linked] += n * (uint64_t)channels;
  }
  rc_ldmxcsr(C, 0x1f80);
}

static void a_swept_delay(uint64_t no) {
  const uint32_t sweep = memory + SOUND + 4 * SAMPLES;
  memset(RC32_H(memory), 0, ROOM);
  const uint32_t back = below(4) ? 8 + 4 * below(400) : 1 + below(1600);
  const uint32_t size = below(7) ? below(4) ? 2 * back + 0x400 : back + below(2000) : 1 + below(back);  // (too short)
  const uint32_t depth = below(5) ? below(back + 1) : below(size + 2);
  wr(SELF, back), wr(SELF + 4, depth), wr(SELF + 8, size), wr(SELF + 0xc, memory + LINE);
  wr(SELF + 0x10, below(4) ? below(size) : size - 1 - below(size < 20 ? size : 20));
  const int odd = below(4) ? 0 : 2 + (int)below(5);
  for (uint32_t k = 0; k < 6; k++) *at(SELF + 0x14 + 4 * k) = (float)(int32_t)rnd() / 2147483648.0f;
  if (below(2)) memcpy(at(SELF + 0x20), at(SELF + 0x14), 12);
  if (!below(8)) fill(SELF + 0x14, 6, 4);
  if (!below(8)) *at(SELF + 0x14 + 4 * below(3)) = 0;
  if (!below(8)) wr(SELF + 0x14 + 4 * below(3), 0x80000000), memcpy(at(SELF + 0x20), at(SELF + 0x14), 12);
  sound(at(memory + LINE), size, odd);
  rc_ldmxcsr(C, below(3) ? 0x9f80 : 0x1f80);
  for (int more = 1 + (int)below(3); more; more--) {
    const uint32_t n = below(12) ? below(3) ? 1024 : 1 + below(below(3) ? SAMPLES : 20) : 0;
    const int way = (int)below(6);
    const float speed = 0.001f * (float)below(100), still = 0.01f * (float)below(101);
    for (uint32_t k = 0; k < SAMPLES; k++) {
      float x = way < 3 ? 0.5f + 0.5f * sinf(speed * (float)k) : way < 5 ? still : (float)below(1025) / 1024;
      if (!way) x *= speed < 0.05f ? 1e-6f : 1e-9f;
      if (way == 5 && !below(20)) x = below(3) ? -x : NAN;
      at(sweep)[k] = x;
    }
    sound(at(memory + SOUND), SAMPLES, odd);
    both_ways(SWEPT, (uint32_t[8]){[ECX] = SELF}, (uint32_t[]){memory + SOUND, n, sweep, memory + LINE}, 4, 4, no);
    samples[SWEPT] += n;
    if (below(2)) *at(SELF + 0x20 + 4 * below(3)) = 0.01f * (float)below(100);
  }
  rc_ldmxcsr(C, 0x1f80);
}

static void a_band(uint64_t no) {
  const uint32_t kept = memory + 0x200;
  memset(RC32_H(memory), 0, SOUND);
  const uint32_t channels = below(3) ? 1 + below(2) : below(CHANNELS + 1);
  const uint32_t n = below(12) ? 1 + below(SAMPLES) : 0;
  const int odd = below(4) ? 0 : 2 + (int)below(5);
  const float far = below(4) ? 0.9f + 0.0999f * (float)below(1000) / 1000 : 0, turn = 0.001f * (float)below(3000);
  for (uint32_t k = 0; k < 3; k++) *at(SELF + 4 * k) = (float)(int32_t)rnd() / 2147483648.0f;
  *at(SELF + 0xc) = 2 * far * cosf(turn), *at(SELF + 0x10) = -far * far;
  if (odd && below(2)) fill(SELF, 5, odd);
  for (uint32_t k = 0; k < 4 * CHANNELS; k++) at(kept)[k] = (float)(int32_t)rnd() / 2147483648.0f;
  if (odd && below(2)) fill(kept, 4 * CHANNELS, odd);
  for (uint32_t i = 0; i < CHANNELS; i++) sound(at(memory + SOUND + 4 * SAMPLES * i), SAMPLES, odd);
  wr(BUFFER, memory + SOUND);
  *(uint16_t *)RC32_H(BUFFER + 12) = (uint16_t)(below(8) ? SAMPLES : below(SAMPLES));
  *(uint16_t *)RC32_H(BUFFER + 14) = (uint16_t)n;
  rc_ldmxcsr(C, below(3) ? 0x9f80 : 0x1f80);
  for (int more = 1 + (int)below(3); more; more--) {
    both_ways(BAND, (uint32_t[8]){[EAX] = SELF, [EDI] = kept}, (uint32_t[]){BUFFER, channels}, 2, 0, no);
    samples[BAND] += n * (uint64_t)channels;
  }
  rc_ldmxcsr(C, 0x1f80);
}

#define STATE (memory + SOUND + 4 * SAMPLES * 4)  // (with room for the table's places before it and after)
static void a_shaper_made(int odd) {
  memset(RC32_H(memory), 0, SOUND);
  for (uint32_t k = 0; k < 2048; k++) at(STATE - 4096)[k] = (float)(int32_t)rnd() / 2147483648.0f;
  float *s = at(STATE);
  for (uint32_t k = 0x26; k < 0x26 + 257; k++) s[k] = (float)below(1000) / 1000;
  s[2] = 0.01f * (float)below(60);  // the threshold; then settings that keep the level within the table, or nearly
  const float pole = below(4) ? -0.9f * (float)below(1000) / 1000 : 0.5f;
  s[4] = s[5] = (1 + pole) * (below(5) ? 1 : -1), s[6] = pole;
  s[7] = 0.01f * (float)below(100), s[8] = 0.001f * (float)below(100), s[9] = below(2) ? 0.1f : 0;
  s[0xa] = 0, s[0xb] = below(2) ? 0.01f : -2;
  s[0xc] = s[0xe] = 0.25f, s[0xd] = 0.5f, s[0xf] = -0.6f, s[0x10] = 0.2f;
  s[0x14] = 0.1f * (float)(1 + below(20)), s[0x18] = below(2) ? 1 : 0, s[0x1b] = 2;
  s[0x1c] = below(2) ? -1 : 0.5f, s[0x23] = 1, s[0x24] = 0.8f, s[0x25] = 0.2f;
  if (below(2)) s[0x15] = s[0x16] = s[0x17] = s[0x19] = s[0x1d] = s[0x1e] = s[0x1f] = s[0x20] = 0;
  if (odd && below(2))  // any of those that don't move the place in the table
    for (int k = 0; k < 6; k++) {
      static const uint8_t which[] = {7,    8,    9,    0xb,  0xc,  0xf,  0x18, 0x19, 0x1b,
                                      0x1c, 0x1d, 0x1f, 0x20, 0x24, 0x25, 0x26, 0x27};
      wr(STATE + 4u * which[below(sizeof which)], odd_float(odd));
    }
}
// A level that is no number, or none that fits: read is the table's start. Or a whole number of gigabytes further on,
// which is the table's start again, or nearly
static void a_level_far(void) {
  float *s = at(STATE);
  if (below(2)) {
    const uint32_t k = (const uint8_t[]){4, 5, 6, 0x16, 0x17}[below(5)];
    wr(STATE + 4 * k, (const uint32_t[]){0x7f800000, 0xff800000, 0x7fc00000}[below(3)]);
  } else {
    const float far = (const float[]){0x1p31f, -0x1p31f, 0x1p30f, -0x1p30f, 0x1p40f, -0x1p60f}[below(6)];
    s[2] = -1, s[4] = 2 * far / 255, s[5] = s[6] = 0, s[0x14] = 0, s[0x17] = 0;
    wr(STATE + 16, rd(STATE + 16) + below(5) - 2);
  }
}
static void a_shaper(uint64_t no) {
  const int odd = below(4) ? 0 : 2 + (int)below(5);
  a_shaper_made(odd);
  if (!below(5)) a_level_far();
  const uint32_t in = memory + SOUND, out = below(3) ? in : in + 4 * SAMPLES;
  rc_ldmxcsr(C, below(3) ? 0x9f80 : 0x1f80);
  for (int more = 1 + (int)below(3); more; more--) {
    const uint32_t n = below(12) ? 1 + below(SAMPLES) : 0;
    sound(at(in), SAMPLES, odd);
    both_ways(SHAPER, (uint32_t[8]){0}, (uint32_t[]){STATE, in, out, n}, 4, 0, no);
    samples[SHAPER] += n;
  }
  rc_ldmxcsr(C, 0x1f80);
}

// Four filters, each made or of any numbers, from one place to another, the same, or one that lies over it
static void a_filter_made(uint32_t k, int odd) {
  const float far = below(4) ? 0.9f + 0.0999f * (float)below(1000) / 1000 : 0, turn = 0.001f * (float)below(3000);
  for (uint32_t j = 0; j < 3; j++) at(k)[j] = (float)(int32_t)rnd() / 2147483648.0f;
  at(k)[3] = -2 * far * cosf(turn), at(k)[4] = far * far;
  if (odd && below(2)) fill(k, 5, odd);
}
static void four_filters(uint64_t no) {
  memset(RC32_H(memory), 0, SOUND);
  const int odd = below(4) ? 0 : 2 + (int)below(5);
  for (uint32_t i = 0; i < 4; i++) a_filter_made(SELF + 20 * i, odd);
  for (uint32_t k = 0x14; k < 0x30; k++) at(SELF)[k] = (float)(int32_t)rnd() / 2147483648.0f;
  if (odd && below(2)) fill(SELF + 0x60, 24, odd);
  const uint32_t in = memory + SOUND, out = below(3) ? in : below(8) ? in + 4 * SAMPLES : in + 4 * below(12);
  rc_ldmxcsr(C, below(3) ? 0x9f80 : 0x1f80);
  for (int more = 1 + (int)below(3); more; more--) {
    const uint32_t n = below(12) ? 1 + below(SAMPLES) : below(5);
    const uint32_t from = below(40) ? in : SELF + 4 * below(0x40);  // (now and then the filters are the sound)
    sound(at(in), SAMPLES, odd);
    both_ways(FOUR, (uint32_t[8]){[ECX] = n, [EDX] = out}, (uint32_t[]){SELF, from}, 2, 0, no);
    samples[FOUR] += n;
  }
  rc_ldmxcsr(C, 0x1f80);
}

// What a sample of stereo takes in a song: loud, with the gain on its way, and quiet, with the gain at rest. And the
// native one's worst: one channel silent, the other louder with every sample (`loud` 0)
static void timed(int linked, float loud) {
  double t[2] = {0};
  enum { BLOCKS = 400 };
  for (int s = 0; s < 2; s++) {
    rng = 77;
    memset(RC32_H(memory), 0, ROOM);
    wr(SELF + 8, ASKED), wr(SELF + 0x18, 3), wr(SELF + 0x1c, 2), wr(SELF + 0x24, 480);
    wr(SELF + 0x28, FOLLOWERS), wr(SELF + 0x2c, memory + LINE), *(uint8_t *)RC32_H(SELF + 0x44) = 1;
    *at(SELF + 0x3c) = expf(-2.2f / 9600), *at(SELF + 0x40) = expf(-2.2f / 240);
    *at(ASKED + 4) = -12, *at(ASKED + 8) = 10;
    wr(BUFFER, memory + SOUND), wr(BUFFER + 4, 3), wr(BUFFER + 12, SAMPLES | SAMPLES << 16);
    w32_native_sound.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    rc_ldmxcsr(C, 0x9f80);
    for (int b = 0; b < BLOCKS; b++) {
      for (uint32_t k = 0; k < 2 * SAMPLES; k++)
        at(memory + SOUND)[k] = loud > 0      ? loud * (float)(int32_t)rnd() / 2147483648.0f
                                : k < SAMPLES ? 0
                                              : (float)(k - SAMPLES) / SAMPLES;
      const double from = spent();
      run(rc32_lookup(where[!linked]), (uint32_t[8]){[ECX] = SELF}, (uint32_t[]){BUFFER}, 1, 1, KEPT, "timed", 0);
      t[s] += spent() - from;
    }
    rc_ldmxcsr(C, 0x1f80);
  }
  printf("%s, %s: 1,024 samples of stereo: the game's own %.0f ns, native %.0f\n", what[!linked],
         loud > 0.1f ? "loud" : loud > 0 ? "quiet" : "one channel rising", t[0] * 1e9 / BLOCKS, t[1] * 1e9 / BLOCKS);
}

// 1,024 samples through the swept delay and the shaper, and of stereo through a band
static void timed_others(void) {
  enum { BLOCKS = 400 };
  const uint32_t sweep = memory + SOUND + 8 * SAMPLES, kept = memory + 0x200;
  for (int which = SWEPT; which <= FOUR; which++) {
    double t[2] = {0};
    for (int s = 0; s < 2; s++) {
      rng = 77;
      memset(RC32_H(memory), 0, ROOM);
      if (which == SWEPT) {
        wr(SELF, 480), wr(SELF + 4, 200), wr(SELF + 8, 2 * 480 + 0x400);
        for (int k = 0; k < 6; k++) *at(SELF + 0x14 + 4 * (uint32_t)k) = 0.5f;
        for (uint32_t k = 0; k < SAMPLES; k++) at(sweep)[k] = 0.5f + 0.5f * sinf(0.001f * (float)k);
      } else if (which == SHAPER) {
        a_shaper_made(0);
      } else if (which == FOUR) {
        for (uint32_t i = 0; i < 4; i++) memcpy(at(SELF + 20 * i), (float[]){1.1f, -1.8f, 0.8f, -1.8f, 0.9f}, 20);
      } else {
        memcpy(at(SELF), (float[]){1.1f, -1.8f, 0.8f, 1.8f, -0.9f}, 20);
        wr(BUFFER, memory + SOUND), wr(BUFFER + 12, SAMPLES | SAMPLES << 16);
      }
      w32_native_sound.mode = s ? W32_NATIVE : W32_GAMES_OWN;
      rc_ldmxcsr(C, 0x9f80);
      for (int b = 0; b < BLOCKS; b++) {
        for (uint32_t k = 0; k < 2 * SAMPLES; k++) at(memory + SOUND)[k] = (float)(int32_t)rnd() / 2147483648.0f;
        const double from = spent();
        if (which == SWEPT)
          run(rc32_lookup(where[which]), (uint32_t[8]){[ECX] = SELF},
              (uint32_t[]){memory + SOUND, SAMPLES, sweep, memory + LINE}, 4, 4, KEPT, "timed", 0);
        else if (which == SHAPER)
          run(rc32_lookup(where[which]), (uint32_t[8]){0},
              (uint32_t[]){STATE, memory + SOUND, memory + SOUND, SAMPLES}, 4, 0, KEPT, "timed", 0);
        else if (which == FOUR)
          run(rc32_lookup(where[which]), (uint32_t[8]){[ECX] = SAMPLES, [EDX] = memory + SOUND},
              (uint32_t[]){SELF, memory + SOUND}, 2, 0, KEPT, "timed", 0);
        else
          run(rc32_lookup(where[which]), (uint32_t[8]){[EAX] = SELF, [EDI] = kept}, (uint32_t[]){BUFFER, 2}, 2, 0, KEPT,
              "timed", 0);
        t[s] += spent() - from;
      }
      rc_ldmxcsr(C, 0x1f80);
    }
    printf("%s: 1,024 samples%s: the game's own %.0f ns, native %.0f\n", what[which], which == BAND ? " of stereo" : "",
           t[0] * 1e9 / BLOCKS, t[1] * 1e9 / BLOCKS);
  }
}

void compare_all(int rounds) {
  memory = rc32_alloc(ROOM), before = malloc(ROOM), after[0] = malloc(ROOM), after[1] = malloc(ROOM);
  if (!memory || !before || !after[0] || !after[1]) fprintf(stderr, "no memory\n"), exit(2);
  for (int r = 0; r < rounds; r++)
    a_limiter(1, (uint64_t)r), a_limiter(0, (uint64_t)r), a_swept_delay((uint64_t)r), a_band((uint64_t)r),
        a_shaper((uint64_t)r), four_filters((uint64_t)r);
  for (int k = 0; k < KINDS; k++)
    printf("%s: a sample of the made-up sounds: the game's own %.1f ns, native %.1f\n", what[k],
           took[k][0] * 1e9 / (double)samples[k], took[k][1] * 1e9 / (double)samples[k]);
  for (int k = 0; k < 6; k++) timed(k < 3, (const float[]){1, 0.01f, 0}[k % 3]);
  timed_others();
}
