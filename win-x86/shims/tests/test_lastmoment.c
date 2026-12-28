// Mixing at the last moment (win32_lastmoment.c), without a game: stand-ins for the game's four functions on a sink and
// a guitar's buffer of the test's own, laid out as the game's, with an engine's thread that waits for its event and an
// output that calls back every 2.7 ms. With the switch off, the pieces are the game's: as many ready as LatencyBuffer
// says. With it on, each piece is mixed after its callback began, none is lost, and an engine that is late has its
// piece played late. An argument is the frames of a piece: 128 without, as the game has its engine.
#include <math.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_guestobj.h"
#include "win32_shims.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

// --- what the file under test calls ---
static _Atomic int g_on;
int wa_host_asks(void) { return g_on; }
int wa_host_lean(void) { return g_on; }
int rs_audio_env_on(const char *name, int dflt) { return dflt; }
static int g_realtime, g_lines;
void rs_audio_make_realtime(uint32_t frames, double rate, const char *who) { g_realtime++; }
void rs_audio_log(const char *fmt, ...) { g_lines++; }
static pthread_mutex_t g_locks[2] = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER};
enum { DATA = 0x10000000, SINK = DATA + 0x100, ENGINE = DATA + 0x800, PIECES = DATA + 0x1000, OUT = DATA + 0x8000,
       GUITAR = DATA + 0x10000, BUFFER = DATA + 0x18000, SOUND = DATA + 0x18100, STACK = DATA + 0x20000, EVENT = 0x44 };
static pthread_mutex_t *lock_of(uint32_t cs) {
  CHECK(cs == GUITAR + RC_OFF(guitar_lock));
  return &g_locks[1];
}
void w32_cs_enter(rc_ctx *c, uint32_t cs) { pthread_mutex_lock(lock_of(cs)); }
void w32_cs_leave(uint32_t cs) { pthread_mutex_unlock(lock_of(cs)); }
static sem_t g_event;
int w32_event_signal(uint32_t handle) {
  CHECK(handle == EVENT);
  int n;
  sem_getvalue(&g_event, &n);  // (an event that resets itself: signalled once however often)
  if (!n) sem_post(&g_event);
  return 1;
}

// --- the game's ---
void RC_FN(ak_sink_callback)(rc_ctx *c);
void RC_FN(ak_sink_needed)(rc_ctx *c);
void RC_FN(ak_render_piece)(rc_ctx *c);
void RC_FN(guitar_source_fill)(rc_ctx *c);
static int FRAMES = 128;
enum { PLACES = 16, READY = 2 };  // (READY: LatencyBuffer)
static double ms_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
static uint8_t *ready_of(uint32_t k) { return RC32_H(SINK + RC_OFF(ak_sink_places) + 8 * (k % PLACES) + 4); }
static uint32_t g_serial, g_write;
static _Atomic int g_slow;  // ms the next piece takes to mix
static void done(rc_ctx *c, uint32_t eax, uint32_t pops) { c->r[0] = eax, c->r[4] += 4 + pops; }

void RC_WFN(ak_sink_callback)(rc_ctx *c) {
  uint32_t play = w32_rd32(SINK + RC_OFF(ak_sink_play)), out = w32_arg(c, 2);
  if (__atomic_load_n(ready_of(play), __ATOMIC_ACQUIRE)) {
    memcpy(RC32_H(out), RC32_H(w32_rd32(SINK + RC_OFF(ak_sink_places) + 8 * play)), FRAMES * 8);
    __atomic_store_n(ready_of(play), 0, __ATOMIC_RELEASE);
    w32_wr32(SINK + RC_OFF(ak_sink_play), (play + 1) % PLACES);
  }
  w32_event_signal(EVENT);
  done(c, 0, 0);
}
void RC_WFN(ak_sink_needed)(rc_ctx *c) {
  uint32_t n = 0;
  for (int k = 0; k < PLACES; k++) n += __atomic_load_n(ready_of(k), __ATOMIC_ACQUIRE);
  w32_wr32(w32_arg(c, 1), n < READY ? READY - n : 0);
  done(c, 1, 4);
}
void RC_WFN(ak_render_piece)(rc_ctx *c) {
  int slow = atomic_exchange(&g_slow, 0);
  double when = ms_now();
  if (slow) nanosleep(&(struct timespec){0, slow * 1000000L}, NULL);
  double *to = RC32_H(w32_rd32(SINK + RC_OFF(ak_sink_places) + 8 * (g_write % PLACES)));
  to[0] = ++g_serial, to[1] = when;
  CHECK(!*ready_of(g_write));  // (never over one that has not been played)
  __atomic_store_n(ready_of(g_write++), 1, __ATOMIC_RELEASE);
  done(c, 0, 0);
}
void RC_WFN(guitar_source_fill)(rc_ctx *c) {
  uint32_t self = (uint32_t)c->r[1], buffer = w32_arg(c, 1), n = FRAMES * 4;
  uint32_t *waiting = RC32_H(self + RC_OFF(guitar_waiting));
  uint8_t *data = RC32_H(self + RC_OFF(guitar_data));
  if (*waiting >= n) {
    memcpy(RC32_H(w32_rd32(buffer)), data, n);
    memmove(data, data + n, *waiting -= n);
  }
  done(c, 0, 4);
}

static void call(void (*f)(rc_ctx *), uint32_t stack, uint32_t ecx, const uint32_t *args, int n) {
  rc_ctx c;
  memset(&c, 0, sizeof c);
  w32_wr32(stack, 0xdead);
  for (int k = 0; k < n; k++) w32_wr32(stack + 4 + 4 * k, args[k]);
  c.r[4] = stack, c.r[1] = ecx;
  f(&c);
}

// The engine's thread: as long as its event is not signalled, asleep; then what it needs, mixed
static _Atomic int g_running;
static void *engine(void *arg) {
  uint32_t stack = STACK + 0x1000, answer = stack + 0x100;
  while (g_running) {
    sem_wait(&g_event);
    call(RC_FN(ak_sink_needed), stack, SINK, &answer, 1);
    for (uint32_t n = w32_rd32(answer); n; n--) call(RC_FN(ak_render_piece), stack, 0, NULL, 0);
  }
  return NULL;
}

// The output's callbacks for a second: the piece each played, how old it was when the callback had it, against its
// start
static struct { double serial, mixed_after; } g_played[400];
static void play(int calls, int late_at) {
  const uint32_t args[6] = {0, OUT, (uint32_t)FRAMES, 0, 0, SINK};
  double next = ms_now();
  for (int k = 0; k < calls; k++) {
    if (k == late_at) atomic_store(&g_slow, 25);  // (longer than the callback waits)
    double begun = ms_now(), *out = RC32_H(OUT);
    out[0] = -1, out[1] = 0;
    call(RC_FN(ak_sink_callback), STACK, 0, args, 6);
    g_played[k].serial = out[0], g_played[k].mixed_after = out[1] - begun;
    next += FRAMES / 48.0;
    double left = next - ms_now();
    if (left > 0) nanosleep(&(struct timespec){0, (long)(left * 1e6)}, NULL);
    else next = ms_now();
  }
}

static void output(void) {
  pthread_t t;
  sem_init(&g_event, 0, 0);
  g_running = 1;
  pthread_create(&t, NULL, engine, NULL);
  w32_event_signal(EVENT);
  nanosleep(&(struct timespec){0, 20000000}, NULL);

  play(100, -1);  // off: the piece played was mixed when the one two before it was taken
  int behind = 0;
  for (int k = 20; k < 100; k++) behind += g_played[k].mixed_after < -1;
  CHECK(g_played[99].serial == 100 && behind > 70 && !g_realtime);

  g_on = 1;  // on: the two that are ready go first, then each is mixed when it is asked for
  play(200, -1);
  int after = 0;
  for (int k = 0; k < 200; k++) CHECK(g_played[k].serial == 101 + k);
  for (int k = 2; k < 200; k++) after += g_played[k].mixed_after >= 0;
  CHECK(after == 198 && g_realtime == 1);

  play(100, 30);  // a piece that takes 25 ms: silence for it, then it, none lost, and the next as they were
  int silent = 0;
  double last = 300;
  for (int k = 0; k < 100; k++) {
    if (!g_played[k].serial) {
      silent++;
      continue;
    }
    CHECK(g_played[k].serial == last + 1);
    last = g_played[k].serial;
  }
  after = 0;
  for (int k = 50; k < 100; k++) after += g_played[k].mixed_after >= 0;
  printf("lastmoment: %d silent callbacks for a piece 25 ms late\n", silent);
  CHECK(silent >= 1 && silent <= 5 * 128 / FRAMES && after == 50);

  nanosleep(&(struct timespec){0, 200000000}, NULL);  // no callback for a while: as the game has it
  w32_event_signal(EVENT);
  nanosleep(&(struct timespec){0, 20000000}, NULL);
  CHECK(*ready_of(g_write - 1) && *ready_of(g_write - 2) && !*ready_of(g_write - 3));

  g_running = 0;
  w32_event_signal(EVENT);
  pthread_join(t, NULL);
}

// The guitar's buffer: a slow sine written in pieces, KEPT of them always waiting, and read as the engine reads
static double g_wrote, g_most_step;
static void guitar_write(int pieces) {
  uint32_t *waiting = RC32_H(GUITAR + RC_OFF(guitar_waiting));
  for (int i = 0; i < pieces * FRAMES; i++, *waiting += 4, g_wrote++) {
    float v = (float)sin(g_wrote * 2 * M_PI * 100 / 48000);
    memcpy((uint8_t *)RC32_H(GUITAR + RC_OFF(guitar_data)) + *waiting, &v, 4);
  }
}
static uint32_t g_heard;
static void heard(rc_ctx *c) {  // (the note detection's: each piece, with whose it is)
  CHECK(w32_arg(c, 1) == 2 && w32_arg(c, 2) == SOUND && w32_arg(c, 3) == (uint32_t)FRAMES);
  g_heard++;
  w32_guest_ret(c, 0, 0);
}
static void guitar_read(void) {
  static const uint32_t arg = BUFFER;
  static float last;
  memset(RC32_H(SOUND), 0, FRAMES * 4);
  call(RC_FN(guitar_source_fill), STACK, GUITAR, &arg, 1);
  const float *x = RC32_H(SOUND);
  for (int i = 0; i < FRAMES; i++) g_most_step = fmax(g_most_step, fabsf(x[i] - last)), last = x[i];
}
static uint32_t guitar_waiting_now(void) { return w32_rd32(GUITAR + RC_OFF(guitar_waiting)) / ((uint32_t)FRAMES * 4); }

static void guitar(void) {
  uint16_t bytes = 4, most = (uint16_t)FRAMES;
  const int look = 4096 / FRAMES, lower = 524288 / FRAMES;  // (reads)
  memcpy(RC32_H(GUITAR + RC_OFF(guitar_frame_bytes)), &bytes, 2);
  memcpy(RC32_H(BUFFER + RC_OFF(ak_buffer_most)), &most, 2);
  w32_wr32(BUFFER, SOUND);
  g_on = 0;
  guitar_write(3);  // off: what is there stays there
  for (int k = 0; k < 200; k++) guitar_write(1), guitar_read();
  CHECK(guitar_waiting_now() == 3);

  g_on = 1;  // on: gone after 85 ms of reads that never needed it, without a jump in the sound: one left at each read
  g_most_step = 0;
  int k = 0;
  for (; k < 200 && guitar_waiting_now(); k++) guitar_write(1), guitar_read();
  double step = 2 * M_PI * 100 / 48000;
  printf("lastmoment: 3 pieces of the guitar's given up at the read %d, no step over %.1f of the sine's own\n", k,
         g_most_step / step);
  CHECK(k == look && g_most_step < (FRAMES < 64 ? 6 : 3) * step && g_lines == 1);
  for (k = 0; k < 200; k++) guitar_write(1), guitar_read();
  CHECK(!guitar_waiting_now());

  guitar_read();  // a read too many: the input doesn't come evenly, and one more is left from then on
  guitar_write(3);
  for (k = 0; k < 200 && guitar_waiting_now() > 1; k++) guitar_write(1), guitar_read();
  CHECK(k <= look);
  for (k = 0; k < 2000; k++) guitar_write(1), guitar_read();
  CHECK(guitar_waiting_now() == 1);
  for (k = 0; k < 100; k++) guitar_read(), guitar_write(2), guitar_read();  // (it was needed: never short again)
  for (k = 0; k < 3 * lower && guitar_waiting_now(); k++) guitar_write(1), guitar_read();
  CHECK(k > 2 * lower - 100 && k < 2 * lower + 108);  // and gone once as many reads in a row had it and didn't need it

  for (k = 0; k < 500; k++) guitar_read();  // an input that has stopped: one short read, not 500
  guitar_write(6);
  for (k = 0; k < 200; k++) guitar_write(1), guitar_read();
  CHECK(guitar_waiting_now() == 1);
  if (FRAMES == 128) return;

  // a piece smaller than the game's: an input that gives 1,024 frames at once is not dropped as too much, and more than
  // 1,792 are; the note detection hears each piece
  w32_wr32(GUITAR + RC_OFF(guitar_waiting), 0);
  const uint32_t fn = w32_hostfn_direct("heard", heard), all = 1024 / (uint32_t)FRAMES;
  w32_wr32(GUITAR + RC_OFF(guitar_heard), fn), w32_wr32(GUITAR + RC_OFF(guitar_player), 2);
  g_on = 0;
  g_heard = 0;
  for (k = 0; k < 20; k++) {
    guitar_write((int)all);
    for (uint32_t i = 0; i < all; i++) {
      CHECK(guitar_waiting_now() == all - i);
      guitar_read();
    }
  }
  CHECK(!guitar_waiting_now() && g_heard == 20 * all);
  guitar_write(1824 / FRAMES + 1), guitar_read();
  CHECK(!guitar_waiting_now());
}

int main(int argc, char **argv) {
  if (argc > 1) FRAMES = atoi(argv[1]);
  CHECK(!rc32_mem_init());
  CHECK(!mprotect(RC32_H(DATA), 0x40000, PROT_READ | PROT_WRITE));
  CHECK(!mprotect(RC32_H(RC_ADDR(ak_audio_mgr) & ~0xffffu), 0x10000, PROT_READ | PROT_WRITE));
  w32_wr32(RC_ADDR(ak_audio_mgr), ENGINE);
  CHECK(!mprotect(RC32_H(RC_ADDR(ak_block_frames) & ~0xffffu), 0x10000, PROT_READ | PROT_WRITE));
  w32_wr32(RC_ADDR(ak_block_frames), (uint32_t)FRAMES);
  w32_wr32(ENGINE + RC_OFF(ak_mgr_wake), EVENT);
  for (int k = 0; k < PLACES; k++) w32_wr32(SINK + RC_OFF(ak_sink_places) + 8 * k, PIECES + k * FRAMES * 8);
  uint16_t frame = 8;
  memcpy(RC32_H(SINK + RC_OFF(ak_sink_frame_bytes)), &frame, 2);
  output();
  guitar();
  printf("lastmoment: pieces of %d frames: ok\n", FRAMES);
  return 0;
}
