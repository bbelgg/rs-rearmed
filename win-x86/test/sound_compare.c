// The sound engine's peak limiter done natively (win-x86/shims/win32_sound.c) held to the game's own code, translated,
// in one process, on the same made-up sound. engine_compare.h has how it is started.
//
// A sound is noise that swells and dies away, a tone, silence, clicks, numbers next to nothing, or any numbers at all
// (NaN, infinities, denormals). A limiter has made-up settings, now and then impossible ones, and goes on from where
// the last block left it, with the thread's setting for numbers next to nothing as the engine has it (they are 0) or
// not. All of the memory has to be the same afterwards, to the last bit but for which NaN a NaN is.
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

// The call both ways from the same memory, then with the check on
static const char *const what[] = {"the limiter, linked", "the limiter, each channel"};
static const uint32_t where[] = {0x1a35ba0, 0x1a35660};
static double took[2][2];
static void both_ways(int which, const uint32_t in[8], const uint32_t *a, int n, int pops, uint64_t no) {
  memcpy(before, RC32_H(memory), ROOM);
  const uint32_t made = below(50) ? rd(POWER_MADE) : 0;
  uint32_t left[2];
  for (int s = 0; s < 2; s++) {
    memcpy(RC32_H(memory), before, ROOM), wr(POWER_MADE, made);
    w32_native_sound.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    const double t = now();
    run(rc32_lookup(where[which]), in, a, n, pops, KEPT, what[which], no);
    took[which][s] += now() - t;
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

static uint64_t samples[2];
#define SELF memory
#define ASKED (memory + 0x80)
#define BUFFER (memory + 0xc0)
#define FOLLOWERS (memory + 0x100)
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
  *at(ASKED + 4) = -(float)below(40), *at(ASKED + 8) = below(30) ? 1 + 0.1f * (float)below(300) : 0.1f * (float)below(20);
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
  rc_ldmxcsr(C, below(3) ? 0x9f80 : 0x1f80);
  for (int more = 1 + (int)below(4); more; more--) {
    wr(BUFFER, memory + SOUND), wr(BUFFER + 4, mask);
    const uint32_t n = below(12) ? below(4) ? 1024 : 1 + below(SAMPLES) : 0;
    *(uint16_t *)RC32_H(BUFFER + 12) = SAMPLES, *(uint16_t *)RC32_H(BUFFER + 14) = (uint16_t)n;
    for (uint32_t i = 0; i < CHANNELS; i++) sound(at(memory + SOUND + 4 * SAMPLES * i), SAMPLES, odd);
    both_ways(!linked, (uint32_t[8]){[ECX] = SELF}, (uint32_t[]){BUFFER}, 1, 1, no);
    samples[!linked] += n * (uint64_t)channels;
  }
  rc_ldmxcsr(C, 0x1f80);
}

static double spent(void) {  // of this thread's time
  struct timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
// What a sample of stereo takes in a song: loud, with the gain on its way, and quiet, with the gain at rest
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
      for (uint32_t k = 0; k < 2 * SAMPLES; k++) at(memory + SOUND)[k] = loud * (float)(int32_t)rnd() / 2147483648.0f;
      const double from = spent();
      run(rc32_lookup(where[!linked]), (uint32_t[8]){[ECX] = SELF}, (uint32_t[]){BUFFER}, 1, 1, KEPT, "timed", 0);
      t[s] += spent() - from;
    }
    rc_ldmxcsr(C, 0x1f80);
  }
  printf("%s, %s: 1,024 samples of stereo: the game's own %.0f ns, native %.0f\n", what[!linked],
         loud < 0.1f ? "quiet" : "loud", t[0] * 1e9 / BLOCKS, t[1] * 1e9 / BLOCKS);
}

void compare_all(int rounds) {
  memory = rc32_alloc(ROOM), before = malloc(ROOM), after[0] = malloc(ROOM), after[1] = malloc(ROOM);
  if (!memory || !before || !after[0] || !after[1]) fprintf(stderr, "no memory\n"), exit(2);
  for (int r = 0; r < rounds; r++) a_limiter(1, (uint64_t)r), a_limiter(0, (uint64_t)r);
  for (int k = 0; k < 2; k++)
    printf("%s: a sample of the made-up sounds: the game's own %.1f ns, native %.1f\n", what[k],
           took[k][0] * 1e9 / (double)samples[k], took[k][1] * 1e9 / (double)samples[k]);
  for (int k = 0; k < 4; k++) timed(k < 2, k & 1 ? 0.01f : 1);
}
