// The window of an HDR picture (hdr.h): its format, and what the desktop is told of it.
//
// Mesa's and NVIDIA's EGL have no HDR colour space for a Wayland window, and SDL describes no OpenGL window's surface.
// So the window's surface is described here, over Wayland's color-management-v1 protocol, on SDL's own connection and
// a queue of events of our own. A surface can have one colour-management object: SDL 3.4 makes only the objects that
// tell of the screen, and the drivers' EGL none.
//
// The Vulkan renderer's window has two ways (rs_gfx.h). Where the graphics driver has an HDR10 swapchain it tells the
// desktop of the window's colours itself, and this file asks of the screen alone and says where the frames go. Else the
// window is described here as OpenGL's is, each change with the frame it belongs to.
//
// The protocol's messages are declared below by hand, and libwayland-client is the one SDL has loaded, so that the
// build needs nothing of Wayland and a system without it still starts the game.
#include <dlfcn.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "hdr.h"
#include "rs_gfx.h"
#include "rsl_sdl.h"

// --- libwayland-client, as SDL loaded it ---
struct wl_interface;
struct wl_message {
  const char *name, *signature;
  const struct wl_interface **types;
};
struct wl_interface {
  const char *name;
  int version, method_count;
  const struct wl_message *methods;
  int event_count;
  const struct wl_message *events;
};
struct wl_proxy;
struct wl_display;
struct wl_event_queue;

#define WL_CALLS(X)                                                                                            \
  X(struct wl_proxy *, wl_proxy_marshal_flags, (struct wl_proxy *, uint32_t, const struct wl_interface *, uint32_t, \
                                                uint32_t, ...))                                                \
  X(int, wl_proxy_add_listener, (struct wl_proxy *, void (**)(void), void *))                                  \
  X(void, wl_proxy_destroy, (struct wl_proxy *))                                                               \
  X(void *, wl_proxy_create_wrapper, (void *))                                                                 \
  X(void, wl_proxy_wrapper_destroy, (void *))                                                                  \
  X(void, wl_proxy_set_queue, (struct wl_proxy *, struct wl_event_queue *))                                    \
  X(struct wl_event_queue *, wl_display_create_queue, (struct wl_display *))                                   \
  X(void, wl_event_queue_destroy, (struct wl_event_queue *))                                                   \
  X(int, wl_display_roundtrip_queue, (struct wl_display *, struct wl_event_queue *))                           \
  X(int, wl_display_dispatch_queue_pending, (struct wl_display *, struct wl_event_queue *))
#define WL_DEFINE(ret, name, args) static ret(*p_##name) args;
WL_CALLS(WL_DEFINE)
static const struct wl_interface *p_registry_interface;

static int wayland_calls(void) {
  void *lib = dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_NOLOAD);
  if (!lib) return 0;
  int ok = 1;
#define WL_LOAD(ret, name, args) ok &= (p_##name = (ret(*) args)dlsym(lib, #name)) != NULL;
  WL_CALLS(WL_LOAD)
  return ok & ((p_registry_interface = dlsym(lib, "wl_registry_interface")) != NULL);
}

// --- color-management-v1, version 1 (wayland-protocols, staging): the messages used, and those before them ---
static const struct wl_interface *no_types[8];
#define M(name, signature) {name, signature, no_types}
#define COUNT(a) (int)(sizeof(a) / sizeof *(a))
#define INTERFACE(var, iface, requests, events) \
  static const struct wl_interface var = {iface, 1, COUNT(requests), requests, COUNT(events), events}

static const struct wl_message manager_requests[] = {
    M("destroy", ""), M("get_output", "no"), M("get_surface", "no"), M("get_surface_feedback", "no"),
    M("create_icc_creator", "n"), M("create_parametric_creator", "n"), M("create_windows_scrgb", "n")};
static const struct wl_message manager_events[] = {M("supported_intent", "u"), M("supported_feature", "u"),
                                                   M("supported_tf_named", "u"), M("supported_primaries_named", "u"),
                                                   M("done", "")};
INTERFACE(manager_interface, "wp_color_manager_v1", manager_requests, manager_events);
enum { MANAGER_GET_SURFACE = 2, MANAGER_GET_FEEDBACK = 3, MANAGER_CREATE_PARAMS = 5 };

static const struct wl_message surface_requests[] = {M("destroy", ""), M("set_image_description", "ou"),
                                                     M("unset_image_description", "")};
static const struct wl_interface surface_interface = {"wp_color_management_surface_v1", 1, COUNT(surface_requests),
                                                      surface_requests, 0, NULL};
enum { SURFACE_SET = 1, SURFACE_UNSET = 2 };

static const struct wl_message feedback_requests[] = {M("destroy", ""), M("get_preferred", "n"),
                                                      M("get_preferred_parametric", "n")};
static const struct wl_message feedback_events[] = {M("preferred_changed", "u")};
INTERFACE(feedback_interface, "wp_color_management_surface_feedback_v1", feedback_requests, feedback_events);
enum { FEEDBACK_GET_PARAMETRIC = 2 };

static const struct wl_message params_requests[] = {
    M("create", "n"), M("set_tf_named", "u"), M("set_tf_power", "u"), M("set_primaries_named", "u"),
    M("set_primaries", "iiiiiiii"), M("set_luminances", "uuu"), M("set_mastering_display_primaries", "iiiiiiii"),
    M("set_mastering_luminance", "uu"), M("set_max_cll", "u"), M("set_max_fall", "u")};
static const struct wl_interface params_interface = {"wp_image_description_creator_params_v1", 1, COUNT(params_requests),
                                                     params_requests, 0, NULL};
enum { PARAMS_CREATE, PARAMS_TF = 1, PARAMS_PRIMARIES_NAMED = 3, PARAMS_PRIMARIES = 4, PARAMS_LUMINANCES = 5,
       PARAMS_MASTERING_LUMINANCE = 7, PARAMS_MAX_CLL = 8 };

static const struct wl_message description_requests[] = {M("destroy", ""), M("get_information", "n")};
static const struct wl_message description_events[] = {M("failed", "us"), M("ready", "u")};
INTERFACE(description_interface, "wp_image_description_v1", description_requests, description_events);
enum { DESCRIPTION_DESTROY, DESCRIPTION_GET_INFORMATION };

static const struct wl_message info_events[] = {
    M("done", ""), M("icc_file", "hu"), M("primaries", "iiiiiiii"), M("primaries_named", "u"), M("tf_power", "u"),
    M("tf_named", "u"), M("luminances", "uuu"), M("target_primaries", "iiiiiiii"), M("target_luminance", "uu"),
    M("target_max_cll", "u"), M("target_max_fall", "u")};
static const struct wl_interface info_interface = {"wp_image_description_info_v1", 1, 0, NULL, COUNT(info_events),
                                                   info_events};

enum { FEATURE_PARAMETRIC = 1, FEATURE_SET_PRIMARIES = 2, FEATURE_SET_LUMINANCES = 4, FEATURE_MASTERING = 5 };
enum { TF_GAMMA22 = 2, TF_PQ = 11, PRIMARIES_SRGB = 1, PRIMARIES_BT2020 = 6, INTENT_PERCEPTUAL = 0, DESTROY = 1 };

// --- what is known ---
static const char *const k_level[] = {"off", "Vivid colours", "Auto HDR", "Real glow"};
static struct {
  int level;           // in force
  int bits;            // the window's: 10, 16 (half floats) or 8
  int kind;            // how an HDR frame is encoded in it (RSP_HDR_PQ or RSP_HDR_GAMMA)
  int test;            // RS_HDR_TEST: the screen is not the desktop's word
  int vulkan;          // the window is the Vulkan renderer's
  int driver;          // the graphics driver tells the desktop of the window's colours, not this file (Vulkan's HDR10)
  char why_not[160];   // why there is no HDR
  rsp_hdr_screen desk, set;
  int32_t primaries[8];  // the screen's own, 0 not told
  rsl_hdr_out out;     // where the frame being made goes
  _Atomic int fullscreen;
  int hyprland;

  struct wl_display *display;
  struct wl_event_queue *queue;
  struct wl_proxy *registry, *manager, *surface, *feedback;
  uint32_t features, tfs, named;  // the manager's, a bit each
  int manager_done;

  struct wl_proxy *asked;         // the screen's description asked for, till its information has come
  int asked_ready, told;          // told: the information of it has come (in desk, primaries)
  struct {                        // and as it comes
    rsp_hdr_screen desk;
    float cll;
    int32_t primaries[8];
  } coming;

  struct wl_proxy *making;        // a description of ours, till the desktop says it is ready
  int made, refused;
  rsl_hdr_out making_out;         // and the frame that goes with it
  struct wl_proxy *made_desc;     // ready, to be set before the next swap
  int unset;                      // or the description is to go
  int tagged;                     // the surface has a description
} h;

static const char *hdr_env(const char *name) {
  const char *e = getenv(name);
  return e && *e ? e : NULL;
}

int rsl_hdr_asked(void) {
#ifdef __ANDROID__
  return RSL_HDR_OFF;  // (a Wayland desktop's; the PC's settings, which may ask for it, go to the phone the first time)
#endif
  static int level = -1;
  if (level >= 0) return level;
  const char *e = hdr_env("RS_HDR"), *colours = hdr_env("RS_METAL_COLORS");
  level = RSL_HDR_OFF;
  if (!e) level = colours && !strcmp(colours, "vivid") ? RSL_HDR_VIVID : RSL_HDR_OFF;
  else if (!strcmp(e, "vivid")) level = RSL_HDR_VIVID;
  else if (!strcmp(e, "auto")) level = RSL_HDR_AUTO;
  else if (!strcmp(e, "glow")) level = RSL_HDR_GLOW;
  else if (strcmp(e, "0") && strcmp(e, "off"))
    fprintf(stderr, "%s HDR: RS_HDR=%s is none of vivid, auto and glow: off\n", rsl_sdl_tag, e);
  return level;
}

int rsl_hdr_level(void) { return h.level == RSL_HDR_VIVID ? RSL_HDR_OFF : h.level; }
int rsl_hdr_on(void) { return h.level > RSL_HDR_VIVID; }
int rsl_hdr_bits(void) { return h.bits; }
rsp_hdr_screen rsl_hdr_desk(void) { return h.desk; }
void rsl_hdr_set(float white, float peak) { h.set.white = white, h.set.peak = peak; }
void rsl_hdr_fullscreen(int on) { atomic_store(&h.fullscreen, on); }

void rsl_hdr_prefer_wayland(void) {
  // (SDL goes through Xwayland by itself on a desktop without wp_fifo_v1)
  if (rsl_hdr_asked() && hdr_env("WAYLAND_DISPLAY") && !hdr_env("SDL_VIDEODRIVER") && !hdr_env("SDL_VIDEO_DRIVER"))
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "wayland,x11");
}

// A number of nits set by the player, 0 without one that can be used
static float nits(const char *name, float least, float most) {
  const char *e = hdr_env(name);
  if (!e) return 0;
  char *end;
  float v = strtof(e, &end);
  if (!*end && v >= least && v <= most) return v;
  fprintf(stderr, "%s HDR: %s=%s is not a number from %g to %g: not used\n", rsl_sdl_tag, name, e, least, most);
  return 0;
}

// --- the messages' events ---
static int has(uint32_t set, int bit) { return (int)(set >> bit & 1); }
static void bit(uint32_t *set, uint32_t n) {
  if (n < 32) *set |= 1u << n;
}

static void on_intent(void *d, void *m, uint32_t v) { (void)d, (void)m, (void)v; }
static void on_feature(void *d, void *m, uint32_t v) { (void)d, (void)m, bit(&h.features, v); }
static void on_tf(void *d, void *m, uint32_t v) { (void)d, (void)m, bit(&h.tfs, v); }
static void on_primaries(void *d, void *m, uint32_t v) { (void)d, (void)m, bit(&h.named, v); }
static void on_manager_done(void *d, void *m) { (void)d, (void)m, h.manager_done = 1; }
static void (*manager_listener[])(void) = {(void (*)(void))on_intent, (void (*)(void))on_feature, (void (*)(void))on_tf,
                                           (void (*)(void))on_primaries, (void (*)(void))on_manager_done};

static void on_global(void *d, struct wl_proxy *registry, uint32_t name, const char *interface, uint32_t version) {
  (void)d, (void)version;
  if (strcmp(interface, manager_interface.name) || h.manager) return;
  h.manager = p_wl_proxy_marshal_flags(registry, 0 /* bind */, &manager_interface, 1, 0, name, manager_interface.name, 1u,
                                       NULL);
  if (h.manager) p_wl_proxy_add_listener(h.manager, manager_listener, NULL);
}
static void on_global_remove(void *d, struct wl_proxy *registry, uint32_t name) { (void)d, (void)registry, (void)name; }
static void (*registry_listener[])(void) = {(void (*)(void))on_global, (void (*)(void))on_global_remove};

// The screen's description, what it says of it: its white (the luminances' third) and its peak (the brightest single
// thing it shows, else its range's end), its own colours, and whether it is in HDR: described with PQ, or in BT.2020
// (KWin's has a gamma, and is in BT.2020 with HDR on alone)
static void on_info_done(void *d, struct wl_proxy *info) {
  (void)d;
  p_wl_proxy_destroy(info);  // (the desktop has ended it)
  if (h.asked) p_wl_proxy_marshal_flags(h.asked, DESCRIPTION_DESTROY, NULL, 1, DESTROY);
  h.asked = NULL;
  if (!h.test) {
    h.desk = h.coming.desk;
    if (h.coming.cll > 0 && (h.desk.peak <= 0 || h.coming.cll < h.desk.peak)) h.desk.peak = h.coming.cll;
  }
  memcpy(h.primaries, h.coming.primaries, sizeof h.primaries);
  h.told = 1;
}
static void on_info_fd(void *d, void *i, int32_t fd, uint32_t size) {
  (void)d, (void)i, (void)size;
  close(fd);  // (none comes with a parametric description)
}
static void on_info_eight(void *d, void *i, int32_t a, int32_t b, int32_t c, int32_t e, int32_t f, int32_t g, int32_t j,
                          int32_t k) {
  (void)d, (void)i, (void)a, (void)b, (void)c, (void)e, (void)f, (void)g, (void)j, (void)k;
}
static void on_info_one(void *d, void *i, uint32_t v) { (void)d, (void)i, (void)v; }
static void on_info_primaries_named(void *d, void *i, uint32_t v) {
  (void)d, (void)i;
  h.coming.desk.hdr |= v == PRIMARIES_BT2020;
}
static void on_info_tf_named(void *d, void *i, uint32_t v) { (void)d, (void)i, h.coming.desk.hdr |= v == TF_PQ; }
static void on_info_luminances(void *d, void *i, uint32_t least, uint32_t most, uint32_t white) {
  (void)d, (void)i, (void)least;
  h.coming.desk.white = (float)white;
  if (h.coming.desk.peak <= 0) h.coming.desk.peak = (float)most;
}
static void on_info_target_primaries(void *d, void *i, int32_t a, int32_t b, int32_t c, int32_t e, int32_t f, int32_t g,
                                     int32_t j, int32_t k) {
  (void)d, (void)i;
  const int32_t p[8] = {a, b, c, e, f, g, j, k};
  memcpy(h.coming.primaries, p, sizeof p);
}
static void on_info_target(void *d, void *i, uint32_t least, uint32_t most) {
  (void)d, (void)i, (void)least;
  h.coming.desk.peak = (float)most;
}
static void on_info_cll(void *d, void *i, uint32_t v) { (void)d, (void)i, h.coming.cll = (float)v; }
static void (*info_listener[])(void) = {
    (void (*)(void))on_info_done, (void (*)(void))on_info_fd, (void (*)(void))on_info_eight,
    (void (*)(void))on_info_primaries_named, (void (*)(void))on_info_one, (void (*)(void))on_info_tf_named,
    (void (*)(void))on_info_luminances, (void (*)(void))on_info_target_primaries, (void (*)(void))on_info_target,
    (void (*)(void))on_info_cll, (void (*)(void))on_info_one};

static void on_asked_failed(void *d, struct wl_proxy *desc, uint32_t cause, const char *text) {
  (void)d, (void)cause;
  if (desc == h.asked) p_wl_proxy_marshal_flags(desc, DESCRIPTION_DESTROY, NULL, 1, DESTROY), h.asked = NULL;
  fprintf(stderr, "%s HDR: the desktop has no word on the screen: %s\n", rsl_sdl_tag, text ? text : "");
}
static void on_asked_ready(void *d, struct wl_proxy *desc, uint32_t id) {
  (void)d, (void)id;
  if (desc != h.asked) return;
  memset(&h.coming, 0, sizeof h.coming);
  struct wl_proxy *info = p_wl_proxy_marshal_flags(desc, DESCRIPTION_GET_INFORMATION, &info_interface, 1, 0, NULL);
  if (info) p_wl_proxy_add_listener(info, info_listener, NULL);
}
static void (*asked_listener[])(void) = {(void (*)(void))on_asked_failed, (void (*)(void))on_asked_ready};

static void ask_screen(void) {
  h.asked = p_wl_proxy_marshal_flags(h.feedback, FEEDBACK_GET_PARAMETRIC, &description_interface, 1, 0, NULL);
  if (h.asked) p_wl_proxy_add_listener(h.asked, asked_listener, NULL);
}
static int g_ask_again;  // it changed while it was being asked for
static void on_preferred_changed(void *d, void *f, uint32_t id) {
  (void)d, (void)f, (void)id;
  g_ask_again = 1;
}
static void (*feedback_listener[])(void) = {(void (*)(void))on_preferred_changed};

static void on_made_failed(void *d, struct wl_proxy *desc, uint32_t cause, const char *text) {
  (void)d;
  if (desc != h.making) return;
  p_wl_proxy_marshal_flags(desc, DESCRIPTION_DESTROY, NULL, 1, DESTROY);
  h.making = NULL, h.refused = 1;
  fprintf(stderr, "%s HDR: the desktop refuses the window's description (%u): %s\n", rsl_sdl_tag, cause, text ? text : "");
}
static void on_made_ready(void *d, struct wl_proxy *desc, uint32_t id) {
  (void)d, (void)id;
  if (desc == h.making) h.made = 1;
}
static void (*made_listener[])(void) = {(void (*)(void))on_made_failed, (void (*)(void))on_made_ready};

// --- the desktop's colour management, if it has any that will do ---
static int connect_desktop(int level) {
  static int connected;  // (a Vulkan window that couldn't be had has done it already)
  if (connected) return 1;
  const char *driver = SDL_GetCurrentVideoDriver();
  if (!driver || strcmp(driver, "wayland")) {
    snprintf(h.why_not, sizeof h.why_not, "the window goes through %s, which has no HDR: it needs a desktop on Wayland",
             driver && !strcmp(driver, "x11") ? "X11" : driver ? driver : "no display");
    return 0;
  }
  h.display = SDL_GetPointerProperty(SDL_GetGlobalProperties(), SDL_PROP_GLOBAL_VIDEO_WAYLAND_WL_DISPLAY_POINTER, NULL);
  if (!h.display || !wayland_calls() || !(h.queue = p_wl_display_create_queue(h.display))) {
    snprintf(h.why_not, sizeof h.why_not, "SDL's Wayland connection can't be used");
    return 0;
  }
  struct wl_proxy *display = p_wl_proxy_create_wrapper(h.display);
  if (display) {
    p_wl_proxy_set_queue(display, h.queue);
    h.registry = p_wl_proxy_marshal_flags(display, 1 /* get_registry */, p_registry_interface, 1, 0, NULL);
    p_wl_proxy_wrapper_destroy(display);
  }
  if (h.registry) {
    p_wl_proxy_add_listener(h.registry, registry_listener, NULL);
    p_wl_display_roundtrip_queue(h.display, h.queue);
    if (h.manager) p_wl_display_roundtrip_queue(h.display, h.queue);
  }
  if (!h.manager || !h.manager_done) {
    snprintf(h.why_not, sizeof h.why_not, "the desktop doesn't offer Wayland's colour management (color-management-v1)");
    return 0;
  }
  int pq = has(h.tfs, TF_PQ) && has(h.named, PRIMARIES_BT2020);
  int gamma = has(h.tfs, TF_GAMMA22) && (level == RSL_HDR_VIVID ? has(h.features, FEATURE_SET_PRIMARIES)
                                                                 : has(h.named, PRIMARIES_SRGB) &&
                                                                       has(h.features, FEATURE_SET_LUMINANCES));
  if (!has(h.features, FEATURE_PARAMETRIC) || (level == RSL_HDR_VIVID ? !gamma : !pq && !gamma)) {
    snprintf(h.why_not, sizeof h.why_not, "the desktop's colour management takes no %s",
             level == RSL_HDR_VIVID ? "screen's own colours" : "HDR picture");
    return 0;
  }
  return connected = 1;
}

// The level that can be had on this desktop
static void find_level(void) {
  int level = rsl_hdr_asked();
  const char *test = hdr_env("RS_HDR_TEST");
  if (test && level) {
    h.test = h.desk.hdr = sscanf(test, "%f,%f", &h.desk.white, &h.desk.peak) == 2;
    if (!h.test) fprintf(stderr, "%s HDR: RS_HDR_TEST=%s is not WHITE,PEAK: not used\n", rsl_sdl_tag, test);
  }
  if (level && !connect_desktop(level) && (!h.test || level == RSL_HDR_VIVID)) level = RSL_HDR_OFF;
  h.level = level;
  h.driver = 0;
}

// --- the window ---
static void hdr_attributes(int bits) {
  rsl_gl_attributes();
  if (!bits) return;
  // (no alpha: with 8 bits of it asked for, 10 of colour aren't to be had. No depth or stencil: the game's frame is a
  // framebuffer of its own, hdr.c)
  SDL_GL_SetAttribute(SDL_GL_RED_SIZE, bits);
  SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, bits);
  SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, bits);
  SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
}

static const char *format_name(int bits) {
  return bits == 16 ? "half floats" : bits == 10 ? "10 bits a colour" : "8 bits a colour";
}

SDL_Window *rsl_hdr_create_window(const char *title, int w, int hh, SDL_WindowFlags flags, SDL_GLContext *context) {
  *context = NULL;
  const char *only = hdr_env("RS_HDR_BITS");
  find_level();
  int level = h.level;
  SDL_Window *window = NULL;
  if (level > RSL_HDR_VIVID) {
    static const int formats[] = {10, 16, 8};
    // (EGL held loaded: SDL ends it with the last window, a format not to be had included, and MangoHud 0.8.4 crashes in
    // that end on Wayland)
    SDL_GL_LoadLibrary(NULL);
    for (int k = 0; k < 3 && !window; k++) {
      if (only && atoi(only) != formats[k]) continue;
      hdr_attributes(formats[k]);
      SDL_GL_SetAttribute(SDL_GL_FLOATBUFFERS, formats[k] == 16);
      if ((window = SDL_CreateWindow(title, w, hh, flags)) && (*context = SDL_GL_CreateContext(window))) {
        int red = 0;  // (what it has, whatever was asked for)
        SDL_GL_GetAttribute(SDL_GL_RED_SIZE, &red);
        h.bits = red >= 16 ? 16 : red == 10 ? 10 : 8;
        continue;
      }
      fprintf(stderr, "%s HDR: no window with %s: %s\n", rsl_sdl_tag, format_name(formats[k]), SDL_GetError());
      SDL_DestroyWindow(window);
      window = NULL;
    }
    SDL_GL_SetAttribute(SDL_GL_FLOATBUFFERS, 0);
    if (!window) {
      h.level = RSL_HDR_OFF;
      snprintf(h.why_not, sizeof h.why_not, "the graphics driver has no window for it");
    }
  }
  if (window) return window;
  hdr_attributes(0);
  return SDL_CreateWindow(title, w, hh, flags);
}

// --- where the frames go, and the description that says so ---
static int same_plan(const rsl_hdr_out *a, const rsl_hdr_out *b) {
  return a->kind == b->kind && a->plan.white == b->plan.white && a->plan.peak == b->plan.peak &&
         a->plan.pq_white == b->plan.pq_white && a->end == b->end;
}

// Where a frame goes on the screen as the desktop tells of it now
static rsl_hdr_out wanted(void) {
  rsl_hdr_out o;
  memset(&o, 0, sizeof o);
  o.plan = rsp_hdr_plan_for(&h.desk, &h.set);
  o.step = h.bits == 16 ? 0 : h.bits == 10 ? 1.0f / 1023 : 1.0f / 255;
  o.kind = o.plan.hdr ? h.kind : RSP_HDR_ORDINARY;
  // Hyprland turns a screen's HDR on once a full-screen window says that it is HDR (its cm_auto_hdr), and says of the
  // screen that it is an ordinary one till then: so there such a window is one, with nothing in it above white
  if (!o.plan.hdr && h.hyprland && h.kind == RSP_HDR_PQ && atomic_load(&h.fullscreen)) {
    o.kind = RSP_HDR_PQ;
    o.plan.peak = o.plan.white, o.plan.room = o.plan.top = 1;
    o.plan.pq_white = o.plan.pq_peak = RSP_HDR_PQ_WHITE;
  }
  o.plan.peak = roundf(o.plan.peak);  // (the protocol's whole numbers)
  o.end = roundf(fmaxf(o.plan.peak, h.desk.white));  // (not below the desktop's white: make_description)
  o.scale = o.kind == RSP_HDR_PQ ? o.plan.pq_white : o.plan.white / o.end;
  if (h.level == RSL_HDR_VIVID) o.kind = RSP_HDR_ORDINARY;
  return o;
}

static void u32(struct wl_proxy *p, uint32_t request, uint32_t v) { p_wl_proxy_marshal_flags(p, request, NULL, 1, 0, v); }

// A description of the frame O asked of the desktop. (Its luminances never end below its white, as they could with a
// peak set lower than the desktop's white: Mutter ends a program that says so.)
static void make_description(const rsl_hdr_out *o) {
  struct wl_proxy *p = p_wl_proxy_marshal_flags(h.manager, MANAGER_CREATE_PARAMS, &params_interface, 1, 0, NULL);
  if (!p) return;
  if (h.level == RSL_HDR_VIVID) {
    const int32_t *c = h.primaries;
    u32(p, PARAMS_TF, TF_GAMMA22);
    p_wl_proxy_marshal_flags(p, PARAMS_PRIMARIES, NULL, 1, 0, c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]);
  } else if (o->kind == RSP_HDR_PQ) {
    // The brightest there is in it, where the desktop takes that: without it a desktop takes PQ's 10,000 nits for the
    // picture's, and darkens all of it to make room for them. Hyprland alone reads it from the luminances, where the
    // protocol has the others take PQ's whatever is said.
    uint32_t peak = (uint32_t)lroundf(o->plan.pq_peak), white = (uint32_t)RSP_HDR_PQ_WHITE;
    u32(p, PARAMS_TF, TF_PQ);
    u32(p, PARAMS_PRIMARIES_NAMED, PRIMARIES_BT2020);
    if (has(h.features, FEATURE_SET_LUMINANCES))
      p_wl_proxy_marshal_flags(p, PARAMS_LUMINANCES, NULL, 1, 0, 50u, peak > white ? peak : white, white);
    if (has(h.features, FEATURE_MASTERING)) p_wl_proxy_marshal_flags(p, PARAMS_MASTERING_LUMINANCE, NULL, 1, 0, 50u, peak);
    u32(p, PARAMS_MAX_CLL, peak);
  } else {
    float white = h.desk.white > 0 ? h.desk.white : RSP_HDR_PQ_WHITE;
    u32(p, PARAMS_TF, TF_GAMMA22);
    u32(p, PARAMS_PRIMARIES_NAMED, PRIMARIES_SRGB);
    p_wl_proxy_marshal_flags(p, PARAMS_LUMINANCES, NULL, 1, 0, 0u, (uint32_t)o->end, (uint32_t)lroundf(white));
  }
  h.made = 0;
  h.making_out = *o;
  h.making = p_wl_proxy_marshal_flags(p, PARAMS_CREATE, &description_interface, 1, DESTROY, NULL);
  if (h.making) p_wl_proxy_add_listener(h.making, made_listener, NULL);
}

static void drop(struct wl_proxy **desc) {
  if (*desc) p_wl_proxy_marshal_flags(*desc, DESCRIPTION_DESTROY, NULL, 1, DESTROY);
  *desc = NULL;
}

static int primaries_told(void) { return h.primaries[0] || h.primaries[1]; }

static void say_plan(const char *before) {
  const rsp_hdr_plan *p = &h.out.plan;
  if (h.refused)
    fprintf(stderr, "%s HDR: %sthe ordinary picture\n", rsl_sdl_tag, before);
  else if (h.out.kind == RSP_HDR_ORDINARY)
    fprintf(stderr, "%s HDR: %sthe screen shows no more than white (%.0f nits, white at %.0f): the ordinary picture%s\n",
            rsl_sdl_tag, before, h.desk.peak, h.desk.white,
            h.desk.hdr ? ". It is in HDR: a lower white (RS_HDR_WHITE) leaves room above it" : "");
  else
    fprintf(stderr, "%s HDR: %swhite at %.0f nits, the brightest %.0f (%.1f times white): lights above white are on\n",
            rsl_sdl_tag, before, p->white, p->peak, p->room);
}

// The next step towards where the frames should go: 1 once OUT is it
static int settle(void) {
  if (g_ask_again && !h.asked && h.feedback) g_ask_again = 0, ask_screen();
  if (h.level == RSL_HDR_VIVID) {
    static int32_t described[8];
    if (h.making && h.made) {
      drop(&h.made_desc);
      h.made_desc = h.making, h.making = NULL;
    }
    if (!h.making && !h.refused && primaries_told() && memcmp(described, h.primaries, sizeof described)) {
      rsl_hdr_out o = wanted();
      memcpy(described, h.primaries, sizeof described);
      make_description(&o);
    }
    return !h.making;
  }
  rsl_hdr_out o = wanted();
  if (h.refused) o.kind = RSP_HDR_ORDINARY;
  if (h.making && h.made) {
    drop(&h.made_desc);
    h.made_desc = h.making, h.making = NULL, h.unset = 0;
    h.out = h.making_out;
  }
  if (h.making) return 0;
  if (same_plan(&o, &h.out)) return 1;
  if (o.kind == RSP_HDR_ORDINARY || !h.surface) {  // (no surface: RS_HDR_TEST without a desktop)
    drop(&h.made_desc);
    h.unset = h.surface != NULL && o.kind == RSP_HDR_ORDINARY;
    h.out = o;
    return 1;
  }
  make_description(&o);
  return 0;
}

// What the desktop offers, in words, for the log
static void offered(char *text, size_t n) {
  if (!h.manager) {
    snprintf(text, n, "RS_HDR_TEST, in place of the desktop's word");
    return;
  }
  snprintf(text, n, "color-management-v1 with%s%s%s%s%s%s%s", has(h.tfs, TF_PQ) ? " PQ" : "",
           has(h.named, PRIMARIES_BT2020) ? " BT.2020" : "", has(h.tfs, TF_GAMMA22) ? " gamma-2.2" : "",
           has(h.features, FEATURE_SET_LUMINANCES) ? " luminances" : "",
           has(h.features, FEATURE_MASTERING) ? " mastering-luminance" : "",
           has(h.features, FEATURE_SET_PRIMARIES) ? " primaries" : "", h.test ? " (its word on the screen: RS_HDR_TEST's)" : "");
}

static void hud_colours(void);

void rsl_hdr_start(SDL_Window *window) {
  int asked = rsl_hdr_asked();
  if (!asked) return;
  if (!h.level) {
    fprintf(stderr, "%s HDR (%s, RS_HDR): not to be had: %s. The picture is the ordinary one\n", rsl_sdl_tag,
            k_level[asked], h.why_not);
    return;
  }
  h.set.white = nits("RS_HDR_WHITE", 50, 1000);
  h.set.peak = nits("RS_HDR_PEAK", 100, 10000);
  h.hyprland = hdr_env("HYPRLAND_INSTANCE_SIGNATURE") != NULL;
  // (8 bits have finer steps with a gamma up to the peak than with PQ. Hyprland offers such a range and takes no notice
  // of it: the window would be an ordinary one, and dark.)
  int range = !h.manager || (has(h.features, FEATURE_SET_LUMINANCES) && !h.hyprland);
  h.kind = h.driver ? RSP_HDR_PQ : h.bits == 8 && range ? RSP_HDR_GAMMA : RSP_HDR_PQ;
  if (h.manager && h.kind == RSP_HDR_PQ && !(has(h.tfs, TF_PQ) && has(h.named, PRIMARIES_BT2020))) h.kind = RSP_HDR_GAMMA;
  struct wl_proxy *wl_surface =
      h.manager ? SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, NULL)
                : NULL;
  h.out.plan = rsp_hdr_plan_for(&h.desk, &h.set);  // (till the desktop has spoken: the ordinary picture)
  h.out.kind = RSP_HDR_ORDINARY;
  h.out.step = wanted().step;
  if (wl_surface) {
    h.feedback = p_wl_proxy_marshal_flags(h.manager, MANAGER_GET_FEEDBACK, &feedback_interface, 1, 0, NULL, wl_surface);
    if (!h.driver)  // (else it has one of the driver's, and a second ends the program)
      h.surface = p_wl_proxy_marshal_flags(h.manager, MANAGER_GET_SURFACE, &surface_interface, 1, 0, NULL, wl_surface);
    if (h.feedback) p_wl_proxy_add_listener(h.feedback, feedback_listener, NULL), ask_screen();
    for (int k = 0; k < 10 && !h.told; k++)
      if (p_wl_display_roundtrip_queue(h.display, h.queue) < 0) break;
  }
  for (int k = 0; k < 10 && !settle(); k++)
    if (!h.display || p_wl_display_roundtrip_queue(h.display, h.queue) < 0) break;

  char offer[256], text[64];
  offered(offer, sizeof offer);
  if (h.level == RSL_HDR_VIVID) {
    const int32_t *c = h.primaries;
    int srgb = abs(c[0] - 640000) < 15000 && abs(c[3] - 600000) < 15000 && abs(c[5] - 60000) < 15000;
    if (primaries_told()) snprintf(text, sizeof text, "red %.3f, green %.3f", c[0] / 1e6, c[3] / 1e6);
    fprintf(stderr, "%s HDR (Vivid colours, RS_HDR=vivid): %s. The desktop: %s\n", rsl_sdl_tag,
            !primaries_told() ? "the desktop doesn't say what the screen's own colours are: the picture is the ordinary one"
            : srgb ? "the screen's own colours are the ordinary ones as the desktop has it, so the picture looks as without it"
                   : "the picture in the screen's own colours",
            offer);
    if (primaries_told() && !srgb) fprintf(stderr, "%s HDR: the screen's colours: %s\n", rsl_sdl_tag, text);
    return;
  }
  fprintf(stderr, "%s HDR (%s, RS_HDR=%s): the window has %s, %s. The desktop: %s; its white at %.0f nits, its brightest ",
          rsl_sdl_tag, k_level[h.level], h.level == RSL_HDR_AUTO ? "auto" : "glow",
          format_name(h.bits),
          h.driver ? "the Vulkan driver's HDR10" : h.kind == RSP_HDR_PQ ? "BT.2020 PQ" : "gamma 2.2 up to the brightest",
          offer, h.desk.white);
  if (rsp_hdr_peak_known(&h.desk)) fprintf(stderr, "%.0f\n", h.desk.peak);
  else fprintf(stderr, "not told\n");
  say_plan("");
  if (!h.vulkan) hud_colours();
}

const rsl_hdr_out *rsl_hdr_next(void) {
  if (h.queue) p_wl_display_dispatch_queue_pending(h.display, h.queue);
  rsl_hdr_out was = h.out;
  settle();
  if (h.level > RSL_HDR_VIVID && !same_plan(&was, &h.out)) say_plan(h.refused ? "" : "from now on ");
  return &h.out;
}

const char *rsl_hdr_values(char *text, size_t n) {
  const rsp_hdr_plan *p = &h.out.plan;
  snprintf(text, n, "hdr %s white %.3f peak %.3f signal-white %.3f signal-peak %.3f end %.3f",
           h.out.kind == RSP_HDR_PQ ? "pq" : h.out.kind == RSP_HDR_GAMMA ? "gamma" : "ordinary", p->white, p->peak, p->pq_white,
           p->pq_peak, h.out.end);
  return text;
}

// What the desktop has to be told with the next frame: a description, or that there is none any more
static char g_no_description;
static void *take_change(void) {
  void *change = !h.surface ? NULL : h.made_desc ? (void *)h.made_desc : h.unset ? &g_no_description : NULL;
  if (change) h.made_desc = NULL;
  h.unset = 0;
  return change;
}

// (with the Vulkan renderer on its own thread: the desktop takes it in with the next picture)
static void tell(void *change) {
  if (change == &g_no_description) {
    if (h.tagged) p_wl_proxy_marshal_flags(h.surface, SURFACE_UNSET, NULL, 1, 0);
    h.tagged = 0;
  } else if (change) {
    struct wl_proxy *desc = change;
    p_wl_proxy_marshal_flags(h.surface, SURFACE_SET, NULL, 1, 0, desc, (uint32_t)INTENT_PERCEPTUAL);
    drop(&desc);
    h.tagged = 1;
  }
}

void rsl_hdr_before_swap(void) {
  if (!h.surface) return;
  if (h.level == RSL_HDR_VIVID) rsl_hdr_next();  // (its frames have no pass of HDR's)
  tell(take_change());
}

// --- a desktop without a queue for frames ---
static void on_fifo(void *found, struct wl_proxy *registry, uint32_t name, const char *interface, uint32_t version) {
  (void)registry, (void)name, (void)version;
  if (!strcmp(interface, "wp_fifo_manager_v1")) *(int *)found = 1;
}
static void (*fifo_listener[])(void) = {(void (*)(void))on_fifo, (void (*)(void))on_global_remove};

int rsl_wayland_holds(void) {
  static int holds = -1;
  if (holds >= 0) return holds;
  const char *driver = SDL_GetCurrentVideoDriver();
  if (!driver || strcmp(driver, "wayland")) return holds = 0;
  int found = 0;
  struct wl_display *connection =
      SDL_GetPointerProperty(SDL_GetGlobalProperties(), SDL_PROP_GLOBAL_VIDEO_WAYLAND_WL_DISPLAY_POINTER, NULL);
  struct wl_event_queue *queue = connection && wayland_calls() ? p_wl_display_create_queue(connection) : NULL;
  struct wl_proxy *display = queue ? p_wl_proxy_create_wrapper(connection) : NULL, *registry = NULL;
  if (display) {
    p_wl_proxy_set_queue(display, queue);
    registry = p_wl_proxy_marshal_flags(display, 1 /* get_registry */, p_registry_interface, 1, 0, NULL);
    p_wl_proxy_wrapper_destroy(display);
  }
  if (registry) {
    p_wl_proxy_add_listener(registry, fifo_listener, &found);
    p_wl_display_roundtrip_queue(connection, queue);
    p_wl_proxy_destroy(registry);
  }
  if (queue) p_wl_event_queue_destroy(queue);
  return holds = !found;
}

// --- the Vulkan renderer's window (rs_gfx.h: rs_gfx_window) ---
static void vk_way(void *user, int way, int bits) {
  (void)user;
  if (way == RS_GFX_HDR_NO) {
    h.level = RSL_HDR_OFF;
    snprintf(h.why_not, sizeof h.why_not, "the graphics driver's Vulkan has no window for it");
  }
  h.driver = way == RS_GFX_HDR_DRIVER, h.bits = bits;
}

static int g_vk_begun;
static void vk_next(void *user, rs_gfx_hdr *next) {
  (void)user;
  if (!g_vk_begun) return;  // (the window's first context is being made: rsl_hdr_start comes after it)
  const rsl_hdr_out *o = rsl_hdr_next();
  *next = (rs_gfx_hdr){o->kind, o->plan.room, o->scale, o->plan.top, o->plan.pq_white, o->plan.pq_peak, take_change()};
}
static void vk_change(void *user, void *change) { (void)user, tell(change); }

void rsl_hdr_vk_window(rs_gfx_window *win) {
  static const int levels[] = {RS_GFX_HDR_OFF, RS_GFX_HDR_VIVID, RS_GFX_HDR_AUTO, RS_GFX_HDR_GLOW};
  const char *only = hdr_env("RS_HDR_BITS");
  find_level();
  win->hdr = levels[h.level];
  win->hdr_bits = only ? atoi(only) : 0;
  win->hdr_alone = !h.manager;
  win->hdr_way = vk_way, win->hdr_next = vk_next, win->hdr_change = vk_change;
}

static void vk_start_main(void *window) { rsl_hdr_start(window); }
void rsl_hdr_vk_start(SDL_Window *window) {
  h.vulkan = 1;
  SDL_RunOnMainThread(vk_start_main, window, true);
  g_vk_begun = 1;
}

// --- MangoHud ---
// The performance overlay (RS_METAL_HUD=1: rs_install.py's start puts MangoHud around the game) draws into the window in
// the swap, after everything here, with its colours as they are for an ordinary window: its white would be PQ's end,
// 10,000 nits. So its colours are given to it as this window's values, before its first frame, when it reads them, and
// only then. So on a screen that is an ordinary one so far they are an HDR window's too: HDR may be turned on while the
// game runs, as Hyprland does it for the game's full screen, and those are grey in an ordinary window where the others
// are blinding in HDR. A MANGOHUD_CONFIG of the player's own is left as it is.
static void hud_colours(void) {
  if (!hdr_env("MANGOHUD")) return;
  const char *config = hdr_env("MANGOHUD_CONFIG");
  if (config && strcmp(config, "read_cfg,gpu_stats=0")) {  // (rs_install.py's hud_settings)
    fprintf(stderr, "%s HDR: MANGOHUD_CONFIG is set, so MangoHud's colours are its own: they show far too bright in an HDR "
            "window\n", rsl_sdl_tag);
    return;
  }
  // MangoHud's own colours, as its documentation lists them
  static const struct {
    const char *name;
    uint32_t rgb[3];
    int n;
  } colours[] = {{"text_color", {0xffffff}, 1}, {"gpu_color", {0x2e9762}, 1}, {"cpu_color", {0x2e97cb}, 1},
                 {"vram_color", {0xad64c1}, 1}, {"ram_color", {0xc26693}, 1}, {"engine_color", {0xeb5b5b}, 1},
                 {"io_color", {0xa491d3}, 1}, {"frametime_color", {0x00ff00}, 1}, {"background_color", {0x020202}, 1},
                 {"media_player_color", {0xffffff}, 1}, {"wine_color", {0xeb5b5b}, 1}, {"battery_color", {0xff9078}, 1},
                 {"network_color", {0xe07b85}, 1}, {"gpu_load_color", {0x39f900, 0xfdfd09, 0xb22222}, 3},
                 {"cpu_load_color", {0x39f900, 0xfdfd09, 0xb22222}, 3}, {"fps_color", {0xb22222, 0xfdfd09, 0x39f900}, 3}};
  // (with nothing known of the HDR screen that may come: the desktop's white, and a peak as most have it)
  int now = h.out.kind != RSP_HDR_ORDINARY;
  float scale = now ? h.out.scale : h.kind == RSP_HDR_PQ ? RSP_HDR_PQ_WHITE : RSP_HDR_PQ_WHITE / RSP_HDR_PEAK_UNKNOWN;
  char text[1400];
  int o = snprintf(text, sizeof text, "%s", config ? config : "read_cfg");
  for (int k = 0; k < COUNT(colours); k++)
    for (int c = 0; c < colours[k].n; c++) {
      float l[3], v[3];
      for (int i = 0; i < 3; i++) l[i] = powf((float)(colours[k].rgb[c] >> (16 - 8 * i) & 255) / 255, 2.2f);
      if (h.kind == RSP_HDR_PQ) {
        v[0] = rsp_pq_encode((0.627404f * l[0] + 0.329283f * l[1] + 0.043313f * l[2]) * scale);
        v[1] = rsp_pq_encode((0.069097f * l[0] + 0.919540f * l[1] + 0.011362f * l[2]) * scale);
        v[2] = rsp_pq_encode((0.016391f * l[0] + 0.088013f * l[1] + 0.895595f * l[2]) * scale);
      } else {
        for (int i = 0; i < 3; i++) v[i] = powf(l[i] * scale, 1 / 2.2f);
      }
      if (c) o += snprintf(text + o, sizeof text - (size_t)o, "+");
      else o += snprintf(text + o, sizeof text - (size_t)o, ",%s=", colours[k].name);
      o += snprintf(text + o, sizeof text - (size_t)o, "%02lx%02lx%02lx", lroundf(v[0] * 255), lroundf(v[1] * 255),
                    lroundf(v[2] * 255));
    }
  setenv("MANGOHUD_CONFIG", text, 1);
  fprintf(stderr, "%s HDR: MangoHud's colours given to it as this window's (MANGOHUD_CONFIG)%s\n", rsl_sdl_tag,
          now ? "" : ", for when the screen turns HDR: greyer till then");
}
