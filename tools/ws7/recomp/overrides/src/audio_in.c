// Override module `audio`, input side (src/audio.h): the SoundInput queue reader, with a trim.
//
// The cable's IOProc (0x10133c6d0) pushes each I/O buffer (128 mono floats) into a 5-slot queue (writer
// 0x10133b280: copies a whole slot under the lock, marks it filled, advances its index and never waits; it
// overwrites the slot if the reader is behind). The Wwise thread drains it oldest first through
// 0x10133b310(q, dst, bytes) when the Audio Input source needs samples (0x10133c620). Queue layout:
//   +0x08 + 8i slot buffers (5)    +0x30 + 4i filled flags (1 = filled)    +0x44 u16 slot size (bytes)
//   +0x46 u16 read offset          +0x48 u16 write index (writer)          +0x4a u16 read index
//   +0x4c u8 writer overrun        +0x4d u8 reader found the slot empty    +0x50 pthread mutex
//
// The Wwise thread reads in bursts (after each output callback), so the queue's standing depth is set by
// the phase at start-up and the clock drift between the cable and the output device: 0-3 slots of stale
// audio (up to 8 ms) for the whole session. The trim (RS_AUDIO_INPUT_TRIM=0 turns it off): when a read
// starts a fresh slot and more slots are filled than one burst needs plus one, the oldest are dropped. A
// burst needs (output buffer / 256, at least 1) Wwise blocks of 256 frames; with the output buffer
// unknown or 512 frames and up the limit is 5 slots, and nothing is ever dropped (the original behaviour).
// When the queue is full and the writer has overwritten the read slot, the order is already mixed up in
// the original; the trim then drops from the read index as well. A trim is a jump in the guitar's sound (a slot,
// 2.7 ms at 128 frames, gone at once), which clicks: the read after it fades from the sound that would have come
// next (the oldest slot dropped, kept for it) into the newest kept, over a slot's length, with a raised cosine.
//
// The lean queue (RS_AUDIO_INPUT_LEAN=1; off by default): no slot kept beyond what a burst needs, 2.7 ms less
// delay at 128 frames a slot. Where the input and the output run on one clock (a Linux interface's Pro Audio
// profile), the input's buffer and the engine's read come within a fraction of a millisecond of each other, so
// a read that finds the next slot not there yet waits up to three tenths of an output buffer for it. A start
// whose timing keeps missing all the same (eight waits that end with nothing) keeps the spare slot for the
// rest of the session. Measured on Linux with a Blender on Pro Audio: 25.4 to 22.7 ms from the interface's
// input to its output, and no empty reads in three quarters of an hour of songs.
//
// An input layer that hands over its sound in larger pieces than a slot (Linux's PulseAudio: a fragment of 256
// frames and more, two slots at once) says the largest in rs_audio_input_burst_frames, and the trim keeps room for
// one more such piece: the reads and the pieces come in bursts each, and a queue cut to a burst's need runs empty
// between them. 0, as the Mac and PipeWire have it: a slot at a time.
//
// With RS_AUDIO_LOG the queue's level goes to the log about every five seconds when it changes, and once a
// minute: the slots waiting when the engine reads, how long that sound had waited (where the platform's input
// layer stamps each buffer's arrival, as Linux's does), and the trims and empty reads so far.
#include <math.h>
#include <pthread.h>
#include <time.h>

#include "audio.h"

#define Q_SLOTS 5
#define Q_BUF(q, i) (*(uint8_t **)((q) + RC_OFF(siq_bufs) + 8 * (i)))
#define Q_FLAG(q, i) ((int32_t *)((q) + RC_OFF(siq_filled) + 4 * (i)))
#define Q_SIZE(q) (*(uint16_t *)((q) + RC_OFF(siq_slot_size)))
#define Q_OFF(q) (*(uint16_t *)((q) + RC_OFF(siq_read_off)))
#define Q_RD(q) (*(uint16_t *)((q) + RC_OFF(siq_read_idx)))
#define Q_EMPTY(q) (*(uint8_t *)((q) + RC_OFF(siq_empty)))
#define Q_LOCK(q) ((pthread_mutex_t *)((q) + RC_OFF(siq_lock)))

static inline int flag_ld(uint8_t *q, unsigned i) { return __atomic_load_n(Q_FLAG(q, i), __ATOMIC_ACQUIRE); }
static inline void flag_clear(uint8_t *q, unsigned i) { __atomic_store_n(Q_FLAG(q, i), 0, __ATOMIC_RELEASE); }
static inline uint16_t next_slot(uint16_t i) { return (uint16_t)((i + 1u) % Q_SLOTS); }

static atomic_ulong g_trims, g_dropped, g_empty;
_Atomic uint32_t rs_audio_input_burst_frames;
// The slots kept beyond what a burst needs: 1, or 0 with the lean queue until a start's timing misses too often.
// These and the rest below are the Wwise thread's alone, the one reader.
static int g_spare = -1;
static int g_flowing;      // the last read found a slot: the input is running, and a wait is worth it
static unsigned g_missed;  // waits that ended with nothing
#define MISSES_BEFORE_SPARE 8

// The crossfade after a trim: the dropped sound that would have come next, and how far into it the reads are
#define FADE_MAX 1024  // samples (mono float): a slot of up to 4 KB
static float g_fade_from[FADE_MAX];
static unsigned g_fade_len, g_fade_pos;  // g_fade_pos == g_fade_len: no fade under way

// The samples just read (DST, N bytes) faded in from the dropped sound, where a fade is under way
static void fade_in(void *dst, unsigned n) {
  float *s = (float *)dst;
  for (unsigned k = 0; k < n / 4 && g_fade_pos < g_fade_len; k++, g_fade_pos++) {
    float w = 0.5f - 0.5f * cosf(3.14159265f * ((float)g_fade_pos + 0.5f) / (float)g_fade_len);
    s[k] = g_fade_from[g_fade_pos] * (1.0f - w) + s[k] * w;
  }
}

// Waits up to three tenths of an output buffer's time for the read slot to be filled.
static int wait_for_slot(uint8_t *q) {
  unsigned frames = atomic_load_explicit(&rs_audio_out_frames, memory_order_relaxed);
  if (!frames || frames > 256) frames = 256;
  long left_us = (long)frames * 300000 / 48000;
  const struct timespec step = {0, 40000};
  while (left_us > 0) {
    nanosleep(&step, NULL);
    left_us -= 40;
    if (flag_ld(q, Q_RD(q)) == 1) return 1;
  }
  return 0;
}

// The most filled slots a read may find at a fresh slot before the oldest are dropped; >= Q_SLOTS: never.
static unsigned trim_limit(unsigned slot_bytes, unsigned out_frames) {
  unsigned slot_frames = slot_bytes / 4;  // mono float, as the IOProc writes
  if (!slot_frames) return Q_SLOTS;
  if (!out_frames) out_frames = 512;
  unsigned blocks = (out_frames + AK_REFILL_FRAMES - 1) / AK_REFILL_FRAMES;
  if (!blocks) blocks = 1;
  unsigned per_block = (AK_REFILL_FRAMES + slot_frames - 1) / slot_frames;
  if (g_spare < 0) {
    g_spare = rs_audio_env_on("RS_AUDIO_INPUT_LEAN", 0) ? 0 : 1;
    if (!g_spare) rs_audio_log("input queue: lean, no spare slot (RS_AUDIO_INPUT_LEAN)");
  }
  unsigned burst = atomic_load_explicit(&rs_audio_input_burst_frames, memory_order_relaxed);
  unsigned burst_slots = burst > slot_frames ? (burst + slot_frames - 1) / slot_frames : 1;
  static unsigned told;
  if (burst_slots > 1 && burst_slots != told) {
    told = burst_slots;
    rs_audio_log("input queue: the input comes %u slots at a time: room kept for %u more", burst_slots, burst_slots - 1);
  }
  return per_block * blocks + (unsigned)g_spare + burst_slots - 1;
}

// Drops all but the newest `limit` of the filled run that starts at the read index (offset 0).
static void trim(uint8_t *q, unsigned limit) {
  pthread_mutex_lock(Q_LOCK(q));
  uint16_t rd = Q_RD(q);
  unsigned n = 0;
  while (n < Q_SLOTS && flag_ld(q, (rd + n) % Q_SLOTS) == 1) n++;
  unsigned drop = n > limit ? n - limit : 0;
  if (drop) {  // (the oldest dropped is the sound that follows what was read last: the fade starts from it)
    unsigned len = Q_SIZE(q) / 4 < FADE_MAX ? Q_SIZE(q) / 4 : FADE_MAX;
    memcpy(g_fade_from, Q_BUF(q, rd), len * 4);
    g_fade_len = len, g_fade_pos = 0;
  }
  for (unsigned k = 0; k < drop; k++) {
    flag_clear(q, rd);
    rd = next_slot(rd);
  }
  Q_RD(q) = rd;
  pthread_mutex_unlock(Q_LOCK(q));
  if (!drop) return;
  unsigned long t = atomic_fetch_add_explicit(&g_trims, 1, memory_order_relaxed) + 1;
  unsigned long d = atomic_fetch_add_explicit(&g_dropped, drop, memory_order_relaxed) + drop;
  if (t <= 10 || t % 100 == 0)
    rs_audio_log("input queue: dropped %u stale slot(s) of %u (limit %u), crossfaded; %lu trims, %lu slots so far", drop,
                 n, limit, t, d);
}

// When the input's last buffer was handed to the game (CLOCK_MONOTONIC, ns), where the platform's input layer is
// ours and says (linux/src/audio_pipewire.c); 0 where it does not.
_Atomic int64_t rs_audio_input_arrived_ns;

// For the log: the slots waiting when the engine comes for a block's worth (the first read at a fresh slot after
// a pause), and how long the sound it reads has waited, over five seconds at a time; told when it changes, and
// once a minute.
static void waiting_report(uint8_t *q) {
  static struct timespec last_read, last_told;
  static unsigned lo = Q_SLOTS, hi, count, told_lo, told_hi, told_tenths;
  static unsigned long sum;
  static double wait_sum, wait_lo = 1e9, wait_hi;
  static unsigned waits;
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  double since = (double)(now.tv_sec - last_read.tv_sec) + (double)(now.tv_nsec - last_read.tv_nsec) / 1e9;
  last_read = now;
  if (since < 0.001) return;  // the same burst's next slot
  unsigned n = 0;
  uint16_t rd = Q_RD(q);
  while (n < Q_SLOTS && flag_ld(q, (rd + n) % Q_SLOTS) == 1) n++;
  if (n < lo) lo = n;
  if (n > hi) hi = n;
  sum += n, count++;
  int64_t arrived = atomic_load_explicit(&rs_audio_input_arrived_ns, memory_order_relaxed);
  unsigned need = (AK_REFILL_FRAMES * 4 + Q_SIZE(q) - 1) / (Q_SIZE(q) ? Q_SIZE(q) : 1);
  if (arrived && n >= need) {  // the newest slot came `age` ago, and the last one this block takes n - need slots before
    double age = ((double)now.tv_sec * 1e9 + (double)now.tv_nsec - (double)arrived) / 1e6;
    double wait = age + (double)(n - need) * (Q_SIZE(q) / 4) / 48.0;
    if (wait < wait_lo) wait_lo = wait;
    if (wait > wait_hi) wait_hi = wait;
    wait_sum += wait, waits++;
  }
  if (count < 940) return;  // about five seconds of 256-frame blocks
  unsigned tenths = (unsigned)(sum * 10 / count);
  double quiet = (double)(now.tv_sec - last_told.tv_sec);
  if (lo != told_lo || hi != told_hi || tenths != told_tenths || quiet >= 60) {
    unsigned frames = Q_SIZE(q) / 4;
    rs_audio_log("input queue: %u.%u slots waiting when the engine reads (%u to %u; %.1f ms of sound at %u frames a slot); "
                 "%lu trims, %lu empty reads so far",
                 tenths / 10, tenths % 10, lo, hi, tenths * frames / 480.0, frames,
                 atomic_load_explicit(&g_trims, memory_order_relaxed), atomic_load_explicit(&g_empty, memory_order_relaxed));
    if (waits)
      rs_audio_log("input queue: the sound read had waited %.1f ms since it came (%.1f to %.1f)", wait_sum / waits, wait_lo,
                   wait_hi);
    told_lo = lo, told_hi = hi, told_tenths = tenths, last_told = now;
  }
  lo = Q_SLOTS, hi = 0, count = 0, sum = 0;
  wait_sum = 0, wait_lo = 1e9, wait_hi = 0, waits = 0;
}

// 0x10133b310 with the trim: limit >= Q_SLOTS reads exactly as the original.
static uint16_t rs_queue_read(uint8_t *q, void *dst, uint16_t req, unsigned limit) {
  if (limit < Q_SLOTS && Q_OFF(q) == 0 && flag_ld(q, Q_RD(q)) == 1) trim(q, limit);
  if (Q_OFF(q) == 0 && rs_audio_log_on()) waiting_report(q);
  uint16_t rd = Q_RD(q);
  int filled = flag_ld(q, rd) == 1;
  if (!filled && g_spare == 0 && g_flowing && limit < Q_SLOTS) {
    filled = wait_for_slot(q);
    if (!filled && ++g_missed == MISSES_BEFORE_SPARE) {
      g_spare = 1;
      rs_audio_log("input queue: this start's timing keeps the engine ahead of the input: the spare slot is kept from here");
    }
  }
  g_flowing = filled;
  Q_EMPTY(q) = !filled;
  if (!filled) {  // the engine wanted input and none had come: a gap in what the game hears
    unsigned long e = atomic_fetch_add_explicit(&g_empty, 1, memory_order_relaxed) + 1;
    if (e <= 10 || e % 200 == 0) rs_audio_log("input queue: nothing to read (%lu times so far)", e);
    return 0;
  }
  uint32_t avail = (uint32_t)Q_SIZE(q) - Q_OFF(q);
  if (avail == 0) {
    pthread_mutex_lock(Q_LOCK(q));
    flag_clear(q, Q_RD(q));
    pthread_mutex_unlock(Q_LOCK(q));
    Q_RD(q) = next_slot(Q_RD(q));
    Q_OFF(q) = 0;
    return 0;
  }
  uint16_t avail16 = (uint16_t)avail, n = avail16 >= req ? req : avail16;
  pthread_mutex_lock(Q_LOCK(q));
  memcpy(dst, Q_BUF(q, Q_RD(q)) + Q_OFF(q), n);
  pthread_mutex_unlock(Q_LOCK(q));
  if (g_fade_pos < g_fade_len) fade_in(dst, n);
  Q_OFF(q) = (uint16_t)(Q_OFF(q) + n);
  if (n != avail16) return n;
  pthread_mutex_lock(Q_LOCK(q));
  flag_clear(q, Q_RD(q));
  pthread_mutex_unlock(Q_LOCK(q));
  Q_RD(q) = next_slot(Q_RD(q));
  Q_OFF(q) = 0;
  return (uint16_t)avail;
}

static int g_trim = -1;

void RC_FN(input_queue_read)(rc_ctx *c) {
  OV_ARGS_OF(input_queue_read, a, c);
  uint8_t *q = OV_PTR(a, uint8_t);
  void *dst = OV_PTR(a, void);
  uint16_t req = (uint16_t)OV_U64(a);
  if (g_trim < 0) g_trim = rs_audio_env_on("RS_AUDIO_INPUT_TRIM", 1);
  rs_audio_chan_report();
  unsigned limit = g_trim ? trim_limit(Q_SIZE(q), atomic_load_explicit(&rs_audio_out_frames, memory_order_relaxed))
                          : Q_SLOTS;
  ov_ret_u32(c, rs_queue_read(q, dst, req, limit));
}
