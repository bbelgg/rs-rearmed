// Loops of the game's, run natively (docs/windows/DESIGN.md "Libraries"). Some of its functions go over long lists each
// frame and nearly always find nothing to do: which of the crowd's 2,048 sprites has to change places with the one
// before it, whether a stretch of one string's notes runs into another string's, which samples of a sound are peaks,
// which of the shop's answers have come. The functions stay the game's. A mid point (runtime/rc_mid.h) at the head of
// such a loop hands it to the native one here, which goes over what the loop would do nothing for and leaves off where
// there is something to do, or does the whole of it where that is only a sum.
//
// LP_NATIVE_LOOPS=0: the game's own, all of them. =check: the game's own run, and what the native ones would have done
// is compared with it.
//
// The numbers come out as the game's do: a value the game keeps in a float is one here, and a sum it makes on the x87
// is made in double precision, as the translated code makes it. On arm64 the reads and writes are plain, with a fence
// at either end of each part (enter, leave), as a relaxed translated function has them (xlat/relaxed.py).
#include <stdio.h>
#include <stdlib.h>

#include "rc_abi.h"
#include "rc_mid.h"
#include "win32_efd.h"
#include "win32_native.h"

w32_native w32_native_loops = {"LP_NATIVE_LOOPS", "loops", -1};

static inline uint32_t rd(uint32_t g) { return w32_rd32(g); }
static inline uint8_t rd8(uint32_t g) { return *(const uint8_t *)RC32_H(g); }
static inline float *f32(uint32_t g) { return (float *)RC32_H(g); }
static inline void enter(void) { w32_fence_write(); }
static inline void leave(void) { w32_fence_read(); }
static inline int mode(void) { return w32_native_mode(&w32_native_loops, 1); }
static inline uint32_t guest(const rc_mid_frame *f, int value) {
  void *p = (void *)(uintptr_t)rc_mid_get(f, value);
  return p ? RC32_G(p) : 0;
}

// --- the crowd's sprites ------------------------------------------------------------------------------------------
// They are drawn in the order of their layer (the flags' top four bits), their material, their picture and how far
// away they are, and are sorted anew each frame by one pass of insertion: from the second on, each moves up while it
// belongs before the one in front of it. From one frame to the next hardly any does.
#define SPRITES 2048u
#define HAS_PICTURE 0x4000000u
typedef struct { uint32_t flags, material, picture; float far; } sprite;
static inline sprite sprite_at(uint32_t g) {
  const uint32_t flags = rd(g + RC_OFF(sprite_flags));
  return (sprite){flags, rd(g + RC_OFF(sprite_material)), flags & HAS_PICTURE ? rd(g + RC_OFF(sprite_picture)) : 0,
                  *f32(g + RC_OFF(sprite_far))};
}
// Whether a, which comes after b, belongs before it. (A sprite and the one before it mostly have the same material and
// picture: those are looked into only where they differ.)
static inline int goes_before(const sprite *a, const sprite *b) {
  if ((a->flags ^ b->flags) >> 28) return a->flags >> 28 > b->flags >> 28;
  if (a->material != b->material) {
    const uint32_t oa = a->material ? rd(a->material + RC_OFF(material_order)) : 5;
    const uint32_t ob = b->material ? rd(b->material + RC_OFF(material_order)) : 5;
    return oa != ob ? oa < ob : a->material > b->material;
  }
  if (a->picture != b->picture) {
    const uint32_t oa = a->picture ? rd(a->picture + RC_OFF(picture_order)) : 0;
    const uint32_t ob = b->picture ? rd(b->picture + RC_OFF(picture_order)) : 0;
    if (oa != ob) return oa > ob;
  }
  return b->far < a->far;
}
// The first from k on that has to move, or the last of all
static uint32_t next_to_move(uint32_t crowd, uint32_t k) {
  const uint32_t all = rd(crowd + RC_OFF(crowd_sprites));
  sprite before = sprite_at(all + (k - 1) * RC_OFF(sprite_size));
  for (; k < SPRITES - 1; k++) {
    const sprite s = sprite_at(all + k * RC_OFF(sprite_size));
    if (goes_before(&s, &before)) break;
    before = s;
  }
  return k;
}
static int v_sprite, v_sprite_kept, v_crowd;
static void on_sprites(rc_mid_frame *f, void *user) {
  (void)user;
  const int m = mode();
  const uint32_t k = (uint32_t)rc_mid_get(f, v_sprite), crowd = guest(f, v_crowd);
  if (m == W32_GAMES_OWN || !k || k >= SPRITES - 1) return;
  if (m == W32_BOTH) {  // this pair stands as it is, or not: what the game makes of it is seen at the next
    static __thread struct { uint32_t k, stays, pair[2][8]; } last;
    const uint32_t at = rd(crowd + RC_OFF(crowd_sprites)) + (k - 1) * RC_OFF(sprite_size);
    if (last.k == k - 1 && k > 1) {
      const int stood = !memcmp(last.pair, RC32_H(at - RC_OFF(sprite_size)), sizeof last.pair);
      w32_native_checked(&w32_native_loops, "the crowd's order", stood == (int)last.stays);
    }
    last.k = k, last.stays = next_to_move(crowd, k) != k;
    memcpy(last.pair, RC32_H(at), sizeof last.pair);
    return;
  }
  const uint32_t to = next_to_move(crowd, k);
  leave();
  if (to == k) return;
  rc_mid_set(f, v_sprite, to);
  rc_mid_set(f, v_sprite_kept, to);
}

// --- the strings' stretches ---------------------------------------------------------------------------------------
// A string's stretches of notes are {start, end, a mark, another}, and the strings a tree by their numbers. A marked
// stretch that another string's begins in (the other one marked as well, and over at about its end) starts where that
// one does. Every stretch of a string is held against every one of every other.
#define NEARLY ((double)0.1f)
static uint32_t tree_first(uint32_t tree) { return rd(tree + RC_OFF(tree_left)); }
static uint32_t tree_next(uint32_t n) {
  uint32_t up = rd(n + RC_OFF(tree_right));
  if (up) {
    for (n = up; (up = rd(n + RC_OFF(tree_left)));) n = up;
    return n;
  }
  for (up = rd(n + RC_OFF(tree_parent)); n == rd(up + RC_OFF(tree_right)); up = rd(up + RC_OFF(tree_parent))) n = up;
  return rd(n + RC_OFF(tree_right)) != up ? up : n;
}
#define SPAN 12u  // a stretch
static void starts_moved(uint32_t strings) {
  for (uint32_t a = tree_first(strings); a != strings; a = tree_next(a)) {
    const uint8_t string = rd8(a + RC_OFF(tree_key));
    for (uint32_t e = rd(a + RC_OFF(string_spans)); e != rd(a + RC_OFF(string_spans) + 4); e += SPAN) {
      if (!rd8(e + 8)) continue;
      float *span = f32(e);
      float from = (float)((double)span[0] - NEARLY);
      const float to = (float)((double)span[1] + NEARLY);
      for (uint32_t b = tree_first(strings); b != strings; b = tree_next(b)) {
        if (rd8(b + RC_OFF(tree_key)) == string) continue;
        const uint32_t end = rd(b + RC_OFF(string_spans) + 4);
        for (uint32_t o = rd(b + RC_OFF(string_spans)); o != end; o += SPAN) {
          const float *other = f32(o);
          if (!rd8(o + 9) || !(other[1] >= from) || !(to >= other[1]) || !(other[0] > span[0])) continue;
          span[0] = other[0];
          from = (float)((double)span[0] - NEARLY);
        }
      }
    }
  }
}
static int v_strings, v_strings_after, c_strings_done;
// =check: every start, before (is_new 0) or after the game's own: kept, and compared
static __thread struct { float *was, *native; uint32_t n, room; } starts;
static uint32_t starts_all(uint32_t strings, float *to, int put) {
  uint32_t n = 0;
  for (uint32_t a = tree_first(strings); a != strings; a = tree_next(a))
    for (uint32_t e = rd(a + RC_OFF(string_spans)); e != rd(a + RC_OFF(string_spans) + 4); e += SPAN, n++)
      if (to && put) *f32(e) = to[n];
      else if (to) to[n] = *f32(e);
  return n;
}
static void on_strings(rc_mid_frame *f, void *user) {
  (void)user;
  const int m = mode();
  const uint32_t strings = guest(f, v_strings);
  if (m == W32_GAMES_OWN) return;
  if (m == W32_BOTH) {
    starts.n = starts_all(strings, 0, 0);
    if (starts.n > starts.room) {
      free(starts.was), free(starts.native);
      starts.room = starts.n, starts.was = malloc(4 * (size_t)starts.n), starts.native = malloc(4 * (size_t)starts.n);
    }
    if (!starts.n || !starts.was || !starts.native) { starts.n = 0; return; }
    starts_all(strings, starts.was, 0);
    starts_moved(strings);
    starts_all(strings, starts.native, 0);
    starts_all(strings, starts.was, 1);
    return;
  }
  enter();
  starts_moved(strings);
  leave();
  f->go = c_strings_done;
}
static void on_strings_done(rc_mid_frame *f, void *user) {
  (void)user;
  if (mode() != W32_BOTH || !starts.n) return;
  const uint32_t strings = guest(f, v_strings_after);
  int same = starts_all(strings, 0, 0) == starts.n;
  if (same) {
    starts_all(strings, starts.was, 0);
    same = !memcmp(starts.was, starts.native, 4 * (size_t)starts.n);
  }
  w32_native_checked(&w32_native_loops, "the strings' stretches", same);
  starts.n = 0;
}

// --- the peaks of a sound -----------------------------------------------------------------------------------------
// How many samples are higher than the one before and the one after, counted by adding one to a float
typedef float v4 __attribute__((vector_size(16)));
typedef int32_t i4 __attribute__((vector_size(16)));
static uint32_t peaks(const float *s, uint32_t n) {
  uint32_t k = 2, found = 0;
  i4 sum = {0};
  for (; k + 4 <= n; k += 4) {
    v4 a, b, c;
    memcpy(&a, s + k - 2, 16), memcpy(&b, s + k - 1, 16), memcpy(&c, s + k, 16);
    sum -= (i4)(a < b) & (i4)(c < b);
  }
  for (int i = 0; i < 4; i++) found += (uint32_t)sum[i];
  for (; k < n; k++) found += s[k - 2] < s[k - 1] && s[k] < s[k - 1];
  return found;
}
#define EXACT (1u << 24)  // a float counts up to there by ones
static int v_channel, v_sound, v_channel_after, c_peaks_done;
static __thread float peaks_native;
static __thread int peaks_due;
static void on_peaks(rc_mid_frame *f, void *user) {
  (void)user;
  const int m = mode();
  const uint32_t channel = guest(f, v_channel), n = rd(guest(f, v_sound) + RC_OFF(sound_samples_used));
  if (m == W32_GAMES_OWN || n > EXACT) return;
  const float found = n > 2 ? (float)peaks(f32(rd(channel + RC_OFF(channel_samples))), n) : 0;
  if (m == W32_BOTH) {
    peaks_native = found, peaks_due = 1;
    return;
  }
  enter();
  *f32(channel + RC_OFF(channel_peaks)) = found;
  leave();
  f->go = c_peaks_done;
}
static void on_peaks_done(rc_mid_frame *f, void *user) {
  (void)user;
  if (!peaks_due) return;
  peaks_due = 0;
  const float found = *f32(guest(f, v_channel_after) + RC_OFF(channel_peaks));
  w32_native_checked(&w32_native_loops, "a sound's peaks", found == peaks_native);
}

// --- the shop's answers -------------------------------------------------------------------------------------------
// For each pack the account has, the game asks Steam's shop on the web for its text, and each frame it looks for every
// answer that hasn't come in the whole list of what it has asked. Offline none ever comes, so with two hundred packs
// that is forty thousand looks a frame, and with a thousand a million. The list is gone through once here: while no
// answer has come at all, a pack that waits for one the list has is a pack nothing happens to.
static int v_shop, v_pack, v_pack_offset, c_packs_done;
static uint32_t pack_at(uint32_t shop, uint32_t k) { return rd(shop + RC_OFF(shop_packs)) + k * RC_OFF(pack_size); }
static uint32_t request_of(uint32_t shop, uint32_t k) { return rd(pack_at(shop, k) + RC_OFF(pack_request)); }
// The requests' list, where the connection is the class known here, and has the methods that are left out
static uint32_t requests_asked(void) {
  const uint32_t steam = rd(RC_ADDR(steam_connection)), vtable = steam ? rd(steam) : 0;
  if (!vtable || rd(vtable + 4 * RC_SLOT(steam_request_known)) != RC_ADDR(steam_request_known)) return 0;
  if (rd(vtable + 4 * RC_SLOT(steam_request_answer)) != RC_ADDR(steam_request_answer)) return 0;
  return rd8(steam + RC_OFF(steam_connected)) ? rd(steam + RC_OFF(steam_requests)) : 0;
}
static void on_packs(rc_mid_frame *f, void *user) {
  (void)user;
  const int m = mode();
  const uint32_t shop = guest(f, v_shop), asked = m == W32_GAMES_OWN ? 0 : requests_asked();
  if (!asked) return;
  const uint32_t first = rd(asked + RC_OFF(requests)), end = rd(asked + RC_OFF(requests) + 4);
  uint32_t known = 0;  // a number the list has
  for (uint32_t at = first; at != end; at += 4) {
    const uint32_t r = rd(at);
    if (r && rd8(r + RC_OFF(request_answered))) return;  // an answer: the game's own sees to this pack
    if (r && !known) known = rd(r);
  }
  const uint32_t n = (rd(shop + RC_OFF(shop_packs) + 4) - rd(shop + RC_OFF(shop_packs))) / RC_OFF(pack_size);
  const uint32_t from = (uint32_t)rc_mid_get(f, v_pack);
  uint32_t k = from, waits = 0;
  for (; k < n; k++) {
    const uint32_t number = request_of(shop, k);
    if (!number) continue;
    if (number != known) {
      uint32_t at = first;
      while (at != end && !(rd(at) && rd(rd(at)) == number)) at += 4;
      if (at == end) break;  // not asked: the game's own lets the pack go
      known = number;
    }
    waits = 1;
  }
  leave();
  if (k == from) return;
  if (m == W32_BOTH) {  // up to `to`, a pack is as it was once the game's own has had it
    static __thread struct { uint32_t shop, k, to, number; } last;
    if (last.shop == shop && last.k + 1 == from && from < last.to)
      w32_native_checked(&w32_native_loops, "the shop's answers", request_of(shop, last.k) == last.number);
    last.shop = shop, last.k = from, last.to = k, last.number = request_of(shop, from);
    return;
  }
  enter();
  if (waits) *(uint8_t *)RC32_H(shop + RC_OFF(shop_waits)) = 1;
  if (k == n) {
    f->go = c_packs_done;
    return;
  }
  rc_mid_set(f, v_pack, k);
  rc_mid_set(f, v_pack_offset, k * RC_OFF(pack_size));
}

void w32_loops_init(void) {
  if (mode() == W32_GAMES_OWN) return;
  const int sprites = rc_mid_add_name("loop_sprites", on_sprites, NULL);
  const int strings = rc_mid_add_name("loop_strings", on_strings, NULL);
  const int strings_done = rc_mid_add_name("loop_strings_done", on_strings_done, NULL);
  const int found = rc_mid_add_name("loop_peaks", on_peaks, NULL);
  const int found_done = rc_mid_add_name("loop_peaks_done", on_peaks_done, NULL);
  const int packs = rc_mid_add_name("loop_packs", on_packs, NULL);
  if (sprites < 0 || strings < 0 || strings_done < 0 || found < 0 || found_done < 0 || packs < 0) return;  // (logged)
  v_sprite = rc_mid_value(sprites, "sprite"), v_sprite_kept = rc_mid_value(sprites, "kept");
  v_crowd = rc_mid_value(sprites, "crowd");
  v_strings = rc_mid_value(strings, "strings"), c_strings_done = rc_mid_cont(strings, "done");
  v_strings_after = rc_mid_value(strings_done, "strings");
  v_channel = rc_mid_value(found, "channel"), v_sound = rc_mid_value(found, "sound");
  c_peaks_done = rc_mid_cont(found, "done"), v_channel_after = rc_mid_value(found_done, "channel");
  v_shop = rc_mid_value(packs, "shop"), v_pack = rc_mid_value(packs, "pack");
  v_pack_offset = rc_mid_value(packs, "offset"), c_packs_done = rc_mid_cont(packs, "done");
}
