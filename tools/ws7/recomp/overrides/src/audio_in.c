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
// unknown or 512 frames and up the limit is 5 slots, and nothing is ever dropped (the original behaviour). With a
// smaller block (RS_WWISE_BLOCK) the output's buffer is a block's too, unless it is set: a burst reads one slot.
// When the queue is full the writer goes on over the oldest slots, and the read index no longer says which is the
// oldest: the write index does, and the trim counts from it. (Counted from the read index, the newest slots went and
// the stale ones stayed, and with one slot to a block it never came right again: one block in five without its
// sound.) A trim is a jump in the guitar's sound (a slot,
// 2.7 ms at 128 frames, gone at once), which clicks: the read after it fades from the sound that would have come
// next (the oldest slot dropped, kept for it) into the newest kept, over a slot's length, with a raised cosine.
//
// The lean queue (RS_AUDIO_INPUT_LEAN=1; off by default): no slot kept beyond what a burst needs, 2.7 ms less
// delay at 128 frames a slot. Where the input and the output run on one clock (a Linux interface's Pro Audio
// profile), the input's buffer and the engine's read come within a fraction of a millisecond of each other, so
// a read that finds the next slot not there yet waits up to three tenths of an output buffer for it. A start
// whose timing keeps missing all the same (eight waits that end with nothing) keeps the spare slot. Measured on
// Linux with a Blender on Pro Audio: 25.4 to 22.7 ms from the interface's input to its output, and no empty reads
// in three quarters of an hour of songs.
//
// The way back: the misses often come from a start's first seconds alone, and the queue can then stand a slot
// higher than a block needs for the rest of the session (on a Steam Deck the sound read was 3.6 ms old where it
// had been 1.5). So the spare is given up again once every block's first read has found it full, unneeded, for
// half a minute, and the next trim drops it. A miss within ten seconds of that takes the spare back at once, and
// doubles the wait before the next try.
//
// An input layer that hands over its sound in larger pieces than a slot (Linux's PipeWire at a quantum above the slot,
// a Steam Deck's 256; Linux's PulseAudio, before its input was handed over as below) says the largest in
// rs_audio_input_burst_frames, and the trim keeps room for the rest of such a piece beside the spare slot: the reads
// and the pieces come in bursts each, and a queue cut to a burst's need plus a slot runs empty between them, or trims a
// piece that came just before the read. 0, as the Mac has it: a slot at a time. Where the pieces come in step with the
// engine's reads (rs_audio_input_burst_in_step: PipeWire's, whose graph runs both), the lean queue keeps no room for a
// piece of two slots, as it keeps no spare: its wait takes a piece that comes just after the read (at 256 frames,
// measured on Linux, a third slot stood there for nothing), and a start whose timing keeps missing gets the spare and
// the room back. A larger piece keeps its room, and so did PulseAudio's fragments of two slots (without it the lean
// queue found nothing to read a few times in a start's first minute).
//
// An input layer that hands the input over as the output asks for its sound, a block's worth before each render
// (rs_audio_input_handed: Linux's, for PulseAudio and ALSA, linux/darwin/dw_audio.c), keeps the queue to what a block
// reads itself: the trim keeps that and no more (a slot more where the output's buffer is not a whole number of blocks
// or a block's part), no spare and no room for a piece, and drops what is over that at two blocks' first reads in a
// row, so a slot left over (a render the output went on without) goes at the next block, and a render that comes late
// and makes two blocks at once reads what was handed for them. The lean queue's wait is not made (the one writer is
// the output's thread, which either waits for the render meanwhile or has handed over the block's worth just before
// the engine's thread is woken for it). Where it is 0, as on the Mac: the above.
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
#define Q_WR(q) (*(uint16_t *)((q) + RC_OFF(siq_write_idx)))
#define Q_RD(q) (*(uint16_t *)((q) + RC_OFF(siq_read_idx)))
#define Q_EMPTY(q) (*(uint8_t *)((q) + RC_OFF(siq_empty)))
#define Q_LOCK(q) ((pthread_mutex_t *)((q) + RC_OFF(siq_lock)))

static inline int flag_ld(uint8_t *q, unsigned i) { return __atomic_load_n(Q_FLAG(q, i), __ATOMIC_ACQUIRE); }
static inline void flag_clear(uint8_t *q, unsigned i) { __atomic_store_n(Q_FLAG(q, i), 0, __ATOMIC_RELEASE); }
static inline uint16_t next_slot(uint16_t i) { return (uint16_t)((i + 1u) % Q_SLOTS); }

static atomic_ulong g_trims, g_dropped, g_empty;
_Atomic uint32_t rs_audio_input_burst_frames;
_Atomic int rs_audio_input_burst_in_step;  // 1: those pieces come in step with the engine's reads (PipeWire's)
_Atomic int rs_audio_input_handed;         // 1: the input is handed over as the output asks (above)
static int g_lean = -1;  // RS_AUDIO_INPUT_LEAN: the spare is given up whenever it can be; -1: not read yet
#define MISSES_BEFORE_SPARE 8
#define LEAN_AGAIN_S 30
#define LEAN_TRIAL_NS 10000000000LL

static int64_t mono_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

// What the reads keep for each queue, a guitar input each (two players' are read one after the other, and one that
// stopped or runs late says nothing of the other): the lean queue's state, the crossfade after a trim (the dropped
// sound that would have come next, and how far into it the reads are), and a handed-over input's last read at a fresh
// slot. All of it is the Wwise thread's alone, the one reader.
#define FADE_MAX 1024  // samples (mono float): a slot of up to 4 KB
#define QUEUES 10      // queues kept at once, the game's ten inputs; one more takes the place of the one taken longest ago
typedef struct {
  uint8_t *q;
  int spare;             // the slots kept beyond what a burst needs: 1, or 0 with the lean queue until a start's
                         // timing misses too often
  int flowing;           // the last read found a slot: the input is running, and a wait is worth it
  unsigned missed;       // waits that ended with nothing
  int64_t fresh;         // the last read at a fresh slot (ns): a block's first read comes after a pause
  int64_t full_since;    // every block's first read since then (ns) found the spare slot full; 0: not so
  int64_t lean_since;    // when the spare was last given up (ns), for the ten seconds after; 0: none
  unsigned again_s;      // how long the spare is to go unneeded before it is given up
  float fade_from[FADE_MAX];
  unsigned fade_len, fade_pos;  // fade_pos == fade_len: no fade under way
  int64_t last;                 // trim_handed: the last read at a fresh slot (ns)
  int over;                     // trim_handed: that read found more slots filled than the limit
} queue_state;
static queue_state g_queues[QUEUES];
static unsigned g_queues_next;

static queue_state *state_of(uint8_t *q) {
  if (g_lean < 0) g_lean = rs_audio_env_on("RS_AUDIO_INPUT_LEAN", 0);
  for (int i = 0; i < QUEUES; i++)
    if (g_queues[i].q == q) return &g_queues[i];
  queue_state *st = &g_queues[g_queues_next++ % QUEUES];
  memset(st, 0, sizeof *st);
  st->q = q;
  st->spare = !g_lean;
  st->again_s = LEAN_AGAIN_S;
  return st;
}

// The samples just read (DST, N bytes) faded in from ST's dropped sound, where a fade is under way
static void fade_in(queue_state *st, void *dst, unsigned n) {
  float *s = (float *)dst;
  for (unsigned k = 0; k < n / 4 && st->fade_pos < st->fade_len; k++, st->fade_pos++) {
    float w = 0.5f - 0.5f * cosf(3.14159265f * ((float)st->fade_pos + 0.5f) / (float)st->fade_len);
    s[k] = st->fade_from[st->fade_pos] * (1.0f - w) + s[k] * w;
  }
}

// Waits up to three tenths of an output buffer's time for the read slot to be filled, looking every 40 µs. The time
// is the clock's, not the naps counted: a nap lasts longer than it asks, on Linux by the thread's timer slack (50 µs
// for a thread that is not real-time), which made the 1.6 ms at 256 frames about 3.5.
static int wait_for_slot(uint8_t *q) {
  unsigned frames = atomic_load_explicit(&rs_audio_out_frames, memory_order_relaxed);
  if (!frames || frames > 256) frames = 256;
  int64_t until = mono_ns() + (int64_t)frames * 300000000 / 48000;
  const struct timespec step = {0, 40000};
  do {
    nanosleep(&step, NULL);
    if (flag_ld(q, Q_RD(q)) == 1) return 1;
  } while (mono_ns() < until);
  return 0;
}

// The most filled slots a read of a queue that keeps SPARE slots may find at a fresh slot before the oldest are
// dropped; >= Q_SLOTS: never.
static unsigned trim_limit(int spare, unsigned slot_bytes, unsigned out_frames) {
  unsigned slot_frames = slot_bytes / 4;  // mono float, as the IOProc writes
  if (!slot_frames) return Q_SLOTS;
  if (!out_frames) out_frames = 512;
  unsigned blocks = (out_frames + AK_REFILL_FRAMES - 1) / AK_REFILL_FRAMES;
  if (!blocks) blocks = 1;
  unsigned per_block = (AK_REFILL_FRAMES + slot_frames - 1) / slot_frames;
  if (atomic_load_explicit(&rs_audio_input_handed, memory_order_relaxed)) {
    // an output buffer that is neither a whole number of blocks nor a block's part hands over a slot more or less
    // between renders by turns (at 192 frames 2, 1, 3): one kept for it
    unsigned odd = out_frames % AK_REFILL_FRAMES && AK_REFILL_FRAMES % out_frames, keep = per_block * blocks + (odd ? 1 : 0);
    static unsigned told;
    if (told != keep) {
      told = keep;
      rs_audio_log("input queue: handed over as the output asks: %u slot(s) kept, what a block reads%s", keep,
                   odd ? " and one for the output's odd buffer" : "");
    }
    return keep;
  }
  static int told_lean;
  if (g_lean > 0 && !told_lean) {
    told_lean = 1;
    rs_audio_log("input queue: lean, no spare slot (RS_AUDIO_INPUT_LEAN)");
  }
  unsigned burst = atomic_load_explicit(&rs_audio_input_burst_frames, memory_order_relaxed);
  unsigned burst_slots = burst > slot_frames ? (burst + slot_frames - 1) / slot_frames : 1;
  int waits = burst_slots == 2 && atomic_load_explicit(&rs_audio_input_burst_in_step, memory_order_relaxed);
  static unsigned told;
  if (burst_slots > 1 && burst_slots != told) {
    told = burst_slots;
    rs_audio_log("input queue: the input comes %u slots at a time: room kept for %u more%s", burst_slots,
                 burst_slots - 1, waits ? " (none while the queue is lean: its wait takes them)" : "");
  }
  unsigned room = !spare && waits ? 0 : burst_slots - 1;
  unsigned need = per_block * blocks, limit = need + (unsigned)spare + room;
  // (a smaller block, its output's buffer set to several: a full queue then holds more than a call reads, and runs over
  // as the clocks drift. The spare gives way)
  if (AK_REFILL_FRAMES < 256 && limit >= Q_SLOTS && need < Q_SLOTS) limit = Q_SLOTS - 1;
  return limit;
}

// Drops all but the newest `limit` of the filled run that starts at the read index (offset 0).
static void trim(uint8_t *q, unsigned limit) {
  pthread_mutex_lock(Q_LOCK(q));
  uint16_t rd = Q_RD(q);
  unsigned n = 0;
  while (n < Q_SLOTS && flag_ld(q, (rd + n) % Q_SLOTS) == 1) n++;
  if (n == Q_SLOTS) rd = Q_WR(q) % Q_SLOTS;  // full, and perhaps written over: the next to be written is the oldest
  unsigned drop = n > limit ? n - limit : 0;
  if (drop) {  // (the oldest dropped is the sound that follows what was read last: the fade starts from it)
    queue_state *st = state_of(q);
    unsigned len = Q_SIZE(q) / 4 < FADE_MAX ? Q_SIZE(q) / 4 : FADE_MAX;
    memcpy(st->fade_from, Q_BUF(q, rd), len * 4);
    st->fade_len = len, st->fade_pos = 0;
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

// When the input's last buffer came (CLOCK_MONOTONIC, ns), where the platform's input layer is ours and says
// (linux/src/audio_pipewire.c, and linux/darwin/dw_audio.c's hand-over: when the newest of what it handed came); 0
// where it does not.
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

// The lean queue's way back (above), at a block's first read with the spare kept: the slots there, after the trim.
static void lean_again(queue_state *st, uint8_t *q, unsigned limit, int64_t now) {
  unsigned n = 0;
  uint16_t rd = Q_RD(q);
  while (n < Q_SLOTS && flag_ld(q, (rd + n) % Q_SLOTS) == 1) n++;
  if (n < limit) {  // the spare slot was read into: needed
    st->full_since = 0;
    return;
  }
  if (!st->full_since) st->full_since = now;
  if (now - st->full_since < (int64_t)st->again_s * 1000000000) return;
  st->spare = 0, st->missed = 0, st->full_since = 0, st->lean_since = now;
  rs_audio_log("input queue: the spare slot was not needed for %u s: lean again", st->again_s);
}

// 0x10133b310 with the trim: limit >= Q_SLOTS reads exactly as the original.
// Handed over (above): the trim at a block's first read (after a pause) only, and only of slots over the limit there
// at the last block's first read as well, as a render that comes late may make two blocks at once of what is there
static void trim_handed(uint8_t *q, unsigned limit) {
  queue_state *st = state_of(q);
  int64_t now = mono_ns();
  int first = now - st->last >= 1000000;
  st->last = now;
  if (!first) return;
  unsigned n = 0;
  uint16_t rd = Q_RD(q);
  while (n < Q_SLOTS && flag_ld(q, (rd + n) % Q_SLOTS) == 1) n++;
  int over = st->over;
  st->over = n > limit;
  if (n > limit && over) trim(q, limit);
}

static uint16_t rs_queue_read(queue_state *st, uint8_t *q, void *dst, uint16_t req, unsigned limit) {
  int handed = atomic_load_explicit(&rs_audio_input_handed, memory_order_relaxed);
  if (limit < Q_SLOTS && Q_OFF(q) == 0 && flag_ld(q, Q_RD(q)) == 1) {
    if (handed) trim_handed(q, limit);
    else trim(q, limit);
  }
  if (Q_OFF(q) == 0 && g_lean && st->spare && limit < Q_SLOTS && !handed) {
    int64_t now = mono_ns();
    if (now - st->fresh >= 1000000) lean_again(st, q, limit, now);
    st->fresh = now;
  }
  if (Q_OFF(q) == 0 && rs_audio_log_on()) waiting_report(q);
  uint16_t rd = Q_RD(q);
  int filled = flag_ld(q, rd) == 1;
  if (!filled && st->spare == 0 && st->flowing && limit < Q_SLOTS && !handed) {
    filled = wait_for_slot(q);
    int trial = !filled && st->lean_since && mono_ns() - st->lean_since < LEAN_TRIAL_NS;
    if (trial) {
      st->spare = 1, st->lean_since = 0;
      if (st->again_s < 3600) st->again_s *= 2;
      rs_audio_log("input queue: lean again ran short: the spare slot is kept, until it is not needed for %u s",
                   st->again_s);
    } else if (!filled && ++st->missed == MISSES_BEFORE_SPARE) {
      st->spare = 1;
      rs_audio_log("input queue: this start's timing keeps the engine ahead of the input: the spare slot is kept, "
                   "until it is not needed for %u s", st->again_s);
    }
  }
  st->flowing = filled;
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
  if (st->fade_pos < st->fade_len) fade_in(st, dst, n);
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
  queue_state *st = state_of(q);
  unsigned limit = g_trim ? trim_limit(st->spare, Q_SIZE(q),
                                       atomic_load_explicit(&rs_audio_out_frames, memory_order_relaxed))
                          : Q_SLOTS;
  ov_ret_u32(c, rs_queue_read(st, q, dst, req, limit));
}
