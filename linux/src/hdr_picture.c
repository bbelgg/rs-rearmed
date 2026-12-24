// The HDR test picture (rs-rearmed --hdr-test; the installed command's `hdr-test`): to set the game's two brightnesses,
// ordinary white and the peak, on the screen the game is played on, and to see what that screen makes of an HDR window.
// It goes through the game's own window and last pass (hdr_window.c, hdr.c), so what it shows is what the game gets.
//
//   - ordinary white beside the peak
//   - steps of nits, each with its number a little darker than the step: where the screen shows no more light, the
//     numbers can't be told from their steps
//   - ramps, in which a step between two values would show as a stripe
//   - a stage lamp as an ordinary picture has it, cut off at white, and as HDR has it
//
// Left and Right set white, Up and Down the peak, D gives both back to the desktop's own word, F or F11 full screen;
// Enter saves them, Escape leaves without.
#include <SDL3/SDL.h>
#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gl_pass.h"
#include "hdr.h"
#include "rsl.h"
#include "rsl_sdl.h"

// --- letters of 5 x 7 dots, a row a byte, the left dot 16 ---
static const struct {
  char c;
  unsigned char row[7];
} k_font[] = {
    {'0', {14, 17, 19, 21, 25, 17, 14}}, {'1', {4, 12, 4, 4, 4, 4, 14}},      {'2', {14, 17, 1, 2, 4, 8, 31}},
    {'3', {31, 2, 4, 2, 1, 17, 14}},     {'4', {2, 6, 10, 18, 31, 2, 2}},     {'5', {31, 16, 30, 1, 1, 17, 14}},
    {'6', {6, 8, 16, 30, 17, 17, 14}},   {'7', {31, 1, 2, 4, 8, 8, 8}},       {'8', {14, 17, 17, 14, 17, 17, 14}},
    {'9', {14, 17, 17, 15, 1, 2, 12}},   {'A', {14, 17, 17, 31, 17, 17, 17}}, {'B', {30, 17, 17, 30, 17, 17, 30}},
    {'C', {14, 17, 16, 16, 16, 17, 14}}, {'D', {28, 18, 17, 17, 17, 18, 28}}, {'E', {31, 16, 16, 30, 16, 16, 31}},
    {'F', {31, 16, 16, 30, 16, 16, 16}}, {'G', {14, 17, 16, 23, 17, 17, 15}}, {'H', {17, 17, 17, 31, 17, 17, 17}},
    {'I', {14, 4, 4, 4, 4, 4, 14}},      {'J', {7, 2, 2, 2, 2, 18, 12}},      {'K', {17, 18, 20, 24, 20, 18, 17}},
    {'L', {16, 16, 16, 16, 16, 16, 31}}, {'M', {17, 27, 21, 21, 17, 17, 17}}, {'N', {17, 17, 25, 21, 19, 17, 17}},
    {'O', {14, 17, 17, 17, 17, 17, 14}}, {'P', {30, 17, 17, 30, 16, 16, 16}}, {'Q', {14, 17, 17, 17, 21, 18, 13}},
    {'R', {30, 17, 17, 30, 20, 18, 17}}, {'S', {15, 16, 16, 14, 1, 1, 30}},   {'T', {31, 4, 4, 4, 4, 4, 4}},
    {'U', {17, 17, 17, 17, 17, 17, 14}}, {'V', {17, 17, 17, 17, 17, 10, 4}},  {'W', {17, 17, 17, 21, 21, 21, 10}},
    {'X', {17, 17, 10, 4, 10, 17, 17}},  {'Y', {17, 17, 17, 10, 4, 4, 4}},    {'Z', {31, 1, 2, 4, 8, 16, 31}},
    {'.', {0, 0, 0, 0, 0, 12, 12}},      {',', {0, 0, 0, 0, 12, 4, 8}},       {':', {0, 12, 12, 0, 12, 12, 0}},
    {'-', {0, 0, 0, 31, 0, 0, 0}},       {'\'', {12, 4, 8, 0, 0, 0, 0}},      {'/', {1, 1, 2, 4, 8, 16, 16}},
};

// --- the picture, in a drawing of 1920 x 1080 fitted to the window; its values the game's (1: ordinary white) ---
static float *g_px;
static int g_w, g_h;
static float g_k, g_left, g_top;  // the drawing's pixel in the window's, and its corner
static const rsp_hdr_plan *g_plan;

// The game's value that the last pass makes NITS of
static float value(float nits) {
  float over = nits / g_plan->white, room = g_plan->room - 1;
  if (over > 1) {
    float share = room > 0 ? (over - 1) / room : 1;  // (the end's curve, backwards; its end is never reached)
    over = room > 0 ? 1 - room * logf(1 - (share < 0.9995f ? share : 0.9995f)) : 1;
  }
  return powf(over > 0 ? over : 0, 1 / 2.2f);
}

static void box(float x, float y, float w, float h, const float rgb[3]) {
  int x0 = (int)(g_left + x * g_k), x1 = (int)(g_left + (x + w) * g_k), y0 = (int)(g_top + y * g_k),
      y1 = (int)(g_top + (y + h) * g_k);
  for (int j = y0 < 0 ? 0 : y0; j < y1 && j < g_h; j++)
    for (int i = x0 < 0 ? 0 : x0; i < x1 && i < g_w; i++) memcpy(g_px + ((size_t)j * (size_t)g_w + (size_t)i) * 3, rgb, 12);
}

static void grey(float x, float y, float w, float h, float nits) {
  float v = value(nits);
  box(x, y, w, h, (float[3]){v, v, v});
}

static float width_of(const char *s, float dot) { return (float)strlen(s) * 6 * dot; }

static void text(float x, float y, float dot, float nits, const char *format, ...) __attribute__((format(printf, 5, 6)));
static void text(float x, float y, float dot, float nits, const char *format, ...) {
  char s[200];
  va_list a;
  va_start(a, format);
  vsnprintf(s, sizeof s, format, a);
  va_end(a);
  for (const char *p = s; *p; p++, x += 6 * dot)
    for (size_t k = 0; k < sizeof k_font / sizeof *k_font; k++)
      if (k_font[k].c == toupper((unsigned char)*p))
        for (int row = 0; row < 7; row++)
          for (int c = 0; c < 5; c++)
            if (k_font[k].row[row] >> (4 - c) & 1) grey(x + (float)c * dot, y + (float)row * dot, dot, dot, nits);
}

// A row of pixels that goes from FROM to TO nits, in the colour RGB
static void ramp(float x, float y, float w, float h, float from, float to, const float rgb[3]) {
  int n = (int)(w * g_k);
  for (int i = 0; i < n; i++) {
    float v = value(from + (to - from) * powf((float)i / (float)(n - 1), 2.2f));
    box(x + (float)i / g_k, y, 1.5f / g_k, h, (float[3]){v * rgb[0], v * rgb[1], v * rgb[2]});
  }
}

// A lamp and its glow, as the game's additive ones are: its values up to 2.4, cut off at MOST
static void lamp(float cx, float cy, float most, const float rgb[3]) {
  for (float y = cy - 105; y < cy + 105; y += 1 / g_k)
    for (float x = cx - 160; x < cx + 160; x += 1 / g_k) {
      float d2 = ((x - cx) * (x - cx) + (y - cy) * (y - cy)) / (60 * 60);
      float v = 2.2f * expf(-6 * d2) + 0.5f * expf(-d2);
      float c[3];
      for (int k = 0; k < 3; k++) c[k] = rsp_clamp(v * rgb[k], 0, most);
      box(x, y, 1.01f / g_k, 1.01f / g_k, c);
    }
}

static void draw(const rsl_hdr_out *out) {
  const rsp_hdr_plan *p = &out->plan;
  rsp_hdr_screen desk = rsl_hdr_desk();
  g_plan = p;
  float white = p->white, dim = white * 0.25f, faint = white * 0.02f;
  g_k = fminf((float)g_w / 1920, (float)g_h / 1080);
  g_left = ((float)g_w - 1920 * g_k) / 2, g_top = ((float)g_h - 1080 * g_k) / 2;
  for (size_t i = 0; i < (size_t)g_w * (size_t)g_h * 3; i++) g_px[i] = value(faint * 0.3f);
  text(60, 34, 5, white * 0.6f, "HDR test picture");
  char peak[32];
  if (rsp_hdr_peak_known(&desk)) snprintf(peak, sizeof peak, "%.0f", desk.peak);
  else snprintf(peak, sizeof peak, "not told");
  text(560, 34, 2.5f, dim, "The window: %s. The desktop says: white %.0f nits, peak %s",
       rsl_hdr_bits() == 16 ? "half floats" : rsl_hdr_bits() == 10 ? "10 bits" : "8 bits", desk.white, peak);
  text(560, 60, 2.5f, dim, "%s", out->kind != RSP_HDR_ORDINARY ? "HDR is on"
                                 : desk.hdr ? "HDR is on, but white is as bright as the screen gets: press left for a darker one"
                                            : "The screen is not in HDR now: turn HDR on in the desktop's display settings");
  // white beside the peak
  grey(60, 100, 880, 230, white);
  text(100, 128, 7, 0, "White: %.0f nits", white);
  text(100, 206, 3, 0, "Left and right keys. As the desktop shows");
  text(100, 236, 3, 0, "a white page, or darker in a dark room.");
  text(100, 266, 3, 0, "The game's text and menus are this bright.");
  grey(980, 100, 880, 230, p->peak);
  text(1020, 128, 7, 0, "Peak: %.0f nits", p->peak);
  text(1020, 206, 3, 0, "Up and down keys. About the last number");
  text(1020, 236, 3, 0, "you can read in the steps below.");
  text(1020, 266, 3, 0, "Nothing in the game is brighter than this.");
  // steps of nits
  text(60, 360, 3, white * 0.6f, "Steps of nits. Where you can't read the number any more, the screen shows no more light:");
  static const int steps[] = {50, 80, 100, 120, 150, 200, 250, 300, 400, 500, 600, 800, 1000, 1500};
  for (int k = 0; k < 14; k++) {
    float x = 60 + (float)k * 129, n = (float)steps[k];
    char s[8];
    snprintf(s, sizeof s, "%d", steps[k]);
    if (n <= p->peak * 1.001f) {
      grey(x, 396, 123, 150, n);
      text(x + (123 - width_of(s, 4.5f)) / 2, 452, 4.5f, n * 0.85f, "%s", s);
    } else {  // (past the peak set)
      text(x + (123 - width_of(s, 3)) / 2, 456, 3, faint * 2, "%s", s);
    }
  }
  // ramps
  text(60, 576, 3, white * 0.6f, "Smooth from end to end, with no stripes, and each colour the same colour all along:");
  static const float c[][3] = {{1, 1, 1}, {1, 1, 1}, {1, 0.28f, 0.2f}, {0.25f, 1, 0.35f}, {0.3f, 0.45f, 1}};
  ramp(60, 612, 895, 44, 0, white, c[0]);
  ramp(965, 612, 895, 44, white, p->peak, c[1]);
  for (int k = 2; k < 5; k++) ramp(60 + (float)(k - 2) * 605, 666, 590, 34, 0, p->peak, c[k]);
  // lamps
  text(60, 734, 3, white * 0.6f, "A stage lamp in an ordinary picture:");
  text(970, 734, 3, white * 0.6f, "And in HDR:");
  static const float lamps[][3] = {{1, 0.95f, 0.85f}, {0.45f, 0.6f, 1}, {1, 0.55f, 0.25f}};
  for (int k = 0; k < 3; k++) {
    lamp(220 + (float)k * 290, 870, 1, lamps[k]);
    lamp(1130 + (float)k * 290, 870, 64, lamps[k]);
  }
  text(60, 1010, 3, white, "Enter: save both for the games.   Escape: leave as it was.   D: the desktop's own.   F: full screen.");
}

static int written(const char *path, float white, float peak) {
  FILE *f = path ? fopen(path, "w") : NULL;
  if (path && !f) return 0;
  if (f) {  // (none of the player's own: an empty value, the desktop's)
    if (white > 0) fprintf(f, "RS_HDR_WHITE=%.0f\n", white);
    else fprintf(f, "RS_HDR_WHITE=\n");
    if (peak > 0) fprintf(f, "RS_HDR_PEAK=%.0f\n", peak);
    else fprintf(f, "RS_HDR_PEAK=\n");
    if (fclose(f)) return 0;
  }
  return 1;
}

// A key of the script SCRIPT ("20:right,40:return") that is due at FRAME (the unattended runs')
static SDL_Scancode scripted(const char *script, long frame) {
  static const struct {
    const char *name;
    SDL_Scancode sc;
  } keys[] = {{"left", SDL_SCANCODE_LEFT}, {"right", SDL_SCANCODE_RIGHT}, {"up", SDL_SCANCODE_UP}, {"down", SDL_SCANCODE_DOWN},
              {"return", SDL_SCANCODE_RETURN}, {"escape", SDL_SCANCODE_ESCAPE}, {"d", SDL_SCANCODE_D}, {"f", SDL_SCANCODE_F}};
  for (const char *p = script; p && *p; p += strcspn(p, ","), p += *p == ',') {
    long at = 0;
    char name[16] = "";
    if (sscanf(p, "%ld:%15[a-z]", &at, name) == 2 && at == frame)
      for (size_t k = 0; k < sizeof keys / sizeof *keys; k++)
        if (!strcmp(keys[k].name, name)) return keys[k].sc;
  }
  return SDL_SCANCODE_UNKNOWN;
}

int rsl_hdr_test_picture(const char *save, const rsl_shell_options *opt) {
  const char *level = getenv("RS_HDR");
  if (!level || (strcmp(level, "auto") && strcmp(level, "glow"))) setenv("RS_HDR", "auto", 1);
  SDL_SetHint(SDL_HINT_VIDEO_FORCE_EGL, "1");
  SDL_SetHint(SDL_HINT_APP_ID, "rs-rearmed");
  rsl_hdr_prefer_wayland();
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    fprintf(stderr, "[rs-rearmed] no display: %s\n", SDL_GetError());
    return 1;
  }
  int w = opt->width > 0 ? opt->width : 1280, h = opt->height > 0 ? opt->height : 720, full = opt->width <= 0;
  SDL_GLContext context = NULL;
  SDL_Window *window = rsl_hdr_create_window("HDR test picture (RS Re-ARMed)", w, h,
                                             SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &context);
  if (window && !context) context = SDL_GL_CreateContext(window);
  if (!context || !SDL_GL_MakeCurrent(window, context) || !rsl_gl_calls("HDR test picture")) {
    fprintf(stderr, "[rs-rearmed] no window with an OpenGL compatibility context: %s\n", SDL_GetError());
    return 1;
  }
  rsl_log_graphics();
  rsl_hdr_start(window);
  if (!rsl_hdr_on()) return 1;  // (its line above says why)
  if (full) SDL_SetWindowFullscreen(window, true), rsl_hdr_fullscreen(1);
  SDL_GL_SetSwapInterval(1);
  float white = 0, peak = 0;  // the player's, 0 the desktop's
  const char *e;
  if ((e = getenv("RS_HDR_WHITE")) && atof(e) >= 50) white = (float)atof(e);
  if ((e = getenv("RS_HDR_PEAK")) && atof(e) >= 100) peak = (float)atof(e);
  GLuint tex = 0;
  rsl_hdr_out drawn;
  memset(&drawn, 0, sizeof drawn);
  int done = 0, saved = 0;
  for (long frame = 1; !done; frame++) {
    SDL_Event ev;
    SDL_Scancode key = scripted(opt->keys, frame);
    if (key != SDL_SCANCODE_UNKNOWN) {
      memset(&ev, 0, sizeof ev);
      ev.type = SDL_EVENT_KEY_DOWN;
      ev.key.scancode = key;
      SDL_PushEvent(&ev);
    }
    while (SDL_PollEvent(&ev)) {
      const rsp_hdr_plan *p = &drawn.plan;
      rsp_hdr_screen desk = rsl_hdr_desk();
      int no_room = drawn.kind == RSP_HDR_ORDINARY && desk.hdr;  // (white is as bright as the screen gets)
      if (ev.type == SDL_EVENT_QUIT || ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) done = 1;
      if (ev.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || ev.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN)
        full = ev.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN, rsl_hdr_fullscreen(full);
      if (ev.type != SDL_EVENT_KEY_DOWN) continue;
      float step = p->peak < 395 ? 20 : p->peak < 1000 ? 50 : 100;
      switch (ev.key.scancode) {
        case SDL_SCANCODE_LEFT:
          white = fmaxf(50, no_room ? floorf(desk.peak / 1.1f / 10) * 10 : roundf(p->white / 10) * 10 - 10);
          break;
        case SDL_SCANCODE_RIGHT: white = fminf(1000, roundf(p->white / 10) * 10 + 10); break;
        case SDL_SCANCODE_DOWN: peak = fmaxf(100, roundf(p->peak / 10) * 10 - step); break;
        case SDL_SCANCODE_UP: peak = fminf(10000, roundf(p->peak / 10) * 10 + step); break;
        case SDL_SCANCODE_D: white = peak = 0; break;
        case SDL_SCANCODE_F:
        case SDL_SCANCODE_F11: SDL_SetWindowFullscreen(window, !full); break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER: saved = done = 1; break;
        case SDL_SCANCODE_ESCAPE: done = 1; break;
        default: break;
      }
    }
    rsl_hdr_set(white, peak);
    rsl_hdr_after_show();
    const rsl_hdr_out *out = rsl_hdr_next();
    SDL_GetWindowSizeInPixels(window, &w, &h);
    if (w <= 0 || h <= 0) continue;
    if (w != g_w || h != g_h || memcmp(&drawn, out, sizeof drawn)) {
      if (w != g_w || h != g_h) free(g_px), g_px = malloc((size_t)w * (size_t)h * 12);
      if (!g_px) return 1;
      g_w = w, g_h = h, drawn = *out;
      draw(out);
      for (int y = 0; y < h / 2; y++)  // OpenGL's rows start at the bottom
        for (int x = 0; x < w * 3; x++) {
          float *a = g_px + (size_t)y * (size_t)w * 3 + x, *b = g_px + (size_t)(h - 1 - y) * (size_t)w * 3 + x, t = *a;
          *a = *b, *b = t;
        }
      if (!tex) p_glGenTextures(1, &tex);
      p_glBindTexture(GL_TEXTURE_2D, tex);
      p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, 0x1907 /* GL_RGB */, GL_FLOAT, g_px);
    }
    const int r[4] = {0, 0, w, h};
    rsl_hdr_show(tex, w, h, r, w, h);
    if (opt->picture && (opt->frames <= 0 || frame == opt->frames)) rsl_save_picture(window, opt->picture);
    rsl_hdr_before_swap();
    SDL_GL_SwapWindow(window);
    if (opt->frames > 0 && frame >= opt->frames) done = 1;
  }
  const rsp_hdr_plan p = drawn.plan;
  if (saved && !written(save, white, peak)) {
    fprintf(stderr, "[rs-rearmed] HDR: %s could not be written\n", save);
    return 1;
  }
  printf("HDR: %s: white at %.0f nits%s, the peak at %.0f%s\n", saved ? "set" : "left as it was", p.white,
         white > 0 ? "" : " (the desktop's)", p.peak, peak > 0 ? "" : " (the desktop's)");
  return 0;  // (the window goes with the process, as the game's does)
}
