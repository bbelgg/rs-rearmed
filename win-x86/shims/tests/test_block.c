// The sound engine's smaller blocks (win32_block.c, RS_WWISE_BLOCK), without a game: stand-ins for the game's functions
// that do what the game's do, on a convolution of the test's own laid out as the game's, with responses of several
// pieces. The engine's block is what is asked for once it has started, a convolution's Init takes a response made for
// 128 frames, and sound comes through in blocks of 64 and of 32 as it does in blocks of 128, not a sample later, also
// where a block isn't full, on two channels, and anew after it was cleared. The silent output takes as many frames in a
// time as with blocks of 128.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_guestobj.h"
#include "win32_shims.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

enum { DATA = 0x10000000, SELF = DATA + 0x100, HEADER = DATA + 0x200, BINS = DATA + 0x300, STACK = DATA + 0x8000,
       IDLE = DATA + 0x9000, IO = DATA + 0xa000, TIME = DATA + 0xb000, FREQ = DATA + 0xc000, RINGS = DATA + 0xe000,
       HEAP = DATA + 0x10000, RESPONSE = DATA + 0x100000, ALL = 0x180000 };
enum { BLOCK = 128, SIZE = 256, PIECES = 6, CHANNELS = 2, FRAMES = 128 * 24, BINS_ALL = 129 };
static const uint16_t g_bins[PIECES] = {129, 129, 16, 129, 129, 129};  // (a piece can have fewer than a sum: a silent one here)
static int g_lines;
void rs_audio_log(const char *fmt, ...) { g_lines++; }
static int g_edits;  // the edits wwise_block_32
int rc_edit_enable(const char *group) { return strcmp(group, "wwise_block_32") ? -1 : (g_edits = 1, 0); }
int rc_edit_is_on(const char *group) { return !strcmp(group, "wwise_block_32") && g_edits; }

static uint32_t f32(uint32_t g) { return w32_rd32(SELF + g); }
static void done(rc_ctx *c, uint32_t eax, uint32_t pops) { w32_guest_ret(c, eax, pops); }

// --- the game's ---
void w32_block_init(void);
void RC_NFN(ak_init)(rc_ctx *c);
void RC_NFN(si_open)(rc_ctx *c);
void RC_FN(ak_conv_init)(rc_ctx *c);
void RC_FN(ak_conv_room)(rc_ctx *c);
void RC_FN(ak_conv_clear)(rc_ctx *c);
void RC_NFN(ak_conv_block)(rc_ctx *c);
void RC_FN(ak_effect_block)(rc_ctx *c);
void RC_FN(ak_idle_needed)(rc_ctx *c);
static int g_started, g_whole;  // the engine's start, and the blocks that took the game's own way
static uint32_t g_heap;
static void game(rc_ctx *c, void (*f)(rc_ctx *), uint32_t ecx, const uint32_t *args, int n) {
  uint32_t sp = (uint32_t)c->r[4], to = sp - 4 * (uint32_t)n - 4;
  w32_wr32(to, 0xdead);
  for (int k = 0; k < n; k++) w32_wr32(to + 4 + 4 * (uint32_t)k, args[k]);
  c->r[4] = to, c->r[1] = ecx;
  f(c);
  c->r[4] = sp;
}
void RC_WFN(ak_init)(rc_ctx *c) {
  g_started++;
  w32_wr32(RC_ADDR(ak_block_ms), w32_rd32(RC_ADDR(ak_block_frames)) / 48);
  done(c, 1, 0);
}
static uint32_t g_opened;  // the frames the guitar's stream was opened with
void RC_WFN(si_open)(rc_ctx *c) {
  g_opened = w32_rd32(RC_ADDR(guitar_input_frames));
  done(c, 0, 16);
}
void RC_WFN(ak_effect_block)(rc_ctx *c) { done(c, w32_rd32(RC_ADDR(ak_block_frames)) & 0xffff, 0); }
// The silent output's, 0x1a76c20: the blocks since the last time it had any, by the clock
static uint32_t g_clock;
void RC_WFN(ak_idle_needed)(rc_ctx *c) {
  const uint32_t self = (uint32_t)c->r[1], ms = w32_rd32(self + 0x14), blocks = w32_arg(c, 1);
  CHECK(ms);  // (the game divides by it)
  const uint32_t n = (g_clock - w32_rd32(self + 0x10)) / ms;
  w32_wr32(blocks, n);
  if (n) w32_wr32(self + 0x10, g_clock);
  done(c, 1, 4);
}
void RC_WFN(ak_conv_init)(rc_ctx *c) {
  uint32_t context = w32_arg(c, 2);
  memcpy(RC32_H(SELF + 0x30), RC32_H(HEADER), 48);
  game(c, RC_FN(ak_effect_block), context, NULL, 0);
  if (f32(0x30) != (uint32_t)c->r[0]) {
    done(c, 2, 16);
    return;
  }
  w32_wr32(SELF + 0x64, BINS), w32_wr32(SELF + 0x14, RESPONSE);
  game(c, RC_FN(ak_conv_room), SELF, (uint32_t[]){0, CHANNELS}, 2);
  done(c, (uint32_t)c->r[0], 16);
}
static uint32_t ring_bytes(void) { return *(uint16_t *)RC32_H(SELF + 0x54) * f32(0x4c) * 8; }
void RC_WFN(ak_conv_room)(rc_ctx *c) {
  uint32_t channels = w32_arg(c, 2);
  w32_wr32(SELF + 0x60, channels), w32_wr32(SELF + 0x1c, RINGS);
  for (uint32_t k = 0; k < channels; k++, g_heap += ring_bytes() + 64) {  // (what nobody has cleared, and a guard)
    w32_wr32(RINGS + 4 * k, g_heap);
    memset(RC32_H(g_heap), 0x7f, ring_bytes() + 64);
  }
  CHECK(g_heap < RESPONSE);
  done(c, 1, 8);
}
static void guards(void) {
  for (uint32_t k = 0, end; k < CHANNELS; k++) {
    end = k + 1 < CHANNELS ? w32_rd32(RINGS + 4 * k + 4) : g_heap;
    for (uint32_t i = 1; i <= 16; i++) CHECK(w32_rd32(end - 4 * i) == 0x7f7f7f7f);
  }
}
void RC_WFN(ak_conv_clear)(rc_ctx *c) {
  for (uint32_t k = 0; k < f32(0x60); k++) memset(RC32_H(w32_rd32(RINGS + 4 * k)), 0, ring_bytes());
  w32_wr32(SELF + 0x20, 0);
  done(c, 0, 0);
}
// The transforms, by their sums: (plan, time, freq) and (plan, freq, time), neither with a scale
void RC_FN(ak_fftr)(rc_ctx *c) {
  const float *x = RC32_H(w32_arg(c, 2));
  float *f = RC32_H(w32_arg(c, 3));
  CHECK(w32_arg(c, 1) == 0x11);
  for (int k = 0; k <= SIZE / 2; k++) {
    double re = 0, im = 0;
    for (int i = 0; i < SIZE; i++) re += x[i] * cos(2 * M_PI * k * i / SIZE), im -= x[i] * sin(2 * M_PI * k * i / SIZE);
    f[2 * k] = (float)re, f[2 * k + 1] = (float)im;
  }
  done(c, 0, 0);
}
void RC_FN(ak_fftri)(rc_ctx *c) {
  const float *f = RC32_H(w32_arg(c, 2));
  float *x = RC32_H(w32_arg(c, 3));
  CHECK(w32_arg(c, 1) == 0x22);
  for (int i = 0; i < SIZE; i++) {
    double sum = f[0] + (i & 1 ? -1 : 1) * f[SIZE];
    for (int k = 1; k < SIZE / 2; k++)
      sum += 2 * (f[2 * k] * cos(2 * M_PI * k * i / SIZE) - f[2 * k + 1] * sin(2 * M_PI * k * i / SIZE));
    x[i] = (float)sum;
  }
  done(c, 0, 0);
}
void RC_FN(fft_complex_mac)(rc_ctx *c) {
  float *sum = RC32_H(w32_arg(c, 1));
  const float *a = RC32_H(w32_arg(c, 2)), *b = RC32_H(w32_arg(c, 3));
  CHECK((uint32_t)c->r[1] == SELF);
  for (uint32_t k = 0, n = w32_arg(c, 4); k < n; k++) {
    sum[2 * k] += a[2 * k] * b[2 * k] - a[2 * k + 1] * b[2 * k + 1];
    sum[2 * k + 1] += a[2 * k] * b[2 * k + 1] + a[2 * k + 1] * b[2 * k];
  }
  done(c, 0, 16);
}
// A block as the game does it, 0x1a03c00
void RC_WFN(ak_conv_block)(rc_ctx *c) {
  uint32_t a[7], pieces = f32(0x4c), bins = *(uint16_t *)RC32_H(SELF + 0x54), at = f32(0x20), piece = RESPONSE;
  for (int k = 0; k < 7; k++) a[k] = w32_arg(c, k + 1);
  uint32_t ring = w32_rd32(RINGS + 4 * a[5]), now = ring + at % pieces * bins * 8;
  g_whole++;
  memcpy(RC32_H(a[2]), RC32_H(a[0]), 4 * a[1]);
  memset(RC32_H(a[2] + 4 * a[1]), 0, 4 * (SIZE - a[1]));
  game(c, RC_FN(ak_fftr), 0, (uint32_t[]){0x11, a[2], a[3]}, 3);
  for (uint32_t k = 0; k < pieces; piece += 8 * g_bins[k++])
    game(c, RC_FN(fft_complex_mac), SELF, (uint32_t[]){ring + (at + k) % pieces * bins * 8, a[3], piece, g_bins[k]}, 4);
  memcpy(RC32_H(a[3]), RC32_H(now), 8 * bins);
  memset(RC32_H(a[3] + 8 * bins), 0, 4 * (SIZE + 2) - 8 * bins);
  game(c, RC_FN(ak_fftri), 0, (uint32_t[]){0x22, a[3], a[2]}, 3);
  for (uint32_t i = 0; i < BLOCK; i++) ((float *)RC32_H(a[0]))[i] = ((float *)RC32_H(a[2]))[BLOCK + i] / SIZE;
  memset(RC32_H(now), 0, 8 * bins);
  done(c, 0, 28);
}

// --- the test ---
static double noise(void) {
  static uint32_t s = 1;
  s = s * 1664525u + 1013904223u;
  return (double)(int32_t)s / 2147483648.0;
}
static void call(void (*f)(rc_ctx *), uint32_t ecx, const uint32_t *args, int n) {
  rc_ctx c;
  memset(&c, 0, sizeof c);
  c.r[4] = STACK + 0x1000;
  game(&c, f, ecx, args, n);
}
// The sound through the convolution in the engine's blocks of N frames, the last block FULL frames of it
static void through(const float *in, float *out, uint32_t n, uint32_t full) {
  call(RC_FN(ak_conv_clear), SELF, NULL, 0);
  for (uint32_t at = 0; at < FRAMES; at += n) {
    const uint32_t given = at + n == FRAMES ? full : n;
    for (uint32_t ch = 0; ch < CHANNELS; ch++) {
      for (uint32_t i = 0; i < n; i++) ((float *)RC32_H(IO))[i] = i < given ? in[at + i] * (ch ? -0.5f : 1.0f) : 0;
      call(RC_NFN(ak_conv_block), SELF, (uint32_t[]){IO, given, TIME, FREQ, 0, ch, 0}, 7);
      memcpy(out + ch * FRAMES + at, RC32_H(IO), 4 * n);
    }
    // the plug-in's own count, which its Execute moves on and starts over
    w32_wr32(SELF + 0x20, f32(0x20) + 1 < f32(0x4c) ? f32(0x20) + 1 : 0);
  }
}
static double apart(const float *a, const float *b, uint32_t n) {
  double most = 0, off = 0;
  for (uint32_t i = 0; i < n; i++) most = fmax(most, fabs(a[i])), off = fmax(off, fabs(a[i] - b[i]));
  return off / most;
}
// The frames the silent output takes in 1000 steps of STEP milliseconds, with a block's as its Init has them, 0x1a76b80
static uint32_t idle(uint32_t step) {
  const uint32_t n = w32_rd32(RC_ADDR(ak_block_frames));
  uint32_t all = 0;
  w32_wr32(IDLE + 0x10, g_clock), w32_wr32(IDLE + 0x14, 1000 * n / 48000);
  for (int i = 0; i < 1000; i++) {
    g_clock += step;
    call(RC_FN(ak_idle_needed), IDLE, (uint32_t[]){IDLE + 0x40}, 1);
    all += w32_rd32(IDLE + 0x40) * n;
  }
  return all;
}
int main(int argc, char **argv) {
  const int n = argc > 1 ? atoi(argv[1]) : 0;
  static float in[FRAMES], out[2 * FRAMES], want[2 * FRAMES];
  CHECK(!rc32_mem_init());
  CHECK(!mprotect(RC32_H(DATA), ALL, PROT_READ | PROT_WRITE));
  CHECK(!mprotect(RC32_H(RC_ADDR(ak_block_frames) & ~0xffffu), 0x10000, PROT_READ | PROT_WRITE));
  CHECK(!mprotect(RC32_H(RC_ADDR(ak_block_ms) & ~0xffffu), 0x10000, PROT_READ | PROT_WRITE));
  g_heap = HEAP;
  static const uint32_t header[12] = {BLOCK, SIZE, 48000, 1, 0, 0, 0, PIECES, 661, BINS_ALL, 0, 0};
  memcpy(RC32_H(HEADER), header, sizeof header), memcpy(RC32_H(BINS), g_bins, sizeof g_bins);
  w32_wr32(SELF + 4, 0x11), w32_wr32(SELF + 8, 0x22);
  // a response of five blocks, silent in its second and third, as the banks have one: a piece for each block, of the 256
  // frames that end with it
  static float h[(PIECES + 1) * BLOCK];
  for (int i = 0; i < 5 * BLOCK; i++) h[BLOCK + i] = i / BLOCK == 1 || i / BLOCK == 2 ? 0 : (float)(noise() * exp(-i / 200.0));
  float *to = RC32_H(RESPONSE);
  for (int p = 0; p < PIECES; to += 2 * g_bins[p++])
    for (int k = 0; k < g_bins[p]; k++) {
      double re = 0, im = 0;
      for (int i = 0; i < SIZE; i++) {
        re += h[p * BLOCK + i] * cos(2 * M_PI * k * i / SIZE);
        im -= h[p * BLOCK + i] * sin(2 * M_PI * k * i / SIZE);
      }
      to[2 * k] = (float)re, to[2 * k + 1] = (float)im;
    }
  for (int i = 0; i < FRAMES; i++) in[i] = (float)(noise() * 0.5);

  // as the game has it
  unsetenv("RS_WWISE_BLOCK");
  w32_wr32(RC_ADDR(ak_block_frames), 128);
  call(RC_NFN(ak_init), 0, (uint32_t[]){0, 0}, 2);
  CHECK(g_started == 1 && w32_rd32(RC_ADDR(ak_block_frames)) == 128);
  w32_wr32(RC_ADDR(guitar_input_frames), 128);
  call(RC_NFN(si_open), 0, (uint32_t[]){0, 0, 0, 0}, 4);
  CHECK(g_opened == 128);
  call(RC_FN(ak_conv_init), SELF, (uint32_t[]){0, 0, 0, 0}, 4);
  CHECK(f32(0x1c) == RINGS && f32(0x4c) == PIECES);
  through(in, want, 128, 128);
  CHECK(g_whole == FRAMES / 128 * CHANNELS && !g_lines);
  guards();
  double most = 0, off = 0;  // (and it is the response's: against the plain sum)
  for (int i = 0; i < FRAMES; i++) {
    double sum = 0;
    for (int k = 0; k < 5 * BLOCK && k <= i; k++) sum += h[BLOCK + k] * in[i - k];
    most = fmax(most, fabs(sum)), off = fmax(off, fabs(sum - want[i]));
  }
  CHECK(off < 1e-5 * most);
  const uint32_t idle_1 = idle(1), idle_10 = idle(10);
  CHECK(idle_1 == 64000 && idle_10 == 640000);

  // a block that isn't one: the same
  setenv("RS_WWISE_BLOCK", "48", 1);
  call(RC_NFN(ak_init), 0, (uint32_t[]){0, 0}, 2);
  CHECK(w32_rd32(RC_ADDR(ak_block_frames)) == 128 && g_lines == 1);

  char text[16];
  snprintf(text, sizeof text, "%d", n);
  setenv("RS_WWISE_BLOCK", text, 1);
  w32_block_init();
  CHECK(g_edits == (n == 32));
  call(RC_NFN(ak_init), 0, (uint32_t[]){0, 0}, 2);
  CHECK(w32_rd32(RC_ADDR(ak_block_ms)) == (n == 64 ? 1u : 2u));  // (none is 0: the engine divides by it)
  CHECK(g_started == 3 && w32_rd32(RC_ADDR(ak_block_frames)) == (uint32_t)n && g_lines == 2);
  CHECK(idle(1) == idle_1 && idle(10) == idle_10);
  w32_wr32(RC_ADDR(guitar_input_frames), 128);  // (as the input's constructor does, once the engine runs)
  call(RC_NFN(si_open), 0, (uint32_t[]){0, 0, 0, 0}, 4);
  CHECK(g_opened == (uint32_t)n);
  g_heap = HEAP, g_whole = 0;
  call(RC_FN(ak_conv_init), SELF, (uint32_t[]){0, 0, 0, 0}, 4);
  CHECK(f32(0x4c) == PIECES && g_lines == (n < 128 ? 3 : 2));
  through(in, out, (uint32_t)n, (uint32_t)n);
  off = apart(want, out, 2 * FRAMES);
  through(in, out, (uint32_t)n, (uint32_t)n);  // (cleared, it begins anew)
  CHECK(apart(want, out, 2 * FRAMES) == off);
  CHECK(g_whole == (n < 128 ? 0 : 2 * FRAMES / 128 * CHANNELS) && f32(0x4c) == PIECES);
  guards();
  through(in, out, (uint32_t)n, (uint32_t)n / 2);
  for (int i = FRAMES - n / 2; i < FRAMES; i++) in[i] = 0;
  through(in, want, (uint32_t)n, (uint32_t)n);
  CHECK(apart(want, out, 2 * FRAMES) == 0);
  printf("block: %d frames at a time: the sound of a convolution of %d pieces is %.1g of the loudest from the game's\n", n, PIECES,
         off);
  CHECK(off < 1e-5);
  return 0;
}
