// Each piece of the game's sound mixed when the output asks for it, with the guitar's newest sound: the part of
// RS_AUDIO_ONE_CALLBACK=1 and RS_AUDIO_INPUT_LEAN=1 in the game's sound engine (docs/linux/DESIGN.md "Mixing at the
// last moment"). Off by default, trials, and for a host of the audio layer that asks for each piece (wa_host_asks,
// wa_host_lean, audio/wa_host.h): Linux's.
//
// The game's sink keeps pieces ready for the output, as many as its LatencyBuffer: 16 places in a circle. The output's
// callback takes the next one, and only then wakes the engine's thread, which mixes until as many are ready again. So a
// guitar's sound waits behind the ones kept. Here the engine is told that it needs one piece while a callback is
// waiting for it, and none otherwise: what was ready is played first, and from then on each callback finds its place
// empty, wakes the engine and waits for the piece. All of it is mixed on the engine's own thread, as before.
//
// The lean part: the guitar's input buffer is kept to the one piece the engine is about to read, or two where the input
// comes unevenly. The game drops what it has there only when more than 14 pieces wait, so whatever a slow moment left
// there was heard late for as long as the input ran.
//
// A piece is the engine's block: 128 frames, or fewer with RS_WWISE_BLOCK (win32_block.c).
//
// The four functions are the game's (win32.list `wrap`): the original runs in each of them, and alone without the
// switches.
#include <stdint.h>
#include <string.h>

#include "rc_abi.h"
#include "win32_efd.h"
#include "win32_shims.h"

void RC_WFN(ak_sink_callback)(rc_ctx *c);
void RC_WFN(ak_sink_needed)(rc_ctx *c);
void RC_WFN(ak_render_piece)(rc_ctx *c);
void RC_WFN(guitar_source_fill)(rc_ctx *c);

#ifdef __linux__
#include <linux/futex.h>
#include <math.h>
#include <stdatomic.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "audio/wa_engine.h"
#include "rs_audio_host.h"

#define RATE 48000
#define GAMES_PIECE 128u          // frames, as the game has its engine
#define PLACES 16u                // the sink's circle
#define WAIT_MOST 20000000        // ns. Longer than the output waits for the piece: a late one is played late, not lost
#define STILL_ASKING 100000000    // ns. With no callback for as long, the engine keeps pieces ready as the game has it

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline uint32_t rd16(uint32_t g) { return *(const volatile uint16_t *)RC32_H(g); }
static int on(void) { return wa_host_asks(); }
static int64_t now_ns(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static _Atomic uint32_t g_made;    // pieces mixed: what a waiting callback sleeps on
static _Atomic int g_wanted, g_waiting;
static _Atomic int64_t g_called;   // the last callback

static uint8_t place_ready(uint32_t sink) {
  uint32_t place = sink + RC_OFF(ak_sink_places) + 8 * (rd(sink + RC_OFF(ak_sink_play)) % PLACES);
  return __atomic_load_n((const uint8_t *)RC32_H(place + 4), __ATOMIC_ACQUIRE);
}

// The engine asked for a piece, and waited for: 1 when it is there. Not waited for again after a wait in vain, until a
// piece has been mixed (the engine is asleep in the background, or stopping)
static int piece_wait(uint32_t sink) {
  static uint32_t vain;
  static int gave_up;
  uint32_t engine = rd(RC_ADDR(ak_audio_mgr)), wake = engine ? rd(engine + RC_OFF(ak_mgr_wake)) : 0;
  uint32_t made = atomic_load(&g_made);
  if (!wake) return 0;
  atomic_store(&g_wanted, 1);
  w32_event_signal(wake);
  if (gave_up && made == vain) return place_ready(sink);
  gave_up = 0;
  const int64_t end = now_ns() + WAIT_MOST;
  while (!place_ready(sink)) {
    int64_t left = end - now_ns();
    if (left <= 0) {
      gave_up = 1, vain = made;
      return 0;
    }
    atomic_store(&g_waiting, 1);
    if (!place_ready(sink) && atomic_load(&g_made) == made) {
      struct timespec t = {(time_t)(left / 1000000000), (long)(left % 1000000000)};
      syscall(SYS_futex, &g_made, FUTEX_WAIT_PRIVATE, made, &t, NULL, 0);
    }
    atomic_store(&g_waiting, 0);
    made = atomic_load(&g_made);
  }
  return 1;
}

// PortAudio's callback for the output, cdecl int(const void *in, void *out, unsigned long frames, const void *time,
// unsigned long flags, void *sink). One that finds its place empty leaves the sound card's buffer as it was, with the
// piece before: silence here.
void RC_FN(ak_sink_callback)(rc_ctx *c) {
  if (on()) {
    uint32_t sp = (uint32_t)c->r[4], out = rd(sp + 8), frames = rd(sp + 12), sink = rd(sp + 24);
    atomic_store(&g_called, now_ns());
    if (!place_ready(sink) && !piece_wait(sink) && out)
      memset(RC32_H(out), 0, (size_t)frames * rd16(sink + RC_OFF(ak_sink_frame_bytes)));
  }
  RC_WFN(ak_sink_callback)(c);
}

// The sink's answer to how many pieces to mix now, thiscall int(uint32_t *pieces), ret 4
void RC_FN(ak_sink_needed)(rc_ctx *c) {
  uint32_t pieces = rd((uint32_t)c->r[4] + 4);
  RC_WFN(ak_sink_needed)(c);
  if (!on() || now_ns() - atomic_load(&g_called) > STILL_ASKING) return;
  int wanted = atomic_exchange(&g_wanted, 0);
  if (wanted) {  // (the thread that mixes: as pressed for time now as those of the device)
    static _Thread_local int told;
    if (!told++ && rs_audio_env_on("RS_AUDIO_RT", 1))
      rs_audio_make_realtime(rd(RC_ADDR(ak_block_frames)), RATE, "sound engine");
  }
  if (rd(pieces) > (uint32_t)wanted) w32_wr32(pieces, (uint32_t)wanted);
}

// One piece mixed and in the sink, cdecl void(void)
void RC_FN(ak_render_piece)(rc_ctx *c) {
  RC_WFN(ak_render_piece)(c);
  atomic_fetch_add(&g_made, 1);
  if (atomic_load(&g_waiting)) syscall(SYS_futex, &g_made, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0);
}

// --- the guitar's input buffer ---
// LEVEL pieces are kept in it at the engine's reads, one if that is enough. What more than LEVEL waited at each of the
// reads of a look (LOOK) goes, the oldest first, with a crossfade from the sound that would have come next: a moment in
// which the engine mixed nothing leaves as much there, and it would be heard late from then on. A read that finds less
// than a piece raises LEVEL, as the input doesn't come evenly. It goes down again after LOWER of reads in a row that
// would have had theirs with one less, and twice as many after each read that was short.
#define GUITARS 4
#define LOOK 4096u            // frames: 85 ms, 32 pieces of 128
#define LEVEL_MOST 512u       // frames
#define LOWER 524288u         // frames: 11 s
#define LOWER_MOST 8388608u   // 3 min
#define FADE 256u             // frames, at most
typedef struct {
  uint32_t self, piece;     // whose buffer (the source's address, 0: free), and the bytes of a read
  uint32_t frames;          // and its frames
  uint32_t level, had;      // the pieces kept, and whether the last read had its piece
  uint32_t seen, least;     // the reads of this look, and the fewest pieces
  uint32_t lower, spare;    // LOWER now, in reads, and the reads in a row that had LEVEL or more
  uint32_t dropped, short_reads;            // for the log
  uint32_t fade;            // the frames of `from` to fade from at this read
  float from[FADE];
} guitar;
static guitar g_guitars[GUITARS];  // (the engine's thread's alone: it reads them all)

static guitar *guitar_of(uint32_t self, uint32_t piece) {
  static unsigned next;
  guitar *g = NULL;
  for (int i = 0; i < GUITARS && !g; i++)
    if (g_guitars[i].self == self) g = &g_guitars[i];
  if (g && g->piece == piece) return g;
  if (!g) g = &g_guitars[next++ % GUITARS];
  const uint32_t frames = piece / sizeof(float);
  *g = (guitar){.self = self, .piece = piece, .frames = frames, .level = 1, .least = ~0u, .lower = LOWER / frames};
  return g;
}

// Before a read, under the buffer's lock: DATA has WAITING bytes, and what is left of them is returned
static uint32_t guitar_trim(guitar *g, uint8_t *data, uint32_t waiting) {
  const uint32_t pieces = waiting / g->piece;
  g->fade = 0;
  if (!pieces) {
    if (g->had) {  // (an input that has stopped is one short read, and not one each time)
      g->short_reads++;
      if (g->level * g->frames < LEVEL_MOST) g->level++;
      if (g->lower < LOWER_MOST / g->frames) g->lower *= 2;
    }
    g->had = 0, g->seen = g->spare = 0, g->least = ~0u;
    return waiting;
  }
  g->had = 1;
  if (pieces < g->least) g->least = pieces;
  g->spare = g->level > 1 && pieces >= g->level ? g->spare + 1 : 0;
  if (g->spare >= g->lower) g->level--, g->spare = 0;
  if (++g->seen < LOOK / g->frames) return waiting;
  const uint32_t extra = g->least > g->level ? (g->least - g->level) * g->piece : 0;
  g->seen = 0, g->least = ~0u;
  if (!extra) return waiting;
  g->fade = g->frames < FADE ? g->frames : FADE;
  memcpy(g->from, data, g->fade * sizeof(float));
  memmove(data, data + extra, waiting - extra);
  g->dropped += extra / g->piece;
  if (g->dropped <= 64 || !(g->dropped & 63))
    rs_audio_log("the guitar's buffer: %.1f ms given up, never needed (%u pieces so far, %u reads short, %u kept)",
                 extra / 4 * 1000.0 / RATE, g->dropped, g->short_reads, g->level);
  return waiting - extra;
}
static void guitar_fade(const guitar *g, float *x) {
  for (uint32_t k = 0; k < g->fade; k++) {
    float w = 0.5f - 0.5f * cosf(3.14159265f * ((float)k + 0.5f) / (float)g->fade);
    x[k] = g->from[k] * (1 - w) + x[k] * w;
  }
}

// The game's read of a piece, for one smaller than its own 128 frames. The original drops everything there once more
// than 14 pieces wait: 14 of 32 frames are fewer than some inputs give at once, and the guitar would be lost each time.
// The same here, with 14 of the game's pieces. (self's callback, the note detection's, gets the piece as from the
// original)
static void guitar_take(rc_ctx *c, uint32_t self, uint32_t buffer, uint32_t piece) {
  const uint32_t count = self + RC_OFF(guitar_waiting), lock = self + RC_OFF(guitar_lock), to = rd(buffer);
  const uint32_t most = rd16(buffer + RC_OFF(ak_buffer_most));
  uint8_t *data = RC32_H(self + RC_OFF(guitar_data)), *anew = RC32_H(self + RC_OFF(guitar_anew));
  w32_cs_enter(c, lock);
  uint32_t waiting = rd(count);
  if ((*anew || waiting > 14 * GAMES_PIECE * sizeof(float)) && waiting) waiting = 0, *anew = 0;
  if (waiting >= piece) {
    memcpy(RC32_H(to), data, piece);
    memmove(data, data + piece, waiting -= piece);
    const uint16_t valid = (uint16_t)most;
    memcpy(RC32_H(buffer + RC_OFF(ak_buffer_valid)), &valid, sizeof valid);
  }
  w32_wr32(count, waiting);
  w32_cs_leave(lock);
  const uint32_t heard = rd(self + RC_OFF(guitar_heard));  // cdecl void(player, const float *, frames)
  if (heard) w32_guest_call(c, heard, W32_CDECL, 0, (uint32_t[]){rd(self + RC_OFF(guitar_player)), to, most}, 3, NULL);
  w32_guest_ret(c, (uint32_t)c->r[0], 4);
}

// The engine takes a piece of the guitar's sound, thiscall void(AkAudioBuffer *buffer), ret 4
void RC_FN(guitar_source_fill)(rc_ctx *c) {
  const uint32_t self = (uint32_t)c->r[1], buffer = rd((uint32_t)c->r[4] + 4);
  const uint32_t frame = rd16(self + RC_OFF(guitar_frame_bytes)), piece = frame * rd16(buffer + RC_OFF(ak_buffer_most));
  const uint32_t lock = self + RC_OFF(guitar_lock), data = rd(buffer);
  guitar *g = NULL;
  if (frame == sizeof(float) && piece && wa_host_lean()) {
    g = guitar_of(self, piece);
    w32_cs_enter(c, lock);
    uint32_t count = self + RC_OFF(guitar_waiting), waiting = rd(count);
    if (waiting <= RC_OFF(guitar_waiting) - RC_OFF(guitar_data)) {
      uint32_t left = guitar_trim(g, RC32_H(self + RC_OFF(guitar_data)), waiting);
      if (left != waiting) w32_wr32(count, left);
    }
    w32_cs_leave(lock);
  }
  if (frame == sizeof(float) && piece && piece < GAMES_PIECE * sizeof(float))
    guitar_take(c, self, buffer, piece);
  else
    RC_WFN(guitar_source_fill)(c);
  if (g && g->fade && data) guitar_fade(g, RC32_H(data));
}

#else
void RC_FN(ak_sink_callback)(rc_ctx *c) { RC_WFN(ak_sink_callback)(c); }
void RC_FN(ak_sink_needed)(rc_ctx *c) { RC_WFN(ak_sink_needed)(c); }
void RC_FN(ak_render_piece)(rc_ctx *c) { RC_WFN(ak_render_piece)(c); }
void RC_FN(guitar_source_fill)(rc_ctx *c) { RC_WFN(guitar_source_fill)(c); }
#endif
