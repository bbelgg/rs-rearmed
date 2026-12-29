// A made-up picture taken from the game's framebuffer 0 to the window by either renderer, as the two programs do it, and
// saved: OpenGL's by the shell's own passes (src/upscale.c, src/picture_grade.c), Vulkan's by the renderer's
// (shims/opengl/src/vk/vk_present_pass.c). check_vulkan.sh compares the two.
//
//   vk_picture_test game W H OUT.ppm         the Mac game's window (src/shell.c): RS_METAL_SCALE, RS_METAL_UPSCALE,
//                                            RS_METAL_SHARPEN, and with GRADE=1 a mod's colour grade
//   vk_picture_test fit BW BH W H OUT.ppm    Learn & Play's (lp/lp_window.c): a BW x BH back buffer in a W x H window
//   vk_picture_test compare A.ppm B.ppm MOST SHARE
//                                            whether no channel is further apart than MOST, and at most SHARE percent of the
//                                            pixels by more than 1
//   vk_picture_test pace                     frames that begin evenly (src/vk_window.c: rsl_even_start), against a desktop and
//                                            a graphics card made up here, in a time of their own
//   vk_picture_test third                    a third frame under way and a fourth (rsl_frames_more), against a desktop made up here too
//   vk_picture_test desk HZ LEAST MOST       frames in the renderer's window for eight seconds, with the wait, on a screen of HZ
//                                            (vk_poor.c's, RS_POOR_DESK): between LEAST and MOST in the last two
//   vk_picture_test rate                     a screen that gets another refresh rate as the frames go on (rsl_vk_wait)
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lp_screen.h"
#include "rsl.h"
#include "rsl_sdl.h"
#include "rsl_vk.h"

static void *function(const char *name) { return dlsym(RTLD_DEFAULT, name); }

// Fine lines, slopes and colours that differ from pixel to pixel, drawn into framebuffer 0's W x H
static void picture(int w, int h) {
  static const char *vs = "#version 120\nattribute vec2 p;\nvarying vec2 v;\nvoid main() { v = p * 0.5 + 0.5; gl_Position = vec4(p, 0.0, 1.0); }\n",
                    *fs = "#version 120\nuniform sampler2D t;\nvarying vec2 v;\nvoid main() { gl_FragColor = texture2D(t, v); }\n";
  unsigned char *px = malloc((size_t)w * (size_t)h * 4), *q = px;
  unsigned seed = 1;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++, q += 4) {
      seed = seed * 1103515245u + 12345u;
      int line = x % 16 == 0 || y % 12 == 0 || (x + y) % 23 == 0, noise = x > w / 2 && y > h / 2, any = (int)(seed >> 8 & 0xffffff);
      q[0] = (unsigned char)(line ? 255 : noise ? any >> 8 : x * 255 / w);
      q[1] = (unsigned char)(line ? 240 : noise ? any >> 12 : y * 255 / h);
      q[2] = (unsigned char)(line ? 200 : noise ? any >> 16 : (x + y) * 255 / (w + h));
      q[3] = 255;
    }
  GLuint tex, vbo, s[2] = {glCreateShader(GL_VERTEX_SHADER), glCreateShader(GL_FRAGMENT_SHADER)}, p = glCreateProgram();
  glShaderSource(s[0], 1, &vs, NULL), glShaderSource(s[1], 1, &fs, NULL);
  for (int i = 0; i < 2; i++) glCompileShader(s[i]), glAttachShader(p, s[i]);
  glBindAttribLocation(p, 0, "p");
  glLinkProgram(p);
  glUseProgram(p);
  glActiveTexture(GL_TEXTURE0);
  glUniform1i(glGetUniformLocation(p, "t"), 0);
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  static const float corner[6] = {-1, -1, 3, -1, -1, 3};
  glGenBuffers(1, &vbo);
  glBindBuffer(GL_ARRAY_BUFFER, vbo);
  glBufferData(GL_ARRAY_BUFFER, sizeof corner, corner, GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(0, 0, w, h);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  free(px);
}

static void grade(void) {
  enum { N = 17 };
  static float cube[N * N * N * 4];
  float *q = cube;
  for (int b = 0; b < N; b++)
    for (int g = 0; g < N; g++)
      for (int r = 0; r < N; r++, q += 4) {
        float c[3] = {(float)r / (N - 1), (float)g / (N - 1), (float)b / (N - 1)};
        q[0] = powf(c[0], 0.8f) * 0.9f + 0.1f * c[1], q[1] = c[1] * 0.7f + 0.2f * c[2] + 0.05f, q[2] = c[2] * c[2], q[3] = 1;
      }
  rs_picture_grade(cube, N);
}

static SDL_Window *g_win;
static const char *g_out;
static int g_ww, g_wh;
static void show(void *user, unsigned tex, int w, int h) {  // (lp_window.c: lp_show's drawing)
  (void)user;
  int r[4];
  lp_letterbox(w, h, g_ww, g_wh, r);
  void (*bind)(GLenum, GLuint) = (void (*)(GLenum, GLuint))SDL_GL_GetProcAddress("glBindFramebuffer");
  void (*clear_color)(float, float, float, float) = (void (*)(float, float, float, float))SDL_GL_GetProcAddress("glClearColor");
  void (*clear)(GLbitfield) = (void (*)(GLbitfield))SDL_GL_GetProcAddress("glClear");
  bind(GL_FRAMEBUFFER, 0);
  clear_color(0, 0, 0, 1);
  clear(GL_COLOR_BUFFER_BIT);
  rsl_fit_run(tex, w, h, r, g_ww, g_wh);
  rsl_sharpen_run(g_ww, g_wh);
  rsl_picture_grade_run(g_ww, g_wh);
  rsl_save_picture(g_win, g_out);
}

static unsigned char *load(const char *path, int *w, int *h) {
  FILE *f = fopen(path, "rb");
  unsigned char *px = NULL;
  if (f && fscanf(f, "P6 %d %d 255", w, h) == 2 && fgetc(f) != EOF && *w > 0 && *h > 0) {
    size_t n = (size_t)*w * (size_t)*h * 3;
    px = malloc(n);
    if (px && fread(px, 1, n, f) != n) free(px), px = NULL;
  }
  if (f) fclose(f);
  return px;
}

static int compare(char **argv) {
  int w = 0, h = 0, w2 = 0, h2 = 0, most = 0;
  unsigned char *a = load(argv[2], &w, &h), *b = load(argv[3], &w2, &h2);
  if (!a || !b || w != w2 || h != h2) return printf("%dx%d and %dx%d\n", w, h, w2, h2), 1;
  size_t n = (size_t)w * (size_t)h, off = 0;
  for (size_t i = 0; i < n; i++) {
    int d = 0;
    for (int k = 0; k < 3; k++) d = abs(a[i * 3 + k] - b[i * 3 + k]) > d ? abs(a[i * 3 + k] - b[i * 3 + k]) : d;
    most = d > most ? d : most;
    off += d > 1;
  }
  double share = 100.0 * (double)off / (double)n;
  printf("%dx%d: at most %d of 255 apart, %.4f%% of the pixels by more than 1\n", w, h, most, share);
  return most > atoi(argv[4]) || share > atof(argv[5]);
}

// --- frames that begin evenly ---
// The card draws one frame after the other. Each is on the screen with the first refresh 3 ms after it is done and after the
// one before it, and the game begins a frame as the last but one is there, or when the rule says.
typedef struct {
  int64_t now, usual, card_free, shown[2], last_step;
  double fps, uneven;  // of a play: frames a second, and how much the time between two beginnings changes, in ms
} game;
static void play(game *g, int hz, double cpu, double gpu, int rule, double seconds) {
  const int64_t period = 1000000000 / hz, end = g->now + (int64_t)(seconds * 1e9);
  double steps = 0, time = 0;
  int n = 0;
  while (g->now < end) {
    int64_t c = (int64_t)(cpu * 1e6 * (1 + rand() % 100 / 1000.0)), k = (int64_t)(gpu * 1e6 * (1 + rand() % 100 / 1000.0));
    int64_t drawn = g->now + c, done = g->card_free = (drawn > g->card_free ? drawn : g->card_free) + k;
    int64_t at = (done + 3000000 + period - 1) / period * period;
    if (at <= g->shown[0]) at = g->shown[0] + period;
    int64_t next = g->shown[0] > drawn ? g->shown[0] : drawn;
    g->shown[1] = g->shown[0], g->shown[0] = at;
    if (rule) next = rsl_even_start(&g->usual, g->now, next, period);
    int64_t step = next - g->now;
    if (g->last_step) steps += fabs((double)(step - g->last_step)) / 1e6;
    g->last_step = step, g->now = next, time += (double)step / 1e9, n++;
  }
  g->fps = n / time, g->uneven = steps / n;
}
static int pace(void) {
  static const struct {
    int hz;
    double cpu, gpu;
  } slow[] = {{120, 5.5, 14.4}, {120, 5.8, 10.3}, {120, 6, 20}, {60, 8, 19}, {60, 8, 22}, {144, 4, 8}}, quick[] = {{120, 4, 5}, {60, 6, 9}, {60, 8, 14}};
  int failed = 0;
  for (size_t i = 0; i < sizeof slow / sizeof *slow; i++) {
    game a = {.now = 1000000000}, b = a;
    play(&a, slow[i].hz, slow[i].cpu, slow[i].gpu, 0, 30), play(&b, slow[i].hz, slow[i].cpu, slow[i].gpu, 1, 30);
    int ok = b.uneven < 5 && b.uneven < a.uneven / 2 && b.fps > a.fps * 0.97;
    failed += !ok;
    printf("%s %d Hz, a card that takes %.1f ms: a frame begins %.1f ms off the last one's step, %.1f without; %.1f frames a second, %.1f without\n",
           ok ? "ok  " : "FAIL", slow[i].hz, slow[i].gpu, b.uneven, a.uneven, b.fps, a.fps);
  }
  for (size_t i = 0; i < sizeof quick / sizeof *quick; i++) {  // where frames keep to the screen it does nothing
    game a = {.now = 1000000000}, b = a;
    srand(1), play(&a, quick[i].hz, quick[i].cpu, quick[i].gpu, 0, 10), srand(1), play(&b, quick[i].hz, quick[i].cpu, quick[i].gpu, 1, 10);
    int ok = a.now == b.now && b.fps > quick[i].hz * 0.995;
    // and it is over in half a second once a card that was slow is quick again
    play(&b, quick[i].hz, 6, 25, 1, 5), play(&b, quick[i].hz, quick[i].cpu, quick[i].gpu, 1, 0.5), play(&b, quick[i].hz, quick[i].cpu, quick[i].gpu, 1, 5);
    ok &= b.fps > quick[i].hz * 0.995;
    failed += !ok;
    printf("%s %d Hz, a card that takes %.1f ms: %.1f frames a second as without it, and after a slow stretch %.1f\n", ok ? "ok  " : "FAIL", quick[i].hz,
           quick[i].gpu, a.fps, b.fps);
  }
  printf("frames that begin evenly: %d failed\n", failed);
  return failed != 0;
}

// --- a third frame under way ---
// As above, with a desktop that shows a frame with the first refresh DESK ms after it is done. The game begins a frame as the
// last but one is on the screen, or, with a third under way, the one before that, and so on.
typedef struct {
  int64_t now, usual, card_free, shown[2 + RSL_MORE], begun[2 + RSL_MORE], after, seen_at;
  rsl_third_rule rule[RSL_MORE];
  int extra;
  double jitter;  // the desktop's time differs by so much from frame to frame, in ms
  double fps, delay;
  int changes;
} desk_game;
static void desk_play(desk_game *g, int hz, double cpu, double gpu, double desk, int ruled, double seconds) {
  const int64_t period = 1000000000 / hz, from = g->now, end = g->now + (int64_t)(seconds * 1e9);
  double delays = 0;
  int n = 0;
  g->changes = 0;
  while (g->now < end) {
    int64_t c = (int64_t)(cpu * 1e6 * (1 + rand() % 100 / 1000.0)), k = (int64_t)(gpu * 1e6 * (1 + rand() % 100 / 1000.0));
    int64_t drawn = g->now + c, was_free = g->card_free, done = g->card_free = (drawn > was_free ? drawn : was_free) + k;
    double late = g->jitter ? g->jitter * (rand() % 100) / 100 : 0;
    int64_t at = (done + (int64_t)((desk + late) * 1e6) + period - 1) / period * period;
    if (at <= g->shown[0]) at = g->shown[0] + period;
    for (int i = 1 + RSL_MORE; i; i--) g->shown[i] = g->shown[i - 1], g->begun[i] = g->begun[i - 1];
    g->shown[0] = at, g->begun[0] = g->now, delays += (double)(at - g->now) / 1e6, n++;
    int third = g->extra, behind = 1 + third;
    int64_t next = g->shown[behind] > drawn ? g->shown[behind] : drawn;
    if (third) {
      int64_t came = was_free > drawn ? was_free : drawn;
      next = rsl_card_start(&g->after, came, came - drawn, next > came ? next : came, period);
    }
    next = rsl_even_start(&g->usual, g->now, next, period);
    if (ruled) {
      int64_t came = g->shown[behind] > drawn ? g->shown[behind] : rsl_came_at(g->seen_at, drawn, period);
      int64_t delay = came > g->begun[behind] ? came - g->begun[behind] : 0;
      if (g->shown[behind] > drawn) g->seen_at = came;
      g->extra = rsl_frames_more(g->rule, next, period, delay);
      if (g->extra != third) g->usual = g->after = 0, g->changes++;
    }
    g->now = next;
  }
  g->fps = n / ((double)(g->now - from) / 1e9), g->delay = delays / n;
}
static int third(void) {
  static const struct {
    int hz;
    double cpu, gpu, desk;
    int more;  // whether a third helps: 1 to the screen's rate, 2 to nearly that
    const char *what;
  } t[] = {{120, 4, 4, 14, 1, "a desktop three refreshes behind"}, {144, 3, 3, 12, 1, "the same at 144 Hz"},
           {60, 8, 5, 25, 1, "a slow one at 60 Hz"},  {120, 4, 4, 3, 0, "a quick desktop"},
           {120, 5, 8.8, 5, 2, "a heavy picture on a quick desktop"}, {120, 6, 7, 5, 1, "a little less heavy"},
           {120, 4, 9.5, 3, 0, "a card just too slow"}, {120, 3, 9.1, 14, 2, "a card too slow and a desktop behind"},
           {60, 6, 25, 14, 0, "a slow card"}, {120, 14, 4, 14, 0, "a slow processor"},
           {240, 3, 2, 6, 1, "a desktop three refreshes behind at 240 Hz"}, {240, 3, 2, 10, 1, "four refreshes behind"},
           {240, 3, 2, 12, 1, "five refreshes behind"}, {240, 3, 2, 1, 0, "a quick one at 240 Hz"}};
  int failed = 0;
  for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
    desk_game a = {.now = 1000000000}, b = a;
    // (the fourth has its tries too; and a slow processor's frames differ enough by themselves for a look now and then)
    int most = t[i].hz > 150 || t[i].cpu * t[i].hz > 1000 ? 26 : 16;
    srand((unsigned)i + 1);  // (each by itself: another row before it changes nothing)
    desk_play(&a, t[i].hz, t[i].cpu, t[i].gpu, t[i].desk, 0, 600), desk_play(&b, t[i].hz, t[i].cpu, t[i].gpu, t[i].desk, 1, 600);
    int ok = b.delay < a.delay + 250.0 / t[i].hz &&
             (t[i].more == 1 ? b.fps > t[i].hz * 0.97 && a.fps < t[i].hz * 0.8 && b.changes < most :
              t[i].more ? b.fps > a.fps * 1.15 && b.changes < most : b.fps > a.fps * 0.99 && b.changes < most);
    failed += !ok;
    printf("%s %d Hz, %s: %.1f frames a second, each there after %.1f ms; %.1f and %.1f without the rule; %d changes\n", ok ? "ok  " : "FAIL",
           t[i].hz, t[i].what, b.fps, b.delay, a.fps, a.delay, b.changes);
  }
  // the desktop gets quick: two are under way again, ten minutes on at the latest, and no frame is later than with two all along
  desk_game g = {.now = 1000000000}, two = g;
  desk_play(&g, 120, 4, 4, 14, 1, 300);
  int had = g.extra;
  desk_play(&g, 120, 4, 4, 3, 1, 605), desk_play(&g, 120, 4, 4, 3, 1, 60), desk_play(&two, 120, 4, 4, 3, 0, 60);
  int ok = had && !g.extra && !g.changes && fabs(g.delay - two.delay) < 0.5 && g.fps > 119;
  failed += !ok;
  printf("%s and the desktop quick again: %.1f frames a second, each there after %.1f ms, %.1f with two all along\n", ok ? "ok  " : "FAIL", g.fps,
         g.delay, two.delay);
  // a desktop at 240 Hz whose own time is never the same, as KDE's: what is needed is there within ten seconds
  desk_game u = {.now = 1000000000, .jitter = 3}, v = u;
  desk_play(&u, 240, 3, 2, 9, 1, 10), desk_play(&u, 240, 3, 2, 9, 1, 60), desk_play(&v, 240, 3, 2, 9, 0, 60);
  ok = u.fps > v.fps * 1.7;
  failed += !ok;
  printf("%s and an uneven desktop at 240 Hz: %.1f frames a second, %.1f with two\n", ok ? "ok  " : "FAIL", u.fps, v.fps);
  // and one at 60 Hz that needs a little more than two refreshes for many a frame, as KDE's on an M1 with Asahi
  desk_game m = {.now = 1000000000, .jitter = 9}, n = m;
  desk_play(&m, 60, 9, 5, 14, 1, 10), desk_play(&m, 60, 9, 5, 14, 1, 60), desk_play(&n, 60, 9, 5, 14, 0, 60);
  ok = m.fps > 58 && n.fps < 55 && m.delay < n.delay + 16.7;
  failed += !ok;
  printf("%s and an uneven desktop at 60 Hz: %.1f frames a second, each there after %.1f ms; %.1f and %.1f with two\n", ok ? "ok  " : "FAIL",
         m.fps, m.delay, n.fps, n.delay);
  // and such a one with loads in between: it isn't left with two for long, whichever look a load fell into
  double longest_low = 0;
  for (int k = 0; k < 40; k++) {
    desk_game l = {.now = 1000000000, .jitter = 9};
    srand((unsigned)k + 1);
    double low = 0;
    for (double left = 4 + rand() % 60 / 10.0; l.now < 120000000000; left -= 0.1) {
      if (left <= 0) desk_play(&l, 60, 70, 5, 14, 1, 0.3 + rand() % 7 / 10.0), left = 4 + rand() % 60 / 10.0;
      desk_play(&l, 60, 9, 5, 14, 1, 0.1);
      low = l.extra ? 0 : low + 0.1;
      longest_low = low > longest_low ? low : longest_low;
    }
  }
  ok = longest_low < 25;
  failed += !ok;
  printf("%s and that one with loads in between: two under way for %.1f s at most\n", ok ? "ok  " : "FAIL", longest_low);
  // and one whose own time changes every few seconds: it isn't left with two for long, whatever a look at them said
  int64_t longest_two = 0;
  for (int k = 0; k < 20; k++) {
    desk_game l = {.now = 1000000000, .jitter = 3};
    int64_t two_from = l.now;
    srand((unsigned)k);
    for (double late = 9, left = 0; l.now < 180000000000; left -= 0.1) {
      if (left <= 0) left = 3 + rand() % 100 / 10.0, late = 7 + rand() % 70 / 10.0;
      desk_play(&l, 240, 3, 2, late, 1, 0.1);
      if (l.extra) two_from = l.now;
      longest_two = l.now - two_from > longest_two ? l.now - two_from : longest_two;
    }
  }
  ok = longest_two < 15 * INT64_C(1000000000);
  failed += !ok;
  printf("%s and one that changes every few seconds: two under way for %.1f s at most\n", ok ? "ok  " : "FAIL", (double)longest_two / 1e9);
  // a load ends on a quick desktop, at any moment of a try: two do, and a third isn't kept
  int kept = 0;
  double most = 0;
  for (int k = 0; k < 40; k++) {
    desk_game l = {.now = 1000000000};
    desk_play(&l, 120, 6, 30, 3, 1, 1 + k * 0.1);
    int64_t from = l.now;
    desk_play(&l, 120, 4, 4, 3, 1, 5);
    double late = l.delay;
    kept += l.extra != 0 || l.now - from < 4900000000;
    desk_play(&l, 120, 4, 4, 3, 1, 5);
    kept += l.extra != 0 || l.delay > 17;
    most = late > most ? late : most;
  }
  failed += kept != 0;
  printf("%s and after a load: a third kept in %d of 40; the first five seconds' frames there after %.1f ms at most\n", kept ? "FAIL" : "ok  ",
         kept, most);
  // the same with a load that isn't as heavy all along: the look at two after the try falls into a slow piece of it
  double longest = 0;
  for (int k = 0; k < 60; k++) {
    desk_game l = {.now = 1000000000};
    desk_play(&l, 120, 6, 30, 3, 1, 1 + k % 10 * 0.1), desk_play(&l, 120, 8, 8, 3, 1, 0.5 + k % 6 * 0.25);
    desk_play(&l, 120, 4, 4, 14, 1, 1.3), desk_play(&l, 120, 9, 8, 3, 1, 1.5);
    double on = 0;
    for (int i = 0; i < 150; i++) desk_play(&l, 120, 4, 4, 3, 1, 0.1), on = l.extra ? (i + 1) * 0.1 : on;
    longest = on > longest ? on : longest;
  }
  ok = longest < 4;
  failed += !ok;
  printf("%s and after an uneven load: a third for %.1f s more at most\n", ok ? "ok  " : "FAIL", longest);
  // a third was turned down several times, and then comes a slower scene that needs one: it is there within half a minute
  desk_game s = {.now = 1000000000};
  desk_play(&s, 120, 9, 4, 3, 1, 60);
  int before = s.extra;
  desk_play(&s, 120, 5, 8.8, 14, 1, 30), desk_play(&s, 120, 5, 8.8, 14, 1, 5), desk_play(&two, 120, 5, 8.8, 14, 0, 5);
  ok = !before && s.fps > two.fps * 1.1;
  failed += !ok;
  printf("%s and in a slower scene after it was turned down: %.1f frames a second, %.1f with two\n", ok ? "ok  " : "FAIL", s.fps, two.fps);
  printf("a third frame under way: %d failed\n", failed);
  return failed != 0;
}

static int desk(int hz, double least, double most) {
  if (!SDL_Init(SDL_INIT_VIDEO) || !rsl_vk_chosen(function)) return printf("no window: %s\n", SDL_GetError()), 1;
  g_win = rsl_vk_window("vk_picture_test", 320, 180, 0);
  rs_gfx_context *c = g_win ? rsl_vk_context(g_win, 320, 180, NULL) : NULL;
  if (!c) return 1;
  rsl_gfx.resize(c, 320, 180);
  rsl_vk_most = 1;  // (as on Wayland)
  int n = 0;
  Uint64 t0 = SDL_GetTicksNS(), from = 0, now;
  while ((now = SDL_GetTicksNS()) - t0 < 12 * SDL_NS_PER_SECOND) {
    if (n || now - t0 > 10 * SDL_NS_PER_SECOND) from = n++ ? from : now;
    picture(320, 180);
    rsl_gfx.present(c);
    rsl_vk_wait(c, SDL_NS_PER_SECOND / (Uint64)hz);
  }
  double fps = (n - 1) / ((double)(now - from) / 1e9);
  // A look at the last frame that is over before it has come, and one that sees it come
  rs_gfx_screen soon = {0}, then = {0};
  picture(320, 180);
  rsl_gfx.present(c);
  rsl_gfx.wait(c, 0 | RS_GFX_LOOK, 1000, &soon);
  rsl_gfx.wait(c, 0 | RS_GFX_LOOK, 100000000, &then);
  int looks = !soon.stalled && soon.seen < soon.sent && !then.stalled && then.seen == then.sent && then.seen_at;
  printf("%s a look before a frame has come, and one until it has\n", looks ? "ok  " : "FAIL");
  rs_gfx_destroy(c);
  int ok = looks && fps >= least && fps <= most;
  return printf("%s %.1f frames a second on a screen of %d Hz: %d failed\n", ok ? "ok  " : "FAIL", fps, hz, !ok), !ok;
}

// --- a screen that gets another rate ---
// In the renderer's place, a screen of g_hz made up here: a frame's wait is over with its next refresh
static int g_hz;
static void next_refresh(rs_gfx_context *c, int behind, uint64_t limit, rs_gfx_screen *out) {
  (void)c, (void)behind, (void)limit;
  Uint64 period = 1000000000u / (Uint64)g_hz, now = SDL_GetTicksNS();
  SDL_DelayPrecise(period - now % period);
  *out = (rs_gfx_screen){0};
}
// 60 frames on a screen of HZ that the program takes for one of TOLD, and on until WANT is so, or 600: whether the
// screen gives the last one's pace
static int paced(int hz, int told, int want) {
  int by_screen = !want, n = 0;
  g_hz = hz;
  for (; n < 60 || (by_screen != want && n < 600); n++)
    by_screen = rsl_vk_wait((rs_gfx_context *)&g_hz, 1000000000u / (Uint64)told);
  printf("     a screen of %d Hz, taken for one of %d: %s, after %d frames\n", hz, told,
         by_screen ? "it gives the pace" : "the program has to", n);
  return by_screen;
}
static int rate(void) {
  static const struct {
    int hz, told, by_screen;
    const char *what;
  } step[] = {{60, 60, 1, "60 Hz"},
              {144, 60, 0, "144 Hz, which the program doesn't know of yet: it holds the frames itself"},
              {144, 144, 1, "it is told of them: the frames go by the screen again"},
              {60, 60, 1, "and at 60 Hz again"}};
  int failed = 0;
  rsl_gfx.wait = next_refresh;
  for (size_t i = 0; i < sizeof step / sizeof *step; i++) {
    int ok = paced(step[i].hz, step[i].told, step[i].by_screen) == step[i].by_screen;
    failed += !ok;
    printf("%s %s\n", ok ? "ok  " : "FAIL", step[i].what);
  }
  printf("a screen that gets another rate: %d failed\n", failed);
  return failed != 0;
}

int main(int argc, char **argv) {
  if (argc == 6 && !strcmp(argv[1], "compare")) return compare(argv);
  if (argc == 2 && !strcmp(argv[1], "pace")) return pace();
  if (argc == 2 && !strcmp(argv[1], "third")) return third();
  if (argc == 5 && !strcmp(argv[1], "desk")) return desk(atoi(argv[2]), atof(argv[3]), atof(argv[4]));
  if (argc == 2 && !strcmp(argv[1], "rate")) return rate();
  int fit = argc == 7 && !strcmp(argv[1], "fit"), bw = 0, bh = 0;
  if (!fit && (argc != 5 || strcmp(argv[1], "game"))) return 2;
  if (fit) bw = atoi(argv[2]), bh = atoi(argv[3]);
  g_ww = atoi(argv[argc - 3]), g_wh = atoi(argv[argc - 2]), g_out = argv[argc - 1];
  SDL_SetHint(SDL_HINT_VIDEO_FORCE_EGL, "1");
  if (!SDL_Init(SDL_INIT_VIDEO)) return printf("no video: %s\n", SDL_GetError()), 1;
  int ew = (int)lround(g_ww * rsl_render_scale()), eh = (int)lround(g_wh * rsl_render_scale());
  const char *g = getenv("GRADE");
  if (g && *g == '1') grade();
  if (rsl_vk_chosen(function)) {
    g_win = rsl_vk_window("vk_picture_test", g_ww, g_wh, 0);
    rs_gfx_context *c = g_win ? rsl_vk_context(g_win, g_ww, g_wh, NULL) : NULL;
    if (!c) return 1;
    rsl_gfx.resize(c, fit ? bw : ew, fit ? bh : eh);
    picture(fit ? bw : ew, fit ? bh : eh);
    if (!fit) rsl_gfx.scene_end(c, g_ww, g_wh);
    rsl_vk_grade(c);
    rsl_gfx.present(c);
    rsl_vk_save_picture(c, g_out);
    rs_gfx_destroy(c);
    return 0;
  }
  rsl_gl_attributes();
  g_win = SDL_CreateWindow("vk_picture_test", g_ww, g_wh, SDL_WINDOW_OPENGL);
  SDL_GLContext c = g_win ? SDL_GL_CreateContext(g_win) : NULL;
  if (!c || !SDL_GL_MakeCurrent(g_win, c)) return printf("no OpenGL: %s\n", SDL_GetError()), 1;
  if (fit) {
    rs_gfx_context *over = rs_gfx_create_current(bw, bh, show, NULL);
    if (!over) return 1;
    picture(bw, bh);
    rs_gfx_present(over);
    return 0;
  }
  if (rsl_render_scale() > 1) rsl_supersample_begin(g_ww, g_wh);
  picture(ew, eh);
  if (rsl_render_scale() < 1) rsl_upscale_run(g_ww, g_wh);
  else if (rsl_render_scale() > 1) rsl_supersample_end(g_ww, g_wh);
  rsl_sharpen_run(g_ww, g_wh);
  rsl_picture_grade_run(g_ww, g_wh);
  rsl_save_picture(g_win, g_out);
  return 0;
}
