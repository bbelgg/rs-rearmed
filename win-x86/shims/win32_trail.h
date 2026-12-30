// The memory the game thread comes to next, fetched ahead of it, for native code that walks for the game
// (win32_scene.c).
//
// The game keeps its scene in thousands of small blocks all over its heap, and goes through them every frame, from one
// block to the next by the pointer in the first. The processor can't fetch a block before it has read the one that says
// where it is, so it waits for each. But the walk goes the same way every frame, but for a few objects. So it leaves a
// trail: it writes down what it comes to, in a ring that holds more than a frame's. While a frame goes the way of the
// one before, the entry a little further on in the old trail is what comes next, and is fetched now. Where the way is
// another (an object is new, or gone, or drawn in another order), the next place that was seen before says where in the
// old trail to go on.
//
// A fetch reads nothing the game sees and can't fault, so a wrong guess costs a little time and nothing else.
//
// Tried and left out (2026-12-24): the same at a hundred loads of the translated code, those a profile had the thread
// waiting at. They are passed too often for what they miss: it cost more than it won.
#ifndef WIN32_TRAIL_H
#define WIN32_TRAIL_H
#include "rc_abi.h"

#define W32_TRAIL_SIZE (1u << 16)  // entries
#define W32_TRAIL_SEEN_BITS 13
typedef struct {
  uint32_t n;     // entries written
  uint32_t j;     // the entry of the old trail that comes next, if this frame goes the same way; n: not known
  uint32_t last;  // the newest entry
  uint32_t at[W32_TRAIL_SIZE];
  uint32_t seen[1u << W32_TRAIL_SEEN_BITS];  // where an entry was written last, by its hash (of every fourth entry)
} w32_trail;
extern __thread w32_trail *w32_trail_mine;  // this thread's; 0: it has none
extern uint32_t w32_trail_ahead;            // how many entries ahead is fetched; 0: no trail is kept (LP_TRAIL)
void w32_trail_start(void);                 // this thread gets one, if the walk is native and any are kept

// An entry: a guest address, and in its low bits how much from there on: a line (the address is a line's), an object of
// the scene (0xe0 bytes), a mesh (0x148). The scene's blocks are at multiples of sixteen.
enum { W32_TRAIL_LINE, W32_TRAIL_OBJECT, W32_TRAIL_MESH };
static inline void w32_trail_fetch(uint32_t e) {
  const char *p = (const char *)rc_mem + (e & ~15u);
  __builtin_prefetch(p);
  if (!(e & 15)) return;
  __builtin_prefetch(p + 0x40);
  __builtin_prefetch(p + 0x80);
  __builtin_prefetch(p + 0xc0);
  __builtin_prefetch(p + 0xdc);
  if ((e & 15) == W32_TRAIL_OBJECT) return;
  __builtin_prefetch(p + 0x100);
  __builtin_prefetch(p + 0x144);
}
static inline void w32_trail_put(w32_trail *t, uint32_t e) {
  if (e == t->last) return;
  t->last = e;
  const uint32_t n = t->n;
  uint32_t j = t->j, *seen = &t->seen[(e * 2654435761u) >> (32 - W32_TRAIL_SEEN_BITS)];
  t->at[n % W32_TRAIL_SIZE] = e;
  t->n = n + 1;
  if (__builtin_expect(t->at[j % W32_TRAIL_SIZE] != e || j == n, 0)) {
    const uint32_t k = *seen;
    // (not one the ring has gone over since)
    j = n - k - 1 < W32_TRAIL_SIZE - 257 && t->at[k % W32_TRAIL_SIZE] == e ? k : n;
  }
  if (!(n & 3)) *seen = n;
  t->j = j + 1;
  if (__builtin_expect(j != n, 1)) w32_trail_fetch(t->at[(j + 1 + w32_trail_ahead) % W32_TRAIL_SIZE]);
}
static inline void w32_trail_note(uint32_t e) {
  w32_trail *t = w32_trail_mine;
  if (t) w32_trail_put(t, e);
}

#endif
