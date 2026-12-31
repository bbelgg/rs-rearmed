// A Linux program's window drawn by the Vulkan renderer: rsl_vk.h.
//
// When a frame may begin. The wait for the screen comes after a frame is presented and before the game begins the next one,
// so what the game reads as it begins, its keys and its song's clock, is as new as it can be. While the game makes a frame,
// one finished picture waits for the screen and no more, as with the Mac's three drawables: a frame is on the screen two
// refreshes after the game began it, and its notes keep their place against the music.
//
// With low-latency presentation (RS_METAL_DRAWABLES=2) none waits, as with the Mac's two drawables: the game begins a frame
// as the last one is on the screen, and each is there a refresh sooner. The processor and the graphics card have that one
// refresh together then. A PC that can't keep to either gets its queue back: where frames come late one picture more waits
// for a while (rsl_more_waits, the rule OpenGL's frames have too: frame_wait.c). Where it is the desktop that is behind,
// a third frame may be under way, or up to a fifth (rsl_frames_more). And where frames take longer than a refresh, they are kept from
// beginning in pairs (rsl_even_start).
#include "rsl_vk.h"

#include <SDL3/SDL_vulkan.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "hdr.h"
#include "rsl.h"
#include "rsl_sdl.h"

rsl_gfx_calls rsl_gfx;

static _Atomic int g_w, g_h, g_vsync = 1, g_hidden, g_gone;
static _Atomic(rs_gfx_context *) g_ctx;
static void (*_Atomic g_presented)(void);

// --- the renderer, and its way back to OpenGL ---
int rsl_vk_chosen(void *(*find)(const char *name)) {
#define X(name) \
  if (!(rsl_gfx.name = (__typeof__(rsl_gfx.name))find("rs_gfx_" #name))) return 0;
  RSL_GFX_CALLS(X)
#undef X
  return rsl_gfx.backend() == RS_GFX_VULKAN;
}

SDL_Window *rsl_vk_window(const char *title, int w, int h, SDL_WindowFlags flags) {
  SDL_Window *window = SDL_CreateWindow(title, w, h, flags | SDL_WINDOW_VULKAN);
  if (!window) {
    fprintf(stderr, "[rs-gl] renderer: OpenGL (Vulkan was chosen, but there is no window for it: %s)\n", SDL_GetError());
    rsl_gfx.select(RS_GFX_GL);
  }
  return window;
}

// --- what the renderer asks of the window ---
static const char *const *extensions(void *user, unsigned *n) {
  (void)user;
  Uint32 count = 0;
  const char *const *list = SDL_Vulkan_GetInstanceExtensions(&count);
  *n = count;
  return list;
}

typedef struct {
  SDL_Window *window;
  VkInstance instance;
  VkSurfaceKHR surface;
  int ok;
} surface_ask;
static void surface_main(void *p) {
  surface_ask *a = p;
  a->ok = SDL_Vulkan_CreateSurface(a->window, a->instance, NULL, &a->surface);
  if (!a->ok) fprintf(stderr, "%s the window has no Vulkan surface: %s\n", rsl_sdl_tag, SDL_GetError());
}
static int surface(void *user, void *instance, uint64_t *out) {
  surface_ask a = {user, (VkInstance)instance, 0, 0};
  if (atomic_load(&g_gone) || !SDL_RunOnMainThread(surface_main, &a, true) || !a.ok) return 0;
  _Static_assert(sizeof a.surface == sizeof *out, "a surface is 64 bits");
  memcpy(out, &a.surface, sizeof *out);
  return 1;
}

static void size(void *user, int *w, int *h) {
  (void)user;
  *w = atomic_load(&g_w), *h = atomic_load(&g_h);
}
static void presented(void *user) {
  (void)user;
  void (*told)(void) = atomic_load(&g_presented);
  if (told) told();
}

rs_gfx_context *rsl_vk_context(SDL_Window *window, int w, int h, void (*told)(void)) {
  rs_gfx_window win = {.user = window, .extensions = extensions, .surface = surface, .size = size, .presented = presented};
  if (rsl_hdr_asked()) rsl_hdr_vk_window(&win);
  win.holds = rsl_wayland_holds();
  atomic_store(&g_presented, told);
  if (!atomic_load(&g_w)) rsl_vk_size(w, h);
  rs_gfx_context *c = rsl_gfx.create_window(&win, w, h);
  if (!c) return NULL;
  const char *driver = SDL_GetCurrentVideoDriver();
  fprintf(stderr, "%s graphics: the Vulkan renderer; the window through %s\n", rsl_sdl_tag, driver ? driver : "?");
  static int begun;
  if (rsl_hdr_asked() && !begun++) rsl_hdr_vk_start(window);
  atomic_store(&g_ctx, c);
  rsl_gfx.window_state(c, atomic_load(&g_vsync), atomic_load(&g_hidden));
  return c;
}

void rsl_vk_size(int w, int h) { atomic_store(&g_w, w), atomic_store(&g_h, h); }

void rsl_vk_gone(void) {
  atomic_store(&g_gone, 1);
  rsl_vk_state(atomic_load(&g_vsync), 1);
}

void rsl_vk_state(int vsync, int hidden) {
  hidden |= atomic_load(&g_gone);
  atomic_store(&g_vsync, vsync), atomic_store(&g_hidden, hidden);
  rs_gfx_context *c = atomic_load(&g_ctx);
  if (c) rsl_gfx.window_state(c, vsync, hidden);
}

int rsl_vk_switch(const char *name, const char *value, int *taken) {
  if (!atomic_load(&g_ctx)) return 0;
  *taken = rsl_gfx.set_switch(name, value);
  return 1;
}

// --- frames that begin evenly ---
// Two frames are on their way at a time, and each begins as the last but one comes on the screen. Where the graphics card
// needs longer than a refresh for one, they begin in pairs: on a 120 Hz screen one 25 ms after the one before it, the next 8
// ms after that, though each is shown for 17. The game moves its notes by the time between the beginnings, so they jerk. So
// a frame begins no sooner after the last than nine tenths of what frames have taken lately. The card hasn't come to it by
// then, so it is on the screen no later. And as it is a tenth less, frames are quicker again once the card is. Where the
// wait was over early (after two fifths of that time, sooner than in a pair) it is by a quarter: a load is behind us.
int64_t rsl_even_start(int64_t *usual, int64_t last, int64_t now, int64_t period) {
  if (period <= 0 || !last || now <= last) return now;
  if (!*usual) *usual = period;
  int64_t at = now, soonest = last + ((now - last) * 5 < *usual * 2 ? *usual * 3 / 4 : *usual * 9 / 10);
  if (*usual > period * 11 / 10 && soonest > now) at = soonest;
  int64_t took = at - last < *usual * 2 ? at - last : *usual * 2;  // (a stop is no measure)
  *usual += (took - *usual) / 8;
  return at;
}

// --- a third frame under way ---
// Some desktops need three refreshes of a fast screen to show a frame (KDE Plasma at 120 Hz: 25 ms from its beginning).
// With two under way that is two frames in three refreshes, 80 a second, with the graphics card idle meanwhile. So it is
// with a frame that takes the processor and the card nearly two refreshes together, on a quick desktop too. A third fills
// the gap, and each is on the screen as soon after its beginning as before, if it begins as the card can take it up
// (rsl_card_start). Where a third would only wait, the notes would be later by a refresh. So it is tried, and kept only
// where frames are a tenth more and no later than by a quarter of a refresh:
//   - after two seconds in a row that miss a twentieth of the refreshes;
//   - two are seen once more after a try that did well: a load that ended meanwhile is no merit of the third.
//     (Not where a third was under way just before.) As the load may still have been ending then, they are seen again
//     after two seconds, once a minute at most;
//   - what a try has shown holds for ten seconds, then three times as long each time, up to ten minutes. Then it is
//     tried again, with two first where a third is under way. A third that was turned down gets its next try after ten
//     seconds where two have become a tenth slower since: that is another scene. Twice as long each time, until one is
//     kept: a picture that is quick and slow by turns gets no try after another.
// On a screen faster than 150 Hz a stretch is half a second, and three quarters of a refresh later will do: a quarter of so
// short a refresh is less than a desktop's own pace differs from one stretch to the next, and a frame that only waited would be
// a whole one later. By the quarter a frame that KDE at 240 Hz needed was turned down more often than not. A twentieth more
// frames will do as well, and one turned down gets its next try after five seconds, then ten: that desktop's own time changes
// every few seconds, and one unlucky look had left a song at 120 frames a second for half a minute.
// At 60 Hz a frame that comes late is seen the most, and a desktop that needs two refreshes and a bit makes many: KDE Plasma
// on an M1 with Asahi, whose graphics card is slow to it, came to 41 to 55 frames a second with two under way, and to 60 with
// three, each 4 to 12 ms later. So a refresh later and a twentieth more frames will do on such a screen: where two keep to
// its rate no third is tried. And one turned down gets its next try after five seconds, then ten, up to forty: a look that fell
// into a load had left the menus at 45 frames a second for half a minute.
#define SEC INT64_C(1000000000)
#define SLOW(period) ((period) > SEC / 80)
#define FAST(period) ((period) < SEC / 150)
static int third_helps(int64_t third, double third_rate, int64_t two, double two_rate, int64_t period) {
  int64_t later = SLOW(period) ? period : FAST(period) ? period * 3 / 4 : period / 4;
  return third && two && third <= two + later && third_rate >= two_rate * (SLOW(period) || FAST(period) ? 1.05 : 1.1);
}
static void third_holds(rsl_third_rule *r, int64_t now) {
  r->down = 5 * SEC;
  r->down_rate = 0, r->next = now + r->hold, r->hold = r->hold * 3 > 600 * SEC ? 600 * SEC : r->hold * 3;
}
static void third_turned_down(rsl_third_rule *r, int64_t now, double two_rate, int64_t period) {
  if (FAST(period)) r->next = now + r->down, r->down = r->hold = 10 * SEC;
  else if (SLOW(period)) r->next = now + r->down, r->hold = 10 * SEC, r->down = r->down < 20 * SEC ? r->down * 2 : 40 * SEC;
  else third_holds(r, now);
  r->down_rate = two_rate, r->again = now + r->wait;
}
int rsl_third_frame(rsl_third_rule *r, int64_t now, int64_t period, int64_t delay) {
  int64_t frame = r->last ? now - r->last : 0;
  if (!r->hold) r->hold = r->wait = 10 * SEC, r->down = 5 * SEC;
  r->last = now;
  // (a load, a window no one saw: the second begins anew)
  if (period <= 0 || frame <= 0 || (frame > period * 7 / 2 && frame > SEC * 6 / 100)) {
    r->since = now, r->delays = 0, r->frames = r->known = r->slow = 0;
    return r->third;
  }
  if (!r->since) r->since = now - frame;
  if (r->settling) {  // (the frames under way as it began, or ended)
    if (now - r->since < SEC / 4) return r->third;
    r->settling = 0, r->since = now, r->delays = 0, r->frames = r->known = 0;
    return r->third;
  }
  r->frames++;
  if (delay > 0) r->known++, r->delays += delay;
  if (now - r->since < (FAST(period) ? SEC / 2 : SEC)) return r->third;
  double rate = (double)r->frames / (double)(now - r->since);  // (a ns)
  int64_t mean = r->known * 2 >= r->frames ? r->delays / r->known : 0;
  int misses = rate * (double)period < 0.95 && mean;
  r->since = now, r->delays = 0, r->frames = r->known = 0;
  int was = r->third;
  if (r->trying && r->third) {
    r->slow = 0;
    if (third_helps(mean, rate, r->two_delay, r->two_rate, period)) {
      if (r->sure < 0) r->sure = r->trying = 0, third_holds(r, now);
      else r->third = 0, r->sure = 1, r->third_rate = rate, r->third_delay = mean;
    } else {
      r->third = r->trying = r->sure = 0;
      third_turned_down(r, now, r->two_rate, period);
    }
  } else if (r->sure > 0) {
    r->sure = r->trying = 0;
    r->third = misses && third_helps(r->third_delay, r->third_rate, mean, rate, period);
    if (!r->third) {
      third_turned_down(r, now, rate, period);
    } else {
      r->wait = 10 * SEC;
      if (now >= r->soon) r->down_rate = 0, r->next = now + 2 * SEC, r->soon = now + 60 * SEC;
      else third_holds(r, now);
    }
    if (!misses) r->hold = 10 * SEC;  // (two do)
  } else if (r->third) {
    if (now >= r->next) r->third = 0, r->trying = 1;
  } else if (misses) {
    int other = now >= r->again && rate < r->down_rate * 0.9;
    if (++r->slow >= 2 - r->trying && (now >= r->next || other)) {
      if (other) r->hold = r->wait, r->wait = r->wait * 2 > 600 * SEC ? 600 * SEC : r->wait * 2;
      r->sure = -r->trying, r->third = r->trying = 1, r->two_rate = rate, r->two_delay = mean, r->slow = 0;
    }
  } else {
    if (r->trying) r->trying = 0, r->hold = 10 * SEC;  // (two do again)
    r->slow = 0;
  }
  r->settling = r->third != was;
  return r->third;
}
// A desktop that is further behind yet, as one is on a screen of 240 Hz, needs a fourth and a fifth: KDE there with NVIDIA's
// card and HDR takes four to five refreshes, which are 144 to 180 frames a second with three under way. It is the same question
// again, three against four and four against five, and is asked only where the one before is kept, on a screen faster than 150
// Hz: a slower one has not been seen to need it. From a try of one until it is turned down the rules before it rest: what
// frames do then says nothing of fewer.
int rsl_frames_more(rsl_third_rule r[RSL_MORE], int64_t now, int64_t period, int64_t delay) {
  for (int i = 0; i < RSL_MORE - 1; i++) {
    int next = r[i + 1].third || r[i + 1].trying;
    for (int k = i + 2; k < RSL_MORE; k++) next |= r[k].third || r[k].trying;
    if (next) {
      r[i].last = 0;
      continue;
    }
    rsl_third_frame(&r[i], now, period, delay);
    if (!r[i].third || r[i].trying || r[i].settling || !FAST(period)) {
      for (int k = i + 1; k < RSL_MORE; k++) r[k].last = r[k].since = 0, r[k].slow = 0;
      return i + r[i].third;
    }
  }
  return RSL_MORE - 1 + rsl_third_frame(&r[RSL_MORE - 1], now, period, delay);
}
// The frames that came before anyone looked are the ones that came soon: without them the mean would be too long.
int64_t rsl_came_at(int64_t seen, int64_t looked, int64_t period) {
  if (!seen || period <= 0 || looked < seen || looked - seen > SEC) return 0;
  return looked - (looked - seen) % period;
}
// With a third under way, or a fourth, the last frame but one being on the screen says nothing of the card. Were a frame begun as soon as
// it may be, its commands would wait for the card, and its notes be later by that. So it begins so long after the card came
// to the last one that its own commands reach the card just before that is done: what the drawing takes longer than the
// processor's part. That is found by the frames: a little longer where one had to wait, shorter where the card stood idle.
int64_t rsl_card_start(int64_t *after, int64_t free_at, int64_t queued, int64_t now, int64_t period) {
  if (!free_at || period <= 0) return now;
  *after += queued ? (queued - period / 16) / 4 : -period / 32;
  *after = *after < 0 ? 0 : *after > period * 2 ? period * 2 : *after;
  return free_at + *after > now ? free_at + *after : now;
}

// What the rules above go by, and what comes of it: a line every ten seconds, or with RS_VK_FRAME_LOG=1 every second. Of a
// frame: MADE the game's own part, WAITED the wait for the screen after it (none: the game's part is the limit), QUEUED what its
// drawing had to wait for the card (known from three under way on), DELAY from its beginning to the screen (0: not seen).
static void rules_log(int under_way, int trying, int64_t now, int64_t made, int64_t waited, int64_t queued, int64_t delay) {
  static int64_t every, since, delays, mades, waits, queues, longest;
  static int frames, known;
  if (!every) {
    const char *e = getenv("RS_VK_FRAME_LOG");
    every = e && *e && *e != '0' ? SEC : 10 * SEC;
  }
  if (!since) since = now;
  frames++, mades += made, waits += waited, queues += queued, known += delay > 0, delays += delay > 0 ? delay : 0;
  longest = made > longest ? made : longest;
  if (now - since < every) return;
  double n = frames * 1e6;
  fprintf(stderr, "%s %.1f frames a second, %d under way%s: the game's part %.1f ms (%.1f at most), then a wait of %.1f, the card's "
          "queue %.1f; on the screen %.1f ms after they begin (%d of %d seen)\n", rsl_sdl_tag, frames * 1e9 / (double)(now - since),
          under_way, trying ? ", to see" : "", (double)mades / n, (double)longest / 1e6, (double)waits / n, (double)queues / n,
          known ? (double)delays / known / 1e6 : 0, known, frames);
  since = now, delays = mades = waits = queues = longest = 0, frames = known = 0;
}

// --- the wait ---
static int64_t clock_now(void) {  // (the renderer's clock, seen_at's; SDL's begins with the program)
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * SEC + t.tv_nsec;
}
static int third_tried(const rsl_third_rule r[RSL_MORE]) {
  for (int i = 0; i < RSL_MORE; i++)
    if (r[i].trying) return 1;
  return 0;
}
static void third_rests(rsl_third_rule r[RSL_MORE]) {
  for (int i = 0; i < RSL_MORE; i++) r[i].last = 0;
}
int rsl_vk_most;  // one on Wayland, as with OpenGL there (SDL's swap has one wait)
int rsl_vk_wait(rs_gfx_context *c, uint64_t period_ns) {
  static rsl_queue_rule rule;
  static int64_t begun, last;  // the game's frame began, and the one before was over: the end of the last call
  static int quick, fast;
  static int64_t usual, period_before;
  static rsl_third_rule third[RSL_MORE];
  static int extra;            // frames under way besides the two: rsl_frames_more
  static int64_t began[8];  // when each frame did, by its number
  static uint64_t seen;
  static int extra_said;
  static int64_t after, seen_at;
  int64_t drawn = (int64_t)SDL_GetTicksNS(), period = (int64_t)period_ns;
  if (period != period_before) {  // (another screen, or this one at another rate: the frames are measured anew)
    period_before = period;
    usual = 0;
    quick = fast = 0;
    memset(third, 0, sizeof third), extra = 0;
  }
  if (!atomic_load(&g_vsync) || atomic_load(&g_hidden) || !c) {
    begun = last = drawn;
    rule.last = usual = 0;
    third_rests(third);
    quick = fast = 0;
    return 0;
  }
  if (!rsl_vk_most) {
    const char *driver = SDL_GetCurrentVideoDriver();
    rsl_vk_most = driver && !strcmp(driver, "wayland") ? 1 : 2;
  }
  int most = rsl_vk_most, asked = rsl_low_latency() ? 0 : 1;
  int waiting = asked + rule.more < most ? asked + rule.more : most;
  // (With low latency too, once one waits: a desktop three refreshes behind made that 160 frames a second at 240 Hz.)
  int spare = waiting == 1 ? extra : 0;
  rs_gfx_screen s;
  int64_t limit = period * 6 > 100000000 ? period * 6 : 100000000;
  rsl_gfx.wait(c, waiting + spare, (uint64_t)limit, &s);
  int64_t now = (int64_t)SDL_GetTicksNS(), off = clock_now() - now;
  if (!s.stalled && !fast && waiting) {  // (where none waits one is on its way at a time)
    int64_t at = now;
    if (spare) at = rsl_card_start(&after, s.free_at ? (int64_t)s.free_at - off : 0, (int64_t)s.queued, now, period);
    // A frame that came while the game made the next is known by the last whose coming was seen (rsl_came_at). With a third
    // under way or more that is all of them now and then: so while this one is held back, or for that once a second, the last but
    // one is looked out for.
    int64_t old = spare && s.told ? now + off - seen_at : 0;
    if (old > SEC / 4 && (at > now || old > SEC * 3 / 4)) {
      rs_gfx_screen l;
      rsl_gfx.wait(c, 1 | RS_GFX_LOOK, (uint64_t)(at > now ? at - now : period * 3 / 2), &l);
      if (l.seen > s.seen && l.seen_at) seen_at = (int64_t)l.seen_at;
      now = (int64_t)SDL_GetTicksNS();
    }
    at = rsl_even_start(&usual, last, at > now ? at : now, period);
    if (at > now) {
      SDL_DelayPrecise((Uint64)(at - now));
      now = (int64_t)SDL_GetTicksNS();
    }
  }
  int64_t frame = now - last;
  // A screen that holds no frame (no display, an X server of its own) is told by frames that come faster than its rate.
  // (Where a present could wait for good, and the driver tells nothing, the renderer has none that wait.)
  quick = !s.stalled && period > 0 && frame < period * 8 / 10 ? quick + 1 : 0;
  if ((quick >= 30 || (!s.stalled && !s.told && rsl_wayland_holds())) && !fast) {
    fast = 1;
    fprintf(stderr, "%s the window's frames don't wait for the display: the game keeps to %.0f Hz itself\n", rsl_sdl_tag,
            1e9 / (double)period);
  }
  if (s.stalled || fast) {
    rule.last = usual = 0;  // (a window no one sees: no frame of the rules')
    third_rests(third);
  } else {
    int64_t delay = 0;
    if (waiting == 1 && s.told) {
      int64_t at = (int64_t)s.seen_at;
      if (at) seen_at = at > seen_at ? at : seen_at;
      else at = rsl_came_at(seen_at, drawn + off, period);
      if (s.seen > seen && began[s.seen % 8] && at > began[s.seen % 8]) delay = at - began[s.seen % 8];
      extra = rsl_frames_more(third, now, period, delay);
      int trying = third_tried(third);
      if (extra != spare) usual = after = 0;  // (the frames begin at another pace from here)
      if (!trying && extra != extra_said) {
        static const char *const N[] = {"two", "three", "four", "five"};
        if (extra > extra_said)
          fprintf(stderr, "%s a frame takes longer than %s refreshes to be on the screen: %s are on their way from here\n", rsl_sdl_tag,
                  N[extra - 1], N[extra]);
        else
          fprintf(stderr, "%s %s frames are on their way to the screen again\n", rsl_sdl_tag, N[extra]);
        extra_said = extra;
      }
      // (low latency: where even two are too few, one alone would only be late again)
      if (extra && rule.until < now + SEC) rule.until = now + SEC;
    } else {
      third_rests(third);
    }
    rules_log(1 + waiting + spare, third_tried(third), now, begun ? drawn - begun : 0, now - drawn, (int64_t)s.queued, delay);
    int was = rule.more;
    if (rsl_more_waits(&rule, asked, most, begun, drawn, now, period) != was)
      fprintf(stderr, "%s frames %s: %d wait%s for the screen from here\n", rsl_sdl_tag,
              rule.more > was ? "come late" : "keep to the screen again", asked + rule.more, asked + rule.more == 1 ? "s" : "");
  }
  begun = last = now;
  seen = s.seen;
  began[(s.sent + 1) % 8] = clock_now();
  return !s.stalled && !fast;
}

// --- a mod's colour grade, and pictures ---
void rsl_vk_grade(rs_gfx_context *c) {
  float *cube;
  int size;
  if (!rsl_picture_grade_take(&cube, &size)) return;
  if (rsl_gfx.grade(c, cube, size))
    fprintf(stderr, "%s picture grade: not to be had: the frame is left alone\n", rsl_sdl_tag);
  free(cube);
}

void rsl_vk_save_picture(rs_gfx_context *c, const char *path) {
  int w = 0, h = 0;
  unsigned char *rgb = rsl_gfx.read_shown(c, &w, &h);
  FILE *f = rgb ? fopen(path, "wb") : NULL;
  if (!f) {
    fprintf(stderr, "%s the frame could not be saved to %s\n", rsl_sdl_tag, path);
    free(rgb);
    return;
  }
  size_t n = (size_t)w * (size_t)h * 3;
  if (rsl_hdr_on()) {  // (the signal's 16 bits: sdl_screen.c)
    for (size_t k = 0; k < n; k++) {
      unsigned char low = rgb[k * 2];
      rgb[k * 2] = rgb[k * 2 + 1], rgb[k * 2 + 1] = low;
    }
    char text[160];
    fprintf(f, "P6\n# %s\n%d %d\n65535\n", rsl_hdr_values(text, sizeof text), w, h);
    n *= 2;
  } else {
    fprintf(f, "P6\n%d %d\n255\n", w, h);
  }
  fwrite(rgb, 1, n, f);
  fclose(f);
  free(rgb);
  fprintf(stderr, "%s frame saved: %s (%d x %d)\n", rsl_sdl_tag, path, w, h);
}
