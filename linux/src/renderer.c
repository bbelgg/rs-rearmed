// Which renderer a start of a Linux program draws with (rsl.h): OpenGL, or Vulkan (a trial, being built), which the player
// chooses. Strongest first, as on the Mac (shims/platform/include/rsp_renderer.h):
//
//   RS_GL_BACKEND=gl|vulkan  the environment: always wins, also over the crash count
//   the crash count          the last two games drawn with Vulkan ended without a clean exit: OpenGL, and the setting
//                            becomes "opengl" (choosing Vulkan again tries it again)
//   <home>/renderer          the setting: "vulkan" or "opengl" (the installer's Settings and switches writes it)
//   otherwise                OpenGL
//
// A start with Vulkan writes <home>/vulkan-session ("N": the abnormal ends in a row before it) before anything of Vulkan is
// opened, as a broken driver may crash right there, and a game drawn with it removes it when it ends as it should. Found at
// the next start: that one didn't (a crash, a kill). Where OpenGL draws after all, the file is as it was before. The rest of the way back to OpenGL
// isn't here: a renderer that can't start says so in the log, and OpenGL draws in the same start (shims/opengl/src/rsgl.c,
// rs_gfx.c).
#include <ctype.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "rsl.h"

enum { CRASHES = 2 };  // in a row, before OpenGL is used

static char g_home[2048], g_marker[2304];
static volatile sig_atomic_t g_marked, g_drawn;
static int g_before;  // the abnormal ends in a row, before this start

// A renderer's name, any case and white space around it: 1 Vulkan, 0 OpenGL, -1 neither
static int named(const char *s) {
  char v[16] = "";
  size_t n = 0;
  while (s && isspace((unsigned char)*s)) s++;
  while (s && s[n] && !isspace((unsigned char)s[n]) && n < sizeof v - 1) v[n] = s[n], n++;
  v[n] = 0;
  return !strcasecmp(v, "vulkan") ? 1 : !strcasecmp(v, "gl") || !strcasecmp(v, "opengl") ? 0 : -1;
}

// FILE's first line in the home, "" without one; 1 when it is there
static int read_line(const char *file, char *line, size_t n) {
  char path[2304];
  snprintf(path, sizeof path, "%s/%s", g_home, file);
  FILE *f = fopen(path, "r");
  *line = 0;
  if (!f) return 0;
  if (fgets(line, (int)n, f)) line[strcspn(line, "\r\n")] = 0;
  fclose(f);
  return 1;
}

static int write_line(const char *file, const char *text) {
  char path[2304], part[2400];
  snprintf(path, sizeof path, "%s/%s", g_home, file);
  snprintf(part, sizeof part, "%s.new", path);
  FILE *f = fopen(part, "w");
  if (!f) return 0;
  int ok = fprintf(f, "%s\n", text) > 0;
  ok &= !fclose(f);
  if (!ok || rename(part, path)) return unlink(part), 0;
  return 1;
}

static int crashes(void) {  // in a row, before this start
  char line[32];
  return read_line("vulkan-session", line, sizeof line) ? (atoi(line) > 0 ? atoi(line) : 0) + 1 : 0;
}

const char *rsl_renderer(const char *home) {
  snprintf(g_home, sizeof g_home, "%s", home);
  int env = named(getenv("RS_GL_BACKEND"));
  if (env >= 0) return env ? "vulkan" : "gl";
  char set[64];
  if (!read_line("renderer", set, sizeof set)) return "gl";
  if (*set && named(set) < 0)
    fprintf(stderr, "[rs-gl] renderer: %s/renderer says \"%s\" (opengl or vulkan): OpenGL\n", home, set);
  if (named(set) != 1) return "gl";
  if (crashes() < CRASHES) return "vulkan";
  write_line("renderer", "opengl");
  char path[2304], when[32];
  snprintf(path, sizeof path, "%s/vulkan-session", home);
  unlink(path);
  fprintf(stderr, "[rs-gl] renderer: OpenGL (Vulkan was chosen, but the last two games drawn with it didn't end as they "
                  "should: the setting is OpenGL from now on, and Settings and switches has Vulkan to try again)\n");
  time_t t = time(NULL);
  strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S UTC", gmtime(&t));
  snprintf(path, sizeof path, "%s/renderer-fallback.txt", home);
  FILE *f = fopen(path, "a");
  if (f) {
    fprintf(f, "%s: the last two games drawn with the Vulkan renderer ended in a crash or were killed, so RS Re-ARMed is "
               "back on OpenGL. To try Vulkan again: Settings and switches, Renderer.\n", when);
    fclose(f);
  }
  return "gl";
}

void rsl_renderer_ended(void) {
  if (!g_marked) return;
  g_marked = 0;
  char n[16];
  if (g_drawn || !g_before) unlink(g_marker);
  else snprintf(n, sizeof n, "%d", g_before - 1), write_line("vulkan-session", n);  // (it says nothing about Vulkan)
}

static void not_drawn(void) {  // the program exits before its window is there, for a reason that isn't Vulkan's
  if (!g_drawn) rsl_renderer_ended();
}

static void hung_up(int sig) {  // (a log-out isn't the renderer's fault; SDL makes a quit of the other signals)
  rsl_renderer_ended();
  signal(sig, SIG_DFL);
  raise(sig);
}

void rsl_renderer_opens(void) {
  if (!*g_home || g_marked) return;
  char n[16];
  snprintf(n, sizeof n, "%d", g_before = crashes());
  snprintf(g_marker, sizeof g_marker, "%s/vulkan-session", g_home);
  if (!write_line("vulkan-session", n)) return;
  g_marked = 1;
  atexit(not_drawn);
  struct sigaction was;
  if (!sigaction(SIGHUP, NULL, &was) && was.sa_handler == SIG_DFL) signal(SIGHUP, hung_up);
}

void rsl_renderer_begun(void) {
  rsl_renderer_opens();
  g_drawn = 1;
}
