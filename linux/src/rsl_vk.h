// A Linux program's window drawn by the Vulkan renderer (vk_window.c): what the Mac game's shell (shell.c) and Learn &
// Play's window (linux/lp/lp_window.c) share. The renderer has its own window code (shims/opengl/src/vk/vk_present.c), which
// is told of SDL's window through rs_gfx.h's calls; here are those calls, found by name, as the Mac game's program isn't
// linked with the renderer's library, and when a frame may begin.
#ifndef RSL_VK_H
#define RSL_VK_H

#include <SDL3/SDL.h>
#include <stdint.h>

#include "rs_gfx.h"

// libRSOpenGL's calls the two programs make of a window it draws itself
#define RSL_GFX_CALLS(X)                                                                                         \
  X(backend) X(select) X(create_window) X(window_state) X(scene_end) X(grade) X(read_shown) X(wait) X(present)   \
  X(resize) X(set_switch) X(cgl)
typedef struct {
#define X(name) __typeof__(rs_gfx_##name) *name;
  RSL_GFX_CALLS(X)
#undef X
} rsl_gfx_calls;
extern rsl_gfx_calls rsl_gfx;

// Finds them with FIND; 1 when the renderer chosen is Vulkan and there is a card for it (else the log has said why not).
int rsl_vk_chosen(void *(*find)(const char *name));
// A new window for it, or NULL: the renderer is OpenGL from then on, and the log has the reason.
SDL_Window *rsl_vk_window(const char *title, int w, int h, SDL_WindowFlags flags);
// The context whose frames WINDOW shows, framebuffer 0 being W x H, current on this thread, which presents from now on;
// or NULL, as above: the caller destroys the window and makes one for OpenGL.
rs_gfx_context *rsl_vk_context(SDL_Window *window, int w, int h, void (*presented)(void));
// The window's size in pixels, as its events tell it, and whether frames wait for the screen and anyone sees them. Any
// thread.
void rsl_vk_size(int w, int h);
void rsl_vk_state(int vsync, int hidden);
void rsl_vk_gone(void);  // the display is gone from under the window: nothing more is asked of it, or of SDL's main thread
// After a present, on its thread, holding no lock: the wait for the screen, so that the game reads its keys and its clock as
// late as it can. 1 when the screen gave the pace; 0 when it doesn't (the window can't be seen, no display): the caller's
// clock has to.
int rsl_vk_wait(rs_gfx_context *c, uint64_t period_ns);
extern int rsl_vk_most;  // so many finished frames can wait where they come late (0: by the window system; its test sets it)
// Its rule for frames that take longer than a refresh, alone, for its test: when the next one begins, NOW or later. LAST: when
// the last did (0: none); USUAL, 0 at first: what frames have taken lately. All in ns.
int64_t rsl_even_start(int64_t *usual, int64_t last, int64_t now, int64_t period);
// Its rule for a third frame under way, alone, for its test: whether the next wait allows one. After each wait: NOW; the time
// from a frame's beginning to its being on the screen (0: not known). ns.
typedef struct {
  int64_t last, since, delays;                    // the stretch being measured
  int frames, known, settling;
  int third, trying, slow;                        // now; just begun, or ended to see; slow seconds in a row
  int sure;                                       // two are seen once more after a third did well, before it is kept (-1: there is no need)
  int64_t two_delay, third_delay, next, hold;     // the delays seen; when to look again; for so long after that
  double two_rate, third_rate;
  double down_rate;                               // what two did as a third was turned down (0: it wasn't)
  int64_t again, wait;                            // when it may be tried again at the soonest where they do less; after how long
  int64_t down;                                   // on a fast screen: how long after it is turned down it is tried again
  int64_t soon;                                   // when a third that is kept may be looked at again early, the next time
} rsl_third_rule;
int rsl_third_frame(rsl_third_rule *rule, int64_t now, int64_t period, int64_t delay);
// Its rules in a row, a third frame, then a fourth and a fifth: how many the next wait allows besides the two, 0 to RSL_MORE.
#define RSL_MORE 3
int rsl_frames_more(rsl_third_rule rule[RSL_MORE], int64_t now, int64_t period, int64_t delay);
// And when a frame begins then, NOW or later: the graphics card was free for the last one at FREE_AT (0: not known), which had
// waited QUEUED for it. AFTER, 0 at first: how long after that the next begins. ns.
// When a frame came that was there already as the wait began, at LOOKED, by the last whose coming was seen, at SEEN: with a
// refresh, and hardly before the last one. 0: not known.
int64_t rsl_came_at(int64_t seen, int64_t looked, int64_t period);
int64_t rsl_card_start(int64_t *after, int64_t free_at, int64_t queued, int64_t now, int64_t period);
void rsl_vk_grade(rs_gfx_context *c);  // a mod's colour grade, where it has changed (picture_grade.c)
void rsl_vk_save_picture(rs_gfx_context *c, const char *path);  // the frame presented last, as a PPM

#endif
