// Low-latency presentation (RS_METAL_DRAWABLES=2) finishes each frame before the next begins: the processor's part and
// the graphics chip's come one after the other. In a song that is what it is for. A menu that is late by it is better
// off with the two side by side: there the wait is left out, from where half of a run of frames came late until the
// next song. A song keeps the wait as long as its frames come in time. When one of eight in two seconds or so is late,
// the stutter costs more than the wait is worth: it is left out for ten seconds, then tried again, and each time that
// doesn't help for twice as long. Plain C, for its test (android/test/rules_test.c).
#ifndef RS_ANDROID_WAIT_H
#define RS_ANDROID_WAIT_H

enum { RS_ANDROID_WAIT_RUN = 16, RS_ANDROID_WAIT_SONG = 128, RS_ANDROID_WAIT_REST = 600, RS_ANDROID_WAIT_MOST = 38400 };
typedef struct {
  int frames, late, off;
  int song, rest, left;  // a song is played; the next rest's frames; those left of this one
} rs_android_wait_rule;

// A frame that took MS where one means to take PERIOD; SONG: notes are played. Whether the next one waits for the chip
static inline int rs_android_waits(rs_android_wait_rule *r, int song, double ms, double period) {
  if (song != r->song) r->song = song, r->rest = RS_ANDROID_WAIT_REST, r->frames = r->late = r->off = r->left = 0;
  if (r->left) return !--r->left;
  if (r->off) return 0;
  r->frames++, r->late += ms > 1.2 * period;
  if (r->frames < (song ? RS_ANDROID_WAIT_SONG : RS_ANDROID_WAIT_RUN)) return 1;
  int many = (song ? 8 : 2) * r->late >= r->frames;
  r->frames = r->late = 0;
  if (!many) return 1;
  if (!song) return r->off = 1, 0;
  r->left = r->rest;
  if (r->rest < RS_ANDROID_WAIT_MOST) r->rest *= 2;
  return 0;
}
#endif
