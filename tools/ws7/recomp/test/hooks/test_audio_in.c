// The guitar's input queues with the lean queue (overrides/src/audio_in.c, RS_AUDIO_INPUT_LEAN), without a game: two
// players' queues, read one after the other as the engine reads them, on a clock of the test's own. What one queue
// does (it stops, it needs its spare slot) must leave the other's state alone.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int64_t now_ns = 1000000000;
static void (*napping)(void);  // what happens while a read waits
static int test_clock(clockid_t id, struct timespec *t) {
  (void)id;
  t->tv_sec = now_ns / 1000000000, t->tv_nsec = now_ns % 1000000000;
  return 0;
}
static int test_nap(const struct timespec *t, struct timespec *left) {
  (void)left;
  now_ns += t->tv_nsec;
  if (napping) napping();
  return 0;
}
#define clock_gettime test_clock
#define nanosleep test_nap
#include "../../overrides/src/audio_in.c"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

uint64_t rc_slide;
_Atomic uint32_t rs_audio_out_frames = 256;
int rs_audio_env_on(const char *name, int dflt) { return !strcmp(name, "RS_AUDIO_INPUT_LEAN") ? 1 : dflt; }
static uint32_t block_frames = 256;
uint32_t rs_audio_block_frames(void) { return block_frames; }
int rs_audio_log_on(void) { return 0; }
void rs_audio_log(const char *fmt, ...) { (void)fmt; }
void rs_audio_chan_report(void) {}

enum { SLOT = 512, ROOM = 256 };  // a slot of 128 frames, so a block of the engine's reads two
typedef struct { _Alignas(16) uint8_t q[ROOM]; uint8_t buf[Q_SLOTS][SLOT]; unsigned wr; float last; } queue;

static void queue_init(queue *k) {
  memset(k, 0, sizeof *k);
  for (int i = 0; i < Q_SLOTS; i++) Q_BUF(k->q, i) = k->buf[i];
  Q_SIZE(k->q) = SLOT;
  pthread_mutex_init(Q_LOCK(k->q), NULL);
}
static void push(queue *k) {  // the input's next buffer
  static float count;
  *(float *)(void *)k->buf[k->wr] = ++count;
  k->last = count;
  *Q_FLAG(k->q, k->wr) = 1;
  k->wr = Q_WR(k->q) = next_slot((uint16_t)k->wr);
}
static unsigned filled(queue *k) {
  unsigned n = 0;
  for (int i = 0; i < Q_SLOTS; i++) n += *Q_FLAG(k->q, i) == 1;
  return n;
}
static _Alignas(4) uint8_t out[SLOT];
static unsigned read_slot(queue *k) {
  rc_ctx c;
  uint64_t stack[4] = {0};
  memset(&c, 0, sizeof c);
  c.r[4] = (uint64_t)(uintptr_t)stack;
  c.r[7] = (uint64_t)(uintptr_t)k->q, c.r[6] = (uint64_t)(uintptr_t)out, c.r[2] = SLOT;
  RC_FN(input_queue_read)(&c);
  return (unsigned)c.r[0];
}

static queue one, two;
static int naps;
static void two_comes(void) {
  if (++naps == 3) push(&two);
}

int main(void) {
  queue_init(&one);
  queue_init(&two);

  // Player 1's input stopped: Player 2's read, right after it, still waits for the slot that is about to come
  push(&two);
  CHECK(read_slot(&one) == 0 && read_slot(&two) == SLOT);
  now_ns += 5000000;
  napping = two_comes;
  CHECK(read_slot(&one) == 0 && naps == 0);  // (it doesn't run: no wait)
  CHECK(read_slot(&two) == SLOT && naps == 3);
  napping = NULL;

  // eight waits for nothing give Player 2 the spare slot, and Player 1 none
  for (int i = 0; i < MISSES_BEFORE_SPARE; i++) {
    CHECK(state_of(two.q)->spare == 0);
    CHECK(read_slot(&two) == 0);
    now_ns += 5000000;
    push(&two);
    CHECK(read_slot(&two) == SLOT);
    now_ns += 5000000;
  }
  CHECK(state_of(two.q)->spare == 1 && state_of(one.q)->spare == 0);

  // both with their spare: Player 1's is needed (two slots there), Player 2's is not (three), for longer than the half
  // minute after which it is given up. Player 2's goes though it is read second, and Player 1's stays
  state_of(one.q)->spare = 1;
  for (int block = 0; block < 6000; block++) {
    while (filled(&one) < 2) push(&one);
    while (filled(&two) < 3) push(&two);
    CHECK(read_slot(&one) == SLOT && read_slot(&one) == SLOT);
    now_ns += 20000;
    CHECK(read_slot(&two) == SLOT && read_slot(&two) == SLOT);
    now_ns += 5333333;
  }
  CHECK(state_of(two.q)->spare == 0 && state_of(one.q)->spare == 1);

  // the game's ten inputs each keep their state
  static queue more[QUEUES - 2];
  for (int i = 0; i < QUEUES - 2; i++) queue_init(&more[i]), read_slot(&more[i]);
  CHECK(state_of(two.q)->spare == 0 && state_of(one.q)->spare == 1);

  // an input that ran before the engine read it (its writer has gone over the oldest slots): the newest are kept, in
  // their order, for every point the writer may have got to, and no block goes without its sound after
  block_frames = 128, rs_audio_out_frames = 128;  // (a block reads one slot)
  for (int before = Q_SLOTS; before < 3 * Q_SLOTS; before++) {
    static queue late;
    queue_init(&late);
    state_of(late.q)->spare = 1;
    for (int i = 0; i < before; i++) push(&late);
    CHECK(read_slot(&late) == SLOT && filled(&late) == 1);
    for (int i = 0; i < 20; i++) {
      now_ns += 2666667;
      push(&late);
      CHECK(read_slot(&late) == SLOT);
      if (i > 0) CHECK(*(float *)(void *)out == late.last - 1);  // (the first is faded into)
    }
  }
  // A smaller block, with an output that takes several at a time, and two devices whose clocks drift apart (50
  // millionths, ten minutes): the queue has room for no more than one call's blocks, and stays right. An odd slot goes, crossfaded,
  // as the sooner clock is ahead by one; none is written over, and no block goes without its sound
  g_lean = 0, block_frames = 64;
  for (uint32_t frames = 64; frames <= 256; frames *= 2) {
    static queue drift;
    double in = 0, step = 64 / 48000.0 * (1 - 50e-6);
    unsigned over = 0, empty = 0;
    unsigned long dropped = atomic_load(&g_dropped);
    rs_audio_out_frames = frames;
    queue_init(&drift);
    Q_SIZE(drift.q) = 64 * 4;
    *state_of(drift.q) = (queue_state){.q = drift.q, .spare = 1};
    for (int call = 1; call <= (int)(600 * 48000 / frames); call++) {
      double now = call * (double)frames / 48000;
      for (; in < now; in += step) over += *Q_FLAG(drift.q, drift.wr) == 1, push(&drift);
      now_ns = (int64_t)(now * 1e9) + 1000000000000;
      for (uint32_t k = 0; k < frames / 64; k++) empty += read_slot(&drift) == 0;
    }
    dropped = atomic_load(&g_dropped) - dropped;
    printf("audio_in: blocks of 64, %u frames a call: %u written over, %u empty, %lu dropped\n",
           frames, over, empty, dropped);
    CHECK(over <= 1 && empty <= 1 && dropped >= 20 && dropped <= 25);
  }
  puts("audio_in: ok");
  return 0;
}
