// The sound engine's effects done natively (win-x86/shims/win32_effects.c) held to the game's own code, translated, in
// one process, on the same made-up sound. engine_compare.h has how it is started.
//
// A sound is noise, a tone that dies away, silence, steps, numbers next to nothing, or any numbers at all (NaN,
// infinities, denormals). A filter has any order and any number of sections, whose numbers belong to a filter or are
// made up. The expander has made-up settings, one of its times changed now and then, and goes on from where the last
// block left it. All of the memory has to be the same afterwards, to the last bit but for which NaN a NaN is.
#include "engine_compare.h"
#include "win32_native.h"

extern w32_native w32_native_effects;

#define SAMPLES 1024u
#define CHANNELS 8u
#define ROOM (4 * (SAMPLES * (CHANNELS + 1) + 4096))
static uint32_t memory;
static uint8_t *before, *after[2];
static float *at(uint32_t g) { return (float *)RC32_H(g); }

static void sound(float *x, uint32_t n, int odd) {  // odd: engine_compare.h's numbers of that style, or 0
  const int kind = odd ? 7 : (int)below(8);
  const float loud = (float[]){1, 0.1f, 1e-3f, 1e-6f}[below(4)], step = 0.01f * (float)below(60);
  for (uint32_t k = 0; k < n; k++) {
    const float noise = (float)(int32_t)rnd() / 2147483648.0f;
    switch (kind) {
      case 0: case 1: x[k] = loud * noise; break;
      case 2: case 3: x[k] = loud * sinf(step * (float)k) * expf(-0.005f * (float)k); break;
      case 4: x[k] = 0; break;
      case 5: x[k] = k / 100 % 2 ? loud : -loud * noise; break;
      case 6: x[k] = noise * 1e-10f * (float)below(4); break;
      default: *(uint32_t *)&x[k] = odd_float(odd ? odd : 4);
    }
  }
}
// The call both ways from the same memory, then with the check on
static double took[2][2];
static void both_ways(int which, uint32_t fn, const uint32_t in[8], const uint32_t *a, int n, int pops, uint64_t no) {
  static const char *const what[] = {"a filter", "the expander"};
  memcpy(before, RC32_H(memory), ROOM);
  for (int s = 0; s < 2; s++) {
    memcpy(RC32_H(memory), before, ROOM);
    w32_native_effects.mode = s ? W32_NATIVE : W32_GAMES_OWN;
    const double t = now();
    run(rc32_lookup(fn), in, a, n, pops, KEPT, what[which], no);
    took[which][s] += now() - t;
    memcpy(after[s], RC32_H(memory), ROOM);
  }
  if (!same_floats(after[0], after[1], ROOM / 4)) differ(what[which], no);
  memcpy(RC32_H(memory), before, ROOM);
  w32_native_effects.mode = W32_BOTH;
  run(rc32_lookup(fn), in, a, n, pops, KEPT, what[which], no);
  if (w32_native_effects.bad) differ("the game's check finds something", no), w32_native_effects.bad = 0;
  if (!same_floats(RC32_H(memory), after[0], ROOM / 4)) differ("the game's with the check on", no);
  checks++;
}

static uint64_t filtered_samples, expanded_samples;
static void a_filter(uint64_t no) {
  const uint32_t filter = memory, numbers = memory + 0x40, state = memory + 0x800, in = memory + 0x1000;
  const uint32_t order = below(3) ? 1 : 1 + below(9), sections = below(3) ? 1 : below(5);
  const uint32_t n = below(20) ? 1 + below(SAMPLES) : 0;
  const uint32_t out = below(4) ? in + 4 * SAMPLES : in;  // (in place too)
  memset(RC32_H(memory), 0, 0x1000);
  wr(filter, order), wr(filter + 4, sections), wr(filter + 8, numbers), wr(filter + 0x18, state);
  const int odd = below(4) ? 0 : 4 + (int)below(3);
  for (uint32_t s = 0; s < (sections ? sections : 1); s++) {
    float *b = at(numbers) + 2 * (order + 1) * s;
    const float pole = 0.999f * (float)below(1000) / 1000;
    for (uint32_t k = 0; k < 2 * (order + 1); k++) {
      if (odd) *(uint32_t *)&b[k] = odd_float(odd);
      else b[k] = (float)(int32_t)rnd() / 2147483648.0f / (k > order ? (float)order + 1 : 1);
    }
    if (order == 1 && !odd && below(4)) b[0] = 0.5f * (1 - pole), b[1] = b[0], b[2] = 1, b[3] = -pole;
    for (uint32_t k = 0; k < order; k++) at(state)[s * order + k] = odd ? b[k] : 1e-3f * b[k];
    if (odd && below(2)) {  // what comes in and what goes out cancel, and the small number between them shows its place
      b[0] = 1, at(state)[s * order] = 0;
      for (uint32_t k = 1; k <= order; k++) b[order + 1 + k] = b[k] * 1e9f, b[k] = b[order + 1 + k];
    }
  }
  sound(at(in), SAMPLES, odd);
  both_ways(0, 0x1ab4100, (uint32_t[8]){0}, (uint32_t[]){n, in, out, filter}, 4, 0, no);
  filtered_samples += n * (uint64_t)(sections ? sections : 1);
}
static void an_expander(uint64_t no) {
  const uint32_t self = memory, buffer = memory + 0x40, asked = memory + 0x60, state = memory + 0x80;
  const uint32_t in = memory + 0x1000;
  const uint32_t channels = below(CHANNELS) + 1, each = SAMPLES, low = below(3) ? 0 : 8;
  memset(RC32_H(memory), 0, 0x1000);
  wr(self + 0x10, channels), *at(self + 0x14) = 0, wr(self + 0x14, 48000), wr(self + 0x20, state);
  *at(self + 0x1c) = 0.9f + 0.0001f * (float)below(1000);
  *at(asked) = -(float)below(60), *at(asked + 4) = below(8) ? 1 + 0.1f * (float)below(100) : 0;
  for (uint32_t k = 0; k < 2; k++) {  // a time, and the speed made of it
    const float time = 0.001f * (float)(1 + below(400));
    *at(asked + 8 + 4 * k) = time, *at(self + 0x24 + 8 * k) = below(10) ? time : 0;
    *at(self + 0x28 + 8 * k) = expf(-2.2f / (48000 * time));
  }
  *(uint8_t *)RC32_H(self + 0x34) = !below(3);
  wr(buffer, in), wr(buffer + 4, 3 | low);
  *(uint16_t *)RC32_H(buffer + 12) = (uint16_t)each, *(uint16_t *)RC32_H(buffer + 14) = (uint16_t)below(SAMPLES + 1);
  if (!below(12)) for (uint32_t k = 0; k < 4; k++) wr(asked + 4 * k, odd_float(4));
  for (uint32_t c = 0; c < channels; c++) {
    sound(at(in + 4 * each * c), each, 0);
    *at(state + 8 * c) = below(4) ? 0.1f * (float)below(300) : 0;
    *at(state + 8 * c + 4) = below(4) ? 1e-4f * (float)below(300) : 0;
  }
  both_ways(1, 0x1a08300, (uint32_t[8]){[ECX] = self}, (uint32_t[]){buffer, asked}, 2, 2, no);
  expanded_samples += channels * *(uint16_t *)RC32_H(buffer + 14);
}

void compare_all(int rounds) {
  memory = rc32_alloc(ROOM), before = malloc(ROOM), after[0] = malloc(ROOM), after[1] = malloc(ROOM);
  if (!memory || !before || !after[0] || !after[1]) fprintf(stderr, "no memory\n"), exit(2);
  for (int r = 0; r < rounds; r++) a_filter((uint64_t)r), an_expander((uint64_t)r);
  printf("a sample through a filter's section: the game's own %.1f ns, native %.1f; through the expander %.1f, %.1f\n",
         took[0][0] * 1e9 / (double)filtered_samples, took[0][1] * 1e9 / (double)filtered_samples,
         took[1][0] * 1e9 / (double)expanded_samples, took[1][1] * 1e9 / (double)expanded_samples);
}
